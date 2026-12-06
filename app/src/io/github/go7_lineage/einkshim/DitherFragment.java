package io.github.go7_lineage.einkshim;

import android.os.Bundle;

import androidx.preference.Preference;
import androidx.preference.SwitchPreferenceCompat;

import com.android.settingslib.widget.SelectorWithWidgetPreference;
import com.android.settingslib.widget.SettingsBasePreferenceFragment;

import java.util.Arrays;

public class DitherFragment extends SettingsBasePreferenceFragment
        implements PageActivity.Page, SelectorWithWidgetPreference.OnClickListener {
    private static final int SPEED = Arrays.asList(Props.MODES).indexOf("speed");

    private final SelectorWithWidgetPreference[] patterns =
            new SelectorWithWidgetPreference[Props.DITHERS.length];
    private DitherPreviewPreference preview;
    private Preference speed;
    private SwitchPreferenceCompat anim;

    @Override
    public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.dither_settings, rootKey);
        preview = findPreference("preview");
        speed = findPreference("use_speed");
        speed.setOnPreferenceClickListener(p -> {
            Props.setMode(requireContext(), SPEED);
            load();
            preview.redraw();
            return true;
        });
        for (int i = 0; i < patterns.length; i++) {
            patterns[i] = findPreference(Props.DITHERS[i]);
            patterns[i].setOnClickListener(this);
        }
        Preference clear = findPreference("clear");
        clear.setOnPreferenceClickListener(p -> {
            Screen.refresh(requireView());
            return true;
        });
        anim = findPreference("anim");
        anim.setOnPreferenceChangeListener((p, value) -> {
            Props.setAnimDither((Boolean) value);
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
        int dither = Props.dither();
        for (int i = 0; i < patterns.length; i++) {
            patterns[i].setChecked(i == dither);
        }
        anim.setChecked(Props.animDither());
        speed.setVisible(Props.mode() != SPEED);
    }

    @Override
    public void onRadioButtonClicked(SelectorWithWidgetPreference p) {
        for (int i = 0; i < patterns.length; i++) {
            if (patterns[i] == p) Props.setDither(i);
        }
        load();
        preview.redraw();
    }
}
