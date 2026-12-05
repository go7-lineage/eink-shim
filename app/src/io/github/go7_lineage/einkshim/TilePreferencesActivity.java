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
        boolean mode = tile != null && ModeTile.class.getName().equals(tile.getClassName());
        startActivity(new Intent(this, mode ? ModeActivity.class : SettingsActivity.class));
        finish();
    }
}
