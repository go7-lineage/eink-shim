package io.github.go7_lineage.einkshim;

import android.os.Bundle;

import androidx.preference.EditTextPreference;
import androidx.preference.Preference;

import com.android.settingslib.widget.SettingsBasePreferenceFragment;

import java.util.List;
import java.util.function.UnaryOperator;

public class PresetFragment extends SettingsBasePreferenceFragment implements PageActivity.Page {
    static final String EXTRA_ID = "preset";

    private String id;
    private EditTextPreference name;
    private Preference settings;

    @Override
    public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.preset_settings, rootKey);
        id = requireActivity().getIntent().getStringExtra(EXTRA_ID);
        name = findPreference("name");
        name.setSummaryProvider(EditTextPreference.SimpleSummaryProvider.getInstance());
        name.setOnPreferenceChangeListener((p, value) -> {
            String n = ((String) value).trim();
            if (n.isEmpty()) return false;
            change(preset -> preset.withName(n));
            return false;
        });
        settings = findPreference("settings");
        Preference update = findPreference("update");
        update.setOnPreferenceClickListener(p -> {
            change(preset -> preset.withSettingsOf(Presets.current("", "")));
            return true;
        });
        Preference delete = findPreference("delete");
        delete.setOnPreferenceClickListener(p -> {
            List<Preset> list = Presets.load(requireContext());
            int i = Preset.indexOfId(list, id);
            if (i >= 0) list.remove(i);
            Presets.save(requireContext(), list);
            requireActivity().finish();
            return true;
        });
    }

    @Override
    public void onResume() {
        super.onResume();
        load();
    }

    @Override
    public void load() {
        List<Preset> list = Presets.load(requireContext());
        int i = Preset.indexOfId(list, id);
        if (i < 0) {
            requireActivity().finish();
            return;
        }
        Preset p = list.get(i);
        requireActivity().setTitle(p.name);
        name.setText(p.name);
        settings.setSummary(Presets.describe(requireContext(), p));
    }

    private void change(UnaryOperator<Preset> f) {
        List<Preset> list = Presets.load(requireContext());
        int i = Preset.indexOfId(list, id);
        if (i < 0) return;
        list.set(i, f.apply(list.get(i)));
        Presets.save(requireContext(), list);
        load();
    }
}
