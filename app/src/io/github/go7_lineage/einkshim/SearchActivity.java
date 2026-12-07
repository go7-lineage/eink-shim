package io.github.go7_lineage.einkshim;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

public class SearchActivity extends Activity {
    static final String ACTION = "io.github.go7_lineage.einkshim.action.SEARCH_RESULT";
    static final String EXTRA_KEY = ":settings:fragment_args_key";
    static final String PREFIX = "eink_";
    static final String EINK = "eink";
    static final String PRESETS = "presets";
    static final String MODE = "mode";
    static final String DITHER = "dither";
    static final String GAMMA = "gamma";
    static final String SLEEP = "sleep";

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        String key = getIntent().getStringExtra(EXTRA_KEY);
        key = key != null && key.startsWith(PREFIX) ? key.substring(PREFIX.length()) : EINK;
        Class<?> page;
        switch (key) {
            case PRESETS:
                page = PresetsActivity.class;
                break;
            case MODE:
            case "gc":
            case "full":
            case "flash":
                page = ModeActivity.class;
                break;
            case DITHER:
                page = DitherActivity.class;
                break;
            case GAMMA:
                page = GammaActivity.class;
                break;
            case SLEEP:
                page = SleepActivity.class;
                break;
            default:
                page = SettingsActivity.class;
        }
        startActivity(new Intent(this, page).putExtra(EXTRA_KEY, key));
        finish();
    }
}
