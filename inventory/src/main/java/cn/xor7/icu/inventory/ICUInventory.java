package cn.xor7.icu.inventory;

import java.util.*;
import java.util.logging.Level;
import org.bukkit.Bukkit;
import org.bukkit.Location;
import org.bukkit.command.*;
import org.bukkit.entity.Player;
import org.bukkit.event.*;
import org.bukkit.event.player.PlayerJoinEvent;
import org.bukkit.event.player.PlayerQuitEvent;
import org.bukkit.plugin.java.JavaPlugin;
import org.bukkit.scheduler.BukkitTask;
import org.leavesmc.leaves.entity.photographer.Photographer;

/** One enable cycle owns one camera registry, one tick task and one set of listeners. */
public final class ICUInventory extends JavaPlugin implements Listener {
    int protocol;
    volatile RecordingConfig config;
    ReplayFormats formats;
    AuditLog audit;
    private Cameras cameras;
    private Alerts alerts;
    private BukkitTask retention;

    @Override public void onEnable() {
        protocol=Bukkit.getUnsafe().getProtocolVersion();
        if (protocol < 767 || protocol > 774) throw new IllegalStateException("Unknown protocol: "+protocol);
        if (Bukkit.getPluginManager().isPluginEnabled("ICUInventory"))
            throw new IllegalStateException("Remove the old ICUInventory addon before starting ISeeYou 2.2");
        formats=new ReplayFormats(this,protocol);
        cameras=new Cameras(this);
        audit=new AuditLog(this,cameras.tracks.values());
        alerts=new Alerts(this);
        Bukkit.getPluginManager().registerEvents(this,this);
        Bukkit.getPluginManager().registerEvents(audit,this);
        Bukkit.getPluginManager().registerEvents(alerts,this);
        Bukkit.getScheduler().runTaskTimer(this,()->{ if (config!=null) cameras.pulse(); },1,1);
        reload(null);
    }

    private void reload(CommandSender sender) {
        final RecordingConfig next;
        final ReplayFormats.Settings settings;
        try {
            next=RecordingConfig.read(this);
            settings=formats.readSettings();
        } catch (IllegalArgumentException ex) {
            String msg="ICU 配置重载失败，"+(config==null?"尚未启用录制，修正后执行 /icu reload":"保留原配置")+"："+ex.getMessage();
            getLogger().warning(msg);
            if (sender!=null && !(sender instanceof ConsoleCommandSender)) sender.sendMessage("§c"+msg);
            return;
        }
        RecordingConfig old=config;
        formats.apply(settings);
        config=next;
        if (next.deleteTmp()) getLogger().warning("delete-tmp-file-on-load ignored: never delete active or recoverable tmp recordings");
        if (retention!=null) { retention.cancel(); retention=null; }
        if (next.cleanup()) retention=Bukkit.getScheduler().runTaskTimer(this,()->formats.expire(next),1,72000L*next.hours());
        alerts.refresh();
        cameras.apply(old);
        String msg="ICU 配置已生效：format="+settings.format()+", commands="+settings.commands()+", eternal="+settings.chests()
            +", instant="+next.instant()+", cameras="+cameras.names().size();
        getLogger().info(msg);
        if (sender!=null && !(sender instanceof ConsoleCommandSender)) sender.sendMessage("§a"+msg);
    }
    @EventHandler(priority=EventPriority.MONITOR)
    public void join(PlayerJoinEvent event) { if (config!=null) cameras.join(event.getPlayer()); }
    @EventHandler(priority=EventPriority.HIGH)
    public void quit(PlayerQuitEvent event) { if (config!=null) cameras.quit(event.getPlayer()); }
    void suspicious(UUID uuid) { if (config!=null) cameras.alert(uuid); }

    @Override public void onDisable() {
        Bukkit.getScheduler().cancelTasks(this);
        HandlerList.unregisterAll((org.bukkit.plugin.Plugin)this);
        retention=null;
        try {
            if (alerts!=null) alerts.close();
            if (audit!=null) audit.close();
        } finally {
            try { if (cameras!=null) cameras.close(); }
            finally {
                if (formats!=null) formats.shutdown();
                alerts=null; audit=null; cameras=null; formats=null; config=null;
                PaperProviders.onDisable(this);
            }
        }
    }

    @Override public boolean onCommand(CommandSender sender,Command cmd,String label,String[] args) {
        String key=cmd.getName().toLowerCase(Locale.ROOT);
        if (key.equals("icutrack") && !(sender instanceof ConsoleCommandSender)) return reply(sender,"仅服务端控制台可用");
        if (key.equals("icu") || key.equals("icutrack")) {
            if (args.length==1 && args[0].equalsIgnoreCase("reload")) { reload(sender); return true; }
            if (key.equals("icu")) return false;
        }
        if (config==null) return reply(sender,"请先修正配置并执行 /icu reload");
        if (key.equals("instantreplay")) {
            if (args.length>1) return false;
            if (!config.instant()) return reply(sender,"即时回放未开启");
            if (args.length==1 && !sender.hasPermission("icu.instantreplay.player")) return reply(sender,"无权保存其他玩家的即时回放");
            Player p=args.length==1 ? Bukkit.getPlayerExact(args[0]) : sender instanceof Player who ? who : null;
            if (p==null) return reply(sender,"请指定在线玩家");
            long seconds=cameras.saveInstant(p);
            return reply(sender,seconds<0?"暂无回放":"正在保存 "+p.getName()+" 的即时回放，约 "+seconds+" 秒");
        }
        if (args.length==0) return false;
        String op=args[0].toLowerCase(Locale.ROOT);
        if (key.equals("icutrack")) {
            if (op.equals("start") && args.length==3) {
                Player p=Bukkit.getPlayerExact(args[1]);
                return p!=null && !(p instanceof Photographer) && cameras.manual(args[2],p,p.getLocation());
            }
            return op.equals("stop") && args.length==2 && cameras.remove(args[1],true);
        }
        if (!Set.of("list","remove","create").contains(op)) return false;
        if (!sender.hasPermission("icu.photographer."+op)) return reply(sender,"权限不足");
        if (op.equals("list") && args.length==1) {
            var names=cameras.names();
            return reply(sender,"ICU Photographers ("+names.size()+"): "+String.join(", ",names));
        }
        if (op.equals("remove") && args.length==2) return reply(sender,cameras.remove(args[1],false)?"已停录并保存":"不是 ICU 的镜头或镜头不存在");
        if (!op.equals("create") || (args.length!=2 && args.length!=5 && args.length!=6)) return false;
        if (!args[1].matches("[A-Za-z0-9_]{4,16}")) return reply(sender,"镜头名限 4–16 位字母、数字、下划线");
        Location loc=sender instanceof Player p?p.getLocation():new Location(Bukkit.getWorlds().getFirst(),0,0,0);
        if (args.length==2 && !(sender instanceof Player)) return false;
        if (args.length>=5) try {
            if (args.length==6) {
                var world=Bukkit.getWorld(args[5]);
                if (world==null) return reply(sender,"未找到该世界");
                loc.setWorld(world);
            }
            loc.setX(coord(args[2],loc.getX())); loc.setY(coord(args[3],loc.getY())); loc.setZ(coord(args[4],loc.getZ()));
            loc.checkFinite();
        } catch (IllegalArgumentException ex) { return reply(sender,"坐标不合法"); }
        return reply(sender,cameras.manual(args[1],null,loc)?"已创建镜头 "+args[1]:"无法创建镜头，请检查名称与日志");
    }
    private static double coord(String s,double base) {
        return s.equals("~")?base:s.startsWith("~")?base+Double.parseDouble(s.substring(1)):Double.parseDouble(s);
    }
    private static boolean reply(CommandSender sender,String message) { sender.sendMessage(message); return true; }
    @Override public List<String> onTabComplete(CommandSender sender,Command cmd,String label,String[] args) {
        List<String> choices=switch(cmd.getName().toLowerCase(Locale.ROOT)) {
            case "icu" -> args.length==1?List.of("reload"):List.of();
            case "photographer" -> args.length==1 ? List.of("list","create","remove").stream()
                .filter(op->sender.hasPermission("icu.photographer."+op)).toList()
                : args.length==2 && args[0].equalsIgnoreCase("remove") && sender.hasPermission("icu.photographer.remove") ? cameras.names():List.of();
            case "instantreplay" -> args.length==1 && sender.hasPermission("icu.instantreplay.player") ? Bukkit.getOnlinePlayers().stream()
                .filter(p->!(sender instanceof Player who) || who.canSee(p)).map(Player::getName).toList():List.of();
            default -> List.of();
        };
        return choices.stream().filter(s->s.regionMatches(true,0,args[args.length-1],0,args[args.length-1].length())).toList();
    }
}
