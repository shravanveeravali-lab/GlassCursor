#pragma once

// Embedded HLSL shader for GlassCursor v3:
// - 4 materials: 0=Glass, 1=Metal, 2=Ink, 3=Clay
// - 10 shapes:   0=Arrow, 1=Hand, 2=I-Beam, 3=Search/Busy,
//                4=ResizeWE, 5=ResizeNS, 6=ResizeNWSE, 7=ResizeNESW,
//                8=Crosshair, 9=Move/All
// - Real-time refraction + adjustable frosted Liquid Glass blur
// - Click squish & expanding glass ripple ring
// - Optional orbiting search/loading glow ring
// - Optional floating contextual badge texture (t1)
// - Smooth global opacity for "Fade during videos"
static const char* g_CursorHLSL = R"HLSL(
cbuffer Constants : register(b0)
{
    float2 g_WindowSize;      // Overlay window size in pixels
    float2 g_HotspotUV;       // Cursor tip position inside overlay (0..1)
    float  g_Scale;           // Cursor scale factor (includes breathe + click squish)
    float  g_Time;            // Elapsed seconds
    float2 g_Tilt;            // (x=horizontal tilt, y=vertical lean)
    int    g_Material;        // 0=Glass, 1=Metal, 2=Ink, 3=Clay
    int    g_RefractionOn;    // 1 = bend captured desktop behind cursor
    float  g_RefractStrength; // Refraction intensity
    float  g_FrostedBlur;     // 0=crystal clear, 1=frosted glass blur
    float2 g_BgOriginUV;      // Top-left UV of overlay in desktop capture texture
    float2 g_BgSizeUV;        // Size UV of overlay in desktop capture texture
    int    g_Shape;           // 0..9
    int    g_SearchAnim;      // 1 = draw animated search/loading ring
    float  g_Opacity;         // 0..1 global fade (for Fade during videos)
    float  g_ClickRipple;     // 0..1 progress of click ripple (0 = inactive)
    int    g_ShowBadge;       // 1 = composite badge texture (t1)
    float  g_Pad0;
    float2 g_BadgeOriginUV;   // Top-left UV of badge in overlay
    float2 g_BadgeSizeUV;     // Size UV of badge in overlay
    float2 g_Pad1;
};

Texture2D    g_DesktopTex : register(t0);
Texture2D    g_BadgeTex   : register(t1);
SamplerState g_LinearSamp : register(s0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint id : SV_VertexID)
{
    VSOut o;
    o.uv  = float2((id << 1) & 2, id & 2);
    o.pos = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float sdRoundBox(float2 p, float2 b, float r)
{
    float2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float sdCapsule(float2 p, float2 a, float2 b, float r)
{
    float2 pa = p - a, ba = b - a;
    float h = saturate(dot(pa, ba) / dot(ba, ba));
    return length(pa - ba * h) - r;
}

float smin(float a, float b, float k)
{
    float h = saturate(0.5 + 0.5 * (b - a) / k);
    return lerp(b, a, h) - k * h * (1.0 - h);
}

float sdPolygon4(float2 p, float2 v[4])
{
    float d = dot(p - v[0], p - v[0]);
    float s = 1.0;
    [unroll]
    for (int i = 0, j = 3; i < 4; j = i, i++)
    {
        float2 e = v[j] - v[i];
        float2 w = p - v[i];
        float2 b = w - e * saturate(dot(w, e) / dot(e, e));
        d = min(d, dot(b, b));

        bool c1 = p.y >= v[i].y;
        bool c2 = p.y <  v[j].y;
        bool c3 = e.x * w.y > e.y * w.x;
        if ((c1 && c2 && c3) || (!c1 && !c2 && !c3))
            s = -s;
    }
    return s * sqrt(d);
}

// 0 = Rounded Dart Arrow (Glide silhouette)
float sdfArrow(float2 p)
{
    float2 poly[4];
    poly[0] = float2(0.05, 0.05);
    poly[1] = float2(0.24, 0.80);
    poly[2] = float2(0.39, 0.50);
    poly[3] = float2(0.75, 0.35);
    return sdPolygon4(p, poly) - 0.068;
}

// 1 = Rounded Pointer Hand
float sdfHand(float2 p)
{
    float dIndex = sdCapsule(p, float2(0.06, 0.08), float2(0.06, 0.44), 0.085);
    float dPalm  = sdRoundBox(p - float2(0.16, 0.54), float2(0.22, 0.22), 0.10);
    float dMid   = sdCapsule(p, float2(0.21, 0.30), float2(0.21, 0.46), 0.072);
    float dRing  = sdCapsule(p, float2(0.33, 0.33), float2(0.33, 0.48), 0.068);
    float dThumb = sdCapsule(p, float2(-0.10, 0.43), float2(0.03, 0.56), 0.078);
    float d = smin(dIndex, dPalm, 0.07);
    d = smin(d, dMid, 0.055);
    d = smin(d, dRing, 0.055);
    d = smin(d, dThumb, 0.065);
    return d;
}

// 2 = I-Beam
float sdfIBeam(float2 p)
{
    float stem = sdCapsule(p, float2(0.0, -0.34), float2(0.0, 0.34), 0.042);
    float top  = sdCapsule(p, float2(-0.15, -0.36), float2(0.15, -0.36), 0.038);
    float bot  = sdCapsule(p, float2(-0.15,  0.36), float2(0.15,  0.36), 0.038);
    return smin(smin(stem, top, 0.045), bot, 0.045);
}

// 3 = Magnifying-glass Search / Busy
float sdfSearch(float2 p)
{
    float2 orbit = float2(cos(g_Time * 2.8), sin(g_Time * 2.8)) * 0.04;
    float2 c = float2(0.24, 0.24) + orbit;
    float ring = abs(length(p - c) - 0.21) - 0.062;
    float handle = sdCapsule(p, c + float2(0.16, 0.16), c + float2(0.42, 0.42), 0.064);
    return smin(ring, handle, 0.035);
}

// Helper for double-headed resize arrows centered at (0,0)
float sdfDoubleArrow(float2 p)
{
    float bar = sdCapsule(p, float2(-0.30, 0.0), float2(0.30, 0.0), 0.045);
    float l1  = sdCapsule(p, float2(-0.36, 0.0), float2(-0.20, -0.14), 0.042);
    float l2  = sdCapsule(p, float2(-0.36, 0.0), float2(-0.20,  0.14), 0.042);
    float r1  = sdCapsule(p, float2( 0.36, 0.0), float2( 0.20, -0.14), 0.042);
    float r2  = sdCapsule(p, float2( 0.36, 0.0), float2( 0.20,  0.14), 0.042);
    return min(min(bar, min(l1, l2)), min(r1, r2));
}

float2 rot2(float2 p, float a)
{
    float c = cos(a), s = sin(a);
    return float2(c * p.x - s * p.y, s * p.x + c * p.y);
}

// 8 = Crosshair
float sdfCrosshair(float2 p)
{
    float h = sdCapsule(p, float2(-0.34, 0.0), float2(0.34, 0.0), 0.036);
    float v = sdCapsule(p, float2(0.0, -0.34), float2(0.0, 0.34), 0.036);
    return min(h, v);
}

// 9 = Move / All (4-way arrow)
float sdfMoveAll(float2 p)
{
    return min(sdfDoubleArrow(p), sdfDoubleArrow(rot2(p, 1.5707963)));
}

float cursorSDF(float2 p)
{
    if (g_Shape == 1) return sdfHand(p);
    if (g_Shape == 2) return sdfIBeam(p);
    if (g_Shape == 3) return sdfSearch(p);
    if (g_Shape == 4) return sdfDoubleArrow(p);
    if (g_Shape == 5) return sdfDoubleArrow(rot2(p, 1.5707963));
    if (g_Shape == 6) return sdfDoubleArrow(rot2(p, -0.7853981));
    if (g_Shape == 7) return sdfDoubleArrow(rot2(p,  0.7853981));
    if (g_Shape == 8) return sdfCrosshair(p);
    if (g_Shape == 9) return sdfMoveAll(p);
    return sdfArrow(p);
}

float2 calcNormal2D(float2 p)
{
    float e = 0.0028;
    float dx = cursorSDF(p + float2(e, 0.0)) - cursorSDF(p - float2(e, 0.0));
    float dy = cursorSDF(p + float2(0.0, e)) - cursorSDF(p - float2(0.0, e));
    float2 g = float2(dx, dy);
    return g / max(length(g), 1e-5);
}

// Sample desktop texture with optional 9-tap frosted glass blur
float3 sampleDesktopChannel(float2 uv, float blurRadius)
{
    if (blurRadius <= 0.0001)
        return g_DesktopTex.Sample(g_LinearSamp, saturate(uv)).rgb;

    float3 sum = g_DesktopTex.Sample(g_LinearSamp, saturate(uv)).rgb * 0.24;
    float2 o1 = float2(blurRadius, 0.0);
    float2 o2 = float2(0.0, blurRadius);
    float2 o3 = float2(blurRadius * 0.707, blurRadius * 0.707);
    float2 o4 = float2(-blurRadius * 0.707, blurRadius * 0.707);
    sum += g_DesktopTex.Sample(g_LinearSamp, saturate(uv + o1)).rgb * 0.11;
    sum += g_DesktopTex.Sample(g_LinearSamp, saturate(uv - o1)).rgb * 0.11;
    sum += g_DesktopTex.Sample(g_LinearSamp, saturate(uv + o2)).rgb * 0.11;
    sum += g_DesktopTex.Sample(g_LinearSamp, saturate(uv - o2)).rgb * 0.11;
    sum += g_DesktopTex.Sample(g_LinearSamp, saturate(uv + o3)).rgb * 0.08;
    sum += g_DesktopTex.Sample(g_LinearSamp, saturate(uv - o3)).rgb * 0.08;
    sum += g_DesktopTex.Sample(g_LinearSamp, saturate(uv + o4)).rgb * 0.08;
    sum += g_DesktopTex.Sample(g_LinearSamp, saturate(uv - o4)).rgb * 0.08;
    return sum;
}

float4 PSMain(VSOut input) : SV_TARGET
{
    float2 local = (input.uv - g_HotspotUV) * g_WindowSize / (76.0 * max(g_Scale, 0.20));

    // Spring-smoothed tilt for directional cursors
    bool isCentered = (g_Shape == 2 || g_Shape >= 4);
    float tiltAngle = isCentered ? 0.0 : g_Tilt.x;
    float2 p = rot2(local, -tiltAngle);
    if (!isCentered)
        p.y += p.x * g_Tilt.y * 0.15;

    float2 sp = isCentered ? p : (p + float2(0.02, 0.02));
    float d = cursorSDF(sp);

    // Drop shadow
    float dShadow = cursorSDF(sp - float2(0.055, 0.075));
    float shadowAlpha = (1.0 - smoothstep(-0.02, 0.19, dShadow)) * 0.28;

    float aa = max(fwidth(d), 0.004);
    float mask = 1.0 - smoothstep(-aa, aa, d);

    // Click ripple expanding cleanly from exact hotspot (0,0)
    float3 rippleRGB = float3(0.95, 0.98, 1.0);
    float  rippleA   = 0.0;
    if (g_ClickRipple > 0.001 && g_ClickRipple < 0.999)
    {
        float rd = length(local);
        float rr = lerp(0.06, 0.72, g_ClickRipple);
        float rw = lerp(0.055, 0.022, g_ClickRipple);
        float rband = 1.0 - smoothstep(0.0, rw, abs(rd - rr));
        rippleA = rband * (1.0 - g_ClickRipple) * (1.0 - g_ClickRipple) * 0.72;
        if (g_Material == 3)
            rippleRGB = float3(1.0, 0.72, 0.64);
    }

    // Optional animated search / loading ring (only when Windows is actually busy/loading)
    float3 ringRGB = float3(0.0, 0.0, 0.0);
    float  ringA   = 0.0;
    if (g_SearchAnim != 0 && g_Shape == 3)
    {
        float2 center = isCentered ? float2(0.0, 0.0) : float2(0.26, 0.28);
        float2 rp = local - center;
        float dist = length(rp);
        float radius = 0.56 + 0.03 * sin(g_Time * 4.0);
        float ringBand = 1.0 - smoothstep(0.015, 0.055, abs(dist - radius));
        float ang = atan2(rp.y, rp.x);
        float arc = frac((ang - g_Time * 3.8) / 6.2831853);
        float trail = smoothstep(0.15, 0.92, arc);
        float glow = exp(-abs(dist - radius) * 14.0) * 0.35 * trail;
        float3 accent = (g_Material == 3) ? float3(1.0, 0.65, 0.55) : float3(0.55, 0.82, 1.0);
        ringA = saturate((ringBand * trail * 0.88 + glow) * 0.95);
        ringRGB = lerp(accent, float3(1.0, 1.0, 1.0), 0.45 * trail);
    }

    // Main cursor shading
    float3 curRGB = float3(0.0, 0.0, 0.0);
    float  curA   = 0.0;

    if (mask > 0.001)
    {
        float rimWidth = isCentered ? 0.052 : 0.19;
        float depth = saturate(-d / rimWidth);
        float2 n2 = calcNormal2D(sp);
        float z = sqrt(saturate(depth * (2.0 - depth)));
        float xyWeight = sqrt(max(1.0 - z * z, 0.0));
        float3 N = normalize(float3(n2.x * xyWeight, n2.y * xyWeight, max(z, 0.08)));

        float3 V  = float3(0.0, 0.0, 1.0);
        float3 L1 = normalize(float3(-0.55, -0.65, 0.80));
        float3 L2 = normalize(float3( 0.65,  0.50, 0.55));
        float3 H1 = normalize(L1 + V);
        float3 H2 = normalize(L2 + V);

        float fresnel = pow(1.0 - saturate(dot(N, V)), 2.6);
        float spec1   = pow(saturate(dot(N, H1)), 64.0);
        float spec2   = pow(saturate(dot(N, H2)), 24.0);
        float ndl     = saturate(dot(N, L1));
        float shimmer = 0.04 * sin(g_Time * 1.4 + sp.x * 5.0 - sp.y * 4.0);

        float alpha = 1.0;

        if (g_Material == 0)
        {
            float2 refractOffset = N.xy * g_RefractStrength * (0.35 + 0.65 * fresnel);
            float3 refracted = float3(0.88, 0.91, 0.95);
            if (g_RefractionOn != 0)
            {
                float2 baseBgUV = g_BgOriginUV + input.uv * g_BgSizeUV;
                float blurUV = g_FrostedBlur * 0.0065;
                if (blurUV > 0.0005)
                {
                    refracted = sampleDesktopChannel(baseBgUV - refractOffset, blurUV);
                    refracted = lerp(refracted, float3(0.95, 0.97, 1.0), g_FrostedBlur * 0.16);
                }
                else
                {
                    float caScale = 0.16 * fresnel;
                    refracted.r = g_DesktopTex.Sample(g_LinearSamp, saturate(baseBgUV - refractOffset * (1.0 + caScale))).r;
                    refracted.g = g_DesktopTex.Sample(g_LinearSamp, saturate(baseBgUV - refractOffset)).g;
                    refracted.b = g_DesktopTex.Sample(g_LinearSamp, saturate(baseBgUV - refractOffset * (1.0 - caScale))).b;
                }
            }
            float3 tint = float3(0.95, 0.98, 1.0);
            float rimGlow = smoothstep(0.45, 1.0, fresnel);
            float edgeBevel = smoothstep(0.0, 0.06, -d) * (1.0 - smoothstep(0.06, 0.14, -d));
            curRGB = refracted * lerp(tint, float3(1.0, 1.0, 1.0), 0.18);
            curRGB = lerp(curRGB, curRGB * 0.68, (1.0 - depth) * 0.35);
            curRGB += float3(1.0, 1.0, 1.0) * (spec1 * 0.95 + spec2 * 0.25 + rimGlow * 0.55 + edgeBevel * 0.20 + shimmer * fresnel);
            curRGB = saturate(curRGB);
            alpha = g_RefractionOn != 0 ? 0.96 : (0.36 + 0.50 * fresnel + 0.35 * spec1);
        }
        else if (g_Material == 1)
        {
            float3 R = reflect(-V, N);
            float env = saturate(0.5 - 0.5 * R.y) * 0.65 + 0.35 * saturate(R.x * 0.7 + 0.5);
            float band = smoothstep(-0.15, 0.15, sin(R.y * 6.0 + R.x * 2.0));
            float3 baseMetal = lerp(float3(0.28, 0.30, 0.34), float3(0.92, 0.95, 0.99), saturate(env * 0.8 + band * 0.25));
            curRGB = saturate(baseMetal + float3(1.0, 1.0, 1.0) * (spec1 * 1.1 + spec2 * 0.35 + fresnel * 0.35));
            alpha = 1.0;
        }
        else if (g_Material == 2)
        {
            float3 inkBase = float3(0.08, 0.09, 0.11);
            float rimLine = 1.0 - smoothstep(0.015, 0.05, -d);
            curRGB = lerp(inkBase + ndl * 0.08, float3(0.85, 0.88, 0.93), rimLine * 0.65);
            curRGB = saturate(curRGB + float3(1.0, 1.0, 1.0) * (spec1 * 0.18 + fresnel * 0.12));
            alpha = 1.0;
        }
        else
        {
            float3 clayColor = float3(0.94, 0.63, 0.56);
            float wrapDiff = saturate((dot(N, L1) + 0.45) / 1.45);
            float rimSoft = pow(fresnel, 1.8) * 0.16;
            curRGB = saturate(clayColor * (0.58 + 0.52 * wrapDiff) + float3(1.0, 0.88, 0.84) * (rimSoft + spec2 * 0.12));
            alpha = 1.0;
        }

        curA = mask * saturate(alpha);
    }

    // Premultiplied compositing: shadow -> ripple -> search ring -> cursor -> badge
    float3 outRGB = float3(0.0, 0.0, 0.0);
    float  outA   = shadowAlpha;

    float3 ripPremul = rippleRGB * rippleA;
    outRGB = ripPremul + outRGB * (1.0 - rippleA);
    outA   = rippleA   + outA   * (1.0 - rippleA);

    float3 rPremul = ringRGB * ringA;
    outRGB = rPremul + outRGB * (1.0 - ringA);
    outA   = ringA   + outA   * (1.0 - ringA);

    float3 cPremul = curRGB * curA;
    outRGB = cPremul + outRGB * (1.0 - curA);
    outA   = curA    + outA   * (1.0 - curA);

    if (g_ShowBadge != 0)
    {
        float2 buv = (input.uv - g_BadgeOriginUV) / g_BadgeSizeUV;
        if (buv.x >= 0.0 && buv.x <= 1.0 && buv.y >= 0.0 && buv.y <= 1.0)
        {
            float4 badge = g_BadgeTex.Sample(g_LinearSamp, buv);
            outRGB = badge.rgb + outRGB * (1.0 - badge.a);
            outA   = badge.a   + outA   * (1.0 - badge.a);
        }
    }

    outRGB *= g_Opacity;
    outA   *= g_Opacity;

    return float4(outRGB, outA);
}
)HLSL";
