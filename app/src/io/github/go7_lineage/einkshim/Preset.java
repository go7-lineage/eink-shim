package io.github.go7_lineage.einkshim;

import java.util.List;

final class Preset {
    final String id;
    final String name;
    final String mode;
    final String dither;
    final boolean gamma;
    final String levels;
    final int gc;
    final int full;

    Preset(String id, String name, String mode, String dither, boolean gamma, String levels, int gc, int full) {
        this.id = id;
        this.name = name;
        this.mode = mode;
        this.dither = dither;
        this.gamma = gamma;
        this.levels = levels;
        this.gc = gc;
        this.full = full;
    }

    boolean sameSettings(Preset o) {
        return mode.equals(o.mode) && (!mode.equals("speed") || dither.equals(o.dither)) && gamma == o.gamma
                && (!gamma || levels.equals(o.levels)) && gc == o.gc && full == o.full;
    }

    Preset withName(String n) {
        return new Preset(id, n, mode, dither, gamma, levels, gc, full);
    }

    Preset withSettingsOf(Preset o) {
        return new Preset(id, name, o.mode, o.dither, o.gamma, o.levels, o.gc, o.full);
    }

    static int find(List<Preset> presets, Preset current) {
        for (int i = 0; i < presets.size(); i++) {
            if (presets.get(i).sameSettings(current)) return i;
        }
        return -1;
    }

    static int indexOfId(List<Preset> presets, String id) {
        for (int i = 0; i < presets.size(); i++) {
            if (presets.get(i).id.equals(id)) return i;
        }
        return -1;
    }
}
