package cn.xor7.icu.inventory;

import java.nio.file.*;
import java.time.LocalDateTime;
import java.time.format.DateTimeFormatter;
import java.util.*;
import java.util.logging.Level;
import org.bukkit.Bukkit;
import org.bukkit.Location;
import org.bukkit.entity.Player;
import org.leavesmc.leaves.entity.photographer.Photographer;

/** Indexed by our own handles, not by approximate player or camera names. All access is main-thread. */
final class Cameras {
    enum Kind { FOLLOW, BUFFER, FLAG, MANUAL, STATIC }
    private static final DateTimeFormatter STAMP=DateTimeFormatter.ofPattern("yyyy-MM-dd@HH-mm-ss");
    private static final class Session {
        final Photographer camera;
        final Kind kind;
        final Player player;
        final TrackFile file;
        final InventoryTrack track;
        final long started;
        long lastFlag;
        boolean paused;
        Session(Photographer cam,Kind kind,Player player,TrackFile file,InventoryTrack track,long tick) {
            camera=cam; this.kind=kind; this.player=player; this.file=file; this.track=track; started=tick; lastFlag=tick;
        }
    }
    private final ICUInventory plugin;
    private final Map<UUID,Session> own=new LinkedHashMap<>();
    private final Map<UUID,Session> regular=new HashMap<>();
    private final Map<UUID,Long> nextBuffer=new HashMap<>();
    final Map<UUID,InventoryTrack> tracks=new HashMap<>();
    private long tick;
    Cameras(ICUInventory plugin) { this.plugin=plugin; }

    private static String suffix() { return UUID.randomUUID().toString().replace("-",""); }
    private String id(Player p,Kind kind) {
        if (kind==Kind.BUFFER) return suffix().substring(0,16);
        String head=(plugin.config.prefix()+p.getName()).replaceAll("[^a-zA-Z0-9_]","_");
        return (head.substring(0,Math.min(6,head.length()))+(kind==Kind.FLAG?"_sus_":"_")+suffix()).substring(0,16);
    }
    private static Path output(String template,Player p,String id) throws java.io.IOException {
        String path=template;
        if (p!=null) path=path.replace("${name}",p.getName()).replace("${uuid}",p.getUniqueId().toString());
        Path root=Files.createDirectories(Path.of(path));
        String base=STAMP.format(LocalDateTime.now());
        // Include the ID even on rapid restart: the previous writer can still own a not-yet-created output.
        Path dest=root.resolve(base+"-"+id+".mcpr");
        if (Files.exists(dest) || Files.exists(root.resolve(base+"-"+id+".zip")))
            dest=root.resolve(base+"-"+id+"-"+suffix()+".mcpr");
        return dest;
    }
    private Session create(Player player,Location loc,Kind kind,String name,String template) {
        Photographer cam=null;
        try {
            var manager=Bukkit.getPhotographerManager();
            if (!name.matches("[A-Za-z0-9_]{1,16}") || manager.getPhotographer(name)!=null) return null;
            if (Files.exists(Path.of("replay",name+".tmp"),LinkOption.NOFOLLOW_LINKS)) return null;
            Path dest=output(template,player,name);
            cam=manager.createPhotographer(name,loc);
            if (cam==null) return null;
            cam.setRecordFile(dest.toFile());
            if (player!=null) cam.setFollowPlayer(player);
            Object handle=cam.getClass().getMethod("getHandle").invoke(cam);
            TrackFile file=new TrackFile(handle,plugin.protocol,plugin.getLogger(),plugin.formats);
            InventoryTrack track=player==null ? null : new InventoryTrack(player,file);
            Session s=new Session(cam,kind,player,file,track,tick);
            own.put(cam.getUniqueId(),s);
            if (kind==Kind.FOLLOW) regular.put(player.getUniqueId(),s);
            if (track!=null) {
                tracks.put(cam.getUniqueId(),track);
                plugin.audit.attached(track);
                sample(s);
            }
            plugin.getLogger().info("Tracking "+name+" -> "+(player==null?"static":player.getName())+" ["+kind+"]");
            return s;
        } catch (Exception | LinkageError ex) {
            if (cam!=null) cam.stopRecording(true,false);
            plugin.getLogger().log(Level.SEVERE,"Cannot create ICU camera "+name,ex);
            return null;
        }
    }
    private Session follow(Player p,Kind kind,String template) {
        return create(p,p.getLocation(),kind,id(p,kind),template);
    }
    boolean manual(String name,Player p,Location location) {
        return create(p,location,p==null?Kind.STATIC:Kind.MANUAL,name,
            p==null ? "replay" : plugin.getDataFolder().getPath())!=null;
    }
    boolean remove(String name,boolean manualOnly) {
        for (Session s:own.values()) if (s.camera.getId().equalsIgnoreCase(name) && (!manualOnly || s.kind==Kind.MANUAL)) {
            stop(s,true); return true;
        }
        return false;
    }
    List<String> names() { return own.values().stream().map(s->s.camera.getId()).toList(); }
    private void sample(Session s) {
        if (s.track==null) return;
        try { if (s.track.file.active()) s.track.sample(); }
        catch (Exception | LinkageError ex) {
            s.track.file.flag();
            plugin.getLogger().log(Level.SEVERE,"Inventory track incomplete: "+s.camera.getId(),ex);
            stop(s,true);
        }
    }
    private void forget(Session s) {
        UUID id=s.camera.getUniqueId();
        own.remove(id); tracks.remove(id);
        if (s.kind==Kind.FOLLOW) regular.remove(s.player.getUniqueId(),s);
    }
    private void stop(Session s,boolean save) {
        if (!own.containsKey(s.camera.getUniqueId())) return;
        forget(s);
        try {
            s.file.stopping(save,plugin.formats.settings);
            if (Bukkit.getPhotographerManager().getPhotographer(s.camera.getUniqueId())==s.camera)
                s.camera.stopRecording(true,save);
        } catch (RuntimeException | LinkageError ex) { plugin.getLogger().log(Level.SEVERE,"Camera stop failed: "+s.camera.getId(),ex); }
    }
    void apply(RecordingConfig previous) {
        RecordingConfig c=plugin.config;
        boolean reset=previous==null || c.interval()!=previous.interval() || c.length()!=previous.length() || !c.instantPath().equals(previous.instantPath()) || !c.instant();
        if (reset) nextBuffer.clear();
        for (Session s:List.copyOf(own.values())) {
            if (s.kind==Kind.FOLLOW && (previous==null || !c.accepts(s.player) || !c.path().equals(previous.path()) || !c.prefix().equals(previous.prefix()))) stop(s,true);
            else if (s.kind==Kind.FOLLOW && s.paused && !c.pause()) { s.camera.resumeRecording(); s.paused=false; }
            else if (s.kind==Kind.FLAG && (previous==null || c.alerts().isEmpty() || !c.suspiciousPath().equals(previous.suspiciousPath()) || !c.prefix().equals(previous.prefix()))) stop(s,true);
            else if (s.kind==Kind.BUFFER && (previous==null || !c.instant() || !c.instantPath().equals(previous.instantPath()))) stop(s,false);
            else if (s.kind==Kind.BUFFER && reset) nextBuffer.put(s.player.getUniqueId(),tick+1200L*c.interval());
        }
        for (Player p:List.copyOf(Bukkit.getOnlinePlayers())) join(p);
    }
    void join(Player p) {
        if (p instanceof Photographer || !p.isOnline()) return;
        var c=plugin.config;
        if (c.accepts(p) && !regular.containsKey(p.getUniqueId())) follow(p,Kind.FOLLOW,c.path());
        if (c.instant() && !nextBuffer.containsKey(p.getUniqueId())) buffer(p);
    }
    private void buffer(Player p) {
        nextBuffer.put(p.getUniqueId(),tick+1200L*plugin.config.interval());
        follow(p,Kind.BUFFER,plugin.config.instantPath());
    }
    long saveInstant(Player p) {
        for (var s:own.values()) if (s.player==p && s.kind==Kind.BUFFER) {
            stop(s,true);
            if (own.values().stream().noneMatch(t->t.kind==Kind.BUFFER && t.player==p)) buffer(p);
            return (tick-s.started)/20;
        }
        return -1;
    }
    void alert(UUID target) {
        Player p=Bukkit.getPlayer(target);
        if (p==null || p instanceof Photographer) return;
        for (Session s:own.values()) if (s.kind==Kind.FLAG && s.player==p) { s.lastFlag=tick; return; }
        follow(p,Kind.FLAG,plugin.config.suspiciousPath());
    }
    void quit(Player p) {
        nextBuffer.remove(p.getUniqueId());
        for (Session s:List.copyOf(own.values())) if (s.player==p) {
            sample(s); stop(s,s.kind!=Kind.BUFFER);
        }
    }
    void pulse() {
        tick++;
        var c=plugin.config;
        Set<UUID> live=new HashSet<>();
        for (var camera:Bukkit.getPhotographerManager().getPhotographers()) live.add(camera.getUniqueId());
        for (Session s:List.copyOf(own.values())) {
            if (!live.contains(s.camera.getUniqueId())) { forget(s); continue; }
            if (s.kind==Kind.BUFFER && tick-s.started>=1200L*c.length()) { stop(s,false); continue; }
            if (s.kind==Kind.FLAG && tick-s.lastFlag>=1200L*c.suspiciousMinutes()) { stop(s,true); continue; }
            if (s.kind==Kind.FOLLOW && c.pause()) {
                boolean fast=s.player.getVelocity().length()>c.speed();
                if (fast!=s.paused) {
                    if (fast) s.camera.pauseRecording(); else s.camera.resumeRecording();
                    s.paused=fast;
                }
            }
            sample(s);
        }
        if (c.instant()) for (var e:List.copyOf(nextBuffer.entrySet())) if (tick>=e.getValue()) {
            Player p=Bukkit.getPlayer(e.getKey());
            if (p!=null) buffer(p); else nextBuffer.remove(e.getKey());
        }
        plugin.audit.tick();
    }
    void close() {
        for (Session s:List.copyOf(own.values())) {
            if (s.kind!=Kind.BUFFER) sample(s);
            stop(s,s.kind!=Kind.BUFFER);
        }
        nextBuffer.clear(); regular.clear(); tracks.clear();
    }
}
