package com.wrappy.link;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.View;

/** Shows if a permission is given. Android changes it, after its row is tapped. */
final class Toggle extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final boolean on;

    Toggle(Context context, boolean on) {
        super(context);
        this.on = on;
        setContentDescription(on ? "On" : "Off");
    }

    @Override
    protected void onMeasure(int widthSpec, int heightSpec) {
        float dp = getResources().getDisplayMetrics().density;
        setMeasuredDimension(Math.round(50 * dp), Math.round(30 * dp));
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float h = getHeight();
        paint.setColor(on ? Palette.ACCENT : 0xff8890a3);
        canvas.drawRoundRect(0, 0, getWidth(), h, h / 2, h / 2, paint);
        paint.setColor(Color.WHITE);
        canvas.drawCircle(on ? getWidth() - h / 2 : h / 2, h / 2, h * 0.38f, paint);
    }
}
