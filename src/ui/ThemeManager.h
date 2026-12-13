#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

#include <cstdint>
#include <string_view>

class QApplication;

namespace avsprism::ui {

enum class AppTheme : std::uint8_t {
    Dark = 0,
    Light,
};

struct ThemeColors {
    QColor window_bg;
    QColor panel_bg;
    QColor control_bg;
    QColor border;
    QColor text_primary;
    QColor text_muted;
    QColor accent;
    QColor cache_bar;
    QColor error;
};

class ThemeManager final {
public:
    static void apply(QApplication& app, AppTheme theme);
    [[nodiscard]] static ThemeColors colors(AppTheme theme);
    [[nodiscard]] static QIcon makeSvgIcon(std::string_view svg_body, const QColor& stroke_or_fill,
                                           int size = 18);
};

}  // namespace avsprism::ui
