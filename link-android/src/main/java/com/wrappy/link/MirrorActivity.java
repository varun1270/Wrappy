package com.wrappy.link;

import android.app.Activity;
import android.content.Intent;
import android.media.projection.MediaProjectionConfig;
import android.media.projection.MediaProjectionManager;
import android.os.Build;
import android.os.Bundle;
import android.view.WindowManager;

/** Ask Android for the agreement of the user to share the screen. */
public final class MirrorActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_TURN_SCREEN_ON);
        setTurnScreenOn(true);
        if (state == null) {
            MediaProjectionManager manager = getSystemService(MediaProjectionManager.class);
            startActivityForResult(Build.VERSION.SDK_INT >= 34
                    ? manager.createScreenCaptureIntent(MediaProjectionConfig.createConfigForDefaultDisplay())
                    : manager.createScreenCaptureIntent(), 1);
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (result == RESULT_OK && data != null) {
            startForegroundService(new Intent(this, ScreenService.class).putExtra("consent", data));
        } else {
            LinkService.send(Json.of("type", "message", "text", "Not allowed on the phone"));
        }
        finish();
    }
}
