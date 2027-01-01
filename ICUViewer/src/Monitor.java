package icu.view;

import com.google.gson.*;
import icu.view.mixin.Rows;
import net.minecraft.*;
import java.util.*;
import java.util.concurrent.*;

/** Only active in a real Flashback or ReplayMod session. Never sends or runs a recorded command. */
public final class Monitor {
    private static Object session;
    private static Playback playback;
    static int nestedLayers() {return playback==null?3:playback.nestedLayers();}
    private static CompletableFuture<List<JsonObject>> loading;
    private static List<JsonObject> events=List.of();
    private static final Map<Integer,Map<Integer,Cell>> pages=new TreeMap<>();
    private static final Map<Integer,Cell> bag=new TreeMap<>();
    private static final Set<class_303> owned=Collections.newSetFromMap(new IdentityHashMap<>());
    private static final Set<class_303> guides=Collections.newSetFromMap(new IdentityHashMap<>());
    private static int pos,now=-1,serial,selected,size;
    private static boolean welcomed,observed;
    private static String owner="",menu="";
    private static class_437 pending;
    private static boolean failed;
    private static final int BLUE=0x50AEFF, GREEN=0x55FF88, GREY=0xB0B3B8;
    record Cell(JsonObject event,int count) {}
    static String str(JsonObject e,String k) { return e.has(k)?e.get(k).getAsString():""; }
    static int n(JsonObject e,String k) { return e.get(k).getAsInt(); }
    static String plain(String s) { return s.replaceAll("[§\\p{Cntrl}\\u202a-\\u202e\\u2066-\\u2069]"," "); }
    static String id(JsonObject e) { return plain(str(e.getAsJsonObject("item"),"id")); }
    private static void reset(class_310 mc,boolean leaving) {
        pages.clear(); bag.clear(); pos=0; now=-1; menu=""; selected=0; size=0; pending=null; observed=false;
        if(leaving) {
            owner=""; events=List.of(); loading=null; playback=null; failed=false; welcomed=false;
            owned.addAll(guides); guides.clear();
        }
        if(!owned.isEmpty()) {
            class_338 chat=mc.field_1705.method_1743();
            if (((Rows)chat).icu$all().removeIf(owned::contains)) chat.method_1817();
            owned.clear();
        }
    }
    public static void frame(class_310 mc) {
        try {
            boolean world=mc.field_1687!=null && mc.field_1724!=null;
            if(!world && session==null) return;
            Object current=Playback.current();
            if(current!=session) {
                reset(mc,true);session=current;serial++;
            }
            // A seek or dimension transition can briefly remove the world without ending playback.
            if(current==null || !world) return;
            if(!failed && playback==null) {
                var source=new Playback(current); playback=source;
                loading=CompletableFuture.supplyAsync(()->{ try{return source.read();} catch(Exception e){throw new CompletionException(e);} });
            }
            if(loading!=null && loading.isDone()) {
                events=loading.join(); loading=null;
                if(!events.isEmpty()) owner=plain(str(events.getFirst(),"name"));
            }
            if(!welcomed && loading==null && mc.field_1755==null && mc.method_18506()==null) {
                welcomed=true; help();
            }
            if(failed || events.isEmpty()) return;
            int t=Math.max(0,playback.position());
            if(t<now) reset(mc,false);
            boolean jump=now<0 || t-now>1500; now=t;
            Deque<JsonObject> lines=new ArrayDeque<>();
            while(pos<events.size() && n(events.get(pos),"ms")<=now) {
                JsonObject e=events.get(pos++); String kind=str(e,"kind");
                if(kind.equals("etc")) {
                    int slot=n(e,"cell"); Map<Integer,Cell> page=pages.computeIfAbsent(n(e,"page"),k->new TreeMap<>());
                    if(slot==-1) {page.clear();continue;}
                    String action=str(e,"action"); int count=n(e.getAsJsonObject("item"),"count");
                    int old=page.containsKey(slot)?page.get(slot).count():0;
                    int amount=switch(action){case "initial"->count;case "add"->old+count;case "remove"->old-count;default->throw new IllegalArgumentException();};
                    if(amount<=0) page.remove(slot);else page.put(slot,new Cell(e,amount));
                    if(action.equals("initial")) continue;
                } else if(!kind.equals("cmd")) {
                    if(e.has("slot")) {
                        int slot=n(e,"slot"); if(e.get("item").isJsonNull()) bag.remove(slot);
                        else bag.put(slot,new Cell(e,n(e.getAsJsonObject("item"),"count")));
                    } else { menu=plain(str(e,"menu")); selected=n(e,"selected"); size=n(e,"size"); observed=true; }
                    continue;
                }
                lines.add(e); if(lines.size()>(jump?30:100)) lines.removeFirst();
            }
            for(JsonObject e:lines) announce(e);
            if(pending!=null) {var p=pending;pending=null;mc.method_1507(p);}
        } catch(Exception | LinkageError ex) {
            failed=true; events=List.of(); loading=null; pending=null; System.err.println("[ICUViewer] Cannot display this track: "+ex);
        }
    }
    private static class_5250 text(String value,int rgb) { return class_2561.method_43470(value).method_27694(s->s.method_36139(rgb)); }
    private static void helpLine(String cmd,String usage) {
        message(text(cmd+"  ",GREEN).method_10852(text(usage,0xE2EBF1)),true);
    }
    private static void help() {
        message(text("[ICU] 回放审查 · "+(owner.isEmpty()?"只读":owner)+"  ",BLUE)
            .method_10852(text("[ ] 可省略，玩家可填名或 UUID",GREY)),true);
        helpLine("/icuinv [玩家]","背包、装备、末影箱和当前菜单");
        helpLine("/etcinv [玩家] [页码]","无尽背包，从 1 开始；默认首个已录页");
        helpLine("/iculog","重显最近 30 条命令和存取；点 [查看] 看物品");
        helpLine("/icuhelp","重看帮助  ·  F7 预填 /etcinv");
        if(!owner.isEmpty()) helpLine("潜影盒","左键逐层打开  ·  返回上层  ·  Esc 退出全部");
        if(!owner.isEmpty()) helpLine("示例","/icuinv  或  /etcinv "+owner+" 2");
        if(failed || loading==null && events.isEmpty())
            message(text(failed?"库存轨无法读取，可继续播放回放。":"本录像未附库存轨，无法查看背包和审计记录。",0xFFBE69),true);
    }
    private static void message(class_2561 msg) {message(msg,false);}
    private static void message(class_2561 msg,boolean guide) {
        var gui=class_310.method_1551().field_1705; Rows chat=(Rows)gui.method_1743();
        var line=new class_303(gui.method_1738(),msg,null,null);
        chat.icu$display(line); chat.icu$store(line); (guide?guides:owned).add(line);
        if(guides.size()>110) guides.retainAll(chat.icu$all());
        if(owned.size()>110) owned.retainAll(chat.icu$all());
    }
    private static void announce(JsonObject e) {
        boolean change=str(e,"kind").equals("etc");
        String info=change?"第 "+n(e,"page")+" 页 · "+(str(e,"action").equals("add")?"新增 ":"移除 ")+id(e)+" ×"+n(e.getAsJsonObject("item"),"count")+"  [查看]":plain(str(e,"command"));
        var line=text(change?"[无尽背包] ":"[命令] ",BLUE);
        if(change) line.method_27694(s->s.method_10975("icu:"+serial+":"+n(e,"seq")));
        line.method_10852(text(plain(str(e,"actor"))+" ",GREEN));
        if(change && !owner.equals(str(e,"actor"))) line.method_10852(text("→ "+owner+" ",BLUE));
        message(line.method_10852(text(info,GREY)));
    }
    public static boolean click(String token) {
        if(events.isEmpty() || token==null || !token.startsWith("icu:"+serial+":"))return false;
        try {
            int index=Integer.parseInt(token.substring(token.lastIndexOf(':')+1));
            if(index>=0 && index<pos) {
                JsonObject e=events.get(index);
                if("etc".equals(str(e,"kind")) && e.has("item")) pending=InventoryScreen.change(e);
            }
        } catch(NumberFormatException ignored) {}
        return true;
    }
    public static boolean openChat() {
        if(events.isEmpty()) return false;
        pending=Inputs.chat("/etcinv "+owner+" "); return true;
    }
    public static boolean command(String input) {
        if(session==null || class_310.method_1551().field_1687==null) return false;
        try { if(Playback.current()!=session) return false; } catch(Exception | LinkageError ex) { return false; }
        String[] a=input.strip().split("\\s+"); String verb=a[0].toLowerCase(Locale.ROOT);
        if(!Set.of("/etcinv","/icuinv","/iculog","/icuhelp").contains(verb)) return false;
        if(verb.equals("/icuhelp")) {help();return true;}
        if(events.isEmpty()) {message(text(failed?"库存轨读取失败":loading==null?"这段录像没有库存轨":"库存轨载入中，请稍候",GREY));return true;}
        if(verb.equals("/iculog")) {
            if(a.length!=1) {message(text("用法 /iculog（无参数）",GREY));return true;}
            int from=pos,limit=30;while(from>0 && limit>0) { var e=events.get(--from); if(e.has("kind") && !str(e,"action").equals("initial")) limit--; }
            if(limit==30) message(text("这个时间点之前没有命令或存取记录。",GREY));
            for(int i=from;i<pos;i++) {var e=events.get(i);if(e.has("kind") && !str(e,"action").equals("initial"))announce(e);}return true;
        }
        boolean normal=verb.equals("/icuinv"); int arg=1;
        if(a.length>1 && (owner.equalsIgnoreCase(a[1]) || str(events.getFirst(),"uuid").equalsIgnoreCase(a[1]))) arg++;
        if(normal) {
            if(arg!=a.length) message(text("此镜头只录制了 "+owner,GREY));
            else if(!observed) message(text("尚未到达首个背包快照，请稍后再试。",GREY));
            else pending=InventoryScreen.bag(owner,now,bag,selected,menu,size);
            return true;
        }
        try {
            if(a.length>arg+1) throw new IllegalArgumentException();
            int page=a.length==arg?(pages.isEmpty()?1:pages.keySet().iterator().next()):Integer.parseInt(a[arg]);
            if(page<1) throw new IllegalArgumentException();
            pending=InventoryScreen.chest(owner,now,pages,page);
        } catch(IllegalArgumentException bad) { message(text("此镜头仅有 "+owner+"，用法 /etcinv [玩家名] [页码]",GREY)); }
        return true;
    }
}
