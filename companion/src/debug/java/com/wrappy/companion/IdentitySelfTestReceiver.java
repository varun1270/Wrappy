package com.wrappy.companion;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/** Debug-only explicit broadcast to run the Keystore check without UI. */
public final class IdentitySelfTestReceiver extends BroadcastReceiver {
    @Override public void onReceive(Context context, Intent intent) {
        PendingResult result = goAsync();
        new Thread(() -> {
            try { IdentitySelfTest.test(); }
            finally { result.finish(); }
        }, "wrappy-selftest-receiver").start();
    }
}
