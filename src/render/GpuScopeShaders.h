#pragma once

#include <string_view>

namespace avsprism::render {

// HLSL 5.0 DirectCompute shaders for zero-CPU-loop GPU video scopes & autocrop:
//   - CSAnalyze: decodes all AviSynth+ 3.7.6 planar/packed formats on GPU and atomically
//                accumulates Histogram, Waveform, RGB Parade, Vectorscope, and Autocrop bounds.
//   - CSRenderScope: renders studio-grade RGBA8 scope visualizations with graticules directly on GPU.
inline constexpr std::string_view kGpuScopeComputeHlsl = R"HLSL(
cbuffer FrameParams : register(b0) {
    float4 a_yuv_row0;
    float4 a_yuv_row1;
    float4 a_yuv_row2;
    float4 a_range_params;   // x: sample_scale, y: y_offset, z: y_scale, w: uv_center
    float4 a_chroma_params;  // x: uv_scale, y: chroma_off_x, z: chroma_off_y, w: has_alpha
    float4 a_frame_info;     // x: width, y: height, z: format_mode, w: flip_y
    float4 a_hdr_params;
    float4 a_view_params;
    float4 a_viewport_uv;
    float4 a_extra_params;
};

cbuffer ScopeParams : register(b1) {
    uint  s_mode;            // 0=Histogram, 1=WaveformLuma, 2=RgbParade, 3=Vectorscope
    uint  s_stride;          // spatial subsample stride (1 or 2)
    uint  s_out_w;           // output scope texture width (512 or 256)
    uint  s_out_h;           // output scope texture height (256)
    float s_black_threshold; // normalized luma threshold for GPU autocrop
    float s_gain;            // brightness gain for scatter plots
    uint  s_pixel_count;     // total sampled pixels
    uint  s_pad;
};

Texture2D tex0 : register(t0);
Texture2D tex1 : register(t1);
Texture2D tex2 : register(t2);
Texture2D tex3 : register(t3);
SamplerState sampLinear : register(s0);

// u0: Histogram [4 * 256]: 0..255=R, 256..511=G, 512..767=B, 768..1023=Y
// u1: 2D scatter density grid [3 * 256 * 256] (channel * 65536 + y * 256 + x)
// u2: Autocrop bounding box [4]: {min_x, min_y, max_x, max_y}
RWStructuredBuffer<uint> rwHist   : register(u0);
RWStructuredBuffer<uint> rwGrid   : register(u1);
RWStructuredBuffer<uint> rwBounds : register(u2);

float3 decodePixelRgb(uint px, uint py, out float out_y, out float out_cb, out float out_cr) {
    float fw = max(a_frame_info.x, 1.0);
    float fh = max(a_frame_info.y, 1.0);
    float2 uv = float2((px + 0.5) / fw, (py + 0.5) / fh);
    float2 suv = float2(uv.x, (a_frame_info.w > 0.5) ? (1.0 - uv.y) : uv.y);
    float2 cuv = clamp(suv + a_chroma_params.yz, 0.0, 1.0);
    int fmt = (int)(a_frame_info.z + 0.5);

    float3 rgb = float3(0.0, 0.0, 0.0);
    if (fmt == 3) {
        rgb = tex0.SampleLevel(sampLinear, suv, 0).rgb * a_range_params.x;
    } else if (fmt == 1) {
        rgb.r = tex0.SampleLevel(sampLinear, suv, 0).r * a_range_params.x;
        rgb.g = tex1.SampleLevel(sampLinear, suv, 0).r * a_range_params.x;
        rgb.b = tex2.SampleLevel(sampLinear, suv, 0).r * a_range_params.x;
    } else if (fmt == 2) {
        float y = (tex0.SampleLevel(sampLinear, suv, 0).r * a_range_params.x - a_range_params.y) * a_range_params.z;
        rgb = float3(y, y, y);
    } else if (fmt == 4) {
        int ipx = (int)px;
        int ipy = (int)py;
        int ex = ipx & ~1;
        int ox = min(ex + 1, max((int)a_frame_info.x - 1, 0));
        float y = (tex0.Load(int3(ipx, ipy, 0)).r - a_range_params.y) * a_range_params.z;
        float u = (tex0.Load(int3(ex, ipy, 0)).g - a_range_params.w) * a_chroma_params.x;
        float v = (tex0.Load(int3(ox, ipy, 0)).g - a_range_params.w) * a_chroma_params.x;
        float3 yuv = float3(y, u, v);
        rgb = float3(dot(a_yuv_row0.xyz, yuv), dot(a_yuv_row1.xyz, yuv), dot(a_yuv_row2.xyz, yuv));
    } else {
        float y_raw = tex0.SampleLevel(sampLinear, suv, 0).r * a_range_params.x;
        float u_raw = tex1.SampleLevel(sampLinear, cuv, 0).r * a_range_params.x;
        float v_raw = tex2.SampleLevel(sampLinear, cuv, 0).r * a_range_params.x;
        float y = (y_raw - a_range_params.y) * a_range_params.z;
        float u = (u_raw - a_range_params.w) * a_chroma_params.x;
        float v = (v_raw - a_range_params.w) * a_chroma_params.x;
        float3 yuv = float3(y, u, v);
        rgb = float3(dot(a_yuv_row0.xyz, yuv), dot(a_yuv_row1.xyz, yuv), dot(a_yuv_row2.xyz, yuv));
    }

    rgb = saturate(rgb);
    out_y  = saturate(dot(rgb, float3(0.2126, 0.7152, 0.0722)));
    out_cb = clamp((rgb.b - out_y) / 1.8556, -0.5, 0.5);
    out_cr = clamp((rgb.r - out_y) / 1.5748, -0.5, 0.5);
    return rgb;
}

[numthreads(16, 16, 1)]
void CSAnalyze(uint3 tid : SV_DispatchThreadID) {
    uint fw = (uint)a_frame_info.x;
    uint fh = (uint)a_frame_info.y;
    uint px = tid.x * s_stride;
    uint py = tid.y * s_stride;
    if (px >= fw || py >= fh) {
        return;
    }

    float y, cb, cr;
    float3 rgb = decodePixelRgb(px, py, y, cb, cr);

    uint br = (uint)(rgb.r * 255.0 + 0.5);
    uint bg = (uint)(rgb.g * 255.0 + 0.5);
    uint bb = (uint)(rgb.b * 255.0 + 0.5);
    uint by = (uint)(y * 255.0 + 0.5);

    InterlockedAdd(rwHist[br], 1);
    InterlockedAdd(rwHist[256 + bg], 1);
    InterlockedAdd(rwHist[512 + bb], 1);
    InterlockedAdd(rwHist[768 + by], 1);

    if (y > s_black_threshold) {
        InterlockedMin(rwBounds[0], px);
        InterlockedMin(rwBounds[1], py);
        InterlockedMax(rwBounds[2], px);
        InterlockedMax(rwBounds[3], py);
    }

    if (s_mode == 1) {
        uint gx = min((px * 256) / max(fw, 1u), 255u);
        uint gy = 255u - by;
        InterlockedAdd(rwGrid[gy * 256u + gx], 1);
    } else if (s_mode == 2) {
        uint col = min((px * 85u) / max(fw, 1u), 84u);
        InterlockedAdd(rwGrid[(255u - br) * 256u + col], 1);
        InterlockedAdd(rwGrid[65536u + (255u - bg) * 256u + (85u + col)], 1);
        InterlockedAdd(rwGrid[131072u + (255u - bb) * 256u + (170u + col)], 1);
    } else if (s_mode == 3) {
        uint vx = (uint)clamp((cb + 0.5) * 255.0 + 0.5, 0.0, 255.0);
        uint vy = (uint)clamp((0.5 - cr) * 255.0 + 0.5, 0.0, 255.0);
        InterlockedAdd(rwGrid[vy * 256u + vx], 1);
    }
}

StructuredBuffer<uint> srHist : register(t0);
StructuredBuffer<uint> srGrid : register(t1);
RWTexture2D<unorm float4> rwOut : register(u0);

[numthreads(16, 16, 1)]
void CSRenderScope(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= s_out_w || tid.y >= s_out_h) {
        return;
    }

    float2 uv = float2((tid.x + 0.5) / (float)s_out_w, (tid.y + 0.5) / (float)s_out_h);
    float3 col = float3(0.06, 0.07, 0.09);

    // Subtle 25% IRE horizontal graticule
    if (tid.y == 0 || tid.y == s_out_h / 4 || tid.y == s_out_h / 2 ||
        tid.y == (3 * s_out_h) / 4 || tid.y == s_out_h - 1) {
        col = float3(0.16, 0.19, 0.24);
    }

    if (s_mode == 0) {
        // RGB + Luma Histogram
        uint bin = min((tid.x * 256u) / max(s_out_w, 1u), 255u);
        float norm = max((float)s_pixel_count / 36.0, 1.0);
        float hr = saturate(log2(1.0 + (float)srHist[bin]) / log2(1.0 + norm));
        float hg = saturate(log2(1.0 + (float)srHist[256u + bin]) / log2(1.0 + norm));
        float hb = saturate(log2(1.0 + (float)srHist[512u + bin]) / log2(1.0 + norm));
        float hy = saturate(log2(1.0 + (float)srHist[768u + bin]) / log2(1.0 + norm));
        float py = 1.0 - uv.y;

        if (py <= hy) col = lerp(col, float3(0.55, 0.60, 0.68), 0.35);
        if (py <= hr) col += float3(0.75, 0.14, 0.18) * 0.55;
        if (py <= hg) col += float3(0.14, 0.75, 0.32) * 0.55;
        if (py <= hb) col += float3(0.18, 0.45, 0.90) * 0.55;
    } else if (s_mode == 1) {
        // Luma Waveform
        uint gx = min((tid.x * 256u) / max(s_out_w, 1u), 255u);
        uint gy = min((tid.y * 256u) / max(s_out_h, 1u), 255u);
        float v = (float)srGrid[gy * 256u + gx];
        float intensity = saturate(log2(1.0 + v * s_gain) / 7.5);
        col += float3(0.28, 0.85, 0.98) * intensity;
    } else if (s_mode == 2) {
        // RGB Parade
        uint gx = min((tid.x * 256u) / max(s_out_w, 1u), 255u);
        uint gy = min((tid.y * 256u) / max(s_out_h, 1u), 255u);
        if (gx == 85u || gx == 170u) {
            col = float3(0.22, 0.25, 0.32);
        }
        float ir = saturate(log2(1.0 + (float)srGrid[gy * 256u + gx] * s_gain) / 7.0);
        float ig = saturate(log2(1.0 + (float)srGrid[65536u + gy * 256u + gx] * s_gain) / 7.0);
        float ib = saturate(log2(1.0 + (float)srGrid[131072u + gy * 256u + gx] * s_gain) / 7.0);
        col += float3(ir * 0.95, ig * 0.90, ib * 0.98);
    } else {
        // Vectorscope with circular graticule + crosshair + skin-tone I-line
        float2 centered = float2(uv.x - 0.5, 0.5 - uv.y) * 2.0;
        float dist = length(centered);
        if (abs(dist - 0.75) < 0.012 || abs(dist - 0.375) < 0.010 ||
            abs(centered.x) < 0.008 || abs(centered.y) < 0.008) {
            col = float3(0.20, 0.24, 0.30);
        }
        // Skin-tone axis (~123 deg in Cb/Cr plane -> (-0.54, +0.84))
        float2 i_dir = normalize(float2(-0.54, 0.84));
        float proj = dot(centered, i_dir);
        float perp = abs(dot(centered, float2(-i_dir.y, i_dir.x)));
        if (proj > 0.0 && proj < 0.78 && perp < 0.010) {
            col = float3(0.55, 0.42, 0.25);
        }

        uint vx = min((tid.x * 256u) / max(s_out_w, 1u), 255u);
        uint vy = min((tid.y * 256u) / max(s_out_h, 1u), 255u);
        float v = (float)srGrid[vy * 256u + vx];
        float intensity = saturate(log2(1.0 + v * s_gain) / 6.5);
        float cb = (float)vx / 255.0 - 0.5;
        float cr = 0.5 - (float)vy / 255.0;
        float3 tint = saturate(float3(0.65 + 1.5748 * cr, 0.65 - 0.1873 * cb - 0.4681 * cr,
                                      0.65 + 1.8556 * cb));
        col = lerp(col, tint, intensity);
    }

    rwOut[tid.xy] = float4(saturate(col), 1.0);
}
)HLSL";

}  // namespace avsprism::render
