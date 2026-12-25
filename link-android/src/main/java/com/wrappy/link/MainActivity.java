package com.wrappy.link;

import android.Manifest;
import android.app.Activity;
import android.app.Dialog;
import android.app.NotificationManager;
import android.content.ComponentName;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.net.ConnectivityManager;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.text.Editable;
import android.text.InputType;
import android.text.SpannableString;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.text.style.TypefaceSpan;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.animation.DecelerateInterpolator;
import android.view.animation.OvershootInterpolator;
import android.view.inputmethod.EditorInfo;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONObject;

import java.net.Inet4Address;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.function.Consumer;

/** The Mac and what to send to it. A second page has what it is allowed to do, and the paired Macs. */
public final class MainActivity extends Activity {
    static final String SETTINGS = "settings"; // open this page
    private static final int SCAN = 1;
    private static final int PICK = 2;
    private static final int INK = Palette.INK;
    private static final int GRAY = Palette.GRAY;
    private static final int PANE = 0xa3eff6ff; // the tint of the glass
    private static final int READING_PANE = 0xc4f4f8ff;
    private static final int OUTLINE = 0x261d386f;
    private static final int DANGER = 0xffa12639;
    private static final String SCROLLED = "scrolled"; // the page, from 0 to 1

    private final Handler handler = new Handler(Looper.getMainLooper());
    private boolean wide; // the panel is beside the leaves, not below them
    private LeavesView leaves;
    private BatteryView battery;
    private VolumeView volume;
    private LinearLayout controls;
    private long volumeSent;
    private View home;
    private View settings;
    private ScrollView homeScroll;
    private ScrollView settingsScroll;
    private LinearLayout list; // of the settings
    private LinearLayout panel;
    private LinearLayout actions;
    private TextView title;
    private TextView subtitle;
    private View dot;
    private String shown; // what the pages were made from
    private int dotColor;
    private boolean inSettings;
    private android.animation.ValueAnimator sliding;
    private Object back; // an OnBackInvokedCallback
    private PairingCode waiting; // the Mac being paired
    private final Runnable refresh = this::show;
    private final Runnable refreshMac = () -> showMac(
            LinkService.hasConnectedMac() && !LinkService.isRinging() ? LinkService.macStatus() : null);
    private final Runnable refreshPulse = this::applyMacPulse;
    private final Runnable refreshTransfer = this::applyTransfer;
    private final Runnable pairingTimeout = () -> {
        if (waiting != null) {
            waiting = null;
            Identity.stopPairing();
            show();
            toast("The Mac did not answer. Are both on the same Wi-Fi?");
        }
    };

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR
                | View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR);
        getWindow().setNavigationBarContrastEnforced(false); // the leaves go down to the edge
        getWindow().setNavigationBarColor(Color.TRANSPARENT);
        // it is created again when the phone is turned
        Configuration screen = getResources().getConfiguration();
        wide = screen.screenWidthDp >= 600 && screen.screenWidthDp > screen.screenHeightDp;
        FrameLayout root = new FrameLayout(this);
        leaves = new LeavesView(this, wide);
        root.addView(leaves, new FrameLayout.LayoutParams(-1, -1));
        home = createHome();
        root.addView(home);
        settings = createSettings();
        settings.setVisibility(View.GONE);
        root.addView(settings);
        setContentView(root);
        LinkService.start(this);
        onNewIntent(getIntent());
        restore(state);
    }

    private void restore(Bundle state) {
        waiting = (PairingCode) getLastNonConfigurationInstance();
        if (waiting != null) {
            handler.postDelayed(pairingTimeout, 60_000);
        }
        if (state == null) {
            return;
        }
        if (state.getBoolean(SETTINGS)) {
            showSettings(true);
            sliding.end();
        }
        float scrolled = state.getFloat(SCROLLED);
        if (scrolled > 0) {
            ScrollView scroll = inSettings ? settingsScroll : homeScroll;
            scroll.post(() -> scroll.scrollTo(0, Math.round(scrolled * rangeOf(scroll))));
        }
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        ScrollView scroll = inSettings ? settingsScroll : homeScroll;
        state.putBoolean(SETTINGS, inSettings);
        state.putFloat(SCROLLED, scroll.getScrollY() / (float) Math.max(1, rangeOf(scroll)));
    }

    @Override
    public Object onRetainNonConfigurationInstance() {
        return waiting;
    }

    private static int rangeOf(ScrollView scroll) {
        return Math.max(0, scroll.getChildAt(0).getHeight() + scroll.getPaddingTop()
                + scroll.getPaddingBottom() - scroll.getHeight());
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (intent.getBooleanExtra(SETTINGS, false)) {
            intent.removeExtra(SETTINGS);
            showSettings(true);
        }
    }

    // before Android 13
    @Override
    public void onBackPressed() {
        if (inSettings) {
            showSettings(false);
        } else {
            super.onBackPressed();
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        LinkService.addListener(refresh);
        LinkService.addMacListener(refreshMac);
        LinkService.addPulseListener(refreshPulse);
        LinkService.addTransferListener(refreshTransfer);
        leaves.resume();
        show();
        applyMacPulse();
        applyTransfer();
        LinkService.changed(); // a permission may have been given
    }

    @Override
    protected void onPause() {
        LinkService.removeListener(refresh);
        LinkService.removeMacListener(refreshMac);
        LinkService.removePulseListener(refreshPulse);
        LinkService.removeTransferListener(refreshTransfer);
        leaves.pause();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        handler.removeCallbacksAndMessages(null);
        super.onDestroy();
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        if (request == SCAN) {
            if (granted(Manifest.permission.CAMERA)) {
                startActivityForResult(new Intent(this, ScanActivity.class), SCAN);
            } else {
                paste();
            }
        }
        LinkService.changed();
        show();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (result != RESULT_OK || data == null) {
            return;
        }
        if (request == SCAN) {
            confirm(PairingCode.parse(data.getStringExtra("code")));
        } else if (request == PICK) {
            ArrayList<Uri> uris = new ArrayList<>();
            if (data.getClipData() != null) {
                for (int i = 0; i < data.getClipData().getItemCount(); ++i) {
                    uris.add(data.getClipData().getItemAt(i).getUri());
                }
            } else if (data.getData() != null) {
                uris.add(data.getData());
            }
            if (!uris.isEmpty()) {
                toast(ShareActivity.offer(this, uris));
            }
        }
    }

    // --- Pairing

    private void scan() {
        if (!getPackageManager().hasSystemFeature(PackageManager.FEATURE_CAMERA_ANY)) {
            paste();
        } else if (granted(Manifest.permission.CAMERA)) {
            startActivityForResult(new Intent(this, ScanActivity.class), SCAN);
        } else {
            requestPermissions(new String[]{Manifest.permission.CAMERA}, SCAN);
        }
    }

    private void paste() {
        LinearLayout input = new LinearLayout(this);
        input.setOrientation(LinearLayout.VERTICAL);
        EditText field = new EditText(this);
        field.setHint("WRAPPYLINK:1:…");
        field.setContentDescription("Pairing code");
        field.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI
                | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        field.setSingleLine();
        field.setImeOptions(EditorInfo.IME_ACTION_GO | EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING);
        field.setTextColor(INK);
        field.setHintTextColor(GRAY);
        field.setTextSize(16);
        field.setPadding(dp(16), dp(14), dp(16), dp(14));
        updateCodeField(field, false);
        TextView error = text("That pairing code is incomplete or invalid.", 14, DANGER);
        error.setPadding(dp(8), dp(6), dp(8), 0);
        error.setVisibility(View.GONE);
        error.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        input.addView(field, new LinearLayout.LayoutParams(-1, -2));
        input.addView(error);

        Consumer<Dialog> submit = dialog -> {
            PairingCode code = PairingCode.parse(field.getText().toString());
            if (code == null) {
                error.setVisibility(View.VISIBLE);
                updateCodeField(field, true);
                return;
            }
            dialog.dismiss();
            confirm(code);
        };
        Dialog dialog = question("Enter pairing code", "Paste the code copied from Wrappy Link on your Mac.",
                input, "Continue", false, submit);
        field.setOnEditorActionListener((view, action, event) -> {
            if (action != EditorInfo.IME_ACTION_GO) {
                return false;
            }
            submit.accept(dialog);
            return true;
        });
        field.setOnFocusChangeListener((view, focused) -> updateCodeField(field, error.getVisibility() == View.VISIBLE));
        field.addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence text, int start, int count, int after) { }

            @Override
            public void onTextChanged(CharSequence text, int start, int before, int count) {
                if (error.getVisibility() == View.VISIBLE) {
                    error.setVisibility(View.GONE);
                    updateCodeField(field, false);
                }
            }

            @Override
            public void afterTextChanged(Editable text) { }
        });
    }

    private void updateCodeField(EditText field, boolean invalid) {
        GradientDrawable background = shape(0xeaffffff, 16);
        background.setStroke(dp(invalid || field.hasFocus() ? 2 : 1),
                invalid ? DANGER : field.hasFocus() ? Palette.ACCENT : OUTLINE);
        field.setBackground(background);
    }

    private void confirm(PairingCode code) {
        if (code == null) {
            toast("This is not a code of Wrappy Link");
            return;
        }
        question("Pair with " + code.name + "?", "This Mac will receive what you allow in this app: notifications, files, "
                + "screen and control. Only pair a Mac which is yours.", null, "Pair", false, dialog -> {
            dialog.dismiss();
            waiting = code;
            Identity.startPairing(code);
            handler.removeCallbacks(pairingTimeout);
            handler.postDelayed(pairingTimeout, 60_000);
            show();
        });
    }

    private void forget(String mac, String name) {
        question("Forget " + name + "?", "This Mac will disconnect. You can pair it again later.", null, "Forget", true, dialog -> {
            dialog.dismiss();
            Identity.remove(this, mac);
            LinkService.disconnect(mac);
            LinkService.changed();
            show();
        });
    }

    private Dialog question(String question, String detail, View field, String answer, boolean destructive,
                            Consumer<Dialog> action) {
        Dialog dialog = new Dialog(this, R.style.Dialog);
        LinearLayout pane = new LinearLayout(this);
        pane.setOrientation(LinearLayout.VERTICAL);
        pane.setPadding(dp(18), dp(22), dp(18), dp(18));
        pane.setAccessibilityPaneTitle(question);
        pane.setBackground(new Glass(leaves, pane, dp(28), READING_PANE));
        TextView name = bold(text(question, 22, INK));
        name.setAccessibilityHeading(true);
        name.setPadding(dp(4), 0, dp(4), 0);
        pane.addView(name);
        TextView more = text(detail, 15, GRAY);
        more.setPadding(dp(4), 0, dp(4), 0);
        pane.addView(margin(more, 6, 0));
        if (field != null) {
            pane.addView(margin(field, 14, 0));
        }
        LinearLayout buttons = new LinearLayout(this);
        View cancel = button(0, "Cancel", false, dialog::dismiss);
        View accept = button(0, answer, destructive ? DANGER : Palette.ACCENT, () -> action.accept(dialog));
        buttons.addView(cancel, new LinearLayout.LayoutParams(0, -2, 1));
        LinearLayout.LayoutParams second = new LinearLayout.LayoutParams(0, -2, 1);
        second.setMarginStart(dp(10));
        buttons.addView(accept, second);
        pane.addView(margin(buttons, 18, 0));
        ScrollView scroll = new ScrollView(this); // with the keyboard on a small screen
        scroll.setVerticalScrollBarEnabled(false);
        scroll.addView(pane);
        dialog.setContentView(scroll);
        dialog.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN
                | WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
        dialog.show();
        int width = getResources().getDisplayMetrics().widthPixels;
        dialog.getWindow().setLayout(Math.min(width - dp(32), dp(420)), -2);
        return dialog;
    }

    // --- Interface

    private View createHome() {
        LinearLayout page = page();
        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(dp(4), 0, 0, 0);
        ImageView mark = new ImageView(this);
        mark.setImageBitmap(LeavesView.load(this, "mark"));
        bar.addView(mark, new LinearLayout.LayoutParams(dp(42), dp(42)));
        bar.addView(wordmark(), new LinearLayout.LayoutParams(0, -2, 1));
        View open = round(R.drawable.ic_settings, "Settings", () -> showSettings(true));
        FrameLayout stage = new FrameLayout(this);
        stage.setMinimumHeight(dp(wide ? 200 : 300));
        stage.setClipChildren(false);
        stage.setOnTouchListener(this::touchLeaves);
        if (wide) {
            page.setOrientation(LinearLayout.HORIZONTAL);
            stage.addView(bar, new FrameLayout.LayoutParams(-1, -2, Gravity.TOP));
            page.addView(stage, new LinearLayout.LayoutParams(0, -1, 1));
        } else {
            bar.addView(open);
            page.addView(bar);
            page.addView(stage, new LinearLayout.LayoutParams(-1, 0, 1)); // all that remains
        }
        addControls(stage);

        panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(16), dp(wide ? 16 : 20), dp(16), dp(16));
        panel.setBackground(new Glass(leaves, panel, dp(34), PANE));
        title = bold(text("", 27, INK));
        title.setPadding(dp(6), 0, dp(6), 0);
        title.setMaxLines(1);
        title.setGravity(Gravity.CENTER_VERTICAL);
        title.setAutoSizeTextTypeUniformWithConfiguration(17, 27, 1, android.util.TypedValue.COMPLEX_UNIT_SP);
        LinearLayout names = panel;
        if (wide) { // the settings are beside the name
            title.setEllipsize(TextUtils.TruncateAt.END);
            LinearLayout header = new LinearLayout(this);
            header.setGravity(Gravity.CENTER_VERTICAL);
            names = new LinearLayout(this);
            names.setOrientation(LinearLayout.VERTICAL);
            header.addView(names, new LinearLayout.LayoutParams(0, -2, 1));
            header.addView(open);
            panel.addView(header);
        }
        names.addView(title, new LinearLayout.LayoutParams(-1, dp(36)));
        LinearLayout status = new LinearLayout(this);
        status.setGravity(Gravity.CENTER_VERTICAL);
        status.setPadding(dp(6), dp(3), dp(6), 0);
        dot = new View(this);
        LinearLayout.LayoutParams small = new LinearLayout.LayoutParams(dp(9), dp(9));
        small.setMarginEnd(dp(9));
        status.addView(dot, small);
        subtitle = text("", wide ? 14 : 15, GRAY);
        status.addView(subtitle, new LinearLayout.LayoutParams(0, -2, 1));
        names.addView(status);
        actions = new LinearLayout(this);
        actions.setOrientation(LinearLayout.VERTICAL);
        panel.addView(margin(actions, wide ? 14 : 18, 0));
        page.addView(panel);
        if (wide) {
            ((LinearLayout.LayoutParams) actions.getLayoutParams()).weight = 1;
            LinearLayout.LayoutParams half = new LinearLayout.LayoutParams(0, -2, 1);
            half.gravity = Gravity.CENTER_VERTICAL;
            half.setMarginStart(dp(20));
            panel.setLayoutParams(half);
        }
        return wrapHome(page);
    }

    /** The battery floats above the leaves as a full-stage liquid canvas so slices fly freely. */
    private void addControls(FrameLayout stage) {
        battery = new BatteryView(this, leaves, wide);
        stage.addView(battery, new FrameLayout.LayoutParams(-1, -1));

        controls = new LinearLayout(this);
        controls.setClipChildren(false);
        volume = new VolumeView(this, leaves, new VolumeView.Listener() {
            @Override
            public void onVolume(float value, boolean last) {
                leaves.setLevel(value);
                long now = android.os.SystemClock.uptimeMillis();
                if (last || now - volumeSent > 50) {
                    volumeSent = now;
                    LinkService.send(Json.of("type", "mac-volume", "value", (double) value));
                }
            }

            @Override
            public void onMute(boolean muted) {
                LinkService.send(Json.of("type", "mac-mute", "on", muted));
            }
        });
        controls.addView(volume, new LinearLayout.LayoutParams(0, dp(56), 1));
        ImageView moon = image(R.drawable.ic_moon, INK, 56, 16);
        moon.setContentDescription("Turn off the display of the Mac");
        press(moon, new Glass(leaves, moon, dp(28), PANE), 28, () -> {
            LinkService.send(Json.of("type", "mac-display-off"));
            toast("The display of your Mac is off");
        });
        ((LinearLayout.LayoutParams) moon.getLayoutParams()).setMarginStart(dp(10));
        controls.addView(moon);
        FrameLayout.LayoutParams bottom = new FrameLayout.LayoutParams(-1, dp(56), Gravity.BOTTOM);
        bottom.setMargins(0, 0, 0, dp(wide ? 0 : 14));
        stage.addView(controls, bottom);
        battery.setVisibility(View.INVISIBLE);
        controls.setVisibility(View.INVISIBLE);
    }

    private void showMac(JSONObject mac) {
        int level = mac == null ? -1 : mac.optInt("battery", -1);
        float value = mac == null ? -1 : (float) mac.optDouble("volume", -1);
        if (level >= 0) {
            battery.set(level, mac.optBoolean("charging"), mac.optBoolean("batteryIsCharging"),
                    mac.optInt("batteryMinutes", -1));
            if ((mac.has("cpu") || mac.has("thermal")) && LinkService.macPulse() == null) {
                float cpu = (float) mac.optDouble("cpu", 0);
                int thermal = mac.optInt("thermal", 0);
                float heat = BatteryView.healthHeat(cpu, thermal);
                battery.setMacPulse(0f, false, -1f, heat, cpu, thermal);
            }
        } else {
            battery.clear();
            leaves.setMacPulse(0f, 0f);
        }
        if (value >= 0) {
            volume.set(value, mac.optBoolean("muted"));
            leaves.setLevel(value);
        }
        volume.setVisibility(value >= 0 || mac == null ? View.VISIBLE : View.INVISIBLE);
        floatIn(controls, mac != null, 260);
    }

    private void applyMacPulse() {
        if (!LinkService.hasConnectedMac() || LinkService.isRinging()) {
            leaves.setMacPulse(0f, 0f);
            battery.setMacPulse(0f, false, -1f, 0f, 0f, 0);
            return;
        }
        JSONObject pulse = LinkService.macPulse();
        if (pulse == null) {
            return;
        }
        float audio = (float) pulse.optDouble("audio", 0);
        boolean audioLive = pulse.optBoolean("audioLive", false);
        float cpu = (float) pulse.optDouble("cpu", 0);
        int thermal = pulse.optInt("thermal", 0);
        float heat = BatteryView.healthHeat(cpu, thermal);
        float effectiveAudio = audioLive && audio > 0.06f ? audio : 0f;
        leaves.setMacPulse(effectiveAudio, heat);
        battery.setMacPulse(effectiveAudio, audioLive, -1f, heat, cpu, thermal);
    }

    private void applyTransfer() {
        battery.setTransfer(LinkService.transferSnapshot());
    }

    /** It comes from below when the leaves open, and goes away with the connection. */
    private void floatIn(View view, boolean visible, int delay) {
        if (visible == (view.getTag() != null)) {
            return;
        }
        view.setTag(visible ? true : null);
        view.animate().cancel();
        if (visible) {
            view.setVisibility(View.VISIBLE);
            view.setAlpha(0);
            view.setTranslationY(dp(34));
            view.setScaleX(0.8f);
            view.setScaleY(0.8f);
        }
        view.animate().alpha(visible ? 1 : 0).translationY(visible ? 0 : dp(20)).scaleX(visible ? 1 : 0.9f)
                .scaleY(visible ? 1 : 0.9f).setStartDelay(visible ? delay : 0).setDuration(visible ? 700 : 240)
                .setInterpolator(visible ? new OvershootInterpolator(1.4f) : new DecelerateInterpolator())
                .withEndAction(visible ? null : () -> view.setVisibility(View.INVISIBLE)).start();
    }

    private float touchX;
    private final int[] place = new int[2];

    private boolean touchLeaves(View view, MotionEvent event) {
        if (battery != null && battery.handleStageTouch(event)) {
            view.getParent().requestDisallowInterceptTouchEvent(true);
            return true;
        }
        float moved = (event.getX() - touchX) / dp(170);
        view.getLocationInWindow(place);
        float x = place[0] + event.getX();
        float y = place[1] + event.getY();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                touchX = event.getX();
                leaves.touch(x, y, 0);
                break;
            case MotionEvent.ACTION_MOVE:
                if (Math.abs(moved) > 0.05f) {
                    view.getParent().requestDisallowInterceptTouchEvent(true);
                }
                leaves.touch(x, y, moved);
                break;
            case MotionEvent.ACTION_UP:
                if (Math.abs(moved) < 0.05f) {
                    leaves.bounce();
                }
                leaves.release();
                break;
            case MotionEvent.ACTION_CANCEL:
                leaves.release();
                break;
            default:
                break;
        }
        return true;
    }

    /** "Wrappy" heavy, "Link" light, from ink to the blue of the leaves. */
    private TextView wordmark() {
        SpannableString name = new SpannableString("Wrappy Link");
        name.setSpan(new TypefaceSpan("sans-serif-black"), 0, 6, 0);
        name.setSpan(new TypefaceSpan("sans-serif-light"), 7, 11, 0);
        TextView view = text("", 25, INK);
        view.setText(name);
        view.setLetterSpacing(-0.03f);
        view.setPadding(dp(8), 0, 0, 0);
        float width = view.getPaint().measureText("Wrappy Link");
        view.getPaint().setShader(new LinearGradient(0, 0, width, 0, new int[]{INK, 0xff0b2a9c, Palette.ACCENT},
                null, Shader.TileMode.CLAMP));
        return view;
    }

    private View createSettings() {
        LinearLayout page = page();
        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(dp(5), dp(4), dp(12), dp(4));
        bar.setBackground(new Glass(leaves, bar, dp(27), READING_PANE));
        ImageView back = image(R.drawable.ic_back, INK, 48, 12);
        back.setContentDescription("Back");
        press(back, shape(0x8cffffff, 24), 24, () -> showSettings(false));
        bar.addView(back);
        TextView name = bold(text("Settings", 22, INK));
        name.setAccessibilityHeading(true);
        name.setPaddingRelative(dp(10), dp(4), 0, dp(4));
        bar.addView(name, new LinearLayout.LayoutParams(0, -2, 1));
        page.addView(margin(bar, 0, 10));
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        settingsScroll = scroll(list);
        settingsScroll.setPadding(0, dp(2), 0, 0);
        settingsScroll.setVerticalScrollBarEnabled(true);
        settingsScroll.setVerticalScrollbarThumbDrawable(shape(0x66364a78, 2));
        settingsScroll.setVerticalFadingEdgeEnabled(true);
        settingsScroll.setFadingEdgeLength(dp(10));
        settingsScroll.setOnScrollChangeListener((view, x, y, oldX, oldY) -> leaves.refreshGlass());
        page.addView(settingsScroll, new LinearLayout.LayoutParams(-1, 0, 1));
        return page;
    }

    private LinearLayout page() {
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setClipToPadding(false);
        page.setClipChildren(false);
        page.setOnApplyWindowInsetsListener((view, insets) -> {
            if (wide) { // the camera and the buttons are on the sides
                view.setPadding(Math.max(dp(20), insets.getSystemWindowInsetLeft() + dp(8)),
                        insets.getSystemWindowInsetTop() + dp(4),
                        Math.max(dp(20), insets.getSystemWindowInsetRight() + dp(8)),
                        insets.getSystemWindowInsetBottom() + dp(8));
                return insets;
            }
            view.setPadding(dp(14), insets.getSystemWindowInsetTop() + dp(10), dp(14),
                    insets.getSystemWindowInsetBottom() + dp(14));
            return insets;
        });
        return page;
    }

    private ScrollView scroll(LinearLayout page) {
        ScrollView scroll = new ScrollView(this);
        scroll.setVerticalScrollBarEnabled(false);
        scroll.setOverScrollMode(View.OVER_SCROLL_NEVER);
        scroll.setFillViewport(true);
        scroll.addView(page);
        return scroll;
    }

    private View wrapHome(LinearLayout page) {
        homeScroll = scroll(page);
        // the clock stays legible: Android 15 does not color its bar any more
        View clock = new View(this);
        clock.setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{0xfffafbfe, 0xfffafbfe, 0xfffafbfe, 0xf5fafbfe, 0x00fafbfe}));
        clock.setAlpha(0);
        FrameLayout both = new FrameLayout(this);
        both.setOnApplyWindowInsetsListener((view, insets) -> {
            clock.getLayoutParams().height = insets.getSystemWindowInsetTop() + dp(14);
            clock.requestLayout();
            page.dispatchApplyWindowInsets(insets);
            return insets;
        });
        homeScroll.setOnScrollChangeListener((view, x, y, oldX, oldY) -> {
            if (!inSettings) {
                leaves.setScrolled(y);
            }
            clock.setAlpha(Math.min(1, y / (float) dp(24)));
        });
        both.addView(homeScroll);
        both.addView(clock, new FrameLayout.LayoutParams(-1, 0, Gravity.TOP));
        return both;
    }

    /** The leaves grow behind the settings, which come from below. */
    private void showSettings(boolean open) {
        if (open == inSettings) {
            return;
        }
        inSettings = open;
        if (Build.VERSION.SDK_INT >= 33) {
            android.window.OnBackInvokedDispatcher dispatcher = getOnBackInvokedDispatcher();
            if (back == null) {
                back = (android.window.OnBackInvokedCallback) () -> showSettings(false);
            }
            if (open) {
                dispatcher.registerOnBackInvokedCallback(android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT,
                        (android.window.OnBackInvokedCallback) back);
            } else {
                dispatcher.unregisterOnBackInvokedCallback((android.window.OnBackInvokedCallback) back);
            }
        }
        float from = sliding == null ? 0 : (float) sliding.getAnimatedValue();
        if (sliding != null) {
            sliding.cancel();
        }
        home.setVisibility(View.VISIBLE);
        settings.setVisibility(View.VISIBLE);
        sliding = android.animation.ValueAnimator.ofFloat(from, open ? 1 : 0);
        sliding.setDuration(460);
        sliding.setInterpolator(new DecelerateInterpolator(2.4f));
        sliding.addUpdateListener(animator -> {
            float t = (float) animator.getAnimatedValue();
            int height = leaves.getHeight();
            leaves.setPagePosition(Math.round((1 - t) * homeScroll.getScrollY()), t);
            home.setTranslationY(-t * height * 0.25f);
            home.setAlpha(Math.max(0, 1 - t * 2.2f));
            settings.setTranslationY((1 - t) * height * 0.3f);
            settings.setAlpha(Math.max(0, t * 1.8f - 0.8f));
            home.setVisibility(t == 1 ? View.INVISIBLE : View.VISIBLE);
            settings.setVisibility(t == 0 ? View.GONE : View.VISIBLE);
        });
        sliding.start();
    }

    private TextView bold(TextView view) {
        view.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        view.setLetterSpacing(-0.015f);
        return view;
    }

    private static TextView medium(TextView view) {
        view.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        return view;
    }

    private void change(TextView view, String value) {
        if (value.contentEquals(view.getText())) {
            return;
        }
        if (view.getText().length() == 0) {
            view.setText(value);
            return;
        }
        view.animate().alpha(0).translationY(-dp(8)).setDuration(140).withEndAction(() -> {
            view.setText(value);
            view.setTranslationY(dp(10));
            view.animate().alpha(1).translationY(0).setDuration(260)
                    .setInterpolator(new DecelerateInterpolator()).start();
        }).start();
    }

    private void show() {
        if (waiting != null && Identity.trusts(this, waiting.fingerprint)) {
            waiting = null;
        }
        Map<String, String> macs = Identity.macs(this);
        Set<String> connected = LinkService.connectedMacs();
        boolean ringing = LinkService.isRinging();
        boolean sharing = ScreenService.get() != null;
        boolean on = !connected.isEmpty();

        String name = "your Mac";
        for (Map.Entry<String, String> mac : macs.entrySet()) {
            if (!on || connected.contains(mac.getKey())) {
                name = mac.getValue();
            }
        }
        boolean idle = macs.isEmpty() && waiting == null;
        leaves.setState(ringing ? LeavesView.RINGING : on ? LeavesView.CONNECTED : idle ? LeavesView.IDLE
                : LeavesView.SEARCHING);
        change(title, ringing ? "Here I am" : waiting != null ? waiting.name : idle ? "Meet your Mac" : name);
        change(subtitle, ringing ? "Your Mac is looking for this phone"
                : waiting != null ? "Pairing, keep both on the same Wi-Fi"
                : on ? "Connected and encrypted"
                : idle ? "Open Wrappy Link on it, then scan its code" : "Open Wrappy Link on your Mac");
        dot.setVisibility(idle ? View.GONE : View.VISIBLE);
        int newDotColor = ringing ? Palette.ACCENT : on ? 0xff067a3e : 0xff9a4d00;
        if (newDotColor != dotColor) {
            dotColor = newDotColor;
            dot.setBackground(shape(newDotColor, 5));
        }

        showMac(on && !ringing ? LinkService.macStatus() : null);

        List<Permission> permissions = permissions();
        String address = address();
        StringBuilder state = new StringBuilder().append(macs).append(connected).append(sharing).append(address)
                .append(LinkService.port()).append(waiting != null).append(ringing);
        int off = 0;
        for (Permission permission : permissions) {
            state.append(permission.on);
            off += permission.on ? 0 : 1;
        }
        if (state.toString().equals(shown)) {
            return; // so that a press or an animation is not interrupted
        }
        shown = state.toString();
        showActions(macs.isEmpty(), on, ringing, sharing, off);
        showList(permissions, off, macs, connected, address);
    }

    private void showActions(boolean unpaired, boolean on, boolean ringing, boolean sharing, int off) {
        actions.removeAllViews();
        if (wide) { // as high as the leaves beside it, if there is enough to fill it
            boolean full = !ringing && waiting == null && !unpaired
                    && getResources().getConfiguration().screenHeightDp < 480;
            panel.getLayoutParams().height = full ? -1 : -2;
            panel.requestLayout();
        }
        if (ringing) {
            actions.addView(button(R.drawable.ic_stop, "Stop ringing", true, () -> startService(
                    new Intent(this, LinkService.class).setAction(LinkService.ACTION_RING_STOP))));
            return;
        }
        if (waiting != null) {
            actions.addView(button(0, "Cancel", false, () -> {
                waiting = null;
                Identity.stopPairing();
                show();
            }));
            return;
        }
        if (unpaired) {
            actions.addView(button(R.drawable.ic_code, "Scan the code", true, this::scan));
            TextView paste = (TextView) link("Paste a code instead", this::paste);
            paste.setTextColor(INK); // on the blue leaves
            actions.addView(centered(paste));
            return;
        }
        actions.addView(button(R.drawable.ic_files, "Send files", on, on ? () -> startActivityForResult(
                new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*").addCategory(Intent.CATEGORY_OPENABLE)
                        .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true), PICK) : this::notConnected));
        LinearLayout tiles = new LinearLayout(this);
        tiles.addView(tile(R.drawable.ic_clipboard, "Clipboard", on, false,
                () -> startActivity(new Intent(this, ClipboardActivity.class))));
        tiles.addView(tile(sharing ? R.drawable.ic_stop : R.drawable.ic_screen, sharing ? "Stop screen" : "Show screen",
                on || sharing, sharing, () -> {
                    if (sharing) {
                        stopService(new Intent(this, ScreenService.class));
                    } else {
                        startActivity(new Intent(this, MirrorActivity.class));
                    }
                }));
        tiles.addView(tile(R.drawable.ic_bell, "Find Mac", on, false, () -> {
            LinkService.send(Json.of("type", "ring"));
            toast("Your Mac is ringing");
        }));
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.setMargins(-dp(5), dp(10), -dp(5), 0);
        actions.addView(tiles, params);
        if (wide) { // all that remains
            params.weight = 1;
        }
        if (off > 0 && wide) {
            actions.addView(margin(shortRow(R.drawable.ic_alert, off == 1 ? "1 feature is off"
                    : off + " features are off", () -> showSettings(true)), 6, 0));
        } else if (off > 0) {
            View more = row(R.drawable.ic_alert, off == 1 ? "1 feature is off" : off + " features are off",
                    "Choose what your Mac can do", image(R.drawable.ic_next, GRAY, 22, 0), () -> showSettings(true));
            actions.addView(margin(more, 8, 0));
        }
    }

    private void notConnected() {
        toast("Open Wrappy Link on your Mac first");
    }

    private void showList(List<Permission> permissions, int off, Map<String, String> macs, Set<String> connected,
                          String address) {
        list.removeAllViews();
        List<View> rows = new ArrayList<>();
        for (Permission permission : permissions) {
            rows.add(row(permission.icon, permission.title, permission.detail,
                    new Toggle(this, permission.on), permission.action));
        }
        LinearLayout last = group("What your Mac can do", off == 0 ? "All on" : off + " off", rows);
        list.addView(margin(last, 0, 0));
        if (off > 0) {
            last.addView(divider());
            last.addView(note("If Android shows \"Restricted setting\", open App details and choose "
                    + "\"Allow restricted settings\" from the menu."));
            last.addView(row(R.drawable.ic_settings, "App details", "Open Android settings",
                    image(R.drawable.ic_next, GRAY, 22, 0), () -> open(new Intent(
                            Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + getPackageName())))));
        }
        if (!macs.isEmpty()) {
            List<View> computers = new ArrayList<>();
            for (Map.Entry<String, String> mac : macs.entrySet()) {
                TextView forget = medium(text("Forget", 15, Palette.ACCENT));
                forget.setBackground(shape(0xd9ffffff, 14));
                forget.setPadding(dp(12), dp(7), dp(12), dp(7));
                computers.add(row(R.drawable.ic_laptop, mac.getValue(),
                        connected.contains(mac.getKey()) ? "Connected" : "Not connected",
                        forget, () -> forget(mac.getKey(), mac.getValue())));
            }
            if (waiting == null) {
                computers.add(row(R.drawable.ic_code, "Pair another Mac", "Scan the code on it",
                        image(R.drawable.ic_next, GRAY, 22, 0), this::scan));
            }
            last = group("Your Macs", "", computers);
            if (waiting == null) {
                last.addView(divider());
                TextView paste = centered((TextView) link("Paste a code instead", this::paste));
                paste.setMinimumHeight(dp(48));
                last.addView(paste);
            }
            list.addView(margin(last, 12, 0));
        }
        if (address != null && LinkService.port() != 0) {
            last.addView(divider());
            last.addView(note("Phone address: " + address + ":" + LinkService.port()));
        }
    }

    private static final class Permission {
        final int icon;
        final String title;
        final String detail;
        final boolean on;
        final Runnable action;

        Permission(int icon, String title, String detail, boolean on, Runnable action) {
            this.icon = icon;
            this.title = title;
            this.detail = detail;
            this.on = on;
            this.action = action;
        }
    }

    // what the user chose: the service itself may start later
    private boolean canControl() {
        String names = Settings.Secure.getString(getContentResolver(),
                Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES);
        ComponentName service = new ComponentName(this, ControlService.class);
        for (String name : names == null ? new String[0] : names.split(":")) {
            if (service.equals(ComponentName.unflattenFromString(name))) {
                return true;
            }
        }
        return false;
    }

    private void ask(String... permissions) {
        if (granted(permissions[permissions.length - 1])) {
            open(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse("package:" + getPackageName())));
        } else {
            requestPermissions(permissions, 0);
        }
    }

    // a tap opens the settings again, to turn it off
    private List<Permission> permissions() {
        List<Permission> list = new ArrayList<>();
        list.add(new Permission(R.drawable.ic_tap, "Control the screen", "Tap and type from the Mac",
                canControl(), () -> open(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS))));
        list.add(new Permission(R.drawable.ic_bell, "Notifications", "Reply, calls and music",
                getSystemService(NotificationManager.class).isNotificationListenerAccessGranted(
                        new ComponentName(this, NotificationsService.class)),
                () -> open(new Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS))));
        list.add(new Permission(R.drawable.ic_photo, "Photos", "See and save them",
                Phone.canReadPhotos(this), () -> ask(Build.VERSION.SDK_INT >= 33
                        ? Manifest.permission.READ_MEDIA_IMAGES : Manifest.permission.READ_EXTERNAL_STORAGE)));
        if (Build.VERSION.SDK_INT >= 30) {
            list.add(new Permission(R.drawable.ic_folder, "All files", "Browse the storage",
                    Phone.canBrowse(), () -> open(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                            Uri.parse("package:" + getPackageName())))));
        }
        list.add(new Permission(R.drawable.ic_sound, "Sound", "Hear it with the screen",
                granted(Manifest.permission.RECORD_AUDIO), () -> ask(Manifest.permission.RECORD_AUDIO)));
        if (Build.VERSION.SDK_INT >= 33) {
            list.add(new Permission(R.drawable.ic_alert, "App alerts", "Links and requests",
                    granted(Manifest.permission.POST_NOTIFICATIONS),
                    () -> ask(Manifest.permission.POST_NOTIFICATIONS)));
        }
        if (Build.VERSION.SDK_INT >= 31 && getPackageManager().hasSystemFeature(PackageManager.FEATURE_BLUETOOTH_LE)) {
            list.add(new Permission(R.drawable.ic_bluetooth, "Bluetooth", "Nearby signal and hotspot requests",
                    Bluetooth.isAllowed(this), () -> ask(Bluetooth.PERMISSIONS)));
        }
        list.add(new Permission(R.drawable.ic_battery, "Stay connected", "Ignore the battery saver",
                getSystemService(android.os.PowerManager.class).isIgnoringBatteryOptimizations(getPackageName()),
                () -> open(new Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS))));
        return list;
    }

    private String address() {
        ConnectivityManager manager = getSystemService(ConnectivityManager.class);
        LinkProperties properties = manager.getLinkProperties(manager.getActiveNetwork());
        if (properties != null) {
            for (LinkAddress address : properties.getLinkAddresses()) {
                if (address.getAddress() instanceof Inet4Address) {
                    return address.getAddress().getHostAddress();
                }
            }
        }
        return null;
    }

    private void open(Intent intent) {
        try {
            startActivity(intent);
        } catch (RuntimeException e) {
            startActivity(new Intent(Settings.ACTION_SETTINGS));
        }
    }

    private boolean granted(String permission) {
        return checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED;
    }

    private void toast(String message) {
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show();
    }

    // --- Views

    private int dp(float value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private TextView text(String value, int size, int color) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        return view;
    }

    private static TextView centered(TextView view) {
        view.setGravity(Gravity.CENTER);
        return view;
    }

    private View margin(View view, int top, int bottom) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.setMargins(0, dp(top), 0, dp(bottom));
        view.setLayoutParams(params);
        return view;
    }

    private View section(String title, String detail) {
        LinearLayout line = new LinearLayout(this);
        line.setPadding(dp(10), dp(8), dp(10), dp(6));
        TextView name = bold(text(title, 18, INK));
        name.setAccessibilityHeading(true);
        line.addView(name, new LinearLayout.LayoutParams(0, -2, 1));
        if (!detail.isEmpty()) {
            TextView status = medium(text(detail, 13, INK));
            status.setBackground(shape(0xb8ffffff, 14));
            status.setPadding(dp(10), dp(5), dp(10), dp(5));
            LinearLayout.LayoutParams badge = new LinearLayout.LayoutParams(-2, -2);
            badge.setMarginStart(dp(8));
            line.addView(status, badge);
        }
        line.setGravity(Gravity.CENTER_VERTICAL);
        return line;
    }

    private View note(String value) {
        TextView view = text(value, 14, GRAY);
        view.setPadding(dp(10), dp(8), dp(12), dp(8));
        return view;
    }

    private View divider() {
        View line = new View(this);
        line.setBackgroundColor(0x161d386f);
        LinearLayout.LayoutParams layout = new LinearLayout.LayoutParams(-1, dp(1));
        layout.setMarginStart(dp(10));
        layout.setMarginEnd(dp(10));
        line.setLayoutParams(layout);
        return line;
    }

    /** It becomes smaller under the finger. */
    private void press(View view, Drawable shape, int radius, Runnable action) {
        GradientDrawable mask = new GradientDrawable();
        mask.setColor(Color.WHITE);
        mask.setCornerRadius(dp(radius));
        view.setBackground(new RippleDrawable(ColorStateList.valueOf(0x2a1c54e8), shape, mask));
        view.setOnClickListener(action == null ? null : v -> action.run());
        view.setOnTouchListener((v, event) -> {
            if (event.getAction() == MotionEvent.ACTION_DOWN) {
                v.animate().scaleX(0.96f).scaleY(0.96f).setDuration(90).start();
            } else if (event.getAction() == MotionEvent.ACTION_UP || event.getAction() == MotionEvent.ACTION_CANCEL) {
                v.animate().scaleX(1).scaleY(1).setDuration(380).setInterpolator(new OvershootInterpolator(3)).start();
            }
            return false;
        });
    }

    private GradientDrawable shape(int color, int radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(dp(radius));
        return shape;
    }

    private GradientDrawable primary(int color) {
        GradientDrawable shape = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{color == DANGER ? 0xffbf3b4d : 0xff2f66f5, color});
        shape.setCornerRadius(dp(22));
        shape.setStroke(dp(1), 0x40ffffff);
        return shape;
    }

    private ImageView image(int icon, int color, int size, int space) {
        ImageView image = new ImageView(this);
        image.setImageResource(icon);
        image.setImageTintList(ColorStateList.valueOf(color));
        image.setPadding(dp(space), dp(space), dp(space), dp(space));
        image.setLayoutParams(new LinearLayout.LayoutParams(dp(size), dp(size)));
        return image;
    }

    private View round(int icon, String label, Runnable action) {
        ImageView image = image(icon, INK, 46, 11);
        image.setContentDescription(label);
        press(image, new Glass(leaves, image, dp(23), 0xa6ffffff), 23, action);
        return image;
    }

    /** The main action, blue if it can be used. */
    private View button(int icon, String label, boolean blue, Runnable action) {
        return button(icon, label, blue ? Palette.ACCENT : Color.TRANSPARENT, action);
    }

    private View button(int icon, String label, int accent, Runnable action) {
        LinearLayout view = new LinearLayout(this);
        view.setGravity(Gravity.CENTER);
        boolean primary = accent != Color.TRANSPARENT;
        int color = primary ? Color.WHITE : GRAY;
        if (icon != 0) {
            view.addView(image(icon, color, 24, 0));
        }
        TextView name = medium(text(label, 17, color));
        name.setPadding(dp(icon == 0 ? 0 : 10), 0, 0, 0);
        name.setGravity(Gravity.CENTER);
        view.addView(name);
        view.setPadding(dp(8), dp(6), dp(8), dp(6));
        view.setMinimumHeight(dp(wide ? 54 : 56));
        press(view, primary ? primary(accent) : shape(0xb8ffffff, 22), 22, action);
        describeButton(view, label);
        return margin(view, 0, 0);
    }

    private View tile(int icon, String label, boolean enabled, boolean lit, Runnable action) {
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        view.setGravity(Gravity.CENTER);
        view.setPadding(0, dp(wide ? 10 : 15), 0, dp(wide ? 9 : 13));
        view.addView(image(icon, lit ? Color.WHITE : enabled ? Palette.ACCENT : GRAY, 27, 0));
        TextView name = centered(medium(text(label, 14, lit ? Color.WHITE : enabled ? INK : GRAY)));
        name.setPadding(0, dp(8), 0, 0);
        view.addView(name);
        press(view, shape(lit ? Palette.ACCENT : enabled ? 0xd9ffffff : 0x8cffffff, 22), 22,
                enabled ? action : this::notConnected);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, wide ? -1 : -2, 1);
        params.setMargins(dp(5), 0, dp(5), 0);
        view.setLayoutParams(params);
        return view;
    }

    /** The rows on a glass, two by two on a wide screen. */
    private LinearLayout group(String title, String detail, List<View> rows) {
        LinearLayout group = new LinearLayout(this);
        group.setOrientation(LinearLayout.VERTICAL);
        group.setBackground(new Glass(leaves, group, dp(26), READING_PANE));
        group.setPadding(dp(6), dp(6), dp(6), dp(6));
        group.addView(section(title, detail));
        if (!wide) {
            for (int i = 0; i < rows.size(); i++) {
                if (i > 0) {
                    group.addView(divider());
                }
                group.addView(rows.get(i));
            }
            return group;
        }
        for (int i = 0; i < rows.size(); i += 2) {
            if (i > 0) {
                group.addView(divider());
            }
            LinearLayout line = new LinearLayout(this);
            line.setClipChildren(false);
            line.addView(rows.get(i), new LinearLayout.LayoutParams(0, -1, 1));
            LinearLayout.LayoutParams second = new LinearLayout.LayoutParams(0, -2, 1);
            second.setMarginStart(dp(16));
            if (i + 1 < rows.size()) {
                second.height = -1;
            }
            line.addView(i + 1 < rows.size() ? rows.get(i + 1) : new View(this), second);
            group.addView(line);
        }
        return group;
    }

    private View row(int icon, String title, String detail, View end, Runnable action) {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(10), dp(8), dp(10), dp(8));
        ImageView image = new ImageView(this);
        image.setImageResource(icon);
        image.setImageTintList(ColorStateList.valueOf(Palette.ACCENT));
        image.setPadding(dp(9), dp(9), dp(9), dp(9));
        image.setBackground(shape(0xa6ffffff, 14));
        row.addView(image, new LinearLayout.LayoutParams(dp(40), dp(40)));
        LinearLayout texts = new LinearLayout(this);
        texts.setOrientation(LinearLayout.VERTICAL);
        texts.setPaddingRelative(dp(12), 0, dp(8), 0);
        TextView name = text(title, 16, INK);
        name.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        texts.addView(name);
        texts.addView(text(detail, 14, GRAY));
        row.addView(texts, new LinearLayout.LayoutParams(0, -2, 1));
        row.addView(end);
        press(row, null, 18, action);
        CharSequence endLabel = end instanceof TextView ? ((TextView) end).getText() : end.getContentDescription();
        String description = title + ", " + detail;
        describeButton(row, TextUtils.isEmpty(endLabel) ? description : description + ", " + endLabel);
        return row;
    }

    private void describeButton(LinearLayout view, String description) {
        view.setContentDescription(description);
        for (int i = 0; i < view.getChildCount(); i++) {
            view.getChildAt(i).setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
        }
        view.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override
            public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfo info) {
                super.onInitializeAccessibilityNodeInfo(host, info);
                info.setClassName(Button.class.getName());
            }
        });
    }

    /** A row of one line, where the height is short. */
    private View shortRow(int icon, String title, Runnable action) {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(10), 0, dp(8), 0);
        row.setMinimumHeight(dp(44));
        row.addView(image(icon, Palette.ACCENT, 24, 0));
        TextView name = medium(text(title, 16, INK));
        name.setPadding(dp(12), 0, dp(10), 0);
        row.addView(name, new LinearLayout.LayoutParams(0, -2, 1));
        row.addView(image(R.drawable.ic_next, GRAY, 22, 0));
        press(row, null, 16, action);
        return row;
    }

    private View link(String label, Runnable action) {
        TextView view = text(label, 15, Palette.ACCENT);
        view.setPadding(dp(6), dp(13), dp(6), dp(13));
        press(view, null, 16, action);
        return margin(view, 0, 0);
    }
}
