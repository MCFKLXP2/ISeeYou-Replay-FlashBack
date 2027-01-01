package icu.view;
import net.minecraft.*;

abstract class Inputs extends class_437 {
    Inputs(class_2561 title) {super(title);}
    static class_437 chat(String command) {return new class_408(command,false);}
    abstract boolean press(double x,double y,int button);
    @Override public boolean method_25402(class_11909 click,boolean twice) {return press(click.comp_4798(),click.comp_4799(),click.method_74245());}
}
