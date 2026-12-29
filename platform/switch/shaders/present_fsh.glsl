#version 460
// SPDX-License-Identifier: GPL-3.0-or-later

layout(binding = 0) uniform sampler2D u_tex;
layout(binding = 1) uniform sampler2D u_hud;
layout(binding = 2) uniform sampler2D u_cursor; // premultiplied alpha

layout(std140, binding = 0) uniform PresentUBO {
    vec4 uv_rect;
    vec4 ndc_rect;
    vec4 cursor_info; // (left, top, texel size) in frame pixels; size <= 0 hides it. Then rows per game row
    vec4 filter_info; // (rcas_sharpness, inv_tex_w, inv_tex_h, effect bits and CRT strength)
    vec4 hud_info;    // (bldg_frac [-1=idle, 0..1, 2=READY], unit_frac [-1=idle, 0..1, 2=READY], slowmo, time_s)
    vec4 ui_info; // menu, wheel center or top of the status strip, radius or negative strip height
    vec4 map_full;
    vec4 map_shown;
    vec4 radar_src;
    vec4 radar_dst;
};

layout(location = 0) in vec2 in_uv;
layout(location = 0) out vec4 out_color;

const float kRcasLimit = 0.1875; // 3/16 AMD FidelityFX RCAS anti-ringing limit

// Keep the sample on the texel center except near the boundary between
// two source pixels. At 1:1 this is the identity. Never narrow a downsample.
vec2 sharp_uv(vec2 tc, vec2 footprint, vec2 inv_size) {
    vec2 edge = floor(tc + 0.5);
    vec2 offset = clamp((tc - edge) / footprint, -0.5, 0.5);
    return (edge + offset) * inv_size;
}

// The sidebar, command bar and dialogs always stay in screen space.
bool on_map(vec2 tc, vec2 size) {
    if (ui_info.x > 0.5) return false;
    vec4 area = map_full.z > 0.0 ? map_full : vec4(0.0, 0.0, size - vec2(168.0, 32.0));
    return all(greaterThanEqual(tc, area.xy)) && all(lessThan(tc, area.xy + area.zw));
}

// The wheel is drawn at this radius and shown larger.
const float kWheelRadius = 246.0;

bool hud_pixel(vec2 tc, vec2 footprint, out vec3 rgb) {
    if (ui_info.w > 0.0) {
        float scale = ui_info.w / kWheelRadius;
        vec2 delta = (floor(tc) - ui_info.yz) / scale;
        vec2 d = abs(delta);
        if (d.y > 0.866 * kWheelRadius || d.x + 0.578 * d.y > kWheelRadius) return false;
        vec2 size = vec2(textureSize(u_hud, 0));
        rgb = textureLod(u_hud, sharp_uv(delta + floor(size / 2.0) + 0.5, footprint / scale, 1.0 / size), 0.0).rgb;
        return true;
    }
    float row = tc.y - ui_info.z;
    if (row >= 0.0 && row < -ui_info.w && tc.x < float(textureSize(u_hud, 0).x)) {
        rgb = texelFetch(u_hud, ivec2(tc.x, row), 0).rgb;
        return any(greaterThan(rgb, vec3(0.0)));
    }
    return false;
}

bool radar_pixel(vec2 tc, out vec3 rgb) {
    if (radar_src.z <= 0.0 || radar_dst.z <= 0.0) return false;
    vec2 p = floor(tc);
    vec2 lo = radar_dst.xy;
    vec2 hi = lo + radar_dst.zw;
    if (all(greaterThanEqual(p, lo)) && all(lessThan(p, hi))) {
        vec2 uv = floor((p - lo) * radar_src.zw / radar_dst.zw);
        ivec2 src_px = ivec2(radar_src.xy + clamp(uv, vec2(0.0), radar_src.zw - vec2(1.0)));
        rgb = texelFetch(u_tex, src_px, 0).rgb;
        return true;
    }
    vec2 b_lo = lo - vec2(6.0);
    vec2 b_hi = hi + vec2(6.0);
    if (all(greaterThanEqual(p, b_lo)) && all(lessThan(p, b_hi))) {
        float d = min(min(p.x - b_lo.x, b_hi.x - 1.0 - p.x),
                      min(p.y - b_lo.y, b_hi.y - 1.0 - p.y));
        rgb = d < 1.5 ? vec3(0.02, 0.04, 0.08)
            : d < 3.5 ? vec3(1.0, 0.76, 0.24)
            : vec3(0.08, 0.14, 0.22);
        return true;
    }
    return false;
}

// 1. Edge-preserving RGB565 debanding: smooths 1-2 LSB 16-bit quantization bands (shroud, smoke, water)
// while leaving all real sprite/UI edges 100% untouched.
vec3 sample_deband(vec2 uv, vec2 inv_size) {
    vec3 c = texture(u_tex, uv).rgb;
    // 5-bit R/B step = 1/31 (~0.0323), 6-bit G step = 1/63 (~0.0159)
    const float kThresh = 0.048;
    vec2 o1 = vec2( 2.0,  1.0) * inv_size;
    vec2 o2 = vec2(-2.0, -1.0) * inv_size;
    vec2 o3 = vec2(-1.0,  2.0) * inv_size;
    vec2 o4 = vec2( 1.0, -2.0) * inv_size;

    vec3 s1 = texture(u_tex, uv + o1).rgb;
    vec3 s2 = texture(u_tex, uv + o2).rgb;
    vec3 s3 = texture(u_tex, uv + o3).rgb;
    vec3 s4 = texture(u_tex, uv + o4).rgb;

    vec3 avg = 0.25 * (s1 + s2 + s3 + s4);
    vec3 diff = abs(avg - c);
    float max_d = max(diff.r, max(diff.g, diff.b));
    // Also require local 4-tap neighborhood to be flat so thin 1px details are never softened.
    vec3 spread = max(max(abs(s1 - c), abs(s2 - c)), max(abs(s3 - c), abs(s4 - c)));
    float max_s = max(spread.r, max(spread.g, spread.b));
    float w = (1.0 - smoothstep(kThresh * 0.5, kThresh, max_d)) *
              (1.0 - smoothstep(kThresh * 0.75, kThresh * 1.4, max_s));
    return mix(c, avg, w * 0.40);
}

// AMD FidelityFX RCAS 5-tap contrast-adaptive sharpening (anti-ringing).
vec3 sample_rcas(vec2 uv, float sharpness, vec2 inv_size, bool do_deband) {
    vec3 e = do_deband ? sample_deband(uv, inv_size) : texture(u_tex, uv).rgb;
    vec3 b = texture(u_tex, uv + vec2( 0.0, -inv_size.y)).rgb;
    vec3 d = texture(u_tex, uv + vec2(-inv_size.x,  0.0)).rgb;
    vec3 f = texture(u_tex, uv + vec2( inv_size.x,  0.0)).rgb;
    vec3 h = texture(u_tex, uv + vec2( 0.0,  inv_size.y)).rgb;

    float bL = b.g + 0.5 * (b.r + b.b);
    float dL = d.g + 0.5 * (d.r + d.b);
    float eL = e.g + 0.5 * (e.r + e.b);
    float fL = f.g + 0.5 * (f.r + f.b);
    float hL = h.g + 0.5 * (h.r + h.b);

    float luma_min = min(min(bL, dL), min(eL, min(fL, hL)));
    float luma_max = max(max(bL, dL), max(eL, max(fL, hL)));
    float nz = 0.25 * (bL + dL + fL + hL) - eL;
    nz = clamp(abs(nz) / max(luma_max - luma_min, 1e-4), 0.0, 1.0);
    nz = -0.5 * nz + 1.0;

    vec3 mn4 = min(min(b, d), min(f, h));
    vec3 mx4 = max(max(b, d), max(f, h));

    vec3 hitMin = min(mn4, e) / max(4.0 * mx4, vec3(1e-5));
    vec3 hitMax = (1.0 - max(mx4, e)) / min(4.0 * mn4 - 4.0, vec3(-1e-5));
    vec3 lobeRGB = max(-hitMin, hitMax);

    float lobe = max(-kRcasLimit, min(max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b)), 0.0)) * sharpness * nz;
    return clamp((lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0), 0.0, 1.0);
}

// 3. Selective emissive glow: only triggers on ultra-bright lasers, explosions, gems, and ready lights.
vec3 emissive_extract(vec3 s) {
    float peak = max(s.r, max(s.g, s.b));
    float mask = smoothstep(0.84, 0.99, peak);
    return s * mask;
}

vec3 sample_selective_glow(vec2 uv, vec2 inv_size) {
    vec3 acc = vec3(0.0);
    // Inner 4-tap ring (radius ~2.2 px)
    const float r1 = 2.2;
    acc += emissive_extract(texture(u_tex, uv + vec2( r1,  0.0) * inv_size).rgb);
    acc += emissive_extract(texture(u_tex, uv + vec2(-r1,  0.0) * inv_size).rgb);
    acc += emissive_extract(texture(u_tex, uv + vec2( 0.0,  r1) * inv_size).rgb);
    acc += emissive_extract(texture(u_tex, uv + vec2( 0.0, -r1) * inv_size).rgb);
    // Outer 4-tap diagonal ring (radius ~4.8 px)
    const float r2 = 3.4;
    acc += 0.65 * emissive_extract(texture(u_tex, uv + vec2( r2,  r2) * inv_size).rgb);
    acc += 0.65 * emissive_extract(texture(u_tex, uv + vec2(-r2,  r2) * inv_size).rgb);
    acc += 0.65 * emissive_extract(texture(u_tex, uv + vec2( r2, -r2) * inv_size).rgb);
    acc += 0.65 * emissive_extract(texture(u_tex, uv + vec2(-r2, -r2) * inv_size).rgb);
    return acc * (1.0 / 6.6);
}

// 4. Subtle CRT-to-LCD micro-contrast & non-clipping selective vibrance.
vec3 apply_vibrance_contrast(vec3 c) {
    // Gentle S-curve micro-contrast (keeps deep blacks clean, adds crispness on Switch LCD)
    vec3 s_curve = c * c * (3.0 - 2.0 * c);
    c = mix(c, s_curve, 0.07);
    // Selective vibrance: boosts muted tones without clipping already-saturated reds/blues
    float mx = max(c.r, max(c.g, c.b));
    float mn = min(c.r, min(c.g, c.b));
    float sat = mx - mn;
    float luma = dot(c, vec3(0.299, 0.587, 0.114));
    float boost = 0.09 * (1.0 - sat);
    return clamp(mix(vec3(luma), c, 1.0 + boost), 0.0, 1.0);
}

// Flat, high-resolution PC monitor. At 720p a literal grille would
// alias against the art. Model the horizontal beam instead, with no RGB
// separation. The two outer taps together carry at most 8% of the signal.
vec3 desktop_crt(vec3 color, vec2 tc, vec2 footprint, vec2 inv_size, int strength) {
    float amount = strength == 1 ? 0.5 : 1.0;
    vec2 lo = map_full.z > 0.0 ? map_full.xy : vec2(0.0);
    vec2 hi = map_full.z > 0.0 ? lo + map_full.zw : 1.0/inv_size - vec2(168.0, 32.0);
    vec2 dx = vec2(footprint.x, 0.0);
    vec2 left = sharp_uv(clamp(tc-dx, lo+0.5, hi-0.5), footprint, inv_size);
    vec2 right = sharp_uv(clamp(tc+dx, lo+0.5, hi-0.5), footprint, inv_size);
    vec3 sides = textureLod(u_tex,left,0.0).rgb + textureLod(u_tex,right,0.0).rgb;
    vec3 focused = mix(color, sides*0.5, 0.08*amount);
    // Keep black and white points fixed. A small S-curve offsets edge softening.
    focused += amount * 0.10 * focused * (1.0-focused) * (2.0*focused-1.0);

    // Skip unresolved and fractional scanlines. Lock the pattern to the
    // display so it doesn't swim while panning. Highlights have a wider beam.
    // HD artwork has several rows for each one the game drew.
    float rows = max(cursor_info.w, 1.0) / footprint.y;
    if (rows >= 1.999 && abs(rows - round(rows)) < 0.005) {
        float luma = dot(focused, vec3(0.2126, 0.7152, 0.0722));
        float phase = floor(gl_FragCoord.y) / round(rows);
        float beam = mix(0.055, 0.012, luma) * cos(6.28318530718 * phase);
        focused *= 1.0 + beam * amount;
    }
    return clamp(focused, 0.0, 1.0);
}

void main() {
    vec2 inv_size = filter_info.yz;
    int effects = int(filter_info.w);
    bool deband = (effects & 1) != 0;
    bool use_rcas = (filter_info.x > 0.001);

    vec2 tc = in_uv / inv_size;
    vec2 screen_step = fwidth(tc);
    vec2 footprint = clamp(screen_step, vec2(0.0001), vec2(1.0));
    vec3 rgb;
    bool hud = hud_pixel(tc, footprint, rgb);
    bool radar_hit = !hud && radar_pixel(tc, rgb);
    if (hud || radar_hit) {
        // Screen-space labels and expanded radar are never sharpened or tinted.
    } else if (!on_map(tc, 1.0 / inv_size)) {
        vec2 ui_width = mix(footprint * 0.30, footprint, step(vec2(0.999), footprint));
        rgb = textureLod(u_tex, sharp_uv(tc, ui_width, inv_size), 0.0).rgb;
    } else {
        if (map_shown.z > 0.0) {
            vec2 ratio = map_shown.zw / map_full.zw;
            tc = map_shown.xy + (tc - map_full.xy) * ratio;
            footprint *= ratio;
        }
        // At native size and integer zoom this samples texel centers. At
        // fractional zoom blend only pixels straddling a source boundary.
        vec2 sample_uv = (effects & 8) != 0 ? sharp_uv(tc, footprint, inv_size) : tc * inv_size;
        if (use_rcas) {
            rgb = sample_rcas(sample_uv, filter_info.x, inv_size, deband);
        } else {
            rgb = deband ? sample_deband(sample_uv, inv_size) : texture(u_tex, sample_uv).rgb;
        }

        if ((effects & 2) != 0) {
            // Selective additive glow (soft-clamped so highlights never blow out to flat white)
            vec3 glow = sample_selective_glow(sample_uv, inv_size);
            rgb = rgb + glow * (1.0 - rgb) * 0.30;
        }
        if ((effects & 4) != 0) rgb = apply_vibrance_contrast(rgb);
        if (effects >= 16) rgb = desktop_crt(rgb, tc, footprint, inv_size, effects >> 4);
        if (radar_src.z > 0.0 && radar_dst.z > 0.0) rgb *= 0.42;
    }

    vec4 c = vec4(rgb, 1.0);

    // Subtle Tactical Slow-Mo border tint when 0.3x Slow-Mo is active
    if (hud_info.z > 0.5) {
        bool edge = (in_uv.y < 0.005) || (in_uv.y > 0.995) || (in_uv.x < 0.003) || (in_uv.x > 0.997);
        if (edge) {
            c.rgb = mix(c.rgb, vec3(0.20, 0.78, 1.0), 0.78);
        }
    }

    // Building and unit production progress at the bottom left of the map.
    float map_end = (map_full.z > 0.0 ? map_full.y + map_full.w : 1.0 / inv_size.y - 32.0) * inv_size.y;
    float bar_y = in_uv.y - map_end + 0.031;
    if (bar_y >= 0.008 && bar_y <= 0.023) {
        float pulse = 0.65 + 0.35 * sin(hud_info.w * 8.0);
        // Left bar: Buildings
        if (hud_info.x >= -0.5 && in_uv.x >= 0.012 && in_uv.x <= 0.148) {
            float t = (in_uv.x - 0.012) / (0.148 - 0.012);
            bool bdr = (bar_y < 0.010 || bar_y > 0.021 || in_uv.x < 0.014 || in_uv.x > 0.146);
            bool ready = (hud_info.x > 1.5);
            if (bdr) {
                c.rgb = mix(c.rgb, ready ? vec3(0.35, 1.0, 0.45) : vec3(0.95, 0.72, 0.18), 0.85);
            } else if (ready) {
                c.rgb = mix(c.rgb, vec3(0.25, 1.0, 0.40), 0.75 * pulse);
            } else if (t <= hud_info.x) {
                c.rgb = mix(c.rgb, vec3(1.0, 0.70, 0.12), 0.85);
            } else {
                c.rgb = mix(c.rgb, vec3(0.06, 0.08, 0.10), 0.72);
            }
        }
        // Right bar: Units
        if (hud_info.y >= -0.5 && in_uv.x >= 0.158 && in_uv.x <= 0.294) {
            float t = (in_uv.x - 0.158) / (0.294 - 0.158);
            bool bdr = (bar_y < 0.010 || bar_y > 0.021 || in_uv.x < 0.160 || in_uv.x > 0.292);
            bool ready = (hud_info.y > 1.5);
            if (bdr) {
                c.rgb = mix(c.rgb, vec3(0.25, 0.85, 1.0), 0.85);
            } else if (ready || t <= hud_info.y) {
                c.rgb = mix(c.rgb, vec3(0.20, 0.82, 1.0), ready ? 0.85 * pulse : 0.80);
            } else {
                c.rgb = mix(c.rgb, vec3(0.06, 0.08, 0.10), 0.72);
            }
        }
    }

    // The game's own cursor, over everything and at one size at any map zoom.
    if (cursor_info.z > 0.0) {
        vec2 frame = in_uv / inv_size;
        vec2 p = (frame - cursor_info.xy) / cursor_info.z;
        vec2 size = vec2(textureSize(u_cursor, 0));
        if (all(greaterThanEqual(p, vec2(0.0))) && all(lessThan(p, size))) {
            vec2 step_size = clamp(screen_step / cursor_info.z, vec2(0.0001), vec2(1.0));
            vec4 ink = textureLod(u_cursor, sharp_uv(p, step_size, 1.0 / size), 0.0);
            c.rgb = ink.rgb + c.rgb * (1.0 - ink.a);
        }
    }

    out_color = c;
}
