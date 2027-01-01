package cn.xor7.icu.inventory;

import org.bukkit.Bukkit;
import org.bukkit.entity.Player;
import org.bukkit.event.Cancellable;
import org.bukkit.event.EventHandler;
import org.bukkit.event.EventPriority;
import org.bukkit.event.HandlerList;
import org.bukkit.event.Listener;
import org.bukkit.event.inventory.ClickType;
import org.bukkit.event.inventory.InventoryClickEvent;
import org.bukkit.event.inventory.InventoryCloseEvent;
import org.bukkit.event.inventory.InventoryDragEvent;
import org.bukkit.event.inventory.InventoryOpenEvent;
import org.bukkit.inventory.Inventory;
import org.bukkit.inventory.ItemStack;
import org.bukkit.plugin.Plugin;
import org.bukkit.plugin.java.JavaPlugin;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.Collection;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Set;
import java.util.UUID;
import java.util.concurrent.ConcurrentMap;

/** Read-only EternalChest 1.7.5 adapter. All observations run on the server thread. */
final class EternalHook implements Listener {
    private static final String PLUGIN = "MCFKLXP2_EternalChest";
    private static final String UNKNOWN = "未知";
    private static final int SIZE = 45, RECENT = 32, CACHE_BUDGET = 16;
    private static final long ALL = (1L << SIZE) - 1;
    private final JavaPlugin plugin;
    private final Map<Key, Page> open = new HashMap<>();
    // Keep closed baselines across cache eviction; an evicted page is not an empty page.
    private final Map<UUID, Map<Integer, Page>> recent = new HashMap<>();
    private Plugin source;
    private Access access;
    private int ticks;

    EternalHook(JavaPlugin plugin) {
        this.plugin = plugin;
        Bukkit.getPluginManager().registerEvents(this, plugin);
    }

    void tick(Collection<? extends Player> targets) {
        Plugin current = Bukkit.getPluginManager().getPlugin(PLUGIN);
        if (current == null || !current.isEnabled()) {
            if (source != null) reset();
            return;
        }
        if (current != source) {
            reset();
            source = current;
            try {
                access = new Access(current);
            } catch (ReflectiveOperationException | RuntimeException | LinkageError ex) {
                incompatible(ex);
            }
        }
        if (access == null || (targets.isEmpty() && recent.isEmpty())) return;

        Set<UUID> active = new HashSet<>();
        boolean started = false;
        for (Player target : targets) {
            UUID owner = target.getUniqueId();
            active.add(owner);
            if (!recent.containsKey(owner)) {
                recent.put(owner, new LinkedHashMap<>());
                started = true;
            }
        }
        recent.keySet().retainAll(active);
        open.keySet().removeIf(key -> !active.contains(key.owner));
        if (active.isEmpty()) {
            access.keys = Collections.emptyIterator();
            return;
        }
        // A viewer may already have the owner's page open when a camera starts.
        if (started) {
            for (Player viewer : Bukkit.getOnlinePlayers()) {
                observe(viewer.getOpenInventory().getTopInventory());
            }
        }
        // Another plugin may cancel an open at MONITOR or omit the corresponding close.
        boolean prune = ++ticks % 20 == 0;
        for (Iterator<Page> it = open.values().iterator(); it.hasNext();) {
            Page page = it.next();
            page.sample(null);
            if (prune && page.inventory.getViewers().isEmpty()) {
                it.remove();
                remember(page);
            }
        }
        if (access != null) scanCache();
    }

    void seed(UUID owner) {
        Map<Integer, Page> closed = recent.get(owner);
        if (closed == null) return;
        for (Page page : closed.values()) page.seed();
        for (Page page : open.values()) if (page.key.owner.equals(owner)) page.seed();
    }

    void close() {
        HandlerList.unregisterAll(this);
        for (Page page : open.values()) page.sample(null);
        reset();
    }

    private void reset() {
        source = null;
        access = null;
        open.clear();
        recent.clear();
    }

    private void incompatible(Throwable ex) {
        access = null;
        open.clear();
        recent.clear();
        plugin.getLogger().warning(PLUGIN + " inventory hook unavailable: " + ex);
    }

    private record Key(UUID owner, int index) {}

    /** Resolve against the optional plugin's own classloader; never create a session or load a page. */
    private static final class Access {
        final Class<?> holder;
        final Method session, owner, index;
        Method cached;
        ConcurrentMap<?, ?> cache;
        Iterator<?> keys = Collections.emptyIterator();

        Access(Plugin plugin) throws ReflectiveOperationException {
            ClassLoader loader = plugin.getClass().getClassLoader();
            String pkg = "com.mcfklxp2.eternalchest.";
            holder = loader.loadClass(pkg + "session.ChestSession$PageHolder");
            session = holder.getMethod("getSession");
            owner = session.getReturnType().getMethod("getOwnerUUID");
            index = holder.getMethod("getPage");
            // No public enumeration API. Only iterate keys of an existing concurrent map;
            // losing access to this optional index must not break the GUI event path.
            try {
                Class<?> data = loader.loadClass(pkg + "data.DataManager");
                cached = data.getMethod("getCachedPage", String.class, int.class);
                Field field = data.getDeclaredField("PAGE_LEVEL_CACHE");
                if (field.trySetAccessible() && field.get(null) instanceof ConcurrentMap<?, ?> map) cache = map;
            } catch (ReflectiveOperationException | RuntimeException | LinkageError ignored) { }
        }

        Key key(Inventory inv) throws ReflectiveOperationException {
            if (inv.getSize() != 54) return null;
            Object h = inv.getHolder(false);
            if (!holder.isInstance(h)) return null;
            int page = (int) index.invoke(h);
            if (page < 0 || page == Integer.MAX_VALUE) return null;
            return new Key((UUID) owner.invoke(session.invoke(h)), page);
        }
    }

    private void scanCache() {
        if (access.cache == null || access.cache.isEmpty()) return;
        if (!access.keys.hasNext()) access.keys = access.cache.keySet().iterator();
        try {
            for (int i = 0; i < CACHE_BUDGET && access.keys.hasNext(); ++i) {
                Object raw = access.keys.next();
                // DataManager.getPageCacheKey: UUID + '_' + zero-based page.
                if (!(raw instanceof String s) || s.length() < 38 || s.length() > 47 || s.charAt(36) != '_') continue;
                UUID owner;
                int index;
                try {
                    owner = UUID.fromString(s.substring(0, 36));
                    index = Integer.parseInt(s, 37, s.length(), 10);
                } catch (IllegalArgumentException malformed) { continue; }
                Map<Integer, Page> closed = recent.get(owner);
                if (closed == null || index < 0 || index == Integer.MAX_VALUE) continue;
                Key key = new Key(owner, index);
                // The GUI leads the write-behind cache by up to 10 ticks. Never compare them.
                if (open.containsKey(key)) continue;
                Page page = closed.get(index);
                if (page == null && closed.size() >= RECENT) continue;
                if (!(access.cached.invoke(null, owner.toString(), index) instanceof Map<?, ?> items)) continue;
                if (page == null) {
                    page = new Page(key);
                    closed.put(index, page);
                }
                page.sample(items);
            }
        } catch (ReflectiveOperationException | RuntimeException | LinkageError ex) {
            access.cache = null;
            access.keys = Collections.emptyIterator();
            plugin.getLogger().warning(PLUGIN + " cache scan disabled; GUI still tracked: " + ex);
        }
    }

    private Page observe(Inventory inventory) {
        if (access == null || recent.isEmpty()) return null;
        Key key;
        try {
            key = access.key(inventory);
        } catch (ReflectiveOperationException | RuntimeException | LinkageError ex) {
            incompatible(ex);
            return null;
        }
        if (key == null) return null;
        Map<Integer, Page> closed = recent.get(key.owner);
        if (closed == null) return null;
        Page page = open.get(key);
        if (page == null) {
            page = closed.remove(key.index);
            if (page == null) page = new Page(key);
            open.put(key, page);
        }
        page.inventory = inventory;
        page.sample(null);
        return page;
    }

    @EventHandler(priority = EventPriority.MONITOR, ignoreCancelled = true)
    public void onOpen(InventoryOpenEvent event) {
        observe(event.getInventory());
    }

    @EventHandler(priority = EventPriority.MONITOR)
    public void onClose(InventoryCloseEvent event) {
        Inventory inv = event.getInventory();
        Page page = observe(inv);
        if (page == null) return;
        for (var viewer : inv.getViewers()) if (!viewer.equals(event.getPlayer())) return;
        open.remove(page.key);
        remember(page);
    }

    private void remember(Page page) {
        page.inventory = null;
        Map<Integer, Page> closed = recent.get(page.key.owner);
        if (closed.size() >= RECENT) closed.remove(closed.keySet().iterator().next());
        closed.put(page.key.index, page);
    }

    // Bukkit fires click/drag before vanilla applies it. Flush the previous interaction first,
    // even if several players manipulate the same page between two recorder ticks.
    @EventHandler(priority = EventPriority.MONITOR)
    public void onClick(InventoryClickEvent event) {
        Page page = observe(event.getInventory());
        if (page == null || event.isCancelled() || !(event.getWhoClicked() instanceof Player who)) return;
        int slot = event.getRawSlot();
        long mask = slot >= 0 && slot < SIZE ? 1L << slot : 0;
        ItemStack removed = null, added = null;
        switch (event.getAction()) {
            case MOVE_TO_OTHER_INVENTORY -> {
                if (slot >= page.inventory.getSize()) {
                    mask = ALL;
                    added = event.getCurrentItem();
                } else removed = event.getCurrentItem();
            }
            case COLLECT_TO_CURSOR -> {
                mask = ALL;
                removed = event.getCursor();
            }
            case PICKUP_ALL, PICKUP_SOME, PICKUP_HALF, PICKUP_ONE, DROP_ALL_SLOT, DROP_ONE_SLOT ->
                    removed = event.getCurrentItem();
            case PLACE_ALL, PLACE_SOME, PLACE_ONE -> added = event.getCursor();
            case SWAP_WITH_CURSOR -> {
                removed = event.getCurrentItem();
                added = event.getCursor();
            }
            case HOTBAR_SWAP, HOTBAR_MOVE_AND_READD -> {
                removed = event.getCurrentItem();
                if (event.getClick() == ClickType.SWAP_OFFHAND) added = who.getInventory().getItemInOffHand();
                else if (event.getHotbarButton() >= 0) added = who.getInventory().getItem(event.getHotbarButton());
            }
            default -> { return; }
        }
        if (mask != 0) page.pending = new Edit(event, who.getName(), mask, copy(removed), copy(added));
    }

    @EventHandler(priority = EventPriority.MONITOR)
    public void onDrag(InventoryDragEvent event) {
        Page page = observe(event.getInventory());
        if (page == null || event.isCancelled() || !(event.getWhoClicked() instanceof Player who)) return;
        long mask = 0;
        for (int slot : event.getRawSlots()) if (slot >= 0 && slot < SIZE) mask |= 1L << slot;
        if (mask != 0) page.pending = new Edit(event, who.getName(), mask, null, copy(event.getOldCursor()));
    }

    private record Edit(Cancellable event, String actor, long slots, ItemStack removed, ItemStack added) {
        String author(int slot, ItemStack before, ItemStack after) {
            if (event.isCancelled() || (slots & (1L << slot)) == 0) return UNKNOWN;
            if (before != null && !before.isSimilar(removed)) return UNKNOWN;
            if (after != null && !after.isSimilar(added)) return UNKNOWN;
            return actor;
        }
    }

    private static boolean empty(ItemStack item) {
        return item == null || item.getAmount() <= 0 || item.getType().isAir();
    }

    private static ItemStack copy(ItemStack item) {
        return empty(item) ? null : item.clone();
    }

    private static final class Page {
        final Key key;
        final ItemStack[] slots = new ItemStack[SIZE];
        boolean initialized;
        Inventory inventory;
        Edit pending;

        Page(Key key) { this.key = key; }

        void sample(Map<?, ?> cache) {
            Edit edit = pending;
            pending = null;
            for (int i = 0; i < SIZE; ++i) {
                ItemStack item = cache == null ? inventory.getItem(i) : (ItemStack) cache.get((long) i);
                if (empty(item)) item = null;
                ItemStack old = slots[i];
                if (item == null && old == null) continue;
                if (old != null && item != null && old.isSimilar(item)) {
                    int delta = item.getAmount() - old.getAmount();
                    if (delta == 0) continue;
                    if (delta < 0) change(edit, i, old, null, -delta);
                    else change(edit, i, null, item, delta);
                } else if (initialized) {
                    change(edit, i, old, item, 0);
                }
                slots[i] = copy(item);
            }
            if (!initialized) {
                initialized = true;
                seed();
            }
        }

        void change(Edit edit, int slot, ItemStack before, ItemStack after, int delta) {
            String actor = edit == null ? UNKNOWN : edit.author(slot, before, after);
            if (before != null) emit(actor, slot, "remove", before, delta);
            if (after != null) emit(actor, slot, "add", after, delta);
        }

        void seed() {
            AuditLog.chest(key.owner, UNKNOWN, key.index + 1, -1, "initial", null);
            for (int i = 0; i < SIZE; ++i) {
                if (slots[i] == null) continue;
                emit(UNKNOWN, i, "initial", slots[i], 0);
            }
        }

        void emit(String actor, int slot, String action, ItemStack item, int delta) {
            ItemStack value = item.clone();
            if (delta > 0) value.setAmount(delta);
            AuditLog.chest(key.owner, actor, key.index + 1, slot, action, value);
        }
    }
}
