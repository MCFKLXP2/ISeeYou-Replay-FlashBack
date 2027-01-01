package cn.xor7.icu.inventory;

import com.google.gson.JsonObject;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.lang.reflect.Field;
import java.util.*;
import java.util.concurrent.ExecutorService;
import java.util.logging.*;
import java.util.zip.*;
import net.minecraft.network.ConnectionProtocol;
import net.minecraft.network.ProtocolInfo;

/** All file work is ordered on the recorder’s own single writer, before Leaves packages its tmpDir. */
final class TrackFile {
    private final Object recorder;
    private final Field paused, start, shift, stopped;
    private final ExecutorService executor;
    private final Path dir;
    private final Logger log;
    private long seq, time;
    private volatile boolean broken, discard;
    private volatile ReplayFormats.Settings closingMode;
    void stopping(boolean save,ReplayFormats.Settings mode) {
        discard=!save;
        closingMode=mode;
    }
    static Field field(Object obj, String name) throws ReflectiveOperationException {
        Field f = obj.getClass().getDeclaredField(name); f.setAccessible(true); return f;
    }
    static Object get(Object obj,String name) throws ReflectiveOperationException { return field(obj,name).get(obj); }
    TrackFile(Object handle, int protocol, Logger log, ReplayFormats formats) throws Exception {
        Object recorder=get(handle,"recorder");
        this.log=log; this.recorder=recorder;
        stopped=field(recorder,"stopped");
        paused=field(recorder,"paused"); start=field(recorder,"startTime"); shift=field(recorder,"timeShift");
        executor=(ExecutorService)get(recorder,"saveService");
        Object file=get(recorder,"replayFile");
        dir=((File)get(file,"tmpDir")).toPath();
        var play = (ProtocolInfo<?>)((Map<?,?>)get(file,"protocols")).get(ConnectionProtocol.PLAY);
        var filter = new PacketFilter(protocol, play.codec());
        var crc=(CRC32)get(file,"crc32");
        Field stream=field(file,"packetStream");
        formats.open(dir,executor);
        executor.execute(() -> {
            try {
                DataOutputStream before = (DataOutputStream)stream.get(file);
                if (before.getClass()!=DataOutputStream.class) throw new IOException("Stream already wrapped");
                stream.set(file,new DataOutputStream(before) {
                    private boolean closed;
                    @Override public void close() throws IOException {
                        if (closed) return;
                        closed=true;
                        try {
                            super.close();
                            if (discard) return;
                            filter.finish(dir,crc);
                            // Leaves metadata is written just before close, based on the last network packet.
                            // Inventory/commands can happen after that packet in an otherwise idle world.
                            Path meta=dir.resolve("metaData.json");
                            if (Files.isRegularFile(meta)) {
                                JsonObject m=com.google.gson.JsonParser.parseString(Files.readString(meta)).getAsJsonObject();
                                if(!m.has("duration") || m.get("duration").getAsLong()<time) {
                                    m.addProperty("duration",time); Files.writeString(meta,m.toString());
                                }
                            }
                            var path=((File)get(handle,"saveFile")).toPath();
                            long expected=crc.getValue();
                            var mode=closingMode!=null ? closingMode : formats.settings;
                            executor.execute(() -> formats.closed(path,expected,mode));
                        }
                        catch (Exception | LinkageError ex) {
                            log.log(Level.SEVERE,"Packet filter failed; not publishing unfiltered replay",ex);
                            throw new IOException(ex);
                        } finally {
                            // Runs after the ZIP and publication callback, including discarded cameras.
                            executor.execute(() -> formats.finished(dir,executor));
                        }
                    }
                });
            } catch (Exception ex) { broken=true; log.log(Level.SEVERE,"Cannot bind replay stream",ex); }
        });
    }
    boolean active() throws IllegalAccessException { return !broken && !stopped.getBoolean(recorder) && !executor.isShutdown() && !paused.getBoolean(recorder); }
    void flag() { JsonObject e = new JsonObject(); e.addProperty("incomplete",true); try { append(e); } catch (Exception ignored) {} }
    void append(JsonObject e) throws IllegalAccessException {
        // Use the same pause-corrected clock as Recorder.getRecordedTime(), not the previous packet.
        synchronized (recorder) {
            time=Math.max(time,System.currentTimeMillis()-start.getLong(recorder)-shift.getLong(recorder));
        }
        e.addProperty("seq",seq++); e.addProperty("ms",time);
        String line=e+"\n";
        executor.execute(() -> {
            if (broken) return;
            try { Files.writeString(dir.resolve("inventory.jsonl"),line,StandardCharsets.UTF_8,StandardOpenOption.CREATE,StandardOpenOption.APPEND); }
            catch (IOException ex) { broken=true; log.log(Level.SEVERE,"Inventory write failed",ex); }
        });
    }
}
