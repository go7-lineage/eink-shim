package io.github.go7_lineage.einkshim;

import android.content.Context;
import android.os.SystemProperties;
import android.provider.Settings;
import android.util.Log;

import java.util.Arrays;

final class Props {
    private static final String TAG = "EinkSettings";
    private static final String GAMMA = "persist.vendor.eink_shim.gamma";
    private static final String LEVELS = "persist.vendor.eink_shim.levels";
    private static final String MODE = "persist.vendor.eink_shim.mode";
    private static final String GC = "persist.vendor.eink_shim.gc";
    private static final String FULL = "persist.vendor.eink_shim.full";
    private static final String DITHER = "persist.vendor.eink_shim.dither";
    private static final String TOUCH_WAKE = "persist.vendor.eink_shim.touch_wake";
    // PEAK_REFRESH_RATE, hidden
    private static final String PEAK_REFRESH_RATE = "peak_refresh_rate";
    /** SurfaceFlinger's lowest rate, every second frame of the 40 Hz display mode */
    private static final float SLOW_FPS = 20f;

    // Same names as ui_modes in kernel/core/epd_ui.c
    static final String[] MODES = { "speed", "normal", "regal", "night" };
    static final int[] MODE_NAMES = {
        R.string.mode_speed, R.string.mode_normal, R.string.mode_regal, R.string.mode_night,
    };

    static final String[] DITHERS = { "bayer16", "bayer", "blue16", "blue", "diffusion" };
    static final int[] DITHER_NAMES = {
        R.string.dither_bayer16, R.string.dither_bayer, R.string.dither_blue16, R.string.dither_blue,
        R.string.dither_diffusion,
    };

    private Props() {
    }

    static boolean touchWake() {
        return "1".equals(SystemProperties.get(TOUCH_WAKE, "0"));
    }

    static void setTouchWake(Context c, boolean on) {
        set(c, TOUCH_WAKE, on ? "1" : "0");
    }

    static boolean gammaOn() {
        return "1".equals(SystemProperties.get(GAMMA, "0"));
    }

    static void setGammaOn(Context c, boolean on) {
        set(c, GAMMA, on ? "1" : "0");
    }

    static Levels levels() {
        return Levels.parse(SystemProperties.get(LEVELS, ""));
    }

    static void setLevels(Context c, Levels l) {
        set(c, LEVELS, l.format());
    }

    static int mode() {
        String mode = SystemProperties.get(MODE, "");
        for (int i = 0; i < MODES.length; i++) {
            if (MODES[i].equals(mode)) return i;
        }
        return Arrays.asList(MODES).indexOf("normal");
    }

    static void setMode(Context c, int mode) {
        set(c, MODE, MODES[mode]);
        syncFrameRate(c);
    }

    /** Limits how often apps and SurfaceFlinger draw to what the mode can show; 0 is no limit */
    static void syncFrameRate(Context c) {
        float cap = "speed".equals(MODES[mode()]) ? 0f : SLOW_FPS;
        try {
            Settings.System.putFloat(c.getContentResolver(), PEAK_REFRESH_RATE, cap);
        } catch (RuntimeException e) {
            Log.e(TAG, "Could not set the frame rate limit", e);
        }
    }

    static int gcInterval() {
        return SystemProperties.getInt(GC, 20);
    }

    static void setGcInterval(Context c, int interval) {
        set(c, GC, Integer.toString(interval));
    }

    static int bigRedraw() {
        return Math.max(0, SystemProperties.getInt(FULL, 50));
    }

    static void setBigRedraw(Context c, int pct) {
        set(c, FULL, Integer.toString(pct));
    }

    static int dither() {
        int i = Arrays.asList(DITHERS).indexOf(SystemProperties.get(DITHER, ""));
        return i >= 0 ? i : Arrays.asList(DITHERS).indexOf("blue16");
    }

    static void setDither(Context c, int dither) {
        set(c, DITHER, DITHERS[dither]);
    }

    private static void set(Context c, String key, String value) {
        try {
            SystemProperties.set(key, value);
        } catch (RuntimeException e) {
            Log.e(TAG, "Could not set " + key, e);
        }
        Tiles.refresh(c);
    }
}
