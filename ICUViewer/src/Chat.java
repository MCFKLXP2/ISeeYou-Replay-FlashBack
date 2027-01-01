package icu.view.mixin;
import icu.view.Monitor;
import net.minecraft.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.*;
@Mixin(value=class_408.class,remap=false)
abstract class Chat {
    @Inject(method="method_44056(Ljava/lang/String;Z)V",at=@At("HEAD"),cancellable=true)
    private void icu$local(String message,boolean history,CallbackInfo ci) {
        if (Monitor.command(message)) ci.cancel();
    }
}
