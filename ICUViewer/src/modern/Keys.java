package icu.view.mixin;
import icu.view.Monitor;
import net.minecraft.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.*;
@Mixin(value=class_309.class,remap=false)
abstract class Keys {
    @Inject(method="method_1466(JILnet/minecraft/class_11908;)V",at=@At("HEAD"),cancellable=true)
    private void icu$keys(long win,int action,class_11908 key,CallbackInfo ci) {
        if (action==1 && key.comp_4795()==296 && class_310.method_1551().field_1755==null && Monitor.openChat()) ci.cancel();
    }
}
