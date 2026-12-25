package com.wrappy.link;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.SweepGradient;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.SystemClock;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.animation.OvershootInterpolator;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * The live charge of the paired Mac as a floating liquid-glass orb.
 *
 * The liquid tilts with the same gravity spring as {@link LeavesView}, sloshes on tap or level changes,
 * splits the percentage numeral across its curved wave meniscus, and shifts smoothly between sapphire
 * (on battery), emerald-teal (charging / plugged in), and ruby (low battery). Live power context sits
 * inline in a frosted glass pill below the orb — tapping plays a tactile slosh and ripple with no popup.
 */
final class BatteryView extends LinearLayout {
    private static final int ORB_CANVAS_DP = 110;
    private static final int GLASS_DIAMETER_DP = 88;
    private static final int GLASS_TINT = 0xaef4f8ff;
    private static final int PILL_GLASS = 0xbef4f8ff;

    // Sapphire (matches the glass leaves), emerald-teal (charging / AC), and ruby (low battery).
    private static final int SAPPHIRE_ACCENT = Palette.ACCENT;
    private static final int SAPPHIRE_BACK_TOP = 0x8a5280ff;
    private static final int SAPPHIRE_BACK_BOTTOM = 0x9c2254e6;
    private static final int SAPPHIRE_FRONT_TOP = 0xff3b74ff;
    private static final int SAPPHIRE_FRONT_MID = 0xff174ae0;
    private static final int SAPPHIRE_FRONT_BOTTOM = 0xff0d2f9e;
    private static final int SAPPHIRE_MENISCUS = 0xffd1e4ff;

    private static final int EMERALD_ACCENT = 0xff09805e;
    private static final int EMERALD_BACK_TOP = 0x8222c997;
    private static final int EMERALD_BACK_BOTTOM = 0x960c8f6b;
    private static final int EMERALD_FRONT_TOP = 0xff10a87e;
    private static final int EMERALD_FRONT_MID = 0xff087f5b;
    private static final int EMERALD_FRONT_BOTTOM = 0xff055741;
    private static final int EMERALD_MENISCUS = 0xffb8ffe5;

    private static final int RUBY_ACCENT = 0xffb01e38;
    private static final int RUBY_BACK_TOP = 0x84e85b70;
    private static final int RUBY_BACK_BOTTOM = 0x96a82038;
    private static final int RUBY_FRONT_TOP = 0xffd93852;
    private static final int RUBY_FRONT_MID = 0xffb01e38;
    private static final int RUBY_FRONT_BOTTOM = 0xff7a1127;
    private static final int RUBY_MENISCUS = 0xffffc8d2;

    private static final int WAVE_SAMPLES = 36;
    private static final int BUBBLE_COUNT = 14;
    private static final int POP_COUNT = 6;

    private final LeavesView leaves;
    private final float dp;
    private final float touchSlop;
    private final OrbStage orbStage;
    private final OrbView orb;
    private final View statusDot;
    private final GradientDrawable dotShape;
    private final TextView statusText;
    private final boolean animated;

    private int level = -1;
    private boolean pluggedIn;
    private boolean charging;
    private int minutes = -1;

    // Smoothed presentation state driven by a single frame loop.
    private float shown;
    private float fillDelay;
    private float emeraldMix;
    private float rubyMix;
    private float chargingFlow;
    private float lowPulseMix;
    private float sloshAngle;
    private float sloshVel;
    private float ripple;
    private float shockwave = 1f;
    private float sheen = 2f;
    private float sheenCooldown = 4.5f;
    private float cometAngle = -90f;
    private float phase;
    private float lastTiltTarget;
    private long lastFrameMs;
    private boolean running;
    private boolean visibleInWindow;

    // Cached colors derived each frame from emeraldMix and rubyMix.
    private int accentColor = SAPPHIRE_ACCENT;
    private int backTop = SAPPHIRE_BACK_TOP;
    private int backBottom = SAPPHIRE_BACK_BOTTOM;
    private int frontTop = SAPPHIRE_FRONT_TOP;
    private int frontMid = SAPPHIRE_FRONT_MID;
    private int frontBottom = SAPPHIRE_FRONT_BOTTOM;
    private int meniscusColor = SAPPHIRE_MENISCUS;

    // Cached numeral strings & widths so onDraw never allocates.
    private String numberLabel = "";
    private float numberWidth;
    private float percentWidth;
    private float pairGap;
    private boolean measureDirty = true;

    // Particle pools.
    private final float[] bubX = new float[BUBBLE_COUNT];
    private final float[] bubY = new float[BUBBLE_COUNT];
    private final float[] bubR = new float[BUBBLE_COUNT];
    private final float[] bubSpeed = new float[BUBBLE_COUNT];
    private final float[] bubPhase = new float[BUBBLE_COUNT];
    private final float[] bubBurst = new float[BUBBLE_COUNT];

    private final float[] popX = new float[POP_COUNT];
    private final float[] popAge = new float[POP_COUNT];
    private int nextPop;

    // Touch gesture tracking on the orb (tactile slosh only — never opens a popup).
    private float downX;
    private float lastDragX;
    private boolean dragging;

    BatteryView(Context context, LeavesView leaves) {
        super(context);
        this.leaves = leaves;
        dp = getResources().getDisplayMetrics().density;
        touchSlop = ViewConfiguration.get(context).getScaledTouchSlop();
        animated = ValueAnimator.areAnimatorsEnabled();

        setOrientation(VERTICAL);
        setGravity(Gravity.CENTER_HORIZONTAL);
        setClipChildren(false);
        setClipToPadding(false);
        setClickable(false);
        setFocusable(true);
        setMinimumWidth(px(ORB_CANVAS_DP));

        initBubbles();

        orbStage = new OrbStage(context);
        orbStage.setClipChildren(false);
        orbStage.setClipToPadding(false);
        View glassDisc = new View(context);
        glassDisc.setBackground(new Glass(leaves, glassDisc, px(GLASS_DIAMETER_DP / 2f), GLASS_TINT));
        orbStage.addView(glassDisc, new FrameLayout.LayoutParams(
                px(GLASS_DIAMETER_DP), px(GLASS_DIAMETER_DP), Gravity.CENTER));
        orb = new OrbView(context);
        orbStage.addView(orb, new FrameLayout.LayoutParams(
                px(ORB_CANVAS_DP), px(ORB_CANVAS_DP), Gravity.CENTER));
        orbStage.setOnTouchListener(this::onOrbTouch);
        addView(orbStage, new LayoutParams(px(ORB_CANVAS_DP), px(ORB_CANVAS_DP)));

        LinearLayout pill = new LinearLayout(context);
        pill.setOrientation(HORIZONTAL);
        pill.setGravity(Gravity.CENTER_VERTICAL);
        pill.setPaddingRelative(px(9), px(4), px(10), px(4));
        pill.setBackground(new Glass(leaves, pill, px(12), PILL_GLASS));

        statusDot = new View(context);
        dotShape = new GradientDrawable();
        dotShape.setShape(GradientDrawable.OVAL);
        dotShape.setColor(SAPPHIRE_ACCENT);
        statusDot.setBackground(dotShape);
        LayoutParams dotLayout = new LayoutParams(px(6), px(6));
        dotLayout.setMarginEnd(px(5));
        pill.addView(statusDot, dotLayout);

        statusText = new TextView(context);
        statusText.setIncludeFontPadding(false);
        statusText.setTextSize(11);
        statusText.setTextColor(Palette.INK);
        statusText.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        statusText.setFontFeatureSettings("'tnum'");
        statusText.setMaxLines(2);
        statusText.setMaxWidth(px(138));
        statusText.setGravity(Gravity.CENTER);
        pill.addView(statusText);

        LayoutParams pillLayout = new LayoutParams(-2, -2);
        // OrbView has 11dp below the 88dp sphere rim; pull the pill up so the gap is a crisp 6dp.
        pillLayout.topMargin = -px(5);
        addView(pill, pillLayout);

        for (int i = 0; i < getChildCount(); ++i) {
            getChildAt(i).setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
        }
    }

    private void initBubbles() {
        for (int i = 0; i < BUBBLE_COUNT; ++i) {
            // Deterministic golden-ratio scatter so the cluster always looks organic.
            float seed = frac((i + 1) * 0.6180339f);
            bubX[i] = (seed * 2f - 1f) * 0.78f;
            bubY[i] = frac((i + 1) * 0.381966f);
            bubR[i] = 1.25f + frac((i + 1) * 0.754877f) * 2.15f;
            bubSpeed[i] = 0.14f + frac((i + 1) * 0.569840f) * 0.20f;
            bubPhase[i] = i * 1.37f;
        }
        for (int i = 0; i < POP_COUNT; ++i) {
            popAge[i] = 1f;
        }
    }

    void set(int level, boolean pluggedIn, boolean charging, int minutes) {
        int bounded = Math.max(0, Math.min(100, level));
        boolean activeCharge = pluggedIn && charging;
        int cleanMinutes = minutes > 0 ? minutes : -1;
        if (this.level == bounded && this.pluggedIn == pluggedIn && this.charging == activeCharge
                && this.minutes == cleanMinutes) {
            return;
        }
        int oldLevel = this.level;
        boolean oldPlugged = this.pluggedIn;
        boolean oldCharging = this.charging;
        this.level = bounded;
        this.pluggedIn = pluggedIn;
        this.charging = activeCharge;
        this.minutes = cleanMinutes;

        numberLabel = Integer.toString(bounded);
        measureDirty = true;
        statusText.setText(statusLabel(bounded, pluggedIn, activeCharge, cleanMinutes));
        setContentDescription(accessibilityText(bounded, pluggedIn, activeCharge, cleanMinutes));

        float target = bounded / 100f;
        if (oldLevel < 0) {
            if (animated) {
                shown = 0f;
                fillDelay = 0.22f;
                emeraldMix = pluggedIn ? 1f : 0f;
                rubyMix = (!pluggedIn && bounded <= 20) ? 1f : 0f;
                chargingFlow = activeCharge ? 1f : 0f;
                lowPulseMix = (!pluggedIn && bounded <= 20) ? 1f : 0f;
                sloshVel += 55f;
                sheen = -0.3f;
            } else {
                snapState(target);
            }
        } else if (animated) {
            if (oldLevel != bounded) {
                float delta = bounded - oldLevel;
                sloshVel += Math.max(-160f, Math.min(160f, delta * 9f));
                ripple = Math.max(ripple, 0.45f);
            }
            if (oldPlugged != pluggedIn || oldCharging != activeCharge) {
                ripple = 1f;
                sheen = -0.25f;
                if (activeCharge) {
                    shockwave = 0f;
                    launchBubbleBurst();
                    sloshVel += 120f;
                }
            }
        } else {
            snapState(target);
        }

        updateColors();
        syncDot();
        ensureAnimating();
        orbStage.invalidate();
        orb.invalidate();
    }

    void clear() {
        if (level < 0) {
            return;
        }
        level = -1;
        shown = 0f;
        fillDelay = 0f;
        running = false;
        lastFrameMs = 0;
        removeCallbacks(null);
    }

    private void snapState(float target) {
        shown = target;
        fillDelay = 0f;
        emeraldMix = pluggedIn ? 1f : 0f;
        rubyMix = (!pluggedIn && level <= 20) ? 1f : 0f;
        chargingFlow = charging ? 1f : 0f;
        lowPulseMix = (!pluggedIn && level <= 20) ? 1f : 0f;
        sloshAngle = 0f;
        sloshVel = 0f;
        ripple = 0f;
        shockwave = 1f;
        sheen = 2f;
    }

    private boolean onOrbTouch(View view, MotionEvent event) {
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downX = event.getX();
                lastDragX = downX;
                dragging = false;
                if (animated) {
                    view.animate().scaleX(0.94f).scaleY(0.94f).setDuration(110).start();
                    ripple = Math.max(ripple, 0.4f);
                    ensureAnimating();
                }
                return true;
            case MotionEvent.ACTION_MOVE:
                float x = event.getX();
                if (!dragging && Math.abs(x - downX) > touchSlop) {
                    dragging = true;
                    view.getParent().requestDisallowInterceptTouchEvent(true);
                }
                if (dragging && animated) {
                    float dx = x - lastDragX;
                    sloshVel = clamp(sloshVel + dx * 6.5f, -340f, 340f);
                    ripple = Math.min(1.2f, ripple + Math.abs(dx) / (45f * dp));
                }
                lastDragX = x;
                return true;
            case MotionEvent.ACTION_UP:
                view.animate().scaleX(1f).scaleY(1f).setDuration(420)
                        .setInterpolator(new OvershootInterpolator(2.8f)).start();
                if (!dragging) {
                    triggerSlosh(event.getX() < view.getWidth() / 2f ? 1f : -1f);
                }
                dragging = false;
                return true;
            case MotionEvent.ACTION_CANCEL:
                dragging = false;
                view.animate().scaleX(1f).scaleY(1f).setDuration(300).start();
                return true;
            default:
                return false;
        }
    }

    private void triggerSlosh(float direction) {
        performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
        if (!animated) {
            return;
        }
        sloshVel = clamp(sloshVel + direction * 215f, -340f, 340f);
        ripple = 1.0f;
        shockwave = 0f;
        sheen = -0.25f;
        launchBubbleBurst();
        ensureAnimating();
    }

    private void launchBubbleBurst() {
        for (int i = 0; i < BUBBLE_COUNT; ++i) {
            if (i % 2 == 0) {
                bubBurst[i] = 1f;
                bubY[i] = frac(i * 0.27f) * 0.25f;
                bubX[i] = ((i / (float) BUBBLE_COUNT) * 2f - 1f) * 0.52f;
            }
        }
    }

    @Override
    public void onVisibilityAggregated(boolean isVisible) {
        super.onVisibilityAggregated(isVisible);
        visibleInWindow = isVisible;
        if (!isVisible) {
            running = false;
            lastFrameMs = 0;
        } else {
            ensureAnimating();
        }
    }

    @Override
    protected void onDetachedFromWindow() {
        running = false;
        lastFrameMs = 0;
        super.onDetachedFromWindow();
    }

    private void ensureAnimating() {
        if (!animated || !visibleInWindow || level < 0 || running) {
            return;
        }
        running = true;
        lastFrameMs = 0;
        orb.postInvalidateOnAnimation();
    }

    private void step(long nowMs) {
        float dt = lastFrameMs == 0 ? 0f : Math.min(0.033f, (nowMs - lastFrameMs) / 1000f);
        lastFrameMs = nowMs;
        if (dt <= 0f) {
            return;
        }
        phase = (phase + dt) % 6283.185f;

        // Smooth level sweep (waits briefly on first reveal so the orb fills as it arrives).
        float targetLevel = level / 100f;
        if (fillDelay > 0f) {
            fillDelay = Math.max(0f, fillDelay - dt);
        } else {
            float fillRate = Math.abs(targetLevel - shown) > 0.15f ? 3.2f : 4.2f;
            shown += (targetLevel - shown) * (1f - (float) Math.exp(-fillRate * dt));
            if (Math.abs(targetLevel - shown) < 0.0008f) {
                shown = targetLevel;
            }
        }

        // Smooth state palette crossfades (never snap when plugging/unplugging).
        float targetEmerald = pluggedIn ? 1f : 0f;
        float targetRuby = (!pluggedIn && level <= 20) ? 1f : 0f;
        float targetFlow = charging ? 1f : 0f;
        float targetLowPulse = (!pluggedIn && level <= 20) ? 1f : 0f;
        float colorStep = 1f - (float) Math.exp(-5.0f * dt);
        emeraldMix += (targetEmerald - emeraldMix) * colorStep;
        rubyMix += (targetRuby - rubyMix) * colorStep;
        chargingFlow += (targetFlow - chargingFlow) * colorStep;
        lowPulseMix += (targetLowPulse - lowPulseMix) * colorStep;
        updateColors();
        syncDot();

        // Gravity tilt + damped slosh spring, sub-stepped like LeavesView for stability.
        float tilt = clamp(leaves.leanX() * 20f, -18f, 18f);
        if (Math.abs(tilt - lastTiltTarget) > 0.3f) {
            sloshVel += (tilt - lastTiltTarget) * 1.9f;
            lastTiltTarget = tilt;
        }
        float ambientTilt = (float) Math.sin(phase * 0.9f) * 1.15f;
        float targetAngle = tilt + ambientTilt;
        for (int s = 0; s < 4; ++s) {
            float h = dt * 0.25f;
            float force = (targetAngle - sloshAngle) * 26f - sloshVel * 3.8f;
            sloshVel += force * h;
            sloshAngle += sloshVel * h;
        }
        sloshAngle = clamp(sloshAngle, -28f, 28f);

        // Decaying tap ripple & shockwave.
        ripple *= (float) Math.exp(-1.9f * dt);
        if (ripple < 0.005f) {
            ripple = 0f;
        }
        if (shockwave < 1f) {
            shockwave = Math.min(1f, shockwave + dt * 1.65f);
        }

        // Occasional diagonal glass sheen sweep (faster when full/plugged in).
        if (sheen < 1.5f) {
            sheen += dt * 1.15f;
        } else {
            sheenCooldown -= dt;
            if (sheenCooldown <= 0f) {
                sheen = -0.35f;
                sheenCooldown = pluggedIn && level >= 100 ? 4.2f : 7.5f;
            }
        }

        // Orbiting charging comet.
        if (chargingFlow > 0.01f) {
            cometAngle = (cometAngle + dt * (115f + 25f * chargingFlow)) % 360f;
        }

        // Rising bubbles and surface pop ripples.
        float activeBubbles = 4f + chargingFlow * (BUBBLE_COUNT - 4f);
        for (int i = 0; i < BUBBLE_COUNT; ++i) {
            boolean burst = bubBurst[i] > 0.02f;
            if (burst) {
                bubBurst[i] = Math.max(0f, bubBurst[i] - dt * 0.7f);
            }
            if (i < activeBubbles || burst) {
                float speedBoost = burst ? 2.1f : (0.55f + 0.95f * chargingFlow);
                bubY[i] += bubSpeed[i] * speedBoost * dt;
                if (bubY[i] >= 1f) {
                    if (chargingFlow > 0.25f || burst) {
                        popX[nextPop] = bubX[i] + (float) Math.sin(phase * 2.2f + bubPhase[i]) * 0.08f;
                        popAge[nextPop] = 0f;
                        nextPop = (nextPop + 1) % POP_COUNT;
                    }
                    bubY[i] = 0f;
                    bubX[i] = (frac((i + 1) * 0.6180339f + phase * 0.13f) * 2f - 1f) * 0.78f;
                }
            }
        }
        for (int i = 0; i < POP_COUNT; ++i) {
            if (popAge[i] < 1f) {
                popAge[i] = Math.min(1f, popAge[i] + dt * 2.4f);
            }
        }
    }

    private void updateColors() {
        accentColor = blendState(SAPPHIRE_ACCENT, EMERALD_ACCENT, RUBY_ACCENT);
        backTop = blendState(SAPPHIRE_BACK_TOP, EMERALD_BACK_TOP, RUBY_BACK_TOP);
        backBottom = blendState(SAPPHIRE_BACK_BOTTOM, EMERALD_BACK_BOTTOM, RUBY_BACK_BOTTOM);
        frontTop = blendState(SAPPHIRE_FRONT_TOP, EMERALD_FRONT_TOP, RUBY_FRONT_TOP);
        frontMid = blendState(SAPPHIRE_FRONT_MID, EMERALD_FRONT_MID, RUBY_FRONT_MID);
        frontBottom = blendState(SAPPHIRE_FRONT_BOTTOM, EMERALD_FRONT_BOTTOM, RUBY_FRONT_BOTTOM);
        meniscusColor = blendState(SAPPHIRE_MENISCUS, EMERALD_MENISCUS, RUBY_MENISCUS);
    }

    private void syncDot() {
        dotShape.setColor(accentColor);
        if (animated && (chargingFlow > 0.2f || lowPulseMix > 0.2f)) {
            float speed = lowPulseMix > 0.2f ? 4.0f : 3.2f;
            statusDot.setAlpha(0.55f + 0.45f * (0.5f + 0.5f * (float) Math.sin(phase * speed)));
        } else {
            statusDot.setAlpha(1f);
        }
    }

    private int blendState(int sapphire, int emerald, int ruby) {
        int c = lerpArgb(sapphire, ruby, rubyMix);
        return lerpArgb(c, emerald, emeraldMix);
    }

    /** Draws the colored caustic glow, low-battery pulse, and tap shockwave behind the glass disc. */
    private final class OrbStage extends FrameLayout {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private RadialGradient causticShader;
        private int lastCausticColor;
        private float lastRadius;

        OrbStage(Context context) {
            super(context);
            setWillNotDraw(false);
        }

        @Override
        protected void dispatchDraw(Canvas canvas) {
            if (level >= 0) {
                float cx = getWidth() / 2f;
                float cy = getHeight() / 2f;
                float r = GLASS_DIAMETER_DP * dp / 2f;

                // Soft colored caustic cast underneath the liquid sphere.
                if (causticShader == null || lastCausticColor != accentColor || lastRadius != r) {
                    lastCausticColor = accentColor;
                    lastRadius = r;
                    causticShader = new RadialGradient(0, 0, r * 1.18f,
                            new int[]{withAlpha(accentColor, 62), withAlpha(accentColor, 20), withAlpha(accentColor, 0)},
                            new float[]{0f, 0.58f, 1f}, Shader.TileMode.CLAMP);
                }
                canvas.save();
                canvas.translate(cx + leaves.leanX() * 3.5f * dp, cy + 7f * dp);
                paint.setStyle(Paint.Style.FILL);
                paint.setShader(causticShader);
                canvas.drawCircle(0, 0, r * 1.18f, paint);
                canvas.restore();
                paint.setShader(null);

                // Subtle low-battery heartbeat halo around the sphere.
                if (lowPulseMix > 0.02f && animated) {
                    float t = (phase * 0.42f) % 1f;
                    float ease = 1f - (1f - t) * (1f - t);
                    paint.setStyle(Paint.Style.STROKE);
                    paint.setStrokeWidth((2.2f - 1.4f * ease) * dp);
                    paint.setColor(withAlpha(RUBY_ACCENT, Math.round(lowPulseMix * (1f - ease) * 120f)));
                    canvas.drawCircle(cx, cy, r + (3f + ease * 13f) * dp, paint);
                }

                // Gentle charging aura halo behind the orbit ring.
                if (chargingFlow > 0.02f) {
                    float breathe = animated ? 0.65f + 0.35f * (float) Math.sin(phase * 2.1f) : 0.7f;
                    paint.setStyle(Paint.Style.STROKE);
                    paint.setStrokeWidth(5f * dp);
                    paint.setColor(withAlpha(EMERALD_ACCENT, Math.round(chargingFlow * breathe * 34f)));
                    canvas.drawCircle(cx, cy, r + 4.8f * dp, paint);
                }
            }
            super.dispatchDraw(canvas);
        }
    }

    /** Renders the liquid waves, bubbles, split-wave typography, glass speculars, and charging comet. */
    private final class OrbView extends View {
        private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint numPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint pctPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Path innerCircle = new Path();
        private final Path frontWave = new Path();
        private final Path backWave = new Path();
        private final Path meniscus = new Path();
        private final Path bolt = new Path();
        private final RectF orbitRect = new RectF();
        private final Matrix cometMatrix = new Matrix();
        private final Matrix sheenMatrix = new Matrix();

        private LinearGradient frontShader;
        private LinearGradient backShader;
        private LinearGradient sheenShader;
        private LinearGradient rimShader;
        private RadialGradient domeHighlight;
        private RadialGradient innerBounce;
        private RadialGradient causticInner;
        private SweepGradient cometShader;
        private int cachedFrontTop;
        private int cachedBackTop;
        private int cachedAccent;
        private int cachedCometColor;
        private int cachedBounceColor;

        private float cx;
        private float cy;
        private float sphereR;
        private float innerR;
        private float orbitR;

        OrbView(Context context) {
            super(context);
            stroke.setStyle(Paint.Style.STROKE);
            stroke.setStrokeCap(Paint.Cap.ROUND);
            numPaint.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
            numPaint.setFontFeatureSettings("'tnum'");
            pctPaint.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
            pctPaint.setFontFeatureSettings("'tnum'");

            // Crisp lightning glyph normalized inside [-0.5, 0.5] x [-0.5, 0.5].
            bolt.moveTo(0.11f, -0.50f);
            bolt.lineTo(-0.34f, 0.06f);
            bolt.lineTo(-0.03f, 0.06f);
            bolt.lineTo(-0.13f, 0.50f);
            bolt.lineTo(0.34f, -0.06f);
            bolt.lineTo(0.03f, -0.06f);
            bolt.close();
        }

        @Override
        protected void onSizeChanged(int w, int h, int oldW, int oldH) {
            cx = w / 2f;
            cy = h / 2f;
            sphereR = GLASS_DIAMETER_DP * dp / 2f;
            innerR = sphereR - 1.4f * dp;
            orbitR = sphereR + 4.8f * dp;
            orbitRect.set(cx - orbitR, cy - orbitR, cx + orbitR, cy + orbitR);

            innerCircle.rewind();
            innerCircle.addCircle(cx, cy, innerR, Path.Direction.CW);

            float top = cy - innerR;
            float bottom = cy + innerR;
            sheenShader = new LinearGradient(-sphereR * 0.4f, 0, sphereR * 0.4f, 0,
                    new int[]{0x00ffffff, 0x70ffffff, 0x00ffffff}, new float[]{0f, 0.5f, 1f},
                    Shader.TileMode.CLAMP);
            rimShader = new LinearGradient(cx - innerR, top, cx + innerR, bottom,
                    new int[]{0xe6ffffff, 0x26ffffff, 0x80d4e3ff}, new float[]{0f, 0.48f, 1f},
                    Shader.TileMode.CLAMP);
            domeHighlight = new RadialGradient(cx - innerR * 0.34f, cy - innerR * 0.42f, innerR * 0.62f,
                    new int[]{0x9effffff, 0x28ffffff, 0x00ffffff}, new float[]{0f, 0.48f, 1f},
                    Shader.TileMode.CLAMP);

            float scaledDensity = getResources().getDisplayMetrics().scaledDensity;
            float numSize = Math.min(25f * scaledDensity, innerR * 0.61f);
            float pctSize = numSize * 0.49f;
            numPaint.setTextSize(numSize);
            pctPaint.setTextSize(pctSize);
            pairGap = 1.2f * dp;
            measureDirty = true;

            cachedFrontTop = 0;
            cachedBackTop = 0;
            cachedCometColor = 0;
            cachedAccent = 0;
            cachedBounceColor = 0;
        }

        private void ensureShaders() {
            float top = cy - innerR;
            float bottom = cy + innerR;
            if (frontShader == null || cachedFrontTop != frontTop) {
                cachedFrontTop = frontTop;
                frontShader = new LinearGradient(0, top, 0, bottom,
                        new int[]{frontTop, frontMid, frontBottom}, new float[]{0f, 0.52f, 1f},
                        Shader.TileMode.CLAMP);
            }
            if (backShader == null || cachedBackTop != backTop) {
                cachedBackTop = backTop;
                backShader = new LinearGradient(0, top, 0, bottom,
                        new int[]{backTop, backBottom}, null, Shader.TileMode.CLAMP);
            }
            if (causticInner == null || cachedAccent != accentColor) {
                cachedAccent = accentColor;
                causticInner = new RadialGradient(0, 0, innerR * 0.72f,
                        new int[]{0x38ffffff, 0x0cffffff, 0x00ffffff}, new float[]{0f, 0.55f, 1f},
                        Shader.TileMode.CLAMP);
            }
            if (innerBounce == null || cachedBounceColor != meniscusColor) {
                cachedBounceColor = meniscusColor;
                innerBounce = new RadialGradient(cx + innerR * 0.36f, cy + innerR * 0.46f, innerR * 0.58f,
                        new int[]{withAlpha(meniscusColor, 95), withAlpha(meniscusColor, 0)},
                        null, Shader.TileMode.CLAMP);
            }
            if (cometShader == null || cachedCometColor != accentColor) {
                cachedCometColor = accentColor;
                int head = lerpArgb(accentColor, Color.WHITE, 0.42f);
                cometShader = new SweepGradient(cx, cy,
                        new int[]{withAlpha(accentColor, 0), withAlpha(accentColor, 0),
                                withAlpha(accentColor, 110), head, withAlpha(accentColor, 0)},
                        new float[]{0f, 0.78f, 0.91f, 0.988f, 1f});
            }
        }

        @Override
        protected void onDraw(Canvas canvas) {
            if (level < 0 || innerR <= 0f) {
                return;
            }
            if (animated && running) {
                step(SystemClock.uptimeMillis());
                orbStage.invalidate();
            }
            ensureShaders();
            if (measureDirty) {
                numberWidth = numPaint.measureText(numberLabel);
                percentWidth = pctPaint.measureText("%");
                measureDirty = false;
            }

            drawOrbit(canvas);

            // Compute curved wave contour for both layers.
            float clampedFill = clamp(shown, 0f, 1f);
            float baseY = cy + innerR - 2f * innerR * clampedFill;
            // Ensure 1..4% still shows a visible ember meniscus sliver at the very bottom.
            if (level > 0 && level < 5 && fillDelay <= 0f) {
                baseY = Math.min(baseY, cy + innerR - 5.2f * dp);
            }
            float edgeFade = (float) Math.sin(Math.PI * clampedFill);
            float ampBoost = Math.min(4.2f * dp, Math.abs(sloshVel) * 0.011f * dp + ripple * 2.8f * dp);
            float frontAmp = (1.9f * dp + ampBoost) * (0.28f + 0.72f * edgeFade)
                    * (clampedFill > 0.008f && clampedFill < 0.992f ? 1f : 0f);
            float backAmp = frontAmp * 0.85f;
            float slope = (float) Math.tan(Math.toRadians(sloshAngle * (0.2f + 0.8f * edgeFade)));
            buildWave(backWave, null, baseY - 1.1f * dp * edgeFade, slope * 0.75f, backAmp,
                    0.072f / dp, -phase * 1.45f + 2.1f, 0.135f / dp, phase * 1.05f + 0.6f);
            buildWave(frontWave, meniscus, baseY, slope, frontAmp,
                    0.068f / dp, phase * 2.05f, 0.145f / dp, -phase * 1.55f + 1.4f);

            // Interior clipped to the blown-glass sphere.
            canvas.save();
            canvas.clipPath(innerCircle);

            // Subtle upper-sphere glass depth.
            fill.setStyle(Paint.Style.FILL);
            fill.setShader(null);
            fill.setColor(withAlpha(accentColor, 14));
            canvas.drawCircle(cx, cy, innerR, fill);

            // Back wave.
            fill.setShader(backShader);
            canvas.drawPath(backWave, fill);

            // Front wave.
            fill.setShader(frontShader);
            canvas.drawPath(frontWave, fill);

            // Subsurface caustic glow, bubbles, and surface pops clipped strictly inside the front wave.
            canvas.save();
            canvas.clipPath(frontWave);
            if (clampedFill > 0.08f) {
                canvas.save();
                canvas.translate(cx - innerR * 0.18f + leaves.leanX() * 8f * dp,
                        cy + innerR * 0.28f - innerR * 0.25f * clampedFill);
                fill.setShader(causticInner);
                canvas.drawCircle(0, 0, innerR * 0.72f, fill);
                canvas.restore();
                fill.setShader(null);
            }
            drawBubbles(canvas, baseY, slope, clampedFill);
            canvas.restore();

            // Luminous meniscus crest highlight.
            if (clampedFill > 0.015f && clampedFill < 0.985f) {
                stroke.setShader(null);
                stroke.setStrokeWidth(3.2f * dp);
                stroke.setColor(withAlpha(meniscusColor, 95));
                canvas.drawPath(meniscus, stroke);
                stroke.setStrokeWidth(1.35f * dp);
                stroke.setColor(withAlpha(Color.WHITE, 218));
                canvas.drawPath(meniscus, stroke);
            }

            drawPopRipples(canvas, baseY, slope);

            // Split-contrast typography: ink on porcelain glass, pure white submerged behind the wave.
            drawReadout(canvas, Palette.INK, accentColor, false);
            canvas.save();
            canvas.clipPath(frontWave);
            drawReadout(canvas, Color.WHITE, Color.WHITE, true);
            canvas.restore();

            // 3D blown-glass specular dome & bottom-right bounce caustic.
            canvas.save();
            canvas.translate(leaves.leanX() * 3f * dp, leaves.leanY() * 2f * dp);
            fill.setShader(domeHighlight);
            canvas.drawCircle(cx, cy, innerR, fill);
            canvas.restore();

            fill.setShader(innerBounce);
            canvas.drawCircle(cx, cy, innerR, fill);
            fill.setShader(null);

            // Diagonal silky glass sheen sweep (periodic or triggered on tap / plug-in).
            if (sheen >= -0.35f && sheen <= 1.45f) {
                float offset = (sheen - 0.5f) * sphereR * 3.1f;
                canvas.save();
                canvas.translate(cx, cy);
                canvas.rotate(26f);
                sheenMatrix.setTranslate(offset, 0f);
                sheenShader.setLocalMatrix(sheenMatrix);
                fill.setShader(sheenShader);
                canvas.drawRect(-sphereR * 1.6f, -sphereR * 1.6f, sphereR * 1.6f, sphereR * 1.6f, fill);
                fill.setShader(null);
                canvas.restore();
            }

            // Crisp specular glass inner rim.
            stroke.setShader(rimShader);
            stroke.setStrokeWidth(1.25f * dp);
            canvas.drawCircle(cx, cy, innerR - 0.4f * dp, stroke);
            stroke.setShader(null);

            canvas.restore(); // end innerCircle clip

            // Expanding glass shockwave ring on tap / plug-in.
            if (shockwave < 1f) {
                float ease = 1f - (1f - shockwave) * (1f - shockwave);
                stroke.setShader(null);
                stroke.setStrokeWidth((2.0f - 1.3f * ease) * dp);
                stroke.setColor(withAlpha(lerpArgb(accentColor, Color.WHITE, 0.35f),
                        Math.round((1f - ease) * 165f)));
                canvas.drawCircle(cx, cy, sphereR + ease * 10.5f * dp, stroke);
            }

            if (animated && running) {
                postInvalidateOnAnimation();
            }
        }

        private void drawOrbit(Canvas canvas) {
            stroke.setShader(null);
            // Subtle background track.
            stroke.setStrokeWidth(2.2f * dp);
            stroke.setColor(withAlpha(accentColor, 34));
            canvas.drawCircle(cx, cy, orbitR, stroke);

            // Calibrated progress arc.
            float sweep = 360f * clamp(shown, 0f, 1f);
            if (sweep > 0.5f) {
                stroke.setStrokeWidth(2.6f * dp);
                stroke.setColor(withAlpha(accentColor, 205));
                canvas.drawArc(orbitRect, -90f, sweep, false, stroke);

                // Jewel bead at the tip of the charge arc when not completely full.
                if (sweep < 358f) {
                    double tipRad = Math.toRadians(-90f + sweep);
                    float tx = cx + orbitR * (float) Math.cos(tipRad);
                    float ty = cy + orbitR * (float) Math.sin(tipRad);
                    fill.setShader(null);
                    fill.setStyle(Paint.Style.FILL);
                    fill.setColor(withAlpha(accentColor, 72));
                    canvas.drawCircle(tx, ty, 4.1f * dp, fill);
                    fill.setColor(accentColor);
                    canvas.drawCircle(tx, ty, 2.3f * dp, fill);
                    fill.setColor(Color.WHITE);
                    canvas.drawCircle(tx, ty, 1.0f * dp, fill);
                }
            }

            // Orbiting energy comet when actively charging.
            if (chargingFlow > 0.02f) {
                cometMatrix.setRotate(cometAngle, cx, cy);
                cometShader.setLocalMatrix(cometMatrix);
                stroke.setShader(cometShader);
                stroke.setAlpha(Math.round(chargingFlow * 255f));
                stroke.setStrokeWidth(3.0f * dp);
                canvas.drawArc(orbitRect, cometAngle - 72f, 70f, false, stroke);
                stroke.setShader(null);
                stroke.setAlpha(255);

                double headRad = Math.toRadians(cometAngle - 2f);
                float hx = cx + orbitR * (float) Math.cos(headRad);
                float hy = cy + orbitR * (float) Math.sin(headRad);
                fill.setShader(null);
                fill.setStyle(Paint.Style.FILL);
                fill.setColor(withAlpha(EMERALD_ACCENT, Math.round(chargingFlow * 95f)));
                canvas.drawCircle(hx, hy, 4.6f * dp, fill);
                fill.setColor(withAlpha(Color.WHITE, Math.round(chargingFlow * 245f)));
                canvas.drawCircle(hx, hy, 2.0f * dp, fill);
            }
        }

        private void buildWave(Path area, Path crest, float baseY, float slope, float amp,
                               float freq1, float phase1, float freq2, float phase2) {
            area.rewind();
            if (crest != null) {
                crest.rewind();
            }
            float left = cx - innerR - 3f * dp;
            float right = cx + innerR + 3f * dp;
            float step = (right - left) / WAVE_SAMPLES;
            for (int i = 0; i <= WAVE_SAMPLES; ++i) {
                float x = left + i * step;
                float dx = x - cx;
                float y = baseY + dx * slope
                        + amp * (float) Math.sin(dx * freq1 + phase1)
                        + amp * 0.34f * (float) Math.sin(dx * freq2 + phase2);
                if (i == 0) {
                    area.moveTo(x, y);
                    if (crest != null) {
                        crest.moveTo(x, y);
                    }
                } else {
                    area.lineTo(x, y);
                    if (crest != null) {
                        crest.lineTo(x, y);
                    }
                }
            }
            float bottom = cy + innerR + 4f * dp;
            area.lineTo(right, bottom);
            area.lineTo(left, bottom);
            area.close();
        }

        private void drawBubbles(Canvas canvas, float baseY, float slope, float clampedFill) {
            if (clampedFill < 0.06f) {
                return;
            }
            float activeBubbles = 4f + chargingFlow * (BUBBLE_COUNT - 4f);
            float bottomY = cy + innerR;
            fill.setShader(null);
            fill.setStyle(Paint.Style.FILL);
            stroke.setShader(null);
            stroke.setStrokeWidth(0.75f * dp);

            for (int i = 0; i < BUBBLE_COUNT; ++i) {
                boolean burst = bubBurst[i] > 0.02f;
                if (i >= activeBubbles && !burst) {
                    continue;
                }
                float visibility = burst ? Math.max(0.5f, bubBurst[i])
                        : Math.min(1f, activeBubbles - i) * (0.45f + 0.55f * chargingFlow);
                float bx = cx + bubX[i] * innerR * 0.88f
                        + (float) Math.sin(phase * 2.1f + bubPhase[i]) * 2.6f * dp;
                float surfaceY = baseY + (bx - cx) * slope;
                float by = bottomY - bubY[i] * Math.max(0f, bottomY - surfaceY);
                float fadeTop = Math.min(1f, Math.max(0f, (by - surfaceY) / (6f * dp)));
                float fadeBot = Math.min(1f, Math.max(0f, (bottomY - by) / (6f * dp)));
                float alpha = visibility * fadeTop * fadeBot;
                if (alpha < 0.04f) {
                    continue;
                }
                float r = bubR[i] * dp * (0.85f + 0.25f * chargingFlow);
                fill.setColor(withAlpha(Color.WHITE, Math.round(alpha * 72f)));
                canvas.drawCircle(bx, by, r, fill);
                stroke.setColor(withAlpha(Color.WHITE, Math.round(alpha * 155f)));
                canvas.drawCircle(bx, by, r, stroke);
                fill.setColor(withAlpha(Color.WHITE, Math.round(alpha * 220f)));
                canvas.drawCircle(bx - r * 0.3f, by - r * 0.3f, Math.max(0.6f * dp, r * 0.26f), fill);
            }
        }

        private void drawPopRipples(Canvas canvas, float baseY, float slope) {
            stroke.setShader(null);
            for (int i = 0; i < POP_COUNT; ++i) {
                float age = popAge[i];
                if (age >= 1f) {
                    continue;
                }
                float px = cx + popX[i] * innerR * 0.82f;
                float py = baseY + (px - cx) * slope;
                float r = (1.5f + age * 6.5f) * dp;
                stroke.setStrokeWidth((1.2f - 0.8f * age) * dp);
                stroke.setColor(withAlpha(Color.WHITE, Math.round((1f - age) * 165f)));
                canvas.drawCircle(px, py, r, stroke);
            }
        }

        private void drawReadout(Canvas canvas, int textColor, int boltColor, boolean submerged) {
            float totalWidth = numberWidth + pairGap + percentWidth;
            float startX = cx - totalWidth / 2f;
            float centerShift = pluggedIn ? 3.5f * dp : 0f;
            Paint.FontMetrics fm = numPaint.getFontMetrics();
            float baseline = cy + centerShift - (fm.ascent + fm.descent) / 2f;

            numPaint.setColor(textColor);
            pctPaint.setColor(withAlpha(textColor, submerged ? 235 : 195));
            canvas.drawText(numberLabel, startX, baseline, numPaint);
            canvas.drawText("%", startX + numberWidth + pairGap, baseline - 1.2f * dp, pctPaint);

            if (pluggedIn) {
                float pulse = (charging && animated)
                        ? 0.92f + 0.14f * (0.5f + 0.5f * (float) Math.sin(phase * 3.4f))
                        : 0.90f;
                float boltScale = (charging ? 11.2f : 9.4f) * dp * pulse;
                canvas.save();
                canvas.translate(cx, cy - 21f * dp);
                canvas.scale(boltScale, boltScale);
                fill.setShader(null);
                fill.setStyle(Paint.Style.FILL);
                fill.setColor(withAlpha(boltColor, submerged ? 245 : (charging ? 240 : 185)));
                canvas.drawPath(bolt, fill);
                canvas.restore();
            }
        }
    }

    static String formatMinutes(int minutes) {
        if (minutes <= 0) {
            return "";
        }
        int hours = minutes / 60;
        int remainder = minutes % 60;
        if (hours == 0) {
            return remainder + "m";
        }
        return remainder == 0 ? hours + "h" : hours + "h " + remainder + "m";
    }

    static String statusLabel(int level, boolean pluggedIn, boolean charging, int minutes) {
        int bounded = Math.max(0, Math.min(100, level));
        boolean activeCharge = pluggedIn && charging;
        String time = formatMinutes(minutes);
        if (activeCharge) {
            return time.isEmpty() ? "Charging" : "Charging · " + time;
        }
        if (pluggedIn) {
            return bounded >= 100 ? "Fully charged" : "Plugged in";
        }
        if (!time.isEmpty()) {
            return time + " left";
        }
        return bounded <= 20 ? "Low battery" : "Mac battery";
    }

    static String accessibilityText(int level, boolean pluggedIn, boolean charging, int minutes) {
        int bounded = Math.max(0, Math.min(100, level));
        boolean activeCharge = pluggedIn && charging;
        StringBuilder out = new StringBuilder("Mac battery, ").append(bounded).append("%");
        if (activeCharge) {
            out.append(", charging");
            if (minutes > 0) {
                out.append(", about ").append(spokenDuration(minutes)).append(" until full");
            }
        } else if (pluggedIn) {
            out.append(bounded >= 100 ? ", fully charged" : ", plugged in");
        } else {
            out.append(bounded <= 20 ? ", low battery" : ", on battery");
            if (minutes > 0) {
                out.append(", about ").append(spokenDuration(minutes)).append(" left");
            }
        }
        return out.toString();
    }

    private static String spokenDuration(int minutes) {
        int hours = minutes / 60;
        int remainder = minutes % 60;
        if (hours == 0) {
            return remainder == 1 ? "1 minute" : remainder + " minutes";
        }
        String h = hours == 1 ? "1 hour" : hours + " hours";
        if (remainder == 0) {
            return h;
        }
        String m = remainder == 1 ? "1 minute" : remainder + " minutes";
        return h + " " + m;
    }

    private int px(float value) {
        return Math.round(value * dp);
    }

    private static float clamp(float value, float min, float max) {
        return Math.max(min, Math.min(max, value));
    }

    private static float frac(float value) {
        return value - (float) Math.floor(value);
    }

    private static int withAlpha(int color, int alpha) {
        int a = Math.max(0, Math.min(255, alpha));
        return (a << 24) | (color & 0x00ffffff);
    }

    private static int lerpArgb(int from, int to, float t) {
        float k = clamp(t, 0f, 1f);
        int a = Math.round(Color.alpha(from) + (Color.alpha(to) - Color.alpha(from)) * k);
        int r = Math.round(Color.red(from) + (Color.red(to) - Color.red(from)) * k);
        int g = Math.round(Color.green(from) + (Color.green(to) - Color.green(from)) * k);
        int b = Math.round(Color.blue(from) + (Color.blue(to) - Color.blue(from)) * k);
        return (a << 24) | (r << 16) | (g << 8) | b;
    }
}
