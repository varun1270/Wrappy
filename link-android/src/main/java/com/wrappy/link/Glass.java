package com.wrappy.link;

import android.graphics.Bitmap;
import android.graphics.BitmapShader;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.RuntimeShader;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;
import android.os.Build;
import android.view.View;

/**
 * A pane of glass in front of the leaves: it blurs them, bends them near its edges as a lens, and its edges are lit.
 *
 * Before Android 13, it does not bend them.
 */
final class Glass extends Drawable {
    private static final String LENS = "uniform shader back;"
            + "uniform float2 size; uniform float2 origin; uniform float scale; uniform float radius;"
            + "uniform float dp; uniform float4 tint;"
            + "half4 main(float2 p) {"
            + "  float2 q = p - size * 0.5;"
            + "  float2 d = abs(q) - (size * 0.5 - radius);"
            + "  float2 m = max(d, float2(0.0));"
            + "  float far = length(m);"
            + "  float depth = far + min(max(d.x, d.y), 0.0) - radius;" // negative inside
            + "  if (depth > 0.5) return half4(0.0);"
            + "  float2 n = far > 0.01 ? m / far : (d.x > d.y ? float2(1.0, 0.0) : float2(0.0, 1.0));"
            + "  n *= float2(q.x < 0.0 ? -1.0 : 1.0, q.y < 0.0 ? -1.0 : 1.0);"
            + "  float rim = clamp(1.0 + depth / min(22.0 * dp, radius), 0.0, 1.0);"
            + "  float bend = rim * rim;"
            + "  float2 at = (p + origin - n * bend * 54.0 * dp) / scale;"
            + "  float2 split = n * bend * 7.0 * dp / scale;" // the edges separate the colors a bit
            + "  float3 c = float3(back.eval(at - split).r, back.eval(at).g, back.eval(at + split).b);"
            + "  c = mix(c, tint.rgb, tint.a * (1.0 - 0.45 * bend));"
            + "  float light = dot(n, float2(-0.6, -0.8));" // from the top left
            + "  float inner = smoothstep(-2.4 * dp, -1.6 * dp, depth);"
            + "  c += inner * (0.10 + 0.35 * abs(light)) + bend * 0.05 * max(light, 0.0);"
            + "  c = mix(clamp(c, 0.0, 1.0), float3(0.06, 0.16, 0.55), 0.13 * smoothstep(-1.1 * dp, -0.6 * dp, depth));"
            + "  float a = clamp(0.5 - depth, 0.0, 1.0);"
            + "  return half4(half3(clamp(c, 0.0, 1.0) * a), a);"
            + "}";

    private final LeavesView leaves;
    private final View view;
    private final float radius;
    private final int tint;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint over = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Matrix matrix = new Matrix();
    private final RectF rect = new RectF();
    private final int[] here = new int[2];
    private final int[] there = new int[2];
    private final float dp;
    private Bitmap bitmap;
    private BitmapShader back;
    private Object lens; // a RuntimeShader

    /** The tint is mixed with what is behind, by its alpha. */
    Glass(LeavesView leaves, View view, float radius, int tint) {
        this.leaves = leaves;
        this.view = view;
        this.radius = radius;
        this.tint = tint;
        dp = view.getResources().getDisplayMetrics().density;
        leaves.add(this);
    }

    @Override
    public void draw(Canvas canvas) {
        rect.set(getBounds());
        if (rect.isEmpty()) {
            return;
        }
        float round = Math.min(radius, Math.min(rect.width(), rect.height()) / 2);
        Bitmap blurred = leaves.getBlurred();
        if (blurred != null && bitmap != blurred) {
            bitmap = blurred;
            back = new BitmapShader(bitmap, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP);
            if (Build.VERSION.SDK_INT >= 33) {
                back.setFilterMode(BitmapShader.FILTER_MODE_LINEAR);
            }
        }
        if (back != null) {
            view.getLocationOnScreen(here); // a dialog has its own window
            leaves.getLocationOnScreen(there);
            float x = here[0] - there[0];
            float y = here[1] - there[1];
            if (Build.VERSION.SDK_INT >= 33 && canvas.isHardwareAccelerated()) {
                drawLens(canvas, x, y, round);
                return;
            }
            matrix.setScale(LeavesView.SCALE, LeavesView.SCALE);
            matrix.postTranslate(-x, -y);
            back.setLocalMatrix(matrix);
            paint.setFilterBitmap(true);
            paint.setShader(back);
            canvas.drawRoundRect(rect, round, round, paint);
        }
        over.setStyle(Paint.Style.FILL);
        over.setShader(null);
        over.setColor(back == null ? tint | 0xff000000 : tint);
        canvas.drawRoundRect(rect, round, round, over);
        over.setStyle(Paint.Style.STROKE);
        over.setStrokeWidth(1.5f * dp);
        over.setColor(Color.WHITE);
        over.setShader(new LinearGradient(0, 0, rect.width(), rect.height(), new int[]{0xf2ffffff, 0x40ffffff, 0x99ffffff},
                null, Shader.TileMode.CLAMP));
        rect.inset(0.75f * dp, 0.75f * dp);
        canvas.drawRoundRect(rect, round, round, over);
    }

    @android.annotation.TargetApi(33)
    private void drawLens(Canvas canvas, float x, float y, float round) {
        if (lens == null) {
            lens = new RuntimeShader(LENS);
        }
        RuntimeShader shader = (RuntimeShader) lens;
        shader.setInputShader("back", back);
        shader.setFloatUniform("size", rect.width(), rect.height());
        shader.setFloatUniform("origin", x, y);
        shader.setFloatUniform("scale", LeavesView.SCALE);
        shader.setFloatUniform("radius", round);
        shader.setFloatUniform("dp", dp);
        shader.setFloatUniform("tint", Color.red(tint) / 255f, Color.green(tint) / 255f, Color.blue(tint) / 255f,
                Color.alpha(tint) / 255f);
        paint.setShader(shader);
        canvas.drawRect(rect, paint);
    }

    @Override
    public void setAlpha(int alpha) {
        // not used
    }

    @Override
    public void setColorFilter(ColorFilter filter) {
        // not used
    }

    @Override
    public int getOpacity() {
        return PixelFormat.TRANSLUCENT;
    }
}
