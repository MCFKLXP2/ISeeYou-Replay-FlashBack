package icu.view;

import java.io.*;
import java.nio.file.*;
import java.lang.reflect.*;
import java.util.*;
import java.nio.charset.StandardCharsets;
import com.google.gson.*;
import net.fabricmc.loader.api.FabricLoader;

/** Optional playback APIs only. Never opens a server connection or dispatches commands. */
final class Playback {
    private static final String FB="com.moulberry.flashback.Flashback", RM="com.replaymod.replay.ReplayModReplay";
    private static final boolean flash=FabricLoader.getInstance().isModLoaded("flashback");
    private static final boolean replay=FabricLoader.getInstance().isModLoaded("replaymod");
    static Object current() throws Exception {
        if (flash) {
            Object s=Class.forName(FB).getMethod("getReplayServer").invoke(null);
            if (s!=null) return s;
        }
        if(replay) {
            var api=Class.forName(RM); Object instance=api.getField("instance").get(null);
            if(instance!=null) return api.getMethod("getReplayHandler").invoke(instance);
        }
        return null;
    }
    private final Object session;
    private final boolean fb;
    private final Method time,sender;
    Playback(Object session) throws Exception {
        this.session=session; fb=session.getClass().getName().startsWith("com.moulberry.");
        sender=fb?null:session.getClass().getMethod("getReplaySender");
        time=fb?session.getClass().getMethod("getReplayTick"):sender.getReturnType().getMethod("currentTimeStamp");
    }
    int position() throws Exception { return fb?50*(Integer)time.invoke(session):(Integer)time.invoke(sender.invoke(session)); }
    private int layers=3;
    int nestedLayers() { return layers; }
    private InputStream open(String path) throws Exception {
        if(fb) {
            Field f=session.getClass().getDeclaredField("playbackFileSystem"); f.setAccessible(true);
            Path p=((FileSystem)f.get(session)).getPath("/"+path);
            return Files.isRegularFile(p)?Files.newInputStream(p):null;
        }
        Object file=session.getClass().getMethod("getReplayFile").invoke(session);
        Class<?> api=Class.forName("com.replaymod.replaystudio.replay.ReplayFile");
        Object optional=api.getMethod("get",String.class).invoke(file,path);
        return (InputStream) Class.forName("com.replaymod.replaystudio.lib.guava.base.Optional").getMethod("orNull").invoke(optional);
    }
    List<JsonObject> read() throws Exception {
        // Older recordings count the outer item as layer one. Unknown seals never invent empty slots.
        try(InputStream seal=open(fb?"iseeyou/inventory-format.json":"inventory-format.json")) {
            if (seal!=null) {
                byte[] bytes=seal.readNBytes(4097);
                if(bytes.length<=4096) {
                    var meta=JsonParser.parseString(new String(bytes,StandardCharsets.UTF_8)).getAsJsonObject();
                    if (meta.get("schema").getAsInt()==1 && meta.get("layers").getAsInt()==3) layers=2;
                }
            }
        } catch(Exception unknown) { /* inventory may still be readable */ }
        try(InputStream in=open("inventory.jsonl")) {
            if(in==null) return List.of();
            List<JsonObject> result=new ArrayList<>(); int total=0,prev=-1; String owner=null;
            var buf=new BufferedInputStream(in); var line=new ByteArrayOutputStream(1024);
            for(int c;(c=buf.read())>=0;) {
                if (++total>128*1024*1024 || line.size()>16*1024*1024 || result.size()>500000) throw new IOException("Replay track too large");
                if(c!=10) {line.write(c);continue;}
                JsonObject e=JsonParser.parseString(line.toString(StandardCharsets.UTF_8)).getAsJsonObject(); line.reset();
                int ms=e.get("ms").getAsInt(); if(owner==null) owner=e.get("uuid").getAsString();
                if (ms<prev || ms<0 || ms>86400000 || e.get("seq").getAsInt()!=result.size() || e.has("incomplete") || !owner.equals(e.get("uuid").getAsString())) throw new IOException("Bad replay track");
                prev=ms; result.add(e);
            }
            if(line.size()!=0) throw new IOException("Truncated track");
            return result;
        }
    }
}
