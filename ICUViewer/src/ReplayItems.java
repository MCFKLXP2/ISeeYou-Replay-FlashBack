package icu.view;

import net.minecraft.*;
import static icu.view.Monitor.*;

/** Decode a detached stack with the active replay’s registries, never the real player inventory. */
final class ReplayItems {
    static class_1799 decode(Cell cell) {
        try {
            String raw=str(cell.event(),"snbt");
            if(raw.isEmpty() || raw.length()>2*1024*1024 || cell.count()<1) return null;
            var tag=NativeTags.parse(raw);
            // The persistent codec only accepts counts 1..99. ETC records a delta, not the balance.
            tag.method_10569("count",1);
            var connection=class_310.method_1551().method_1562();
            if(connection==null) return null;
            var ops=class_6903.method_46632(class_2509.field_11560,connection.method_29091());
            var stack=class_1799.field_24671.parse(ops,tag).result().orElse(null);
            if(stack==null || stack.method_7960() || !key(stack).equals(id(cell.event()))) return null;
            stack.method_7939(cell.count());
            return stack;
        } catch(Exception | LinkageError | StackOverflowError badItem) {
            // Unknown registry entry, old component format or damaged SNBT: keep the evidence accessible.
            return null;
        }
    }
    static String key(class_1799 stack) {
        return class_7923.field_41178.method_10221(stack.method_7909()).toString();
    }
}
