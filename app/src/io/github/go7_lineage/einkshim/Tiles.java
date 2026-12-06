package io.github.go7_lineage.einkshim;

import android.app.StatusBarManager;
import android.content.ComponentName;
import android.content.Context;
import android.graphics.drawable.Icon;
import android.os.Handler;
import android.os.Looper;
import android.service.quicksettings.TileService;
import android.util.Log;
import android.widget.Toast;

import com.android.settingslib.widget.FooterPreference;

final class Tiles {
    private static final String TAG = "EinkSettings";
    private static final long REFRESH_DELAY_MS = 100;
    private static final Class<?>[] TILES = { ModeTile.class, GammaTile.class, PresetTile.class };
    private static final Handler HANDLER = new Handler(Looper.getMainLooper());
    private static final Runnable REFRESH = () -> refreshNow(Tiles.app);
    private static Context app;

    private Tiles() {
    }

    static void refresh(Context c) {
        app = c.getApplicationContext();
        HANDLER.removeCallbacks(REFRESH);
        HANDLER.postDelayed(REFRESH, REFRESH_DELAY_MS);
    }

    static void refreshNow(Context c) {
        for (Class<?> tile : TILES) {
            try {
                TileService.requestListeningState(c, new ComponentName(c, tile));
            } catch (RuntimeException e) {
                Log.w(TAG, "Could not refresh " + tile.getSimpleName(), e);
            }
        }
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
