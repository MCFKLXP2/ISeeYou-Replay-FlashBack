package icu.view.mixin;
import icu.view.Monitor;
import net.minecraft.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.*;
@Mixin(value=class_437.class,remap=false)
abstract class Local {
    @Inject(method="method_25430(Lnet/minecraft/class_2583;)Z",at=@At("HEAD"),cancellable=true)
    private void icu$click(class_2583 style,CallbackInfoReturnable<Boolean> ci) {
        if (style!=null && Monitor.click(style.method_10955())) ci.setReturnValue(true);
    }
}
