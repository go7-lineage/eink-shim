package io.github.go7_lineage.einkshim;

import androidx.fragment.app.Fragment;

public class PresetsActivity extends PageActivity {
    @Override
    Fragment newPage() {
        return new PresetsFragment();
    }
}
