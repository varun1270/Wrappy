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
        boolean silent = !CameraService.wantsMicrophone() || granted(Manifest.permission.RECORD_AUDIO);
        if (granted(Manifest.permission.CAMERA) && (silent || asking)) { // it works without the microphone
            startForegroundService(new Intent(this, CameraService.class));
            finish();
        } else if (!asking) {
            asking = true;
            requestPermissions(silent ? new String[]{Manifest.permission.CAMERA}
                    : new String[]{Manifest.permission.CAMERA, Manifest.permission.RECORD_AUDIO}, 1);
        }
    }

    private boolean granted(String permission) {
        return checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED;
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        // empty if the question was interrupted: onResume() is called in all the cases
        if (results.length > 0 && !granted(Manifest.permission.CAMERA)) {
            LinkService.send(Json.of("type", "message", "text", "The camera is not allowed on the phone"));
            finish();
        }
    }
}
