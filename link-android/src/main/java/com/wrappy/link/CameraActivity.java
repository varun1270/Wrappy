package com.wrappy.link;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Bundle;

/** Start the camera for the Mac: Android only lets it start from something visible. */
public final class CameraActivity extends Activity {
    private boolean asking;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        setTurnScreenOn(true);
        asking = state != null;
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED) {
            startForegroundService(new Intent(this, CameraService.class));
            finish();
        } else if (!asking) {
            asking = true;
            requestPermissions(new String[]{Manifest.permission.CAMERA}, 1);
        }
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        // empty if the question was interrupted: onResume() is called in all the cases
        if (results.length > 0 && results[0] != PackageManager.PERMISSION_GRANTED) {
            LinkService.send(Json.of("type", "message", "text", "The camera is not allowed on the phone"));
            finish();
        }
    }
}
