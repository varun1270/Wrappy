package com.wrappy.link;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.SurfaceTexture;
import android.hardware.Camera;
import android.os.Bundle;
import android.view.Gravity;
import android.view.TextureView;
import android.widget.FrameLayout;
import android.widget.TextView;

import com.google.zxing.BarcodeFormat;
import com.google.zxing.BinaryBitmap;
import com.google.zxing.DecodeHintType;
import com.google.zxing.PlanarYUVLuminanceSource;
import com.google.zxing.ReaderException;
import com.google.zxing.common.HybridBinarizer;
import com.google.zxing.qrcode.QRCodeReader;

import java.io.IOException;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Scan the QR code shown by the Mac. The pictures are not kept. */
@SuppressWarnings("deprecation") // the first camera API is much shorter for a preview
public final class ScanActivity extends Activity implements TextureView.SurfaceTextureListener {
    private final ExecutorService decoder = Executors.newSingleThreadExecutor();
    private TextureView view;
    private TextView help;
    private Camera camera;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        view = new TextureView(this);
        view.setSurfaceTextureListener(this);
        root.addView(view, new FrameLayout.LayoutParams(-1, -1, Gravity.CENTER));
        help = new TextView(this);
        help.setText("Open Wrappy Link on your Mac, and point at its QR code");
        help.setTextColor(Color.WHITE);
        help.setTextSize(18);
        help.setGravity(Gravity.CENTER);
        int pad = Math.round(24 * getResources().getDisplayMetrics().density);
        help.setPadding(pad, pad, pad, pad * 3);
        root.addView(new ScanFrame(this), new FrameLayout.LayoutParams(-1, -1));
        root.addView(help, new FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM));
        setContentView(root);
    }

    @Override
    public void onSurfaceTextureAvailable(SurfaceTexture texture, int width, int height) {
        try {
            camera = Camera.open();
            if (camera == null) {
                throw new RuntimeException("No camera");
            }
            Camera.Parameters parameters = camera.getParameters();
            Camera.Size best = null;
            for (Camera.Size size : parameters.getSupportedPreviewSizes()) {
                if (size.width <= 1920 && (best == null || size.width * size.height > best.width * best.height)) {
                    best = size;
                }
            }
            if (best != null) {
                parameters.setPreviewSize(best.width, best.height);
            }
            List<String> modes = parameters.getSupportedFocusModes();
            if (modes.contains(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE)) {
                parameters.setFocusMode(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE);
            }
            // a screen is much brighter than what is around it
            parameters.setExposureCompensation(parameters.getMinExposureCompensation() / 2);
            camera.setParameters(parameters);
            Camera.CameraInfo info = new Camera.CameraInfo();
            Camera.getCameraInfo(0, info);
            camera.setDisplayOrientation(info.orientation % 360); // the activity is in portrait
            Camera.Size size = camera.getParameters().getPreviewSize();
            // fill the screen without distortion: the preview is rotated
            float ratio = Math.max((float) width / size.height, (float) height / size.width);
            view.setScaleX(ratio * size.height / width);
            view.setScaleY(ratio * size.width / height);
            camera.setPreviewTexture(texture);
            camera.startPreview();
            next();
        } catch (IOException | RuntimeException e) {
            finish();
        }
    }

    private void next() {
        if (camera != null) {
            camera.setOneShotPreviewCallback((data, source) -> {
                Camera.Size size = source.getParameters().getPreviewSize();
                decoder.execute(() -> decode(data, size.width, size.height));
            });
        }
    }

    private void decode(byte[] data, int width, int height) {
        try {
            String text = new QRCodeReader().decode(new BinaryBitmap(new HybridBinarizer(
                    new PlanarYUVLuminanceSource(data, width, height, 0, 0, width, height, false))),
                    Map.of(DecodeHintType.POSSIBLE_FORMATS, List.of(BarcodeFormat.QR_CODE),
                            DecodeHintType.TRY_HARDER, true)).getText();
            if (PairingCode.parse(text) != null) {
                runOnUiThread(() -> {
                    setResult(RESULT_OK, new Intent().putExtra("code", text));
                    finish();
                });
                return;
            }
            runOnUiThread(() -> help.setText(text.startsWith("WIFI:T:ADB")
                    ? "This code is for wireless debugging, which is not needed. Open the app Wrappy Link on your Mac"
                    : "This is another code. Open the app Wrappy Link on your Mac"));
        } catch (ReaderException e) {
            // no code in this picture
        }
        runOnUiThread(this::next);
    }

    @Override
    public void onSurfaceTextureSizeChanged(SurfaceTexture texture, int width, int height) {
    }

    @Override
    public void onSurfaceTextureUpdated(SurfaceTexture texture) {
    }

    @Override
    public boolean onSurfaceTextureDestroyed(SurfaceTexture texture) {
        if (camera != null) {
            camera.release();
            camera = null;
        }
        return true;
    }

    @Override
    protected void onDestroy() {
        decoder.shutdownNow();
        super.onDestroy();
    }
}
