package com.wrappy.link;

import android.Manifest;
import android.annotation.SuppressLint;
import android.app.Notification;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.pm.PackageManager;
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
import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaFormat;
import android.media.MediaRecorder;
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

import org.json.JSONObject;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.TimeUnit;

/** Send the picture of the camera to the Mac, which shows it to its apps as a webcam. */
public final class CameraService extends Service {
    static final String STOP = "com.wrappy.link.STOP_CAMERA";
    private static final int FPS = 30;
    private static final int IDLE = 60_000; // ms between two checks that the Mac is still there
    /** How many frames can be on their way: more would only add delay. */
    private static final int LIMIT = 8;
    private static final Size DETAIL = new Size(2560, 1440);

    private static volatile CameraService active;
    private static volatile String mac; // which can use it
    private static volatile Wanted wanted = new Wanted(new JSONObject());

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable idle = this::checkMac;
    private boolean alone; // the Mac was already away at the last check
    private boolean microphone; // Android lets it be used
    private OrientationEventListener orientation;
    private volatile int held; // how the phone is held, in degrees
    private volatile boolean stopped;
    private volatile Stream stream;

    /** Return null if the camera is not shared. */
    static CameraService get() {
        return active;
    }

    /** What the Mac chose. */
    private static final class Wanted {
        final String lens;
        final float zoom;
        final double exposure; // from -1 to 1
        final boolean detail; // more than what is shown, since the Mac will crop it
        final boolean microphone;

        Wanted(JSONObject values) {
            lens = values.optString("lens");
            zoom = (float) Math.max(1, values.optDouble("zoom", 1));
            exposure = values.optDouble("exposure", 0);
            detail = values.optBoolean("detail");
            microphone = values.optBoolean("microphone");
        }
    }

    /** Only this Mac can use the camera. */
    static void use(String fingerprint, JSONObject values) {
        mac = fingerprint;
        set(values);
    }

    /** The lens and the detail are only used by the next connection. */
    static void set(JSONObject values) {
        wanted = new Wanted(values);
        CameraService service = active;
        Stream current = service == null ? null : service.stream;
        if (current != null) {
            current.apply();
        }
    }

    static boolean wantsMicrophone() {
        return wanted.microphone;
    }

    /** The microphone can only be added while an activity is visible. */
    static boolean isReady() {
        CameraService service = active;
        return service != null && (service.microphone || !wanted.microphone);
    }

    /** The light is not available to the rest of the app while the camera is open. */
    static boolean light(boolean on) {
        CameraService service = active;
        Stream current = service == null ? null : service.stream;
        return current != null && current.light(on);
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
        Notification notification = LinkService.notificationBuilder(this, LinkService.CHANNEL_SCREEN)
                .setContentTitle("Webcam of your Mac")
                .setContentText("The camera is only on while an app of the Mac uses it")
                .setOngoing(true)
                .setShowWhen(false)
                .setContentIntent(PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class),
                        PendingIntent.FLAG_IMMUTABLE))
                .addAction(new Notification.Action.Builder(null, "Stop", stop).build())
                .build();
        microphone = checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED;
        if (Build.VERSION.SDK_INT >= 30) {
            startForeground(3, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_CAMERA
                    | (microphone ? ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE : 0));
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

    // the camera is off meanwhile, so it can wait for a call of the Mac
    private void checkMac() {
        boolean away = !LinkService.isConnected(mac);
        if (away && alone) {
            end();
            return;
        }
        alone = away;
        handler.postDelayed(idle, IDLE);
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
     * After a line of JSON, which gives the lenses, it is in the format of Wrappy (see PacketWriter), with the
     * rotation to apply in each session. The Mac answers one byte for each frame it receives.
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
                alone = false;
                handler.postDelayed(idle, IDLE);
            }
        }
    }

    /** Send the sound of the microphone, until the Mac closes it: 16 bits, 48 kHz, one channel, little endian. */
    void listen(OutputStream out) throws IOException {
        AudioRecord record = null;
        try {
            record = microphone ? createRecord() : null;
            if (record != null) {
                record.startRecording();
            }
        } catch (RuntimeException e) {
            Log.w("WrappyLink", "The microphone is not available", e);
            if (record != null) {
                record.release();
                record = null;
            }
        }
        if (record == null) {
            out.write((Json.of("error", "The microphone of the phone is not allowed") + "\n").getBytes(StandardCharsets.UTF_8));
            out.flush();
            return;
        }
        try {
            out.write("{\"ready\":true}\n".getBytes(StandardCharsets.UTF_8));
            byte[] pcm = new byte[480 * 2]; // 10 ms
            while (!stopped) {
                int size = record.read(pcm, 0, pcm.length);
                if (size <= 0) {
                    return;
                }
                out.write(pcm, 0, size);
                out.flush();
            }
        } finally {
            record.release();
        }
    }

    @SuppressLint("MissingPermission") // see microphone
    private static AudioRecord createRecord() {
        return new AudioRecord.Builder().setAudioSource(MediaRecorder.AudioSource.CAMCORDER)
                .setAudioFormat(new AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                        .setSampleRate(48000).setChannelMask(AudioFormat.CHANNEL_IN_MONO).build())
                .setBufferSizeInBytes(48000 / 5 * 2).build();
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
        private Lens lens;
        private Handler thread;
        private CameraCaptureSession session; // only used by its thread, as the request
        private CaptureRequest.Builder request;
        private boolean light;

        Stream(InputStream in, OutputStream out) {
            this.in = in;
            this.out = out;
            writer = new PacketWriter(out);
        }

        void run() throws IOException {
            HandlerThread looper = new HandlerThread("camera");
            looper.start();
            thread = new Handler(looper.getLooper());
            MediaCodec codec = null;
            Surface surface = null;
            try {
                CameraManager cameras = getSystemService(CameraManager.class);
                List<Lens> lenses = Lens.all(cameras);
                lens = choose(lenses);
                Size size = size(lens.about, wanted.detail);
                codec = createEncoder(size);
                surface = codec.createInputSurface();
                codec.start();
                open(cameras, surface);
                line(Json.of("ready", true, "lens", lens.id, "lenses", Lens.toJson(lenses)).toString());
                ready = true;
                Thread reader = new Thread(this::readAnswers, "wrappy-task");
                reader.start();
                writer.codec(PacketWriter.H264);
                drain(codec, size, lens.about.get(CameraCharacteristics.SENSOR_ORIENTATION));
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
                looper.quitSafely();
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
        private void open(CameraManager cameras, Surface surface) throws CameraAccessException, IOException {
            BlockingQueue<Boolean> opened = new ArrayBlockingQueue<>(4);
            cameras.openCamera(lens.id, new CameraDevice.StateCallback() {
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
            request = camera.createCaptureRequest(CameraDevice.TEMPLATE_RECORD);
            request.addTarget(surface);
            request.set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE, fps(lens.about));
            camera.createCaptureSession(new SessionConfiguration(SessionConfiguration.SESSION_REGULAR,
                    Collections.singletonList(new OutputConfiguration(surface)), thread::post,
                    new CameraCaptureSession.StateCallback() {
                        @Override
                        public void onConfigured(CameraCaptureSession configured) {
                            session = configured;
                            opened.offer(repeat());
                        }

                        @Override
                        public void onConfigureFailed(CameraCaptureSession session) {
                            opened.offer(false);
                        }
                    }));
            expect(opened);
        }

        // in its thread
        private boolean repeat() {
            Wanted now = wanted;
            if (Build.VERSION.SDK_INT >= 30) {
                request.set(CaptureRequest.CONTROL_ZOOM_RATIO, Math.min(now.zoom, lens.maxZoom()));
            }
            request.set(CaptureRequest.CONTROL_AE_EXPOSURE_COMPENSATION, lens.exposure(now.exposure));
            if (lens.hasLight()) {
                request.set(CaptureRequest.FLASH_MODE, light
                        ? CaptureRequest.FLASH_MODE_TORCH : CaptureRequest.FLASH_MODE_OFF);
            }
            try {
                session.setRepeatingRequest(request.build(), null, thread);
                return true;
            } catch (CameraAccessException | RuntimeException e) {
                return false; // closed meanwhile
            }
        }

        void apply() {
            Handler current = thread;
            if (current != null) {
                current.post(() -> {
                    if (session != null) {
                        repeat();
                    }
                });
            }
        }

        boolean light(boolean on) {
            Handler current = thread;
            return current != null && lens != null && lens.hasLight() && current.post(() -> {
                light = on;
                if (session != null) {
                    repeat();
                }
            });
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
            Rate rate = new Rate(bitRate(size));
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
                        if (rate.update(sent.size() >= LIMIT * 3 / 4, info.presentationTimeUs)) {
                            set(codec, MediaCodec.PARAMETER_KEY_VIDEO_BITRATE, rate.get());
                        }
                        if (skipping) {
                            // the next frames need the one which is skipped: start again from a complete one
                            if (sent.size() >= LIMIT / 2 || !key) {
                                if (sent.size() < LIMIT / 2) {
                                    set(codec, MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0);
                                }
                                ++skipped;
                                continue;
                            }
                            skipping = false;
                        }
                    }
                    int upright = Lens.rotation(sensor, held, lens.front);
                    if (upright != rotation) {
                        rotation = upright;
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

    private static Lens choose(List<Lens> lenses) throws IOException {
        if (lenses.isEmpty()) {
            throw new IOException("This phone has no camera");
        }
        Lens first = null;
        for (Lens lens : lenses) {
            if (lens.id.equals(wanted.lens)) {
                return lens;
            }
            if (first == null && !lens.front) {
                first = lens;
            }
        }
        return first == null ? lenses.get(0) : first;
    }

    // the biggest one up to 1920x1080, in the shape of a webcam if possible, or the next one to show a part of it
    private static Size size(CameraCharacteristics about, boolean detail) throws IOException {
        Size best = null;
        if (detail && canEncode(DETAIL)) {
            for (Size size : about.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)
                    .getOutputSizes(SurfaceTexture.class)) {
                if (size.equals(DETAIL)) {
                    return size;
                }
            }
        }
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

    private static boolean canEncode(Size size) {
        for (MediaCodecInfo codec : new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos()) {
            if (codec.isEncoder() && codec.isHardwareAccelerated()
                    && Arrays.asList(codec.getSupportedTypes()).contains(MediaFormat.MIMETYPE_VIDEO_AVC)
                    && codec.getCapabilitiesForType(MediaFormat.MIMETYPE_VIDEO_AVC).getVideoCapabilities()
                            .areSizeAndRateSupported(size.getWidth(), size.getHeight(), FPS)) {
                return true;
            }
        }
        return false;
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
        format.setInteger(MediaFormat.KEY_BIT_RATE, bitRate(size));
        format.setInteger(MediaFormat.KEY_FRAME_RATE, FPS);
        format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 10);
        format.setInteger(MediaFormat.KEY_PRIORITY, 0); // real time
        format.setInteger(MediaFormat.KEY_LATENCY, 1); // do not keep the frames
        MediaCodec codec = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_VIDEO_AVC);
        try {
            codec.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
            return codec;
        } catch (RuntimeException e) {
            codec.release();
            throw e;
        }
    }

    private static int bitRate(Size size) {
        return size.equals(DETAIL) ? 14_000_000 : 8_000_000;
    }

    private static void set(MediaCodec codec, String parameter, int value) {
        Bundle parameters = new Bundle();
        parameters.putInt(parameter, value);
        codec.setParameters(parameters);
    }
}
