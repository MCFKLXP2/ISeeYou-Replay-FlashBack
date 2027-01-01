package cn.xor7.icu.inventory;

import com.typesafe.config.Config;
import com.typesafe.config.ConfigFactory;
import com.typesafe.config.ConfigParseOptions;
import com.typesafe.config.ConfigResolveOptions;
import org.bukkit.entity.Player;
import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.nio.charset.StandardCharsets;

/** Immutable, validated snapshot of the upstream Configurate HOCON keys. */
record RecordingConfig(boolean byUuid, boolean whitelist, Set<String> members, String path, String prefix,
                       boolean pause, double speed, boolean instant, int interval, int length, String instantPath,
                       Set<String> alerts, int suspiciousMinutes, String suspiciousPath,
                       boolean cleanup, int hours, int days, boolean deleteTmp) {
    boolean accepts(Player p) {
        String key = byUuid ? p.getUniqueId().toString() : p.getName();
        return whitelist == members.contains(key);
    }

    private static String choice(Config c, String key, String first, String second) {
        String value = c.getString(key).toUpperCase(Locale.ROOT);
        if (!value.equals(first) && !value.equals(second)) throw new IllegalArgumentException(key + ": " + first + " | " + second);
        return value;
    }
    private static int positive(Config c, String key) {
        double n = c.getDouble(key);
        if (!(n >= 1 && n <= Integer.MAX_VALUE && n == Math.floor(n))) throw new IllegalArgumentException(key + " must be a positive integer");
        return (int)n;
    }
    private static String path(Config c, String key) {
        String path = c.getString(key);
        if (path.isBlank()) throw new IllegalArgumentException(key + " is blank");
        Path.of(path);
        return path;
    }

    static RecordingConfig read(ICUInventory plugin) {
        try {
            Path file = plugin.getDataFolder().toPath().resolve("icu.conf");
            if (plugin.config==null && Files.notExists(file)) plugin.saveResource("icu.conf", false);
            Config defaults;
            try (var stream = Objects.requireNonNull(plugin.getResource("icu.conf"));
                 var r = new InputStreamReader(stream, StandardCharsets.UTF_8)) {
                defaults = ConfigFactory.parseReader(r);
            }
            Config raw = ConfigFactory.parseFile(file.toFile(), ConfigParseOptions.defaults().setAllowMissing(false));
            // Configurate normally emits kebab-case. Also support manually maintained Kotlin field names.
            for (String key : List.of("instantReplay", "recordSuspicious", "clearOutdatedRecord",
                    "pauseRecordingOnHighSpeed", "deleteTmpFileOnLoad", "photographerPrefix",
                    "filter.checkBy", "filter.recordMode", "record-suspicious.lightAntiCheat")) {
                if (!raw.hasPathOrNull(key)) continue;
                String canonical=key.replaceAll("([A-Z])", "-$1").toLowerCase(Locale.ROOT);
                if (raw.hasPathOrNull(canonical)) throw new IllegalArgumentException("Duplicate keys: "+key+", "+canonical);
                raw=raw.withValue(canonical,raw.getValue(key)).withoutPath(key);
            }
            Config c = raw.withFallback(defaults).resolve(ConfigResolveOptions.noSystem());
            boolean byUuid = choice(c, "filter.check-by", "NAME", "UUID").equals("UUID");
            boolean white = choice(c, "filter.record-mode", "BLACKLIST", "WHITELIST").equals("WHITELIST");
            var blacklist = Set.copyOf(c.getStringList("filter.blacklist"));
            var whitelist = Set.copyOf(c.getStringList("filter.whitelist"));
            int interval = positive(c,"instant-replay.interval"), length = positive(c,"instant-replay.length");
            if (interval > length) throw new IllegalArgumentException("instant-replay.interval > length");
            double speed = c.getDouble("pause-recording-on-high-speed.threshold");
            if (!Double.isFinite(speed) || speed < 0) throw new IllegalArgumentException("threshold must be >= 0");
            var alerts = new HashSet<String>();
            for (String id : List.of("themis","matrix","vulcan","negativity","grim","light-anti-cheat","spartan"))
                if (c.getBoolean("record-suspicious." + id)) alerts.add(id);
            return new RecordingConfig(byUuid, white, white ? whitelist : blacklist, path(c,"path"),
                c.getString("photographer-prefix"), c.getBoolean("pause-recording-on-high-speed.enable"), speed/20d,
                c.getBoolean("instant-replay.enable"), interval, length, path(c,"instant-replay.path"),
                Set.copyOf(alerts), positive(c,"record-suspicious.length"), path(c,"record-suspicious.path"),
                c.getBoolean("clear-outdated-record.enable"), positive(c,"clear-outdated-record.interval"),
                positive(c,"clear-outdated-record.days"), c.getBoolean("delete-tmp-file-on-load"));
        } catch (IOException | RuntimeException ex) {
            throw new IllegalArgumentException("icu.conf: " + ex.getMessage(), ex);
        }
    }
}
