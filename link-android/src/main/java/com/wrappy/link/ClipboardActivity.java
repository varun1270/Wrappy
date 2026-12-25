package com.wrappy.link;

import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.widget.Toast;

/** Send the clipboard: Android only lets the app in front of the user read it. */
public final class ClipboardActivity extends Activity {
    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (!focused || isFinishing()) {
            return;
        }
        ClipData clip = getSystemService(ClipboardManager.class).getPrimaryClip();
        CharSequence text = clip == null || clip.getItemCount() == 0 ? null : clip.getItemAt(0).coerceToText(this);
        Toast.makeText(this, send(text), Toast.LENGTH_SHORT).show();
        finish();
        overridePendingTransition(0, 0);
    }

    static String send(CharSequence text) {
        if (text == null || text.length() == 0) {
            return "The clipboard is empty";
        }
        if (LinkService.connectedMacs().isEmpty()) {
            return "No Mac is connected";
        }
        if (text.length() > 200_000) {
            return "This text is too long";
        }
        LinkService.send(Json.of("type", "clipboard", "text", text.toString()));
        return "Copied to your Mac";
    }
}
