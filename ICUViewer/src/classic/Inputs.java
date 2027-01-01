package icu.view;
import net.minecraft.*;

abstract class Inputs extends class_437 {
    Inputs(class_2561 title) {super(title);}
    static class_437 chat(String command) {return new class_408(command);}
    abstract boolean press(double x,double y,int button);
    @Override public boolean method_25402(double x,double y,int button) {return press(x,y,button);}
}
