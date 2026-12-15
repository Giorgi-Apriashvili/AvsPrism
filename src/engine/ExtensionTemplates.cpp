#include "engine/ExtensionTemplates.h"

#include <algorithm>
#include <cctype>

namespace avsprism::engine {

namespace {

std::string pathToUtf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

char toLowerAscii(char c) noexcept {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

std::string normalizeLineEndings(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            out.push_back('\n');
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

}  // namespace

std::string ExtensionTemplateSet::normalizeExtension(std::string_view ext) {
    while (!ext.empty() && std::isspace(static_cast<unsigned char>(ext.front())) != 0) {
        ext.remove_prefix(1);
    }
    while (!ext.empty() && std::isspace(static_cast<unsigned char>(ext.back())) != 0) {
        ext.remove_suffix(1);
    }
    if (ext == "*") {
        return "*";
    }
    while (!ext.empty() && ext.front() == '.') {
        ext.remove_prefix(1);
    }
    if (ext.empty()) {
        return {};
    }
    std::string out;
    out.reserve(ext.size());
    for (char c : ext) {
        const auto uc = static_cast<unsigned char>(c);
        if (std::isspace(uc) != 0 || c == '=' || c == '/' || c == '\\' || c == '[' || c == ']' ||
            c == '>' || c == '<' || c == '"' || c == '*' || c == '?') {
            return {};
        }
        out.push_back(toLowerAscii(c));
    }
    return out;
}

ExtensionTemplateSet ExtensionTemplateSet::defaults() {
    ExtensionTemplateSet set;
    set.customized = false;
    set.entries = {
        {"avi", "AVISource(***)"},
        {"avs", "Import(***)"},
        {"avsi", "Import(***)"},
        {"bmp", "ImageSource(***)"},
        {"d2v", "MPEG2Source(***)"},
        {"dga", "AVCSource(***)"},
        {"dgi", "DGSource(***)"},
        {"dll", "LoadPlugin(***)"},
        {"flac", "LWLibavAudioSource(***)"},
        {"flv", "DirectShowSource(***)"},
        {"jpeg", "ImageSource(***)"},
        {"jpg", "ImageSource(***)"},
        {"m2ts", "DirectShowSource(***)\n#LWLibavVideoSource(***)"},
        {"mkv",
         "DirectShowSource(***)\n#v=LWLibavVideoSource(***)\n#a=LWLibavAudioSource(***)\n"
         "#AudioDub(v, a)"},
        {"mov", "DirectShowSource(***)\n#LSMASHVideoSource(***)"},
        {"mp3", "DirectShowSource(***)\n#LWLibavAudioSource(***)"},
        {"mp4",
         "DirectShowSource(***)\n#v=LSMASHVideoSource(***)\n#a=LSMASHAudioSource(***)\n"
         "#AudioDub(v, a)"},
        {"mpeg", "DirectShowSource(***)"},
        {"mpg", "DirectShowSource(***)"},
        {"png", "ImageSource(***)"},
        {"tif", "ImageSource(***)"},
        {"tiff", "ImageSource(***)"},
        {"ts", "DirectShowSource(***)\n#LWLibavVideoSource(***)"},
        {"vob", "DirectShowSource(***)"},
        {"wav", "WAVSource(***)"},
        {"webm", "DirectShowSource(***)\n#LWLibavVideoSource(***)"},
        {"wmv", "DirectShowSource(***)"},
        {"*", "DirectShowSource(***)"},
    };
    set.sortEntries();
    return set;
}

void ExtensionTemplateSet::sortEntries() {
    std::sort(entries.begin(), entries.end(),
              [](const ExtensionTemplateEntry& a, const ExtensionTemplateEntry& b) {
                  if (a.extension == "*") {
                      return false;
                  }
                  if (b.extension == "*") {
                      return true;
                  }
                  return a.extension < b.extension;
              });
}

const ExtensionTemplateEntry* ExtensionTemplateSet::findForExtension(
    std::string_view ext) const noexcept {
    const std::string norm = normalizeExtension(ext);
    if (norm.empty()) {
        return nullptr;
    }
    for (const auto& entry : entries) {
        if (entry.extension == norm) {
            return &entry;
        }
    }
    return nullptr;
}

const ExtensionTemplateEntry* ExtensionTemplateSet::resolveForPath(
    const std::filesystem::path& file_path) const noexcept {
    const std::string ext_utf8 = pathToUtf8(file_path.extension());
    if (const auto* exact = findForExtension(ext_utf8)) {
        return exact;
    }
    return findForExtension("*");
}

bool ExtensionTemplateSet::setTemplate(std::string_view ext, std::string tmpl) {
    const std::string norm = normalizeExtension(ext);
    if (norm.empty()) {
        return false;
    }
    std::string clean = normalizeLineEndings(tmpl);
    for (auto& entry : entries) {
        if (entry.extension == norm) {
            entry.tmpl = std::move(clean);
            customized = true;
            return true;
        }
    }
    entries.push_back(ExtensionTemplateEntry{norm, std::move(clean)});
    customized = true;
    sortEntries();
    return true;
}

bool ExtensionTemplateSet::removeExtension(std::string_view ext) {
    const std::string norm = normalizeExtension(ext);
    if (norm.empty()) {
        return false;
    }
    const auto it = std::find_if(entries.begin(), entries.end(),
                                 [&norm](const ExtensionTemplateEntry& e) {
                                     return e.extension == norm;
                                 });
    if (it == entries.end()) {
        return false;
    }
    entries.erase(it);
    customized = true;
    return true;
}

std::string escapeTemplateForIni(std::string_view tmpl) {
    const std::string norm = normalizeLineEndings(tmpl);
    std::string out;
    out.reserve(norm.size() + 8);
    for (char c : norm) {
        switch (c) {
            case '\\': out.append("\\\\"); break;
            case '\n': out.append("\\n"); break;
            case '\t': out.append("\\t"); break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

std::string unescapeTemplateFromIni(std::string_view escaped) {
    std::string out;
    out.reserve(escaped.size());
    for (std::size_t i = 0; i < escaped.size(); ++i) {
        if (escaped[i] == '\\' && i + 1 < escaped.size()) {
            const char next = escaped[++i];
            switch (next) {
                case '\\': out.push_back('\\'); break;
                case 'n': out.push_back('\n'); break;
                case 't': out.push_back('\t'); break;
                case 'r': break;
                default:
                    out.push_back('\\');
                    out.push_back(next);
                    break;
            }
        } else {
            out.push_back(escaped[i]);
        }
    }
    return out;
}

}  // namespace avsprism::engine
