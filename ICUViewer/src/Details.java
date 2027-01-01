package icu.view;

import com.google.gson.*;
import net.minecraft.*;
import java.util.*;
import static icu.view.Monitor.*;

/** Read-only snapshot. Uses literal text, never interprets click events inside archived NBT. */
public final class Details extends Inputs {
    private record Line(String text,JsonObject event) {}
    private final String title;
    private final List<Line> entries=new ArrayList<>();
    private final List<class_5481> lines=new ArrayList<>();
    private final List<JsonObject> refs=new ArrayList<>();
    private int offset;
    private class_437 parent;
    Details backTo(class_437 screen) {parent=screen;return this;}
    private Details(String title) {super(class_2561.method_43470(title));this.title=title;}
    static Details notice(String title,String body) {var ui=new Details(title);ui.entries.add(new Line(body,null));return ui;}
    static Details item(JsonObject e) {
        var ui=new Details(id(e)+" · "+n(e,"ms")+" ms");
        if(e.has("actor")) ui.entries.add(new Line(plain(str(e,"actor"))+" · 第 "+n(e,"page")+" 页 · 格 "+(n(e,"cell")+1)+" · "+str(e,"action"),null));
        String json=new GsonBuilder().disableHtmlEscaping().setPrettyPrinting().create().toJson(e.get("item"));
        for(String part:json.split("\\n"))ui.entries.add(new Line(plain(part),null));
        ui.entries.add(new Line("—— SNBT · 该笔记录 ——",null));ui.entries.add(new Line(plain(str(e,"snbt")),null));
        return ui;
    }
    static String area(int i) {
        if(i<9)return "快捷 "+(i+1); if(i<36)return "背包 "+(i-8);
        if(i<42)return new String[]{"靴子","护腿","胸甲","头盔","副手","光标"}[i-36];
        return i<69?"末影箱 "+(i-41):"菜单 "+(i-68);
    }
    static Details slots(String title,Map<Integer,Cell> cells,boolean normal) {
        Details ui=new Details(title);
        if(cells.isEmpty()) ui.entries.add(new Line("此时已观察的物品槽为空。",null));
        for(var pair:cells.entrySet()) {int i=pair.getKey();var c=pair.getValue();
            String label=normal?area(i):"格 "+(i+1);
            ui.entries.add(new Line(label+"   "+id(c.event())+" ×"+c.count()+"   ›",c.event()));
        }
        return ui;
    }
    @Override protected void method_25426() {
        lines.clear();refs.clear();
        for(Line e:entries) {
            var parts=field_22793.method_1728(class_2561.method_43470(e.text()),Math.max(40,field_22789-52));
            lines.addAll(parts); for(var p:parts) refs.add(e.event());
        }
        clamp();
    }
    private int count() {return Math.max(1,(field_22790-78)/12);}
    private void clamp() {offset=Math.min(Math.max(0,offset),Math.max(0,lines.size()-count()));}
    @Override public boolean method_25421(){return false;}
    @Override public void method_25419(){field_22787.method_1507(parent);}
    @Override public boolean method_25401(double x,double y,double dx,double dy){offset-=(int)Math.signum(dy)*3;clamp();return true;}
    @Override public boolean press(double x,double y,int button){
        if(button!=0) return false;
        if(y>=field_22790-31){method_25419();return true;}
        int i=offset+(int)((y-40)/12);
        if(y>=40 && i<refs.size() && i<offset+count() && refs.get(i)!=null){
            var next=item(refs.get(i));next.parent=this;field_22787.method_1507(next);return true;
        }return false;
    }
    @Override public void method_25394(class_332 g,int mx,int my,float dt) {
        int w=field_22789,h=field_22790; g.method_25294(12,9,w-12,h-9,0xF4142433);
        g.method_25294(13,10,w-13,32,0xFF203E57);
        g.method_51433(field_22793,field_22793.method_27523(title,w-44),22,17,0xFF81DCFF,false);
        for(int j=0;j<count() && offset+j<lines.size();j++){
            int i=j+offset,y=40+12*j;boolean link=refs.get(i)!=null;
            if(link && my>=y && my<y+12)g.method_25294(18,y-2,w-18,y+10,0xFF274961);
            g.method_51430(field_22793,lines.get(i),23,y,link?0xFF91F2C1:0xFFD7E5F0,false);
        }
        if(parent instanceof InventoryScreen) {
            g.method_25294(18,h-31,94,h-12,my>=h-31 && mx>=18 && mx<94?0xFF357561:0xFF254F50);
            g.method_51433(field_22793,"返回物品视图",25,h-25,0xFFBDF5DD,false);
        } else g.method_51433(field_22793,"‹ 返回  Esc",22,h-24,0xFFA5BFD0,false);
        g.method_51433(field_22793,"滚轮翻阅   ·   "+Math.min(offset+count(),lines.size())+" / "+lines.size(),109,h-24,0xFFA5BFD0,false);
    }
}
