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

    private static Preset preset(String id, String mode, boolean gamma, String levels, int gc, boolean full) {
        return new Preset(id, "name " + id, mode, gamma, levels, gc, full);
    }

    private static void comparesEverySetting() {
        Preset a = preset("a", "regal", true, "16 140 240", 10, true);
        check(a.sameSettings(preset("x", "regal", true, "16 140 240", 10, true)), "same settings, other id");
        check(!a.sameSettings(preset("a", "normal", true, "16 140 240", 10, true)), "mode differs");
        check(!a.sameSettings(preset("a", "regal", false, "16 140 240", 10, true)), "gamma differs");
        check(!a.sameSettings(preset("a", "regal", true, "16 150 240", 10, true)), "levels differ");
        check(!a.sameSettings(preset("a", "regal", true, "16 140 240", 20, true)), "gc differs");
        check(!a.sameSettings(preset("a", "regal", true, "16 140 240", 10, false)), "full differs");
    }

    private static void ignoresLevelsWhileGammaIsOff() {
        Preset off = preset("a", "normal", false, "0 100 255", 20, true);
        check(off.sameSettings(preset("b", "normal", false, "16 140 240", 20, true)), "levels ignored when off");
        check(!off.sameSettings(preset("b", "normal", true, "0 100 255", 20, true)), "gamma on vs off");
    }

    private static void findsTheFirstMatch() {
        List<Preset> list = Arrays.asList(preset("a", "speed", false, "0 100 255", 0, true),
                preset("b", "regal", false, "0 100 255", 10, true), preset("c", "regal", false, "0 100 255", 10, true));
        check(Preset.find(list, preset("", "regal", false, "0 100 255", 10, true)) == 1, "first of two matches");
        check(Preset.find(list, preset("", "night", false, "0 100 255", 10, true)) == -1, "no match");
        check(Preset.indexOfId(list, "c") == 2, "index of id");
        check(Preset.indexOfId(list, "z") == -1, "unknown id");
    }

    private static void keepsIdAndNameWhereItShould() {
        Preset a = preset("a", "regal", true, "16 140 240", 10, true);
        Preset renamed = a.withName("Reading");
        check(renamed.id.equals("a") && renamed.name.equals("Reading") && renamed.sameSettings(a), "rename");
        Preset updated = a.withSettingsOf(preset("x", "speed", false, "0 100 255", 0, false));
        check(updated.id.equals("a") && updated.name.equals("name a") && updated.mode.equals("speed")
                && !updated.gamma && updated.gc == 0 && !updated.full, "update keeps id and name");
    }

    public static void main(String[] args) {
        comparesEverySetting();
        ignoresLevelsWhileGammaIsOff();
        findsTheFirstMatch();
        keepsIdAndNameWhereItShould();
        System.out.println(checks + " checks, " + failures + " failed");
        System.exit(failures == 0 ? 0 : 1);
    }
}
