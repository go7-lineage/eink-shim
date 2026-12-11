package io.github.go7_lineage.einkshim;

import android.content.Context;
import android.util.AttributeSet;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.preference.Preference;
import androidx.preference.PreferenceViewHolder;

public final class GammaPreviewPreference extends Preference {
    private static final int[] IMAGES = {
        R.drawable.gamma_preview_tetons,
        R.drawable.gamma_preview_xia_gui,
        R.drawable.gamma_preview_kilimanjaro,
        R.drawable.gamma_preview_yosemite_map,
        R.drawable.gamma_preview_k2,
    };
    private static final int[] PANE_IMAGES = {
        R.drawable.gamma_preview_tetons_pane,
        R.drawable.gamma_preview_xia_gui_pane,
        R.drawable.gamma_preview_kilimanjaro_pane,
        R.drawable.gamma_preview_yosemite_map_pane,
        R.drawable.gamma_preview_k2_pane,
    };
    private static final int[] TITLES = {
        R.string.preview_tetons_title,
        R.string.preview_xia_gui_title,
        R.string.preview_kilimanjaro_title,
        R.string.preview_yosemite_map_title,
        R.string.preview_k2_title,
    };
    private static final int[] CREDITS = {
        R.string.preview_tetons_credit,
        R.string.preview_xia_gui_credit,
        R.string.preview_kilimanjaro_credit,
        R.string.preview_yosemite_map_credit,
        R.string.preview_k2_credit,
    };

    private int page;
    private ImageView image;
    private TextView title;
    private TextView credit;

    public GammaPreviewPreference(Context context, AttributeSet attrs) {
        super(context, attrs);
        setLayoutResource(R.layout.gamma_preview);
        setSelectable(false);
    }

    @Override
    public void onBindViewHolder(PreferenceViewHolder holder) {
        super.onBindViewHolder(holder);
        image = (ImageView) holder.findViewById(R.id.preview_image);
        title = (TextView) holder.findViewById(R.id.preview_title);
        credit = (TextView) holder.findViewById(R.id.preview_credit);
        holder.findViewById(R.id.preview_prev).setOnClickListener(v -> show(page + IMAGES.length - 1));
        holder.findViewById(R.id.preview_next).setOnClickListener(v -> show(page + 1));
        show(page);
    }

    private void show(int p) {
        page = p % IMAGES.length;
        PreviewBox.show(image, IMAGES[page], PANE_IMAGES[page]);
        image.setContentDescription(getContext().getString(TITLES[page]));
        title.setText(TITLES[page]);
        credit.setText(CREDITS[page]);
    }
}
