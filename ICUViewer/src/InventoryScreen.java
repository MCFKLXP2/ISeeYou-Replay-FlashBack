package icu.view;

import com.google.gson.JsonObject;
import net.minecraft.*;
import java.util.*;
import static icu.view.Monitor.*;

/** Frozen, read-only inventory. No handler, packet sender, real container or game inventory. */
public final class InventoryScreen extends Inputs {
    private enum Mode { BAG, ETC, CHANGE, INSIDE }
    private record Tile(int x,int y,String label,JsonObject evidence,class_1799 stack) {}
    private record Button(int x,int y,int w,String label,boolean active,Runnable action) {}
    private static final int W=226,H=204,GRID=(W-9*18)/2;
    private static final int INK=0xFF303239, MUTE=0xFF535459;
    private final Mode mode;
    private final String player,clock;
    private final List<Tile> tiles=new ArrayList<>();
    private final List<Button> buttons=new ArrayList<>();
    private final Set<Tile> broken=new HashSet<>();
    private Map<Integer,Cell> cells=Map.of();
    private final NavigableMap<Integer,Map<Integer,Cell>> pages=new TreeMap<>();
    private final Map<Cell,class_1799> decoded=new IdentityHashMap<>();
    private InventoryScreen parent;
    private List<class_1799> children;
    private JsonObject evidence;
    private String menu="",heading="",hint="";
    private final int limit=nestedLayers();
    private int selected,size,page,tab,slice,depth;
    private String trail="",boxName="";
    private boolean compact(){return mode==Mode.INSIDE && children.size()<=27;}
    private int shiftX(){return compact()?(depth-2)*10:0;}
    private int shiftY(){return compact()?(depth-2)*23:0;}
    private int left(){return (field_22789-W)/2+shiftX();}
    private int top(){return (field_22790-H)/2+shiftY();}
    private InventoryScreen(Mode mode,String player,int ms) {
        super(class_2561.method_43470("ICU · "+player));
        this.mode=mode;this.player=player;
        clock=String.format(Locale.ROOT,"%02d:%02d:%02d",ms/3600000,ms/60000%60,ms/1000%60);
    }
    static InventoryScreen bag(String owner,int ms,Map<Integer,Cell> bag,int selected,String menu,int size) {
        var ui=new InventoryScreen(Mode.BAG,owner,ms);
        ui.cells=new TreeMap<>(bag);ui.selected=selected;ui.menu=menu;ui.size=Math.max(0,Math.min(512,size));
        return ui;
    }
    static InventoryScreen chest(String owner,int ms,Map<Integer,Map<Integer,Cell>> pages,int page) {
        var ui=new InventoryScreen(Mode.ETC,owner,ms);
        pages.forEach((p,slots)->ui.pages.put(p,new TreeMap<>(slots)));ui.page=page;return ui;
    }
    static InventoryScreen change(JsonObject e) {
        var ui=new InventoryScreen(Mode.CHANGE,plain(str(e,"name")),n(e,"ms"));
        ui.evidence=e;ui.cells=Map.of(0,new Cell(e,n(e.getAsJsonObject("item"),"count")));return ui;
    }
    private void open(class_437 screen){field_22787.method_1507(screen);}
    private void audit() {
        Details list;
        if(evidence!=null) list=Details.item(evidence);
        else if(mode==Mode.ETC && !pages.containsKey(page)) list=Details.notice(heading,"截至当前未观察到这一页，不能判为空页。已观察："+pages.keySet());
        else list=Details.slots(player+" · "+(mode==Mode.BAG?"背包 / 快捷 "+(selected+1)+" / "+menu:heading),cells,mode==Mode.BAG);
        open(list.backTo(this));
    }
    private void tile(int slot,int x,int y) {
        Cell c=cells.get(slot);
        if(c!=null && !decoded.containsKey(c)) decoded.put(c,ReplayItems.decode(c));
        tiles.add(new Tile(x,y,mode==Mode.BAG?Details.area(slot):"格 "+(slot+1),c==null?null:c.event(),decoded.get(c)));
    }
    private void grid(int first,int count,int y) {
        for(int i=0;i<count;i++) tile(first+i,GRID+18*(i%9),y+18*(i/9));
    }
    private void button(int x,int y,int w,String label,boolean active,Runnable action) {
        buttons.add(new Button(x,y,w,label,active,action));
    }
    private void turn(int count) {
        int n=Math.max(1,(count+53)/54);
        hint="第 "+(slice+1)+" / "+n+" 屏";
        if(n>1) {
            button(12,160,56,"上一屏",false,slice==0?null:()->{slice--;layout();});
            button(W-68,160,56,"下一屏",false,slice+1==n?null:()->{slice++;layout();});
        }
    }
    private void layout() {
        tiles.clear();buttons.clear();broken.clear();hint="";
        if(compact()){
            button(23,142,60,"原始记录",false,this::audit);
            button(143,142,60,"返回上层",false,()->open(parent));
        } else {
            button(9,180,85,"审计视图",false,this::audit);
            button(W-67,180,58,parent==null?"关闭":"返回上层",false,()->open(parent));
        }
        switch(mode) {
            case BAG -> {
                heading="物品栏";
                String[] names={"随身物品","末影箱","当前菜单"};
                for(int i=0;i<3;i++){int index=i;button(10+69*i,26,67,names[i],tab==i,()->{tab=index;slice=0;layout();});}
                if(tab==0) {
                    for(int i=0;i<6;i++) tile(i<4?39-i:36+i,24+32*i,61);
                    grid(9,27,94);grid(0,9,157);
                } else if(tab==1) {
                    grid(42,27,83);hint="末影箱  ·  27 格";
                } else {
                    grid(69+slice*54,Math.min(54,size-slice*54),49);turn(size);
                    if(size<=54) hint=menu+"  ·  "+size+" 格";
                }
            }
            case ETC -> {
                heading="无尽背包";
                cells=pages.getOrDefault(page,Map.of());
                if(pages.containsKey(page)) grid(0,45,51);
                else hint="尚未观察到此页，不代表空页";
                Integer prev=pages.lowerKey(page),next=pages.higherKey(page);
                button(10,158,64,prev==null?"上一页":"← 第 "+prev+" 页",false,prev==null?null:()->{page=prev;layout();});
                button(W-74,158,64,next==null?"下一页":"第 "+next+" 页 →",false,next==null?null:()->{page=next;layout();});
            }
            case CHANGE -> {
                heading="存取记录";tile(0,GRID+72,72);
                hint="第 "+n(evidence,"page")+" 页  ·  格 "+(n(evidence,"cell")+1)+"  ·  本次"+
                    ("add".equals(str(evidence,"action"))?"新增":"移除")+" ×"+cells.get(0).count();
            }
            case INSIDE -> {
                heading="第 "+depth+" / "+limit+" 层";
                int count=Math.max(27,9*((children.size()+8)/9));
                for(int j=0;j<Math.min(54,count-54*slice);j++){
                    int slot=slice*54+j;var child=slot<children.size()?children.get(slot):null;
                    if(child!=null && child.method_7960()) child=null;
                    tiles.add(new Tile(GRID+18*(j%9),(compact()?62:46)+18*(j/9),"格 "+(slot+1),child==null?null:evidence,child));
                }
                turn(count);
                if(count<=54) hint=tiles.stream().noneMatch(t->t.stack!=null)?"本层未录到物品":depth==limit?"已到录制上限，更深内容未保存":"左键打开下一层  ·  右键查看原始记录";
            }
        }
    }
    @Override protected void method_25426(){layout();}
    @Override public boolean method_25421(){return false;}
    @Override public void method_25419(){open(null);}
    private static boolean hit(double x,double y,int u,int v,int width){
        return x>=u && x<u+width && y>=v && y<v+18;
    }
    @Override public boolean press(double mx,double my,int button) {
        double x=mx-left(),y=my-top();
        if(button==0) for(Button b:buttons) if(hit(x,y,b.x,b.y,b.w)) {
            if(b.action!=null) b.action.run();return true;
        }
        if(button!=0 && button!=1) return false;
        for(Tile t:tiles) if(t.evidence!=null && hit(x,y,t.x,t.y,18)) {
            if(button==0 && t.stack!=null) {
                var container=NativeTags.container(t.stack);
                String key=ReplayItems.key(t.stack);
                boolean box=key.equals("minecraft:shulker_box") || key.endsWith("_shulker_box");
                if(container!=null || box) {
                    if(depth>=limit) {
                        hint="更深内容未录制，不代表空盒";return true;
                    }
                    var ui=new InventoryScreen(Mode.INSIDE,player,n(t.evidence,"ms"));
                    ui.evidence=t.evidence;ui.parent=this;ui.depth=depth+1;
                    ui.trail=trail.isEmpty()?t.label:trail+" › "+t.label;
                    ui.boxName=box?"潜影盒":"容器";
                    try {
                        ui.boxName=plain(t.stack.method_7964().getString());
                        ui.children=container==null?List.of():container.method_57489().toList();
                    } catch(RuntimeException | LinkageError | StackOverflowError badItem) {
                        open(Details.item(t.evidence).backTo(this));return true;
                    }
                    open(ui);return true;
                }
            }
            open(Details.item(t.evidence).backTo(this));return true;
        }
        return parent!=null;
    }
    private void box(class_332 g,int x,int y,int w,int h,int color){
        g.method_25294(left()+x,top()+y,left()+x+w,top()+y+h,color);
    }
    private void label(class_332 g,String text,int center,int y,int max,int color) {
        String clipped=field_22793.method_27523(text,max);
        g.method_51433(field_22793,clipped,left()+center-field_22793.method_1727(clipped)/2,top()+y,color,false);
    }
    private void drawButton(class_332 g,Button b,int x,int y){
        boolean on=b.action!=null,hover=on && hit(x,y,b.x,b.y,b.w);
        box(g,b.x,b.y,b.w,18,hover?0xFFFFFFFF:0xFF222429);
        box(g,b.x+1,b.y+1,b.w-2,16,b.active?0xFF214D53:0xFF46464C);
        box(g,b.x+1,b.y+1,b.w-2,14,b.active?0xFF34696C:hover?0xFF6876A0:on?0xFF696B72:0xFF808084);
        box(g,b.x+1,b.y+1,b.w-2,1,b.active?0xFF77D8BB:0xFF9FA0A5);
        String clipped=field_22793.method_27523(b.label,b.w-4);
        g.method_51433(field_22793,clipped,left()+b.x+(b.w-field_22793.method_1727(clipped))/2,top()+b.y+5,on?0xFFFFFFFF:0xFFA9A9AD,true);
    }
    private void drawItem(class_332 g,Tile t,boolean hover) {
        if(mode==Mode.BAG && tab==0 && t.y==157 && t.x==GRID+18*selected) {
            box(g,t.x-2,t.y-2,22,22,0xFF235550);box(g,t.x-1,t.y-1,20,20,0xFF75E9BF);
        }
        box(g,t.x,t.y,18,18,0xFFFFFFFF);box(g,t.x,t.y,17,17,0xFF373737);
        box(g,t.x+1,t.y+1,16,16,hover?0xFFADB2B3:0xFF8B8B8B);
        if(t.evidence==null) return;
        if(t.stack!=null && !broken.contains(t)) {
            try {
                int tx=left()+t.x+1,ty=top()+t.y+1;
                g.method_51427(t.stack,tx,ty);g.method_51431(field_22793,t.stack,tx,ty);return;
            } catch(RuntimeException | LinkageError | StackOverflowError error) { broken.add(t); }
        }
        box(g,t.x+1,t.y+1,16,16,0xFF773E2F);label(g,"?",t.x+9,t.y+5,16,0xFFFFE4A9);
    }
    private void tooltip(class_332 g,Tile t,int mx,int my) {
        if(t.stack!=null && !broken.contains(t)) {
            try { g.method_51446(field_22793,t.stack,mx,my);return; }
            catch(RuntimeException | LinkageError | StackOverflowError bad){broken.add(t);}
        }
        String name=t.label+(t.evidence==null?"":" · "+id(t.evidence)+" · 解析失败，点击查看记录");
        g.method_51438(field_22793,class_2561.method_43470(field_22793.method_27523(name,field_22789-26)),mx,my);
    }
    @Override public void method_25394(class_332 g,int mx,int my,float dt) {
        drawLayer(g,mx,my,true);
    }
    private void drawLayer(class_332 g,int mx,int my,boolean active) {
        // Only the top screen handles input and hover. Paint frozen parents, never their tooltips.
        if(parent!=null){
            parent.field_22789=field_22789;parent.field_22790=field_22790;
            parent.drawLayer(g,-10000,-10000,false);
        }
        int x=mx-left(),y=my-top();
        g.method_25294(0,0,field_22789,field_22790,parent==null?0x8E090C12:0x70080A10);
        if(compact()) {
            box(g,17,35,198,140,0x63000000);
            box(g,14,32,198,140,0xFF171718);
            box(g,15,33,196,138,0xFF555555);box(g,15,33,194,136,0xFFFFFFFF);box(g,17,35,192,132,0xFFC6C6C6);
            box(g,20,38,56,15,0xFF295958);
            label(g,heading,48,41,54,0xFFF2FFFF);label(g,boxName,140,41,118,INK);
            label(g,hint,W/2,124,184,depth==limit?0xFF763907:MUTE);
            label(g,"Esc 退出",113,147,55,MUTE);
        } else {
            drawBase(g);
        }
        for(Button b:buttons) drawButton(g,b,x,y);
        Tile over=null;
        for(Tile t:tiles) {
            boolean hover=active && hit(x,y,t.x,t.y,18);if(hover) over=t;drawItem(g,t,hover);
        }
        if(!active) return;
        int footerY=(field_22790+H)/2+5;
        if(footerY+10<=field_22790) {
            String footer=mode==Mode.INSIDE?player+"  ·  "+trail+"  ·  "+clock:over!=null && over.evidence!=null?(over.label+"  ·  左键查看  /  右键原始记录"):"只读快照  ·  左键打开潜影盒  ·  Esc 退出";
            g.method_25300(field_22793,field_22793.method_27523(footer,field_22789-10),field_22789/2,footerY,0xFFFFFFFF);
        }
        if(over!=null && over.evidence!=null) tooltip(g,over,mx,my);
    }
    private void drawBase(class_332 g) {
        box(g,0,0,W,H,0xFF171718);
        box(g,1,1,W-2,H-2,0xFF555555);box(g,1,1,W-4,H-4,0xFFFFFFFF);box(g,3,3,W-6,H-6,0xFFC6C6C6);
        label(g,heading,54,11,95,INK);label(g,player,158,11,112,MUTE);
        if(mode==Mode.BAG && tab==0){
            String[] gear={"头盔","胸甲","护腿","靴子","副手","光标"};
            for(int i=0;i<6;i++) label(g,gear[i],33+32*i,49,31,MUTE);
            label(g,"背包",GRID+11,83,35,INK);
        } else if(mode==Mode.ETC) {
            label(g,"第 "+page+" 页",W/2,32,W-18,INK);
            if(!pages.containsKey(page)) label(g,hint,W/2,90,210,0xFF853D14);
            label(g,"已录 "+pages.size()+" 页",W/2,163,72,MUTE);
        } else if(mode==Mode.CHANGE) {
            label(g,plain(str(evidence,"actor"))+" → "+player,W/2,39,206,INK);
            label(g,hint,W/2,106,209,INK);label(g,"本笔变动，不是格内余额",W/2,126,206,MUTE);
        } else if(!hint.isEmpty()) label(g,hint,W/2,164,buttons.size()>4?85:204,MUTE);
        label(g,clock,127,185,61,MUTE);
    }
}
