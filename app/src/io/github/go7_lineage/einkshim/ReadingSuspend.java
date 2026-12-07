package io.github.go7_lineage.einkshim;

import java.util.Set;
import java.util.TreeSet;

/** The reading suspend settings that the Go7ml PowerManagerService patch reads (Settings.Global). */
final class ReadingSuspend {
    static final String PACKAGES = "eink_reading_suspend_packages";
    static final String DELAY_MS = "eink_reading_suspend_delay_ms";
    static final long DEFAULT_DELAY_MS = 5000;
    static final long[] DELAYS_MS = { 2000, 5000, 10000, 30000 };

    private ReadingSuspend() {
    }

    /** The packages in the setting or, while it is unset (null), in the framework's default list. */
    static Set<String> packages(String setting, String[] defaults) {
        Set<String> out = new TreeSet<>();
        String[] names = setting != null ? setting.split(",")
                : defaults != null ? defaults : new String[0];
        for (String name : names) {
            String t = name.trim();
            if (!t.isEmpty()) out.add(t);
        }
        return out;
    }

    /** The setting's value for these packages; an empty string turns reading suspend off. */
    static String join(Set<String> packages) {
        return String.join(",", new TreeSet<>(packages));
    }

    static Set<String> with(Set<String> packages, String pkg, boolean on) {
        Set<String> out = new TreeSet<>(packages);
        if (on) {
            out.add(pkg);
        } else {
            out.remove(pkg);
        }
        return out;
    }

    /** The offered delay closest to the setting's value. */
    static long delay(long ms) {
        long best = DELAYS_MS[0];
        for (long d : DELAYS_MS) {
            if (Math.abs(d - ms) < Math.abs(best - ms)) best = d;
        }
        return best;
    }
}
