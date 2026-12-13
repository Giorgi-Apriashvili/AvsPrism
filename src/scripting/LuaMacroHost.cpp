#include "scripting/LuaMacroHost.h"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

#include <sstream>

namespace avsprism::scripting {

namespace {

constexpr const char* kCtxRegistryKey = "avsprism_macro_ctx";

struct MacroRuntimeCtx {
    const MacroHostCallbacks* cb = nullptr;
    std::ostringstream log;
    std::uint64_t remaining_instructions = 0;
};

MacroRuntimeCtx* getCtx(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, kCtxRegistryKey);
    auto* ctx = static_cast<MacroRuntimeCtx*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return ctx;
}

void instructionHook(lua_State* L, lua_Debug*) {
    auto* ctx = getCtx(L);
    if (ctx == nullptr) {
        return;
    }
    constexpr std::uint64_t kStep = 10000ULL;
    if (ctx->remaining_instructions <= kStep) {
        luaL_error(L, "Macro exceeded instruction limit (possible infinite loop)");
        return;
    }
    ctx->remaining_instructions -= kStep;
}

int luaPrint(lua_State* L) {
    auto* ctx = getCtx(L);
    const int n = lua_gettop(L);
    for (int i = 1; i <= n; ++i) {
        std::size_t len = 0;
        const char* s = luaL_tolstring(L, i, &len);
        if (ctx != nullptr && s != nullptr) {
            if (i > 1) {
                ctx->log << '\t';
            }
            ctx->log.write(s, static_cast<std::streamsize>(len));
        }
        lua_pop(L, 1);
    }
    if (ctx != nullptr) {
        ctx->log << '\n';
    }
    return 0;
}

int avspGetText(lua_State* L) {
    auto* ctx = getCtx(L);
    const std::string txt = (ctx && ctx->cb && ctx->cb->get_text) ? ctx->cb->get_text() : "";
    lua_pushlstring(L, txt.data(), txt.size());
    return 1;
}

int avspSetText(lua_State* L) {
    std::size_t len = 0;
    const char* s = luaL_checklstring(L, 1, &len);
    if (auto* ctx = getCtx(L); ctx && ctx->cb && ctx->cb->set_text) {
        ctx->cb->set_text(std::string(s, len));
    }
    return 0;
}

int avspInsertText(lua_State* L) {
    std::size_t len = 0;
    const char* s = luaL_checklstring(L, 1, &len);
    if (auto* ctx = getCtx(L); ctx && ctx->cb && ctx->cb->insert_text) {
        ctx->cb->insert_text(std::string(s, len));
    }
    return 0;
}

int avspGetFrame(lua_State* L) {
    auto* ctx = getCtx(L);
    const int f = (ctx && ctx->cb && ctx->cb->get_frame) ? ctx->cb->get_frame() : 0;
    lua_pushinteger(L, f);
    return 1;
}

int avspSeek(lua_State* L) {
    const int f = static_cast<int>(luaL_checkinteger(L, 1));
    if (auto* ctx = getCtx(L); ctx && ctx->cb && ctx->cb->seek) {
        ctx->cb->seek(f);
    }
    return 0;
}

int avspGetClipInfo(lua_State* L) {
    auto* ctx = getCtx(L);
    if (!ctx || !ctx->cb || !ctx->cb->get_clip_info) {
        lua_pushnil(L);
        return 1;
    }
    const auto ci = ctx->cb->get_clip_info();
    if (!ci.has_value()) {
        lua_pushnil(L);
        return 1;
    }
    lua_newtable(L);
    lua_pushinteger(L, ci->width);
    lua_setfield(L, -2, "width");
    lua_pushinteger(L, ci->height);
    lua_setfield(L, -2, "height");
    lua_pushnumber(L, ci->fps());
    lua_setfield(L, -2, "fps");
    lua_pushinteger(L, ci->fps_num);
    lua_setfield(L, -2, "fps_num");
    lua_pushinteger(L, ci->fps_den);
    lua_setfield(L, -2, "fps_den");
    lua_pushinteger(L, ci->num_frames);
    lua_setfield(L, -2, "num_frames");
    lua_pushlstring(L, ci->format.name.data(), ci->format.name.size());
    lua_setfield(L, -2, "format");
    return 1;
}

int avspGetFrameProp(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    auto* ctx = getCtx(L);
    if (!ctx || !ctx->cb || !ctx->cb->get_current_frame) {
        lua_pushnil(L);
        return 1;
    }
    auto frame = ctx->cb->get_current_frame();
    if (!frame) {
        lua_pushnil(L);
        return 1;
    }
    const auto* prop = frame->properties.find(key);
    if (prop == nullptr) {
        lua_pushnil(L);
        return 1;
    }
    if (prop->kind == avs::FramePropertyValue::Kind::Int && !prop->ints.empty()) {
        lua_pushinteger(L, prop->ints[0]);
    } else if (prop->kind == avs::FramePropertyValue::Kind::Float && !prop->floats.empty()) {
        lua_pushnumber(L, prop->floats[0]);
    } else if (prop->kind == avs::FramePropertyValue::Kind::Utf8String && !prop->strings.empty()) {
        lua_pushlstring(L, prop->strings[0].data(), prop->strings[0].size());
    } else {
        const std::string disp = prop->formatDisplay();
        lua_pushlstring(L, disp.data(), disp.size());
    }
    return 1;
}

int avspGetPixel(lua_State* L) {
    const int x = static_cast<int>(luaL_checkinteger(L, 1));
    const int y = static_cast<int>(luaL_checkinteger(L, 2));
    auto* ctx = getCtx(L);
    if (!ctx || !ctx->cb || !ctx->cb->get_current_frame) {
        lua_pushnil(L);
        return 1;
    }
    auto frame = ctx->cb->get_current_frame();
    if (!frame) {
        lua_pushnil(L);
        return 1;
    }
    const auto sample = frame->samplePixel(x, y);
    if (!sample.valid) {
        lua_pushnil(L);
        return 1;
    }
    lua_newtable(L);
    for (int i = 0; i < sample.component_count; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        if (sample.is_float) {
            lua_pushnumber(L, sample.float_values[idx]);
        } else {
            lua_pushinteger(L, static_cast<lua_Integer>(sample.int_values[idx]));
        }
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

int avspToggleBookmark(lua_State* L) {
    const int frame = static_cast<int>(luaL_checkinteger(L, 1));
    const char* title = luaL_optstring(L, 2, "");
    if (auto* ctx = getCtx(L); ctx && ctx->cb && ctx->cb->toggle_bookmark) {
        ctx->cb->toggle_bookmark(frame, title);
    }
    return 0;
}

int avspAddTrim(lua_State* L) {
    const int a = static_cast<int>(luaL_checkinteger(L, 1));
    const int b = static_cast<int>(luaL_checkinteger(L, 2));
    if (auto* ctx = getCtx(L); ctx && ctx->cb && ctx->cb->add_trim) {
        ctx->cb->add_trim(a, b);
    }
    return 0;
}

int avspReload(lua_State* L) {
    if (auto* ctx = getCtx(L); ctx && ctx->cb && ctx->cb->reload) {
        ctx->cb->reload();
    }
    return 0;
}

constexpr luaL_Reg kAvspFuncs[] = {
    {"log", luaPrint},
    {"get_text", avspGetText},
    {"set_text", avspSetText},
    {"insert_text", avspInsertText},
    {"get_frame", avspGetFrame},
    {"seek", avspSeek},
    {"get_clip_info", avspGetClipInfo},
    {"get_frame_prop", avspGetFrameProp},
    {"get_pixel", avspGetPixel},
    {"toggle_bookmark", avspToggleBookmark},
    {"add_trim", avspAddTrim},
    {"reload", avspReload},
    {nullptr, nullptr},
};

}  // namespace

MacroRunResult LuaMacroHost::runMacro(std::string_view lua_source,
                                      const MacroHostCallbacks& callbacks) const {
    MacroRunResult res;
    lua_State* L = luaL_newstate();
    if (L == nullptr) {
        res.error_message = "Failed to allocate Lua 5.4 VM";
        return res;
    }

    struct StateGuard {
        lua_State* s = nullptr;
        ~StateGuard() {
            if (s != nullptr) {
                lua_close(s);
            }
        }
    } guard{L};

    // Open sandboxed standard libraries (no raw io/os/package shell access)
    luaL_requiref(L, "_G", luaopen_base, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(L, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    lua_pop(L, 1);

    // Remove unsafe base functions inside sandbox
    lua_pushnil(L);
    lua_setglobal(L, "dofile");
    lua_pushnil(L);
    lua_setglobal(L, "loadfile");

    MacroRuntimeCtx ctx;
    ctx.cb = &callbacks;
    ctx.remaining_instructions = instruction_limit_;
    lua_pushlightuserdata(L, &ctx);
    lua_setfield(L, LUA_REGISTRYINDEX, kCtxRegistryKey);

    lua_pushcfunction(L, luaPrint);
    lua_setglobal(L, "print");

    luaL_newlib(L, kAvspFuncs);
    lua_setglobal(L, "avsp");

    lua_sethook(L, instructionHook, LUA_MASKCOUNT, 10000);

    const int load_rc =
        luaL_loadbufferx(L, lua_source.data(), lua_source.size(), "=macro.lua", "t");
    if (load_rc != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        res.error_message = err ? err : "Lua syntax error";
        res.output_log = ctx.log.str();
        return res;
    }

    const int call_rc = lua_pcall(L, 0, 0, 0);
    res.output_log = ctx.log.str();
    if (call_rc != LUA_OK) {
        const char* err = lua_tostring(L, -1);
        res.error_message = err ? err : "Lua runtime error";
        return res;
    }

    res.success = true;
    return res;
}

}  // namespace avsprism::scripting
