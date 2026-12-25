package com.wrappy.link;

import android.app.Notification;
import android.app.PendingIntent;
import android.app.RemoteInput;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.service.notification.NotificationListenerService;
import android.service.notification.StatusBarNotification;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** Show the notifications on the Mac, and answer them from there. */
public final class NotificationsService extends NotificationListenerService {
    private static volatile NotificationsService active;

    static NotificationsService get() {
        return active;
    }

    @Override
    public void onListenerConnected() {
        active = this;
        LinkService.changed();
        LinkService.sendAll(all());
    }

    @Override
    public void onListenerDisconnected() {
        active = null;
        LinkService.changed();
    }

    @Override
    public void onNotificationPosted(StatusBarNotification posted) {
        JSONObject json = describe(posted);
        if (json != null) {
            LinkService.send(json);
        }
    }

    @Override
    public void onNotificationRemoved(StatusBarNotification removed) {
        LinkService.send(Json.of("type", "notification-removed", "key", removed.getKey()));
    }

    /** The current notifications, the oldest first. */
    JSONObject[] all() {
        try {
            StatusBarNotification[] list = getActiveNotifications();
            java.util.Arrays.sort(list, (a, b) -> Long.compare(a.getPostTime(), b.getPostTime()));
            java.util.List<JSONObject> result = new java.util.ArrayList<>();
            for (StatusBarNotification posted : list) {
                JSONObject json = describe(posted);
                if (json != null) {
                    json.put("old", true); // already seen on the phone
                    result.add(json);
                }
            }
            return result.toArray(new JSONObject[0]);
        } catch (RuntimeException | JSONException e) {
            return new JSONObject[0];
        }
    }

    // return null if it is not worth showing
    private JSONObject describe(StatusBarNotification posted) {
        Notification notification = posted.getNotification();
        boolean call = Notification.CATEGORY_CALL.equals(notification.category);
        if (posted.getPackageName().equals(getPackageName())
                || notification.visibility == Notification.VISIBILITY_SECRET
                || (notification.flags & Notification.FLAG_GROUP_SUMMARY) != 0
                || (posted.isOngoing() && !call)
                || Notification.CATEGORY_TRANSPORT.equals(notification.category)) {
            return null;
        }
        Bundle extras = notification.extras;
        String title = text(extras.getCharSequence(Notification.EXTRA_TITLE));
        String text = text(extras.getCharSequence(Notification.EXTRA_BIG_TEXT));
        if (text.isEmpty()) {
            text = text(extras.getCharSequence(Notification.EXTRA_TEXT));
        }
        if (title.isEmpty() && text.isEmpty()) {
            return null;
        }
        JSONArray actions = new JSONArray();
        if (notification.actions != null) {
            for (int i = 0; i < notification.actions.length; ++i) {
                Notification.Action action = notification.actions[i];
                actions.put(Json.of("index", i, "title", text(action.title),
                        "reply", replyInput(action) != null));
            }
        }
        String app = posted.getPackageName();
        try {
            PackageManager packages = getPackageManager();
            app = packages.getApplicationLabel(packages.getApplicationInfo(app, 0)).toString();
        } catch (PackageManager.NameNotFoundException e) {
            // keep the package
        }
        return Json.of("type", "notification", "key", posted.getKey(), "package", posted.getPackageName(),
                "app", app, "title", title, "text", text, "time", posted.getPostTime(), "call", call,
                "actions", actions);
    }

    private static String text(CharSequence text) {
        String string = text == null ? "" : text.toString().trim();
        return string.length() > 2000 ? string.substring(0, 2000) : string;
    }

    private static RemoteInput replyInput(Notification.Action action) {
        if (action.getRemoteInputs() != null) {
            for (RemoteInput input : action.getRemoteInputs()) {
                if (input.getAllowFreeFormInput()) {
                    return input;
                }
            }
        }
        return null;
    }

    void dismiss(String key) {
        cancelNotification(key);
    }

    /** Execute an action of a notification, with a text if it is a reply. */
    boolean act(String key, int index, String reply) {
        StatusBarNotification[] list = getActiveNotifications(new String[]{key});
        if (list == null || list.length != 1) {
            return false;
        }
        Notification notification = list[0].getNotification();
        try {
            if (index < 0) {
                if (notification.contentIntent == null) {
                    return false;
                }
                send(notification.contentIntent, null);
                return true;
            }
            if (notification.actions == null || index >= notification.actions.length) {
                return false;
            }
            Notification.Action action = notification.actions[index];
            Intent fill = null;
            if (reply != null) {
                RemoteInput input = replyInput(action);
                if (input == null) {
                    return false;
                }
                Bundle results = new Bundle();
                results.putCharSequence(input.getResultKey(), reply);
                fill = new Intent();
                RemoteInput.addResultsToIntent(action.getRemoteInputs(), fill, results);
            }
            send(action.actionIntent, fill);
            return true;
        } catch (PendingIntent.CanceledException e) {
            return false;
        }
    }

    private void send(PendingIntent intent, Intent fill) throws PendingIntent.CanceledException {
        Bundle options = null;
        if (Build.VERSION.SDK_INT >= 34) {
            options = android.app.ActivityOptions.makeBasic().setPendingIntentBackgroundActivityStartMode(
                    android.app.ActivityOptions.MODE_BACKGROUND_ACTIVITY_START_ALLOWED).toBundle();
        }
        intent.send(this, 0, fill, null, null, null, options);
    }
}
