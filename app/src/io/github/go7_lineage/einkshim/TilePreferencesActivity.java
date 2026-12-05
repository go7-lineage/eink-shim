package io.github.go7_lineage.einkshim;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Intent;
import android.os.Bundle;

public class TilePreferencesActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        ComponentName tile = getIntent().getParcelableExtra(Intent.EXTRA_COMPONENT_NAME,
                ComponentName.class);
        String name = tile != null ? tile.getClassName() : "";
        Class<?> page = SettingsActivity.class;
        if (ModeTile.class.getName().equals(name)) {
            page = ModeActivity.class;
        } else if (GammaTile.class.getName().equals(name)) {
            page = GammaActivity.class;
        } else if (PresetTile.class.getName().equals(name)) {
            page = PresetsActivity.class;
        }
        startActivity(new Intent(this, page));
        finish();
    }
}
