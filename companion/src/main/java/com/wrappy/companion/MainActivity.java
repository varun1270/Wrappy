package com.wrappy.companion;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.media.projection.MediaProjectionManager;
import android.os.Bundle;
import android.provider.Settings;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

/** The development build exposes local permission and capture checks only. */
public final class MainActivity extends Activity {
    private static final int CAPTURE_REQUEST = 1;

    @Override
    public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(48, 64, 48, 48);
        layout.setGravity(Gravity.TOP);
        TextView title = new TextView(this);
        title.setText("Wrappy Companion — development");
        title.setTextSize(24);
        layout.addView(title);
        TextView info = new TextView(this);
        info.setText("This development build can test Android screen capture. "
                + "It cannot yet connect to your Mac. No screen video leaves the phone.");
        info.setTextSize(16);
        info.setPadding(0, 24, 0, 24);
        layout.addView(info);
        Button test = new Button(this);
        test.setText("Test screen capture");
        test.setOnClickListener(v -> {
            MediaProjectionManager manager = (MediaProjectionManager)
                    getSystemService(Context.MEDIA_PROJECTION_SERVICE);
            startActivityForResult(manager.createScreenCaptureIntent(), CAPTURE_REQUEST);
        });
        layout.addView(test);
        Button stop = new Button(this);
        stop.setText("Stop capture test");
        stop.setOnClickListener(v -> stopService(new Intent(this, CaptureService.class)));
        layout.addView(stop);
        Button settings = new Button(this);
        settings.setText("Accessibility settings");
        settings.setOnClickListener(v -> startActivity(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS)));
        layout.addView(settings);
        setContentView(layout);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == CAPTURE_REQUEST && resultCode == RESULT_OK && data != null) {
            Intent service = new Intent(this, CaptureService.class);
            service.putExtra(CaptureService.EXTRA_RESULT_CODE, resultCode);
            service.putExtra(CaptureService.EXTRA_RESULT_DATA, data);
            startForegroundService(service);
        }
    }
}
