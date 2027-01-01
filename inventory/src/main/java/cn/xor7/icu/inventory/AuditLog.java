package cn.xor7.icu.inventory;

import java.util.*;
import org.bukkit.entity.Player;
import org.bukkit.inventory.ItemStack;
import org.bukkit.event.*;
import org.bukkit.event.player.PlayerCommandPreprocessEvent;
import com.google.gson.JsonObject;

/** Only the recorded owner's cameras receive events. This listener never dispatches a command. */
final class AuditLog implements Listener {
    private static AuditLog instance;
    private final ICUInventory plugin;
    private final Collection<InventoryTrack> tracks;
    private final EternalHook hook;
    private InventoryTrack seeding;
    private final Set<InventoryTrack> fresh = new HashSet<>();
    private static final Set<String> PRIVATE = Set.of("l","login","log","register","reg","rlogin","changepassword","changepass","cpw","changepw","unregister","unreg","2fa","totp","otp","auth","authme","password","pass","pin","token","captcha","verify","recover","resetpassword","email","link","premium","code","bind");
    AuditLog(ICUInventory plugin, Collection<InventoryTrack> tracks) {
        this.plugin=plugin; this.tracks=tracks; instance=this;
        hook=new EternalHook(plugin);
    }
    void close() {
        try { hook.close(); } finally { fresh.clear(); if (instance==this) instance=null; }
    }
    void attached(InventoryTrack track) { fresh.add(track); }
    void tick() {
        Map<UUID,Player> targets=new HashMap<>();
        if (plugin.formats.settings.chests()) for (var t:tracks) {
            if (live(t)) targets.put(t.target.getUniqueId(), t.target);
            else fresh.add(t);
        }
        fresh.retainAll(tracks);
        // Re-seed newly attached cameras BEFORE observing this tick. Newly seen pages will follow normally.
        try {
            for (var t:fresh) if (live(t) && targets.containsKey(t.target.getUniqueId())) {
                seeding=t; hook.seed(t.target.getUniqueId());
            }
        } finally { seeding=null; }
        fresh.removeIf(AuditLog::live);
        hook.tick(targets.values());
    }
    private static boolean live(InventoryTrack t) {
        try { return t.file.active(); } catch (Exception ex) { return false; }
    }
    static void chest(UUID owner,String actor,int page,int slot,String action,ItemStack stack) {
        AuditLog log=instance;
        if (log==null || !log.plugin.formats.settings.chests()) return;
        for (var t:log.tracks) {
            if ((log.seeding!=null && log.seeding!=t) || !t.target.getUniqueId().equals(owner) || !live(t)) continue;
            try {
                JsonObject e=t.event(); e.addProperty("kind","etc"); e.addProperty("actor",actor==null?"未知":actor);
                e.addProperty("page",page); e.addProperty("cell",slot); e.addProperty("action",action);
                if (stack!=null) InventoryTrack.item(e,stack);
                t.file.append(e);
            } catch (Exception | LinkageError ex) { log.error(t,ex); }
        }
    }
    private void error(InventoryTrack t,Throwable ex) {
        t.file.flag(); plugin.getLogger().log(java.util.logging.Level.SEVERE,"Replay event write failed",ex);
    }
    private String safe(String input) {
        String raw=input.strip().replaceAll("[\\p{Cntrl}§]"," ");
        String name=raw.split("\\s+",2)[0];
        String key=name.substring(Math.max(name.lastIndexOf(':'),name.lastIndexOf('/'))+1).toLowerCase(Locale.ROOT);
        if (PRIVATE.contains(key) || plugin.formats.settings.secret().contains(key) ||
            key.matches(".*(password|secret|token|login|register|2fa|captcha|passwd|auth).*")) return name+" [已隐藏参数]";
        if (raw.contains("custom_data") || raw.contains("{") || raw.contains("[") ||
            raw.toLowerCase(Locale.ROOT).matches(".*(?:\\s|:|/)(?:password|token|pin|login|register|auth|l|reg|2fa|changepass)\\s+.*")) return name+" [已隐藏参数]";
        return raw;
    }
    @EventHandler(priority=EventPriority.MONITOR,ignoreCancelled=true)
    public void command(PlayerCommandPreprocessEvent event) {
        if (plugin.config==null || !plugin.formats.settings.commands()) return;
        for (var t:tracks) if (t.target==event.getPlayer() && live(t)) {
            try {
                JsonObject e=t.event(); e.addProperty("kind","cmd");
                e.addProperty("actor",t.target.getName()); e.addProperty("command",safe(event.getMessage())); t.file.append(e);
            } catch (Exception ex) { error(t,ex); }
        }
    }
}
