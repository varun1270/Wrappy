package com.wrappy.link;

import android.animation.ValueAnimator;
import android.annotation.TargetApi;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapShader;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RuntimeShader;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.os.Build;
import android.os.SystemClock;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;

/**
 * The paired Mac's battery as a photorealistic, multi-sliceable blob of liquid water.
 *
 * Uses a 6-blob + 6-satellite AGSL smooth-minimum (smin) metaball shader with a 3D spherical-cap
 * normal field, Cauchy RGB backdrop refraction, Schlick Fresnel reflections, glossy wet speculars,
 * and focused table caustics. Physics is 4x sub-stepped with smooth radius springs and zero-pop
 * coalescence. Slices react dynamically to swipe speed, angle, off-center position, and multi-cut
 * combos (1 -> 2 -> 3 -> ... -> 6 droplets, including continuous zig-zag slashes across multiple
 * drops), then cascade smoothly back together into a single rippling drop. No popup, no vibration.
 */
final class BatteryView extends View {
    private static final float REST_RADIUS_DP = 50f;
    private static final int MAX_BLOBS = 6;
    private static final int MAX_SATS = 6;
    private static final int MAX_SLASHES = 4;
    private static final int WAVE_SAMPLES = 40;
    private static final int PEARL_COUNT = 16;

    // Cohesive water palette: sapphire (on battery), emerald-aqua (charging/AC), coral-ruby (low).
    private static final int SAPPHIRE_ACCENT = 0xff1c57f2;
    private static final int EMERALD_ACCENT = 0xff08a38b;
    private static final int RUBY_ACCENT = 0xffd42848;

    private static final String WATER_BLOB_SHADER = ""
            + "uniform shader back;"
            + "uniform float2 origin;"
            + "uniform float scale;"
            + "uniform float dp;"
            + "uniform float time;"
            + "uniform float drop3; uniform float drop2;"
            + "uniform float pulsePhase; uniform float shimmerPhase;"
            + "uniform float fill;"
            + "uniform float slope;"
            + "uniform float amp;"
            + "uniform float phase1;"
            + "uniform float phase2;"
            + "uniform float freq1;"
            + "uniform float freq2;"
            + "uniform float refR;"
            + "uniform float4 b0; uniform float4 b1; uniform float4 b2;"
            + "uniform float4 b3; uniform float4 b4; uniform float4 b5;"
            + "uniform float2 st0; uniform float2 st1; uniform float2 st2;"
            + "uniform float2 st3; uniform float2 st4; uniform float2 st5;"
            + "uniform float4 s0; uniform float4 s1; uniform float4 s2;"
            + "uniform float4 s3; uniform float4 s4; uniform float4 s5;"
            + "uniform float sminK;"
            + "uniform float satK;"
            + "uniform float2 lean;"
            + "uniform float2 ripOrigin;"
            + "uniform float ripAmp;"
            + "uniform float ripAge;"
            + "uniform float2 ripOrigin2;"
            + "uniform float ripAmp2;"
            + "uniform float ripAge2;"
            + "uniform float emerald;"
            + "uniform float ruby;"
            + "uniform float chargeFlow;"
            + "uniform float fullGlow;"
            + "uniform float audio;"
            + "uniform float heat;"
            + "uniform float transfer;"
            + "uniform float cometAng;"
            + "uniform float sheen;"
            + "uniform float2 primaryCenter;"
            + "uniform float splitActive;"
            + "float smin(float a, float b, float k) {"
            + "  if (k <= 0.001) return min(a, b);"
            + "  float h = max(k - abs(a - b), 0.0) / k;"
            + "  return min(a, b) - h * h * k * 0.25;"
            + "}"
            + "float blobSDF(float2 p, float4 b, float2 st, float t, float energy) {"
            + "  if (b.z <= 0.5) return 10000.0;"
            + "  float2 q = p - b.xy;"
            + "  float len = length(q);"
            + "  float invLen = 1.0 / max(len, 0.001);"
            + "  float c = len > 0.001 ? q.x * invLen : 1.0;"
            + "  float s = len > 0.001 ? q.y * invLen : 0.0;"
            + "  float c2 = c * c - s * s; float s2 = 2.0 * c * s;"
            + "  float c3 = c * (c * c - 3.0 * s * s); float s3 = s * (3.0 * c * c - s * s);"
            + "  float rf = clamp(sqrt(refR / max(b.z, 8.0 * dp)), 0.85, 2.0);"
            + "  float p3 = rf * (drop3 + (t - time) * 0.9);"
            + "  float p2 = rf * (drop2 + (t - time) * 0.7);"
            + "  float h = (0.011 + 0.007 * energy + 0.008 * audio + 0.006 * heat) * (s3 * cos(p3) + c3 * sin(p3))"
            + "          + (0.008 + 0.005 * energy + 0.006 * audio) * (c2 * cos(p2) + s2 * sin(p2));"
            + "  float wob = b.w;"
            + "  if (wob > 0.003) {"
            + "    float pw1 = t * rf * 13.5;"
            + "    float pw2 = t * rf * 17.5;"
            + "    h += wob * (0.072 * (c2 * cos(pw1) + s2 * sin(pw1)) + 0.030 * (s3 * cos(pw2) + c3 * sin(pw2)));"
            + "  }"
            + "  float stretch = 0.0;"
            + "  float stLen = length(st);"
            + "  if (stLen > 0.001) {"
            + "    float dSt = c * st.x + s * st.y;"
            + "    float elong = dSt / stLen;"
            + "    stretch = (elong * elong - 0.5) * min(stLen, 1.15) * 0.28 + dSt * 0.08;"
            + "  }"
            + "  return len - b.z * (1.0 + h + stretch);"
            + "}"
            + "float sceneSDF(float2 p, float t, float energy) {"
            + "  float d = blobSDF(p, b0, st0, t, energy);"
            + "  if (splitActive > 0.5) {"
            + "    if (b1.z > 0.5) d = smin(d, blobSDF(p, b1, st1, t + 1.3, energy), sminK);"
            + "    if (b2.z > 0.5) d = smin(d, blobSDF(p, b2, st2, t + 2.7, energy), sminK);"
            + "    if (b3.z > 0.5) d = smin(d, blobSDF(p, b3, st3, t + 4.1, energy), sminK);"
            + "    if (b4.z > 0.5) d = smin(d, blobSDF(p, b4, st4, t + 5.2, energy), sminK);"
            + "    if (b5.z > 0.5) d = smin(d, blobSDF(p, b5, st5, t + 0.6, energy), sminK);"
            + "    if (s0.z > 0.4) d = smin(d, length(p - s0.xy) - s0.z, satK);"
            + "    if (s1.z > 0.4) d = smin(d, length(p - s1.xy) - s1.z, satK);"
            + "    if (s2.z > 0.4) d = smin(d, length(p - s2.xy) - s2.z, satK);"
            + "    if (s3.z > 0.4) d = smin(d, length(p - s3.xy) - s3.z, satK);"
            + "    if (s4.z > 0.4) d = smin(d, length(p - s4.xy) - s4.z, satK);"
            + "    if (s5.z > 0.4) d = smin(d, length(p - s5.xy) - s5.z, satK);"
            + "  }"
            + "  return d;"
            + "}"
            + "float domeHeight(float d, float2 p, float thick) {"
            + "  float u = clamp(-d / thick, 0.0, 1.0);"
            + "  float inv = 1.0 - u;"
            + "  float h = sqrt(max(0.0001, 1.0 - inv * inv));"
            + "  if (ripAmp > 0.002) {"
            + "    float rl = length(p - ripOrigin);"
            + "    h += sin(rl * 0.30 / dp - ripAge * 13.5) * exp(-rl / (48.0 * dp)) * ripAmp * smoothstep(0.0, 0.25, u);"
            + "  }"
            + "  if (ripAmp2 > 0.002) {"
            + "    float rl2 = length(p - ripOrigin2);"
            + "    h += sin(rl2 * 0.34 / dp - ripAge2 * 14.5) * exp(-rl2 / (44.0 * dp)) * ripAmp2 * smoothstep(0.0, 0.25, u);"
            + "  }"
            + "  return h;"
            + "}"
            + "half4 main(float2 p) {"
            + "  float dNear = 10000.0;"
            + "  float2 cXY = primaryCenter; float cR = refR;"
            + "  if (b0.z > 0.5) { dNear = length(p - b0.xy) - b0.z; cXY = b0.xy; cR = b0.z; }"
            + "  if (splitActive > 0.5) {"
            + "    if (b1.z > 0.5) { float k = length(p - b1.xy) - b1.z; if (k < dNear) { dNear = k; cXY = b1.xy; cR = b1.z; } }"
            + "    if (b2.z > 0.5) { float k = length(p - b2.xy) - b2.z; if (k < dNear) { dNear = k; cXY = b2.xy; cR = b2.z; } }"
            + "    if (b3.z > 0.5) { float k = length(p - b3.xy) - b3.z; if (k < dNear) { dNear = k; cXY = b3.xy; cR = b3.z; } }"
            + "    if (b4.z > 0.5) { float k = length(p - b4.xy) - b4.z; if (k < dNear) { dNear = k; cXY = b4.xy; cR = b4.z; } }"
            + "    if (b5.z > 0.5) { float k = length(p - b5.xy) - b5.z; if (k < dNear) { dNear = k; cXY = b5.xy; cR = b5.z; } }"
            + "  }"
            + "  float sNear = dNear;"
            + "  if (splitActive > 0.5) {"
            + "    if (s0.z > 0.4) sNear = min(sNear, length(p - s0.xy) - s0.z);"
            + "    if (s1.z > 0.4) sNear = min(sNear, length(p - s1.xy) - s1.z);"
            + "    if (s2.z > 0.4) sNear = min(sNear, length(p - s2.xy) - s2.z);"
            + "    if (s3.z > 0.4) sNear = min(sNear, length(p - s3.xy) - s3.z);"
            + "    if (s4.z > 0.4) sNear = min(sNear, length(p - s4.xy) - s4.z);"
            + "    if (s5.z > 0.4) sNear = min(sNear, length(p - s5.xy) - s5.z);"
            + "  }"
            + "  if (sNear > 22.0 * dp) return half4(0.0);"
            + "  float energy = max(max(chargeFlow, ruby * 0.45), max(heat * 0.70, transfer * 0.60));"
            + "  float pulse = 0.5 + 0.5 * sin(pulsePhase);"
            + "  float d = sceneSDF(p, time, energy);"
            + "  float thick = max(12.0 * dp, min(refR * 0.88, cR * 0.96 + 6.0 * dp));"
            + "  float3 sTop = float3(0.14, 0.45, 0.98);"
            + "  float3 sDeep = float3(0.04, 0.16, 0.64);"
            + "  float3 sAur = float3(0.48, 0.88, 1.00);"
            + "  float3 rTop = float3(0.90, 0.21, 0.35);"
            + "  float3 rDeep = float3(0.50, 0.06, 0.20);"
            + "  float3 rAur = float3(1.00, 0.62, 0.50);"
            + "  float3 eTop = float3(0.02, 0.62, 0.53);"
            + "  float3 eDeep = float3(0.01, 0.31, 0.40);"
            + "  float3 eAur = float3(0.42, 0.96, 0.84);"
            + "  float3 hTop = float3(0.96, 0.44, 0.16);"
            + "  float3 hDeep = float3(0.64, 0.15, 0.08);"
            + "  float3 hAur = float3(1.00, 0.76, 0.42);"
            + "  float3 tTop = float3(0.16, 0.54, 1.00);"
            + "  float3 tDeep = float3(0.05, 0.20, 0.78);"
            + "  float3 tAur = float3(0.52, 0.94, 1.00);"
            + "  float3 cTop = mix(mix(sTop, rTop, ruby), eTop, emerald);"
            + "  float3 cDeep = mix(mix(sDeep, rDeep, ruby), eDeep, emerald);"
            + "  float3 cAur = mix(mix(sAur, rAur, ruby), eAur, emerald);"
            + "  float heatBlend = smoothstep(0.45, 0.95, heat) * 0.58 * (1.0 - transfer);"
            + "  cTop = mix(cTop, hTop, heatBlend);"
            + "  cDeep = mix(cDeep, hDeep, heatBlend * 0.85);"
            + "  cAur = mix(cAur, hAur, heatBlend);"
            + "  cTop = mix(cTop, tTop, transfer);"
            + "  cDeep = mix(cDeep, tDeep, transfer);"
            + "  cAur = mix(cAur, tAur, transfer);"
            + "  float2 shVec = p - (cXY + float2(lean.x * 2.5 * dp + 2.2 * dp, 7.2 * dp + lean.y * 1.5 * dp));"
            + "  float sd = length(shVec) - cR;"
            + "  float contactShad = exp(-max(sd, 0.0) / (7.0 * dp)) * 0.22 * smoothstep(-3.0 * dp, 2.0 * dp, d);"
            + "  float outerAura = exp(-max(d, 0.0) / (9.0 * dp)) * (0.06 + 0.12 * chargeFlow * (0.7 + 0.3 * pulse)"
            + "      + 0.08 * fullGlow + 0.14 * ruby * pulse + 0.12 * audio + 0.14 * heatBlend + 0.14 * transfer);"
            + "  float underShadA = clamp(contactShad, 0.0, 0.30);"
            + "  float3 underRgb = float3(0.04, 0.10, 0.26) * underShadA;"
            + "  float causA = clamp(outerAura, 0.0, 0.28);"
            + "  underRgb = mix(cTop, cAur, 0.45) * causA + underRgb * (1.0 - causA);"
            + "  float underA = causA + underShadA * (1.0 - causA);"
            + "  if (d > 1.2) {"
            + "    return half4(half3(clamp(underRgb, 0.0, 1.0)), half(clamp(underA, 0.0, 1.0)));"
            + "  }"
            + "  float eps = 1.65;"
            + "  float hC = domeHeight(d, p, thick);"
            + "  float hR = domeHeight(sceneSDF(p + float2(eps, 0.0), time, energy), p + float2(eps, 0.0), thick);"
            + "  float hD = domeHeight(sceneSDF(p + float2(0.0, eps), time, energy), p + float2(0.0, eps), thick);"
            + "  float2 grad = float2(hR - hC, hD - hC) * (0.80 * thick / eps);"
            + "  float3 N = normalize(float3(-grad.x, -grad.y, 1.0));"
            + "  float edgeFactor = clamp(1.0 - hC, 0.0, 1.0);"
            + "  float2 refr = -N.xy * (30.0 * dp * (0.30 + 0.70 * edgeFactor));"
            + "  float2 at = (p + origin + refr) / scale;"
            + "  float3 bg;"
            + "  if (edgeFactor > 0.34) {"
            + "    float2 disp = -N.xy * (5.2 * dp * edgeFactor) / scale;"
            + "    half4 bL = back.eval(at - disp);"
            + "    half4 bC = back.eval(at);"
            + "    half4 bR = back.eval(at + disp);"
            + "    bg = float3(bL.r, bC.g, bR.b);"
            + "  } else {"
            + "    half4 bC = back.eval(at);"
            + "    bg = float3(bC.r, bC.g, bC.b);"
            + "  }"
            + "  float3 clearFrost = mix(float3(0.95, 0.97, 1.00), mix(float3(0.98, 0.94, 0.96), float3(0.93, 0.99, 0.98), emerald), max(ruby * 0.45, emerald * 0.45));"
            + "  float3 col = mix(bg, clearFrost, 0.56 * (1.0 - edgeFactor * 0.45));"
            + "  float localR = max(12.0 * dp, cR);"
            + "  float refX = p.x - cXY.x;"
            + "  float baseY = cXY.y + localR - 2.0 * localR * fill;"
            + "  float edgeFade = sin(clamp(fill, 0.0, 1.0) * 3.14159265);"
            + "  float wScale = clamp(localR / refR, 0.45, 1.1);"
            + "  float wBack = baseY - 2.0 * dp * edgeFade + refX * slope * 0.74"
            + "      + amp * 0.80 * wScale * sin(refX * (freq1 * 1.06) - phase1 * 0.72 + 2.2);"
            + "  col = mix(col, mix(cAur, cTop, 0.65), smoothstep(-1.0, 1.2, p.y - wBack) * 0.36 * (0.55 + 0.45 * hC));"
            + "  float wFront = baseY + refX * slope"
            + "      + amp * wScale * sin(refX * freq1 + phase1)"
            + "      + amp * 0.32 * wScale * sin(refX * freq2 + phase2);"
            + "  float fDepth = p.y - wFront;"
            + "  float frontMask = smoothstep(-0.9, 1.1, fDepth);"
            + "  if (frontMask > 0.001) {"
            + "    float vGrad = clamp((p.y - (cXY.y - localR)) / max(1.0, 2.0 * localR), 0.0, 1.0);"
            + "    float3 liq = mix(cTop, cDeep, clamp(0.28 + hC * 0.44 + vGrad * 0.28, 0.0, 1.0));"
            + "    liq = mix(mix(cAur, cTop, 0.42), liq, smoothstep(0.0, 0.56, hC));"
            + "    float2 uv = (p - cXY) / localR;"
            + "    float shimmer = 0.5 + 0.5 * sin(uv.x * 2.6 + uv.y * 1.8 - shimmerPhase);"
            + "    liq = mix(liq, cAur, shimmer * (0.07 + 0.08 * chargeFlow + 0.09 * audio + 0.11 * heatBlend + 0.08 * transfer));"
            + "    float centerScrim = exp(-dot(uv, uv) * 2.8);"
            + "    liq = mix(liq, cDeep, centerScrim * 0.28);"
            + "    float menLine = exp(-fDepth * fDepth / (1.0 * dp * dp)) * edgeFade * 0.58;"
            + "    liq = mix(liq, mix(cAur, float3(1.0), 0.80), menLine);"
            + "    col = mix(col, liq, frontMask);"
            + "  }"
            + "  float f1 = 1.0 - max(N.z, 0.0);"
            + "  float f2 = f1 * f1; float fr = 0.04 + 0.96 * f2 * f2;"
            + "  col = mix(col, mix(float3(0.92, 0.97, 1.00), cAur, 0.26), fr * 0.44);"
            + "  col = mix(col, mix(float3(0.05, 0.16, 0.48), cDeep, 0.65), smoothstep(-2.2 * dp, -0.3 * dp, d) * 0.22);"
            + "  float3 L1 = normalize(float3(-0.68 + lean.x * 0.14, -0.74 + lean.y * 0.10, 0.44));"
            + "  float3 H1 = normalize(L1 + float3(0.0, 0.0, 1.0));"
            + "  float s1 = max(dot(N, H1), 0.0);"
            + "  float s2 = s1 * s1; float s4 = s2 * s2; float s8 = s4 * s4; float s16 = s8 * s8; float s32 = s16 * s16; float s64 = s32 * s32;"
            + "  float specTight = s64 * s16;"
            + "  float specSoft = s8 * 0.10;"
            + "  float3 L2 = normalize(float3(0.60, 0.68, 0.46));"
            + "  float3 H2 = normalize(L2 + float3(0.0, 0.0, 1.0));"
            + "  float b1 = max(dot(N, H2), 0.0); float b2 = b1 * b1; float b4 = b2 * b2; float b8 = b4 * b4;"
            + "  col += float3(1.0) * (specTight * 0.92 + specSoft) + mix(cAur, float3(1.0), 0.50) * (b8 * b8 * 0.26);"
            + "  float rimCatch = exp(-((d + 1.3 * dp) / (1.35 * dp)) * ((d + 1.3 * dp) / (1.35 * dp)));"
            + "  float topLight = max(dot(-N.xy, normalize(float2(-0.62, -0.78))), 0.0);"
            + "  col += float3(1.0) * rimCatch * (0.24 + 0.48 * topLight);"
            + "  if (chargeFlow > 0.02) {"
            + "    float a0 = atan(p.y - cXY.y, p.x - cXY.x);"
            + "    float diff = mod(a0 - cometAng + 12.5663706, 6.2831853) - 3.14159265;"
            + "    float tail = smoothstep(-1.5, 0.0, diff) * smoothstep(0.18, 0.0, diff);"
            + "    float ab = exp(-((d + 1.2 * dp) / (2.2 * dp)) * ((d + 1.2 * dp) / (2.2 * dp)));"
            + "    col = mix(col, mix(eAur, float3(1.0), 0.60), clamp(tail * ab * chargeFlow, 0.0, 1.0));"
            + "  }"
            + "  if (fullGlow > 0.02 || ruby > 0.02 || heatBlend > 0.05) {"
            + "    float gb = exp(-((d + 1.2 * dp) / (1.9 * dp)) * ((d + 1.2 * dp) / (1.9 * dp)));"
            + "    float3 edgeCol = ruby > 0.02 ? rAur : (heatBlend > 0.15 ? hAur : mix(eAur, float3(1.0), 0.45));"
            + "    float edgeAmt = max(fullGlow * 0.42, max(ruby * (0.4 + 0.4 * pulse), heatBlend * 0.55));"
            + "    col = mix(col, edgeCol, gb * edgeAmt);"
            + "  }"
            + "  if (sheen > -0.45 && sheen < 1.45) {"
            + "    float proj = ((p.x - primaryCenter.x) * 0.86 + (p.y - primaryCenter.y) * 0.50) / max(1.0, refR);"
            + "    float shD = (proj - (sheen - 0.5) * 2.9) / 0.24;"
            + "    col += float3(1.0) * exp(-shD * shD) * 0.18;"
            + "  }"
            + "  float dropA = clamp(0.55 - d, 0.0, 1.0);"
            + "  float3 outRgb = clamp(col, 0.0, 1.0) * dropA + underRgb * (1.0 - dropA);"
            + "  float outA = dropA + underA * (1.0 - dropA);"
            + "  return half4(half3(clamp(outRgb, 0.0, 1.0)), half(clamp(outA, 0.0, 1.0)));"
            + "}";

    private final LeavesView leaves;
    private final float dp;
    private final float touchSlop;
    private final boolean animated;
    private final boolean wide;

    private final Paint shaderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint numPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint pctPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint captionPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path dropPath = new Path();
    private final Path wavePath = new Path();
    private final Path bolt = new Path();
    private final int[] here = new int[2];
    private final int[] there = new int[2];

    private Bitmap cachedBlurred;
    private BitmapShader backShader;
    private Object runtimeShader;

    private int level = -1;
    private boolean pluggedIn;
    private boolean charging;
    private int minutes = -1;

    // Resting anchor & base mass radius.
    private float restX;
    private float restY;
    private float baseR;
    private float reveal = 1f;
    private float revealVel;

    // Dynamic multi-blob state (up to 6 live water droplets simultaneously!).
    private final boolean[] bActive = new boolean[MAX_BLOBS];
    private final float[] bx = new float[MAX_BLOBS];
    private final float[] by = new float[MAX_BLOBS];
    private final float[] bvx = new float[MAX_BLOBS];
    private final float[] bvy = new float[MAX_BLOBS];
    private final float[] br = new float[MAX_BLOBS];         // smoothly animated rendered radius
    private final float[] bTargetR = new float[MAX_BLOBS];   // true conserved radius
    private final float[] brVel = new float[MAX_BLOBS];      // radius spring velocity
    private final float[] bwob = new float[MAX_BLOBS];       // Rayleigh wobble energy
    private final float[] bstX = new float[MAX_BLOBS];       // directional stretch vector
    private final float[] bstY = new float[MAX_BLOBS];
    private final float[] bstVx = new float[MAX_BLOBS];
    private final float[] bstVy = new float[MAX_BLOBS];
    private final float[] bCutCd = new float[MAX_BLOBS];     // per-blob slice cooldown for zig-zag slashes

    private int primaryIdx;
    private float quietTimer;      // time since last slice/drag before cascading merge begins
    private float sminK;
    private float sminTargetK;
    private boolean merging;

    // Smoothly tracked readout coordinates so percentage never snaps or teleports!
    private float rdX, rdY, rdR, rdScale = 1f;
    private float rdVx, rdVy, rdRVel;
    private float capAlpha = 1f;

    // Dynamic spray satellite droplets (smooth shrink-to-zero absorption, never pop!).
    private final float[] satX = new float[MAX_SATS];
    private final float[] satY = new float[MAX_SATS];
    private final float[] satVx = new float[MAX_SATS];
    private final float[] satVy = new float[MAX_SATS];
    private final float[] satR = new float[MAX_SATS];
    private final float[] satTargetR = new float[MAX_SATS];
    private final float[] satAge = new float[MAX_SATS];
    private final float[] satGravity = new float[MAX_SATS];
    private final int[] satParent = new int[MAX_SATS];
    private int nextSat;

    // Expanding impact crown ring flash for realistic click splashes.
    private float crownX, crownY, crownLife, crownMaxR, crownStrength;

    // Ring buffer of glistening slash trails for rapid combo cuts!
    private final float[] slX0 = new float[MAX_SLASHES];
    private final float[] slY0 = new float[MAX_SLASHES];
    private final float[] slX1 = new float[MAX_SLASHES];
    private final float[] slY1 = new float[MAX_SLASHES];
    private final float[] slLife = new float[MAX_SLASHES];
    private final float[] slWidth = new float[MAX_SLASHES];
    private int nextSlash;

    // Ambient Mac audio, health (CPU/thermal), and file-transfer progress state.
    private float audioTarget;
    private float audioSmooth;
    private boolean audioLive;
    private float audioFallbackVol = -1f;
    private float heatTarget;
    private float heatMix;
    private int macThermal;
    private float macCpu;

    private LinkService.TransferSnapshot activeTransfer;
    private float transferMix;
    private float transferHold;
    private boolean transferSeenFinished;
    private float transferProgress;
    private String transferNumber = "";
    private String transferCaption = "";
    private final Path transferArrow = new Path();

    // Dual overlapping ripples & continuous water state.
    private float ripX, ripY, ripAmp, ripAge;
    private float ripX2, ripY2, ripAmp2, ripAge2;
    private float shown;
    private float fillDelay;
    private float emeraldMix;
    private float rubyMix;
    private float chargingFlow;
    private float fullGlow;
    private float sloshAngle;
    private float sloshVel;
    private float waveRipple;
    private float sheen = 2f;
    private float sheenCooldown = 5.0f;
    private float cometAng;
    private float phase;
    // Added up at each frame: phase multiplied by a speed which changes would make the water race.
    private float wave1;
    private float wave2;
    private float drop3; // the edge of the drops, 3 and 2 bumps
    private float drop2;
    private float pulsePhase;
    private float shimmerPhase;
    private float lastTiltTarget;
    private long lastFrameMs;
    private boolean running;
    private boolean visibleInWindow;

    // Internal pearl bubbles inside primary blob.
    private final float[] pearlX = new float[PEARL_COUNT];
    private final float[] pearlY = new float[PEARL_COUNT];
    private final float[] pearlR = new float[PEARL_COUNT];
    private final float[] pearlSpeed = new float[PEARL_COUNT];
    private final float[] pearlPhase = new float[PEARL_COUNT];
    private final float[] pearlBurst = new float[PEARL_COUNT];

    // Typography cache.
    private int accentColor = SAPPHIRE_ACCENT;
    private String numberLabel = "";
    private String captionLabel = "";
    private String lastA11y = "";
    private float baseNumSize;
    private float baseCapSize;

    // Direct touch tracking (grab, slow drag, pinch-off, click speed/intensity, AND zig-zag slice!).
    private float downX, downY, prevX, prevY;
    private long downTimeMs, prevTimeMs;
    private float maxPressure;
    private long lastTapMs;
    private float tapCombo;
    private int tapCount;
    private float smoothVx, smoothVy;
    private int grabbedIdx = -1;
    private boolean draggedFar;
    private boolean sliceMode;

    // Stage swipe-through tracker (slash starting anywhere on empty sky!).
    private float stagePrevX, stagePrevY;
    private long stagePrevMs;
    private float stageVx, stageVy;
    private boolean stageTracking;
    private boolean stageDidSlice;

    BatteryView(Context context, LeavesView leaves, boolean wide) {
        super(context);
        this.leaves = leaves;
        this.wide = wide;
        dp = getResources().getDisplayMetrics().density;
        touchSlop = ViewConfiguration.get(context).getScaledTouchSlop();
        animated = ValueAnimator.areAnimatorsEnabled();

        setClickable(false);
        setFocusable(true);
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeCap(Paint.Cap.ROUND);

        numPaint.setTypeface(Typeface.create("sans-serif", Typeface.BOLD));
        numPaint.setLetterSpacing(-0.04f);
        numPaint.setFontFeatureSettings("'tnum'");
        pctPaint.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        pctPaint.setFontFeatureSettings("'tnum'");
        captionPaint.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        captionPaint.setLetterSpacing(0.01f);
        captionPaint.setFontFeatureSettings("'tnum'");
        captionPaint.setTextAlign(Paint.Align.CENTER);

        bolt.moveTo(0.11f, -0.50f);
        bolt.lineTo(-0.34f, 0.06f);
        bolt.lineTo(-0.03f, 0.06f);
        bolt.lineTo(-0.13f, 0.50f);
        bolt.lineTo(0.34f, -0.06f);
        bolt.lineTo(0.03f, -0.06f);
        bolt.close();

        for (int i = 0; i < PEARL_COUNT; ++i) {
            float s = frac((i + 1) * 0.6180339f);
            pearlX[i] = (s * 2f - 1f) * 0.72f;
            pearlY[i] = frac((i + 1) * 0.381966f);
            pearlR[i] = 1.1f + frac((i + 1) * 0.754877f) * 1.9f;
            pearlSpeed[i] = 0.14f + frac((i + 1) * 0.569840f) * 0.20f;
            pearlPhase[i] = i * 1.37f;
        }
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        baseR = REST_RADIUS_DP * dp;
        restX = wide ? Math.max(baseR + 24f * dp, w * 0.66f) : Math.max(baseR + 18f * dp, w - 68f * dp);
        restY = wide ? Math.max(baseR + 58f * dp, h * 0.42f) : Math.max(baseR + 16f * dp, 72f * dp);
        if (activeCount() <= 1 && grabbedIdx < 0) {
            resetToSingle(restX, restY, baseR);
        }
        float scaled = getResources().getDisplayMetrics().scaledDensity;
        baseNumSize = Math.min(32f * scaled, baseR * 0.66f);
        baseCapSize = Math.min(10.5f * scaled, baseR * 0.205f);
    }

    private void resetToSingle(float x, float y, float r) {
        for (int i = 0; i < MAX_BLOBS; ++i) {
            bActive[i] = false;
            br[i] = 0f;
            bTargetR[i] = 0f;
            brVel[i] = 0f;
            bCutCd[i] = 0f;
            bwob[i] = 0f;
            bstX[i] = bstY[i] = bstVx[i] = bstVy[i] = 0f;
            bvx[i] = bvy[i] = 0f;
        }
        bActive[0] = true;
        bx[0] = rdX = x;
        by[0] = rdY = y;
        br[0] = bTargetR[0] = rdR = r;
        primaryIdx = 0;
        merging = false;
        quietTimer = 0f;
        sminK = sminTargetK = 14f * dp;
        for (int i = 0; i < MAX_SATS; ++i) {
            satR[i] = satTargetR[i] = 0f;
        }
    }

    private int activeCount() {
        int n = 0;
        for (int i = 0; i < MAX_BLOBS; ++i) {
            if (bActive[i]) {
                ++n;
            }
        }
        return n;
    }

    private int findFreeSlot() {
        for (int i = 0; i < MAX_BLOBS; ++i) {
            if (!bActive[i]) {
                return i;
            }
        }
        return -1;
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
        captionLabel = statusLabel(bounded, pluggedIn, activeCharge, cleanMinutes);
        String a11y = accessibilityText(bounded, pluggedIn, activeCharge, cleanMinutes);
        if (!a11y.equals(lastA11y)) {
            lastA11y = a11y;
            setContentDescription(a11y);
        }

        if (oldLevel < 0) {
            setVisibility(VISIBLE);
            resetToSingle(restX, restY, baseR);
            if (animated) {
                reveal = 0.06f;
                revealVel = 0f;
                br[0] = Math.max(2f * dp, baseR * reveal);
                shown = 0f;
                fillDelay = 0.20f;
                emeraldMix = pluggedIn ? 1f : 0f;
                rubyMix = (!pluggedIn && bounded <= 20) ? 1f : 0f;
                chargingFlow = activeCharge ? 1f : 0f;
                fullGlow = (pluggedIn && bounded >= 100) ? 1f : 0f;
                bwob[0] = 0.58f;
                sheen = -0.35f;
            } else {
                snapState(bounded / 100f);
            }
        } else if (animated) {
            if (oldLevel != bounded) {
                sloshVel += clamp((bounded - oldLevel) * 10f, -180f, 180f);
                waveRipple = Math.max(waveRipple, 0.55f);
                bwob[primaryIdx] = Math.max(bwob[primaryIdx], Math.min(0.45f, Math.abs(bounded - oldLevel) * 0.03f));
            }
            if (oldPlugged != pluggedIn || oldCharging != activeCharge) {
                triggerRipple(bx[primaryIdx], by[primaryIdx], 0.14f);
                bwob[primaryIdx] = Math.max(bwob[primaryIdx], 0.72f);
                sheen = -0.30f;
                if (activeCharge) {
                    launchPearlBurst();
                    sloshVel += 125f;
                }
            }
        } else {
            snapState(bounded / 100f);
        }

        accentColor = blendAccent();
        ensureAnimating();
        invalidate();
    }

    /** Feed live Mac output audio level and CPU/thermal load into water motion and warm glow. */
    void setMacPulse(float audio, boolean live, float fallbackVol, float heat, float cpu, int thermal) {
        float cleanAudio = live && audio > 0.06f ? clamp(audio, 0f, 1f) : 0f;
        float cleanHeat = heat >= 0.45f ? clamp(heat, 0f, 1f) : 0f;
        if (this.audioLive == live
                && Math.abs(this.audioTarget - cleanAudio) < 0.01f
                && Math.abs(this.heatTarget - cleanHeat) < 0.01f
                && this.macThermal == Math.max(0, thermal)) {
            return;
        }
        this.audioLive = live;
        this.audioFallbackVol = fallbackVol;
        this.audioTarget = cleanAudio;
        this.heatTarget = cleanHeat;
        this.macCpu = clamp(cpu, 0f, 1f);
        this.macThermal = Math.max(0, thermal);
        if (level >= 0 && animated) {
            ensureAnimating();
        }
    }

    /** Morph the droplet seamlessly into an interactive liquid file-transfer progress gauge. */
    void setTransfer(LinkService.TransferSnapshot snapshot) {
        if (snapshot == null) {
            return;
        }
        boolean isNew = activeTransfer == null || activeTransfer.id != snapshot.id;
        boolean justFinished = snapshot.finished && !transferSeenFinished;
        activeTransfer = snapshot;
        transferSeenFinished = snapshot.finished;
        if (isNew) {
            transferHold = 0f;
            if (level >= 0) {
                shown = 0.04f;
                bwob[primaryIdx] = Math.max(bwob[primaryIdx], 0.65f);
                triggerRipple(bx[primaryIdx], by[primaryIdx], 0.14f);
                sheen = -0.35f;
                launchPearlBurst();
            }
        }
        float frac = snapshot.fraction();
        if (frac >= 0f) {
            transferProgress = frac;
            transferNumber = Integer.toString(Math.round(frac * 100f));
        } else {
            transferProgress = -1f;
            transferNumber = formatBytesCompact(snapshot.doneBytes);
        }
        transferCaption = transferCaption(snapshot);
        if (justFinished) {
            transferHold = snapshot.failed ? 2.0f : 1.5f;
            if (level >= 0 && animated) {
                bwob[primaryIdx] = Math.max(bwob[primaryIdx], snapshot.failed ? 0.85f : 1.0f);
                triggerRipple(bx[primaryIdx], by[primaryIdx], snapshot.failed ? 0.18f : 0.24f);
                sheen = -0.35f;
                launchPearlBurst();
            }
        }
        if (level >= 0) {
            ensureAnimating();
            invalidate();
        }
    }

    void clear() {
        if (level < 0) {
            return;
        }
        level = -1;
        shown = 0f;
        fillDelay = 0f;
        resetToSingle(restX, restY, baseR);
        for (int i = 0; i < MAX_SLASHES; ++i) {
            slLife[i] = 0f;
        }
        grabbedIdx = -1;
        running = false;
        lastFrameMs = 0;
        setVisibility(INVISIBLE);
    }

    private void snapState(float target) {
        reveal = 1f;
        revealVel = 0f;
        shown = target;
        fillDelay = 0f;
        emeraldMix = pluggedIn ? 1f : 0f;
        rubyMix = (!pluggedIn && level <= 20) ? 1f : 0f;
        chargingFlow = charging ? 1f : 0f;
        fullGlow = (pluggedIn && level >= 100) ? 1f : 0f;
        sloshAngle = 0f;
        sloshVel = 0f;
        waveRipple = 0f;
        ripAmp = 0f;
        ripAmp2 = 0f;
        crownLife = 0f;
        tapCombo = 0f;
        sheen = 2f;
        capAlpha = 1f;
        resetToSingle(restX, restY, baseR);
    }

    /** Called by MainActivity.touchLeaves so swipes starting on open sky can slice any blob(s) cleanly! */
    boolean handleStageTouch(MotionEvent event) {
        if (level < 0 || !animated || getVisibility() != VISIBLE) {
            return false;
        }
        float x = event.getX();
        float y = event.getY();
        long now = event.getEventTime();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                stagePrevX = x;
                stagePrevY = y;
                stagePrevMs = now;
                stageVx = stageVy = 0f;
                stageTracking = true;
                stageDidSlice = false;
                return false;
            case MotionEvent.ACTION_MOVE:
                if (!stageTracking) {
                    return false;
                }
                float dt = Math.max(0.008f, (now - stagePrevMs) / 1000f);
                float dx = x - stagePrevX;
                float dy = y - stagePrevY;
                float ivx = dx / dt;
                float ivy = dy / dt;
                stageVx = stageVx * 0.35f + ivx * 0.65f;
                stageVy = stageVy * 0.35f + ivy * 0.65f;
                float speed = (float) Math.hypot(stageVx, stageVy);
                if (speed > 175f * dp && trySliceSegment(stagePrevX, stagePrevY, x, y, stageVx, stageVy)) {
                    stageDidSlice = true;
                }
                stagePrevX = x;
                stagePrevY = y;
                stagePrevMs = now;
                return stageDidSlice;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                boolean consumed = stageDidSlice;
                stageTracking = false;
                stageDidSlice = false;
                return consumed;
            default:
                return false;
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (level < 0 || getVisibility() != VISIBLE) {
            return false;
        }
        float x = event.getX();
        float y = event.getY();
        long now = event.getEventTime();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                int hit = findBlobAt(x, y, 1.24f);
                if (hit < 0) {
                    return false; // Let empty-sky touches pass cleanly to LeavesView.
                }
                grabbedIdx = hit;
                downX = prevX = x;
                downY = prevY = y;
                downTimeMs = prevTimeMs = now;
                maxPressure = event.getPressure();
                smoothVx = smoothVy = 0f;
                draggedFar = false;
                sliceMode = false;
                if (animated) {
                    getParent().requestDisallowInterceptTouchEvent(true);
                    bwob[hit] = Math.max(bwob[hit], 0.28f);
                    ensureAnimating();
                }
                return true;
            case MotionEvent.ACTION_MOVE:
                if (grabbedIdx < 0) {
                    return false;
                }
                float pressure = event.getPressure();
                if (pressure > maxPressure) {
                    maxPressure = pressure;
                }
                float dt = Math.max(0.008f, (now - prevTimeMs) / 1000f);
                float dx = x - prevX;
                float dy = y - prevY;
                float ivx = dx / dt;
                float ivy = dy / dt;
                smoothVx = smoothVx * 0.35f + ivx * 0.65f;
                smoothVy = smoothVy * 0.35f + ivy * 0.65f;
                float speed = (float) Math.hypot(smoothVx, smoothVy);
                float moved = (float) Math.hypot(x - downX, y - downY);
                if (moved > touchSlop) {
                    draggedFar = true;
                }
                if (animated) {
                    // Fast swipe enters continuous zig-zag slice mode!
                    if (sliceMode || (moved > 20f * dp && speed > 215f * dp)) {
                        sliceMode = true;
                        trySliceSegment(prevX, prevY, x, y, smoothVx, smoothVy);
                    } else if (bActive[grabbedIdx]) {
                        // Gentle drag pulls and stretches the grabbed water drop like viscous honey!
                        int i = grabbedIdx;
                        float targetX = x;
                        float targetY = y;
                        if (activeCount() == 1) {
                            float px = x - restX;
                            float py = y - restY;
                            float plen = (float) Math.hypot(px, py);
                            float k = plen > 0.01f ? Math.min(plen, 72f * dp) * 0.68f / plen : 0f;
                            targetX = restX + px * k;
                            targetY = restY + py * k;
                            bstX[i] = clamp(px / (baseR * 1.15f), -1.05f, 1.05f);
                            bstY[i] = clamp(py / (baseR * 1.15f), -1.05f, 1.05f);
                            if (plen > 82f * dp) {
                                performPinchOff(i, px, py);
                                sliceMode = true;
                            }
                        } else {
                            bstX[i] = clamp(dx / (8f * dp), -1.0f, 1.0f);
                            bstY[i] = clamp(dy / (8f * dp), -1.0f, 1.0f);
                            quietTimer = 0f;
                            merging = false;
                        }
                        bvx[i] += (targetX - bx[i]) * 18f;
                        bvy[i] += (targetY - by[i]) * 18f;
                        sloshVel = clamp(sloshVel + dx * 4.5f, -320f, 320f);
                    }
                }
                prevX = x;
                prevY = y;
                prevTimeMs = now;
                return true;
            case MotionEvent.ACTION_UP:
                if (grabbedIdx < 0) {
                    return false;
                }
                int released = grabbedIdx;
                grabbedIdx = -1;
                if (!draggedFar && !sliceMode) {
                    performPoke(released, x, y, now);
                } else if (!sliceMode && bActive[released] && animated) {
                    bvx[released] += clamp(smoothVx * 0.25f, -260f, 260f);
                    bvy[released] += clamp(smoothVy * 0.25f, -260f, 260f);
                    bwob[released] = Math.max(bwob[released], 0.78f);
                    triggerRipple(bx[released], by[released], 0.14f);
                }
                return true;
            case MotionEvent.ACTION_CANCEL:
                grabbedIdx = -1;
                return true;
            default:
                return false;
        }
    }

    private int findBlobAt(float x, float y, float radiusScale) {
        int best = -1;
        float bestDist = Float.MAX_VALUE;
        for (int i = 0; i < MAX_BLOBS; ++i) {
            if (!bActive[i]) {
                continue;
            }
            float d = (float) Math.hypot(x - bx[i], y - by[i]);
            if (d <= br[i] * radiusScale && d < bestDist) {
                bestDist = d;
                best = i;
            }
        }
        return best;
    }

    /**
     * Tests the slash segment against ALL active blobs so one sweep can cut 1, 2, or 3 droplets at once!
     * Speed controls launch energy, stretch, neck sharpness, and spray count; angle controls the cut plane.
     */
    private boolean trySliceSegment(float x0, float y0, float x1, float y1, float svx, float svy) {
        float speedPx = (float) Math.hypot(svx, svy);
        float speedDp = speedPx / Math.max(0.5f, dp);
        // Normalize speed: 0.0 (gentle syrupy cut ~175dp/s) -> 1.0 (explosive whip slash ~1500+ dp/s).
        float power = clamp((speedDp - 175f) / 1320f, 0f, 1f);
        float dx = x1 - x0;
        float dy = y1 - y0;
        float segLen = (float) Math.hypot(dx, dy);
        if (segLen < 1f) {
            return false;
        }
        float tx = dx / segLen;
        float ty = dy / segLen;
        float nx = -ty;
        float ny = tx;

        boolean cutAny = false;
        // Snapshot active count before mutating so newly created halves aren't immediately re-cut same frame.
        for (int i = 0; i < MAX_BLOBS; ++i) {
            if (!bActive[i] || bCutCd[i] > 0f || bTargetR[i] < 17f * dp) {
                continue;
            }
            int slot = findFreeSlot();
            if (slot < 0) {
                break;
            }
            float segDist = segmentDistToPoint(x0, y0, x1, y1, bx[i], by[i]);
            if (segDist > bTargetR[i] * 0.80f) {
                continue;
            }
            cleaveBlob(i, slot, x0, y0, tx, ty, nx, ny, speedPx, power);
            cutAny = true;
        }
        if (cutAny) {
            // Add glowing speed-weighted slash streak into the ring buffer!
            float pad = (38f + 56f * power) * dp;
            slX0[nextSlash] = x0 - tx * pad;
            slY0[nextSlash] = y0 - ty * pad;
            slX1[nextSlash] = x1 + tx * pad;
            slY1[nextSlash] = y1 + ty * pad;
            slLife[nextSlash] = 1f;
            slWidth[nextSlash] = (1.6f + 2.8f * power) * dp;
            nextSlash = (nextSlash + 1) % MAX_SLASHES;
            quietTimer = 0f;
            merging = false;
            ensureAnimating();
        }
        return cutAny;
    }

    private void cleaveBlob(int src, int dst, float x0, float y0, float tx, float ty,
                            float nx, float ny, float speedPx, float power) {
        float cx = bx[src];
        float cy = by[src];
        float oldR = bTargetR[src];
        float totalArea = oldR * oldR;

        // Off-center ratio: dead-center -> 50/50 twins; grazing edge -> tiny fast sliver drop!
        float cross = (cx - x0) * nx + (cy - y0) * ny;
        float offsetNorm = clamp(cross / Math.max(1f, oldR), -0.72f, 0.72f);
        float ratio = clamp(0.50f + offsetNorm * 0.44f, 0.22f, 0.78f);
        float bigRatio = Math.max(ratio, 1f - ratio);
        float smallRatio = 1f - bigRatio;

        float rKeep = (float) Math.sqrt(totalArea * bigRatio);
        float rNew = (float) Math.sqrt(totalArea * smallRatio);
        float sign = cross >= 0f ? 1f : -1f;

        // Keep primary readout on the larger child for seamless visual continuity.
        bActive[dst] = true;
        bx[dst] = cx - nx * sign * (4f + 5f * power) * dp;
        by[dst] = cy - ny * sign * (4f + 5f * power) * dp;
        bx[src] = cx + nx * sign * (4f + 5f * power) * dp;
        by[src] = cy + ny * sign * (4f + 5f * power) * dp;

        // Smooth radius spring starts from near-old radius and settles smoothly (ZERO 1-frame snap!).
        br[src] = Math.max(rKeep, br[src] * 0.88f);
        bTargetR[src] = rKeep;
        brVel[src] = -95f * dp * (0.6f + 0.8f * power);
        br[dst] = Math.max(6f * dp, rNew * 0.78f);
        bTargetR[dst] = rNew;
        brVel[dst] = 140f * dp * (0.6f + 0.8f * power);

        // Speed & angle dynamic recoil! Slow cut = gentle syrupy drift; whip slash = explosive shear!
        float perpLaunch = (115f + 335f * power) * dp;
        float tanFollow = clamp(speedPx * (0.14f + 0.18f * power), 12f * dp, 210f * dp);
        float massSrc = Math.max(0.25f, bigRatio);
        float massDst = Math.max(0.25f, smallRatio);
        // Smaller sliver shoots away much faster (conservation of linear momentum!).
        float recoilSrc = perpLaunch * (0.5f / (float) Math.sqrt(massSrc));
        float recoilDst = perpLaunch * (0.5f / (float) Math.sqrt(massDst));

        bvx[src] = nx * recoilSrc * sign + tx * tanFollow * 0.55f + bvx[src] * 0.25f;
        bvy[src] = ny * recoilSrc * sign + ty * tanFollow * 0.55f + bvy[src] * 0.25f;
        bvx[dst] = -nx * recoilDst * sign + tx * tanFollow * 1.10f + bvx[src] * 0.15f;
        bvy[dst] = -ny * recoilDst * sign + ty * tanFollow * 1.10f + bvy[src] * 0.15f;

        // Strong directional elongation matching cut power & angle.
        float stretchMag = 0.48f + 0.65f * power;
        bstX[src] = nx * stretchMag * sign + tx * 0.25f * power;
        bstY[src] = ny * stretchMag * sign + ty * 0.25f * power;
        bstX[dst] = -nx * stretchMag * sign + tx * 0.35f * power;
        bstY[dst] = -ny * stretchMag * sign + ty * 0.35f * power;

        bwob[src] = 0.65f + 0.55f * power;
        bwob[dst] = 0.85f + 0.60f * power;
        bCutCd[src] = 0.20f;
        bCutCd[dst] = 0.22f;

        // Gentle slow cut pulls a thick lingering bridge; fast slash slices cleanly with sharp pinch!
        sminK = (16f - 12f * power) * dp;
        sminTargetK = (24f - 10f * power) * dp;

        // Speed-scaled spray count: 1-2 beads on slow cut, up to 6 sparkling beads on whip slash!
        int spray = Math.min(MAX_SATS, 1 + Math.round(power * 5f));
        for (int k = 0; k < spray; ++k) {
            int s = nextSat;
            nextSat = (nextSat + 1) % MAX_SATS;
            float spread = ((k + 0.5f) / spray - 0.5f) * (1.25f + 0.6f * power);
            float side = (k % 2 == 0) ? 1f : -1f;
            float jitter = frac((k + 1) * 0.61803f + phase) - 0.5f;
            satX[s] = cx + tx * spread * oldR * 0.72f + nx * side * 6f * dp;
            satY[s] = cy + ty * spread * oldR * 0.72f + ny * side * 6f * dp;
            float sSpeed = (75f + 260f * power) * dp * (0.75f + 0.55f * frac((k + 3) * 0.382f));
            satVx[s] = tx * (tanFollow * 1.15f + spread * sSpeed * 0.85f)
                    + nx * side * (sSpeed * (0.55f + 0.4f * jitter));
            satVy[s] = ty * (tanFollow * 1.15f + spread * sSpeed * 0.85f)
                    + ny * side * (sSpeed * (0.55f + 0.4f * jitter));
            satTargetR[s] = (2.6f + 2.8f * frac((k + 2) * 0.754f) + 1.0f * power) * dp;
            satR[s] = Math.max(1f * dp, satTargetR[s] * 0.55f);
            satAge[s] = 0f;
            satGravity[s] = 0f;
            satParent[s] = (k % 2 == 0) ? src : dst;
        }

        sloshVel = clamp(sloshVel + (nx * sign) * (140f + 160f * power), -360f, 360f);
        triggerRipple(cx, cy, 0.14f + 0.14f * power);
        launchPearlBurst();
    }

    private void performPinchOff(int src, float pullX, float pullY) {
        int dst = findFreeSlot();
        if (dst < 0) {
            return;
        }
        float len = Math.max(1f, (float) Math.hypot(pullX, pullY));
        float nx = pullX / len;
        float ny = pullY / len;
        cleaveBlob(src, dst, bx[src] - ny * 10f, by[src] + nx * 10f, -ny, nx, nx, ny, 380f * dp, 0.38f);
        quietTimer = 0f;
        merging = false;
    }

    private void performPoke(int idx, float x, float y, long now) {
        if (!animated || !bActive[idx]) {
            return;
        }
        // Measure click speed (cadence), tap sharpness (short hold), and touch pressure.
        long holdMs = Math.max(1L, now - downTimeMs);
        float sharpness = clamp((210f - holdMs) / 165f, 0f, 1f);
        float pressureBoost = (maxPressure > 0f && maxPressure < 0.99f)
                ? clamp((maxPressure - 0.32f) * 0.45f, 0f, 0.28f) : 0f;
        long deltaMs = lastTapMs == 0 ? 10_000L : Math.max(1L, now - lastTapMs);
        lastTapMs = now;
        ++tapCount;
        float cadence = deltaMs < 820L ? clamp((820f - deltaMs) / 680f, 0f, 1f) : 0f;
        tapCombo = clamp(tapCombo * (float) Math.exp(-deltaMs / 680f) + 0.14f + 0.40f * cadence, 0f, 1f);
        float intensity = clamp(0.18f + 0.26f * sharpness + pressureBoost + 0.56f * tapCombo, 0.14f, 1.0f);

        float dx = bx[idx] - x;
        float dy = by[idx] - y;
        float dLen = (float) Math.hypot(dx, dy);
        float centerRatio = clamp(dLen / Math.max(1f, br[idx]), 0f, 1f);

        if (activeCount() > 1) {
            // Tapping while split coaxes droplets back together, faster on rapid/intense taps.
            merging = true;
            quietTimer = 99f;
            for (int i = 0; i < MAX_BLOBS; ++i) {
                if (bActive[i]) {
                    bwob[i] = Math.max(bwob[i], 0.55f + 0.55f * intensity);
                }
            }
        } else {
            // Center taps compress & pancake downward; rim taps kick asymmetrically sideways.
            float dirX = dLen > 1f ? dx / dLen : 0f;
            float dirY = dLen > 1f ? dy / dLen : 1f;
            float kick = (35f + 165f * intensity) * dp * (0.28f + 0.72f * centerRatio);
            bvx[idx] += dirX * kick;
            bvy[idx] += dirY * kick;
            float stMag = (0.24f + 0.58f * intensity) * (0.35f + 0.65f * centerRatio);
            bstX[idx] = clamp(dirY * stMag, -0.95f, 0.95f);
            bstY[idx] = clamp(-dirX * stMag, -0.95f, 0.95f);
            // Physical impact compression followed by bouncy spring rebound!
            brVel[idx] -= (75f + 220f * intensity) * dp;
            bwob[idx] = Math.max(bwob[idx], 0.36f + 0.84f * intensity);
        }

        // Dynamic splash crown: 1 gentle dewdrop -> 6 varied mist+heavy droplets with ballistic gravity arc!
        int spray = Math.max(1, Math.min(MAX_SATS, 1 + Math.round(intensity * 5f)));
        boolean centerTap = centerRatio < 0.38f;
        float impactAngle = (float) Math.atan2(y - by[idx], x - bx[idx]);
        float seedBase = tapCount * 1.6180339f + phase * 0.73f;
        for (int k = 0; k < spray; ++k) {
            int s = nextSat;
            nextSat = (nextSat + 1) % MAX_SATS;
            float jitter = frac(seedBase + (k + 1) * 0.754877f) - 0.5f;
            float a;
            if (centerTap) {
                a = (float) (k * Math.PI * 2.0 / spray + jitter * 0.75 + seedBase);
            } else {
                float fan = ((k + 0.5f) / spray - 0.5f) * (1.55f + 1.15f * intensity);
                a = impactAngle + fan + jitter * 0.38f;
            }
            // Alternate fine fast mist specks with heavier slower droplets!
            boolean isMist = (k % 2 == 1) && spray >= 3;
            float sizeRand = frac(seedBase + (k + 3) * 0.381966f);
            float rad = isMist
                    ? (1.9f + 1.3f * sizeRand + 0.6f * intensity) * dp
                    : (3.2f + 2.2f * sizeRand + 1.4f * intensity) * dp;
            float launch = (85f + 265f * intensity) * dp
                    * (isMist ? (1.18f + 0.25f * sizeRand) : (0.72f + 0.32f * sizeRand));
            float spawnR = br[idx] * (centerTap ? 0.80f : 0.90f);
            satX[s] = bx[idx] + (float) Math.cos(a) * spawnR;
            satY[s] = by[idx] + (float) Math.sin(a) * spawnR;
            satVx[s] = (float) Math.cos(a) * launch;
            satVy[s] = (float) Math.sin(a) * launch - (35f + 95f * intensity) * dp; // crisp upward pop!
            satTargetR[s] = rad;
            satR[s] = Math.max(0.8f * dp, rad * 0.45f);
            satAge[s] = 0f;
            satGravity[s] = isMist ? 0.75f : 1.15f;
            satParent[s] = idx;
        }

        // Expanding capillary crown flash at exact impact point.
        crownX = x;
        crownY = y;
        crownLife = 1f;
        crownMaxR = (14f + 30f * intensity) * dp;
        crownStrength = 0.26f + 0.64f * intensity;

        triggerRipple(x, y, 0.08f + 0.24f * intensity);
        sloshVel = clamp(sloshVel + (x < bx[idx] ? 1f : -1f) * (95f + 230f * intensity), -380f, 380f);
        if (intensity > 0.42f) {
            sheen = -0.35f;
        }
        launchPearlBurst();
        ensureAnimating();
    }

    private void triggerRipple(float x, float y, float amp) {
        // Shift active ripple into slot 2 so rapid clicks create interfering overlapping rings!
        if (ripAmp > 0.025f) {
            ripX2 = ripX;
            ripY2 = ripY;
            ripAmp2 = ripAmp * 0.88f;
            ripAge2 = ripAge;
        }
        ripX = x;
        ripY = y;
        ripAmp = amp;
        ripAge = 0f;
        waveRipple = Math.max(waveRipple, clamp(amp * 3.8f, 0.35f, 1.15f));
    }

    private void launchPearlBurst() {
        for (int i = 0; i < PEARL_COUNT; ++i) {
            if (i % 2 == 0) {
                pearlBurst[i] = 1f;
                pearlY[i] = frac(i * 0.27f) * 0.24f;
                pearlX[i] = ((i / (float) PEARL_COUNT) * 2f - 1f) * 0.56f;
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
        postInvalidateOnAnimation();
    }

    private void step(long nowMs) {
        float dt = lastFrameMs == 0 ? 0f : Math.min(0.032f, (nowMs - lastFrameMs) / 1000f);
        lastFrameMs = nowMs;
        if (dt <= 0f) {
            return;
        }
        phase = (phase + dt) % 6283.185f;

        // Smooth level fill (tracks live file transfer when active, otherwise Mac battery).
        boolean showTransfer = activeTransfer != null && (!activeTransfer.finished || transferHold > 0f);
        if (activeTransfer != null && activeTransfer.finished && transferHold > 0f) {
            transferHold = Math.max(0f, transferHold - dt);
            if (transferHold <= 0f) {
                activeTransfer = null;
                showTransfer = false;
                if (animated) {
                    sheen = -0.35f;
                    bwob[primaryIdx] = Math.max(bwob[primaryIdx], 0.45f);
                }
            }
        }
        float targetLevel;
        if (showTransfer) {
            if (transferProgress >= 0f) {
                targetLevel = transferProgress;
            } else {
                // Indeterminate chunked transfer gently breathes around mid-fill.
                targetLevel = 0.50f + 0.12f * (float) Math.sin(phase * 2.4f);
            }
        } else {
            targetLevel = level / 100f;
        }
        if (fillDelay > 0f && !showTransfer) {
            fillDelay = Math.max(0f, fillDelay - dt);
        } else {
            float rate = showTransfer ? 7.5f : (Math.abs(targetLevel - shown) > 0.15f ? 3.1f : 4.2f);
            shown += (targetLevel - shown) * (1f - (float) Math.exp(-rate * dt));
            if (Math.abs(targetLevel - shown) < 0.0008f) {
                shown = targetLevel;
            }
        }

        // Smooth audio & thermal envelope tracking (only genuine live RMS, no fake wobble when idle/paused).
        float desiredAudio = 0f;
        if (audioLive) {
            desiredAudio = audioTarget;
            audioTarget *= (float) Math.exp(-dt * 2.2f);
            if (audioTarget < 0.04f) {
                audioTarget = 0f;
            }
        }
        float aRate = desiredAudio > audioSmooth ? 12f : 5.0f;
        audioSmooth += (desiredAudio - audioSmooth) * (1f - (float) Math.exp(-aRate * dt));
        if (audioSmooth < 0.004f) {
            audioSmooth = 0f;
        }
        heatMix += (heatTarget - heatMix) * (1f - (float) Math.exp(-1.8f * dt));

        float ck = 1f - (float) Math.exp(-4.8f * dt);
        emeraldMix += ((pluggedIn ? 1f : 0f) - emeraldMix) * ck;
        rubyMix += (((!pluggedIn && level <= 20) || (showTransfer && activeTransfer.failed) ? 1f : 0f) - rubyMix) * ck;
        chargingFlow += ((charging && !showTransfer ? 1f : 0f) - chargingFlow) * ck;
        fullGlow += ((pluggedIn && level >= 100 && !showTransfer ? 1f : 0f) - fullGlow) * ck;
        transferMix += ((showTransfer ? 1f : 0f) - transferMix) * (1f - (float) Math.exp(-6.0f * dt));
        accentColor = blendAccent();
        stepWaves(dt);

        // Gravity tilt + subtle audio-beat & thermal wave sway.
        float tilt = clamp(leaves.leanX() * 20f, -18f, 18f);
        if (Math.abs(tilt - lastTiltTarget) > 0.3f) {
            sloshVel += (tilt - lastTiltTarget) * 2.0f;
            lastTiltTarget = tilt;
        }
        float audioTilt = audioSmooth * (float) Math.sin(phase * 6.4f) * 3.8f;
        float heatTilt = heatMix * (float) Math.sin(phase * 4.3f) * 2.1f;
        float targetAngle = tilt + (float) Math.sin(phase * 0.9f) * 1.15f + audioTilt + heatTilt;

        // 4x sub-stepped symplectic Euler physics — zero jitter across 60/90/120Hz!
        int steps = 4;
        float h = dt / steps;
        for (int s = 0; s < steps; ++s) {
            sloshVel += ((targetAngle - sloshAngle) * 26f - sloshVel * 3.8f) * h;
            sloshAngle += sloshVel * h;
            stepBlobs(h);
            stepSatellites(h);
            stepReadout(h);
        }
        sloshAngle = clamp(sloshAngle, -28f, 28f);

        // Smooth decay of transient visual effects.
        for (int i = 0; i < MAX_BLOBS; ++i) {
            if (bCutCd[i] > 0f) {
                bCutCd[i] = Math.max(0f, bCutCd[i] - dt);
            }
            bwob[i] *= (float) Math.exp(-2.0f * dt);
        }
        waveRipple *= (float) Math.exp(-1.9f * dt);
        if (ripAmp > 0.001f) {
            ripAge += dt;
            ripAmp *= (float) Math.exp(-2.3f * dt);
            if (ripAmp < 0.003f) {
                ripAmp = 0f;
            }
        }
        if (ripAmp2 > 0.001f) {
            ripAge2 += dt;
            ripAmp2 *= (float) Math.exp(-2.5f * dt);
            if (ripAmp2 < 0.003f) {
                ripAmp2 = 0f;
            }
        }
        if (crownLife > 0f) {
            crownLife = Math.max(0f, crownLife - dt * 3.8f);
        }
        if (tapCombo > 0.002f) {
            tapCombo *= (float) Math.exp(-1.15f * dt);
        }
        for (int i = 0; i < MAX_SLASHES; ++i) {
            if (slLife[i] > 0f) {
                slLife[i] = Math.max(0f, slLife[i] - dt * 2.9f);
            }
        }
        if (sheen < 1.55f) {
            sheen += dt * 1.12f;
        } else {
            sheenCooldown -= dt;
            if (sheenCooldown <= 0f) {
                sheen = -0.4f;
                sheenCooldown = pluggedIn && level >= 100 ? 4.8f : 8.2f;
            }
        }
        if (chargingFlow > 0.01f) {
            cometAng = (cometAng + dt * 2.15f) % (float) (Math.PI * 2.0);
        }

        // Micro-pearls inside primary blob (directional during file transfers, livelier with audio/heat!).
        float activePearls = 5f + Math.max(Math.max(chargingFlow, transferMix * 0.85f), Math.max(heatMix * 0.7f, audioSmooth * 0.65f))
                * (PEARL_COUNT - 5f);
        boolean receivingFlow = transferMix > 0.35f && activeTransfer != null && !activeTransfer.sending;
        for (int i = 0; i < PEARL_COUNT; ++i) {
            boolean burst = pearlBurst[i] > 0.02f;
            if (burst) {
                pearlBurst[i] = Math.max(0f, pearlBurst[i] - dt * 0.65f);
            }
            if (i < activePearls || burst) {
                float speedBoost = burst ? 2.1f
                        : (0.55f + 0.90f * chargingFlow + 1.05f * heatMix + 0.95f * audioSmooth + 1.15f * transferMix);
                if (receivingFlow && !burst) {
                    pearlY[i] -= pearlSpeed[i] * speedBoost * dt;
                    if (pearlY[i] <= 0f) {
                        pearlY[i] = 1f;
                        pearlX[i] = (frac((i + 1) * 0.6180339f + phase * 0.17f) * 2f - 1f) * 0.70f;
                    }
                } else {
                    pearlY[i] += pearlSpeed[i] * speedBoost * dt;
                    if (pearlY[i] >= 1f) {
                        pearlY[i] = 0f;
                        pearlX[i] = (frac((i + 1) * 0.6180339f + phase * 0.17f) * 2f - 1f) * 0.70f;
                    }
                }
            }
        }
    }

    private void stepBlobs(float dt) {
        int count = activeCount();
        float w = Math.max(1f, getWidth());
        float h = Math.max(1f, getHeight());
        float maxY = Math.max(restY + 24f * dp, h - 86f * dp);
        float pad = 12f * dp;

        // Dewdrop reveal spring on initial connect.
        if (count == 1 && (reveal < 0.999f || Math.abs(revealVel) > 0.002f)) {
            revealVel += ((1f - reveal) * 110f - revealVel * 12f) * dt;
            reveal += revealVel * dt;
            bTargetR[0] = baseR;
            br[0] = Math.max(2f * dp, baseR * Math.max(0.06f, reveal));
        } else {
            // Smooth critically-damped radius springs for EVERY blob (eliminates 1-frame size snaps!).
            for (int i = 0; i < MAX_BLOBS; ++i) {
                if (!bActive[i]) {
                    continue;
                }
                brVel[i] += ((bTargetR[i] - br[i]) * 145f - brVel[i] * 14f) * dt;
                br[i] = Math.max(3f * dp, br[i] + brVel[i] * dt);
            }
        }

        // Smooth directional stretch relaxation.
        for (int i = 0; i < MAX_BLOBS; ++i) {
            if (!bActive[i] || (i == grabbedIdx && !sliceMode)) {
                continue;
            }
            bstVx[i] += (-bstX[i] * 125f - bstVx[i] * 11.5f) * dt;
            bstX[i] += bstVx[i] * dt;
            bstVy[i] += (-bstY[i] * 125f - bstVy[i] * 11.5f) * dt;
            bstY[i] += bstVy[i] * dt;
        }

        if (count == 1) {
            int i = primaryIdx;
            if (bActive[i] && (i != grabbedIdx || sliceMode)) {
                float gx = restX + leaves.leanX() * 8f * dp;
                float gy = restY + leaves.leanY() * 5f * dp;
                bvx[i] += ((gx - bx[i]) * 44f - bvx[i] * 7.4f) * dt;
                bvy[i] += ((gy - by[i]) * 44f - bvy[i] * 7.4f) * dt;
                bx[i] += bvx[i] * dt;
                by[i] += bvy[i] * dt;
            }
            merging = false;
            quietTimer = 0f;
            sminK += (14f * dp - sminK) * Math.min(1f, dt * 8f);
            return;
        }

        // Multi-blob lifecycle: playful float -> cascading magnetic coalescence!
        if (grabbedIdx < 0 || sliceMode) {
            quietTimer += dt;
        }
        if (quietTimer > 1.35f) {
            merging = true;
        }
        float desiredK = merging ? 28f * dp : sminTargetK;
        sminK += (desiredK - sminK) * Math.min(1f, dt * (merging ? 6f : 9f));

        // Pairwise separation (early) or magnetic meniscus attraction + seamless coalescence!
        for (int i = 0; i < MAX_BLOBS; ++i) {
            if (!bActive[i]) {
                continue;
            }
            if (!merging) {
                float drag = (float) Math.exp(-2.8f * dt);
                bvx[i] *= drag;
                bvy[i] *= drag;
                // Soft sky centering tether so rapid multi-cuts stay nicely composed.
                float anchorX = wide ? restX : w * 0.54f;
                bvx[i] += (anchorX - bx[i]) * 1.9f * dt;
                bvy[i] += (restY - by[i]) * 1.8f * dt;
            } else {
                float drag = (float) Math.exp(-4.0f * dt);
                bvx[i] *= drag;
                bvy[i] *= drag;
                bvx[i] += (restX - bx[i]) * 14f * dt;
                bvy[i] += (restY - by[i]) * 14f * dt;
            }

            for (int j = i + 1; j < MAX_BLOBS; ++j) {
                if (!bActive[j]) {
                    continue;
                }
                float dx = bx[j] - bx[i];
                float dy = by[j] - by[i];
                float dist = Math.max(0.5f, (float) Math.hypot(dx, dy));
                float ux = dx / dist;
                float uy = dy / dist;
                float rSum = br[i] + br[j];

                if (!merging) {
                    // Slight hydrophobic cushion right after cut so halves visibly stay distinct.
                    if (dist < rSum * 0.96f && (bCutCd[i] > 0f || bCutCd[j] > 0f)) {
                        float push = (rSum * 0.96f - dist) * 18f;
                        bvx[i] -= ux * push * dt;
                        bvy[i] -= uy * push * dt;
                        bvx[j] += ux * push * dt;
                        bvy[j] += uy * push * dt;
                    }
                } else {
                    // Strong surface-tension snap pull when droplets approach each other!
                    float pull = dist < rSum * 1.25f ? 380f * dp : 125f * dp;
                    bvx[i] += ux * pull * dt;
                    bvy[i] += uy * pull * dt;
                    bvx[j] -= ux * pull * dt;
                    bvy[j] -= uy * pull * dt;

                    // Merge at deep overlap where smin has already visually fused both drops (ZERO pop!).
                    if (dist < rSum * 0.56f) {
                        mergePair(i, j, ux, uy);
                        return;
                    }
                }
            }
        }

        // Integrate + soft elastic glass screen walls.
        for (int i = 0; i < MAX_BLOBS; ++i) {
            if (!bActive[i]) {
                continue;
            }
            bx[i] += bvx[i] * dt;
            by[i] += bvy[i] * dt;
            float r = br[i];
            if (bx[i] < r + pad) {
                bx[i] = r + pad;
                bvx[i] = Math.abs(bvx[i]) * 0.60f;
                bstX[i] = -0.35f;
                bwob[i] = Math.max(bwob[i], 0.45f);
            }
            if (bx[i] > w - r - pad) {
                bx[i] = w - r - pad;
                bvx[i] = -Math.abs(bvx[i]) * 0.60f;
                bstX[i] = 0.35f;
                bwob[i] = Math.max(bwob[i], 0.45f);
            }
            if (by[i] < r + pad) {
                by[i] = r + pad;
                bvy[i] = Math.abs(bvy[i]) * 0.60f;
                bstY[i] = -0.35f;
                bwob[i] = Math.max(bwob[i], 0.45f);
            }
            if (by[i] > maxY - r) {
                by[i] = maxY - r;
                bvy[i] = -Math.abs(bvy[i]) * 0.60f;
                bstY[i] = 0.35f;
                bwob[i] = Math.max(bwob[i], 0.45f);
            }
        }
    }

    private void mergePair(int a, int b, float ux, float uy) {
        // Survivor is the larger blob (or primaryIdx if involved).
        int keep = (b == primaryIdx || (a != primaryIdx && bTargetR[b] > bTargetR[a])) ? b : a;
        int absorb = (keep == a) ? b : a;
        float mKeep = bTargetR[keep] * bTargetR[keep];
        float mAbs = bTargetR[absorb] * bTargetR[absorb];
        float total = mKeep + mAbs;

        float midX = (bx[keep] * mKeep + bx[absorb] * mAbs) / total;
        float midY = (by[keep] * mKeep + by[absorb] * mAbs) / total;
        bvx[keep] = (bvx[keep] * mKeep + bvx[absorb] * mAbs) / total;
        bvy[keep] = (bvy[keep] * mKeep + bvy[absorb] * mAbs) / total;
        bx[keep] = midX;
        by[keep] = midY;
        float newR = (float) Math.sqrt(total);
        // Smooth volume swell from current rendered radius -> newR with bouncy overshoot (ZERO snap!).
        bTargetR[keep] = Math.min(baseR, newR);
        brVel[keep] += 135f * dp;
        bActive[absorb] = false;
        br[absorb] = 0f;
        bTargetR[absorb] = 0f;

        // Re-home any satellite pointing at the absorbed blob.
        for (int s = 0; s < MAX_SATS; ++s) {
            if (satParent[s] == absorb) {
                satParent[s] = keep;
            }
        }

        // Coalescence squash-and-stretch along the collision axis + ripple wave!
        bstX[keep] = -ux * 0.78f;
        bstY[keep] = -uy * 0.78f;
        bstVx[keep] = ux * 4.4f;
        bstVy[keep] = uy * 4.4f;
        bwob[keep] = 1.0f;
        triggerRipple(midX, midY, 0.22f);
        sheen = -0.35f;
        launchPearlBurst();

        // Update primary index to the largest remaining active blob.
        primaryIdx = keep;
        for (int i = 0; i < MAX_BLOBS; ++i) {
            if (bActive[i] && bTargetR[i] > bTargetR[primaryIdx]) {
                primaryIdx = i;
            }
        }
    }

    private void stepSatellites(float dt) {
        for (int i = 0; i < MAX_SATS; ++i) {
            if (satTargetR[i] <= 0.01f && satR[i] <= 0.35f) {
                satR[i] = 0f;
                continue;
            }
            satAge[i] += dt;
            int p = satParent[i];
            if (!bActive[p]) {
                p = primaryIdx;
                satParent[i] = p;
            }
            float dx = bx[p] - satX[i];
            float dy = by[p] - satY[i];
            float dist = Math.max(0.5f, (float) Math.hypot(dx, dy));
            float pull = satAge[i] > 0.26f ? 420f * dp : 22f * dp;
            satVx[i] += (dx / dist) * pull * dt;
            satVy[i] += ((dy / dist) * pull + (satAge[i] < 0.30f ? 280f * dp * satGravity[i] : 0f)) * dt;
            float drag = (float) Math.exp(-3.2f * dt);
            satVx[i] *= drag;
            satVy[i] *= drag;
            satX[i] += satVx[i] * dt;
            satY[i] += satVy[i] * dt;

            // Smooth pop-in and smooth melt-into-parent shrink (ZERO 1-frame vanish!).
            if (satAge[i] > 0.28f && dist < br[p] + satTargetR[i] * 1.15f) {
                float melt = clamp((dist - br[p] * 0.65f) / Math.max(1f, br[p] * 0.35f + satTargetR[i] * 1.15f), 0f, 1f);
                satR[i] += (satTargetR[i] * melt - satR[i]) * Math.min(1f, dt * 18f);
                if (melt < 0.08f || dist < br[p] * 0.72f) {
                    float impactScale = clamp(satTargetR[i] / (5.5f * dp), 0.3f, 1.2f);
                    bwob[p] = Math.max(bwob[p], 0.18f + 0.26f * impactScale);
                    satTargetR[i] = 0f;
                    satR[i] = 0f;
                    satGravity[i] = 0f;
                }
            } else {
                satR[i] += (satTargetR[i] - satR[i]) * Math.min(1f, dt * 18f);
            }
        }
    }

    private void stepReadout(float dt) {
        if (!bActive[primaryIdx]) {
            return;
        }
        rdVx += ((bx[primaryIdx] - rdX) * 520f - rdVx * 34f) * dt;
        rdX += rdVx * dt;
        rdVy += ((by[primaryIdx] - rdY) * 520f - rdVy * 34f) * dt;
        rdY += rdVy * dt;
        // Keep readout safely centered inside the primary droplet even on violent whip slices.
        float dx = rdX - bx[primaryIdx];
        float dy = rdY - by[primaryIdx];
        float maxLag = Math.max(1f, br[primaryIdx] * 0.14f);
        float lag = (float) Math.hypot(dx, dy);
        if (lag > maxLag) {
            rdX = bx[primaryIdx] + (dx / lag) * maxLag;
            rdY = by[primaryIdx] + (dy / lag) * maxLag;
        }
        rdRVel += ((br[primaryIdx] - rdR) * 240f - rdRVel * 22f) * dt;
        rdR += rdRVel * dt;
        rdScale = baseR > 1f ? clamp(rdR / baseR, 0.48f, 1.12f) : 1f;
        float capTarget = activeCount() == 1 ? 1f : 0f;
        capAlpha += (capTarget - capAlpha) * Math.min(1f, dt * 8f);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (level < 0 || baseR <= 0f) {
            return;
        }
        if (animated && running) {
            step(SystemClock.uptimeMillis());
        }

        float clampedFill = clamp(shown, 0f, 1f);
        float pR = Math.max(4f * dp, br[primaryIdx]);
        float pX = bx[primaryIdx];
        float pY = by[primaryIdx];
        float baseY = pY + pR - 2f * pR * clampedFill;
        if (level > 0 && level < 5 && fillDelay <= 0f) {
            baseY = Math.min(baseY, pY + pR - 6f * dp);
        }
        float edgeFade = (float) Math.sin(Math.PI * clampedFill);
        float ampBoost = Math.min(5.8f * dp,
                Math.abs(sloshVel) * 0.011f * dp + waveRipple * 2.8f * dp + audioSmooth * 2.6f * dp + heatMix * 1.9f * dp);
        float amp = (1.9f * dp + ampBoost) * (0.25f + 0.75f * edgeFade)
                * (clampedFill > 0.008f && clampedFill < 0.992f ? 1f : 0f);
        float slope = (float) Math.tan(Math.toRadians(sloshAngle * (0.2f + 0.8f * edgeFade)));
        float freq1 = 0.058f / dp;
        float freq2 = 0.125f / dp;
        float phase1 = wave1;
        float phase2 = 1.3f - wave2;

        Bitmap blurred = leaves.getBlurred();
        if (blurred != null && blurred != cachedBlurred) {
            cachedBlurred = blurred;
            backShader = new BitmapShader(blurred, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP);
            if (Build.VERSION.SDK_INT >= 33) {
                backShader.setFilterMode(BitmapShader.FILTER_MODE_LINEAR);
            }
        }

        buildDropPath(dropPath, pX, pY, pR, bwob[primaryIdx], bstX[primaryIdx], bstY[primaryIdx],
                phase, Math.max(chargingFlow, rubyMix * 0.45f));
        buildWavePath(wavePath, pX, pY, pR, baseY, slope, amp, freq1, phase1, freq2, phase2);

        if (backShader != null && Build.VERSION.SDK_INT >= 33 && canvas.isHardwareAccelerated()) {
            drawShaderWater(canvas, clampedFill, slope, amp, freq1, phase1, freq2, phase2);
        } else {
            drawFallbackWater(canvas);
        }

        // Micro-pearls & smoothly-tracked split-wave typography ride inside the primary drop.
        canvas.save();
        canvas.clipPath(dropPath);

        canvas.save();
        canvas.clipPath(wavePath);
        drawPearls(canvas, pX, pY, pR, baseY, slope, clampedFill);
        canvas.restore();

        // Never overlap dry ink and submerged white (prevents muddy gray during capAlpha fades!).
        canvas.save();
        canvas.clipOutPath(wavePath);
        drawReadout(canvas, Palette.INK, accentColor, false);
        canvas.restore();
        canvas.save();
        canvas.clipPath(wavePath);
        drawReadout(canvas, Color.WHITE, Color.WHITE, true);
        canvas.restore();
        canvas.restore();

        // Expanding capillary crown flash ring right at the click point!
        if (crownLife > 0.01f) {
            float ease = 1f - (1f - crownLife) * (1f - crownLife);
            float cr = (4f * dp) + (1f - ease) * crownMaxR;
            stroke.setShader(null);
            stroke.setStrokeWidth((0.9f + 2.1f * crownLife) * dp);
            stroke.setColor(withAlpha(blendState(0xffc9e7ff, 0xffb8fff0, 0xffffd1da),
                    Math.round(crownLife * crownStrength * 145f)));
            canvas.drawCircle(crownX, crownY, cr, stroke);
            stroke.setStrokeWidth(0.9f * dp);
            stroke.setColor(withAlpha(Color.WHITE, Math.round(crownLife * crownStrength * 205f)));
            canvas.drawCircle(crownX, crownY, cr, stroke);
        }

        // Combo slash gleams fading cleanly along each cut vector.
        for (int i = 0; i < MAX_SLASHES; ++i) {
            float life = slLife[i];
            if (life <= 0.01f) {
                continue;
            }
            stroke.setShader(null);
            stroke.setStrokeWidth(slWidth[i] * (0.4f + 0.9f * life));
            stroke.setColor(withAlpha(blendState(0xffa8d8ff, 0xff9dffe9, 0xffffc0cb),
                    Math.round(life * 140f)));
            canvas.drawLine(slX0[i], slY0[i], slX1[i], slY1[i], stroke);
            stroke.setStrokeWidth(Math.max(0.8f * dp, slWidth[i] * 0.34f));
            stroke.setColor(withAlpha(Color.WHITE, Math.round(life * 230f)));
            canvas.drawLine(slX0[i], slY0[i], slX1[i], slY1[i], stroke);
        }

        if (animated && running) {
            postInvalidateOnAnimation();
        }
    }

    /** The speeds follow the load, the sound and the charge of the Mac, as energy and heatBlend in the shader. */
    private void stepWaves(float dt) {
        float waveRate = 1f + audioSmooth * 0.85f + heatMix * 0.95f + transferMix * 0.45f;
        wave1 = LeavesView.advance(wave1, 1.95f * waveRate, dt);
        wave2 = LeavesView.advance(wave2, 1.45f * waveRate, dt);
        float energy = Math.max(Math.max(chargingFlow, rubyMix * 0.45f), Math.max(heatMix * 0.70f, transferMix * 0.60f));
        drop3 = LeavesView.advance(drop3, 0.9f + 0.35f * energy + 0.6f * heatMix, dt);
        drop2 = LeavesView.advance(drop2, 0.7f + 0.25f * energy, dt);
        pulsePhase = LeavesView.advance(pulsePhase, 2.4f + 1.8f * heatMix, dt);
        float u = clamp((heatMix - 0.45f) / 0.50f, 0f, 1f);
        float heatBlend = u * u * (3f - 2f * u) * 0.58f * (1f - transferMix);
        shimmerPhase = LeavesView.advance(shimmerPhase, 0.7f + 0.8f * heatBlend + 0.6f * audioSmooth, dt);
    }

    @TargetApi(33)
    private void drawShaderWater(Canvas canvas, float clampedFill, float slope, float amp,
                                 float freq1, float phase1, float freq2, float phase2) {
        if (runtimeShader == null) {
            runtimeShader = new RuntimeShader(WATER_BLOB_SHADER);
        }
        getLocationOnScreen(here);
        leaves.getLocationOnScreen(there);
        RuntimeShader s = (RuntimeShader) runtimeShader;
        s.setInputShader("back", backShader);
        s.setFloatUniform("origin", here[0] - there[0], here[1] - there[1]);
        s.setFloatUniform("scale", LeavesView.SCALE);
        s.setFloatUniform("dp", dp);
        s.setFloatUniform("time", phase);
        s.setFloatUniform("drop3", drop3);
        s.setFloatUniform("drop2", drop2);
        s.setFloatUniform("pulsePhase", pulsePhase);
        s.setFloatUniform("shimmerPhase", shimmerPhase);
        s.setFloatUniform("fill", clampedFill);
        s.setFloatUniform("slope", slope);
        s.setFloatUniform("amp", amp);
        s.setFloatUniform("phase1", phase1);
        s.setFloatUniform("phase2", phase2);
        s.setFloatUniform("freq1", freq1);
        s.setFloatUniform("freq2", freq2);
        s.setFloatUniform("refR", Math.max(12f * dp, baseR));
        s.setFloatUniform("b0", bx[0], by[0], bActive[0] ? br[0] : 0f, bwob[0]);
        s.setFloatUniform("b1", bx[1], by[1], bActive[1] ? br[1] : 0f, bwob[1]);
        s.setFloatUniform("b2", bx[2], by[2], bActive[2] ? br[2] : 0f, bwob[2]);
        s.setFloatUniform("b3", bx[3], by[3], bActive[3] ? br[3] : 0f, bwob[3]);
        s.setFloatUniform("b4", bx[4], by[4], bActive[4] ? br[4] : 0f, bwob[4]);
        s.setFloatUniform("b5", bx[5], by[5], bActive[5] ? br[5] : 0f, bwob[5]);
        s.setFloatUniform("st0", bstX[0], bstY[0]);
        s.setFloatUniform("st1", bstX[1], bstY[1]);
        s.setFloatUniform("st2", bstX[2], bstY[2]);
        s.setFloatUniform("st3", bstX[3], bstY[3]);
        s.setFloatUniform("st4", bstX[4], bstY[4]);
        s.setFloatUniform("st5", bstX[5], bstY[5]);
        s.setFloatUniform("s0", satX[0], satY[0], satR[0], 0f);
        s.setFloatUniform("s1", satX[1], satY[1], satR[1], 0f);
        s.setFloatUniform("s2", satX[2], satY[2], satR[2], 0f);
        s.setFloatUniform("s3", satX[3], satY[3], satR[3], 0f);
        s.setFloatUniform("s4", satX[4], satY[4], satR[4], 0f);
        s.setFloatUniform("s5", satX[5], satY[5], satR[5], 0f);
        s.setFloatUniform("sminK", activeCount() > 1 ? sminK : 0f);
        s.setFloatUniform("satK", 5.0f * dp);
        s.setFloatUniform("lean", leaves.leanX(), leaves.leanY());
        s.setFloatUniform("ripOrigin", ripX, ripY);
        s.setFloatUniform("ripAmp", ripAmp);
        s.setFloatUniform("ripAge", ripAge);
        s.setFloatUniform("ripOrigin2", ripX2, ripY2);
        s.setFloatUniform("ripAmp2", ripAmp2);
        s.setFloatUniform("ripAge2", ripAge2);
        s.setFloatUniform("emerald", emeraldMix);
        s.setFloatUniform("ruby", rubyMix);
        s.setFloatUniform("chargeFlow", chargingFlow);
        s.setFloatUniform("fullGlow", fullGlow);
        s.setFloatUniform("audio", audioSmooth);
        s.setFloatUniform("heat", heatMix);
        s.setFloatUniform("transfer", transferMix);
        s.setFloatUniform("cometAng", cometAng);
        s.setFloatUniform("sheen", sheen);
        s.setFloatUniform("primaryCenter", bx[primaryIdx], by[primaryIdx]);
        boolean hasSplit = activeCount() > 1;
        if (!hasSplit) {
            for (int i = 0; i < MAX_SATS; ++i) {
                if (satR[i] > 0.4f) {
                    hasSplit = true;
                    break;
                }
            }
        }
        s.setFloatUniform("splitActive", hasSplit ? 1f : 0f);
        shaderPaint.setAlpha(255);
        shaderPaint.setShader(s);
        // Tight bounding rect around only active blobs + satellites (6-7x fewer GPU pixels at rest!).
        float pad = 26f * dp;
        float minX = bx[primaryIdx] - br[primaryIdx] - pad;
        float minY = by[primaryIdx] - br[primaryIdx] - pad;
        float maxX = bx[primaryIdx] + br[primaryIdx] + pad;
        float maxY = by[primaryIdx] + br[primaryIdx] + pad;
        if (hasSplit) {
            for (int i = 0; i < MAX_BLOBS; ++i) {
                if (!bActive[i]) {
                    continue;
                }
                minX = Math.min(minX, bx[i] - br[i] - pad);
                minY = Math.min(minY, by[i] - br[i] - pad);
                maxX = Math.max(maxX, bx[i] + br[i] + pad);
                maxY = Math.max(maxY, by[i] + br[i] + pad);
            }
            for (int i = 0; i < MAX_SATS; ++i) {
                if (satR[i] <= 0.4f) {
                    continue;
                }
                minX = Math.min(minX, satX[i] - satR[i] - pad);
                minY = Math.min(minY, satY[i] - satR[i] - pad);
                maxX = Math.max(maxX, satX[i] + satR[i] + pad);
                maxY = Math.max(maxY, satY[i] + satR[i] + pad);
            }
        }
        canvas.drawRect(Math.max(0f, minX), Math.max(0f, minY),
                Math.min(getWidth(), maxX), Math.min(getHeight(), maxY), shaderPaint);
    }

    private void drawFallbackWater(Canvas canvas) {
        fill.setStyle(Paint.Style.FILL);
        for (int i = 0; i < MAX_BLOBS; ++i) {
            if (!bActive[i]) {
                continue;
            }
            fill.setShader(null);
            fill.setColor(withAlpha(accentColor, 42));
            canvas.drawCircle(bx[i], by[i] + 6f * dp, br[i], fill);
            fill.setAlpha(255);
            fill.setShader(new LinearGradient(0, by[i] - br[i], 0, by[i] + br[i],
                    blendState(0xff2475ff, 0xff05ad97, 0xffeb385b),
                    blendState(0xff0a29ad, 0xff055770, 0xff8a1233), Shader.TileMode.CLAMP));
            canvas.drawCircle(bx[i], by[i], br[i], fill);
            fill.setAlpha(255);
            fill.setShader(new RadialGradient(bx[i] - br[i] * 0.34f, by[i] - br[i] * 0.42f, br[i] * 0.65f,
                    new int[]{0x80ffffff, 0x00ffffff}, null, Shader.TileMode.CLAMP));
            canvas.drawCircle(bx[i], by[i], br[i], fill);
        }
        fill.setShader(null);
    }

    private void buildDropPath(Path path, float cx, float cy, float r, float wob,
                               float sx, float sy, float t, float energy) {
        path.rewind();
        int steps = 52;
        float rf = clamp((float) Math.sqrt(Math.max(0.1f, baseR / Math.max(8f * dp, r))), 0.85f, 2.1f);
        float stLen = (float) Math.hypot(sx, sy);
        for (int i = 0; i <= steps; ++i) {
            float ang = (float) (i * Math.PI * 2.0 / steps);
            float h = (0.015f + 0.009f * energy) * (float) Math.sin(3.0 * ang + rf * drop3)
                    + (0.011f + 0.006f * energy) * (float) Math.cos(2.0 * ang - rf * drop2)
                    + wob * (0.075f * (float) Math.cos(2.0 * ang - t * rf * 13.5f)
                    + 0.032f * (float) Math.sin(3.0 * ang + t * rf * 17.5f));
            float ca = (float) Math.cos(ang);
            float sa = (float) Math.sin(ang);
            float elong = stLen > 0.001f ? (ca * sx + sa * sy) / stLen : 0f;
            float stretch = (elong * elong - 0.5f) * Math.min(stLen, 1.15f) * 0.28f + (ca * sx + sa * sy) * 0.08f;
            float rad = r * (1.0f + h + stretch);
            float px = cx + ca * rad;
            float py = cy + sa * rad;
            if (i == 0) {
                path.moveTo(px, py);
            } else {
                path.lineTo(px, py);
            }
        }
        path.close();
    }

    private void buildWavePath(Path path, float cx, float cy, float r, float baseY, float slope, float amp,
                               float freq1, float phase1, float freq2, float phase2) {
        path.rewind();
        float span = r * 1.45f;
        float left = cx - span;
        float right = cx + span;
        float step = (right - left) / WAVE_SAMPLES;
        for (int i = 0; i <= WAVE_SAMPLES; ++i) {
            float x = left + i * step;
            float dx = x - cx;
            float y = baseY + dx * slope
                    + amp * (float) Math.sin(dx * freq1 + phase1)
                    + amp * 0.34f * (float) Math.sin(dx * freq2 + phase2);
            if (i == 0) {
                path.moveTo(x, y);
            } else {
                path.lineTo(x, y);
            }
        }
        float bottom = cy + r * 1.5f;
        path.lineTo(right, bottom);
        path.lineTo(left, bottom);
        path.close();
    }

    private void drawPearls(Canvas canvas, float cx, float cy, float r, float baseY, float slope, float clampedFill) {
        if (clampedFill < 0.06f) {
            return;
        }
        float active = 5f + chargingFlow * (PEARL_COUNT - 5f);
        float bottomY = cy + r * 1.05f;
        fill.setShader(null);
        fill.setStyle(Paint.Style.FILL);
        stroke.setShader(null);
        stroke.setStrokeWidth(0.75f * dp);

        for (int i = 0; i < PEARL_COUNT; ++i) {
            boolean burst = pearlBurst[i] > 0.02f;
            if (i >= active && !burst) {
                continue;
            }
            float vis = burst ? Math.max(0.55f, pearlBurst[i])
                    : Math.min(1f, active - i) * (0.48f + 0.52f * chargingFlow);
            // Keep subtle pearls strictly near the outer flanks/lower rim so digits stay crystal clear!
            float rawX = pearlX[i];
            float flankX = Math.abs(rawX) < 0.36f ? (rawX < 0f ? -0.44f : 0.44f) : rawX;
            float bx = cx + flankX * r * 0.85f
                    + (float) Math.sin(phase * 1.9f + pearlPhase[i]) * 1.8f * dp;
            float surfaceY = baseY + (bx - cx) * slope;
            float by = bottomY - pearlY[i] * Math.max(0f, bottomY - surfaceY);
            float fadeTop = Math.min(1f, Math.max(0f, (by - surfaceY) / (7f * dp)));
            float fadeBot = Math.min(1f, Math.max(0f, (bottomY - by) / (8f * dp)));
            float alpha = vis * fadeTop * fadeBot * (burst ? 0.85f : 0.55f);
            if (alpha < 0.04f) {
                continue;
            }
            float pr = pearlR[i] * dp * (0.85f + 0.25f * chargingFlow);
            fill.setColor(withAlpha(Color.WHITE, Math.round(alpha * 78f)));
            canvas.drawCircle(bx, by, pr, fill);
            stroke.setColor(withAlpha(Color.WHITE, Math.round(alpha * 165f)));
            canvas.drawCircle(bx, by, pr, stroke);
            fill.setColor(withAlpha(Color.WHITE, Math.round(alpha * 235f)));
            canvas.drawCircle(bx - pr * 0.3f, by - pr * 0.3f, Math.max(0.6f * dp, pr * 0.28f), fill);
        }
    }

    private void drawReadout(Canvas canvas, int textColor, int boltColor, boolean submerged) {
        boolean showTransfer = transferMix > 0.45f && activeTransfer != null;
        String numStr = showTransfer ? transferNumber : numberLabel;
        boolean showPct = !showTransfer || transferProgress >= 0f;
        String capStr;
        if (showTransfer) {
            capStr = transferCaption;
        } else if (heatMix >= 0.65f && !pluggedIn && minutes <= 0 && level > 20) {
            capStr = macThermal >= 2 ? "Mac hot · " + Math.round(macCpu * 100f) + "%" : "High load";
        } else {
            capStr = captionLabel;
        }
        float sc = rdScale * (numStr.length() > 3 ? 0.72f : 1f);
        numPaint.setTextSize(baseNumSize * sc);
        pctPaint.setTextSize(baseNumSize * 0.46f * sc);
        captionPaint.setTextSize(baseCapSize * rdScale);
        float maxCapW = Math.max(20f * dp, rdR * 1.46f);
        float capW = captionPaint.measureText(capStr);
        if (capW > maxCapW && capW > 0f) {
            captionPaint.setTextSize(captionPaint.getTextSize() * (maxCapW / capW));
        }

        float numW = numPaint.measureText(numStr);
        float pctW = showPct ? pctPaint.measureText("%") : 0f;
        float gap = showPct ? 1.9f * dp * sc : 0f;
        float startX = rdX - (numW + gap + pctW) / 2f;
        boolean hasGlyph = showTransfer || pluggedIn;
        float centerShift = hasGlyph ? 2.5f * dp * rdScale : -3.2f * dp * rdScale;
        Paint.FontMetrics fm = numPaint.getFontMetrics();
        float baseline = rdY + centerShift - (fm.ascent + fm.descent) / 2f;

        numPaint.setColor(textColor);
        canvas.drawText(numStr, startX, baseline, numPaint);
        if (showPct) {
            pctPaint.setColor(withAlpha(textColor, submerged ? 235 : 195));
            canvas.drawText("%", startX + numW + gap, baseline - 8.2f * dp * sc, pctPaint);
        }

        if (capAlpha > 0.04f) {
            captionPaint.setColor(withAlpha(textColor, Math.round((submerged ? 242 : 195) * capAlpha)));
            canvas.drawText(capStr, rdX, baseline + 15.5f * dp * rdScale, captionPaint);
        }

        if (showTransfer) {
            drawTransferArrow(canvas, rdX, rdY + centerShift - 24f * dp * rdScale, rdScale,
                    activeTransfer.sending, activeTransfer.failed, boltColor, submerged);
        } else if (pluggedIn) {
            float pulse = (charging && animated)
                    ? 0.92f + 0.16f * (0.5f + 0.5f * (float) Math.sin(phase * 3.4f))
                    : 0.92f;
            float boltScale = (charging ? 11.4f : 9.8f) * dp * rdScale * pulse;
            canvas.save();
            canvas.translate(rdX, rdY + centerShift - 25f * dp * rdScale);
            canvas.scale(boltScale, boltScale);
            fill.setShader(null);
            fill.setStyle(Paint.Style.FILL);
            fill.setColor(withAlpha(boltColor, submerged ? 245 : (charging ? 235 : 190)));
            canvas.drawPath(bolt, fill);
            canvas.restore();
        }
    }

    private void drawTransferArrow(Canvas canvas, float cx, float cy, float sc, boolean sending,
                                   boolean failed, int color, boolean submerged) {
        if (failed) {
            stroke.setShader(null);
            stroke.setStrokeWidth(1.9f * dp * sc);
            stroke.setColor(withAlpha(color, submerged ? 245 : 220));
            float r = 4.2f * dp * sc;
            canvas.drawLine(cx - r, cy - r, cx + r, cy + r, stroke);
            canvas.drawLine(cx + r, cy - r, cx - r, cy + r, stroke);
            return;
        }
        float bob = animated ? (float) Math.sin(phase * 5.2f) * 1.4f * dp * sc * (sending ? -1f : 1f) : 0f;
        float s = 5.4f * dp * sc;
        transferArrow.rewind();
        if (sending) {
            transferArrow.moveTo(cx, cy + bob - s);
            transferArrow.lineTo(cx - s * 0.8f, cy + bob - s * 0.15f);
            transferArrow.moveTo(cx, cy + bob - s);
            transferArrow.lineTo(cx + s * 0.8f, cy + bob - s * 0.15f);
            transferArrow.moveTo(cx, cy + bob - s);
            transferArrow.lineTo(cx, cy + bob + s * 0.9f);
        } else {
            transferArrow.moveTo(cx, cy + bob + s);
            transferArrow.lineTo(cx - s * 0.8f, cy + bob + s * 0.15f);
            transferArrow.moveTo(cx, cy + bob + s);
            transferArrow.lineTo(cx + s * 0.8f, cy + bob + s * 0.15f);
            transferArrow.moveTo(cx, cy + bob + s);
            transferArrow.lineTo(cx, cy + bob - s * 0.9f);
        }
        stroke.setShader(null);
        stroke.setStrokeWidth(1.9f * dp * sc);
        stroke.setColor(withAlpha(color, submerged ? 245 : 225));
        canvas.drawPath(transferArrow, stroke);
    }

    static float healthHeat(float cpu, int thermal) {
        float cpuHeat = clamp((cpu - 0.50f) / 0.45f, 0f, 1f);
        float thermalHeat = clamp(thermal / 3.0f, 0f, 1f);
        return Math.max(cpuHeat, thermalHeat);
    }

    static String formatSpeed(long bytesPerSec) {
        if (bytesPerSec <= 0) {
            return "";
        }
        if (bytesPerSec >= 1_000_000) {
            float mb = bytesPerSec / 1_000_000f;
            return (mb >= 10f ? String.valueOf(Math.round(mb)) : String.valueOf(Math.round(mb * 10f) / 10f)) + " MB/s";
        }
        long kb = Math.max(1L, Math.round(bytesPerSec / 1000f));
        return kb + " KB/s";
    }

    static String formatBytesCompact(long bytes) {
        if (bytes <= 0) {
            return "0";
        }
        if (bytes >= 1_000_000) {
            float mb = bytes / 1_000_000f;
            return (mb >= 10f ? String.valueOf(Math.round(mb)) : String.valueOf(Math.round(mb * 10f) / 10f)) + "M";
        }
        return Math.max(1L, Math.round(bytes / 1000f)) + "K";
    }

    static String transferCaption(LinkService.TransferSnapshot snapshot) {
        if (snapshot.failed) {
            return "Failed";
        }
        if (snapshot.finished) {
            return snapshot.sending ? "Sent" : "Saved";
        }
        String verb = snapshot.sending ? "Sending" : "Receiving";
        String speed = formatSpeed(snapshot.bytesPerSec);
        return speed.isEmpty() ? verb : verb + " · " + speed;
    }

    private int blendAccent() {
        int base = blendState(SAPPHIRE_ACCENT, EMERALD_ACCENT, RUBY_ACCENT);
        int warm = lerpArgb(base, 0xffe85a1f, heatMix * 0.62f * (1f - transferMix));
        return lerpArgb(warm, 0xff1666ff, transferMix);
    }

    private int blendState(int sapphire, int emerald, int ruby) {
        return lerpArgb(lerpArgb(sapphire, ruby, rubyMix), emerald, emeraldMix);
    }

    private static float segmentDistToPoint(float x0, float y0, float x1, float y1, float px, float py) {
        float vx = x1 - x0;
        float vy = y1 - y0;
        float wx = px - x0;
        float wy = py - y0;
        float lenSq = vx * vx + vy * vy;
        float t = lenSq > 0.001f ? clamp((wx * vx + wy * vy) / lenSq, 0f, 1f) : 0f;
        float cx = x0 + vx * t;
        float cy = y0 + vy * t;
        return (float) Math.hypot(px - cx, py - cy);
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
