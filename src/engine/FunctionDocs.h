#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace avsprism::engine {

struct ParamDoc {
    std::string name;
    std::string default_value;
    std::optional<double> min_value;
    std::optional<double> max_value;
    std::string description;
};

struct FunctionDoc {
    std::string name;
    std::string summary;
    std::vector<ParamDoc> params;
};

class FunctionDocs final {
public:
    void loadCoreDefaults();

    // Imports AvsPmod-style filter definition lines such as:
    //   Tweak(clip, float "hue"=0.0 (-180.0 to 180.0), float "sat"=1.0 (0.0 to 10.0))
    // Returns the number of function definitions imported.
    std::size_t importAvsPmodText(std::string_view text);
    std::size_t importAvsPmodFile(const std::filesystem::path& path);

    void upsert(FunctionDoc doc);

    [[nodiscard]] const FunctionDoc* find(std::string_view name) const noexcept;
    [[nodiscard]] const ParamDoc* findParam(std::string_view func_name,
                                            std::string_view param_name) const noexcept;
    [[nodiscard]] std::size_t count() const noexcept { return docs_.size(); }

private:
    std::unordered_map<std::string, FunctionDoc> docs_;
};

}  // namespace avsprism::engine
