package icu.view.mixin;
import icu.view.Monitor;
import net.minecraft.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.*;
@Mixin(value=class_309.class,remap=false)
abstract class Keys {
    @Inject(method="method_1466(JIIII)V",at=@At("HEAD"),cancellable=true)
    private void icu$keys(long win,int key,int scancode,int action,int mods,CallbackInfo ci) {
        if (action==1 && key==296 && class_310.method_1551().field_1755==null && Monitor.openChat()) ci.cancel();
    }
}
