package io.github.go7_lineage.einkshim;

import android.os.Bundle;

import androidx.preference.Preference;

import com.android.settingslib.widget.MainSwitchPreference;
import com.android.settingslib.widget.SettingsBasePreferenceFragment;
import com.android.settingslib.widget.SliderPreference;
import com.google.android.material.slider.LabelFormatter;

public class GammaFragment extends SettingsBasePreferenceFragment
        implements PageActivity.Page, Preference.OnPreferenceChangeListener {
    private MainSwitchPreference gamma;
    private SliderPreference black;
    private SliderPreference curve;
    private SliderPreference white;
    private Levels levels = Levels.DEFAULT;

    @Override
    public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.gamma_settings, rootKey);
        gamma = findPreference("gamma");
        gamma.setOnPreferenceChangeListener(this);
        black = slider("black", Levels.BLACK_STEPS,
                v -> Integer.toString(Levels.blackFromProgress(Math.round(v))));
        curve = slider("curve", Levels.GAMMA_STEPS,
                v -> Levels.gammaLabel(Levels.gammaFromProgress(Math.round(v))));
        white = slider("white", Levels.WHITE_STEPS,
                v -> Integer.toString(Levels.whiteFromProgress(Math.round(v))));
        Tiles.addLink(findPreference("footer"), GammaTile.class, R.string.gamma_tile_label,
                R.drawable.ic_gamma);
    }

    private SliderPreference slider(String key, int max, LabelFormatter label) {
        SliderPreference p = findPreference(key);
        p.setMax(max);
        p.setSliderIncrement(1);
        p.setUpdatesContinuously(false);
        p.setShowSliderValue(true);
        p.setLabelFormater(label);
        p.setOnPreferenceChangeListener(this);
        return p;
    }

    @Override
    public void onResume() {
        super.onResume();
        load();
    }

    @Override
    public void load() {
        levels = Props.levels();
        gamma.setChecked(Props.gammaOn());
        black.setValue(levels.blackProgress());
        curve.setValue(levels.gammaProgress());
        white.setValue(levels.whiteProgress());
        showLevels();
    }

    @Override
    public boolean onPreferenceChange(Preference p, Object value) {
        if (p == gamma) {
            Props.setGammaOn(requireContext(), (Boolean) value);
            return true;
        }
        int v = (Integer) value;
        if (p == black) {
            levels = levels.withBlack(Levels.blackFromProgress(v));
        } else if (p == curve) {
            levels = levels.withGamma(Levels.gammaFromProgress(v));
        } else {
            levels = levels.withWhite(Levels.whiteFromProgress(v));
        }
        Props.setLevels(requireContext(), levels);
        showLevels();
        return true;
    }

    private void showLevels() {
        black.setSummary(Integer.toString(levels.black));
        curve.setSummary(Levels.gammaLabel(levels.gamma));
        white.setSummary(Integer.toString(levels.white));
    }
}
