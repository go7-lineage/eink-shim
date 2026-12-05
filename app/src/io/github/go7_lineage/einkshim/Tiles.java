package io.github.go7_lineage.einkshim;

import android.app.StatusBarManager;
import android.content.ComponentName;
import android.content.Context;
import android.graphics.drawable.Icon;
import android.util.Log;
import android.widget.Toast;

import com.android.settingslib.widget.FooterPreference;

final class Tiles {
    private static final String TAG = "EinkSettings";

    private Tiles() {
    }

    static void addLink(FooterPreference footer, Class<?> tile, int label, int icon) {
        Context c = footer.getContext();
        footer.setLearnMoreText(c.getText(R.string.add_tile));
        footer.setLearnMoreAction(v -> request(c, tile, label, icon));
    }

    private static void request(Context c, Class<?> tile, int label, int icon) {
        c.getSystemService(StatusBarManager.class).requestAddTileService(
                new ComponentName(c, tile), c.getString(label), Icon.createWithResource(c, icon),
                c.getMainExecutor(), result -> {
                    Log.i(TAG, "Add tile " + tile.getSimpleName() + ": " + result);
                    if (result == StatusBarManager.TILE_ADD_REQUEST_RESULT_TILE_ALREADY_ADDED) {
                        Toast.makeText(c, R.string.tile_already_added, Toast.LENGTH_SHORT).show();
                    }
                });
    }
}
