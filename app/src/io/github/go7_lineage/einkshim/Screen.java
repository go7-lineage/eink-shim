package io.github.go7_lineage.einkshim;

import android.util.Log;
import android.view.View;

final class Screen {
    private static final String TAG = "EinkSettings";
    private static final int UPDATE_FULL = 32;

    private Screen() {
    }

    static void refresh(View v) {
        try {
            View.class.getMethod("refreshScreen", int.class).invoke(v, UPDATE_FULL);
        } catch (ReflectiveOperationException e) {
            Log.w(TAG, "View.refreshScreen is not available", e);
        }
    }
}
