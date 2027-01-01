package cn.xor7.icu.inventory;

import com.mojang.datafixers.util.Pair;
import io.netty.buffer.*;
import java.io.*;
import java.lang.reflect.*;
import java.nio.file.*;
import java.util.*;
import java.util.zip.*;
import net.minecraft.nbt.*;
import net.minecraft.network.codec.StreamCodec;
import net.minecraft.world.item.ItemStack;

/** Work only on bytes decoded from the recording, never on live packets or player stacks. */
final class PacketFilter {
    // CompoundTag.remove changed its JVM return type from void to Tag in late 1.21.x.
    private static final Method REMOVE=removeMethod();
    private static Method removeMethod() {
        try { return CompoundTag.class.getMethod("remove",String.class); }
        catch (NoSuchMethodException ex) { throw new IllegalStateException(ex); }
    }
    private final BitSet candidates = new BitSet();
    private final StreamCodec<ByteBuf,Object> codec;
    @SuppressWarnings("unchecked")
    PacketFilter(int protocol, StreamCodec<ByteBuf,?> codec) {
        this.codec=(StreamCodec<ByteBuf,Object>)codec;
        int[] ids = switch(protocol) {
            case 767 -> new int[]{0x07,0x13,0x15,0x20,0x27,0x29,0x2d,0x37,0x58,0x5b,0x6e,0x74,0x77};
            case 768 -> new int[]{0x07,0x13,0x15,0x21,0x28,0x2a,0x2e,0x39,0x44,0x5a,0x5d,0x60,0x66,0x75,0x7b,0x7e};
            case 769 -> new int[]{0x07,0x13,0x15,0x21,0x28,0x2a,0x2e,0x39,0x44,0x5a,0x5d,0x60,0x66,0x75,0x7b,0x7e};
            case 770 -> new int[]{0x06,0x12,0x14,0x20,0x27,0x29,0x2d,0x38,0x43,0x59,0x5c,0x5f,0x65,0x74,0x7b,0x7e};
            case 771 -> new int[]{0x06,0x12,0x14,0x20,0x27,0x29,0x2d,0x38,0x43,0x59,0x5c,0x5f,0x65,0x74,0x7b,0x7e};
            case 772 -> new int[]{0x06,0x12,0x14,0x20,0x27,0x29,0x2d,0x38,0x43,0x59,0x5c,0x5f,0x65,0x74,0x7b,0x7e};
            case 773 -> new int[]{0x06,0x12,0x14,0x24,0x2c,0x2e,0x32,0x3d,0x48,0x5e,0x61,0x64,0x6a,0x79,0x80,0x83};
            case 774 -> new int[]{0x06,0x12,0x14,0x24,0x2c,0x2e,0x32,0x3d,0x48,0x5e,0x61,0x64,0x6a,0x79,0x80,0x83};
            default -> throw new IllegalArgumentException("Protocol " + protocol);
        };
        for(int id:ids) candidates.set(id);
    }
    private static final ClassValue<List<Field>> FIELDS = new ClassValue<>() {
        @Override protected List<Field> computeValue(Class<?> c) {
            List<Field> out=new ArrayList<>();
            for(Field f:c.getDeclaredFields()) {
                if (Modifier.isStatic(f.getModifiers()) || f.getType().isPrimitive() || f.isSynthetic()) continue;
                f.setAccessible(true); out.add(f);
            }
            return out;
        }
    };
    private boolean walk(Object obj, Set<Object> seen) throws ReflectiveOperationException {
        if (obj==null || obj instanceof String || obj instanceof Number || obj instanceof Enum<?> || obj.getClass().isArray() || !seen.add(obj)) return false;
        if (obj instanceof ItemStack stack) return InventoryTrack.cleanDetached(stack);
        if (obj instanceof CompoundTag tag) {
            CompoundTag safe=(CompoundTag)InventoryTrack.scrub(tag,0);
            if (tag.equals(safe)) return false;
            for (String k : List.copyOf(InventoryTrack.keys(tag))) REMOVE.invoke(tag,k);
            for (String k : InventoryTrack.keys(safe)) tag.put(k,safe.get(k));
            return true;
        }
        if (obj instanceof Pair<?,?> p) return walk(p.getSecond(),seen) | walk(p.getFirst(),seen);
        if (obj instanceof Optional<?> o) return walk(o.orElse(null),seen);
        if (obj instanceof Map<?,?> m) return walk(m.values(),seen);
        boolean dirty=false;
        if (obj instanceof Collection<?> list) {
            for(Object child:list) dirty |= walk(child,seen);
            return dirty;
        }
        String type=obj.getClass().getName();
        if (type.startsWith("net.minecraft.network.protocol.game.") || type.endsWith("SynchedEntityData$DataValue")
                || type.startsWith("net.minecraft.core.particles.") || type.startsWith("net.minecraft.world.item.crafting.display.")
                || type.startsWith("net.minecraft.world.item.trading.") || type.startsWith("net.minecraft.advancements.")) {
            for(Field f:FIELDS.get(obj.getClass())) dirty |= walk(f.get(obj), seen);
        }
        return dirty;
    }
    private byte[] clean(byte[] packet) throws Exception {
        if (!candidates.get(packet[0]&255)) return packet;
        ByteBuf in=Unpooled.wrappedBuffer(packet);
        try {
            Object detached=codec.decode(in);
            if (in.isReadable()) throw new IOException("Packet trailing bytes");
            if (!walk(detached,Collections.newSetFromMap(new IdentityHashMap<>()))) return packet;
            ByteBuf out=Unpooled.buffer();
            try { codec.encode(out,detached); return ByteBufUtil.getBytes(out); }
            finally { out.release(); }
        } finally { in.release(); }
    }
    void finish(Path dir,CRC32 crc) throws Exception {
        Path src=dir.resolve("recording.tmcpr"), dst=dir.resolve("inventory-filter.part");
        int stage=0;
        long length=Files.size(src), edits=0;
        CRC32 original=new CRC32(); crc.reset();
        try(var in=new DataInputStream(new CheckedInputStream(new BufferedInputStream(Files.newInputStream(src)),original));
            var out=new DataOutputStream(new CheckedOutputStream(new BufferedOutputStream(Files.newOutputStream(dst,StandardOpenOption.CREATE_NEW)),crc))) {
            while(length>0) {
                int ms=in.readInt(), len=in.readInt();
                if (len<=0 || len>16777216 || len>length-8) throw new IOException("invalid frame");
                length-=len+8;
                byte[] data=new byte[len]; in.readFully(data);
                if(stage==0) stage=1;
                else if(stage==1 && data[0]==3) stage=2;
                else if(stage==2) {
                    byte[] safe=clean(data); if (safe!=data) edits++; data=safe;
                }
                out.writeInt(ms); out.writeInt(data.length); out.write(data);
            }
        }
        Files.move(dst,src,StandardCopyOption.REPLACE_EXISTING,StandardCopyOption.ATOMIC_MOVE);
        // A stationary observer has no inventory owner. Do not emit a seal without its track.
        if (!Files.isRegularFile(dir.resolve("inventory.jsonl"))) return;
        Files.writeString(dir.resolve("inventory-format.json"), new com.google.gson.Gson().toJson(Map.of("schema",1,"layers",InventoryTrack.MAX_ITEM_DEPTH,"nestedLayers",InventoryTrack.NESTED_LAYERS,"edits",edits,"crc",crc.getValue())), StandardOpenOption.CREATE_NEW);
    }
}
