package io.github.go7_lineage.einkshim;

import android.os.Bundle;

import androidx.preference.Preference;

import com.android.settingslib.widget.SettingsBasePreferenceFragment;

import java.util.List;

public class EinkFragment extends SettingsBasePreferenceFragment implements PageActivity.Page {
    private Preference presets;
    private Preference mode;

    @Override
    public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.eink_settings, rootKey);
        presets = findPreference("presets");
        mode = findPreference("mode");
    }

    @Override
    public void onResume() {
        super.onResume();
        load();
    }

    @Override
    public void load() {
        List<Preset> list = Presets.load(requireContext());
        int active = Presets.active(list);
        presets.setSummary(list.isEmpty() ? getString(R.string.presets_none)
                : active >= 0 ? list.get(active).name : getString(R.string.preset_custom));
        mode.setSummary(Props.MODE_NAMES[Props.mode()]);
    }
}
