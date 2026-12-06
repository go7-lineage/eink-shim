package io.github.go7_lineage.einkshim;

import android.content.Intent;
import android.os.Bundle;
import android.util.Log;
import android.view.View;

import androidx.preference.ListPreference;
import androidx.preference.Preference;

import com.android.settingslib.widget.SelectorWithWidgetPreference;
import com.android.settingslib.widget.SettingsBasePreferenceFragment;

public class ModeFragment extends SettingsBasePreferenceFragment
        implements PageActivity.Page, SelectorWithWidgetPreference.OnClickListener,
        Preference.OnPreferenceChangeListener {
    private static final String TAG = "EinkSettings";
    private static final int UPDATE_FULL = 32;

    private final SelectorWithWidgetPreference[] modes =
            new SelectorWithWidgetPreference[Props.MODES.length];
    private ListPreference gc;
    private ListPreference full;

    @Override
    public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.mode_settings, rootKey);
        for (int i = 0; i < modes.length; i++) {
            modes[i] = findPreference(Props.MODES[i]);
            modes[i].setOnClickListener(this);
        }
        SelectorWithWidgetPreference speed = findPreference("speed");
        speed.setExtraWidgetOnClickListener(
                v -> startActivity(new Intent(requireContext(), DitherActivity.class)));
        speed.setExtraWidgetContentDescription(getString(R.string.dither_settings));
        gc = findPreference("gc");
        gc.setSummaryProvider(ListPreference.SimpleSummaryProvider.getInstance());
        gc.setOnPreferenceChangeListener(this);
        full = findPreference("full");
        full.setSummaryProvider(p -> {
            if (full.getValue() == null) return null;
            int pct = Integer.parseInt(full.getValue());
            if (pct == 0) return full.getEntries()[0];
            CharSequence entry = full.getEntry();
            return getString(R.string.full_summary,
                    entry != null ? entry : getString(R.string.full_custom, pct));
        });
        full.setOnPreferenceChangeListener(this);
        Preference flash = findPreference("flash");
        flash.setOnPreferenceClickListener(p -> {
            refreshScreen();
            return true;
        });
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
        gc.setValue(Integer.toString(Props.gcInterval()));
        full.setValue(Integer.toString(Props.bigRedraw()));
    }

    @Override
    public void onRadioButtonClicked(SelectorWithWidgetPreference p) {
        for (int i = 0; i < modes.length; i++) {
            if (modes[i] == p) Props.setMode(requireContext(), i);
        }
        load();
    }

    @Override
    public boolean onPreferenceChange(Preference p, Object value) {
        if (p == gc) {
            Props.setGcInterval(Integer.parseInt((String) value));
        } else {
            Props.setBigRedraw(Integer.parseInt((String) value));
        }
        return true;
    }

    private void refreshScreen() {
        try {
            View.class.getMethod("refreshScreen", int.class).invoke(requireView(), UPDATE_FULL);
        } catch (ReflectiveOperationException e) {
            Log.w(TAG, "View.refreshScreen is not available", e);
        }
    }
}
