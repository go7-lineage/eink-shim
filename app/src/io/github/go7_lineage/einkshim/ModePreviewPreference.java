package io.github.go7_lineage.einkshim;

import android.content.Context;
import android.util.AttributeSet;
import android.view.MotionEvent;

import androidx.preference.Preference;
import androidx.preference.PreferenceViewHolder;

public final class ModePreviewPreference extends Preference {
    public ModePreviewPreference(Context context, AttributeSet attrs) {
        super(context, attrs);
        setLayoutResource(R.layout.mode_preview);
        setSelectable(false);
    }

    @Override
    public void onBindViewHolder(PreferenceViewHolder holder) {
        super.onBindViewHolder(holder);
        holder.findViewById(R.id.preview_scroll).setOnTouchListener((v, e) -> {
            if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
                v.getParent().requestDisallowInterceptTouchEvent(true);
            }
            return false;
        });
    }
}
