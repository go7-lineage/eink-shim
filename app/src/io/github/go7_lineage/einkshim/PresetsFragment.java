package io.github.go7_lineage.einkshim;

import android.content.Context;
import android.content.Intent;
import android.os.Bundle;

import androidx.preference.EditTextPreference;
import androidx.preference.PreferenceCategory;

import com.android.settingslib.widget.SelectorWithWidgetPreference;
import com.android.settingslib.widget.SettingsBasePreferenceFragment;

import java.util.ArrayList;
import java.util.List;

public class PresetsFragment extends SettingsBasePreferenceFragment
        implements PageActivity.Page, SelectorWithWidgetPreference.OnClickListener {
    private PreferenceCategory group;
    private List<Preset> presets = new ArrayList<>();
    private String shown;

    @Override
    public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.presets_settings, rootKey);
        group = findPreference("presets");
        EditTextPreference save = findPreference("save");
        save.setOnPreferenceChangeListener((p, value) -> {
            add(((String) value).trim());
            return false;
        });
        Tiles.addLink(findPreference("footer"), PresetTile.class, R.string.preset_tile_label,
                R.drawable.ic_preset);
    }

    @Override
    public void onResume() {
        super.onResume();
        load();
    }

    @Override
    public void load() {
        Context c = getPreferenceManager().getContext();
        presets = Presets.load(c);
        StringBuilder rows = new StringBuilder();
        for (Preset p : presets) {
            rows.append(p.id).append('\n').append(p.name).append('\n').append(Presets.describe(c, p)).append('\n');
        }
        if (!rows.toString().equals(shown)) {
            shown = rows.toString();
            group.removeAll();
            for (Preset p : presets) {
                SelectorWithWidgetPreference row = new SelectorWithWidgetPreference(c);
                row.setKey(p.id);
                row.setTitle(p.name);
                row.setSummary(Presets.describe(c, p));
                row.setPersistent(false);
                row.setOnClickListener(this);
                row.setExtraWidgetOnClickListener(v -> open(p.id));
                row.setExtraWidgetContentDescription(getString(R.string.preset_edit, p.name));
                group.addPreference(row);
            }
            group.setVisible(!presets.isEmpty());
        }
        int active = Presets.active(presets);
        for (int i = 0; i < presets.size(); i++) {
            ((SelectorWithWidgetPreference) group.getPreference(i)).setChecked(i == active);
        }
    }

    @Override
    public void onRadioButtonClicked(SelectorWithWidgetPreference row) {
        int i = Preset.indexOfId(presets, row.getKey());
        if (i >= 0) Presets.apply(requireContext(), presets.get(i));
        load();
    }

    private void add(String name) {
        if (name.isEmpty()) name = getString(R.string.preset_default_name, presets.size() + 1);
        List<Preset> list = Presets.load(requireContext());
        list.add(Presets.create(name));
        Presets.save(requireContext(), list);
        load();
    }

    private void open(String id) {
        startActivity(new Intent(requireContext(), PresetActivity.class).putExtra(PresetFragment.EXTRA_ID, id));
    }
}
