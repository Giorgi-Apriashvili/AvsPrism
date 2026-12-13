#include "ui/ThemeManager.h"

#include <QApplication>
#include <QByteArray>
#include <QFont>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QStyleFactory>
#include <QSvgRenderer>

namespace avsprism::ui {

ThemeColors ThemeManager::colors(AppTheme theme) {
    if (theme == AppTheme::Light) {
        return ThemeColors{
            .window_bg = QColor(0xF3, 0xF5, 0xF9),
            .panel_bg = QColor(0xFF, 0xFF, 0xFF),
            .control_bg = QColor(0xEA, 0xEE, 0xF5),
            .border = QColor(0xD2, 0xD8, 0xE2),
            .text_primary = QColor(0x18, 0x1C, 0x24),
            .text_muted = QColor(0x5B, 0x65, 0x77),
            .accent = QColor(0x00, 0x67, 0xC0),
            .cache_bar = QColor(0x16, 0xA3, 0x4A),
            .error = QColor(0xDC, 0x26, 0x26),
        };
    }
    return ThemeColors{
        .window_bg = QColor(0x14, 0x16, 0x1B),
        .panel_bg = QColor(0x1B, 0x1E, 0x26),
        .control_bg = QColor(0x25, 0x2A, 0x36),
        .border = QColor(0x2E, 0x34, 0x43),
        .text_primary = QColor(0xEC, 0xF0, 0xF8),
        .text_muted = QColor(0x8D, 0x97, 0xAA),
        .accent = QColor(0x4C, 0xC2, 0xFF),
        .cache_bar = QColor(0x2E, 0xCC, 0x71),
        .error = QColor(0xF8, 0x71, 0x71),
    };
}

void ThemeManager::apply(QApplication& app, AppTheme theme) {
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    const auto c = colors(theme);

    QFont ui_font(QStringLiteral("Segoe UI Variable Text"), 9);
    ui_font.setStyleStrategy(QFont::PreferAntialias);
    app.setFont(ui_font);

    QPalette pal;
    pal.setColor(QPalette::Window, c.window_bg);
    pal.setColor(QPalette::WindowText, c.text_primary);
    pal.setColor(QPalette::Base, c.panel_bg);
    pal.setColor(QPalette::AlternateBase, c.control_bg);
    pal.setColor(QPalette::Text, c.text_primary);
    pal.setColor(QPalette::Button, c.control_bg);
    pal.setColor(QPalette::ButtonText, c.text_primary);
    pal.setColor(QPalette::Highlight, c.accent);
    pal.setColor(QPalette::HighlightedText,
                 theme == AppTheme::Dark ? QColor(0x0B, 0x0E, 0x14) : QColor(0xFF, 0xFF, 0xFF));
    pal.setColor(QPalette::PlaceholderText, c.text_muted);
    pal.setColor(QPalette::ToolTipBase, c.panel_bg);
    pal.setColor(QPalette::ToolTipText, c.text_primary);
    app.setPalette(pal);

    const QString qss = QStringLiteral(R"(
        QMainWindow, QDialog { background: %1; color: %5; }
        QMenuBar { background: %1; color: %5; border-bottom: 1px solid %4; padding: 2px 6px; }
        QMenuBar::item { padding: 4px 10px; border-radius: 4px; }
        QMenuBar::item:selected { background: %3; }
        QMenu { background: %2; color: %5; border: 1px solid %4; border-radius: 6px; padding: 4px; }
        QMenu::item { padding: 6px 24px 6px 12px; border-radius: 4px; }
        QMenu::item:selected { background: %3; }
        QToolBar { background: %2; border: none; border-bottom: 1px solid %4; spacing: 4px; padding: 4px 8px; }
        QToolButton, QPushButton {
            background: %3; color: %5; border: 1px solid %4; border-radius: 5px;
            padding: 4px 10px; min-height: 22px;
        }
        QToolButton:hover, QPushButton:hover { border-color: %7; }
        QToolButton:checked, QPushButton:checked { background: %7; color: #0B0E14; border-color: %7; }
        QComboBox, QSpinBox, QLineEdit {
            background: %3; color: %5; border: 1px solid %4; border-radius: 5px;
            padding: 3px 8px; min-height: 22px;
        }
        QComboBox:hover, QSpinBox:hover, QLineEdit:focus { border-color: %7; }
        QTabWidget::pane { border: 1px solid %4; background: %2; }
        QTabBar::tab {
            background: %1; color: %6; padding: 7px 14px; border: 1px solid %4;
            border-bottom: none; border-top-left-radius: 6px; border-top-right-radius: 6px;
            margin-right: 2px;
        }
        QTabBar::tab:selected { background: %2; color: %5; border-top: 2px solid %7; }
        QTabBar::tab:hover:!selected { background: %3; color: %5; }
        QDockWidget::title {
            background: %2; color: %6; padding: 6px 10px; border-bottom: 1px solid %4;
            font-weight: 600;
        }
        QPlainTextEdit {
            background: %2; color: %5; border: none; selection-background-color: %7;
        }
        QStatusBar { background: %2; color: %6; border-top: 1px solid %4; }
        QStatusBar::item { border: none; }
        QSplitter::handle { background: %4; width: 2px; height: 2px; }
        QScrollBar:vertical { background: %1; width: 10px; margin: 0; }
        QScrollBar::handle:vertical { background: %4; border-radius: 4px; min-height: 24px; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar:horizontal { background: %1; height: 10px; margin: 0; }
        QScrollBar::handle:horizontal { background: %4; border-radius: 4px; min-width: 24px; }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
    )")
                            .arg(c.window_bg.name(), c.panel_bg.name(), c.control_bg.name(),
                                 c.border.name(), c.text_primary.name(), c.text_muted.name(),
                                 c.accent.name());

    app.setStyleSheet(qss);
}

QIcon ThemeManager::makeSvgIcon(std::string_view svg_body, const QColor& stroke_or_fill, int size) {
    QString svg = QStringLiteral(
                      "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' "
                      "fill='none' stroke='%1' stroke-width='2' stroke-linecap='round' "
                      "stroke-linejoin='round'>%2</svg>")
                      .arg(stroke_or_fill.name(),
                           QString::fromUtf8(svg_body.data(), static_cast<qsizetype>(svg_body.size())));

    QSvgRenderer renderer(svg.toUtf8());
    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    renderer.render(&painter, QRectF(0, 0, size, size));
    return QIcon(pm);
}

}  // namespace avsprism::ui
