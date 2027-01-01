package cn.xor7.icu.inventory;

import java.util.Collection;
import java.util.Collections;
import java.util.IdentityHashMap;
import org.bukkit.plugin.java.JavaPlugin;
import io.papermc.paper.plugin.configuration.PluginMeta;

/** Paper keeps a separate list for /plugins. Only touch our own Bukkit provider. */
final class PaperProviders {
    private static final String PREFIX = "io.papermc.paper.plugin.";

    private PaperProviders() {}

    static boolean unloading(String type, String method) {
        return (method.equals("unload") || method.equals("unloadWithPaper"))
            && (type.startsWith("paper.com.rylinaux.plugman.pluginmanager.")
                || type.startsWith("bukkit.com.rylinaux.plugman.pluginmanager.")
                || type.startsWith("com.rylinaux.plugman.pluginmanager."));
    }

    static void onDisable(JavaPlugin plugin) {
        // A plain disable (including restart) must keep its listing for re-enable.
        if (!StackWalker.getInstance().walk(frames -> frames.anyMatch(frame ->
                unloading(frame.getClassName(), frame.getMethodName())))) return;
        try {
            clean(plugin.getPluginMeta());
        } catch (ReflectiveOperationException | LinkageError | RuntimeException ex) {
            plugin.getLogger().warning("无法清理 Paper 插件列表，卸载后可能残留红名。" + ex);
        }
    }

    private static void clean(PluginMeta self) throws ReflectiveOperationException {
        var handler = Class.forName(PREFIX + "entrypoint.LaunchEntryPointHandler");
        var entry = Class.forName(PREFIX + "entrypoint.Entrypoint");
        Object storage = handler.getMethod("get", entry).invoke(
            handler.getField("INSTANCE").get(null), entry.getField("PLUGIN").get(null));
        Object registered = Class.forName(PREFIX + "storage.ProviderStorage")
            .getMethod("getRegisteredProviders").invoke(storage);
        if (!(registered instanceof Collection<?> providers))
            throw new IllegalStateException("Unsupported Paper provider storage");
        var meta = Class.forName(PREFIX + "provider.PluginProvider").getMethod("getMeta");
        var matches = Collections.newSetFromMap(new IdentityHashMap<Object, Boolean>());
        for (Object provider : providers) {
            if (meta.invoke(provider) instanceof PluginMeta info
                && self.getName().equals(info.getName()) && self.getMainClass().equals(info.getMainClass())) {
                // Include stale registrations from hot upgrades of older ISeeYou builds.
                matches.add(provider);
            }
        }
        if (!matches.isEmpty()) providers.removeIf(matches::contains);
    }
}
