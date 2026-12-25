package com.wrappy.link;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/** Be ready for the paired Macs once the phone has started. */
public final class BootReceiver extends BroadcastReceiver {
    @Override
    public void onReceive(Context context, Intent intent) {
        if (!Identity.macs(context).isEmpty()) {
            LinkService.start(context);
        }
    }
}
