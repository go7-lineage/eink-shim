package io.github.go7_lineage.einkshim;

import android.os.Bundle;

import com.android.settingslib.widget.SettingsBasePreferenceFragment;

public class EinkFragment extends SettingsBasePreferenceFragment {
    @Override
    public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.eink_settings, rootKey);
    }
}
