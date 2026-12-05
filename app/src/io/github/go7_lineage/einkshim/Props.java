package io.github.go7_lineage.einkshim;

import android.os.SystemProperties;
import android.util.Log;

import java.util.Arrays;

final class Props {
    private static final String TAG = "EinkSettings";
    private static final String GAMMA = "persist.vendor.eink_shim.gamma";
    private static final String LEVELS = "persist.vendor.eink_shim.levels";
    private static final String MODE = "persist.vendor.eink_shim.mode";
    private static final String GC = "persist.vendor.eink_shim.gc";
    private static final String FULL = "persist.vendor.eink_shim.full";

    // Same names as ui_modes in kernel/core/epd_ui.c
    static final String[] MODES = { "speed", "normal", "regal", "night" };
    static final int[] MODE_NAMES = {
        R.string.mode_speed, R.string.mode_normal, R.string.mode_regal, R.string.mode_night,
    };

    private Props() {
    }

    static boolean gammaOn() {
        return "1".equals(SystemProperties.get(GAMMA, "0"));
    }

    static void setGammaOn(boolean on) {
        set(GAMMA, on ? "1" : "0");
    }

    static Levels levels() {
        return Levels.parse(SystemProperties.get(LEVELS, ""));
    }

    static void setLevels(Levels l) {
        set(LEVELS, l.format());
    }

    static int mode() {
        String mode = SystemProperties.get(MODE, "");
        for (int i = 0; i < MODES.length; i++) {
            if (MODES[i].equals(mode)) return i;
        }
        return Arrays.asList(MODES).indexOf("normal");
    }

    static void setMode(int mode) {
        set(MODE, MODES[mode]);
    }

    static int gcInterval() {
        return SystemProperties.getInt(GC, 20);
    }

    static void setGcInterval(int interval) {
        set(GC, Integer.toString(interval));
    }

    static boolean bigRedraw() {
        return SystemProperties.getInt(FULL, 50) > 0;
    }

    static void setBigRedraw(boolean on) {
        set(FULL, on ? "50" : "0");
    }

    private static void set(String key, String value) {
        try {
            SystemProperties.set(key, value);
        } catch (RuntimeException e) {
            Log.e(TAG, "Could not set " + key, e);
        }
    }
}
