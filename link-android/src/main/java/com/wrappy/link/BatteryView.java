package com.wrappy.link;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Typeface;
import android.view.View;
import android.view.animation.DecelerateInterpolator;

/** The battery of the Mac, in a bubble of glass. */
final class BatteryView extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path bolt = new Path();
    private final float dp = getResources().getDisplayMetrics().density;
    private int level = -1;
    private boolean charging;
    private float shown;
    private ValueAnimator filling;

    BatteryView(Context context, LeavesView leaves) {
        super(context);
        setBackground(new Glass(leaves, this, 200 * dp, 0xa3eff6ff));
        paint.setTextAlign(Paint.Align.CENTER);
        bolt.moveTo(0.12f, -0.55f);
        bolt.lineTo(-0.34f, 0.10f);
        bolt.lineTo(-0.02f, 0.10f);
        bolt.lineTo(-0.12f, 0.55f);
        bolt.lineTo(0.34f, -0.10f);
        bolt.lineTo(0.02f, -0.10f);
        bolt.close();
    }

    void set(int level, boolean charging) {
        if (level == this.level && charging == this.charging) {
            return;
        }
        this.level = level;
        this.charging = charging;
        setContentDescription("Battery of the Mac: " + level + "%" + (charging ? ", charging" : ""));
        if (filling != null) {
            filling.cancel();
        }
        filling = ValueAnimator.ofFloat(shown, level);
        filling.setDuration(1100);
        filling.setInterpolator(new DecelerateInterpolator(2));
        filling.addUpdateListener(animator -> {
            shown = (float) animator.getAnimatedValue();
            invalidate();
        });
        filling.start();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float x = getWidth() / 2f;
        float y = getHeight() / 2f;
        float radius = x - 9 * dp;
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeWidth(5.5f * dp);
        paint.setColor(0x24174ae0);
        canvas.drawCircle(x, y, radius, paint);
        int color = level > 20 || charging ? Palette.ACCENT : 0xffc22f2f;
        paint.setColor(color);
        canvas.drawArc(x - radius, y - radius, x + radius, y + radius, -90, 3.6f * shown, false, paint);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Palette.INK);
        paint.setTextSize(19 * getResources().getDisplayMetrics().scaledDensity);
        paint.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        canvas.drawText(Math.round(shown) + "%", x, y + (charging ? 4 : 7) * dp, paint);
        if (charging) {
            canvas.save();
            canvas.translate(x, y + 18 * dp);
            canvas.scale(10 * dp, 10 * dp);
            paint.setColor(color);
            canvas.drawPath(bolt, paint);
            canvas.restore();
        }
    }
}
