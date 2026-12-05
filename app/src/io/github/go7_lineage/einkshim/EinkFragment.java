package io.github.go7_lineage.einkshim;

import android.os.Bundle;

import androidx.preference.Preference;

import com.android.settingslib.widget.SettingsBasePreferenceFragment;

public class EinkFragment extends SettingsBasePreferenceFragment implements PageActivity.Page {
    private Preference mode;

    @Override
    public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.eink_settings, rootKey);
        mode = findPreference("mode");
    }

    @Override
    public void onResume() {
        super.onResume();
        load();
    }

    @Override
    public void load() {
        mode.setSummary(Props.MODE_NAMES[Props.mode()]);
    }
}
