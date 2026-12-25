package com.wrappy.link;

import android.app.Activity;
import android.graphics.Color;
import android.media.MediaCodec;
import android.media.MediaFormat;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.PointerIcon;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.TextView;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * This phone as a monitor of the Mac: show the video it sends, on the whole screen, and send what its pen draws.
 *
 * It waits for the Mac when the connection is lost, until the user leaves it or the Mac stops it.
 */
public final class DisplayActivity extends Activity implements SurfaceHolder.Callback {
    private static final long SESSION = 1L << 63;
    private static final long KEY_FRAME = 1L << 61;
    private static final int MAX_PACKET = 1 << 24;

    private static volatile DisplayActivity active;
    private static volatile String mac; // the only one which can use it

    private SurfaceView view;
    private TextView message;
    private volatile Surface surface;
    private volatile int width;
    private volatile int height;
    private volatile DataOutputStream stream; // of the Mac which uses this display
    private final ExecutorService writer = Executors.newSingleThreadExecutor(); // the pen must not wait for the network

    /** Return null if this phone is not ready to be a display. */
    static DisplayActivity get() {
        DisplayActivity activity = active;
        return activity == null || activity.surface == null ? null : activity;
    }

    static void use(String fingerprint) {
        mac = fingerprint;
    }

    /** Whether it is open for this Mac, even if it is not visible now. */
    static boolean isFor(String fingerprint) {
        return active != null && fingerprint.equals(mac);
    }

    static void close() {
        DisplayActivity activity = active;
        if (activity != null) {
            active = null; // now: the Mac may ask for a new one
            activity.runOnUiThread(activity::finish);
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        setTurnScreenOn(true);
        WindowManager.LayoutParams params = getWindow().getAttributes();
        params.layoutInDisplayCutoutMode = Build.VERSION.SDK_INT >= 30
                ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
                : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(params);
        view = new SurfaceView(this);
        view.getHolder().addCallback(this);
        view.setPointerIcon(PointerIcon.getSystemIcon(this, PointerIcon.TYPE_NULL)); // the one of the Mac is in the video
        message = new TextView(this);
        message.setText("Waiting for the Mac…");
        message.setTextColor(Color.WHITE);
        message.setTextSize(17);
        message.setGravity(Gravity.CENTER);
        message.setBackgroundColor(Color.BLACK);
        FrameLayout layout = new FrameLayout(this);
        layout.addView(view);
        layout.addView(message);
        setContentView(layout);
        active = this;
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (!focused) {
            return;
        }
        if (Build.VERSION.SDK_INT >= 30) {
            getWindow().setDecorFitsSystemWindows(false);
            WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                controller.hide(WindowInsets.Type.systemBars());
            }
        } else {
            view.setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
        }
    }

    @Override
    protected void onUserLeaveHint() {
        finish(); // it is not in the recent applications: the user could not come back
    }

    @Override
    public void finish() {
        if (active == this) {
            active = null;
            LinkService.send(Json.of("type", "display-end")); // the Mac removes its monitor
        }
        super.finish();
    }

    @Override
    protected void onDestroy() {
        if (active == this) {
            active = null;
        }
        disconnect();
        writer.shutdown();
        super.onDestroy();
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN) {
            view.requestUnbufferedDispatch(event); // do not wait for the next frame of this screen
        }
        return draw(event) || super.onTouchEvent(event);
    }

    @Override
    public boolean onGenericMotionEvent(MotionEvent event) {
        return draw(event) || super.onGenericMotionEvent(event); // the pen above the screen
    }

    private boolean draw(MotionEvent event) {
        byte[] pen = Pen.read(event, view.getWidth(), view.getHeight());
        DataOutputStream out = stream;
        if (pen != null && pen.length > 0 && out != null) {
            writer.execute(() -> write(out, pen));
        }
        return pen != null;
    }

    // while it waits, the phone can sleep
    private void setWaiting(boolean waiting) {
        message.setVisibility(waiting ? View.VISIBLE : View.GONE);
        if (waiting) {
            getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        } else {
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        }
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int newWidth, int newHeight) {
        boolean rotated = surface != null && (newWidth != width || newHeight != height);
        width = newWidth;
        height = newHeight;
        if (surface == null) {
            surface = holder.getSurface();
            LinkService.send(Json.of("type", "display-ready"));
        } else if (rotated) {
            new Thread(this::tellSize, "wrappy-task").start(); // it writes to the network
        }
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        surface = null; // the phone is locked, or shows something else: it is ready again later
        disconnect();
    }

    private void tellSize() {
        DataOutputStream out = stream;
        if (out != null) {
            synchronized (out) {
                tell(out, 3, width, height);
            }
        }
    }

    /** Close the connection which uses this display, if any. */
    void disconnect() {
        OutputStream current = stream;
        if (current != null) {
            new Thread(() -> { // it may write to the network
                try {
                    current.close();
                } catch (IOException e) {
                    // already closed
                }
            }, "wrappy-task").start();
        }
    }

    /**
     * Show the video until the connection is closed.
     *
     * The Mac is told when each frame is received (0) and given to the screen (1), with the time of the frame and the
     * clock of this phone, to measure the delay and to send no more than what can be shown. The other answers are 2
     * for an empty packet, 3 when the screen has another size, and 4 for the pen (see Pen).
     */
    void play(InputStream input, OutputStream output) throws IOException {
        DataInputStream in = new DataInputStream(input);
        DataOutputStream out = new DataOutputStream(output);
        MediaCodec codec = null;
        Thread drain = null;
        try {
            synchronized (out) { // the size could change now
                stream = out;
                out.write((Json.of("width", width, "height", height,
                        "dpi", (double) getResources().getDisplayMetrics().xdpi) + "\n").getBytes(StandardCharsets.UTF_8));
                out.flush();
            }
            if (in.readInt() != PacketWriter.H264) {
                throw new IOException("Unknown video");
            }
            for (;;) {
                long header = in.readLong();
                int size = in.readInt();
                if ((header & SESSION) != 0) {
                    stop(codec, drain);
                    codec = null;
                    MediaCodec decoder = createDecoder((int) header, size);
                    codec = decoder;
                    decoder.start();
                    drain = new Thread(() -> drain(decoder, out), "wrappy-display-out");
                    drain.start();
                    runOnUiThread(() -> setWaiting(false));
                    continue;
                }
                if (size == 0) {
                    tell(out, 2, 0, 0);
                    continue;
                }
                if (size < 0 || size > MAX_PACKET || codec == null) {
                    throw new IOException("Invalid size: " + size);
                }
                long time = header & (KEY_FRAME - 1);
                byte[] data = new byte[size];
                in.readFully(data);
                tell(out, 0, time, System.nanoTime() / 1000);
                queue(codec, data, time, (header & KEY_FRAME) != 0);
            }
        } catch (IllegalStateException e) {
            throw new IOException("The video could not be shown", e);
        } finally {
            stream = null;
            stop(codec, drain);
            runOnUiThread(() -> setWaiting(true));
        }
    }

    private static void stop(MediaCodec codec, Thread drain) {
        if (drain != null) {
            drain.interrupt();
            try {
                drain.join();
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        }
        if (codec != null) {
            codec.release();
        }
    }

    private MediaCodec createDecoder(int videoWidth, int videoHeight) throws IOException {
        MediaFormat format = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, videoWidth, videoHeight);
        format.setInteger(MediaFormat.KEY_PRIORITY, 0); // real time
        format.setInteger(MediaFormat.KEY_OPERATING_RATE, 120);
        if (Build.VERSION.SDK_INT >= 30) {
            format.setInteger(MediaFormat.KEY_LOW_LATENCY, 1);
        }
        MediaCodec codec = MediaCodec.createDecoderByType(MediaFormat.MIMETYPE_VIDEO_AVC);
        try {
            codec.configure(format, surface, null, 0);
            return codec;
        } catch (RuntimeException e) {
            codec.release();
            throw new IOException("This phone could not decode the video", e);
        }
    }

    private static void queue(MediaCodec codec, byte[] data, long time, boolean key) throws IOException {
        int index = codec.dequeueInputBuffer(1_000_000);
        ByteBuffer buffer = index < 0 ? null : codec.getInputBuffer(index);
        if (buffer == null || buffer.remaining() < data.length) {
            throw new IOException("The decoder is not ready");
        }
        buffer.put(data);
        codec.queueInputBuffer(index, 0, data.length, time, key ? MediaCodec.BUFFER_FLAG_KEY_FRAME : 0);
    }

    // show each frame as soon as it is decoded
    private static void drain(MediaCodec codec, DataOutputStream out) {
        MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
        try {
            while (!Thread.interrupted()) {
                int index = codec.dequeueOutputBuffer(info, 20_000);
                if (index >= 0) {
                    // the time of the frame is from the clock of the Mac: the screen must not wait for it
                    long now = System.nanoTime();
                    codec.releaseOutputBuffer(index, now);
                    tell(out, 1, info.presentationTimeUs, now / 1000);
                }
            }
        } catch (IllegalStateException e) {
            Log.w("WrappyLink", "The decoder has stopped", e);
        }
    }

    private static void tell(DataOutputStream out, int what, long time, long clock) {
        write(out, ByteBuffer.allocate(17).put((byte) what).putLong(time).putLong(clock).array());
    }

    private static void write(DataOutputStream out, byte[] message) {
        synchronized (out) {
            try {
                out.write(message);
                out.flush();
            } catch (IOException e) {
                // the connection is closed: the reader stops
            }
        }
    }
}
