package io.github.go7_lineage.einkshim;

import android.content.ContentResolver;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.content.res.Resources;
import android.os.Bundle;
import android.provider.Settings;

import androidx.preference.ListPreference;
import androidx.preference.Preference;
import androidx.preference.PreferenceCategory;
import androidx.preference.SwitchPreferenceCompat;

import com.android.settingslib.widget.SettingsBasePreferenceFragment;

import java.text.Collator;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

public class SleepFragment extends SettingsBasePreferenceFragment
        implements PageActivity.Page, Preference.OnPreferenceChangeListener {
    private ListPreference delay;
    private SwitchPreferenceCompat tap;
    private PreferenceCategory apps;

    @Override
    public void onCreatePreferences(Bundle state, String rootKey) {
        setPreferencesFromResource(R.xml.sleep_settings, rootKey);
        delay = findPreference("delay");
        delay.setSummaryProvider(ListPreference.SimpleSummaryProvider.getInstance());
        delay.setOnPreferenceChangeListener(this);
        tap = findPreference("tap");
        tap.setOnPreferenceChangeListener(this);
        apps = findPreference("apps");
        PackageManager pm = requireContext().getPackageManager();
        List<ResolveInfo> found = pm.queryIntentActivities(
                new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER), 0);
        Set<String> seen = new HashSet<>();
        List<SwitchPreferenceCompat> rows = new ArrayList<>();
        for (ResolveInfo ri : found) {
            String pkg = ri.activityInfo.packageName;
            if (!seen.add(pkg)) continue;
            SwitchPreferenceCompat p = new SwitchPreferenceCompat(requireContext());
            p.setKey(pkg);
            p.setTitle(ri.loadLabel(pm));
            p.setIcon(ri.loadIcon(pm));
            p.setPersistent(false);
            p.setOnPreferenceChangeListener(this);
            rows.add(p);
        }
        Collator collator = Collator.getInstance();
        rows.sort((a, b) -> collator.compare(a.getTitle().toString(), b.getTitle().toString()));
        for (SwitchPreferenceCompat p : rows) apps.addPreference(p);
    }

    @Override
    public void onResume() {
        super.onResume();
        load();
    }

    @Override
    public void load() {
        ContentResolver cr = requireContext().getContentResolver();
        Set<String> on = packages(cr);
        for (int i = 0; i < apps.getPreferenceCount(); i++) {
            Preference p = apps.getPreference(i);
            if (p instanceof SwitchPreferenceCompat) {
                ((SwitchPreferenceCompat) p).setChecked(on.contains(p.getKey()));
            }
        }
        tap.setChecked(Props.touchWake());
        delay.setValue(Long.toString(ReadingSuspend.delay(Settings.Global.getLong(cr,
                ReadingSuspend.DELAY_MS, ReadingSuspend.DEFAULT_DELAY_MS))));
    }

    private static Set<String> packages(ContentResolver cr) {
        Resources r = Resources.getSystem();
        int id = r.getIdentifier("config_einkReadingSuspendPackages", "array", "android");
        return ReadingSuspend.packages(Settings.Global.getString(cr, ReadingSuspend.PACKAGES),
                id != 0 ? r.getStringArray(id) : null);
    }

    @Override
    public boolean onPreferenceChange(Preference p, Object value) {
        ContentResolver cr = requireContext().getContentResolver();
        if (p == tap) {
            Props.setTouchWake(requireContext(), (Boolean) value);
            return true;
        }
        if (p == delay) {
            return Settings.Global.putLong(cr, ReadingSuspend.DELAY_MS,
                    Long.parseLong((String) value));
        }
        return Settings.Global.putString(cr, ReadingSuspend.PACKAGES,
                ReadingSuspend.join(ReadingSuspend.with(packages(cr), p.getKey(), (Boolean) value)));
    }
}
