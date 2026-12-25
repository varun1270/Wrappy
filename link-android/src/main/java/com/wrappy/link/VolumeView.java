package com.wrappy.link;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityNodeInfo;

/** The volume of the Mac: drag it, or tap the speaker to mute it. */
final class VolumeView extends View {
    interface Listener {
        void onVolume(float volume, boolean last);

        void onMute(boolean muted);
    }

    private final Listener listener;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path clip = new Path();
    private final float dp = getResources().getDisplayMetrics().density;
    private final Drawable speaker = getContext().getDrawable(R.drawable.ic_sound).mutate();
    private final Drawable silent = getContext().getDrawable(R.drawable.ic_mute).mutate();
    private float volume;
    private float shown;
    private boolean muted;
    private boolean dragging;
    private float touchX;
    private float touchVolume;
    private long touched; // when it was last changed here

    VolumeView(Context context, LeavesView leaves, Listener listener) {
        super(context);
        this.listener = listener;
        setBackground(new Glass(leaves, this, 200 * dp, 0xa3eff6ff));
        setContentDescription("Volume of the Mac");
        setFocusable(true);
    }

    /** What the Mac says, unless it is being changed here. */
    void set(float volume, boolean muted) {
        if (!dragging && SystemClock.uptimeMillis() - touched > 700) {
            this.volume = volume;
            this.muted = muted;
            invalidate();
        }
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        float space = 5 * dp;
        clip.rewind();
        clip.addRoundRect(space, space, w - space, h - space, h, h, Path.Direction.CW);
        paint.setShader(new LinearGradient(0, 0, 0, h, 0xff3a70f8, Palette.ACCENT, Shader.TileMode.CLAMP));
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        float moved = event.getX() - touchX;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                touchX = event.getX();
                touchVolume = volume;
                animate().scaleX(1.02f).scaleY(1.06f).setDuration(140).start();
                return true;
            case MotionEvent.ACTION_MOVE:
                if (!dragging && Math.abs(moved) > 6 * dp) {
                    dragging = true;
                    touchX = event.getX();
                    moved = 0;
                    getParent().requestDisallowInterceptTouchEvent(true);
                }
                if (dragging) {
                    change(touchVolume + moved / (getWidth() - getHeight()), false);
                }
                return true;
            case MotionEvent.ACTION_UP:
                if (dragging) {
                    change(volume, true);
                } else if (event.getX() < getHeight()) {
                    performClick();
                } else {
                    change((event.getX() - getHeight() / 2f) / (getWidth() - getHeight()), true);
                }
                release();
                return true;
            case MotionEvent.ACTION_CANCEL:
                release();
                return true;
            default:
                return true;
        }
    }

    private void release() {
        dragging = false;
        animate().scaleX(1).scaleY(1).setDuration(260).start();
    }

    private void change(float value, boolean last) {
        value = Math.max(0, Math.min(1, value));
        if ((value == 0 || value == 1) && value != volume) {
            performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
        }
        volume = value;
        muted = false;
        touched = SystemClock.uptimeMillis();
        listener.onVolume(volume, last);
        invalidate();
    }

    @Override
    public boolean performClick() {
        super.performClick();
        muted = !muted;
        touched = SystemClock.uptimeMillis();
        performHapticFeedback(HapticFeedbackConstants.CONTEXT_CLICK);
        listener.onMute(muted);
        invalidate();
        return true;
    }

    @Override
    public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(info);
        info.setClassName("android.widget.SeekBar");
        info.setRangeInfo(AccessibilityNodeInfo.RangeInfo.obtain(AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_PERCENT,
                0, 100, Math.round(volume * 100)));
        info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD);
        info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD);
    }

    @Override
    public boolean performAccessibilityAction(int action, Bundle arguments) {
        if (action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD || action == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD) {
            change(volume + (action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD ? 0.1f : -0.1f), true);
            return true;
        }
        return super.performAccessibilityAction(action, arguments);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float h = getHeight();
        float goal = muted ? 0 : volume;
        shown += (goal - shown) * (dragging ? 0.6f : 0.2f);
        if (Math.abs(goal - shown) > 0.002f) {
            postInvalidateOnAnimation();
        } else {
            shown = goal;
        }
        float end = h + (getWidth() - h) * shown;
        canvas.save();
        canvas.clipPath(clip);
        float space = 5 * dp;
        canvas.drawRoundRect(space, space, end - space, h - space, h, h, paint);
        canvas.restore();
        Drawable icon = goal == 0 ? silent : speaker;
        int size = Math.round(24 * dp);
        int at = Math.round((h - size) / 2);
        icon.setBounds(at, at, at + size, at + size);
        icon.setTint(0xffffffff);
        icon.draw(canvas);

        String text = muted ? "Muted" : Math.round(volume * 100) + "%";
        TEXT.setTextSize(15 * getResources().getDisplayMetrics().scaledDensity);
        float width = TEXT.measureText(text);
        float x = getWidth() - width - 22 * dp;
        // white where the blue is behind it
        TEXT.setColor(Palette.INK);
        canvas.drawText(text, x, h / 2 + 5.5f * dp, TEXT);
        canvas.save();
        canvas.clipRect(0, 0, end - space, h);
        TEXT.setColor(0xffffffff);
        canvas.drawText(text, x, h / 2 + 5.5f * dp, TEXT);
        canvas.restore();
    }

    private static final Paint TEXT = new Paint(Paint.ANTI_ALIAS_FLAG);

    static {
        TEXT.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
    }
}
