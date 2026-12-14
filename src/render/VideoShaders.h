#pragma once

#include <string_view>

namespace avsprism::render {

inline constexpr std::string_view kVideoVertexShaderHlsl = R"HLSL(
struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint id : SV_VertexID) {
    VSOut o;
    float2 p = float2((id == 2) ? 3.0 : -1.0, (id == 1) ? -3.0 : 1.0);
    o.pos = float4(p, 0.0, 1.0);
    o.uv  = float2((p.x + 1.0) * 0.5, (1.0 - p.y) * 0.5);
    return o;
}
)HLSL";

inline constexpr std::string_view kVideoPixelShaderHlsl = R"HLSL(
cbuffer FrameParamsA : register(b0) {
    float4 a_yuv_row0;
    float4 a_yuv_row1;
    float4 a_yuv_row2;
    float4 a_range_params;   // x: sample_scale, y: y_offset, z: y_scale, w: uv_center
    float4 a_chroma_params;  // x: uv_scale, y: chroma_off_x, z: chroma_off_y, w: has_alpha
    float4 a_frame_info;     // x: width, y: height, z: format_mode, w: flip_y
    float4 a_hdr_params;     // x: transfer, y: tonemap, z: hdr_peak, w: sdr_target
    float4 a_view_params;    // x: channel_view, y: output_hdr10, z: compare_mode, w: split_pos
    float4 a_viewport_uv;    // x: scale_x, y: scale_y, z: bias_x, w: bias_y
    float4 a_extra_params;   // x: zoom_factor, y: diff_gain, z: bitmask flags, w: viewport_width
    float4 a_crop_rect;      // x: left_px, y: top_px, z: right_edge_px, w: bottom_edge_px
};

cbuffer FrameParamsB : register(b1) {
    float4 b_yuv_row0;
    float4 b_yuv_row1;
    float4 b_yuv_row2;
    float4 b_range_params;
    float4 b_chroma_params;
    float4 b_frame_info;
    float4 b_hdr_params;
    float4 b_view_params;
    float4 b_viewport_uv;
    float4 b_extra_params;
    float4 b_crop_rect;
};

Texture2D texA0 : register(t0);
Texture2D texA1 : register(t1);
Texture2D texA2 : register(t2);
Texture2D texA3 : register(t3);

Texture2D texB0 : register(t4);
Texture2D texB1 : register(t5);
Texture2D texB2 : register(t6);
Texture2D texB3 : register(t7);

SamplerState sampPoint  : register(s0);
SamplerState sampLinear : register(s1);

float3 pqToLinear(float3 pq) {
    const float m1 = 0.1593017578125;
    const float m2 = 78.84375;
    const float c1 = 0.8359375;
    const float c2 = 18.8515625;
    const float c3 = 18.6875;
    float3 p = pow(max(pq, 0.0), 1.0 / m2);
    float3 num = max(p - c1, 0.0);
    float3 den = max(c2 - c3 * p, 1e-6);
    return pow(num / den, 1.0 / m1) * 10000.0;
}

float3 linearToPq(float3 nits) {
    const float m1 = 0.1593017578125;
    const float m2 = 78.84375;
    const float c1 = 0.8359375;
    const float c2 = 18.8515625;
    const float c3 = 18.6875;
    float3 y = pow(saturate(nits / 10000.0), m1);
    return pow((c1 + c2 * y) / (1.0 + c3 * y), m2);
}

float3 hlgToLinear(float3 e) {
    const float a = 0.17883277;
    const float b = 0.28466892;
    const float c = 0.55991073;
    float3 lo = (e * e) / 3.0;
    float3 hi = (exp((e - c) / a) + b) / 12.0;
    return lerp(lo, hi, step(0.5, e)) * 1000.0;
}

float3 srgbToLinear(float3 s) {
    s = saturate(s);
    float3 lo = s / 12.92;
    float3 hi = pow((s + 0.055) / 1.055, 2.4);
    return lerp(lo, hi, step(0.04045, s));
}

float3 linearToSrgb(float3 lin) {
    lin = max(lin, 0.0);
    float3 lo = lin * 12.92;
    float3 hi = 1.055 * pow(lin, 1.0 / 2.4) - 0.055;
    return lerp(lo, hi, step(0.0031308, lin));
}

// ITU-R BT.2087 linear primaries conversion matrices
float3 bt709ToBt2020(float3 rgb) {
    return max(float3(
        dot(rgb, float3(0.6274040, 0.3292820, 0.0433136)),
        dot(rgb, float3(0.0690970, 0.9195400, 0.0113612)),
        dot(rgb, float3(0.0163916, 0.0880132, 0.8955950))
    ), 0.0);
}

float3 bt2020ToBt709(float3 rgb) {
    return max(float3(
        dot(rgb, float3( 1.6604910, -0.5876411, -0.0728499)),
        dot(rgb, float3(-0.1245505,  1.1328999, -0.0083494)),
        dot(rgb, float3(-0.0181508, -0.1005789,  1.1187297))
    ), 0.0);
}

float3 hableCurve(float3 x) {
    const float A = 0.15, B = 0.50, C = 0.10, D = 0.20, E = 0.02, F = 0.30;
    return ((x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F)) - E / F;
}

float3 applyHdrPipeline(float3 rgb, float4 hdr_p, float output_hdr10) {
    int transfer = (int)(hdr_p.x + 0.5);
    int tm = (int)(hdr_p.y + 0.5);
    if (transfer < 2 || transfer > 3) {
        if (output_hdr10 > 0.5) {
            float3 lin709 = srgbToLinear(rgb);
            float3 lin2020_nits = bt709ToBt2020(lin709) * hdr_p.w;
            return linearToPq(lin2020_nits);
        }
        return saturate(rgb);
    }

    float3 nits = (transfer == 2) ? pqToLinear(rgb) : hlgToLinear(rgb);
    if (output_hdr10 > 0.5) {
        return linearToPq(nits);
    }
    if (tm == 0) {
        return saturate(linearToSrgb(bt2020ToBt709(nits / max(hdr_p.w, 1.0))));
    }

    float3 x = nits / max(hdr_p.w, 1.0);
    float peak = max(hdr_p.z / max(hdr_p.w, 1.0), 1.0);
    float3 mapped;
    if (tm == 3) {
        mapped = x / (1.0 + x);
    } else if (tm == 2) {
        mapped = hableCurve(x) / max(hableCurve(peak.xxx), 1e-5);
    } else {
        // Smooth BT.2390-inspired Hermite roll-off
        float luma = max(dot(x, float3(0.2627, 0.6780, 0.0593)), 1e-6);
        float knee = 0.75;
        float out_luma = (luma <= knee)
            ? luma
            : (knee + (1.0 - knee) * (1.0 - exp(-(luma - knee) / max(peak - knee, 0.25))));
        mapped = x * (out_luma / luma);
    }
    return saturate(linearToSrgb(bt2020ToBt709(mapped)));
}

float4 decodeSample(Texture2D t0, Texture2D t1, Texture2D t2, Texture2D t3,
                    float2 uv, float4 row0, float4 row1, float4 row2,
                    float4 range_p, float4 chroma_p, float4 frame_i,
                    float4 hdr_p, float4 view_p, float zoom) {
    float2 suv = float2(uv.x, (frame_i.w > 0.5) ? (1.0 - uv.y) : uv.y);
    float2 cuv = clamp(suv + chroma_p.yz, 0.0, 1.0);
    int fmt = (int)(frame_i.z + 0.5);
    int ch_view = (int)(view_p.x + 0.5);

    float4 raw0 = (zoom >= 2.0) ? t0.Sample(sampPoint, suv) : t0.Sample(sampLinear, suv);
    float alpha = 1.0;
    float3 rgb = float3(0.0, 0.0, 0.0);

    if (fmt == 3) {
        // Packed RGB/RGBA (B8G8R8A8_UNORM or R16G16B16A16_UNORM)
        rgb = raw0.rgb * range_p.x;
        alpha = (chroma_p.w > 0.5) ? (raw0.a * range_p.x) : 1.0;
    } else if (fmt == 1) {
        // Planar RGB / RGBA (t0=R, t1=G, t2=B, t3=A)
        float r = raw0.r * range_p.x;
        float g = ((zoom >= 2.0) ? t1.Sample(sampPoint, suv).r : t1.Sample(sampLinear, suv).r) * range_p.x;
        float b = ((zoom >= 2.0) ? t2.Sample(sampPoint, suv).r : t2.Sample(sampLinear, suv).r) * range_p.x;
        rgb = float3(r, g, b);
        if (chroma_p.w > 0.5) {
            alpha = ((zoom >= 2.0) ? t3.Sample(sampPoint, suv).r : t3.Sample(sampLinear, suv).r) * range_p.x;
        }
    } else if (fmt == 2) {
        // Greyscale Y or YA (t0=Y, t1=A)
        float y = (raw0.r * range_p.x - range_p.y) * range_p.z;
        rgb = float3(y, y, y);
        if (chroma_p.w > 0.5) {
            alpha = ((zoom >= 2.0) ? t1.Sample(sampPoint, suv).r : t1.Sample(sampLinear, suv).r) * range_p.x;
        }
    } else if (fmt == 4) {
        // Packed YUY2 stored as width x height R8G8_UNORM (r=Y, g=U on even x / V on odd x)
        int px = clamp((int)(suv.x * frame_i.x), 0, max((int)frame_i.x - 1, 0));
        int py = clamp((int)(suv.y * frame_i.y), 0, max((int)frame_i.y - 1, 0));
        int even_x = px & ~1;
        int odd_x = min(even_x + 1, max((int)frame_i.x - 1, 0));
        float y = (t0.Load(int3(px, py, 0)).r - range_p.y) * range_p.z;
        float u = (t0.Load(int3(even_x, py, 0)).g - range_p.w) * chroma_p.x;
        float v = (t0.Load(int3(odd_x, py, 0)).g - range_p.w) * chroma_p.x;
        float3 yuv = float3(y, u, v);
        rgb = float3(dot(row0.xyz, yuv), dot(row1.xyz, yuv), dot(row2.xyz, yuv));
    } else {
        // Planar YUV / YUVA (t0=Y, t1=U, t2=V, t3=A)
        float y_raw = raw0.r * range_p.x;
        float u_raw = ((zoom >= 2.0) ? t1.Sample(sampPoint, cuv).r : t1.Sample(sampLinear, cuv).r) * range_p.x;
        float v_raw = ((zoom >= 2.0) ? t2.Sample(sampPoint, cuv).r : t2.Sample(sampLinear, cuv).r) * range_p.x;
        if (ch_view == 1) return float4(y_raw.xxx, 1.0);
        if (ch_view == 2) return float4((u_raw + ((range_p.w < 0.1) ? 0.5 : 0.0)).xxx, 1.0);
        if (ch_view == 3) return float4((v_raw + ((range_p.w < 0.1) ? 0.5 : 0.0)).xxx, 1.0);

        float y = (y_raw - range_p.y) * range_p.z;
        float u = (u_raw - range_p.w) * chroma_p.x;
        float v = (v_raw - range_p.w) * chroma_p.x;
        float3 yuv = float3(y, u, v);
        rgb = float3(dot(row0.xyz, yuv), dot(row1.xyz, yuv), dot(row2.xyz, yuv));
        if (chroma_p.w > 0.5) {
            alpha = ((zoom >= 2.0) ? t3.Sample(sampPoint, suv).r : t3.Sample(sampLinear, suv).r) * range_p.x;
        }
    }

    if (ch_view == 1) return float4(rgb.rrr, 1.0);
    if (ch_view == 2) return float4(rgb.ggg, 1.0);
    if (ch_view == 3) return float4(rgb.bbb, 1.0);
    if (ch_view == 4) return float4(alpha.xxx, 1.0);

    rgb = applyHdrPipeline(rgb, hdr_p, view_p.y);
    return float4(rgb, saturate(alpha));
}

float3 diffHeatmap(float mag) {
    float t = saturate(mag);
    float3 c0 = float3(0.05, 0.05, 0.15);
    float3 c1 = float3(0.10, 0.65, 0.90);
    float3 c2 = float3(1.00, 0.80, 0.10);
    float3 c3 = float3(1.00, 0.15, 0.15);
    if (t < 0.33) return lerp(c0, c1, t / 0.33);
    if (t < 0.66) return lerp(c1, c2, (t - 0.33) / 0.33);
    return lerp(c2, c3, (t - 0.66) / 0.34);
}

float4 PSMain(float4 pos : SV_Position, float2 screen_uv : TEXCOORD0) : SV_Target {
    int cmp_mode = (int)(a_view_params.z + 0.5);
    int extra_flags = (int)(a_extra_params.z + 0.5);
    bool show_grid = (extra_flags & 1) != 0;
    bool show_alpha_chk = (extra_flags & 2) != 0;
    bool flip_h = (extra_flags & 4) != 0;
    bool flip_v = (extra_flags & 8) != 0;

    float2 img_uv = screen_uv * a_viewport_uv.xy + a_viewport_uv.zw;

    if (cmp_mode == 2) {
        // Side-by-side: left half = A, right half = B
        bool right_side = (screen_uv.x >= 0.5);
        float2 half_uv = float2(right_side ? (screen_uv.x - 0.5) * 2.0 : screen_uv.x * 2.0, screen_uv.y);
        img_uv = half_uv * a_viewport_uv.xy + a_viewport_uv.zw;
        if (img_uv.x < 0.0 || img_uv.x > 1.0 || img_uv.y < 0.0 || img_uv.y > 1.0) {
            return float4(0.07, 0.07, 0.09, 1.0);
        }
        if (flip_h) img_uv.x = 1.0 - img_uv.x;
        if (flip_v) img_uv.y = 1.0 - img_uv.y;
        float4 col = right_side
            ? decodeSample(texB0, texB1, texB2, texB3, img_uv, b_yuv_row0, b_yuv_row1, b_yuv_row2,
                           b_range_params, b_chroma_params, b_frame_info, b_hdr_params, a_view_params, a_extra_params.x)
            : decodeSample(texA0, texA1, texA2, texA3, img_uv, a_yuv_row0, a_yuv_row1, a_yuv_row2,
                           a_range_params, a_chroma_params, a_frame_info, a_hdr_params, a_view_params, a_extra_params.x);
        if (abs(screen_uv.x - 0.5) * a_extra_params.w < 1.0) {
            return float4(0.35, 0.72, 1.0, 1.0);
        }
        return float4(col.rgb, 1.0);
    }

    if (img_uv.x < 0.0 || img_uv.x > 1.0 || img_uv.y < 0.0 || img_uv.y > 1.0) {
        return float4(0.07, 0.07, 0.09, 1.0);
    }
    if (flip_h) img_uv.x = 1.0 - img_uv.x;
    if (flip_v) img_uv.y = 1.0 - img_uv.y;

    float4 colA = decodeSample(texA0, texA1, texA2, texA3, img_uv, a_yuv_row0, a_yuv_row1, a_yuv_row2,
                               a_range_params, a_chroma_params, a_frame_info, a_hdr_params, a_view_params, a_extra_params.x);

    float4 final_col = colA;
    if (cmp_mode == 1) {
        // Split-Wipe
        if (screen_uv.x > a_view_params.w) {
            final_col = decodeSample(texB0, texB1, texB2, texB3, img_uv, b_yuv_row0, b_yuv_row1, b_yuv_row2,
                                     b_range_params, b_chroma_params, b_frame_info, b_hdr_params, a_view_params, a_extra_params.x);
        }
        if (abs(screen_uv.x - a_view_params.w) * a_extra_params.w < 1.25) {
            return float4(0.35, 0.72, 1.0, 1.0);
        }
    } else if (cmp_mode == 3) {
        // Difference Heatmap (|A - B| * gain)
        float4 colB = decodeSample(texB0, texB1, texB2, texB3, img_uv, b_yuv_row0, b_yuv_row1, b_yuv_row2,
                                   b_range_params, b_chroma_params, b_frame_info, b_hdr_params, a_view_params, a_extra_params.x);
        float diff = length(abs(colA.rgb - colB.rgb)) * a_extra_params.y;
        final_col = float4(diffHeatmap(diff), 1.0);
    }

    // Optional checkerboard alpha compositing (opt-in since AviSynth RGB32 leaves alpha=0 by default)
    if (show_alpha_chk && final_col.a < 0.999) {
        uint2 cell = uint2(pos.xy) / 8;
        float chk = ((cell.x + cell.y) & 1) ? 0.28 : 0.18;
        final_col.rgb = lerp(chk.xxx, final_col.rgb, final_col.a);
    }

    // Crisp pixel grid overlay at >= 800% zoom
    if (show_grid && a_extra_params.x >= 8.0) {
        float2 px_coord = img_uv * a_frame_info.xy;
        float2 f = frac(px_coord);
        float thresh = 1.0 / a_extra_params.x;
        if (f.x < thresh || f.y < thresh) {
            final_col.rgb = lerp(final_col.rgb, float3(0.45, 0.45, 0.50), 0.35);
        }
    }

    // Interactive Crop Editor overlay (AvsPmod-style cool inverted tint + crisp edge guide lines)
    bool crop_enabled = (extra_flags & 16) != 0;
    if (crop_enabled) {
        float2 px = img_uv * a_frame_info.xy;
        bool out_l = (px.x < a_crop_rect.x);
        bool out_t = (px.y < a_crop_rect.y);
        bool out_r = (px.x >= a_crop_rect.z);
        bool out_b = (px.y >= a_crop_rect.w);
        if (out_l || out_t || out_r || out_b) {
            if (a_view_params.y > 0.5) {
                // Keep HDR10 PQ swapchain overlay comfortable (~SDR paper white)
                float3 inv_hdr = saturate(0.56 - final_col.rgb * 0.52);
                final_col.rgb = lerp(inv_hdr, float3(0.35, 0.46, 0.55), 0.34);
            } else {
                float3 inv = 1.0 - final_col.rgb;
                final_col.rgb = lerp(inv, float3(0.62, 0.80, 0.96), 0.32);
            }
        }

        int active_edge = (extra_flags >> 5) & 7;
        float line_w = max(1.5 / max(a_extra_params.x, 0.05), 0.65);
        bool in_y_span = (px.y >= a_crop_rect.y - line_w && px.y <= a_crop_rect.w + line_w);
        bool in_x_span = (px.x >= a_crop_rect.x - line_w && px.x <= a_crop_rect.z + line_w);

        bool on_l = ((a_crop_rect.x > 0.5) || active_edge == 1) &&
                    abs(px.x - a_crop_rect.x) <= line_w && in_y_span;
        bool on_t = ((a_crop_rect.y > 0.5) || active_edge == 2) &&
                    abs(px.y - a_crop_rect.y) <= line_w && in_x_span;
        bool on_r = ((a_crop_rect.z < a_frame_info.x - 0.5) || active_edge == 3) &&
                    abs(px.x - a_crop_rect.z) <= line_w && in_y_span;
        bool on_b = ((a_crop_rect.w < a_frame_info.y - 0.5) || active_edge == 4) &&
                    abs(px.y - a_crop_rect.w) <= line_w && in_x_span;

        bool hit_active = (active_edge == 1 && on_l) || (active_edge == 2 && on_t) ||
                          (active_edge == 3 && on_r) || (active_edge == 4 && on_b);
        float hdr_scale = (a_view_params.y > 0.5) ? 0.58 : 1.0;
        if (hit_active) {
            final_col.rgb = float3(1.0, 0.78, 0.22) * hdr_scale;
        } else if (on_l || on_t || on_r || on_b) {
            final_col.rgb = float3(0.24, 0.78, 1.0) * hdr_scale;
        }
    }

    return float4(final_col.rgb, 1.0);
}
)HLSL";

}  // namespace avsprism::render
