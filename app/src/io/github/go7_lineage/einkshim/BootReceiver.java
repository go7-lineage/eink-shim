package io.github.go7_lineage.einkshim;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/** Sets the frame rate limit of the current mode after boot, for builds and users that have none stored yet */
public class BootReceiver extends BroadcastReceiver {
    @Override
    public void onReceive(Context context, Intent intent) {
        Props.syncFrameRate(context);
        Tiles.refreshNow(context);
    }
}
