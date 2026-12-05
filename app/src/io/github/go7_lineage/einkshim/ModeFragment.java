package io.github.go7_lineage.einkshim;

import android.os.Bundle;

import com.android.settingslib.widget.SelectorWithWidgetPreference;
import com.android.settingslib.widget.SettingsBasePreferenceFragment;

public class ModeFragment extends SettingsBasePreferenceFragment
        implements PageActivity.Page, SelectorWithWidgetPreference.OnClickListener {
    private final SelectorWithWidgetPreference[] modes =
            new SelectorWithWidgetPreference[Props.MODES.length];

    @Override
    public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.mode_settings, rootKey);
        for (int i = 0; i < modes.length; i++) {
            modes[i] = findPreference(Props.MODES[i]);
            modes[i].setOnClickListener(this);
        }
        Tiles.addLink(findPreference("footer"), ModeTile.class, R.string.tile_label,
                R.drawable.ic_eink_mode);
    }

    @Override
    public void onResume() {
        super.onResume();
        load();
    }

    @Override
    public void load() {
        int mode = Props.mode();
        for (int i = 0; i < modes.length; i++) {
            modes[i].setChecked(i == mode);
        }
    }

    @Override
    public void onRadioButtonClicked(SelectorWithWidgetPreference p) {
        for (int i = 0; i < modes.length; i++) {
            if (modes[i] == p) Props.setMode(i);
        }
        load();
    }
}
