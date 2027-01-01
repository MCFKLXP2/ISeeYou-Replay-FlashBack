package icu.view.mixin;
import icu.view.Monitor;
import net.minecraft.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.*;
@Mixin(value=class_310.class,remap=false)
abstract class Frame {
    @Inject(method="method_1523(Z)V",at=@At("HEAD"))
    private void icu$frame(boolean render,CallbackInfo ci) { Monitor.frame((class_310)(Object)this); }
}
