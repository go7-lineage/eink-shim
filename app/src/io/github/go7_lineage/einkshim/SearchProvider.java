package io.github.go7_lineage.einkshim;

import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.provider.SearchIndexablesContract;
import android.provider.SearchIndexablesContract.RawData;
import android.provider.SearchIndexablesProvider;

public class SearchProvider extends SearchIndexablesProvider {
    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public Cursor queryXmlResources(String[] projection) {
        return new MatrixCursor(SearchIndexablesContract.INDEXABLES_XML_RES_COLUMNS);
    }

    @Override
    public Cursor queryNonIndexableKeys(String[] projection) {
        return new MatrixCursor(SearchIndexablesContract.NON_INDEXABLES_KEYS_COLUMNS);
    }

    @Override
    public Cursor queryRawData(String[] projection) {
        MatrixCursor c = new MatrixCursor(SearchIndexablesContract.INDEXABLES_RAW_COLUMNS);
        int eink = R.string.app_name;
        int mode = R.string.mode_title;
        add(c, SearchActivity.EINK, R.string.app_name, R.string.homepage_summary, R.string.search_eink_keywords, eink);
        add(c, SearchActivity.PRESETS, R.string.presets_title, 0, R.string.search_presets_keywords, eink);
        add(c, SearchActivity.MODE, R.string.mode_title, 0, R.string.search_mode_keywords, eink);
        add(c, "gc", R.string.gc_title, 0, R.string.search_gc_keywords, mode);
        add(c, "full", R.string.full_title, 0, R.string.search_full_keywords, mode);
        add(c, "flash", R.string.flash_title, R.string.flash_summary, R.string.search_flash_keywords, mode);
        add(c, SearchActivity.DITHER, R.string.dither_title, 0, R.string.search_dither_keywords, mode);
        add(c, SearchActivity.GAMMA, R.string.gamma_title, R.string.gamma_description,
                R.string.search_gamma_keywords, eink);
        add(c, SearchActivity.SLEEP, R.string.sleep_title, R.string.sleep_summary,
                R.string.search_sleep_keywords, eink);
        return c;
    }

    private void add(MatrixCursor c, String key, int title, int summary, int keywords, int screen) {
        Context ctx = getContext();
        c.newRow()
                .add(RawData.COLUMN_TITLE, ctx.getString(title))
                .add(RawData.COLUMN_SUMMARY_ON, summary != 0 ? ctx.getString(summary) : null)
                .add(RawData.COLUMN_KEYWORDS, ctx.getString(keywords))
                .add(RawData.COLUMN_SCREEN_TITLE, ctx.getString(screen))
                .add(RawData.COLUMN_ICON_RESID, R.drawable.ic_eink_homepage)
                .add(RawData.COLUMN_INTENT_ACTION, SearchActivity.ACTION)
                .add(RawData.COLUMN_INTENT_TARGET_PACKAGE, ctx.getPackageName())
                .add(RawData.COLUMN_INTENT_TARGET_CLASS, SearchActivity.class.getName())
                .add(RawData.COLUMN_KEY, SearchActivity.PREFIX + key);
    }
}
