package com.wrappy.link;

import android.Manifest;
import android.app.Notification;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.graphics.Point;
import android.hardware.display.DisplayManager;
import android.hardware.display.VirtualDisplay;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioPlaybackCaptureConfiguration;
import android.media.AudioRecord;
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaFormat;
import android.media.projection.MediaProjection;
import android.media.projection.MediaProjectionManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.Surface;

import java.io.IOException;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

/** Send the screen and the sound, once the user has accepted it on the phone. */
public final class ScreenService extends Service {
    static final String STOP = "com.wrappy.link.STOP_SCREEN";
    private static final int[] MAX_SIZES = {0, 1920, 1600, 1280, 1024};

    private static volatile ScreenService active;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private volatile MediaProjection projection;
    private VirtualDisplay display;
    private volatile MediaCodec video;
    private volatile boolean stopped;
    private int bestSize; // index in MAX_SIZES

    /** Return null if the screen is not shared. */
    static ScreenService get() {
        return active;
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null || STOP.equals(intent.getAction())) {
            stopSelf();
            return START_NOT_STICKY;
        }
        if (projection != null) {
            LinkService.mirrorReady();
            return START_NOT_STICKY;
        }
        PendingIntent stop = PendingIntent.getService(this, 0,
                new Intent(this, ScreenService.class).setAction(STOP), PendingIntent.FLAG_IMMUTABLE);
        Notification notification = LinkService.notificationBuilder(this, LinkService.CHANNEL_SCREEN)
                .setContentTitle("Your Mac shows this screen")
                .setContentText("Encrypted, only for the Mac you paired")
                .setOngoing(true)
                .setShowWhen(false)
                .setContentIntent(PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class),
                        PendingIntent.FLAG_IMMUTABLE))
                .addAction(new Notification.Action.Builder(null, "Stop", stop).build())
                .build();
        startForeground(2, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION);
        Intent consent = intent.getParcelableExtra("consent");
        MediaProjectionManager manager = getSystemService(MediaProjectionManager.class);
        projection = consent == null ? null : manager.getMediaProjection(android.app.Activity.RESULT_OK, consent);
        if (projection == null) {
            stopSelf();
            return START_NOT_STICKY;
        }
        projection.registerCallback(new MediaProjection.Callback() {
            @Override
            public void onStop() {
                stopSelf();
            }
        }, handler);
        active = this;
        LinkService.mirrorReady();
        LinkService.changed();
        return START_NOT_STICKY;
    }

    @Override
    public void onDestroy() {
        stopped = true;
        active = null;
        synchronized (this) {
            if (display != null) {
                display.release();
                display = null;
            }
        }
        if (projection != null) {
            projection.stop();
        }
        LinkService.changed();
        super.onDestroy();
    }

    private Point screenSize() {
        Point size = new Point();
        getSystemService(DisplayManager.class).getDisplay(Display.DEFAULT_DISPLAY).getRealSize(size);
        return size;
    }

    private static Point fit(Point screen, int max) {
        float scale = max == 0 ? 1 : Math.min(1, (float) max / Math.max(screen.x, screen.y));
        return new Point(Math.round(screen.x * scale) & ~7, Math.round(screen.y * scale) & ~7);
    }

    private static MediaCodec createEncoder(Point size) throws IOException {
        MediaFormat format = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC, size.x, size.y);
        format.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
        format.setInteger(MediaFormat.KEY_BIT_RATE, 8_000_000);
        format.setInteger(MediaFormat.KEY_FRAME_RATE, 60);
        format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 10);
        format.setLong(MediaFormat.KEY_REPEAT_PREVIOUS_FRAME_AFTER, 100_000);
        MediaCodec codec = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_VIDEO_AVC);
        try {
            codec.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
            return codec;
        } catch (RuntimeException e) {
            codec.release();
            throw e;
        }
    }

    /** Send the video until the Mac or the user stops it. */
    void streamVideo(OutputStream out) throws IOException {
        out.write(Arrays.copyOf(Build.MODEL.getBytes(StandardCharsets.UTF_8), 64));
        PacketWriter writer = new PacketWriter(out);
        writer.codec(PacketWriter.H264);
        try {
            while (!stopped) {
                Point screen = screenSize();
                Point size = fit(screen, MAX_SIZES[bestSize]);
                MediaCodec codec;
                try {
                    codec = createEncoder(size);
                } catch (RuntimeException e) {
                    Log.w("WrappyLink", "No encoder for " + size, e);
                    if (++bestSize >= MAX_SIZES.length) {
                        bestSize = 0;
                        throw new IOException("This phone could not encode its screen", e);
                    }
                    continue;
                }
                Surface surface = codec.createInputSurface();
                codec.start();
                video = codec;
                try {
                    showOn(surface, size);
                    writer.size(size.x, size.y);
                    drain(codec, writer, screen);
                } finally {
                    video = null;
                    showOn(null, size);
                    codec.release();
                    surface.release();
                }
            }
        } finally {
            // sharing again requires a new agreement on the phone
            handler.post(this::stopSelf);
        }
    }

    private synchronized void showOn(Surface surface, Point size) throws IOException {
        if (stopped) {
            return;
        }
        int density = getResources().getConfiguration().densityDpi;
        if (display == null && surface != null) {
            display = projection.createVirtualDisplay("Wrappy Link", size.x, size.y, density,
                    DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR, surface, null, null);
        } else if (display != null) {
            if (surface != null) {
                display.resize(size.x, size.y, density);
            }
            display.setSurface(surface);
        }
    }

    // return if the screen has been rotated
    private void drain(MediaCodec codec, PacketWriter writer, Point screen) throws IOException {
        MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
        while (!stopped && screen.equals(screenSize())) {
            int index = codec.dequeueOutputBuffer(info, 100_000);
            if (index < 0) {
                continue;
            }
            try {
                ByteBuffer data = codec.getOutputBuffer(index);
                if (data != null && info.size > 0) {
                    data.position(info.offset).limit(info.offset + info.size);
                    writer.packet(data, info.presentationTimeUs,
                            (info.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0,
                            (info.flags & MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0);
                }
            } finally {
                codec.releaseOutputBuffer(index, false);
            }
        }
    }

    void requestKeyFrame() {
        MediaCodec codec = video;
        if (codec != null) {
            Bundle parameters = new Bundle();
            parameters.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0);
            try {
                codec.setParameters(parameters);
            } catch (IllegalStateException e) {
                // it has just been released
            }
        }
    }

    /** Send the sound played by the apps, if it is allowed. */
    void streamAudio(OutputStream out) throws IOException {
        PacketWriter writer = new PacketWriter(out);
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            writer.codec(0); // no sound, the video continues
            return;
        }
        AudioRecord record = null;
        MediaCodec codec = null;
        try {
            AudioFormat format = new AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                    .setSampleRate(48000).setChannelMask(AudioFormat.CHANNEL_IN_STEREO).build();
            record = new AudioRecord.Builder().setAudioFormat(format).setBufferSizeInBytes(48000)
                    .setAudioPlaybackCaptureConfig(new AudioPlaybackCaptureConfiguration.Builder(projection)
                            .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
                            .addMatchingUsage(AudioAttributes.USAGE_GAME)
                            .addMatchingUsage(AudioAttributes.USAGE_UNKNOWN).build())
                    .build();
            MediaFormat opus = MediaFormat.createAudioFormat(MediaFormat.MIMETYPE_AUDIO_OPUS, 48000, 2);
            opus.setInteger(MediaFormat.KEY_BIT_RATE, 128_000);
            codec = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_AUDIO_OPUS);
            codec.configure(opus, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
            record.startRecording();
            codec.start();
        } catch (RuntimeException | IOException e) {
            Log.w("WrappyLink", "The sound is not available", e);
            if (record != null) {
                record.release();
            }
            if (codec != null) {
                codec.release();
            }
            writer.codec(0);
            return;
        }

        try {
            writer.codec(PacketWriter.OPUS);
            encodeAudio(record, codec, writer);
        } finally {
            record.release();
            codec.release();
        }
    }

    private void encodeAudio(AudioRecord record, MediaCodec codec, PacketWriter writer) throws IOException {
        MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
        byte[] pcm = new byte[960 * 4]; // 20 ms
        long start = System.nanoTime() / 1000;
        long frames = 0;
        while (!stopped) {
            int size = record.read(pcm, 0, pcm.length);
            if (size <= 0) {
                return;
            }
            int input = codec.dequeueInputBuffer(20_000);
            if (input >= 0) {
                codec.getInputBuffer(input).put(pcm, 0, size);
                codec.queueInputBuffer(input, 0, size, start + frames * 1_000_000 / 48000, 0);
            }
            frames += size / 4;
            int index;
            while ((index = codec.dequeueOutputBuffer(info, 0)) >= 0) {
                ByteBuffer data = codec.getOutputBuffer(index);
                if (data != null && info.size > 0) {
                    data.position(info.offset).limit(info.offset + info.size);
                    boolean config = (info.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0;
                    writer.packet(config ? PacketWriter.opusHeader(data) : data, info.presentationTimeUs,
                            config, !config);
                }
                codec.releaseOutputBuffer(index, false);
            }
        }
    }
}
