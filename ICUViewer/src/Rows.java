package icu.view.mixin;
import java.util.List;
import net.minecraft.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.*;
@Mixin(value=class_338.class,remap=false)
public interface Rows {
    @Accessor("field_2061") List<class_303> icu$all();
    @Invoker("method_1815") void icu$display(class_303 row);
    @Invoker("method_58744") void icu$store(class_303 row);
}
