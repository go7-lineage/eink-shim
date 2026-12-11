package io.github.go7_lineage.einkshim;

import android.content.Context;
import android.graphics.Rect;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.ImageView;

final class PreviewBox {
    private static final int PANE_MAX_WIDTH = 1000;
    private static final float PAGE_DP = 712f;
    private static final int MIN_HEIGHT = 360;

    private PreviewBox() {
    }

    static void show(ImageView v, int wide, int pane) {
        Context c = v.getContext();
        Rect window = c.getSystemService(WindowManager.class).getCurrentWindowMetrics().getBounds();
        v.setImageResource(window.width() < PANE_MAX_WIDTH ? pane : wide);
        int fit = Math.round(window.height() - PAGE_DP * c.getResources().getDisplayMetrics().density);
        int height = Math.max(MIN_HEIGHT, Math.min(v.getDrawable().getIntrinsicHeight(), fit));
        ViewGroup.LayoutParams lp = v.getLayoutParams();
        if (lp.height != height) {
            lp.height = height;
            v.setLayoutParams(lp);
        }
    }
}
