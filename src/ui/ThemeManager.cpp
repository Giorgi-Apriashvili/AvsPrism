#include "ui/ThemeManager.h"

#include <QApplication>
#include <QByteArray>
#include <QFontDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QStyleOption>
#include <QSvgRenderer>

static void initPrismUiIcons() {
    Q_INIT_RESOURCE(prism_ui_icons);
}

namespace avsprism::ui {

namespace {

class PrismProxyStyle final : public QProxyStyle {
public:
    explicit PrismProxyStyle(ThemeColors colors)
        : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))), colors_(colors) {}

    int styleHint(StyleHint hint, const QStyleOption* opt = nullptr, const QWidget* w = nullptr,
                  QStyleHintReturn* ret = nullptr) const override {
        if (hint == SH_UnderlineShortcut) {
            return 0;
        }
        return QProxyStyle::styleHint(hint, opt, w, ret);
    }

    void drawPrimitive(PrimitiveElement elem, const QStyleOption* opt, QPainter* p,
                       const QWidget* w = nullptr) const override {
        if (opt != nullptr &&
            (elem == PE_IndicatorArrowDown || elem == PE_IndicatorArrowUp ||
             elem == PE_IndicatorSpinDown || elem == PE_IndicatorSpinUp)) {
            const bool up = (elem == PE_IndicatorArrowUp || elem == PE_IndicatorSpinUp);
            const bool spin = (elem == PE_IndicatorSpinUp || elem == PE_IndicatorSpinDown);
            const bool enabled = (opt->state & State_Enabled) != 0;
            const bool hover = (opt->state & State_MouseOver) != 0;
            const QColor col =
                !enabled ? colors_.text_muted : (hover ? colors_.accent : colors_.text_secondary);

            p->save();
            p->setRenderHint(QPainter::Antialiasing, true);
            p->setPen(QPen(col, spin ? 1.4 : 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);

            const QPointF c = QRectF(opt->rect).center();
            const double dx = spin ? 2.6 : 3.6;
            const double dy = spin ? 1.4 : 2.1;
            QPainterPath path;
            if (up) {
                path.moveTo(c.x() - dx, c.y() + dy);
                path.lineTo(c.x(), c.y() - dy);
                path.lineTo(c.x() + dx, c.y() + dy);
            } else {
                path.moveTo(c.x() - dx, c.y() - dy);
                path.lineTo(c.x(), c.y() + dy);
                path.lineTo(c.x() + dx, c.y() - dy);
            }
            p->drawPath(path);
            p->restore();
            return;
        }
        QProxyStyle::drawPrimitive(elem, opt, p, w);
    }

    void drawControl(ControlElement elem, const QStyleOption* opt, QPainter* p,
                     const QWidget* w = nullptr) const override {
        if (elem == CE_Splitter && opt != nullptr) {
            const bool hover = (opt->state & State_MouseOver) != 0;
            p->save();
            p->fillRect(opt->rect, hover ? colors_.accent : colors_.border);
            p->setRenderHint(QPainter::Antialiasing, true);
            p->setPen(Qt::NoPen);
            p->setBrush(hover ? colors_.accent_fg : colors_.text_muted);
            const QRectF r(opt->rect);
            if (r.width() >= r.height()) {
                p->drawRoundedRect(QRectF(r.center().x() - 18.0, r.center().y() - 1.0, 36.0, 2.0),
                                   1.0, 1.0);
            } else {
                p->drawRoundedRect(QRectF(r.center().x() - 1.0, r.center().y() - 18.0, 2.0, 36.0),
                                   1.0, 1.0);
            }
            p->restore();
            return;
        }
        QProxyStyle::drawControl(elem, opt, p, w);
    }

private:
    ThemeColors colors_;
};

QString pickInstalledFont(std::initializer_list<const char*> candidates, const char* fallback) {
    static const QStringList installed = QFontDatabase::families();
    for (const char* name : candidates) {
        const QString qname = QString::fromLatin1(name);
        if (installed.contains(qname, Qt::CaseInsensitive)) {
            return qname;
        }
    }
    return QString::fromLatin1(fallback);
}

}  // namespace

QString ThemeManager::preferredUiFontFamily() {
    static const QString fam = pickInstalledFont(
        {"Inter", "Segoe UI Variable Text", "Segoe UI Variable Display", "Segoe UI"}, "Segoe UI");
    return fam;
}

QString ThemeManager::preferredMonoFontFamily() {
    static const QString fam = pickInstalledFont(
        {"JetBrains Mono", "Cascadia Code", "Cascadia Mono", "Fira Code", "Consolas"}, "Consolas");
    return fam;
}

QFont ThemeManager::makeMonoFont(double point_size) {
    QFont f(preferredMonoFontFamily());
    f.setPointSizeF(point_size);
    f.setStyleHint(QFont::Monospace);
    f.setStyleStrategy(QFont::PreferAntialias);
    return f;
}

ThemeColors ThemeManager::colors(AppTheme theme) {
    if (theme == AppTheme::Light) {
        return ThemeColors{
            .window_bg = QColor(0xF1, 0xF4, 0xF9),
            .rail_bg = QColor(0xE8, 0xED, 0xF5),
            .panel_bg = QColor(0xFF, 0xFF, 0xFF),
            .control_bg = QColor(0xE8, 0xEC, 0xF3),
            .control_hover = QColor(0xDC, 0xE3, 0xEE),
            .border = QColor(0xD0, 0xD8, 0xE5),
            .text_primary = QColor(0x0F, 0x17, 0x2A),
            .text_secondary = QColor(0x47, 0x55, 0x69),
            .text_muted = QColor(0x64, 0x74, 0x8B),
            .accent = QColor(0x02, 0x84, 0xC7),
            .accent_fg = QColor(0xFF, 0xFF, 0xFF),
            .secondary_accent = QColor(0x63, 0x66, 0xF1),
            .cache_bar = QColor(0x16, 0xA3, 0x4A),
            .warning = QColor(0xD9, 0x77, 0x06),
            .error = QColor(0xDC, 0x26, 0x26),
        };
    }
    return ThemeColors{
        .window_bg = QColor(0x0F, 0x11, 0x17),
        .rail_bg = QColor(0x13, 0x16, 0x1E),
        .panel_bg = QColor(0x17, 0x1B, 0x24),
        .control_bg = QColor(0x20, 0x25, 0x33),
        .control_hover = QColor(0x29, 0x30, 0x42),
        .border = QColor(0x26, 0x2D, 0x3D),
        .text_primary = QColor(0xED, 0xF1, 0xF7),
        .text_secondary = QColor(0xA3, 0xB0, 0xC4),
        .text_muted = QColor(0x6C, 0x78, 0x90),
        .accent = QColor(0x38, 0xBD, 0xF8),
        .accent_fg = QColor(0x09, 0x0D, 0x14),
        .secondary_accent = QColor(0x81, 0x8C, 0xF8),
        .cache_bar = QColor(0x34, 0xD3, 0x99),
        .warning = QColor(0xFB, 0xBF, 0x24),
        .error = QColor(0xF8, 0x71, 0x71),
    };
}

void ThemeManager::apply(QApplication& app, AppTheme theme) {
    static const int init_icons = []() {
        initPrismUiIcons();
        return 0;
    }();
    (void)init_icons;

    const auto c = colors(theme);
    app.setStyle(new PrismProxyStyle(c));

    QFont ui_font(preferredUiFontFamily());
    ui_font.setPointSizeF(9.5);
    ui_font.setStyleStrategy(QFont::PreferAntialias);
    ui_font.setHintingPreference(QFont::PreferNoHinting);
    app.setFont(ui_font);

    QPalette pal;
    pal.setColor(QPalette::Window, c.window_bg);
    pal.setColor(QPalette::WindowText, c.text_primary);
    pal.setColor(QPalette::Base, c.panel_bg);
    pal.setColor(QPalette::AlternateBase, c.rail_bg);
    pal.setColor(QPalette::Text, c.text_primary);
    pal.setColor(QPalette::Button, c.control_bg);
    pal.setColor(QPalette::ButtonText, c.text_primary);
    pal.setColor(QPalette::Highlight, c.accent);
    pal.setColor(QPalette::HighlightedText, c.accent_fg);
    pal.setColor(QPalette::PlaceholderText, c.text_muted);
    pal.setColor(QPalette::ToolTipBase, c.panel_bg);
    pal.setColor(QPalette::ToolTipText, c.text_primary);
    pal.setColor(QPalette::Disabled, QPalette::Text, c.text_muted);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, c.text_muted);
    app.setPalette(pal);

    const QString qss = QStringLiteral(R"(
        QMainWindow, QDialog { background: %1; color: %6; }
        QWidget { color: %6; }
        QLabel { background: transparent; }
        QLabel[role="section"] {
            color: %9; font-weight: 600; font-size: 8.5pt; letter-spacing: 0.4px;
            padding: 6px 0 3px 0; border-bottom: 1px solid %5;
        }
        QLabel[role="muted"] { color: %8; }
        QLabel[role="mono"] { font-family: '%12', Consolas, monospace; color: %7; }
        QLabel[role="badge"] {
            background: %3; color: %7; border: 1px solid %5; border-radius: 4px;
            padding: 2px 7px; font-family: '%12', Consolas, monospace; font-size: 8.5pt;
        }
        QMenuBar {
            background: %1; color: %7; border-bottom: 1px solid %5;
            padding: 2px 8px; spacing: 2px;
        }
        QMenuBar::item { padding: 4px 10px; border-radius: 5px; background: transparent; }
        QMenuBar::item:selected { background: %3; color: %6; }
        QMenu {
            background: %2; color: %6; border: 1px solid %5; border-radius: 8px; padding: 5px;
        }
        QMenu::item { padding: 6px 26px 6px 12px; border-radius: 5px; }
        QMenu::item:selected { background: %4; color: %6; }
        QMenu::separator { height: 1px; background: %5; margin: 4px 8px; }
        QToolTip {
            background: %2; color: %6; border: 1px solid %5; border-radius: 5px; padding: 4px 8px;
        }
        QToolButton, QPushButton {
            background: %3; color: %6; border: 1px solid %5; border-radius: 6px;
            padding: 4px 10px; min-height: 20px;
        }
        QToolButton:hover, QPushButton:hover { background: %4; border-color: %9; }
        QToolButton:pressed, QPushButton:pressed { background: %2; }
        QToolButton:checked, QPushButton:checked {
            background: %9; color: %10; border-color: %9; font-weight: 600;
        }
        QToolButton:disabled, QPushButton:disabled {
            background: %11; color: %8; border-color: %5;
        }
        QToolButton[compact="true"], QPushButton[compact="true"] {
            padding: 2px 6px; min-height: 18px; border-radius: 5px;
        }
        QToolButton[iconOnly="true"] {
            padding: 0px; min-height: 0px; border: 1px solid transparent;
            background: transparent; border-radius: 5px;
        }
        QToolButton[iconOnly="true"]:hover { background: %4; border-color: %5; }
        QToolButton[iconOnly="true"]:checked { background: %3; border-color: %9; }
        QPushButton[accent="true"] {
            background: %9; color: %10; border-color: %9; font-weight: 600;
        }
        QPushButton[accent="true"]:hover { border-color: %6; }
        QComboBox, QSpinBox, QDoubleSpinBox, QLineEdit {
            background: %3; color: %6; border: 1px solid %5; border-radius: 6px;
            padding: 3px 7px; min-height: 20px; selection-background-color: %9;
            selection-color: %10;
        }
        QComboBox:hover, QSpinBox:hover, QDoubleSpinBox:hover, QLineEdit:hover {
            border-color: %8;
        }
        QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus, QLineEdit:focus {
            border-color: %9; background: %2;
        }
        QComboBox::drop-down {
            subcontrol-origin: padding; subcontrol-position: top right; width: 20px;
            border: none; background: transparent;
        }
        QComboBox::down-arrow {
            image: url(:/icons/chevron_down_%13.svg);
            width: 11px; height: 11px;
        }
        QComboBox QAbstractItemView {
            background: %2; color: %6; border: 1px solid %5; border-radius: 6px;
            selection-background-color: %4; selection-color: %6; padding: 3px; outline: none;
        }
        QSpinBox::up-button, QSpinBox::down-button,
        QDoubleSpinBox::up-button, QDoubleSpinBox::down-button {
            width: 16px; border: none; background: transparent;
        }
        QSpinBox::up-button:hover, QSpinBox::down-button:hover,
        QDoubleSpinBox::up-button:hover, QDoubleSpinBox::down-button:hover {
            background: %4; border-radius: 3px;
        }
        QSpinBox::up-arrow, QDoubleSpinBox::up-arrow {
            image: url(:/icons/chevron_up_%13.svg);
            width: 9px; height: 9px;
        }
        QSpinBox::down-arrow, QDoubleSpinBox::down-arrow {
            image: url(:/icons/chevron_down_%13.svg);
            width: 9px; height: 9px;
        }
        QSlider::groove:horizontal {
            height: 4px; background: %5; border-radius: 2px;
        }
        QSlider::sub-page:horizontal {
            background: %9; border-radius: 2px;
        }
        QSlider::handle:horizontal {
            background: %6; border: 2px solid %9; width: 12px; height: 12px;
            margin: -5px 0; border-radius: 7px;
        }
        QSlider::handle:horizontal:hover { background: %9; }
        QCheckBox, QRadioButton { spacing: 8px; padding: 2px 0; color: %6; }
        QCheckBox:disabled, QRadioButton:disabled { color: %8; }
        QCheckBox::indicator, QRadioButton::indicator {
            width: 16px; height: 16px; border: 1px solid %8; background: %3;
        }
        QCheckBox::indicator { border-radius: 4px; }
        QRadioButton::indicator { border-radius: 8px; }
        QCheckBox::indicator:hover, QRadioButton::indicator:hover { border-color: %9; }
        QCheckBox::indicator:checked {
            background: %9; border-color: %9;
            image: url(:/icons/check_%13.svg);
        }
        QRadioButton::indicator:checked {
            background: %9; border-color: %9;
            image: url(:/icons/radio_%13.svg);
        }
        QCheckBox::indicator:disabled, QRadioButton::indicator:disabled {
            background: %11; border-color: %5;
        }
        QCheckBox::indicator:checked:disabled {
            background: %5; border-color: %5;
            image: url(:/icons/check_%13.svg);
        }
        QRadioButton::indicator:checked:disabled {
            background: %5; border-color: %5;
            image: url(:/icons/radio_%13.svg);
        }
        QTreeWidget, QListWidget {
            background: %2; alternate-background-color: %11; color: %6;
            border: 1px solid %5; border-radius: 6px; outline: none;
        }
        QTreeWidget::item, QListWidget::item { padding: 3px 6px; border-radius: 4px; }
        QTreeWidget::item:selected, QListWidget::item:selected {
            background: %4; color: %6;
        }
        QHeaderView::section {
            background: %11; color: %7; border: none; border-bottom: 1px solid %5;
            border-right: 1px solid %5; padding: 4px 8px; font-weight: 600; font-size: 8.5pt;
        }
        QTabWidget::pane { border: 1px solid %5; background: %2; border-radius: 6px; }
        QTabBar { background: transparent; qproperty-drawBase: 0; }
        QTabBar::tab {
            background: transparent; color: %8; padding: 6px 10px 6px 12px;
            border: 1px solid transparent; border-top: 2px solid transparent;
            border-bottom: none; border-top-left-radius: 6px; border-top-right-radius: 6px;
            margin-right: 2px;
        }
        QTabBar::tab:selected {
            background: %2; color: %6; border-left: 1px solid %5; border-right: 1px solid %5;
            border-top: 2px solid %9; border-bottom: none; font-weight: 600;
        }
        QTabBar::tab:hover:!selected { background: %3; color: %6; }
        QPlainTextEdit {
            background: %2; color: %6; border: 1px solid %5; border-radius: 6px;
            selection-background-color: %9; selection-color: %10;
        }
        QScrollArea { background: transparent; border: none; }
        QListWidget#SettingsNav {
            background: %11; border: none; border-radius: 0px;
            padding: 10px 8px; outline: none;
        }
        QListWidget#SettingsNav::item {
            padding: 8px 10px; border-radius: 6px; color: %7;
        }
        QListWidget#SettingsNav::item:hover { background: %4; color: %6; }
        QListWidget#SettingsNav::item:selected {
            background: %3; color: %9; font-weight: 600;
        }
        QFrame#SettingsDivider { background: %5; border: none; }
        QFrame#SettingsCard {
            background: %2; border: 1px solid %5; border-radius: 8px;
        }
        QFrame#TabStrip { background: %11; border-bottom: 1px solid %5; }
        QFrame#FindReplaceBar { background: %11; border-bottom: 1px solid %5; }
        QFrame#ToolRail { background: %11; border-left: 1px solid %5; }
        QFrame#ToolDrawer { background: %2; border-left: 1px solid %5; }
        QFrame#DrawerHeader { background: %11; border-bottom: 1px solid %5; }
        QFrame#ErrorStrip {
            background: rgba(185, 28, 28, 220); border-top: 1px solid #F87171;
            border-bottom: 1px solid #F87171;
        }
        QFrame#TransportFrame { background: %11; border-top: 1px solid %5; }
        QStatusBar {
            background: %11; color: %7; border-top: 1px solid %5; min-height: 28px;
        }
        QStatusBar::item { border: none; }
        QProgressBar#ActivityBar {
            background: %3; border: 1px solid %5; border-radius: 4px;
            min-height: 8px; max-height: 8px; min-width: 96px; max-width: 96px;
        }
        QProgressBar#ActivityBar::chunk {
            background: %9; border-radius: 3px;
        }
        QSplitter::handle { background: %5; }
        QSplitter::handle:vertical { height: 5px; }
        QSplitter::handle:horizontal { width: 5px; }
        QSplitter::handle:hover { background: %9; }
        QScrollBar:vertical { background: transparent; width: 10px; margin: 2px 1px; }
        QScrollBar::handle:vertical { background: %8; border-radius: 4px; min-height: 28px; }
        QScrollBar::handle:vertical:hover { background: %7; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }
        QScrollBar:horizontal { background: transparent; height: 10px; margin: 1px 2px; }
        QScrollBar::handle:horizontal { background: %8; border-radius: 4px; min-width: 28px; }
        QScrollBar::handle:horizontal:hover { background: %7; }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
        QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: none; }
    )")
                            .arg(c.window_bg.name(), c.panel_bg.name(), c.control_bg.name(),
                                 c.control_hover.name(), c.border.name(), c.text_primary.name(),
                                 c.text_secondary.name(), c.text_muted.name(), c.accent.name(),
                                 c.accent_fg.name(), c.rail_bg.name(), preferredMonoFontFamily(),
                                 theme == AppTheme::Dark ? QStringLiteral("dark")
                                                         : QStringLiteral("light"));

    app.setStyleSheet(qss);
}

QIcon ThemeManager::makeSvgIcon(std::string_view svg_body, const QColor& stroke_color, int size,
                                bool filled) {
    const QString fill_attr = filled ? stroke_color.name() : QStringLiteral("none");
    const QString svg = QStringLiteral(
                            "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' "
                            "color='%1' fill='%2' stroke='%1' stroke-width='1.85' "
                            "stroke-linecap='round' stroke-linejoin='round'>%3</svg>")
                            .arg(stroke_color.name(), fill_attr,
                                 QString::fromUtf8(svg_body.data(),
                                                   static_cast<qsizetype>(svg_body.size())));

    QSvgRenderer renderer(svg.toUtf8());
    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&painter, QRectF(0, 0, size, size));
    return QIcon(pm);
}

QIcon ThemeManager::makeAppIcon() {
    const QPixmap master(QStringLiteral(":/icons/avsprism.png"));
    if (!master.isNull()) {
        QIcon icon;
        for (int sz : {16, 24, 32, 48, 64, 128, 256}) {
            icon.addPixmap(
                master.scaled(sz, sz, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
        return icon;
    }
    static constexpr const char* kPrismSvg = R"(
        <svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'>
          <defs>
            <linearGradient id='bg' x1='0' y1='0' x2='1' y2='1'>
              <stop offset='0%' stop-color='#0F172A'/>
              <stop offset='100%' stop-color='#1E293B'/>
            </linearGradient>
            <linearGradient id='prism' x1='0' y1='0' x2='1' y2='1'>
              <stop offset='0%' stop-color='#38BDF8'/>
              <stop offset='55%' stop-color='#818CF8'/>
              <stop offset='100%' stop-color='#F472B6'/>
            </linearGradient>
          </defs>
          <rect x='3' y='3' width='58' height='58' rx='14' fill='url(#bg)' stroke='#334155' stroke-width='2'/>
          <polygon points='32,12 52,48 12,48' fill='none' stroke='url(#prism)' stroke-width='4' stroke-linejoin='round'/>
          <polygon points='32,19 44,44 32,44' fill='#38BDF8' fill-opacity='0.28'/>
          <line x1='8' y1='34' x2='24' y2='32' stroke='#E2E8F0' stroke-width='2.6' stroke-linecap='round'/>
          <line x1='39' y1='30' x2='55' y2='24' stroke='#38BDF8' stroke-width='2.4' stroke-linecap='round'/>
          <line x1='41' y1='34' x2='56' y2='33' stroke='#34D399' stroke-width='2.4' stroke-linecap='round'/>
          <line x1='43' y1='38' x2='55' y2='42' stroke='#F472B6' stroke-width='2.4' stroke-linecap='round'/>
        </svg>
    )";
    QSvgRenderer renderer{QByteArray(kPrismSvg)};
    QIcon icon;
    for (int sz : {16, 24, 32, 48, 64}) {
        QPixmap pm(sz, sz);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        renderer.render(&p, QRectF(0, 0, sz, sz));
        icon.addPixmap(pm);
    }
    return icon;
}

}  // namespace avsprism::ui
