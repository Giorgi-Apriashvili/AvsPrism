#include <avisynth_c_loader.h>

#include <stdint.h>
#include <stdlib.h>

static AVS_Library* g_avs = NULL;
static int g_from_init2 = 0;

typedef struct PrismCInvertState {
    int bias;
} PrismCInvertState;

static AVS_VideoFrame* AVSC_CC prism_c_get_frame(AVS_FilterInfo* fi, int n) {
    AVS_VideoFrame* src = g_avs->avs_get_frame(fi->child, n);
    if (src == NULL) {
        return NULL;
    }

    AVS_VideoFrame* dst =
        (g_avs->has_at_least_v9_1 && g_avs->avs_new_video_frame_p != NULL)
            ? g_avs->avs_new_video_frame_p(fi->env, &fi->vi, src)
            : g_avs->avs_new_video_frame_a(fi->env, &fi->vi, AVS_FRAME_ALIGN);

    const PrismCInvertState* st = (const PrismCInvertState*)fi->user_data;
    const int bias = st != NULL ? st->bias : 0;

    const int h = g_avs->avs_get_height_p(src, AVS_PLANAR_Y);
    const int w = g_avs->avs_get_row_size_p(src, AVS_PLANAR_Y);
    const BYTE* sp = g_avs->avs_get_read_ptr_p(src, AVS_PLANAR_Y);
    BYTE* dp = g_avs->avs_get_write_ptr_p(dst, AVS_PLANAR_Y);
    const int spitch = g_avs->avs_get_pitch_p(src, AVS_PLANAR_Y);
    const int dpitch = g_avs->avs_get_pitch_p(dst, AVS_PLANAR_Y);

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int val = (255 - (int)sp[y * spitch + x]) + bias;
            if (val < 0) val = 0;
            if (val > 255) val = 255;
            dp[y * dpitch + x] = (BYTE)val;
        }
    }

    if (g_avs->avs_is_y == NULL || !g_avs->avs_is_y(&fi->vi)) {
        const int planes[2] = {AVS_PLANAR_U, AVS_PLANAR_V};
        for (int i = 0; i < 2; ++i) {
            const int p = planes[i];
            g_avs->avs_bit_blt(fi->env, g_avs->avs_get_write_ptr_p(dst, p),
                               g_avs->avs_get_pitch_p(dst, p), g_avs->avs_get_read_ptr_p(src, p),
                               g_avs->avs_get_pitch_p(src, p), g_avs->avs_get_row_size_p(src, p),
                               g_avs->avs_get_height_p(src, p));
        }
    }

    if (g_avs->has_at_least_v9 && g_avs->avs_get_frame_props_rw != NULL &&
        g_avs->avs_prop_set_int != NULL) {
        AVS_Map* props = g_avs->avs_get_frame_props_rw(fi->env, dst);
        if (props != NULL) {
            g_avs->avs_prop_set_int(fi->env, props, "PrismCPluginInit2", g_from_init2 ? 1 : 0,
                                    AVS_PROPAPPENDMODE_REPLACE);
            g_avs->avs_prop_set_int(fi->env, props, "PrismCBias", bias, AVS_PROPAPPENDMODE_REPLACE);
        }
    }

    g_avs->avs_release_video_frame(src);
    return dst;
}

static int AVSC_CC prism_c_set_cache_hints(AVS_FilterInfo* fi, int cachehints, int frame_range) {
    (void)fi;
    (void)frame_range;
    return (cachehints == AVS_CACHE_GET_MTMODE) ? AVS_MT_NICE_FILTER : 0;
}

static void AVSC_CC prism_c_free_filter(AVS_FilterInfo* fi) {
    if (fi != NULL && fi->user_data != NULL) {
        free(fi->user_data);
        fi->user_data = NULL;
    }
}

static AVS_Value AVSC_CC create_invert_luma(AVS_ScriptEnvironment* env, AVS_Value args,
                                            void* user_data) {
    (void)user_data;
    AVS_FilterInfo* fi = NULL;
    AVS_Clip* clip = g_avs->avs_new_c_filter(env, &fi, avs_array_elt(args, 0), 1);
    if (clip == NULL || fi == NULL) {
        return avs_new_value_error("PrismCInvertLuma: failed to allocate filter");
    }

    if (!avs_is_planar(&fi->vi) ||
        (g_avs->avs_bits_per_component != NULL && g_avs->avs_bits_per_component(&fi->vi) != 8)) {
        g_avs->avs_release_clip(clip);
        return avs_new_value_error("PrismCInvertLuma: requires 8-bit planar clip");
    }

    PrismCInvertState* st = (PrismCInvertState*)calloc(1, sizeof(PrismCInvertState));
    if (st == NULL) {
        g_avs->avs_release_clip(clip);
        return avs_new_value_error("PrismCInvertLuma: out of memory");
    }

    const AVS_Value bias_arg = avs_array_elt(args, 1);
    st->bias = avs_defined(bias_arg) ? avs_as_int(bias_arg) : 0;

    fi->user_data = st;
    fi->get_frame = prism_c_get_frame;
    fi->set_cache_hints = prism_c_set_cache_hints;
    fi->free_filter = prism_c_free_filter;

    AVS_Value ret = avs_void;
    g_avs->avs_set_to_clip(&ret, clip);
    g_avs->avs_release_clip(clip);
    return ret;
}

static AVS_Value AVSC_CC echo_int64(AVS_ScriptEnvironment* env, AVS_Value args, void* user_data) {
    (void)env;
    (void)user_data;
    const int64_t val = avs_as_long(avs_array_elt(args, 0));
    AVS_Value ret = avs_void;
    if (g_avs->has_64bit_values && g_avs->avs_set_to_long != NULL) {
        g_avs->avs_set_to_long(&ret, val + 100);
    } else {
        ret = avs_new_value_int((int)(val + 100));
    }
    return ret;
}

static AVS_Value AVSC_CC echo_double(AVS_ScriptEnvironment* env, AVS_Value args, void* user_data) {
    (void)env;
    (void)user_data;
    const double val = avs_as_float(avs_array_elt(args, 0));
    AVS_Value ret = avs_void;
    if (g_avs->has_64bit_values && g_avs->avs_set_to_double != NULL) {
        g_avs->avs_set_to_double(&ret, val * 0.5);
    } else {
        ret = avs_new_value_float((float)(val * 0.5));
    }
    return ret;
}

AVSC_EXPORT const char* AVSC_CC avisynth_c_plugin_init(AVS_ScriptEnvironment* env) {
    if (g_avs == NULL) {
        g_avs = avs_load_library(NULL);
        if (g_avs == NULL) {
            return "PrismCPlugin: failed to load AviSynth";
        }
    }
    avs_library_detect_plugin_env(g_avs, env, g_from_init2);
    g_avs->avs_add_function(env, "PrismCInvertLuma", "c[bias]i", create_invert_luma, NULL);
    g_avs->avs_add_function(env, "PrismCInt64Echo", "i", echo_int64, NULL);
    g_avs->avs_add_function(env, "PrismCDoubleEcho", "f", echo_double, NULL);
    return "AvsPrism C (init2) Compatibility Test Plugin";
}

AVSC_EXPORT const char* AVSC_CC avisynth_c_plugin_init2(AVS_ScriptEnvironment* env) {
    g_from_init2 = 1;
    return avisynth_c_plugin_init(env);
}
