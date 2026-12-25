package com.wrappy.link;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.os.SystemClock;
import android.view.View;

/** Where to place the QR code: a breathing window, with a light which goes over it. */
final class ScanFrame extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final RectF window = new RectF();
    private final float dp = getResources().getDisplayMetrics().density;

    ScanFrame(Context context) {
        super(context);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float t = SystemClock.uptimeMillis() / 1000f % 6283.185f;
        float half = Math.min(getWidth(), getHeight()) * 0.37f + (float) Math.sin(t * 2.2) * 5 * dp;
        float x = getWidth() / 2f;
        float y = getHeight() * 0.42f;
        float radius = 36 * dp;
        window.set(x - half, y - half, x + half, y + half);

        path.rewind();
        path.setFillType(Path.FillType.EVEN_ODD);
        path.addRect(0, 0, getWidth(), getHeight(), Path.Direction.CW);
        path.addRoundRect(window, radius, radius, Path.Direction.CW);
        paint.setShader(null);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0xb8000000);
        canvas.drawPath(path, paint);

        path.rewind();
        path.addRoundRect(window, radius, radius, Path.Direction.CW);
        canvas.save();
        canvas.clipPath(path);
        float light = y + (float) Math.sin(t * 1.7) * half * 0.86f;
        int color = 0xff5c94ff & 0xffffff;
        paint.setShader(new LinearGradient(0, light - 46 * dp, 0, light + 46 * dp,
                new int[]{color, color | 0x77000000, color}, null, Shader.TileMode.CLAMP));
        canvas.drawRect(window.left, light - 46 * dp, window.right, light + 46 * dp, paint);
        paint.setShader(null);
        canvas.restore();

        // the four corners
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeWidth(6 * dp);
        paint.setColor(Color.WHITE);
        float arm = 30 * dp;
        for (int corner = 0; corner < 4; ++corner) {
            canvas.save();
            canvas.rotate(90 * corner, x, y);
            path.rewind();
            path.moveTo(window.left, window.top + radius + arm);
            path.lineTo(window.left, window.top + radius);
            path.arcTo(window.left, window.top, window.left + 2 * radius, window.top + 2 * radius, 180, 90, false);
            path.lineTo(window.left + radius + arm, window.top);
            canvas.drawPath(path, paint);
            canvas.restore();
        }
        postInvalidateOnAnimation();
    }
}
