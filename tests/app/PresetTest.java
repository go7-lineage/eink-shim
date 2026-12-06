package io.github.go7_lineage.einkshim;

import java.util.Arrays;
import java.util.List;

public final class PresetTest {
    private static int checks;
    private static int failures;

    private PresetTest() {
    }

    private static void check(boolean ok, String what) {
        checks++;
        if (!ok) {
            failures++;
            System.out.println("FAIL " + what);
        }
    }

    private static Preset preset(String id, String mode, boolean gamma, String levels, int gc, int full) {
        return new Preset(id, "name " + id, mode, "diffusion", gamma, levels, gc, full);
    }

    private static Preset preset(String id, String mode, String dither) {
        return new Preset(id, "name " + id, mode, dither, false, "0 100 255", 20, 50);
    }

    private static void comparesEverySetting() {
        Preset a = preset("a", "regal", true, "16 140 240", 10, 50);
        check(a.sameSettings(preset("x", "regal", true, "16 140 240", 10, 50)), "same settings, other id");
        check(!a.sameSettings(preset("a", "normal", true, "16 140 240", 10, 50)), "mode differs");
        check(!a.sameSettings(preset("a", "regal", false, "16 140 240", 10, 50)), "gamma differs");
        check(!a.sameSettings(preset("a", "regal", true, "16 150 240", 10, 50)), "levels differ");
        check(!a.sameSettings(preset("a", "regal", true, "16 140 240", 20, 50)), "gc differs");
        check(!a.sameSettings(preset("a", "regal", true, "16 140 240", 10, 0)), "full differs");
        check(!a.sameSettings(preset("a", "regal", true, "16 140 240", 10, 25)), "full threshold differs");
    }

    private static void ignoresLevelsWhileGammaIsOff() {
        Preset off = preset("a", "normal", false, "0 100 255", 20, 50);
        check(off.sameSettings(preset("b", "normal", false, "16 140 240", 20, 50)), "levels ignored when off");
        check(!off.sameSettings(preset("b", "normal", true, "0 100 255", 20, 50)), "gamma on vs off");
    }

    private static void findsTheFirstMatch() {
        List<Preset> list = Arrays.asList(preset("a", "speed", false, "0 100 255", 0, 50),
                preset("b", "regal", false, "0 100 255", 10, 50), preset("c", "regal", false, "0 100 255", 10, 50));
        check(Preset.find(list, preset("", "regal", false, "0 100 255", 10, 50)) == 1, "first of two matches");
        check(Preset.find(list, preset("", "night", false, "0 100 255", 10, 50)) == -1, "no match");
        check(Preset.indexOfId(list, "c") == 2, "index of id");
        check(Preset.indexOfId(list, "z") == -1, "unknown id");
    }

    private static void keepsIdAndNameWhereItShould() {
        Preset a = preset("a", "regal", true, "16 140 240", 10, 50);
        Preset renamed = a.withName("Reading");
        check(renamed.id.equals("a") && renamed.name.equals("Reading") && renamed.sameSettings(a), "rename");
        Preset updated = a.withSettingsOf(preset("x", "speed", false, "0 100 255", 0, 0));
        check(updated.id.equals("a") && updated.name.equals("name a") && updated.mode.equals("speed")
                && !updated.gamma && updated.gc == 0 && updated.full == 0, "update keeps id and name");
    }

    private static void comparesDitherOnlyInSpeed() {
        check(!preset("a", "speed", "blue").sameSettings(preset("b", "speed", "diffusion")), "dither differs in Speed");
        check(preset("a", "speed", "blue").sameSettings(preset("b", "speed", "blue")), "same dither in Speed");
        check(preset("a", "regal", "blue").sameSettings(preset("b", "regal", "diffusion")), "dither ignored in Regal");
        Preset updated = preset("a", "regal", "diffusion").withSettingsOf(preset("x", "speed", "bayer16"));
        check(updated.dither.equals("bayer16") && updated.withName("n").dither.equals("bayer16"), "dither copied");
    }

    public static void main(String[] args) {
        comparesEverySetting();
        comparesDitherOnlyInSpeed();
        ignoresLevelsWhileGammaIsOff();
        findsTheFirstMatch();
        keepsIdAndNameWhereItShould();
        System.out.println(checks + " checks, " + failures + " failed");
        System.exit(failures == 0 ? 0 : 1);
    }
}
