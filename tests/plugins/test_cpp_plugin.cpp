#include <avisynth.h>

#include <algorithm>
#include <cstdint>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

const AVS_Linkage* AVS_linkage = nullptr;

namespace {

class PrismCppGainFilter final : public GenericVideoFilter {
public:
    PrismCppGainFilter(PClip child, int delta, bool write_props, IScriptEnvironment* env)
        : GenericVideoFilter(child), delta_(delta), write_props_(write_props) {
        if (!vi.IsPlanar() || vi.BitsPerComponent() != 8) {
            env->ThrowError("PrismCppGain: requires 8-bit planar clip");
        }
    }

    PVideoFrame __stdcall GetFrame(int n, IScriptEnvironment* env) override {
        PVideoFrame src = child->GetFrame(n, env);
        PVideoFrame dst = env->NewVideoFrameP(vi, &src);

        const int h = src->GetHeight(PLANAR_Y);
        const int w = src->GetRowSize(PLANAR_Y);
        const std::uint8_t* sp = src->GetReadPtr(PLANAR_Y);
        std::uint8_t* dp = dst->GetWritePtr(PLANAR_Y);
        const int spitch = src->GetPitch(PLANAR_Y);
        const int dpitch = dst->GetPitch(PLANAR_Y);

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const int v = std::clamp(static_cast<int>(sp[y * spitch + x]) + delta_, 0, 255);
                dp[y * dpitch + x] = static_cast<std::uint8_t>(v);
            }
        }

        if (!vi.IsY()) {
            const int planes[2] = {PLANAR_U, PLANAR_V};
            for (int plane : planes) {
                env->BitBlt(dst->GetWritePtr(plane), dst->GetPitch(plane), src->GetReadPtr(plane),
                            src->GetPitch(plane), src->GetRowSize(plane), src->GetHeight(plane));
            }
        }

        if (write_props_) {
            AVSMap* props = env->getFramePropsRW(dst);
            env->propSetInt(props, "PrismCppFrame", n, PROPAPPENDMODE_REPLACE);
            env->propSetFloat(props, "PrismCppDelta", static_cast<double>(delta_) + 0.25,
                              PROPAPPENDMODE_REPLACE);
            const char* tag = "cpp_v14_ok";
            env->propSetDataH(props, "PrismCppTag", tag, static_cast<int>(std::strlen(tag)),
                              PROPDATATYPEHINT_UTF8, PROPAPPENDMODE_REPLACE);
            const unsigned char blob[4] = {0xDE, 0xAD, 0xBE, 0xEF};
            env->propSetDataH(props, "PrismCppBlob", reinterpret_cast<const char*>(blob), 4,
                              PROPDATATYPEHINT_BINARY, PROPAPPENDMODE_REPLACE);
        }

        return dst;
    }

    int __stdcall SetCacheHints(int cachehints, int frame_range) override {
        (void)frame_range;
        return (cachehints == CACHE_GET_MTMODE) ? MT_NICE_FILTER : 0;
    }

private:
    int delta_ = 0;
    bool write_props_ = false;
};

class PrismCppSerializedFilter final : public GenericVideoFilter {
public:
    PrismCppSerializedFilter(PClip child, int offset)
        : GenericVideoFilter(child), offset_(offset) {}

    PVideoFrame __stdcall GetFrame(int n, IScriptEnvironment* env) override {
        ++frames_processed_;
        PVideoFrame src = child->GetFrame(n, env);
        PVideoFrame dst = env->NewVideoFrameP(vi, &src);

        const int h = src->GetHeight(PLANAR_Y);
        const int w = src->GetRowSize(PLANAR_Y);
        const std::uint8_t* sp = src->GetReadPtr(PLANAR_Y);
        std::uint8_t* dp = dst->GetWritePtr(PLANAR_Y);
        const int spitch = src->GetPitch(PLANAR_Y);
        const int dpitch = dst->GetPitch(PLANAR_Y);

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const int v = std::clamp(static_cast<int>(sp[y * spitch + x]) + offset_, 0, 255);
                dp[y * dpitch + x] = static_cast<std::uint8_t>(v);
            }
        }
        if (!vi.IsY()) {
            const int planes[2] = {PLANAR_U, PLANAR_V};
            for (int plane : planes) {
                env->BitBlt(dst->GetWritePtr(plane), dst->GetPitch(plane), src->GetReadPtr(plane),
                            src->GetPitch(plane), src->GetRowSize(plane), src->GetHeight(plane));
            }
        }

        AVSMap* props = env->getFramePropsRW(dst);
        env->propSetInt(props, "PrismSerializedCount", frames_processed_, PROPAPPENDMODE_REPLACE);
        return dst;
    }

    int __stdcall SetCacheHints(int cachehints, int frame_range) override {
        (void)frame_range;
        return (cachehints == CACHE_GET_MTMODE) ? MT_SERIALIZED : 0;
    }

private:
    int offset_ = 0;
    std::int64_t frames_processed_ = 0;
};

class PrismCppFaultFilter final : public GenericVideoFilter {
public:
    explicit PrismCppFaultFilter(PClip child) : GenericVideoFilter(child) {}

    PVideoFrame __stdcall GetFrame(int n, IScriptEnvironment* env) override {
        if (n >= 5) {
            volatile int* bad = nullptr;
            *bad = 42;
        }
        return child->GetFrame(n, env);
    }

    int __stdcall SetCacheHints(int cachehints, int frame_range) override {
        (void)frame_range;
        return (cachehints == CACHE_GET_MTMODE) ? MT_SERIALIZED : 0;
    }
};

class PrismCppHardCrashFilter final : public GenericVideoFilter {
public:
    PrismCppHardCrashFilter(PClip child, int crash_frame)
        : GenericVideoFilter(child), crash_frame_(crash_frame) {}

    PVideoFrame __stdcall GetFrame(int n, IScriptEnvironment* env) override {
        if (n >= crash_frame_) {
#ifdef _WIN32
            // Simulates an uncatchable fatal plugin crash (STATUS_STACK_BUFFER_OVERRUN)
            // that in-process SEH cannot intercept, proving true worker process isolation.
            TerminateProcess(GetCurrentProcess(), 0xC0000409u);
#endif
        }
        return child->GetFrame(n, env);
    }

    int __stdcall SetCacheHints(int cachehints, int frame_range) override {
        (void)frame_range;
        return (cachehints == CACHE_GET_MTMODE) ? MT_SERIALIZED : 0;
    }

private:
    int crash_frame_ = 2;
};

AVSValue __cdecl createGain(AVSValue args, void* user_data, IScriptEnvironment* env) {
    (void)user_data;
    return new PrismCppGainFilter(args[0].AsClip(), args[1].AsInt(10), args[2].AsBool(true), env);
}

AVSValue __cdecl createSerialized(AVSValue args, void* user_data, IScriptEnvironment* env) {
    (void)user_data;
    (void)env;
    return new PrismCppSerializedFilter(args[0].AsClip(), args[1].AsInt(1));
}

AVSValue __cdecl createFault(AVSValue args, void* user_data, IScriptEnvironment* env) {
    (void)user_data;
    (void)env;
    return new PrismCppFaultFilter(args[0].AsClip());
}

AVSValue __cdecl createHardCrash(AVSValue args, void* user_data, IScriptEnvironment* env) {
    (void)user_data;
    (void)env;
    return new PrismCppHardCrashFilter(args[0].AsClip(), args[1].AsInt(2));
}

AVSValue __cdecl sum64(AVSValue args, void* user_data, IScriptEnvironment* env) {
    (void)user_data;
    (void)env;
    return AVSValue(static_cast<std::int64_t>(args[0].AsLong() + args[1].AsLong()));
}

AVSValue __cdecl scale64(AVSValue args, void* user_data, IScriptEnvironment* env) {
    (void)user_data;
    (void)env;
    return AVSValue(args[0].AsFloat() * args[1].AsFloat(2.0));
}

}  // namespace

extern "C" __declspec(dllexport) const char* __stdcall AvisynthPluginInit3(
    IScriptEnvironment* env, const AVS_Linkage* const vectors) {
    AVS_linkage = vectors;
    env->AddFunction("PrismCppGain", "c[delta]i[write_props]b", createGain, nullptr);
    env->AddFunction("PrismCppSerialized", "c[offset]i", createSerialized, nullptr);
    env->AddFunction("PrismCppFault", "c", createFault, nullptr);
    env->AddFunction("PrismCppHardCrash", "c[crash_frame]i", createHardCrash, nullptr);
    env->AddFunction("PrismCppSum64", "ii", sum64, nullptr);
    env->AddFunction("PrismCppScale64", "f[factor]f", scale64, nullptr);
    return "AvsPrism C++ Compatibility Test Plugin";
}
