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
        R.drawable.gamma_preview_three_deuces,
        R.drawable.gamma_preview_union_station,
        R.drawable.gamma_preview_alice,
        R.drawable.gamma_preview_roundhouse_wipers,
        R.drawable.gamma_preview_melencolia,
        R.drawable.gamma_preview_yosemite_map,
    };
    private static final int[] TITLES = {
        R.string.preview_tetons_title,
        R.string.preview_three_deuces_title,
        R.string.preview_union_station_title,
        R.string.preview_alice_title,
        R.string.preview_roundhouse_wipers_title,
        R.string.preview_melencolia_title,
        R.string.preview_yosemite_map_title,
    };
    private static final int[] CREDITS = {
        R.string.preview_tetons_credit,
        R.string.preview_three_deuces_credit,
        R.string.preview_union_station_credit,
        R.string.preview_alice_credit,
        R.string.preview_roundhouse_wipers_credit,
        R.string.preview_melencolia_credit,
        R.string.preview_yosemite_map_credit,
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
        image.setImageResource(IMAGES[page]);
        image.setContentDescription(getContext().getString(TITLES[page]));
        title.setText(TITLES[page]);
        credit.setText(CREDITS[page]);
    }
}
