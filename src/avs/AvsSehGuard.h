#pragma once

#ifdef __cplusplus
#include <expected>
#include <format>
#include <string>
#include <type_traits>
#include <utility>

extern "C" {
#endif

typedef void (*avsprism_seh_callback)(void* ctx);

// Invokes fn(ctx) inside an MSVC Structured Exception Handling (SEH) guard.
// Returns 1 on normal completion, 0 if a hardware/OS exception was caught.
int avsprism_seh_call(avsprism_seh_callback fn, void* ctx, unsigned long* out_exception_code);

// Decodes a Win32 SEH exception code into a human-readable identifier.
const char* avsprism_seh_code_name(unsigned long exception_code);

#ifdef __cplusplus
}  // extern "C"

namespace avsprism::avs {

// Executes a callable inside an SEH barrier so third-party plugin faults
// (e.g., access violations) convert into clean std::expected diagnostics.
template <typename Fn>
    requires std::is_invocable_v<Fn>
[[nodiscard]] auto sehInvoke(Fn&& fn) -> std::expected<std::invoke_result_t<Fn>, std::string> {
    using Result = std::invoke_result_t<Fn>;

    if constexpr (std::is_void_v<Result>) {
        struct Context {
            Fn* func;
        } ctx{&fn};

        unsigned long code = 0;
        const int ok = avsprism_seh_call(
            [](void* raw) { (*static_cast<Context*>(raw)->func)(); }, &ctx, &code);
        if (ok == 0) {
            return std::unexpected(std::format("Plugin hardware exception: {} (0x{:08X})",
                                               avsprism_seh_code_name(code), code));
        }
        return {};
    } else {
        struct Context {
            Fn* func;
            std::expected<Result, std::string> result = std::unexpected(std::string{});
        } ctx{&fn};

        unsigned long code = 0;
        const int ok = avsprism_seh_call(
            [](void* raw) {
                auto* c = static_cast<Context*>(raw);
                c->result = (*c->func)();
            },
            &ctx, &code);
        if (ok == 0) {
            return std::unexpected(std::format("Plugin hardware exception: {} (0x{:08X})",
                                               avsprism_seh_code_name(code), code));
        }
        return std::move(ctx.result);
    }
}

}  // namespace avsprism::avs
#endif
