package io.github.go7_lineage.einkshim;

import android.content.Context;
import android.content.SharedPreferences;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.StringJoiner;
import java.util.UUID;

final class Presets {
    private static final String FILE = "presets";
    private static final String ORDER = "order";

    private Presets() {
    }

    static List<Preset> load(Context c) {
        SharedPreferences p = prefs(c);
        List<Preset> list = new ArrayList<>();
        String order = p.getString(ORDER, "");
        if (order.isEmpty()) return list;
        for (String id : order.split(",")) {
            list.add(new Preset(id, p.getString(id + ".name", ""), p.getString(id + ".mode", "normal"),
                    p.getString(id + ".dither", "diffusion"), p.getBoolean(id + ".gamma", false), p.getString(id + ".levels", Levels.DEFAULT.format()),
                    p.getInt(id + ".gc", 20), full(p, id)));
        }
        return list;
    }

    static void save(Context c, List<Preset> list) {
        SharedPreferences.Editor e = prefs(c).edit().clear();
        StringJoiner order = new StringJoiner(",");
        for (Preset p : list) {
            order.add(p.id);
            e.putString(p.id + ".name", p.name)
                    .putString(p.id + ".mode", p.mode)
                    .putString(p.id + ".dither", p.dither)
                    .putBoolean(p.id + ".gamma", p.gamma)
                    .putString(p.id + ".levels", p.levels)
                    .putInt(p.id + ".gc", p.gc)
                    .putInt(p.id + ".big", p.full);
        }
        e.putString(ORDER, order.toString()).apply();
        Tiles.refresh(c);
    }

    private static int full(SharedPreferences p, String id) {
        if (p.contains(id + ".big")) return p.getInt(id + ".big", 50);
        return p.getBoolean(id + ".full", true) ? 50 : 0;
    }

    static Preset current(String id, String name) {
        return new Preset(id, name, Props.MODES[Props.mode()], Props.DITHERS[Props.dither()], Props.gammaOn(),
                Props.levels().format(), Props.gcInterval(), Props.bigRedraw());
    }

    static Preset create(String name) {
        return current(UUID.randomUUID().toString(), name);
    }

    static int active(List<Preset> list) {
        return Preset.find(list, current("", ""));
    }

    static void apply(Context c, Preset p) {
        Props.setGammaOn(c, p.gamma);
        Props.setLevels(c, Levels.parse(p.levels));
        Props.setGcInterval(c, p.gc);
        Props.setBigRedraw(c, p.full);
        int dither = Arrays.asList(Props.DITHERS).indexOf(p.dither);
        if (dither >= 0) Props.setDither(c, dither);
        int mode = Arrays.asList(Props.MODES).indexOf(p.mode);
        if (mode >= 0) Props.setMode(c, mode);
    }

    static String describe(Context c, Preset p) {
        int mode = Arrays.asList(Props.MODES).indexOf(p.mode);
        String name = mode >= 0 ? c.getString(Props.MODE_NAMES[mode]) : p.mode;
        int dither = Arrays.asList(Props.DITHERS).indexOf(p.dither);
        if (p.mode.equals("speed") && dither >= 0) {
            name = c.getString(R.string.preset_mode_dither, name, c.getString(Props.DITHER_NAMES[dither]));
        }
        String gamma = p.gamma
                ? c.getString(R.string.preset_gamma_on, Levels.gammaLabel(Levels.parse(p.levels).gamma))
                : c.getString(R.string.preset_gamma_off);
        String gc = p.gc == 0 ? c.getString(R.string.preset_gc_never) : c.getString(R.string.preset_gc, p.gc);
        return c.getString(R.string.preset_summary, name, gamma, gc);
    }

    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences(FILE, Context.MODE_PRIVATE);
    }
}
