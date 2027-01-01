package cn.xor7.icu.inventory;

import java.util.*;
import org.bukkit.Bukkit;
import org.bukkit.entity.Player;
import org.bukkit.event.*;
import org.bukkit.plugin.Plugin;
import org.bukkit.event.server.PluginDisableEvent;
import org.bukkit.event.server.PluginEnableEvent;

/** Keep the original seven alert sources optional. Bind to the active plugin instance only. */
final class Alerts implements Listener {
    private record Source(String key,String plugin,String event) {}
    private static final List<Source> SOURCES = List.of(
        new Source("grim","GrimAC","ac.grim.grimac.api.event.events.FlagEvent"),
        new Source("light-anti-cheat","LightAntiCheat","me.vekster.lightanticheat.api.event.LACViolationEvent"),
        new Source("matrix","Matrix","me.rerere.matrix.api.events.PlayerViolationEvent"),
        new Source("negativity","Negativity","com.elikill58.negativity.api.events.negativity.PlayerCheatAlertEvent"),
        new Source("spartan","Spartan","me.vagdedes.spartan.api.PlayerViolationEvent"),
        new Source("themis","Themis","com.gmail.olexorus.themis.api.ActionEvent"),
        new Source("vulcan","Vulcan","me.frep.vulcan.api.event.VulcanPunishEvent"));
    private final ICUInventory owner;
    private final Map<Plugin,Listener> bindings=new HashMap<>();
    Alerts(ICUInventory owner) { this.owner=owner; }
    void refresh() {
        close();
        for (Source s:SOURCES) {
            Plugin p=Bukkit.getPluginManager().getPlugin(s.plugin);
            if (p!=null && p.isEnabled()) bind(s,p);
        }
    }
    @EventHandler public void enabled(PluginEnableEvent e) {
        for (Source s:SOURCES) if (s.plugin.equalsIgnoreCase(e.getPlugin().getName())) bind(s,e.getPlugin());
    }
    @EventHandler public void disabled(PluginDisableEvent e) {
        Listener l=bindings.remove(e.getPlugin());
        if (l!=null) HandlerList.unregisterAll(l);
    }
    private void bind(Source s,Plugin p) {
        if (owner.config==null || !owner.config.alerts().contains(s.key) || bindings.containsKey(p)) return;
        try {
            Class<? extends Event> type=p.getClass().getClassLoader().loadClass(s.event).asSubclass(Event.class);
            var getter=type.getMethod("getPlayer");
            Listener marker=new Listener() {};
            Bukkit.getPluginManager().registerEvent(type,marker,EventPriority.NORMAL,(listener,event)->{
                if (!type.isInstance(event) || !owner.isEnabled()) return;
                try {
                    Object player=getter.invoke(event);
                    if (player==null) return;
                    UUID uuid=player instanceof Player b ? b.getUniqueId() : (UUID)getter.getReturnType().getMethod("getUniqueId").invoke(player);
                    Bukkit.getScheduler().runTask(owner,()->{
                        if (bindings.get(p)==marker) owner.suspicious(uuid);
                    });
                } catch (ReflectiveOperationException | RuntimeException ex) { throw new EventException(ex); }
            },owner);
            bindings.put(p,marker);
        } catch (ReflectiveOperationException | RuntimeException | LinkageError ex) {
            owner.getLogger().warning("Cannot bind "+s.plugin+": "+ex);
        }
    }
    void close() {
        bindings.values().forEach(HandlerList::unregisterAll);
        bindings.clear();
    }
}
