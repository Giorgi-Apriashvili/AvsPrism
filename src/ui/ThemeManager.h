#pragma once

#include <QColor>
#include <QFont>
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
    QColor rail_bg;
    QColor panel_bg;
    QColor control_bg;
    QColor control_hover;
    QColor border;
    QColor text_primary;
    QColor text_secondary;
    QColor text_muted;
    QColor accent;
    QColor accent_fg;
    QColor secondary_accent;
    QColor cache_bar;
    QColor warning;
    QColor error;
};

class ThemeManager final {
public:
    static void apply(QApplication& app, AppTheme theme);
    [[nodiscard]] static ThemeColors colors(AppTheme theme);

    [[nodiscard]] static QString preferredUiFontFamily();
    [[nodiscard]] static QString preferredMonoFontFamily();
    [[nodiscard]] static QFont makeMonoFont(double point_size = 9.5);

    [[nodiscard]] static QIcon makeSvgIcon(std::string_view svg_body, const QColor& stroke_color,
                                           int size = 18, bool filled = false);
    [[nodiscard]] static QIcon makeAppIcon();
};

}  // namespace avsprism::ui
