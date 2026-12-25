package com.wrappy.link;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.Shader;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.SystemClock;
import android.view.HapticFeedbackConstants;
import android.view.View;

import java.io.IOException;
import java.io.InputStream;
import java.lang.ref.WeakReference;
import java.util.ArrayList;
import java.util.List;

/**
 * The porcelain and the glass leaves of the logo, behind everything. The leaves (see art/leaves.py) open when the Mac
 * is connected, bend a bit all the time, and lean with the phone and with the finger.
 *
 * It also keeps a small blurred copy, that the panes in front of it bend (see Glass).
 */
final class LeavesView extends View implements SensorEventListener {
    static final int SCALE = 20;
    static final int IDLE = 0;
    static final int SEARCHING = 1;
    static final int CONNECTED = 2;
    static final int RINGING = 3;

    private static final int COUNT = 3;
    private static final float[] OPENED = {-33, -9, 15};
    private static final float[] FOLDED = {-17, -11, -5};
    // on a wide screen they lie down, as waves below the logo, and their pale tips are behind the panel
    private static final float[] WIDE_OPENED = {2.5f, 14, 26};
    private static final float[] WIDE_FOLDED = {9, 14, 19};
    // as in art/leaves.py
    private static final float PICTURE = 1260;
    private static final float UNIT = 980;
    private static final float TIP_X = 126;
    private static final float TIP_Y = 1134;
    private static final int CELLS = 16; // of the mesh which bends them

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final Paint light = new Paint();
    private final float[] mesh = new float[(CELLS + 1) * (CELLS + 1) * 2];
    private final float[] glow = new float[(CELLS + 1) * (CELLS + 1)]; // the light of the finger
    private boolean lit;
    private final int[] sweep = new int[(CELLS + 1) * (CELLS + 1)]; // the light passing over a leaf
    private final Bitmap mask; // white, as a leaf
    private final Bitmap[] pictures = new Bitmap[COUNT];
    private final Bitmap[] thumbnails = new Bitmap[COUNT];
    private final List<WeakReference<Glass>> glasses = new ArrayList<>();
    private final boolean animated = ValueAnimator.areAnimatorsEnabled();
    private final SensorManager sensors = getContext().getSystemService(SensorManager.class);
    private final float dp = getResources().getDisplayMetrics().density;
    private Shader porcelain;
    private Bitmap blurred; // cycles across a 3-slot pool so the render thread never sees a bitmap mutated mid-draw
    private final Bitmap[] blurredPool = new Bitmap[3];
    private int blurredSlot;
    private Bitmap draft;
    private Canvas small; // on the draft
    private int[] pixels;
    private int[] other;
    private int state = -1;
    private long last;
    private float since; // the last change of state, in seconds
    private int scrolled;
    private float raised; // from 0 to 1
    private boolean moved = true; // the page, since the blurred copy
    private int frame;

    // springs: each leaf has its own, so that they follow each other
    private final boolean wide;
    private final float[] opened;
    private final float[] folded;
    private final float[] angle;
    private final float[] speed = new float[COUNT];
    private float leanX;
    private float leanY;
    private float speedX;
    private float speedY;
    private float goalX;
    private float goalY;
    private float finger;
    private boolean touched;
    private float fingerX;
    private float fingerY;
    private float touchX; // where the light is, it follows the finger
    private float touchY;
    private float press; // from 0 to 1
    private float ripple = 9; // since the last tap, in seconds
    private float level = 0.5f; // the volume opens them more
    private float audioTarget; // live Mac audio amplitude (0..1)
    private float audioSmooth;
    private float macHeat; // Mac CPU/thermal intensity (0..1)
    private float heatSmooth;
    // Added up at each frame: the time multiplied by a speed which changes would make the leaves jump.
    private float wavePhase;
    private float turnPhase;
    private float restX = Float.NaN; // how the phone is held
    private float restY;

    LeavesView(Context context, boolean wide) {
        super(context);
        this.wide = wide;
        opened = wide ? WIDE_OPENED : OPENED;
        folded = wide ? WIDE_FOLDED : FOLDED;
        angle = folded.clone();
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        for (int i = 0; i < COUNT; ++i) {
            pictures[i] = load(context, "leaf_" + i);
            pictures[i].setHasMipMap(true);
            thumbnails[i] = Bitmap.createScaledBitmap(pictures[i], 75, 75, true);
        }
        mask = load(context, "mask");
    }

    static Bitmap load(Context context, String name) {
        try (InputStream in = context.getAssets().open("leaves/" + name + ".webp")) {
            return BitmapFactory.decodeStream(in);
        } catch (IOException e) {
            throw new IllegalStateException(e); // it is in the APK
        }
    }

    void add(Glass glass) {
        glasses.add(new WeakReference<>(glass));
    }

    void setState(int state) {
        if (state == CONNECTED && this.state != CONNECTED && this.state != -1) {
            performHapticFeedback(HapticFeedbackConstants.CONTEXT_CLICK);
        }
        if (state != this.state) {
            this.state = state;
            since = 0;
        }
        invalidate();
    }

    /** The glass is lit and pushed there, in the coordinates of this view. The drag opens or closes the leaves. */
    void touch(float x, float y, float drag) {
        if (!touched) {
            touchX = x;
            touchY = y;
            touched = true;
        }
        fingerX = x;
        fingerY = y;
        finger = clamp(drag);
    }

    void release() {
        touched = false;
        finger = 0;
    }

    void setLevel(float level) {
        this.level = level;
        invalidate();
    }

    /** Subtle live reaction to Mac output audio level and CPU/thermal load. */
    void setMacPulse(float audio, float heat) {
        float cleanAudio = audio > 0.06f ? Math.min(1f, audio) : 0f;
        float cleanHeat = heat >= 0.45f ? Math.min(1f, heat) : 0f;
        if (Math.abs(cleanAudio - this.audioTarget) < 0.01f && Math.abs(cleanHeat - this.macHeat) < 0.01f) {
            return;
        }
        this.audioTarget = cleanAudio;
        this.macHeat = cleanHeat;
    }

    /** Where a wave is after dt seconds. Its speed may change at any time, it goes on from where it was. */
    static float advance(float phase, float speed, float dt) {
        return (phase + speed * dt) % 6283.185f;
    }

    void bounce() {
        ripple = 0;
        for (int i = 0; i < COUNT; ++i) {
            speed[i] += (i - 1) * 60 + 14;
        }
    }

    /** The leaves move with the page, so that its texts are never over them. */
    void setScrolled(int scrolled) {
        setPagePosition(scrolled, raised);
    }

    /** Settings raises the leaves behind its glass panes. */
    void setPagePosition(int scrolled, float raised) {
        if (scrolled == this.scrolled && raised == this.raised) {
            return;
        }
        moved = true;
        this.scrolled = scrolled;
        this.raised = raised;
        invalidate();
    }

    /** The panes are not where they were: they are in front of something else. */
    void refreshGlass() {
        for (int i = glasses.size() - 1; i >= 0; --i) {
            Glass glass = glasses.get(i).get();
            if (glass == null) {
                glasses.remove(i);
            } else {
                glass.invalidateSelf();
            }
        }
    }

    Bitmap getBlurred() {
        return blurred;
    }

    float leanX() {
        return leanX;
    }

    float leanY() {
        return leanY;
    }

    void resume() {
        restX = Float.NaN;
        Sensor sensor = sensors.getDefaultSensor(Sensor.TYPE_GRAVITY);
        if (animated && sensor != null) {
            sensors.registerListener(this, sensor, SensorManager.SENSOR_DELAY_GAME);
        }
    }

    void pause() {
        sensors.unregisterListener(this);
    }

    @Override
    public void onSensorChanged(SensorEvent event) {
        float x = event.values[0] / 9.81f;
        float y = event.values[1] / 9.81f;
        if (Float.isNaN(restX)) {
            restX = x;
            restY = y;
        }
        restX += (x - restX) * 0.008f; // however it is held, it comes back to the middle
        restY += (y - restY) * 0.008f;
        goalX = clamp((restX - x) * 2.6f);
        goalY = clamp((y - restY) * 2.6f);
    }

    @Override
    public void onAccuracyChanged(Sensor sensor, int accuracy) {
        // not used
    }

    private static float clamp(float value) {
        return Math.max(-1, Math.min(1, value));
    }

    private static float sin(double value) {
        return (float) Math.sin(value);
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        moved = true;
        porcelain = new LinearGradient(0, 0, 0, Math.max(1, h), 0xfffdfdff, 0xffdfe5f5, Shader.TileMode.CLAMP);
        light.setShader(new RadialGradient(0, 0, 1, new int[]{0x6689b4ff, 0x2e9fc2ff, 0x00b9d2ff},
                new float[]{0, 0.5f, 1}, Shader.TileMode.CLAMP));
        int width = w / SCALE + 2;
        int height = h / SCALE + 2;
        draft = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        for (int i = 0; i < blurredPool.length; ++i) {
            blurredPool[i] = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        }
        blurred = null;
        small = new Canvas(draft);
        pixels = new int[width * height];
        other = new int[width * height];
    }

    private void step(float t, float elapsed) {
        since += elapsed;
        ripple += elapsed;
        press += ((touched ? 1 : 0) - press) * Math.min(1, elapsed * (touched ? 9 : 4));
        audioSmooth += (audioTarget - audioSmooth) * Math.min(1, elapsed * (audioTarget > audioSmooth ? 12 : 4.5f));
        audioTarget *= (float) Math.exp(-elapsed * 2.2f);
        heatSmooth += (macHeat - heatSmooth) * Math.min(1, elapsed * 1.8f);
        if (animated) {
            wavePhase = advance(wavePhase, 1.15f + 0.65f * audioSmooth + 0.45f * heatSmooth, elapsed);
            turnPhase = advance(turnPhase, 0.75f + 0.35f * audioSmooth, elapsed);
        }
        touchX += (fingerX - touchX) * Math.min(1, elapsed * 14);
        touchY += (fingerY - touchY) * Math.min(1, elapsed * 14);
        boolean open = state == CONNECTED || state == RINGING;
        for (int i = 0; i < COUNT; ++i) {
            float amount;
            if (open) {
                // one after the other, the front one first, then they breathe (+ live audio sway!)
                float audioSway = audioSmooth * (0.14f + 0.06f * sin(t * 4.2f - 0.7f * i));
                float heatBreath = heatSmooth * 0.035f * sin(t * 2.4f + 0.9f * i);
                amount = since < 0.24f * (COUNT - 1 - i) ? 0
                        : 0.72f + 0.42f * level + 0.1f * sin(t * 0.8f - 0.5f * i) + audioSway + heatBreath;
            } else {
                amount = state == SEARCHING ? 0.34f + 0.34f * sin(t * 1.25f + 0.5f * i) : 0.1f + 0.1f * sin(t * 0.8f);
            }
            float goal = folded[i] + (opened[i] - folded[i]) * amount;
            goal += (i - 1) * 5 * Math.abs(finger) + finger * (5 + 3 * i);
            if (!animated) {
                angle[i] = folded[i] + (opened[i] - folded[i]) * (open ? 1 : 0);
                continue;
            }
            for (int n = 0; n < 4; ++n) {
                float dt = elapsed / 4;
                speed[i] += ((goal - angle[i]) * 30 - speed[i] * 5.6f) * dt;
                angle[i] += speed[i] * dt;
            }
        }
        for (int n = 0; n < 4; ++n) {
            float dt = elapsed / 4;
            speedX += ((goalX - leanX) * 60 - speedX * 10) * dt;
            speedY += ((goalY - leanY) * 60 - speedY * 10) * dt;
            leanX += speedX * dt;
            leanY += speedY * dt;
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        long now = SystemClock.uptimeMillis();
        float elapsed = last == 0 ? 0 : Math.min(0.033f, (now - last) / 1000f);
        last = now;
        float t = animated ? now / 1000f % 6283.185f : 0;
        step(t, elapsed);

        drawLeaves(canvas, pictures, t);
        // What is behind the glass is 1/20th-res blurred: ~10 Hz is indistinguishable from 20 Hz and halves Glass redraws.
        if (++frame % 6 == 0 || moved || lit || !animated) {
            moved = false;
            drawBlurred(t);
        }
        if (!animated || scrolled > getHeight()) {
            return; // nothing moves, until it is scrolled back
        }
        postInvalidateOnAnimation();
    }

    private void drawBlurred(float t) {
        Canvas canvas = small;
        canvas.save();
        canvas.scale(1f / SCALE, 1f / SCALE);
        drawLeaves(canvas, thumbnails, t);
        canvas.restore();
        blur();
        refreshGlass();
    }

    private void drawLeaves(Canvas canvas, Bitmap[] bitmaps, float t) {
        paint.setShader(porcelain);
        canvas.drawRect(0, 0, getWidth() + SCALE * 2, getHeight() + SCALE * 2, paint);
        paint.setShader(null);
        // they go from the bottom left corner to beyond the others
        float w = getWidth();
        float h = getHeight();
        float size = Math.max(w * 1.24f, h * 0.62f);
        float x = -0.02f * w;
        float y = 1.03f * h - scrolled;
        if (wide) {
            // they are attached below the screen, so they have further to go when it is scrolled
            float unit = Math.max(w, h * 1.9f);
            size = unit * 0.8f;
            x = -0.045f * unit;
            y = h + 0.396f * unit - scrolled * (1 + 0.5f * unit / h);
        }
        size *= 1 + 0.5f * raised;

        canvas.save();
        canvas.translate(w * 0.62f + leanX * size * 0.05f, h * 0.36f - scrolled);
        canvas.scale(w * 0.95f, h * 0.42f);
        canvas.drawCircle(0, 0, 1, light);
        canvas.restore();

        float shake = state == RINGING && sin(t * 5) > -0.2f ? sin(t * 44) * 1.1f : 0;
        for (int i = 0; i < COUNT; ++i) {
            float depth = 0.008f + 0.012f * i; // the nearer, the more it moves
            float atX = x + leanX * size * depth;
            float atY = y + leanY * size * depth;
            float turned = angle[i] + shake + leanX * (1 + i);
            boolean near = bitmaps == pictures;
            bend(i);
            if (near) {
                push(i, atX, atY, turned, size / UNIT);
            }
            canvas.save();
            canvas.translate(atX, atY);
            canvas.rotate(turned);
            canvas.scale(size / UNIT, size / UNIT);
            canvas.drawBitmapMesh(bitmaps[i], CELLS, CELLS, mesh, 0, null, 0, paint);
            if (near && shine(i, t)) {
                canvas.drawBitmapMesh(mask, CELLS, CELLS, mesh, 0, sweep, 0, paint);
            }
            canvas.restore();
        }
    }

    /** The finger pushes the glass away, a tap makes a wave, and both light it. */
    private void push(int leaf, float x, float y, float degrees, float scale) {
        boolean wave = ripple < 1.4f;
        lit = press > 0.01f || wave;
        if (!lit) {
            return;
        }
        double radians = Math.toRadians(degrees);
        float cos = (float) Math.cos(radians) * scale;
        float sin = (float) Math.sin(radians) * scale;
        float wide = 150 * dp;
        for (int k = 0; k < glow.length; ++k) {
            float mx = mesh[2 * k];
            float my = mesh[2 * k + 1];
            float dx = x + mx * cos - my * sin - touchX;
            float dy = y + mx * sin + my * cos - touchY;
            float far = (float) Math.hypot(dx, dy) + 1;
            float moved = press * 0.30f * far * (float) Math.exp(-far * far / (wide * wide * 0.5f));
            float light = press * 0.62f * (float) Math.exp(-far * far / (wide * wide * 0.28f));
            if (wave) {
                float d = (far - ripple * 520 * dp) / (95 * dp);
                float ring = (float) Math.exp(-d * d) * (1 - ripple / 1.4f);
                moved += ring * 12 * dp * Math.min(1, far / (90 * dp));
                light += ring * 0.55f;
            }
            glow[k] = light;
            dx *= moved / far;
            dy *= moved / far;
            // back to the coordinates of the leaf
            mesh[2 * k] += (dx * cos + dy * sin) / (scale * scale);
            mesh[2 * k + 1] += (dy * cos - dx * sin) / (scale * scale);
        }
    }

    /** As a petal: waves go up from the tip, where it is attached, and it turns a bit around its length. */
    private void bend(int leaf) {
        int k = 0;
        for (int row = 0; row <= CELLS; ++row) {
            for (int column = 0; column <= CELLS; ++column) {
                float x = (PICTURE * column / CELLS - TIP_X) / UNIT;
                float y = (PICTURE * row / CELLS - TIP_Y) / UNIT;
                float along = (x - y) * 0.7071f;
                float across = (x + y) * 0.7071f;
                float far = Math.max(0, along);
                float wave = sin(wavePhase + 0.9f * leaf - 3.1f * far);
                float turn = sin(turnPhase + 1.1f * leaf - 1.6f * far);
                float ampBoost = 1f + audioSmooth * 0.55f + heatSmooth * 0.25f;
                across = across * (1 - far * (0.075f + 0.075f * turn))
                        + far * far * (0.060f * ampBoost * wave - 0.0016f * speed[leaf]) // late when it opens
                        + across * across * far * 0.10f * ampBoost * wave; // its sides rise and fall
                along += far * across * 0.07f * turn + far * far * 0.018f * wave;
                mesh[k++] = (along + across) * 0.7071f * UNIT;
                mesh[k++] = (across - along) * 0.7071f * UNIT;
            }
        }
    }

    /** A soft light goes over the leaves when they open, then from time to time. */
    private boolean shine(int leaf, float t) {
        if (!animated) {
            return false;
        }
        boolean first = state == CONNECTED && since < 3.5f;
        float at = (first ? (since - 0.5f) / 1.5f : t % 7 / 2.4f) - 0.12f * leaf;
        boolean passing = at > -0.2f && at < 1.4f;
        if (!passing && !lit) {
            return false;
        }
        int k = 0;
        for (int row = 0; row <= CELLS; ++row) {
            for (int column = 0; column <= CELLS; ++column) {
                float x = (PICTURE * column / CELLS - TIP_X) / UNIT;
                float y = (PICTURE * row / CELLS - TIP_Y) / UNIT;
                float d = ((x - y) / 2 + 0.22f * (x + y) - at * 1.1f) / 0.15f;
                float light = passing ? (first ? 0.5f : 0.3f) * (float) Math.exp(-d * d) : 0;
                if (lit) {
                    light += glow[k] * (0.75f + 0.12f * leaf);
                }
                sweep[k++] = Math.round(255 * Math.min(0.8f, light)) << 24 | 0xffffff;
            }
        }
        return true;
    }

    private void blur() {
        int w = draft.getWidth();
        int h = draft.getHeight();
        draft.getPixels(pixels, 0, w, 0, 0, w, h);
        for (int pass = 0; pass < 2; ++pass) {
            box(pixels, other, w, h, 1, w);
            box(other, pixels, h, w, w, 1);
        }
        Bitmap next = blurredPool[blurredSlot];
        if (next == null || next.getWidth() != w || next.getHeight() != h) {
            next = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
            blurredPool[blurredSlot] = next;
        }
        next.setPixels(pixels, 0, w, 0, 0, w, h);
        blurred = next;
        blurredSlot = (blurredSlot + 1) % blurredPool.length;
    }

    // the average of 3 pixels in one direction
    private static void box(int[] from, int[] to, int length, int lines, int step, int next) {
        for (int line = 0; line < lines; ++line) {
            int start = line * next;
            for (int i = 0; i < length; ++i) {
                int a = from[start + Math.max(0, i - 1) * step];
                int b = from[start + i * step];
                int c = from[start + Math.min(length - 1, i + 1) * step];
                int rb = ((a & 0xff00ff) + (b & 0xff00ff) + (c & 0xff00ff));
                int red = (rb >>> 16) / 3;
                int blue = (rb & 0xffff) / 3;
                int green = ((a >> 8 & 0xff) + (b >> 8 & 0xff) + (c >> 8 & 0xff)) / 3;
                to[start + i * step] = 0xff000000 | red << 16 | green << 8 | blue;
            }
        }
    }
}
