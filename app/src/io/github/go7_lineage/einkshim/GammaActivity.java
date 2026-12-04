package io.github.go7_lineage.einkshim;

import android.os.Bundle;

import androidx.fragment.app.Fragment;

import com.android.settingslib.collapsingtoolbar.CollapsingToolbarBaseActivity;

public class GammaActivity extends CollapsingToolbarBaseActivity {
    private static final String TAG = "gamma";

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (state == null) {
            getSupportFragmentManager().beginTransaction()
                    .replace(com.android.settingslib.collapsingtoolbar.R.id.content_frame,
                            new GammaFragment(), TAG)
                    .commit();
        }
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        Fragment f = getSupportFragmentManager().findFragmentByTag(TAG);
        if (focus && f instanceof GammaFragment) ((GammaFragment) f).load();
    }
}
