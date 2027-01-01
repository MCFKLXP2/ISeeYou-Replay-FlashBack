package cn.xor7.icu.inventory;

import com.google.gson.JsonElement;
import com.google.gson.JsonNull;
import com.google.gson.JsonObject;
import com.mojang.serialization.DynamicOps;
import com.mojang.serialization.JsonOps;
import net.minecraft.nbt.CompoundTag;
import net.minecraft.nbt.ListTag;
import net.minecraft.nbt.NbtOps;
import net.minecraft.nbt.StringTag;
import net.minecraft.nbt.Tag;
import net.minecraft.server.MinecraftServer;
import net.minecraft.world.item.ItemStack;
import org.bukkit.craftbukkit.inventory.CraftItemStack;
import org.bukkit.entity.Player;


import java.lang.reflect.Method;
import java.util.Set;
import java.util.Objects;

/** Main-thread sampler. Each recorder has its own sequence and comparison snapshots. */
public final class InventoryTrack {
    private static final int CURSOR = 41, ENDER = 42, TOP = 69, MAX_TOP = 512;
    // Wire/seal count the inventory slot itself. Three nested inventories mean four stacks.
    static final int NESTED_LAYERS = 3;
    static final int MAX_ITEM_DEPTH = 1 + NESTED_LAYERS;
    // JSON has no NaN or infinity literals. Keep them as strings; SNBT retains the numeric type.
    private static final JsonOps JSON = new JsonOps(false) {
        @Override
        public JsonElement createNumeric(Number value) {
            return Double.isFinite(value.doubleValue()) ? super.createNumeric(value) : createString(value.toString());
        }
    };

    final Player target;
    final TrackFile file;
    private final String uuid;
    private final String name;
    private final ItemStack[] observed = new ItemStack[TOP + MAX_TOP];
    private final CompoundTag[] published = new CompoundTag[TOP + MAX_TOP];

    private int selected = -1;
    private String menu;
    private int size;

    InventoryTrack(Player target, TrackFile file) {
        this.target = target;
        this.file = file;
        this.uuid = target.getUniqueId().toString();
        this.name = target.getName();
    }

    void sample() throws ReflectiveOperationException {
        var inv = target.getInventory();
        var open = target.getOpenInventory();
        var top = open.getTopInventory();
        int held = inv.getHeldItemSlot();
        String type = open.getType().name();
        int n = top.getSize();
        if (n > MAX_TOP) throw new IllegalArgumentException("menu size " + n);
        for (int i = n; i < size; ++i) update(TOP+i, null);
        if (held != selected || !type.equals(menu) || n != size) {
            JsonObject e = event();
            e.addProperty("selected", held);
            e.addProperty("menu", type);
            e.addProperty("size", n);
            file.append(e);
            menu = type; size = n; selected = held;
        }
        for (int i=0; i<CURSOR; ++i) update(i, inv.getItem(i));
        update(CURSOR, open.getCursor());
        var ender = target.getEnderChest();
        for (int i=0; i<27; ++i) update(ENDER+i, ender.getItem(i));
        for (int i=0; i<n; ++i) update(TOP+i, top.getItem(i));
    }

    private void update(int slot, org.bukkit.inventory.ItemStack raw) throws ReflectiveOperationException {
        ItemStack old = observed[slot];
        boolean empty = raw == null || raw.getType().isAir() || raw.getAmount() < 1;
        if (empty && old == null) return;
        ItemStack stack = empty ? null : CraftItemStack.asNMSCopy(raw);
        if (old != null && stack != null && ItemStack.matches(old, stack)) return;
        CompoundTag tag = empty ? null : encode(stack, ops());
        if (!Objects.equals(tag, published[slot])) {
            JsonObject e = event();
            e.addProperty("slot", slot);
            if (tag == null) e.add("item", JsonNull.INSTANCE);
            else {
                e.add("item", NbtOps.INSTANCE.convertTo(JSON, tag));
                e.addProperty("snbt", tag.toString());
            }
            file.append(e);
            published[slot] = tag;
        }
        observed[slot] = stack;
    }

    static void item(JsonObject e, org.bukkit.inventory.ItemStack raw) {
        var tag=encode(CraftItemStack.asNMSCopy(raw), ops());
        e.add("item", NbtOps.INSTANCE.convertTo(JSON, tag));
        e.addProperty("snbt", tag.toString());
    }

    JsonObject event() {
        JsonObject e = new JsonObject();
        e.addProperty("v", 1);
        e.addProperty("uuid", uuid);
        e.addProperty("name", name);
        return e;
    }

    private static DynamicOps<Tag> ops() {
        return MinecraftServer.getServer().registryAccess().createSerializationContext(NbtOps.INSTANCE);
    }

    private static CompoundTag encode(ItemStack stack, DynamicOps<Tag> ops) {
        // The persistent codec restricts count to 1..99; preserve plugin-created over-stacks.
        ItemStack input = stack.getCount() > 99 ? stack.copyWithCount(1) : stack;
        Tag encoded = ItemStack.CODEC.encodeStart(ops, input).getOrThrow();
        CompoundTag safe = (CompoundTag) scrub(encoded, 1);
        safe.putInt("count", stack.getCount());
        if (!safe.contains("components")) safe.put("components", new CompoundTag());
        return safe;
    }

    // Use the runtime registry and codec. 1.21–1.21.4 call this method getAllKeys.
    private static final Method KEYS = keysMethod();
    private static Method keysMethod() {
        for (String name : new String[]{"keySet", "getAllKeys"}) {
            try { return CompoundTag.class.getMethod(name); }
            catch (NoSuchMethodException ignored) {}
        }
        throw new IllegalStateException("Unsupported CompoundTag");
    }
    @SuppressWarnings("unchecked")
    static Set<String> keys(CompoundTag tag) {
        try { return (Set<String>)KEYS.invoke(tag); }
        catch (ReflectiveOperationException ex) { throw new IllegalStateException(ex); }
    }

    private static final class Components {
        static final java.lang.reflect.Field FIELD;
        static {
            try { FIELD=ItemStack.class.getDeclaredField("components"); FIELD.setAccessible(true); }
            catch (ReflectiveOperationException ex) { throw new IllegalStateException(ex); }
        }
    }

    static boolean cleanDetached(ItemStack stack) {
        if (stack.isEmpty() || stack.getComponentsPatch().isEmpty()) return false;
        var ops = ops();
        var raw = ItemStack.CODEC.encodeStart(ops, stack.copyWithCount(1)).getOrThrow();
        var tag = scrub(raw, 1);
        if (raw.equals(tag)) return false;
        var sanitized = ItemStack.CODEC.parse(ops, tag).getOrThrow();
        // Restore the full component patch on this detached stack. The Paper convenience method
        // is absent on some revisions, while the underlying vanilla component map is stable.
        try {
            var map=(net.minecraft.core.component.PatchedDataComponentMap)Components.FIELD.get(stack);
            map.restorePatch(sanitized.getComponentsPatch());
        } catch (IllegalAccessException ex) { throw new IllegalStateException(ex); }
        return true;
    }

    /** Copy an item (depth 1) or arbitrary NBT (depth 0), counting items, not compound/list levels. */
    public static Tag scrub(Tag tag, int depth) {
        return scrub(tag, depth, "");
    }

    private static Tag scrub(Tag tag, int depth, String field) {
        if (depth > MAX_ITEM_DEPTH) return null;
        if (tag instanceof CompoundTag hover && hover.contains("action") && hover.contains("id")
                && hover.get("action").toString().contains("show_item") && ++depth > MAX_ITEM_DEPTH) return null;
        if (tag instanceof ListTag list) {
            ListTag copy = new ListTag();
            for (Tag entry : list) {
                Tag safe = child(entry, depth, field);
                if (safe != null) copy.add(safe);
            }
            return copy;
        }
        if (!(tag instanceof CompoundTag compound)) return tag.copy();

        CompoundTag copy = new CompoundTag();
        for (String key : keys(compound)) {
            String local = key.startsWith("minecraft:") ? key.substring(10) : key;
            if (local.equals("custom_data") || key.equals("!minecraft:custom_data") || key.equals("!custom_data")) continue;
            Tag safe = child(compound.get(key), depth, local);
            if (safe != null) {
                copy.put(key, safe);
            } else if (local.equals("item") && compound.contains("slot")) {
                // minecraft:container requires complete {slot,item} records, not orphan slot numbers.
                return null;
            }
        }
        return copy;
    }

    private static Tag child(Tag value, int depth, String field) {
        boolean item = value instanceof CompoundTag child && isItem(child, field);
        return scrub(value, item ? depth + 1 : depth, field);
    }

    private static boolean isItem(CompoundTag tag, String field) {
        if (!(tag.get("id") instanceof StringTag)) return false;
        return switch (field) {
            case "item", "Item", "Items", "Inventory", "EnderItems", "HandItems", "ArmorItems",
                    "mainhand", "offhand", "head", "chest", "legs", "feet", "body", "saddle",
                    "bundle_contents", "charged_projectiles", "use_remainder", "show_item" -> true;
            case "block_entity_data", "entity_data", "bucket_entity_data" -> false;
            default -> !tag.contains("Items") && !tag.contains("Inventory") && !tag.contains("equipment")
                    && !(tag.contains("x") && tag.contains("y") && tag.contains("z")) && (tag.contains("count") || tag.contains("Count") || tag.contains("Slot")
                    || tag.contains("components") || tag.contains("tag"));
        };
    }
}
