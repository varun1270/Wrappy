package com.wrappy.link;

import android.annotation.SuppressLint;
import android.app.Notification;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.SurfaceTexture;
import android.hardware.camera2.CameraAccessException;
import android.hardware.camera2.CameraCaptureSession;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraDevice;
import android.hardware.camera2.CameraManager;
import android.hardware.camera2.CaptureRequest;
import android.hardware.camera2.params.OutputConfiguration;
import android.hardware.camera2.params.SessionConfiguration;
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaFormat;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.util.Log;
import android.util.Range;
import android.util.Size;
import android.view.OrientationEventListener;
import android.view.Surface;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Collections;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.TimeUnit;

/** Send the picture of the camera to the Mac, which shows it to its apps as a webcam. */
public final class CameraService extends Service {
    static final String STOP = "com.wrappy.link.STOP_CAMERA";
    private static final int FPS = 30;
    private static final int IDLE = 30_000; // ms without a Mac
    /** How many frames can be on their way: more would only add delay. */
    private static final int LIMIT = 8;

    private static volatile CameraService active;
    private static volatile String mac; // which can use it

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable idle = this::end;
    private OrientationEventListener orientation;
    private volatile int held; // how the phone is held, in degrees
    private volatile boolean stopped;
    private Stream stream;

    /** Return null if the camera is not shared. */
    static CameraService get() {
        return active;
    }

    /** Only this Mac can use the camera. */
    static void use(String fingerprint) {
        mac = fingerprint;
    }

    static boolean isFor(String fingerprint) {
        return active != null && fingerprint.equals(mac);
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null || STOP.equals(intent.getAction())) {
            end();
            return START_NOT_STICKY;
        }
        PendingIntent stop = PendingIntent.getService(this, 0,
                new Intent(this, CameraService.class).setAction(STOP), PendingIntent.FLAG_IMMUTABLE);
        Notification notification = new Notification.Builder(this, LinkService.CHANNEL_SCREEN)
                .setSmallIcon(R.drawable.ic_link)
                .setContentTitle("Your Mac uses this camera")
                .setContentText("Encrypted, only for the Mac you paired")
                .setOngoing(true)
                .addAction(new Notification.Action.Builder(null, "Stop", stop).build())
                .build();
        if (Build.VERSION.SDK_INT >= 30) {
            startForeground(3, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_CAMERA);
        } else {
            startForeground(3, notification);
        }
        if (active == null) {
            active = this;
            orientation = new OrientationEventListener(this) {
                @Override
                public void onOrientationChanged(int degrees) {
                    int nearest = (degrees + 45) / 90 * 90;
                    // keep the previous one if it lies flat, or is between two of them
                    if (degrees != ORIENTATION_UNKNOWN && Math.abs(degrees - nearest) < 30) {
                        held = nearest % 360;
                    }
                }
            };
            orientation.enable();
            handler.postDelayed(idle, IDLE);
        }
        LinkService.send(Json.of("type", "camera-ready"));
        LinkService.changed();
        return START_NOT_STICKY;
    }

    // by the user, or because the Mac is away
    private void end() {
        if (active == this) {
            LinkService.send(Json.of("type", "camera-end"));
        }
        stopSelf();
    }

    @Override
    public void onDestroy() {
        stopped = true;
        active = null;
        handler.removeCallbacks(idle);
        if (orientation != null) {
            orientation.disable();
        }
        LinkService.changed();
        super.onDestroy();
    }

    /**
     * Send the video until the Mac or the user stops it.
     *
     * After a line of JSON, it is in the format of Wrappy (see PacketWriter), with the rotation to apply in each
     * session. The Mac answers one byte for each frame it receives.
     */
    void play(InputStream in, OutputStream out) throws IOException {
        Stream current = new Stream(in, out);
        synchronized (this) {
            if (stream != null) {
                stream.closed = true; // its connection may be lost, without being closed
            }
            for (int i = 0; stream != null && i < 60; ++i) {
                try {
                    wait(50);
                } catch (InterruptedException e) {
                    throw new IOException(e);
                }
            }
            if (stream != null) {
                throw new IOException("The camera is already used");
            }
            stream = current;
        }
        handler.removeCallbacks(idle);
        PowerManager.WakeLock awake = getSystemService(PowerManager.class)
                .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "wrappy:camera");
        awake.acquire(12 * 3600 * 1000L);
        try {
            current.run();
        } finally {
            awake.release();
            synchronized (this) {
                stream = null;
                notifyAll();
            }
            if (!stopped) {
                handler.postDelayed(idle, IDLE);
            }
        }
    }

    /** The video, during one connection. */
    private final class Stream {
        private final InputStream in;
        private final OutputStream out;
        private final PacketWriter writer;
        private final ConcurrentLinkedQueue<Long> sent = new ConcurrentLinkedQueue<>(); // times of the frames, in us
        private final long[] delays = new long[3000]; // of the last frames, in us
        private int count;
        private int skipped;
        private volatile boolean closed;
        private boolean ready;
        private volatile String error;
        private CameraDevice camera;

        Stream(InputStream in, OutputStream out) {
            this.in = in;
            this.out = out;
            writer = new PacketWriter(out);
        }

        void run() throws IOException {
            HandlerThread thread = new HandlerThread("camera");
            thread.start();
            MediaCodec codec = null;
            Surface surface = null;
            try {
                CameraManager cameras = getSystemService(CameraManager.class);
                String id = choose(cameras);
                CameraCharacteristics about = cameras.getCameraCharacteristics(id);
                Size size = size(about);
                codec = createEncoder(size);
                surface = codec.createInputSurface();
                codec.start();
                open(cameras, id, about, surface, new Handler(thread.getLooper()));
                line("{\"ready\":true}");
                ready = true;
                Thread reader = new Thread(this::readAnswers, "wrappy-task");
                reader.start();
                writer.codec(PacketWriter.H264);
                drain(codec, size, about.get(CameraCharacteristics.SENSOR_ORIENTATION));
            } catch (CameraAccessException | RuntimeException e) {
                Log.w("WrappyLink", "The camera is not available", e);
                error = "The camera of the phone is not available";
            } catch (IOException e) {
                if (ready) {
                    throw e; // the Mac is away
                }
                error = e.getMessage();
            } finally {
                closed = true;
                if (camera != null) {
                    camera.close();
                }
                if (codec != null) {
                    codec.release();
                }
                if (surface != null) {
                    surface.release();
                }
                thread.quitSafely();
                report();
            }
            if (error != null) {
                if (!ready) {
                    line(Json.of("error", error).toString());
                }
                throw new IOException(error);
            }
        }

        private void line(String text) throws IOException {
            out.write((text + "\n").getBytes(StandardCharsets.UTF_8));
            out.flush();
        }

        @SuppressLint("MissingPermission") // checked by CameraActivity
        private void open(CameraManager cameras, String id, CameraCharacteristics about, Surface surface, Handler thread)
                throws CameraAccessException, IOException {
            BlockingQueue<Boolean> opened = new ArrayBlockingQueue<>(4);
            cameras.openCamera(id, new CameraDevice.StateCallback() {
                @Override
                public void onOpened(CameraDevice device) {
                    camera = device;
                    opened.offer(true);
                }

                @Override
                public void onDisconnected(CameraDevice device) {
                    fail("Another app uses the camera of the phone");
                }

                @Override
                public void onError(CameraDevice device, int code) {
                    fail("The camera of the phone has stopped (" + code + ")");
                }

                private void fail(String reason) {
                    error = reason;
                    closed = true;
                    opened.offer(false);
                }
            }, thread);
            expect(opened);
            CaptureRequest.Builder request = camera.createCaptureRequest(CameraDevice.TEMPLATE_RECORD);
            request.addTarget(surface);
            request.set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE, fps(about));
            camera.createCaptureSession(new SessionConfiguration(SessionConfiguration.SESSION_REGULAR,
                    Collections.singletonList(new OutputConfiguration(surface)), thread::post,
                    new CameraCaptureSession.StateCallback() {
                        @Override
                        public void onConfigured(CameraCaptureSession session) {
                            try {
                                session.setRepeatingRequest(request.build(), null, thread);
                                opened.offer(true);
                            } catch (CameraAccessException | IllegalStateException e) {
                                opened.offer(false);
                            }
                        }

                        @Override
                        public void onConfigureFailed(CameraCaptureSession session) {
                            opened.offer(false);
                        }
                    }));
            expect(opened);
        }

        private void expect(BlockingQueue<Boolean> opened) throws IOException {
            try {
                if (!Boolean.TRUE.equals(opened.poll(5, TimeUnit.SECONDS))) {
                    throw new IOException(error == null ? "The camera of the phone did not start" : error);
                }
            } catch (InterruptedException e) {
                throw new IOException(e);
            }
        }

        private void drain(MediaCodec codec, Size size, int sensor) throws IOException {
            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            int rotation = -1;
            boolean skipping = false;
            while (!closed && !stopped) {
                int index = codec.dequeueOutputBuffer(info, 100_000);
                if (index < 0) {
                    continue;
                }
                try {
                    ByteBuffer data = codec.getOutputBuffer(index);
                    if (data == null || info.size == 0) {
                        continue;
                    }
                    boolean config = (info.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0;
                    boolean key = (info.flags & MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0;
                    if (!config) {
                        if (sent.size() >= LIMIT && !skipping) {
                            skipping = true;
                        }
                        if (skipping) {
                            // the next frames need the one which is skipped: start again from a complete one
                            if (sent.size() >= LIMIT / 2 || !key) {
                                if (sent.size() < LIMIT / 2) {
                                    requestKeyFrame(codec);
                                }
                                ++skipped;
                                continue;
                            }
                            skipping = false;
                        }
                    }
                    int wanted = (sensor + held) % 360;
                    if (wanted != rotation) {
                        rotation = wanted;
                        writer.size(size.getWidth(), size.getHeight(), rotation);
                    }
                    if (!config) {
                        sent.add(info.presentationTimeUs);
                    }
                    data.position(info.offset).limit(info.offset + info.size);
                    writer.packet(data, info.presentationTimeUs, config, key);
                } finally {
                    codec.releaseOutputBuffer(index, false);
                }
            }
        }

        private void readAnswers() {
            try {
                while (in.read() >= 0) {
                    Long time = sent.poll();
                    if (time != null) {
                        delays[count++ % delays.length] = System.nanoTime() / 1000 - time;
                    }
                }
            } catch (IOException e) {
                // the Mac is away
            }
            closed = true;
            try {
                in.close(); // the frame being written would wait for it
            } catch (IOException e) {
                // already closed
            }
        }

        // from the sensor until the Mac says that it has the frame, so a little more than the real delay
        private void report() {
            long[] sorted = Arrays.copyOf(delays, Math.min(count, delays.length));
            Arrays.sort(sorted);
            if (sorted.length > 0) {
                Log.i("WrappyLink", "camera: " + count + " frames, " + sorted[sorted.length / 2] / 1000 + " ms (median), "
                        + sorted[sorted.length * 95 / 100] / 1000 + " ms (95 %), " + skipped + " skipped");
            }
        }
    }

    private static String choose(CameraManager cameras) throws CameraAccessException, IOException {
        String[] ids = cameras.getCameraIdList();
        for (String id : ids) {
            Integer facing = cameras.getCameraCharacteristics(id).get(CameraCharacteristics.LENS_FACING);
            if (facing != null && facing == CameraCharacteristics.LENS_FACING_BACK) {
                return id; // the first one is the main one
            }
        }
        if (ids.length == 0) {
            throw new IOException("This phone has no camera");
        }
        return ids[0];
    }

    // the biggest one up to 1920x1080, in the shape of a webcam if possible
    private static Size size(CameraCharacteristics about) throws IOException {
        Size best = null;
        for (Size size : about.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)
                .getOutputSizes(SurfaceTexture.class)) {
            if (size.getWidth() <= 1920 && size.getHeight() <= 1080 && (best == null || rank(size) > rank(best))) {
                best = size;
            }
        }
        if (best == null) {
            throw new IOException("The camera of the phone has no usable size");
        }
        return best;
    }

    private static long rank(Size size) {
        boolean wide = size.getWidth() * 9 == size.getHeight() * 16;
        return (wide ? 1L << 40 : 0) + (long) size.getWidth() * size.getHeight();
    }

    // steady if possible: the range whose lowest rate is the highest
    private static Range<Integer> fps(CameraCharacteristics about) {
        Range<Integer> best = null;
        for (Range<Integer> range : about.get(CameraCharacteristics.CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES)) {
            if (range.getUpper() <= FPS && (best == null || range.getUpper() > best.getUpper()
                    || (range.getUpper().equals(best.getUpper()) && range.getLower() > best.getLower()))) {
                best = range;
            }
        }
        return best == null ? new Range<>(FPS, FPS) : best;
    }

    private static MediaCodec createEncoder(Size size) throws IOException {
        MediaFormat format = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, size.getWidth(), size.getHeight());
        format.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
        format.setInteger(MediaFormat.KEY_BIT_RATE, 8_000_000);
        format.setInteger(MediaFormat.KEY_FRAME_RATE, FPS);
        format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 10);
        format.setInteger(MediaFormat.KEY_PRIORITY, 0); // real time
        MediaCodec codec = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_VIDEO_AVC);
        try {
            codec.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
            return codec;
        } catch (RuntimeException e) {
            codec.release();
            throw e;
        }
    }

    private static void requestKeyFrame(MediaCodec codec) {
        Bundle parameters = new Bundle();
        parameters.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0);
        codec.setParameters(parameters);
    }
}
