package io.github.go7_lineage.einkshim;

import android.service.quicksettings.Tile;
import android.service.quicksettings.TileService;

/** QS tile that cycles E-Ink refresh mode */
public class ModeTile extends TileService {
    @Override
    public void onStartListening() {
        show();
    }

    @Override
    public void onClick() {
        Props.setMode(this, (Props.mode() + 1) % Props.MODES.length);
        show();
    }

    private void show() {
        Tile tile = getQsTile();
        if (tile == null) return;
        tile.setSubtitle(getString(Props.MODE_NAMES[Props.mode()]));
        tile.setState(Tile.STATE_ACTIVE);
        tile.updateTile();
    }
}
