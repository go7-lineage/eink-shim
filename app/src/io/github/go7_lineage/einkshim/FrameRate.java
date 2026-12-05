package io.github.go7_lineage.einkshim;

/** How often apps are asked for a frame; outside Speed the panel shows only a few updates a second */
final class FrameRate {
    /** SurfaceFlinger's lowest rate, every second frame of the 40 Hz display mode */
    static final float SLOW = 20f;

    private FrameRate() {
    }

    /** Value for Settings.System.PEAK_REFRESH_RATE, 0 for no limit */
    static float cap(String mode) {
        return "speed".equals(mode) ? 0f : SLOW;
    }
}
