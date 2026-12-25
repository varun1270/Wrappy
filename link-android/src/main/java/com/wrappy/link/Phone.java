package com.wrappy.link;

import android.Manifest;
import android.app.AppOpsManager;
import android.content.ComponentName;
import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.hardware.camera2.CameraAccessException;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraManager;
import android.media.AudioAttributes;
import android.media.AudioManager;
import android.media.MediaMetadata;
import android.media.MediaPlayer;
import android.media.MediaScannerConnection;
import android.media.RingtoneManager;
import android.media.session.MediaController;
import android.media.session.MediaSessionManager;
import android.media.session.PlaybackState;
import android.net.ConnectivityManager;
import android.net.NetworkCapabilities;
import android.net.Uri;
import android.net.wifi.WifiInfo;
import android.net.wifi.WifiManager;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Environment;
import android.os.StatFs;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import android.util.Base64;
import android.util.Size;
import android.view.InputDevice;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/** What the Mac can ask to the phone. */
final class Phone {
    static final String FOLDER = "Wrappy Link";
    private static final int MIUI_OP_BACKGROUND_START = 10021;
    private static final Set<String> SCHEMES =
            Set.of("http", "https", "tel", "sms", "smsto", "mailto", "geo");
    /** The folders created by Android, which its apps expect there. */
    private static final Set<String> STANDARD = Set.of("Alarms", "Audiobooks", "DCIM", "DCIM/Camera", "Documents",
            "Download", "Movies", "Music", "Notifications", "Pictures", "Podcasts", "Recordings", "Ringtones");

    private final Context context;
    private MediaPlayer ringing;
    private int volume;
    final Hotspot hotspot;

    Phone(Context context) {
        this.context = context;
        hotspot = new Hotspot(context, this);
    }

    // --- State

    JSONObject status() {
        Intent battery = context.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        int level = -1;
        boolean charging = false;
        if (battery != null) {
            int scale = Math.max(1, battery.getIntExtra(BatteryManager.EXTRA_SCALE, 100));
            level = battery.getIntExtra(BatteryManager.EXTRA_LEVEL, -1) * 100 / scale;
            charging = battery.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0;
        }
        StatFs storage = new StatFs(Environment.getDataDirectory().getPath());
        return Json.of("type", "status", "battery", level, "charging", charging, "wifiRssi", wifiRssi(),
                "free", storage.getAvailableBytes(), "total", storage.getTotalBytes(),
                "ringing", ringing != null, "media", media(),
                "pen", hasPen(),
                "hotspot", Hotspot.exists(context) ? hotspot.isOn() : null, // absent if there is none
                "camera", context.getPackageManager().hasSystemFeature(PackageManager.FEATURE_CAMERA_ANY),
                "folders", true, // it knows "folder" in put, and the requests "move" and "folder"
                "can", Json.of("control", ControlService.get() != null,
                        "notifications", NotificationsService.get() != null,
                        "files", canBrowse(), "photos", canReadPhotos(context),
                        "sound", context.checkSelfPermission(Manifest.permission.RECORD_AUDIO)
                                == PackageManager.PERMISSION_GRANTED),
                "mirroring", ScreenService.get() != null);
    }

    Integer wifiRssi() {
        ConnectivityManager connectivity = context.getSystemService(ConnectivityManager.class);
        NetworkCapabilities network = connectivity.getNetworkCapabilities(connectivity.getActiveNetwork());
        if (network == null || !network.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) {
            return null;
        }
        WifiInfo wifi = network.getTransportInfo() instanceof WifiInfo ? (WifiInfo) network.getTransportInfo()
                : context.getSystemService(WifiManager.class).getConnectionInfo();
        int rssi = wifi == null ? 0 : wifi.getRssi();
        return rssi >= -126 && rssi < 0 ? rssi : null;
    }

    private static boolean hasPen() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice device = InputDevice.getDevice(id);
            if (device != null && device.supportsSource(InputDevice.SOURCE_STYLUS)) {
                return true;
            }
        }
        return false;
    }

    /** The cover of the current music. */
    String cover() {
        MediaController controller = controller();
        MediaMetadata metadata = controller == null ? null : controller.getMetadata();
        if (metadata == null) {
            return "";
        }
        Bitmap bitmap = metadata.getBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART);
        if (bitmap == null) {
            bitmap = metadata.getBitmap(MediaMetadata.METADATA_KEY_ART);
        }
        if (bitmap == null) {
            return "";
        }
        float scale = Math.min(1, 320f / Math.max(bitmap.getWidth(), bitmap.getHeight()));
        return encode(Bitmap.createScaledBitmap(bitmap, Math.max(1, Math.round(bitmap.getWidth() * scale)),
                Math.max(1, Math.round(bitmap.getHeight() * scale)), true), Bitmap.CompressFormat.JPEG);
    }

    static boolean canBrowse() {
        return Build.VERSION.SDK_INT >= 30 && Environment.isExternalStorageManager();
    }

    static boolean canReadPhotos(Context context) {
        return canBrowse() || context.checkSelfPermission(Build.VERSION.SDK_INT >= 33
                ? Manifest.permission.READ_MEDIA_IMAGES : Manifest.permission.READ_EXTERNAL_STORAGE)
                == PackageManager.PERMISSION_GRANTED;
    }

    // --- Find the phone

    synchronized void ring(boolean on) {
        AudioManager audio = context.getSystemService(AudioManager.class);
        if (!on) {
            if (ringing != null) {
                ringing.release();
                ringing = null;
                audio.setStreamVolume(AudioManager.STREAM_ALARM, volume, 0);
            }
            return;
        }
        if (ringing != null) {
            return;
        }
        Uri sound = RingtoneManager.getDefaultUri(RingtoneManager.TYPE_RINGTONE);
        MediaPlayer player = new MediaPlayer();
        try {
            // as an alarm, so that it is heard in silent mode
            player.setAudioAttributes(new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_ALARM).build());
            player.setDataSource(context, sound);
            player.setLooping(true);
            player.prepare();
            volume = audio.getStreamVolume(AudioManager.STREAM_ALARM);
            audio.setStreamVolume(AudioManager.STREAM_ALARM,
                    audio.getStreamMaxVolume(AudioManager.STREAM_ALARM), 0);
            player.start();
            ringing = player;
        } catch (IOException | RuntimeException e) {
            player.release();
        }
    }

    boolean isRinging() {
        return ringing != null;
    }

    void torch(boolean on) {
        CameraManager cameras = context.getSystemService(CameraManager.class);
        try {
            for (String id : cameras.getCameraIdList()) {
                if (Boolean.TRUE.equals(cameras.getCameraCharacteristics(id)
                        .get(CameraCharacteristics.FLASH_INFO_AVAILABLE))) {
                    cameras.setTorchMode(id, on);
                    return;
                }
            }
        } catch (CameraAccessException | IllegalArgumentException e) {
            // the camera is in use
        }
    }

    // --- Music

    private MediaController controller() {
        if (NotificationsService.get() == null) {
            return null;
        }
        try {
            List<MediaController> list = context.getSystemService(MediaSessionManager.class)
                    .getActiveSessions(new ComponentName(context, NotificationsService.class));
            for (MediaController controller : list) {
                PlaybackState state = controller.getPlaybackState();
                if (state != null && state.getState() == PlaybackState.STATE_PLAYING) {
                    return controller;
                }
            }
            return list.isEmpty() ? null : list.get(0);
        } catch (SecurityException e) {
            return null;
        }
    }

    private JSONObject media() {
        MediaController controller = controller();
        MediaMetadata metadata = controller == null ? null : controller.getMetadata();
        if (metadata == null) {
            return new JSONObject();
        }
        PlaybackState state = controller.getPlaybackState();
        String title = metadata.getString(MediaMetadata.METADATA_KEY_TITLE);
        String artist = metadata.getString(MediaMetadata.METADATA_KEY_ARTIST);
        return Json.of("title", title == null ? "" : title, "artist", artist == null ? "" : artist,
                "playing", state != null && state.getState() == PlaybackState.STATE_PLAYING);
    }

    void media(String command) {
        MediaController controller = controller();
        if (controller == null) {
            return;
        }
        MediaController.TransportControls controls = controller.getTransportControls();
        PlaybackState state = controller.getPlaybackState();
        switch (command) {
            case "next":
                controls.skipToNext();
                break;
            case "previous":
                controls.skipToPrevious();
                break;
            default:
                if (state != null && state.getState() == PlaybackState.STATE_PLAYING) {
                    controls.pause();
                } else {
                    controls.play();
                }
                break;
        }
    }

    // --- Apps and links

    JSONArray apps() {
        PackageManager packages = context.getPackageManager();
        Intent launcher = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        List<ResolveInfo> list = packages.queryIntentActivities(launcher, 0);
        list.sort(new ResolveInfo.DisplayNameComparator(packages));
        JSONArray apps = new JSONArray();
        for (ResolveInfo info : list) {
            apps.put(Json.of("name", info.loadLabel(packages).toString(),
                    "package", info.activityInfo.packageName));
        }
        return apps;
    }

    /** The icon of an application, as a PNG in base 64. */
    String icon(String name) {
        try {
            Drawable drawable = context.getPackageManager().getApplicationIcon(name);
            Bitmap bitmap = Bitmap.createBitmap(96, 96, Bitmap.Config.ARGB_8888);
            drawable.setBounds(0, 0, 96, 96);
            drawable.draw(new Canvas(bitmap));
            return encode(bitmap, Bitmap.CompressFormat.PNG);
        } catch (PackageManager.NameNotFoundException e) {
            return "";
        }
    }

    private static String encode(Bitmap bitmap, Bitmap.CompressFormat format) {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        bitmap.compress(format, 80, out);
        return Base64.encodeToString(out.toByteArray(), Base64.NO_WRAP);
    }

    boolean launch(String name) {
        Intent intent = context.getPackageManager().getLaunchIntentForPackage(name);
        return intent != null && start(intent, "Open the app");
    }

    boolean open(String url) {
        Uri uri = Uri.parse(url);
        String scheme = uri.getScheme() == null ? "" : uri.getScheme().toLowerCase(Locale.ROOT);
        if (!SCHEMES.contains(scheme)) {
            return false; // never local files or the internal links of the apps
        }
        return start(new Intent(scheme.equals("tel") ? Intent.ACTION_DIAL : Intent.ACTION_VIEW, uri),
                "Open " + url);
    }

    /**
     * Xiaomi has its own permission, "Open new windows while running in the background". Without it,
     * startActivity() does nothing, and does not fail.
     */
    boolean canOpenWindows() {
        if (!Build.MANUFACTURER.equalsIgnoreCase("Xiaomi")) {
            return true;
        }
        try {
            int mode = (int) AppOpsManager.class.getMethod("checkOpNoThrow", int.class, int.class, String.class)
                    .invoke(context.getSystemService(AppOpsManager.class), MIUI_OP_BACKGROUND_START,
                            android.os.Process.myUid(), context.getPackageName());
            return mode == AppOpsManager.MODE_ALLOWED;
        } catch (ReflectiveOperationException | RuntimeException e) {
            return true; // unknown
        }
    }

    // Android only lets an app in the background open a window if its accessibility service
    // is enabled: otherwise, ask the user by a notification
    boolean start(Intent intent, String label) {
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        ControlService control = ControlService.get();
        try {
            if (control != null && canOpenWindows()) {
                control.startActivity(intent);
            } else {
                LinkService.ask(context, intent, label);
            }
            return true;
        } catch (RuntimeException e) {
            return false;
        }
    }

    // --- Photos and files

    JSONArray photos(int offset) {
        JSONArray photos = new JSONArray();
        String[] columns = {MediaStore.Images.Media._ID, MediaStore.Images.Media.DISPLAY_NAME,
                MediaStore.Images.Media.SIZE, MediaStore.Images.Media.DATE_ADDED};
        try (Cursor cursor = context.getContentResolver().query(MediaStore.Images.Media.EXTERNAL_CONTENT_URI,
                columns, null, null, MediaStore.Images.Media.DATE_ADDED + " DESC")) {
            if (cursor != null && cursor.moveToPosition(Math.max(0, offset))) {
                do {
                    photos.put(Json.of("id", cursor.getLong(0), "name", String.valueOf(cursor.getString(1)),
                            "size", cursor.getLong(2), "time", cursor.getLong(3)));
                } while (photos.length() < 60 && cursor.moveToNext());
            }
        }
        return photos;
    }

    private static Uri photo(long id) {
        return ContentUris.withAppendedId(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, id);
    }

    String thumbnail(long id) {
        try {
            return encode(context.getContentResolver().loadThumbnail(photo(id), new Size(320, 320), null),
                    Bitmap.CompressFormat.JPEG);
        } catch (IOException | RuntimeException e) {
            return "";
        }
    }

    /** A file of the shared storage: nothing else can be reached. */
    private static File resolve(String path) throws IOException {
        if (!canBrowse()) {
            throw new IOException("Allow Wrappy Link to access the files, on the phone");
        }
        File root = Environment.getExternalStorageDirectory().getCanonicalFile();
        return SafeFiles.resolve(root, path);
    }

    JSONArray list(String path) throws IOException {
        File[] files = resolve(path).listFiles();
        if (files == null) {
            throw new IOException("This folder can not be read");
        }
        Arrays.sort(files, (a, b) -> a.isDirectory() != b.isDirectory() ? (a.isDirectory() ? -1 : 1)
                : a.getName().compareToIgnoreCase(b.getName()));
        JSONArray list = new JSONArray();
        for (File file : files) {
            if (!file.getName().startsWith(".")) {
                list.put(Json.of("name", file.getName(), "folder", file.isDirectory(),
                        "size", file.length(), "time", file.lastModified() / 1000));
            }
        }
        return list;
    }

    /** The path from the root of the shared storage, as given to the Mac. */
    private static String relative(File file) throws IOException {
        String root = Environment.getExternalStorageDirectory().getCanonicalPath();
        return file.getPath().equals(root) ? "" : file.getPath().substring(root.length() + 1);
    }

    /** Move a file or a folder into another folder of the phone. Return its new path. */
    String move(String path, String folder) throws IOException {
        File source = resolve(path);
        String known = relative(source);
        if (known.isEmpty() || known.matches("(?i)Android(/(data|media|obb))?")
                || STANDARD.stream().anyMatch(known::equalsIgnoreCase)) {
            throw new IOException("Android needs this folder where it is");
        }
        List<String> before = paths(source);
        File target = SafeFiles.move(source, resolve(folder));
        List<String> all = new ArrayList<>(before);
        all.addAll(paths(target));
        scan(all);
        return relative(target);
    }

    /** Create a folder, with another name if this one exists. Return its path. */
    String createFolder(String parent, String name) throws IOException {
        File folder = resolve(parent);
        if (relative(folder).equals(Environment.DIRECTORY_DOWNLOADS + "/" + FOLDER)) {
            folder.mkdirs(); // it may be the first time
        }
        if (!folder.isDirectory()) {
            throw new IOException("This folder does not exist anymore");
        }
        return relative(SafeFiles.create(folder, SafeFiles.name(name), true));
    }

    /** The files to show again in the gallery and the other apps. */
    private static List<String> paths(File file) {
        List<String> paths = new ArrayList<>();
        File[] files = file.listFiles();
        if (files == null) {
            paths.add(file.getPath());
        } else {
            for (File child : files) {
                paths.addAll(paths(child));
            }
        }
        return paths;
    }

    private void scan(List<String> paths) {
        if (!paths.isEmpty()) {
            MediaScannerConnection.scanFile(context, paths.toArray(new String[0]), null, null);
        }
    }

    /** Something to send to the Mac. */
    static final class Source implements AutoCloseable {
        final String name;
        final long size;
        final InputStream input;

        Source(String name, long size, InputStream input) {
            this.name = name;
            this.size = size;
            this.input = input;
        }

        @Override
        public void close() throws IOException {
            input.close();
        }
    }

    Source openFile(String path) throws IOException {
        File file = resolve(path);
        return new Source(file.getName(), file.length(), new java.io.FileInputStream(file));
    }

    Source openPhoto(long id) throws IOException {
        return openUri(photo(id));
    }

    Source openUri(Uri uri) throws IOException {
        ContentResolver resolver = context.getContentResolver();
        String name = null;
        long size = -1;
        try (Cursor cursor = resolver.query(uri,
                new String[]{OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                name = cursor.getString(0);
                size = cursor.isNull(1) ? -1 : cursor.getLong(1);
            }
        } catch (RuntimeException e) {
            throw new IOException("This file is not available", e);
        }
        InputStream input = resolver.openInputStream(uri);
        if (input == null) {
            throw new FileNotFoundException(uri.toString());
        }
        return new Source(SafeFiles.name(name == null ? "File" : name), size, input);
    }

    interface Ready {
        void run() throws IOException;
    }

    /**
     * Save a file of the Mac into this folder, where it only appears once it is complete. Its
     * content is only read after ready, so that a refusal reaches the Mac. Return its path.
     */
    String save(String folder, String name, long size, InputStream input, Ready ready) throws IOException {
        return save(folder, name, size, input, ready, null);
    }

    String save(String folder, String name, long size, InputStream input, Ready ready,
                SafeFiles.Progress progress) throws IOException {
        File parent = resolve(folder);
        if (!parent.isDirectory()) {
            throw new IOException("This folder does not exist anymore");
        }
        if (parent.getUsableSpace() < size) {
            throw new IOException("There is not enough space on the phone");
        }
        SafeFiles.removeOldPartials(parent, System.currentTimeMillis() - 24 * 3600 * 1000);
        File partial = SafeFiles.partial(parent);
        try (FileOutputStream out = new FileOutputStream(partial)) {
            ready.run();
            SafeFiles.copy(input, out, size, progress);
            out.getFD().sync();
        } catch (IOException | RuntimeException e) {
            partial.delete();
            throw e;
        }
        File file;
        try {
            file = SafeFiles.place(partial, parent, SafeFiles.name(name));
        } catch (IOException | RuntimeException e) {
            partial.delete();
            throw e;
        }
        scan(List.of(file.getPath()));
        return relative(file);
    }

    /** Save a file of the Mac into Download/Wrappy Link, only once it is complete. */
    void save(String name, long size, InputStream input) throws IOException {
        save(name, size, input, null);
    }

    void save(String name, long size, InputStream input, SafeFiles.Progress progress) throws IOException {
        ContentResolver resolver = context.getContentResolver();
        ContentValues values = new ContentValues();
        values.put(MediaStore.Downloads.DISPLAY_NAME, SafeFiles.name(name));
        values.put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS + "/" + FOLDER);
        values.put(MediaStore.Downloads.IS_PENDING, 1);
        Uri uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values);
        if (uri == null) {
            throw new IOException("Could not create the file");
        }
        boolean ok = false;
        try (OutputStream out = resolver.openOutputStream(uri)) {
            SafeFiles.copy(input, out, size, progress);
            ok = true;
        } finally {
            if (ok) {
                values.clear();
                values.put(MediaStore.Downloads.IS_PENDING, 0);
                resolver.update(uri, values, null, null);
            } else {
                resolver.delete(uri, null, null);
            }
        }
    }
}
