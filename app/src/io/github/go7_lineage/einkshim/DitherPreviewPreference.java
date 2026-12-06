package io.github.go7_lineage.einkshim;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;

import androidx.preference.Preference;
import androidx.preference.PreferenceViewHolder;

public final class DitherPreviewPreference extends Preference {
    private static final long REDRAW_MS = 400;

    private View content;

    public DitherPreviewPreference(Context context, AttributeSet attrs) {
        super(context, attrs);
        setLayoutResource(R.layout.dither_preview);
        setSelectable(false);
    }

    @Override
    public void onBindViewHolder(PreferenceViewHolder holder) {
        super.onBindViewHolder(holder);
        content = holder.findViewById(R.id.dither_content);
    }

    void redraw() {
        View v = content;
        if (v == null) return;
        v.setVisibility(View.INVISIBLE);
        v.postDelayed(() -> v.setVisibility(View.VISIBLE), REDRAW_MS);
    }
}
