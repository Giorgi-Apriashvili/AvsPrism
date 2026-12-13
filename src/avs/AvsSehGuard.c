#include "avs/AvsSehGuard.h"

#ifdef _MSC_VER
#include <windows.h>

static int avsprism_seh_filter(unsigned long code, unsigned long* out_code) {
    if (code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (out_code != NULL) {
        *out_code = code;
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

int avsprism_seh_call(avsprism_seh_callback fn, void* ctx, unsigned long* out_exception_code) {
    if (out_exception_code != NULL) {
        *out_exception_code = 0;
    }
    if (fn == NULL) {
        return 1;
    }
    __try {
        fn(ctx);
        return 1;
    } __except (avsprism_seh_filter(GetExceptionCode(), out_exception_code)) {
        return 0;
    }
}

const char* avsprism_seh_code_name(unsigned long exception_code) {
    switch (exception_code) {
        case EXCEPTION_ACCESS_VIOLATION: return "EXCEPTION_ACCESS_VIOLATION";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
        case EXCEPTION_DATATYPE_MISALIGNMENT: return "EXCEPTION_DATATYPE_MISALIGNMENT";
        case EXCEPTION_FLT_DENORMAL_OPERAND: return "EXCEPTION_FLT_DENORMAL_OPERAND";
        case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
        case EXCEPTION_FLT_INVALID_OPERATION: return "EXCEPTION_FLT_INVALID_OPERATION";
        case EXCEPTION_FLT_OVERFLOW: return "EXCEPTION_FLT_OVERFLOW";
        case EXCEPTION_ILLEGAL_INSTRUCTION: return "EXCEPTION_ILLEGAL_INSTRUCTION";
        case EXCEPTION_IN_PAGE_ERROR: return "EXCEPTION_IN_PAGE_ERROR";
        case EXCEPTION_INT_DIVIDE_BY_ZERO: return "EXCEPTION_INT_DIVIDE_BY_ZERO";
        case EXCEPTION_INT_OVERFLOW: return "EXCEPTION_INT_OVERFLOW";
        case EXCEPTION_PRIV_INSTRUCTION: return "EXCEPTION_PRIV_INSTRUCTION";
        case EXCEPTION_STACK_OVERFLOW: return "EXCEPTION_STACK_OVERFLOW";
        case 0xE06D7363UL: return "MSVC_CXX_EXCEPTION";
        default: return "UNKNOWN_SEH_EXCEPTION";
    }
}
#else
int avsprism_seh_call(avsprism_seh_callback fn, void* ctx, unsigned long* out_exception_code) {
    if (out_exception_code != NULL) {
        *out_exception_code = 0;
    }
    if (fn != NULL) {
        fn(ctx);
    }
    return 1;
}

const char* avsprism_seh_code_name(unsigned long exception_code) {
    (void)exception_code;
    return "SEH_UNAVAILABLE";
}
#endif
