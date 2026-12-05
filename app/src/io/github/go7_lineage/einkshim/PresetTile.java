package io.github.go7_lineage.einkshim;

import android.app.AlertDialog;
import android.app.PendingIntent;
import android.content.Intent;
import android.service.quicksettings.Tile;
import android.service.quicksettings.TileService;

import java.util.List;

public class PresetTile extends TileService {
    @Override
    public void onStartListening() {
        show();
    }

    @Override
    public void onClick() {
        List<Preset> presets = Presets.load(this);
        if (presets.isEmpty()) {
            startActivityAndCollapse(PendingIntent.getActivity(this, 0,
                    new Intent(this, PresetsActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
                    PendingIntent.FLAG_IMMUTABLE));
        } else if (isLocked()) {
            unlockAndRun(() -> choose(presets));
        } else {
            choose(presets);
        }
    }

    private void choose(List<Preset> presets) {
        String[] names = new String[presets.size()];
        for (int i = 0; i < names.length; i++) {
            names[i] = presets.get(i).name;
        }
        showDialog(new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(R.string.presets_title)
                .setSingleChoiceItems(names, Presets.active(presets), (d, which) -> {
                    Presets.apply(this, presets.get(which));
                    show();
                })
                .setPositiveButton(R.string.done, null)
                .create());
    }

    private void show() {
        Tile tile = getQsTile();
        if (tile == null) return;
        List<Preset> presets = Presets.load(this);
        int active = Presets.active(presets);
        tile.setState(active >= 0 ? Tile.STATE_ACTIVE : Tile.STATE_INACTIVE);
        tile.setSubtitle(presets.isEmpty() ? getString(R.string.presets_none)
                : active >= 0 ? presets.get(active).name : getString(R.string.preset_custom));
        tile.updateTile();
    }
}
