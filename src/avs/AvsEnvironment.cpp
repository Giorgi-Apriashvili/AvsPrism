#include "avs/AvsClip.h"
#include "avs/AvsEnvironment.h"
#include "avs/AvsSehGuard.h"

#include <format>

namespace avsprism::avs {

namespace {

std::string pathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string_view trimView(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' ||
                          s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' ||
                          s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

}  // namespace

AvsEnvironment::~AvsEnvironment() {
    if (env_ != nullptr && library_ != nullptr) {
        library_->destroyRawEnvironment(env_);
        env_ = nullptr;
    }
}

std::expected<std::shared_ptr<AvsEnvironment>, ScriptError> AvsEnvironment::create(
    std::shared_ptr<AvsLibrary> library) {
    if (!library) {
        return std::unexpected(ScriptError{.message = "Null AvsLibrary passed to AvsEnvironment"});
    }
    auto raw_env = library->createRawEnvironment();
    if (!raw_env.has_value()) {
        return std::unexpected(ScriptError{.message = raw_env.error(),
                                           .raw_message = raw_env.error()});
    }
    return std::shared_ptr<AvsEnvironment>(new AvsEnvironment(std::move(library), *raw_env));
}

std::expected<void, ScriptError> AvsEnvironment::setWorkingDir(
    const std::filesystem::path& directory) {
    if (directory.empty() || api()->avs_set_working_dir == nullptr) {
        return {};
    }
    const std::string dir_utf8 = pathToUtf8(directory);
    auto res = sehInvoke([this, &dir_utf8]() {
        return api()->avs_set_working_dir(env_, dir_utf8.c_str());
    });
    if (!res.has_value()) {
        return std::unexpected(ScriptError{.message = res.error(),
                                           .raw_message = res.error(),
                                           .is_hardware_fault = true});
    }
    return {};
}

std::expected<void, ScriptError> AvsEnvironment::addAutoloadDir(
    const std::filesystem::path& directory, bool to_front) {
    if (directory.empty() || api()->avs_invoke == nullptr) {
        return {};
    }
    std::scoped_lock lock(library_->lifecycleMutex());
    const std::string dir_utf8 = pathToUtf8(directory);
    auto res = sehInvoke([this, &dir_utf8, to_front]() -> AVS_Value {
        AVS_Value args[3] = {
            avs_new_value_string(dir_utf8.c_str()),
            avs_new_value_bool(to_front ? 1 : 0),
            avs_new_value_bool(1),  // utf8=true (AviSynth+ 3.7.6+)
        };
        const char* names[3] = {nullptr, "toFront", "utf8"};
        AVS_Value ret = api()->avs_invoke(env_, "AddAutoloadDir", avs_new_value_array(args, 3),
                                          names);
        if (avs_is_error(ret)) {
            api()->avs_release_value(ret);
            ret = api()->avs_invoke(env_, "AddAutoloadDir", avs_new_value_array(args, 2), names);
        }
        return ret;
    });

    if (!res.has_value()) {
        return std::unexpected(ScriptError{.message = res.error(),
                                           .raw_message = res.error(),
                                           .is_hardware_fault = true});
    }
    AVS_Value val = *res;
    const bool failed = avs_is_error(val) != 0;
    std::string err_text;
    if (failed) {
        if (const char* e = avs_as_error(val); e != nullptr) {
            err_text = e;
        }
    }
    api()->avs_release_value(val);
    if (failed) {
        return std::unexpected(parseAvsError(err_text));
    }
    return {};
}

int AvsEnvironment::setMemoryMax(int megabytes) noexcept {
    if (api()->avs_set_memory_max == nullptr) {
        return 0;
    }
    return api()->avs_set_memory_max(env_, megabytes);
}

std::optional<std::string> AvsEnvironment::getVarString(std::string_view name) const {
    const std::string key(name);
    if (api()->avs_get_var_try != nullptr) {
        AVS_Value val = avs_void;
        if (api()->avs_get_var_try(env_, key.c_str(), &val) != 0) {
            std::optional<std::string> out;
            if (avs_is_string(val)) {
                if (const char* s = avs_as_string(val); s != nullptr) {
                    out = std::string(s);
                }
            }
            api()->avs_release_value(val);
            return out;
        }
        return std::nullopt;
    }

    if (api()->avs_get_var != nullptr) {
        AVS_Value val = api()->avs_get_var(env_, key.c_str());
        std::optional<std::string> out;
        if (avs_is_string(val)) {
            if (const char* s = avs_as_string(val); s != nullptr) {
                out = std::string(s);
            }
        }
        api()->avs_release_value(val);
        return out;
    }
    return std::nullopt;
}

std::vector<std::string> AvsEnvironment::listAutoloadDirs() const {
    std::vector<std::string> dirs;
    if (api()->avs_invoke == nullptr) {
        return dirs;
    }
    std::scoped_lock lock(library_->lifecycleMutex());
    AVS_Value arg = avs_new_value_bool(1);
    const char* names[1] = {"utf8"};
    AVS_Value ret = api()->avs_invoke(env_, "ListAutoloadDirs", avs_new_value_array(&arg, 1),
                                      names);
    if (avs_is_error(ret)) {
        api()->avs_release_value(ret);
        ret = api()->avs_invoke(env_, "ListAutoloadDirs", avs_new_value_array(nullptr, 0), nullptr);
    }
    if (avs_is_string(ret)) {
        if (const char* s = avs_as_string(ret); s != nullptr) {
            std::string_view sv(s);
            while (!sv.empty()) {
                const auto pos = sv.find('\n');
                const auto line = trimView(pos == std::string_view::npos ? sv : sv.substr(0, pos));
                if (!line.empty()) {
                    dirs.emplace_back(line);
                }
                if (pos == std::string_view::npos) {
                    break;
                }
                sv.remove_prefix(pos + 1);
            }
        }
    }
    api()->avs_release_value(ret);
    return dirs;
}

bool AvsEnvironment::functionExists(std::string_view name) const noexcept {
    if (api()->avs_function_exists == nullptr) {
        return false;
    }
    std::scoped_lock lock(library_->lifecycleMutex());
    const std::string key(name);
    return api()->avs_function_exists(env_, key.c_str()) != 0;
}

void AvsEnvironment::setScriptPathVars(const std::filesystem::path& script_path) {
    if (api()->avs_set_global_var == nullptr || api()->avs_save_string == nullptr) {
        return;
    }
    const auto set_saved_str = [this](const char* var_name, const std::string& val) {
        const char* saved =
            api()->avs_save_string(env_, val.c_str(), static_cast<int>(val.size()));
        if (saved != nullptr) {
            api()->avs_set_global_var(env_, var_name, avs_new_value_string(saved));
        }
    };

    if (script_path.empty()) {
        set_saved_str("$ScriptName$", "<unsaved>");
        set_saved_str("$ScriptFile$", "<unsaved>");
        set_saved_str("$ScriptDir$", "");
        return;
    }

    const std::string full = pathToUtf8(script_path);
    const std::string file = pathToUtf8(script_path.filename());
    std::string dir = pathToUtf8(script_path.parent_path());
    if (!dir.empty() && dir.back() != '\\' && dir.back() != '/') {
        dir.push_back('\\');
    }
    set_saved_str("$ScriptName$", full);
    set_saved_str("$ScriptFile$", file);
    set_saved_str("$ScriptDir$", dir);
    if (script_path.has_parent_path()) {
        (void)setWorkingDir(script_path.parent_path());
    }
}

std::expected<EvalResult, ScriptError> AvsEnvironment::evalScript(
    std::string_view script_utf8, const std::filesystem::path& script_path) {
    std::scoped_lock lock(library_->lifecycleMutex());
    setScriptPathVars(script_path);

    const std::string script_str(script_utf8);
    const std::string name_str =
        script_path.empty() ? std::string("<unsaved>") : pathToUtf8(script_path);

    auto invoke_res = sehInvoke([this, &script_str, &name_str]() -> AVS_Value {
        AVS_Value args[2] = {
            avs_new_value_string(script_str.c_str()),
            avs_new_value_string(name_str.c_str()),
        };
        return api()->avs_invoke(env_, "Eval", avs_new_value_array(args, 2), nullptr);
    });

    if (!invoke_res.has_value()) {
        return std::unexpected(ScriptError{.message = invoke_res.error(),
                                           .raw_message = invoke_res.error(),
                                           .is_hardware_fault = true});
    }

    AVS_Value val = *invoke_res;
    if (avs_is_error(val)) {
        const char* raw_err = avs_as_error(val);
        ScriptError err = parseAvsError(raw_err != nullptr ? raw_err : "Unknown AviSynth error");
        api()->avs_release_value(val);
        return std::unexpected(std::move(err));
    }

    EvalResult out;
    if (!avs_defined(val)) {
        out.kind = EvalValueKind::Void;
        out.display_value = "<void>";
    } else if (avs_is_clip(val)) {
        out.kind = EvalValueKind::Clip;
        AVS_Clip* raw_clip = api()->avs_take_clip(val, env_);
        if (raw_clip == nullptr) {
            const char* env_err =
                api()->avs_get_error != nullptr ? api()->avs_get_error(env_) : nullptr;
            api()->avs_release_value(val);
            return std::unexpected(parseAvsError(
                env_err != nullptr ? env_err : "Failed to extract clip from Eval result"));
        }
        out.clip = AvsClip::adopt(library_, env_, shared_from_this(), raw_clip);
        out.display_value = "<clip>";
    } else if (avs_is_bool(val)) {
        out.kind = EvalValueKind::Bool;
        out.bool_value = avs_as_bool(val) != 0;
        out.display_value = out.bool_value ? "true" : "false";
    } else if (avs_is_int(val)) {
        out.kind = EvalValueKind::Int;
        out.int_value = avs_as_long(val);
        out.display_value = std::to_string(out.int_value);
    } else if (avs_is_float(val)) {
        out.kind = EvalValueKind::Float;
        out.float_value = avs_as_float(val);
        out.display_value = std::format("{:.15g}", out.float_value);
    } else if (avs_is_string(val)) {
        out.kind = EvalValueKind::String;
        if (const char* s = avs_as_string(val); s != nullptr) {
            out.string_value = s;
        }
        out.display_value = out.string_value;
    } else if (avs_is_array(val)) {
        out.kind = EvalValueKind::Array;
        out.display_value = std::format("<array[{}]>", avs_array_size(val));
    } else if (api()->avs_val_is_function != nullptr && api()->avs_val_is_function(val) != 0) {
        out.kind = EvalValueKind::Function;
        out.display_value = "<function>";
    }

    api()->avs_release_value(val);
    return out;
}

std::expected<std::unique_ptr<AvsClip>, ScriptError> AvsEnvironment::evalClip(
    std::string_view script_utf8, const std::filesystem::path& script_path) {
    auto res = evalScript(script_utf8, script_path);
    if (!res.has_value()) {
        return std::unexpected(std::move(res.error()));
    }
    if (res->kind != EvalValueKind::Clip || !res->clip) {
        return std::unexpected(ScriptError{
            .message = std::format("Script did not return a video clip (returned {})",
                                   res->display_value),
            .raw_message = res->display_value,
        });
    }
    return std::move(res->clip);
}

std::expected<std::string, ScriptError> AvsEnvironment::dumpFilterGraph(const AvsClip& clip,
                                                                        int mode) {
    if (api()->avs_invoke == nullptr || api()->avs_set_to_clip == nullptr) {
        return std::unexpected(ScriptError{.message = "DumpFilterGraph API unavailable"});
    }
    // DumpFilterGraph writes to a file; we capture via an in-memory temp path or return mode info.
    const auto temp_file =
        std::filesystem::temp_directory_path() / "avsprism_filter_graph.dot";
    const std::string path_utf8 = pathToUtf8(temp_file);

    auto invoke_res = sehInvoke([this, &clip, &path_utf8, mode]() -> AVS_Value {
        AVS_Value clip_val = avs_void;
        api()->avs_set_to_clip(&clip_val, clip.raw());
        AVS_Value args[4] = {
            clip_val,
            avs_new_value_string(path_utf8.c_str()),
            avs_new_value_int(mode),
            avs_new_value_bool(1),  // utf8=true
        };
        const char* names[4] = {nullptr, "outfile", "mode", "utf8"};
        AVS_Value ret = api()->avs_invoke(env_, "DumpFilterGraph", avs_new_value_array(args, 4),
                                          names);
        if (avs_is_error(ret)) {
            api()->avs_release_value(ret);
            ret = api()->avs_invoke(env_, "DumpFilterGraph", avs_new_value_array(args, 3), names);
        }
        api()->avs_release_value(clip_val);
        return ret;
    });

    if (!invoke_res.has_value()) {
        return std::unexpected(ScriptError{.message = invoke_res.error(),
                                           .is_hardware_fault = true});
    }
    AVS_Value ret = *invoke_res;
    if (avs_is_error(ret)) {
        const char* e = avs_as_error(ret);
        ScriptError err = parseAvsError(e != nullptr ? e : "DumpFilterGraph failed");
        api()->avs_release_value(ret);
        return std::unexpected(std::move(err));
    }
    api()->avs_release_value(ret);
    return path_utf8;
}

}  // namespace avsprism::avs
