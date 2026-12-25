// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#version 450

layout (location = 0) in vec2 uv;
layout (location = 0) out vec4 color;

layout (binding = 0) uniform sampler2D texSampler;
// gow3 (hdr 2): the same picture before the game drew its HUD (bound to texSampler when absent)
layout (binding = 1) uniform sampler2D hudlessSampler;
// gow3 (hdr 3): the game's own frame (composed SDR), to find the HUD for a generated frame
layout (binding = 2) uniform sampler2D realSampler;

layout (push_constant) uniform settings {
    float gamma;
    uint hdr; // 0 SDR, 1 the guest's own HDR (passed through), 2 gow3: SDR expanded to HDR10, 3 the same
           // from an already encoded picture (frame generation: generated and real frames)
    bool srgb_input;
    float paper_white; // nits of SDR white (hdr 2)
    float peak;        // nits the brightest SDR values are stretched to (hdr 2)
    uint hud_split;    // gow3 (hdr 2): boost only where the picture equals the HUD-free one
    // gow3 (OWL 1.4, B25/B62): 0 = the picture untouched. Bit 0 brightness, contrast, saturation
    // and gamma; bit 1 CAS sharpening; bit 2 the colour-vision filter (daltonizing matrix).
    uint adjust;
    float brightness;
    float contrast;
    float saturation;
    float picture_gamma;
    float cas;
    mat3 vision;
} pp;

const float cutoff = 0.0031308, a = 1.055, b = 0.055, d = 12.92;
vec3 gamma(vec3 rgb) {
    return mix(
        a * pow(rgb, vec3(1.0 / (2.4 + 1.0 - pp.gamma))) - b,
        d * rgb / pp.gamma,
        lessThan(rgb, vec3(cutoff))
    );
}

// Exact inverse of gamma() at unit gamma, for buffers that are sRGB encoded but must be sampled
// through a UNORM view because Vulkan has no sRGB variant of the 10-bit format.
vec3 degamma(vec3 rgb) {
    return mix(
        pow(max(rgb + b, 0.0) / a, vec3(2.4)),
        rgb / d,
        lessThan(rgb, vec3(d * cutoff))
    );
}

// gow3: SDR expanded to HDR10. The picture is decoded with a 2.2 power curve (as an SDR monitor
// shows it; the sRGB curve Windows uses for SDR apps in HDR lifts the blacks). Linear BT.709
// 0..1 -> nits: SDR white at paper_white; with peak above paper_white (highlight boost) the top
// quarter (by the brightest channel, so hues stay) bends smoothly up to peak (same slope at
// the knee, peak at 1). Then BT.2020 primaries and the PQ curve (SMPTE ST 2084).
const mat3 bt709_to_bt2020 = mat3(0.6274, 0.0691, 0.0164,
                                  0.3293, 0.9195, 0.0880,
                                  0.0433, 0.0114, 0.8956);
vec3 expand_nits(vec3 lin, float peak) {
    const float knee = 0.75;
    const float m = max(max(lin.r, lin.g), lin.b);
    if (m <= 0.0) {
        return vec3(0.0);
    }
    float nits = pp.paper_white * m;
    if (m > knee) {
        const float t = (min(m, 1.0) - knee) / (1.0 - knee);
        nits += max(peak - pp.paper_white, 0.0) * t * t;
    }
    return lin * (nits / m);
}
// gow3 (OWL 1.4, B25/B62): adjustments of the display-encoded picture (0..1), the same steps as
// Gow3Graphics::PicturePixel (gpu/shim/gow3_graphics.h, tested there): contrast around mid-grey and
// brightness, saturation around the Rec. 709 luma, a gamma curve, then the colour-vision matrix in
// linear light.
vec3 srgb_encode(vec3 lin) {
    lin = clamp(lin, 0.0, 1.0);
    return mix(a * pow(lin, vec3(1.0 / 2.4)) - b, d * lin, lessThan(lin, vec3(cutoff)));
}
vec3 picture(vec3 e) {
    if ((pp.adjust & 1u) != 0u) {
        e = (e - 0.5) * pp.contrast + 0.5 + pp.brightness;
        const float y = dot(e, vec3(0.2126, 0.7152, 0.0722));
        e = clamp(y + (e - y) * pp.saturation, 0.0, 1.0);
        e = pow(e, vec3(1.0 / pp.picture_gamma));
    }
    if ((pp.adjust & 4u) != 0u) {
        e = srgb_encode(pp.vision * degamma(clamp(e, 0.0, 1.0)));
    }
    return e;
}
// CAS (contrast adaptive sharpening, after AMD FidelityFX CAS; Gow3Graphics::CasPixel) on the
// game's picture in linear light: the centre and its 8 neighbours, one input pixel apart.
vec3 cas_tap(vec2 offset) {
    const vec3 c = texture(texSampler, uv + offset / vec2(textureSize(texSampler, 0))).rgb;
    return pp.srgb_input ? degamma(c) : c;
}
vec3 sharpen_cas(vec3 e) {
    const vec3 t00 = cas_tap(vec2(-1.0, -1.0)), t10 = cas_tap(vec2(0.0, -1.0)), t20 = cas_tap(vec2(1.0, -1.0));
    const vec3 t01 = cas_tap(vec2(-1.0, 0.0)), t21 = cas_tap(vec2(1.0, 0.0));
    const vec3 t02 = cas_tap(vec2(-1.0, 1.0)), t12 = cas_tap(vec2(0.0, 1.0)), t22 = cas_tap(vec2(1.0, 1.0));
    vec3 mn = min(min(min(t01, e), min(t21, t10)), t12);
    vec3 mx = max(max(max(t01, e), max(t21, t10)), t12);
    mn += min(min(mn, t00), min(t20, min(t02, t22)));
    mx += max(max(mx, t00), max(t20, max(t02, t22)));
    const vec3 amp = sqrt(clamp(min(mn, 2.0 - mx) / max(mx, vec3(1e-5)), 0.0, 1.0));
    const vec3 w = amp * (-1.0 / mix(8.0, 5.0, clamp(pp.cas, 0.0, 1.0)));
    return clamp((t10 * w + t01 * w + t21 * w + t12 * w + e) / (1.0 + 4.0 * w), 0.0, 1.0);
}

vec3 pq_encode(vec3 nits) {
    const float m1 = 0.1593017578125, m2 = 78.84375;
    const float c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
    const vec3 y = pow(clamp(nits / 10000.0, 0.0, 1.0), vec3(m1));
    return pow((c1 + c2 * y) / (1.0 + c3 * y), vec3(m2));
}

void main() {
    vec4 color_linear = texture(texSampler, uv);
    if (pp.hdr == 3u) {
        // gow3: frame generation works on the encoded SDR picture; the expansion runs after it, on
        // the game's frame and on every generated frame the same way (no brightness step between
        // them). The HUD of the game's frame (its difference from the HUD-free picture) marks the
        // HUD of the generated frames too: it hardly moves between two frames.
        float peak = pp.peak;
        if (pp.hud_split != 0u) {
            const vec3 diff = abs(texture(realSampler, uv).rgb - texture(hudlessSampler, uv).rgb);
            const float hud = smoothstep(6.0 / 255.0, 16.0 / 255.0, max(max(diff.r, diff.g), diff.b));
            peak = mix(pp.peak, pp.paper_white, hud);
        }
        const vec3 sdr = pow(clamp(color_linear.rgb, vec3(0.0), vec3(1.0)), vec3(2.2));
        const vec3 nits = bt709_to_bt2020 * expand_nits(sdr, peak);
        color = vec4(pq_encode(max(nits, vec3(0.0))), color_linear.a);
    } else if (pp.hdr == 2u) {
        // HUD pixels (they differ from the HUD-free picture) stay at paper white: the boost is
        // for the scene's highlights, not the game's white text.
        float peak = pp.peak;
        if (pp.hud_split != 0u) {
            const vec3 diff = abs(color_linear.rgb - texture(hudlessSampler, uv).rgb);
            const float hud = smoothstep(6.0 / 255.0, 16.0 / 255.0, max(max(diff.r, diff.g), diff.b));
            peak = mix(pp.peak, pp.paper_white, hud);
        }
        if (pp.srgb_input) color_linear.rgb = degamma(color_linear.rgb);
        if ((pp.adjust & 2u) != 0u) color_linear.rgb = sharpen_cas(color_linear.rgb);
        // Back to the encoded value (unit gamma), then the 2.2 power curve.
        const vec3 lin = clamp(color_linear.rgb, 0.0, 1.0);
        vec3 encoded = mix(a * pow(lin, vec3(1.0 / 2.4)) - b, d * lin, lessThan(lin, vec3(cutoff)));
        if ((pp.adjust & 5u) != 0u) encoded = picture(encoded);
        color_linear.rgb = pow(max(encoded, vec3(0.0)), vec3(2.2));
        const vec3 nits = bt709_to_bt2020 * expand_nits(max(color_linear.rgb, vec3(0.0)), peak);
        color = vec4(pq_encode(max(nits, vec3(0.0))), color_linear.a);
    } else if (pp.hdr != 0u) {
        color = color_linear;
    } else {
        if (pp.srgb_input) color_linear.rgb = degamma(color_linear.rgb);
        if ((pp.adjust & 2u) != 0u) color_linear.rgb = sharpen_cas(color_linear.rgb);
        color = vec4(gamma(color_linear.rgb), color_linear.a);
        if ((pp.adjust & 5u) != 0u) color.rgb = picture(color.rgb);
    }
}
