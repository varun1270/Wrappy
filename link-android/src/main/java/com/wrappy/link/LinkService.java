package com.wrappy.link;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ServiceInfo;
import android.net.Uri;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.BindException;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Semaphore;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicLong;

import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLSocket;

/**
 * Wait for the paired Macs.
 *
 * Every connection is TLS 1.3 with a certificate on both sides; the unknown computers are
 * rejected by the handshake (see Identity). Its first line says what it is for: the
 * messages, the screen, the sound, the input, or a file.
 */
public final class LinkService extends Service {
    static final String CHANNEL = "link";
    static final String CHANNEL_ASK = "ask";
    static final String CHANNEL_SCREEN = "screen";
    static final String ACTION_RING_STOP = "com.wrappy.link.RING_STOP";
    static final String ACTION_OFFER = "com.wrappy.link.OFFER";
    static final int PORT = 47150;
    static final int ASK_TIMEOUT = 60_000;
    private static final int MAX_CONNECTIONS = 24;

    private static volatile LinkService active;
    private static final Handler mainHandler = new Handler(Looper.getMainLooper());
    private static final List<Runnable> listeners = new CopyOnWriteArrayList<>();
    private static final List<Runnable> macListeners = new CopyOnWriteArrayList<>();
    private static final List<Runnable> pulseListeners = new CopyOnWriteArrayList<>();
    private static final List<Runnable> transferListeners = new CopyOnWriteArrayList<>();
    private static volatile TransferSnapshot transferSnapshot;
    private static final AtomicLong ids = new AtomicLong();
    private static final AtomicLong transferIds = new AtomicLong();

    /** Snapshot of the active or recently finished file transfer for live UI progress. */
    static final class TransferSnapshot {
        final long id;
        final String name;
        final boolean sending;
        final long doneBytes;
        final long totalBytes; // -1 if unknown
        final long bytesPerSec;
        final boolean finished;
        final boolean failed;
        final long updatedMs;

        TransferSnapshot(long id, String name, boolean sending, long doneBytes, long totalBytes,
                         long bytesPerSec, boolean finished, boolean failed, long updatedMs) {
            this.id = id;
            this.name = name;
            this.sending = sending;
            this.doneBytes = doneBytes;
            this.totalBytes = totalBytes;
            this.bytesPerSec = bytesPerSec;
            this.finished = finished;
            this.failed = failed;
            this.updatedMs = updatedMs;
        }

        float fraction() {
            if (finished && !failed) {
                return 1f;
            }
            if (totalBytes <= 0) {
                return -1f;
            }
            return Math.max(0f, Math.min(1f, doneBytes / (float) totalBytes));
        }
    }

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Map<Main, Boolean> mains = new ConcurrentHashMap<>();
    private final Set<Main> poseViewers = new HashSet<>(), nearbyViewers = new HashSet<>(); // main thread
    private final Map<Long, Uri> offers = new ConcurrentHashMap<>();
    private final Semaphore slots = new Semaphore(MAX_CONNECTIONS);
    private final AtomicBoolean showing = new AtomicBoolean();
    private Phone phone;
    private Bluetooth bluetooth;
    private PhonePresence presence;
    private volatile ServerSocket server;
    private NsdManager.RegistrationListener registration;
    private WifiManager.WifiLock wifiLock;
    private BroadcastReceiver batteryReceiver;

    // --- For the other classes

    static void start(Context context) {
        try {
            context.startForegroundService(new Intent(context, LinkService.class));
        } catch (RuntimeException e) {
            Log.w("WrappyLink", "Could not start", e);
        }
    }

    static void addListener(Runnable listener) {
        listeners.add(listener);
    }

    static void removeListener(Runnable listener) {
        listeners.remove(listener);
    }

    static void addMacListener(Runnable listener) {
        macListeners.add(listener);
    }

    static void removeMacListener(Runnable listener) {
        macListeners.remove(listener);
    }

    static void addPulseListener(Runnable listener) {
        pulseListeners.add(listener);
    }

    static void removePulseListener(Runnable listener) {
        pulseListeners.remove(listener);
    }

    static void addTransferListener(Runnable listener) {
        transferListeners.add(listener);
    }

    static void removeTransferListener(Runnable listener) {
        transferListeners.remove(listener);
    }

    private static void tellMacListeners() {
        mainHandler.post(() -> {
            for (Runnable listener : macListeners) {
                listener.run();
            }
        });
    }

    private static void tellPulseListeners() {
        mainHandler.post(() -> {
            for (Runnable listener : pulseListeners) {
                listener.run();
            }
        });
    }

    private static void tellTransferListeners() {
        mainHandler.post(() -> {
            for (Runnable listener : transferListeners) {
                listener.run();
            }
        });
    }

    static TransferSnapshot transferSnapshot() {
        return transferSnapshot;
    }

    static JSONObject macPulse() {
        LinkService service = active;
        if (service != null) {
            for (Main main : service.mains.keySet()) {
                if (main.pulse != null) {
                    return main.pulse;
                }
            }
        }
        return null;
    }

    /** The state shown by the app and by the Mac has changed. */
    static void changed() {
        LinkService service = active;
        if (service != null) {
            service.handler.post(service::update);
            if (service.connected()) {
                service.background(() -> send(service.phone.status()));
            }
        }
        tellListeners();
    }

    static boolean isConnected(String mac) {
        LinkService service = active;
        if (service != null) {
            for (Main main : service.mains.keySet()) {
                if (main.mac.equals(mac)) {
                    return true;
                }
            }
        }
        return false;
    }

    private static void tellListeners() {
        mainHandler.post(() -> {
            for (Runnable listener : listeners) {
                listener.run();
            }
        });
    }

    static boolean hasConnectedMac() {
        LinkService service = active;
        return service != null && !service.mains.isEmpty();
    }

    /** The battery and the volume of the connected Mac, or null. */
    static JSONObject macStatus() {
        LinkService service = active;
        if (service != null) {
            for (Main main : service.mains.keySet()) {
                if (main.status != null) {
                    return main.status;
                }
            }
        }
        return null;
    }

    /** The fingerprints of the connected Macs. */
    static java.util.Set<String> connectedMacs() {
        java.util.Set<String> result = new java.util.HashSet<>();
        LinkService service = active;
        if (service != null) {
            for (Main main : service.mains.keySet()) {
                result.add(main.mac);
            }
        }
        return result;
    }

    static void send(JSONObject message) {
        sendAll(message);
    }

    static void sendAll(JSONObject... messages) {
        LinkService service = active;
        if (service != null) {
            for (Main main : service.mains.keySet()) {
                for (JSONObject message : messages) {
                    main.send(message);
                }
            }
        }
    }

    static void mirrorReady() {
        send(Json.of("type", "mirror-ready"));
    }

    static void disconnect(String mac) {
        LinkService service = active;
        if (service != null) {
            for (Main main : service.mains.keySet()) {
                if (main.mac.equals(mac)) {
                    main.close();
                }
            }
        }
    }

    static boolean isRinging() {
        LinkService service = active;
        return service != null && service.phone.isRinging();
    }

    /** Base builder for all app notifications, using the logo and brand accent color. */
    static Notification.Builder notificationBuilder(Context context, String channel) {
        return new Notification.Builder(context, channel)
                .setSmallIcon(R.drawable.ic_logo)
                .setColor(Palette.ACCENT);
    }

    /** Ask the user to open something, when it can not be done from the background. */
    static void ask(Context context, Intent intent, String label) {
        PendingIntent pending = PendingIntent.getActivity(context, (int) ids.incrementAndGet(), intent,
                PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_ONE_SHOT);
        context.getSystemService(NotificationManager.class).notify(10, notificationBuilder(context, CHANNEL_ASK)
                .setContentTitle("From your Mac")
                .setContentText(label)
                .setContentIntent(pending)
                .setAutoCancel(true)
                .setTimeoutAfter(ASK_TIMEOUT)
                .build());
    }

    // --- Service

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onCreate() {
        super.onCreate();
        active = this;
        phone = new Phone(this);
        bluetooth = new Bluetooth(this, phone.hotspot);
        presence = new PhonePresence(this, message -> poseViewers.forEach(main -> main.send(message, true)),
                message -> nearbyViewers.forEach(main -> main.send(message)));
        NotificationManager notifications = getSystemService(NotificationManager.class);
        notifications.createNotificationChannel(new NotificationChannel(CHANNEL, "Connection",
                NotificationManager.IMPORTANCE_MIN));
        notifications.createNotificationChannel(new NotificationChannel(CHANNEL_SCREEN, "Screen shared",
                NotificationManager.IMPORTANCE_LOW));
        notifications.createNotificationChannel(new NotificationChannel(CHANNEL_ASK, "Requests of the Mac",
                NotificationManager.IMPORTANCE_HIGH));
        startForeground(1, notification(), ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
        batteryReceiver = new BroadcastReceiver() {
            private int last = -1;

            @Override
            public void onReceive(Context context, Intent intent) {
                int now = intent.getIntExtra("level", 0) * 2 + (intent.getIntExtra("plugged", 0) != 0 ? 1 : 0);
                if (now != last) {
                    last = now;
                    changed();
                }
            }
        };
        registerReceiver(batteryReceiver, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        Thread thread = new Thread(this::serve, "wrappy-link");
        thread.start();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null && ACTION_RING_STOP.equals(intent.getAction())) {
            phone.ring(false);
            changed();
        } else if (intent != null && ACTION_OFFER.equals(intent.getAction()) && intent.getClipData() != null) {
            // the permission to read these files lasts as long as this service
            ClipData clip = intent.getClipData();
            for (int i = 0; i < clip.getItemCount(); ++i) {
                offer(clip.getItemAt(i).getUri());
            }
        }
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        active = null;
        phone.ring(false);
        bluetooth.close();
        poseViewers.clear();
        nearbyViewers.clear();
        presence.motion(false);
        presence.stopNearby();
        phone.hotspot.close();
        unregisterReceiver(batteryReceiver);
        if (registration != null) {
            getSystemService(NsdManager.class).unregisterService(registration);
        }
        for (Main main : mains.keySet()) {
            main.close();
        }
        close(server);
        super.onDestroy();
    }

    private boolean connected() {
        return !mains.isEmpty();
    }

    private void watchPose(Main main, boolean on) {
        if (on && active == this && mains.containsKey(main)) {
            poseViewers.add(main);
        } else {
            poseViewers.remove(main);
        }
        presence.motion(!poseViewers.isEmpty());
    }

    private void watchNearby(Main main, boolean on) {
        if (!on || active != this || !mains.containsKey(main)) {
            if (nearbyViewers.remove(main) && nearbyViewers.isEmpty()) {
                presence.stopNearby();
            }
            return;
        }
        boolean first = nearbyViewers.isEmpty();
        nearbyViewers.add(main);
        if (first) {
            presence.startNearby();
        } else if (presence.nearby() != null) {
            main.send(presence.nearby());
        }
    }

    private void background(Runnable action) {
        new Thread(action, "wrappy-task").start();
    }

    private Notification notification() {
        Map<String, String> macs = Identity.macs(this);
        String title = "Ready for your Mac";
        String detail = "Waiting on Wi-Fi or Bluetooth";
        for (Main main : mains.keySet()) {
            title = "Connected to " + macs.getOrDefault(main.mac, "your Mac");
            detail = "Encrypted link · Tap to open";
        }
        if (phone.isRinging()) {
            title = "Your Mac is looking for this phone";
            detail = "Tap Stop ringing to silence";
        }
        Notification.Builder builder = notificationBuilder(this, CHANNEL)
                .setContentTitle(title)
                .setContentText(detail)
                .setOngoing(true)
                .setShowWhen(false)
                .setContentIntent(PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class),
                        PendingIntent.FLAG_IMMUTABLE));
        if (phone.isRinging()) {
            builder.addAction(new Notification.Action.Builder(null, "Stop ringing", PendingIntent.getService(this,
                    1, new Intent(this, LinkService.class).setAction(ACTION_RING_STOP),
                    PendingIntent.FLAG_IMMUTABLE)).build());
        }
        return builder.build();
    }

    private void update() {
        if (active == this) {
            getSystemService(NotificationManager.class).notify(1, notification());
            bluetooth.update(); // it may just have been allowed, or the last Mac forgotten
        }
    }

    // keep the Wi-Fi fast while the screen is shown
    private synchronized void setFast(boolean fast) {
        if (wifiLock == null) {
            wifiLock = getSystemService(WifiManager.class)
                    .createWifiLock(WifiManager.WIFI_MODE_FULL_LOW_LATENCY, "wrappy:mirror");
            wifiLock.setReferenceCounted(true); // the screen and the camera can be sent together
        }
        if (fast) {
            wifiLock.acquire();
        } else {
            wifiLock.release();
        }
    }

    // --- Connections

    private void serve() {
        try {
            SSLContext ssl = Identity.sslContext(this);
            ServerSocket socket = new ServerSocket();
            socket.setReuseAddress(true);
            try {
                socket.bind(new InetSocketAddress(PORT));
            } catch (BindException e) {
                socket.bind(new InetSocketAddress(0));
            }
            server = socket;
            handler.post(() -> advertise(socket.getLocalPort()));
            changed();
            ExecutorService threads = Executors.newCachedThreadPool();
            while (active == this) {
                Socket client = socket.accept();
                if (!slots.tryAcquire()) {
                    close(client);
                    continue;
                }
                threads.execute(() -> {
                    try {
                        handle(ssl, client);
                    } catch (IOException | JSONException | RuntimeException e) {
                        Log.d("WrappyLink", "Connection closed: " + e);
                    } finally {
                        close(client);
                        slots.release();
                    }
                });
            }
            threads.shutdownNow();
        } catch (IOException | GeneralSecurityException e) {
            if (active == this) {
                Log.e("WrappyLink", "Could not listen", e);
            }
        }
    }

    static int port() {
        LinkService service = active;
        ServerSocket socket = service == null ? null : service.server;
        return socket == null ? 0 : socket.getLocalPort();
    }

    private void advertise(int port) {
        if (active != this) {
            return;
        }
        NsdServiceInfo info = new NsdServiceInfo();
        info.setServiceName(Identity.networkName(this));
        info.setServiceType("_wrappylink._tcp");
        info.setPort(port);
        registration = new NsdManager.RegistrationListener() {
            @Override
            public void onRegistrationFailed(NsdServiceInfo info, int error) {
                registration = null;
                Log.w("WrappyLink", "Could not advertise: " + error);
            }

            @Override
            public void onUnregistrationFailed(NsdServiceInfo info, int error) {
            }

            @Override
            public void onServiceRegistered(NsdServiceInfo info) {
            }

            @Override
            public void onServiceUnregistered(NsdServiceInfo info) {
            }
        };
        getSystemService(NsdManager.class).registerService(info, NsdManager.PROTOCOL_DNS_SD, registration);
    }

    private static void close(AutoCloseable closeable) {
        try {
            if (closeable != null) {
                closeable.close();
            }
        } catch (Exception e) {
            // nothing more to do
        }
    }

    private void handle(SSLContext ssl, Socket client) throws IOException, JSONException {
        client.setTcpNoDelay(true);
        client.setSoTimeout(8000);
        SSLSocket socket = (SSLSocket) ssl.getSocketFactory()
                .createSocket(client, null, client.getPort(), true);
        socket.setUseClientMode(false);
        socket.setNeedClientAuth(true);
        socket.setEnabledProtocols(new String[]{"TLSv1.3"});
        socket.startHandshake();
        String mac;
        try {
            mac = PairingCode.fingerprint(socket.getSession().getPeerCertificates()[0].getEncoded());
        } catch (java.security.cert.CertificateEncodingException e) {
            throw new IOException(e);
        }

        InputStream in = new BufferedInputStream(socket.getInputStream(), 1 << 16);
        OutputStream out = socket.getOutputStream();
        String line = SafeFiles.readLine(in, 1 << 16);
        if (line == null) {
            return;
        }
        JSONObject request = new JSONObject(line);
        String open = request.getString("open");
        if (open.equals("pair")) {
            pair(mac, in, out);
            return;
        }
        // a session resumed by TLS does not check the certificate again
        if (!Identity.trusts(this, mac)) {
            throw new IOException("Not paired");
        }
        switch (open) {
            case "main":
                socket.setSoTimeout(45_000); // the Mac sends a message every 15 seconds
                new Main(mac, socket, out).run(in);
                break;
            case "video":
            case "audio":
            case "control":
                socket.setSoTimeout(0);
                stream(open, in, out);
                break;
            case "display":
                socket.setSoTimeout(8000); // the Mac sends something every 2 seconds
                display(mac, in, out);
                break;
            case "camera":
                socket.setSoTimeout(8000); // the Mac answers to each frame
                camera(mac, request, in, out);
                break;
            case "microphone":
                microphone(mac, out);
                break;
            case "get":
                socket.setSoTimeout(0);
                get(request, out);
                break;
            case "put":
                socket.setSoTimeout(30_000);
                put(request, in, out);
                break;
            default:
                throw new IOException("Unknown request: " + open);
        }
    }

    private static void writeLine(OutputStream out, JSONObject json) throws IOException {
        out.write((json + "\n").getBytes(StandardCharsets.UTF_8));
        out.flush();
    }

    /** The one of its settings, like "Redmi 13C" or what the user wrote. The model is often only a code. */
    private String phoneName() {
        String name = android.provider.Settings.Global.getString(getContentResolver(), "device_name");
        return name == null || name.trim().isEmpty() ? Build.MODEL : name.trim();
    }

    private void pair(String mac, InputStream in, OutputStream out) throws IOException, JSONException {
        PairingCode code = Identity.pairing();
        if (code == null || !code.fingerprint.equals(mac)) {
            throw new IOException("Not being paired");
        }
        String phoneFingerprint;
        try {
            phoneFingerprint = Identity.fingerprint();
        } catch (GeneralSecurityException e) {
            throw new IOException(e);
        }
        writeLine(out, Json.of("proof", PairingCode.proof(code.secret, phoneFingerprint, mac),
                "name", phoneName()));
        String answer = SafeFiles.readLine(in, 1 << 12);
        if (answer == null || !new JSONObject(answer).optBoolean("ok")) {
            throw new IOException("Refused by the Mac");
        }
        Identity.add(this, code);
        Identity.stopPairing();
        writeLine(out, Json.of("ok", true));
        changed();
    }

    private SafeFiles.Progress reportTransfer(long tid, String name, boolean sending, long totalBytes) {
        long startMs = SystemClock.uptimeMillis();
        long[] lastReport = {0};
        publishTransfer(new TransferSnapshot(tid, name, sending, 0, totalBytes, 0, false, false, startMs));
        return copied -> {
            long now = SystemClock.uptimeMillis();
            if (now - lastReport[0] >= 50 || (totalBytes > 0 && copied >= totalBytes)) {
                lastReport[0] = now;
                long elapsed = Math.max(1L, now - startMs);
                long bps = copied * 1000L / elapsed;
                publishTransfer(new TransferSnapshot(tid, name, sending, copied, totalBytes, bps,
                        false, false, now));
            }
        };
    }

    private void publishTransfer(TransferSnapshot snapshot) {
        transferSnapshot = snapshot;
        tellTransferListeners();
    }

    private void get(JSONObject request, OutputStream out) throws IOException {
        long id = request.optLong("id", -1);
        boolean offered = request.has("id");
        long tid = transferIds.incrementAndGet();
        String name = "File";
        long size = -1;
        long startMs = SystemClock.uptimeMillis();
        long copied = 0;
        try (Phone.Source source = offered ? openOffer(id)
                : request.has("photo") ? phone.openPhoto(request.optLong("photo"))
                : phone.openFile(request.optString("path"))) {
            name = source.name;
            size = source.size;
            SafeFiles.Progress progress = reportTransfer(tid, name, true, size);
            if (source.size < 0) {
                // the size is not known in advance: send it by blocks
                writeLine(out, Json.of("name", source.name, "size", -1));
                DataOutputStream data = new DataOutputStream(out);
                byte[] buffer = new byte[1 << 16];
                int count;
                while ((count = source.input.read(buffer)) > 0) {
                    data.writeInt(count);
                    data.write(buffer, 0, count);
                    copied += count;
                    progress.onBytes(copied);
                }
                data.writeInt(0);
                data.flush();
            } else {
                writeLine(out, Json.of("name", source.name, "size", source.size));
                SafeFiles.copy(source.input, out, source.size, progress);
                copied = source.size;
                out.flush();
            }
            if (offered) {
                offers.remove(id);
            }
            long endMs = SystemClock.uptimeMillis();
            publishTransfer(new TransferSnapshot(tid, name, true, copied, size,
                    copied * 1000L / Math.max(1L, endMs - startMs), true, false, endMs));
        } catch (IOException | RuntimeException e) {
            long endMs = SystemClock.uptimeMillis();
            publishTransfer(new TransferSnapshot(tid, name, true, copied, size, 0, true, true, endMs));
            writeLine(out, Json.of("error", String.valueOf(e.getMessage())));
        }
    }

    private Phone.Source openOffer(long id) throws IOException {
        Uri uri = offers.get(id);
        if (uri == null) {
            throw new IOException("This file is not offered anymore");
        }
        return phone.openUri(uri);
    }

    private void put(JSONObject request, InputStream in, OutputStream out) throws IOException, JSONException {
        String name = request.getString("name");
        long size = request.getLong("size");
        if (size < 0) {
            throw new IOException("Invalid size");
        }
        long tid = transferIds.incrementAndGet();
        long startMs = SystemClock.uptimeMillis();
        SafeFiles.Progress progress = reportTransfer(tid, name, false, size);
        try {
            if (request.has("folder")) {
                String path = phone.save(request.getString("folder"), name, size, in,
                        () -> writeLine(out, Json.of("ready", true)), progress);
                long endMs = SystemClock.uptimeMillis();
                publishTransfer(new TransferSnapshot(tid, name, false, size, size,
                        size * 1000L / Math.max(1L, endMs - startMs), true, false, endMs));
                writeLine(out, Json.of("ok", true, "path", path));
                return;
            }
            phone.save(name, size, in, progress);
            long endMs = SystemClock.uptimeMillis();
            publishTransfer(new TransferSnapshot(tid, name, false, size, size,
                    size * 1000L / Math.max(1L, endMs - startMs), true, false, endMs));
            writeLine(out, Json.of("ok", true));
        } catch (IOException | RuntimeException e) {
            long endMs = SystemClock.uptimeMillis();
            publishTransfer(new TransferSnapshot(tid, name, false, 0, size, 0, true, true, endMs));
            writeLine(out, Json.of("error", String.valueOf(e.getMessage())));
        }
    }

    private void stream(String type, InputStream in, OutputStream out) throws IOException {
        ScreenService screen = ScreenService.get();
        if (screen == null) {
            throw new IOException("The screen is not shared");
        }
        if (type.equals("audio")) {
            screen.streamAudio(out);
            // without sound, the stream stays open
            while (in.read() >= 0) {
                continue;
            }
        } else if (type.equals("control")) {
            Input input = new Input(out);
            try {
                ControlReader.run(in, input);
            } finally {
                input.release();
            }
        } else {
            if (!showing.compareAndSet(false, true)) {
                throw new IOException("The screen is already shown by a Mac");
            }
            setFast(true);
            try {
                screen.streamVideo(out);
            } finally {
                setFast(false);
                showing.set(false);
            }
        }
    }

    private void display(String mac, InputStream in, OutputStream out) throws IOException {
        if (!DisplayActivity.isFor(mac)) {
            writeLine(out, Json.of("error", "The display of the phone is closed", "gone", true));
            return;
        }
        DisplayActivity display = DisplayActivity.get();
        if (display == null) {
            writeLine(out, Json.of("error", "The display of the phone is not visible"));
            return;
        }
        display.disconnect(); // the previous connection may be lost, without being closed
        for (int i = 0; !showing.compareAndSet(false, true); ++i) {
            if (i == 60) {
                writeLine(out, Json.of("error", "The screen of the phone is already in use"));
                return;
            }
            SystemClock.sleep(50);
        }
        setFast(true);
        try {
            display.play(in, out);
        } finally {
            setFast(false);
            showing.set(false);
        }
    }

    private void camera(String mac, JSONObject request, InputStream in, OutputStream out) throws IOException {
        CameraService camera = CameraService.get();
        if (camera == null || !CameraService.isFor(mac)) {
            writeLine(out, Json.of("error", "The camera of the phone is not shared", "gone", true));
            return;
        }
        CameraService.set(request);
        setFast(true);
        try {
            camera.play(in, out);
        } finally {
            setFast(false);
        }
    }

    private void microphone(String mac, OutputStream out) throws IOException {
        CameraService camera = CameraService.get();
        if (camera == null || !CameraService.isFor(mac)) {
            writeLine(out, Json.of("error", "The microphone of the phone is not shared", "gone", true));
            return;
        }
        setFast(true);
        try {
            camera.listen(out);
        } finally {
            setFast(false);
        }
    }

    /** The input of the window which mirrors the screen. */
    private final class Input implements ControlReader.Listener {
        private final DataOutputStream out;

        Input(OutputStream out) {
            this.out = new DataOutputStream(out);
        }

        // nothing can be done once the screen is not shared anymore
        private void control(java.util.function.Consumer<ControlService> action) {
            ControlService control = ControlService.get();
            if (control != null && ScreenService.get() != null) {
                control.run(() -> action.accept(control));
            }
        }

        void release() {
            ControlService control = ControlService.get();
            if (control != null) {
                control.run(control::releaseAll);
            }
        }

        @Override
        public void onKey(boolean down, int keycode, int meta) {
            if (down) {
                control(service -> service.key(keycode, meta));
            }
        }

        @Override
        public void onText(String text) {
            control(service -> service.type(text));
        }

        @Override
        public void onTouch(int action, long pointer, float x, float y) {
            control(service -> service.touch(action, pointer, x, y));
        }

        @Override
        public void onScroll(float x, float y, float horizontal, float vertical) {
            control(service -> service.scroll(x, y, horizontal, vertical));
        }

        @Override
        public void onBack(boolean down) {
            if (down) {
                control(service -> service.key(android.view.KeyEvent.KEYCODE_BACK, 0));
            }
        }

        @Override
        public void onNotifications(boolean settings) {
            control(service -> service.performGlobalAction(
                    settings ? android.accessibilityservice.AccessibilityService.GLOBAL_ACTION_QUICK_SETTINGS
                             : android.accessibilityservice.AccessibilityService.GLOBAL_ACTION_NOTIFICATIONS));
        }

        @Override
        public void onCollapse() {
            control(service -> service.performGlobalAction(
                    android.accessibilityservice.AccessibilityService.GLOBAL_ACTION_BACK));
        }

        @Override
        public void onCopy(boolean cut) {
            control(service -> {
                String text = service.copy(cut);
                if (text != null) {
                    background(() -> sendClipboard(text));
                }
            });
        }

        private void sendClipboard(String text) {
            byte[] bytes = text.getBytes(StandardCharsets.UTF_8);
            if (bytes.length > 200_000) {
                return;
            }
            synchronized (out) {
                try {
                    out.writeByte(0);
                    out.writeInt(bytes.length);
                    out.write(bytes);
                    out.flush();
                } catch (IOException e) {
                    // the window has been closed
                }
            }
        }

        @Override
        public void onPaste(long sequence, String text, boolean paste) {
            setClipboard(text);
            if (paste) {
                control(service -> service.type(text));
            }
            if (sequence != 0) {
                background(() -> {
                    synchronized (out) {
                        try {
                            out.writeByte(1);
                            out.writeLong(sequence);
                            out.flush();
                        } catch (IOException e) {
                            // the window has been closed
                        }
                    }
                });
            }
        }

        @Override
        public void onStartApp(String name) {
            phone.launch(name);
        }

        @Override
        public void onResetVideo() {
            ScreenService screen = ScreenService.get();
            if (screen != null) {
                screen.requestKeyFrame();
            }
        }
    }

    private void setClipboard(String text) {
        handler.post(() -> {
            try {
                getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("Mac", text));
            } catch (RuntimeException e) {
                Log.w("WrappyLink", "Could not set the clipboard", e);
            }
        });
    }

    private void offer(Uri uri) {
        if (uri == null) {
            return;
        }
        long id = ids.incrementAndGet();
        offers.put(id, uri);
        background(() -> {
            try (Phone.Source source = phone.openUri(uri)) {
                send(Json.of("type", "offer", "id", id, "name", source.name, "size", source.size));
            } catch (IOException | RuntimeException e) {
                offers.remove(id);
                Log.w("WrappyLink", "Could not share", e);
            }
        });
    }

    /** The messages exchanged with a Mac, one JSON object per line. */
    private final class Main {
        final String mac;
        volatile JSONObject status; // of the Mac
        volatile JSONObject pulse; // live audio, CPU, thermal telemetry of the Mac
        private final SSLSocket socket;
        private final OutputStream out;
        // so that a slow network does not block the phone
        private final ExecutorService writer = Executors.newSingleThreadExecutor();
        private final AtomicBoolean posePending = new AtomicBoolean();

        Main(String mac, SSLSocket socket, OutputStream out) {
            this.mac = mac;
            this.socket = socket;
            this.out = out;
        }

        void send(JSONObject message) {
            send(message, false);
        }

        void send(JSONObject message, boolean pose) {
            if (pose && !posePending.compareAndSet(false, true)) {
                return;
            }
            try {
                writer.execute(() -> {
                    try {
                        writeLine(out, message);
                    } catch (IOException e) {
                        close();
                    } finally {
                        if (pose) {
                            posePending.set(false);
                        }
                    }
                });
            } catch (java.util.concurrent.RejectedExecutionException e) {
                if (pose) {
                    posePending.set(false);
                }
            }
        }

        void close() {
            // closing a TLS socket may write to the network
            background(() -> LinkService.close(socket));
        }

        void run(InputStream in) throws IOException {
            mains.put(this, true);
            try {
                send(Json.of("type", "hello", "name", phoneName(), "maker", Build.MANUFACTURER,
                        "android", Build.VERSION.RELEASE));
                NotificationsService notifications = NotificationsService.get();
                if (notifications != null) {
                    for (JSONObject notification : notifications.all()) {
                        send(notification);
                    }
                }
                changed();
                String line;
                while ((line = SafeFiles.readLine(in, 1 << 20)) != null) {
                    if (!Identity.trusts(LinkService.this, mac)) {
                        break; // forgotten meanwhile
                    }
                    try {
                        receive(new JSONObject(line));
                    } catch (JSONException | RuntimeException e) {
                        Log.w("WrappyLink", "Invalid message", e);
                    }
                }
            } finally {
                mains.remove(this);
                handler.post(() -> {
                    watchPose(this, false);
                    watchNearby(this, false);
                });
                writer.shutdown();
                changed();
            }
        }

        private void receive(JSONObject message) throws JSONException {
            NotificationsService notifications = NotificationsService.get();
            switch (message.getString("type")) {
                case "ping":
                    send(phone.status());
                    break;
                case "mac-status":
                    status = message;
                    tellMacListeners();
                    break;
                case "mac-pulse":
                    pulse = message;
                    tellPulseListeners();
                    break;
                case "watch-pose":
                    handler.post(() -> watchPose(this, message.optBoolean("on")));
                    break;
                case "watch-nearby":
                    handler.post(() -> watchNearby(this, message.optBoolean("on")));
                    break;
                case "phone-signal":
                    send(Json.of("type", "phone-signal", "wifiRssi", phone.wifiRssi()));
                    break;
                case "clipboard":
                    setClipboard(message.getString("text"));
                    break;
                case "url":
                    phone.open(message.getString("url"));
                    break;
                case "ring":
                    phone.ring(message.getBoolean("on"));
                    changed();
                    break;
                case "torch":
                    if (!CameraService.light(message.getBoolean("on"))) {
                        phone.torch(message.getBoolean("on"));
                    }
                    break;
                case "hotspot":
                    boolean on = message.getBoolean("on");
                    handler.post(() -> phone.hotspot.set(on));
                    break;
                case "media":
                    phone.media(message.getString("command"));
                    handler.postDelayed(LinkService::changed, 400);
                    break;
                case "notification-act":
                    if (notifications != null) {
                        boolean ok = notifications.act(message.getString("key"), message.getInt("index"),
                                message.has("reply") ? message.getString("reply") : null);
                        if (!ok) {
                            send(Json.of("type", "message", "text", "The phone could not do it"));
                        }
                    }
                    break;
                case "notification-dismiss":
                    if (notifications != null) {
                        notifications.dismiss(message.getString("key"));
                    }
                    break;
                case "launch":
                    phone.launch(message.getString("package"));
                    break;
                case "mirror":
                    if (ScreenService.get() != null) {
                        mirrorReady();
                    } else {
                        NotificationManager alerts = getSystemService(NotificationManager.class);
                        NotificationChannel requests = alerts.getNotificationChannel(CHANNEL_ASK);
                        if (ControlService.get() == null && (!alerts.areNotificationsEnabled()
                                || (requests != null && requests.getImportance() == NotificationManager.IMPORTANCE_NONE))) {
                            send(Json.of("type", "message", "text", "On your phone, open Wrappy Link and tap Screen to start sharing."));
                        } else if (!phone.start(new Intent(LinkService.this, MirrorActivity.class),
                                "Tap to show this screen on your Mac")) {
                            send(Json.of("type", "message", "text", "Open Wrappy Link on your phone and tap Screen to start sharing."));
                        }
                    }
                    break;
                case "setup":
                    phone.start(new Intent(LinkService.this, MainActivity.class)
                                    .putExtra(MainActivity.SETTINGS, true),
                            "Choose what your Mac can do");
                    break;
                case "mirror-stop":
                    stopService(new Intent(LinkService.this, ScreenService.class));
                    break;
                case "display":
                    DisplayActivity.use(mac);
                    if (DisplayActivity.get() != null) {
                        send(Json.of("type", "display-ready"));
                    } else if (!phone.start(new Intent(LinkService.this, DisplayActivity.class),
                            "Tap to use this phone as a display")) {
                        send(Json.of("type", "message", "text", "The phone could not open its display."));
                    } else if (ControlService.get() == null || !phone.canOpenWindows()) {
                        send(Json.of("type", "message", "text",
                                "Tap the notification of Wrappy Link on your phone to use it as a display."));
                    }
                    break;
                case "camera":
                    CameraService.use(mac, message);
                    if (CameraService.isReady()) {
                        send(Json.of("type", "camera-ready"));
                    } else if (!phone.start(new Intent(LinkService.this, CameraActivity.class),
                            "Tap to use this phone as a webcam")) {
                        send(Json.of("type", "message", "text", "The phone could not open its camera."));
                    } else if (ControlService.get() == null || !phone.canOpenWindows()) {
                        send(Json.of("type", "message", "text",
                                "Tap the notification of Wrappy Link on your phone to use its camera."));
                    }
                    break;
                case "camera-set":
                    if (CameraService.isFor(mac)) {
                        CameraService.set(message);
                    }
                    break;
                case "camera-stop":
                    if (CameraService.isFor(mac)) {
                        stopService(new Intent(LinkService.this, CameraService.class));
                    }
                    break;
                case "display-stop":
                    if (DisplayActivity.isFor(mac)) {
                        DisplayActivity.close();
                    }
                    break;
                case "request":
                    background(() -> answer(message));
                    break;
                default:
                    break; // of a newer version
            }
        }

        private void answer(JSONObject request) {
            JSONObject answer = Json.of("type", "answer", "id", request.optLong("id"));
            try {
                switch (request.optString("what")) {
                    case "apps":
                        answer.put("list", phone.apps());
                        break;
                    case "icon":
                        answer.put("data", phone.icon(request.getString("package")));
                        break;
                    case "cover":
                        answer.put("data", phone.cover());
                        break;
                    case "photos":
                        answer.put("list", phone.photos(request.optInt("offset")));
                        break;
                    case "thumbnail":
                        answer.put("data", phone.thumbnail(request.getLong("photo")));
                        break;
                    case "files":
                        answer.put("list", phone.list(request.getString("path")));
                        break;
                    case "move":
                        answer.put("path", phone.move(request.getString("path"), request.getString("folder")));
                        break;
                    case "folder":
                        answer.put("path", phone.createFolder(request.getString("path"), request.getString("name")));
                        break;
                    default:
                        answer.put("error", "Not supported by this phone");
                        break;
                }
            } catch (IOException | JSONException | RuntimeException e) {
                try {
                    answer.put("error", String.valueOf(e.getMessage()));
                } catch (JSONException ignored) {
                    return;
                }
            }
            send(answer);
        }
    }
}
