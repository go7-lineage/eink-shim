package io.github.go7_lineage.einkshim;

import android.os.Bundle;

import androidx.fragment.app.Fragment;

import com.android.settingslib.collapsingtoolbar.CollapsingToolbarBaseActivity;

abstract class PageActivity extends CollapsingToolbarBaseActivity {
    private static final String TAG = "page";

    interface Page {
        void load();
    }

    abstract Fragment newPage();

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (state == null) {
            getSupportFragmentManager().beginTransaction()
                    .replace(com.android.settingslib.collapsingtoolbar.R.id.content_frame,
                            newPage(), TAG)
                    .commit();
        }
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        Fragment f = getSupportFragmentManager().findFragmentByTag(TAG);
        if (focus && f instanceof Page) ((Page) f).load();
    }
}
