package com.wrappy.link;

import android.app.KeyguardManager;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;

/**
 * Turn the hotspot of the phone on or off.
 *
 * Android does not let an app do it: its page of the settings is opened, and its switch is pressed
 * by the ControlService. Otherwise, the user has to do it.
 */
final class Hotspot {
    // not documented, but sent by all the versions of Android
    private static final String CHANGED = "android.net.wifi.WIFI_AP_STATE_CHANGED";
    private static final int OFF = 11;
    private static final int STARTING = 12;
    private static final int ON = 13;
    private static final int TIMEOUT = 8000;
    private static final int ATTEMPTS = 2; // the content of the page can not always be read

    private final Phone phone;
    private final Context context;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final BroadcastReceiver receiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            changed(intent.getIntExtra("wifi_state", 0));
        }
    };
    private volatile int state;
    private Request request;

    /** What the Mac asked last. */
    private static final class Request {
        final boolean on;
        int attempts;

        Request(boolean on) {
            this.on = on;
        }
    }

    Hotspot(Context context, Phone phone) {
        this.context = context;
        this.phone = phone;
        IntentFilter filter = new IntentFilter(CHANGED);
        if (Build.VERSION.SDK_INT >= 33) {
            context.registerReceiver(receiver, filter, Context.RECEIVER_EXPORTED); // it is sent by the system
        } else {
            context.registerReceiver(receiver, filter);
        }
    }

    void close() {
        context.unregisterReceiver(receiver);
        handler.removeCallbacksAndMessages(null);
    }

    static Intent page() {
        return new Intent("android.settings.TETHER_SETTINGS");
    }

    /** Some tablets do not have any. */
    static boolean exists(Context context) {
        return component(context) != null;
    }

    boolean isOn() {
        return state == ON;
    }

    private static ComponentName component(Context context) {
        return page().resolveActivity(context.getPackageManager());
    }

    private void changed(int now) {
        state = now;
        if (request != null && isOn() == request.on && now != STARTING) {
            finish();
        }
        LinkService.changed();
    }

    /** Must be called on the main thread. */
    void set(boolean on) {
        finish();
        if (isOn() == on) {
            LinkService.changed(); // tell it to the Mac
            return;
        }
        request = new Request(on);
        if (needsTap(on)) {
            ask();
        } else {
            open();
        }
    }

    /** Tell if the user has to help, by the notification. */
    boolean needsTap(boolean on) {
        return isOn() != on && (ControlService.get() == null || !phone.canOpenWindows() || !isUnlocked());
    }

    private boolean isUnlocked() {
        return context.getSystemService(PowerManager.class).isInteractive()
                && !context.getSystemService(KeyguardManager.class).isKeyguardLocked();
    }

    private void open() {
        Request current = request;
        ControlService control = ControlService.get();
        ComponentName page = component(context);
        if (control == null || page == null || !phone.start(newPage(), label(current.on))) {
            ask();
            return;
        }
        ++current.attempts;
        // some versions of Android only tell the state when it changes
        control.pressSwitch(page, current.on, () -> changed(current.on ? ON : OFF));
        handler.postDelayed(() -> {
            if (request != current) {
                return; // done, or replaced
            }
            ControlService service = ControlService.get();
            if (service != null) {
                service.undoPress(); // it was not the one of the hotspot
            }
            if (current.attempts < ATTEMPTS && isUnlocked()) {
                open();
            } else {
                ask();
            }
        }, TIMEOUT);
    }

    // always a new page, so that Android tells when it is visible
    private static Intent newPage() {
        return page().addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
    }

    private void ask() {
        Request current = request;
        LinkService.ask(context, newPage(), label(current.on));
        ControlService control = ControlService.get();
        ComponentName page = component(context);
        String what = current.on ? "turn on its hotspot." : "turn off its hotspot.";
        if (control == null || page == null) {
            request = null;
            LinkService.send(Json.of("type", "message", "text",
                    "Tap the notification of Wrappy Link on your phone, then " + what));
            return;
        }
        LinkService.send(Json.of("type", "message", "text",
                "Tap the notification of Wrappy Link on your phone to " + what));
        control.pressSwitch(page, current.on, () -> changed(current.on ? ON : OFF));
        handler.postDelayed(() -> {
            if (request == current) {
                request = null;
                ControlService service = ControlService.get();
                if (service != null) {
                    service.undoPress();
                }
            }
        }, LinkService.ASK_TIMEOUT);
    }

    private static String label(boolean on) {
        return on ? "Tap to turn on the hotspot" : "Tap to turn off the hotspot";
    }

    private void finish() {
        if (request != null) {
            request = null;
            handler.removeCallbacksAndMessages(null);
            ControlService control = ControlService.get();
            if (control != null) {
                control.leavePage();
            }
        }
    }
}
