#include "ui/panels/ResizeCalculatorDialog.h"
#include "ui/Win11Dwm.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace avsprism::ui {

namespace {

QLabel* makeSectionTitle(const QString& text, QWidget* parent) {
    auto* lbl = new QLabel(text, parent);
    lbl->setProperty("role", "section");
    return lbl;
}

}  // namespace

ResizeCalculatorDialog::ResizeCalculatorDialog(const engine::ResizeCalcConfig& config,
                                               AppTheme theme, QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint),
      config_(config),
      theme_(theme) {
    setWindowTitle(QStringLiteral("Resize Calculator"));
    setWindowIcon(ThemeManager::makeAppIcon());
    setAttribute(Qt::WA_QuitOnClose, false);
    setModal(false);
    setMinimumWidth(432);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // --- 1. Input Card ---
    input_card_ = new QFrame(this);
    input_card_->setObjectName(QStringLiteral("ResizeCard"));
    auto* in_lay = new QVBoxLayout(input_card_);
    in_lay->setContentsMargins(12, 9, 12, 10);
    in_lay->setSpacing(7);
    in_lay->addWidget(makeSectionTitle(QStringLiteral("INPUT"), input_card_));

    auto* in_grid = new QGridLayout();
    in_grid->setHorizontalSpacing(6);
    in_grid->setVerticalSpacing(6);

    in_w_spin_ = new QSpinBox(input_card_);
    in_w_spin_->setRange(16, 16384);
    in_w_spin_->setValue(1920);
    in_w_spin_->setFixedWidth(84);

    in_h_spin_ = new QSpinBox(input_card_);
    in_h_spin_->setRange(16, 16384);
    in_h_spin_->setValue(1080);
    in_h_spin_->setFixedWidth(84);

    par_num_spin_ = new QSpinBox(input_card_);
    par_num_spin_->setRange(1, 10000);
    par_num_spin_->setValue(1);
    par_num_spin_->setFixedWidth(84);

    par_den_spin_ = new QSpinBox(input_card_);
    par_den_spin_->setRange(1, 10000);
    par_den_spin_->setValue(1);
    par_den_spin_->setFixedWidth(84);

    par_preset_btn_ = new QToolButton(input_card_);
    par_preset_btn_->setText(QStringLiteral("\u2026"));
    par_preset_btn_->setProperty("compact", true);
    par_preset_btn_->setFixedSize(32, 26);
    par_preset_btn_->setStyleSheet(QStringLiteral("QToolButton { padding: 0px; }"));
    par_preset_btn_->setToolTip(QStringLiteral("Select PAR preset, DAR, or compute from .d2v"));

    in_grid->addWidget(new QLabel(QStringLiteral("Video resolution:"), input_card_), 0, 0);
    in_grid->addWidget(in_w_spin_, 0, 1);
    auto* x_lbl = new QLabel(QStringLiteral("\u00D7"), input_card_);
    x_lbl->setAlignment(Qt::AlignCenter);
    in_grid->addWidget(x_lbl, 0, 2);
    in_grid->addWidget(in_h_spin_, 0, 3);
    in_grid->setColumnStretch(5, 1);

    in_grid->addWidget(new QLabel(QStringLiteral("Pixel aspect ratio:"), input_card_), 1, 0);
    in_grid->addWidget(par_num_spin_, 1, 1);
    auto* c_lbl = new QLabel(QStringLiteral(":"), input_card_);
    c_lbl->setAlignment(Qt::AlignCenter);
    in_grid->addWidget(c_lbl, 1, 2);
    in_grid->addWidget(par_den_spin_, 1, 3);
    in_grid->addWidget(par_preset_btn_, 1, 4);
    in_lay->addLayout(in_grid);
    root->addWidget(input_card_);

    // --- 2. Results Card ---
    result_card_ = new QFrame(this);
    result_card_->setObjectName(QStringLiteral("ResizeCard"));
    auto* res_lay = new QVBoxLayout(result_card_);
    res_lay->setContentsMargins(12, 9, 12, 10);
    res_lay->setSpacing(8);
    res_lay->addWidget(makeSectionTitle(QStringLiteral("RESULTS"), result_card_));

    auto* hdr_row = new QHBoxLayout();
    hdr_row->addStretch(1);
    res_label_ = new QLabel(QStringLiteral("1920 \u00D7 1088"), result_card_);
    QFont big_font = res_label_->font();
    big_font.setPointSizeF(14.5);
    big_font.setBold(true);
    res_label_->setFont(big_font);
    scale_label_ = new QLabel(QStringLiteral("(100.0%)"), result_card_);
    scale_label_->setProperty("role", "muted");
    hdr_row->addWidget(res_label_);
    hdr_row->addSpacing(6);
    hdr_row->addWidget(scale_label_);
    hdr_row->addStretch(1);
    res_lay->addLayout(hdr_row);

    auto* nav_row = new QHBoxLayout();
    nav_row->setSpacing(8);
    prev_btn_ = new QPushButton(QStringLiteral("<<"), result_card_);
    prev_btn_->setFixedWidth(38);
    prev_btn_->setToolTip(QStringLiteral("Previous resolution within max aspect ratio error"));
    result_slider_ = new QSlider(Qt::Horizontal, result_card_);
    next_btn_ = new QPushButton(QStringLiteral(">>"), result_card_);
    next_btn_->setFixedWidth(38);
    next_btn_->setToolTip(QStringLiteral("Next resolution within max aspect ratio error"));
    nav_row->addWidget(prev_btn_);
    nav_row->addWidget(result_slider_, 1);
    nav_row->addWidget(next_btn_);
    res_lay->addLayout(nav_row);

    auto* meta_row = new QHBoxLayout();
    ar_err_label_ = new QLabel(QStringLiteral("Aspect ratio error: 0.00 %"), result_card_);
    pixel_count_btn_ = new QPushButton(QStringLiteral("Pixel count: 2088960"), result_card_);
    pixel_count_btn_->setFlat(true);
    pixel_count_btn_->setCursor(Qt::PointingHandCursor);
    pixel_count_btn_->setToolTip(QStringLiteral("Click to copy pixel count to clipboard"));
    meta_row->addWidget(ar_err_label_);
    meta_row->addStretch(1);
    meta_row->addWidget(pixel_count_btn_);
    res_lay->addLayout(meta_row);

    cmd_card_ = new QFrame(result_card_);
    cmd_card_->setObjectName(QStringLiteral("ResizeCmdCard"));
    auto* cmd_lay = new QHBoxLayout(cmd_card_);
    cmd_lay->setContentsMargins(10, 6, 10, 6);
    cmd_label_ = new QLabel(cmd_card_);
    cmd_label_->setFont(ThemeManager::makeMonoFont(9.0));
    cmd_label_->setAlignment(Qt::AlignCenter);
    cmd_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    cmd_lay->addWidget(cmd_label_, 1);
    res_lay->addWidget(cmd_card_);
    root->addWidget(result_card_);

    // --- 3. Settings Summary Card ---
    settings_card_ = new QFrame(this);
    settings_card_->setObjectName(QStringLiteral("ResizeCard"));
    auto* set_lay = new QVBoxLayout(settings_card_);
    set_lay->setContentsMargins(12, 9, 12, 10);
    set_lay->setSpacing(4);
    set_lay->addWidget(makeSectionTitle(QStringLiteral("SETTINGS"), settings_card_));

    sum_target_par_ = new QLabel(settings_card_);
    sum_blocks_ = new QLabel(settings_card_);
    sum_percent_ = new QLabel(settings_card_);
    sum_max_err_ = new QLabel(settings_card_);
    for (QLabel* l : {sum_target_par_, sum_blocks_, sum_percent_, sum_max_err_}) {
        l->setProperty("role", "muted");
        set_lay->addWidget(l);
    }

    auto* cfg_row = new QHBoxLayout();
    cfg_row->addStretch(1);
    configure_btn_ = new QPushButton(QStringLiteral("Configure..."), settings_card_);
    configure_btn_->setMinimumWidth(98);
    cfg_row->addWidget(configure_btn_);
    set_lay->addLayout(cfg_row);
    root->addWidget(settings_card_);

    // --- 4. Insert Mode + Footer ---
    auto* ins_row = new QHBoxLayout();
    ins_row->setSpacing(8);
    ins_row->addWidget(new QLabel(QStringLiteral("Insert command:"), this));
    insert_combo_ = new QComboBox(this);
    insert_combo_->addItem(QStringLiteral("At script end"),
                           static_cast<int>(engine::CropInsertMode::AtScriptEnd));
    insert_combo_->addItem(QStringLiteral("At cursor"),
                           static_cast<int>(engine::CropInsertMode::AtCursor));
    insert_combo_->addItem(QStringLiteral("Replace existing Resize()"),
                           static_cast<int>(engine::CropInsertMode::ReplaceExistingOrEnd));
    insert_combo_->addItem(QStringLiteral("Copy to clipboard"),
                           static_cast<int>(engine::CropInsertMode::CopyToClipboard));
    ins_row->addWidget(insert_combo_, 1);
    root->addLayout(ins_row);

    auto* btn_row = new QHBoxLayout();
    btn_row->setSpacing(8);
    btn_row->addStretch(1);
    apply_btn_ = new QPushButton(QStringLiteral("Apply"), this);
    apply_btn_->setObjectName(QStringLiteral("ResizeApplyBtn"));
    apply_btn_->setDefault(true);
    apply_btn_->setMinimumWidth(84);
    cancel_btn_ = new QPushButton(QStringLiteral("Cancel"), this);
    cancel_btn_->setMinimumWidth(84);
    btn_row->addWidget(apply_btn_);
    btn_row->addWidget(cancel_btn_);
    root->addLayout(btn_row);

    // Signals
    auto onInputEdit = [this](int) { rebuildCandidates(); };
    for (QSpinBox* sp : {in_w_spin_, in_h_spin_, par_num_spin_, par_den_spin_}) {
        connect(sp, &QSpinBox::valueChanged, this, onInputEdit);
    }
    connect(par_preset_btn_, &QToolButton::clicked, this, [this]() {
        showParPresetMenu(par_preset_btn_, par_num_spin_, par_den_spin_, /*allow_d2v=*/true);
    });
    connect(result_slider_, &QSlider::valueChanged, this, [this](int) { refreshResultDisplay(); });
    connect(prev_btn_, &QPushButton::clicked, this, [this]() {
        if (const auto idx = engine::findPrevLowErrorCandidate(
                candidates_, result_slider_->value(), config_.max_ar_error_pct);
            idx.has_value()) {
            result_slider_->setValue(*idx);
        }
    });
    connect(next_btn_, &QPushButton::clicked, this, [this]() {
        if (const auto idx = engine::findNextLowErrorCandidate(
                candidates_, result_slider_->value(), config_.max_ar_error_pct);
            idx.has_value()) {
            result_slider_->setValue(*idx);
        }
    });
    connect(pixel_count_btn_, &QPushButton::clicked, this, [this]() {
        if (auto* cb = QApplication::clipboard()) {
            cb->setText(QString::number(currentCandidate().pixel_count));
        }
    });
    connect(configure_btn_, &QPushButton::clicked, this,
            &ResizeCalculatorDialog::openConfigureDialog);
    connect(apply_btn_, &QPushButton::clicked, this, [this]() {
        emit applyRequested(formattedCommand(), insertMode());
        accept();
    });
    connect(cancel_btn_, &QPushButton::clicked, this, &QDialog::reject);

    refreshSettingsSummary();
    rebuildCandidates();
    refreshDynamicStyles();
    adjustSize();
}

void ResizeCalculatorDialog::setInputResolution(int width, int height, engine::RationalPar par) {
    const QSignalBlocker b1(in_w_spin_);
    const QSignalBlocker b2(in_h_spin_);
    const QSignalBlocker b3(par_num_spin_);
    const QSignalBlocker b4(par_den_spin_);
    if (width > 0) in_w_spin_->setValue(std::clamp(width, in_w_spin_->minimum(), in_w_spin_->maximum()));
    if (height > 0) in_h_spin_->setValue(std::clamp(height, in_h_spin_->minimum(), in_h_spin_->maximum()));
    const auto r = par.reduced();
    par_num_spin_->setValue(std::clamp(r.num, 1, 10000));
    par_den_spin_->setValue(std::clamp(r.den, 1, 10000));
    rebuildCandidates();
}

void ResizeCalculatorDialog::setConfig(const engine::ResizeCalcConfig& config) {
    const int keep_w = currentCandidate().width;
    config_ = config;
    refreshSettingsSummary();
    rebuildCandidates(keep_w);
}

engine::ResizeCandidate ResizeCalculatorDialog::currentCandidate() const noexcept {
    if (candidates_.empty()) {
        return {};
    }
    const int idx = std::clamp(result_slider_->value(), 0, static_cast<int>(candidates_.size()) - 1);
    return candidates_[static_cast<std::size_t>(idx)];
}

QString ResizeCalculatorDialog::formattedCommand() const {
    const auto c = currentCandidate();
    return QString::fromStdString(
        engine::formatResizeCommand(config_.resize_template, c.width, c.height));
}

void ResizeCalculatorDialog::setInsertMode(engine::CropInsertMode mode) {
    const int idx = insert_combo_->findData(static_cast<int>(mode));
    if (idx >= 0) {
        insert_combo_->setCurrentIndex(idx);
    }
}

engine::CropInsertMode ResizeCalculatorDialog::insertMode() const noexcept {
    return static_cast<engine::CropInsertMode>(insert_combo_->currentData().toInt());
}

void ResizeCalculatorDialog::applyTheme(AppTheme theme) {
    theme_ = theme;
    refreshDynamicStyles();
    refreshResultDisplay();
    if (chrome_applied_) {
        applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
    }
}

void ResizeCalculatorDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    if (!chrome_applied_) {
        applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
        chrome_applied_ = true;
    }
}

void ResizeCalculatorDialog::rebuildCandidates(int preferred_width) {
    const engine::ResizeCalcInput in{
        .width = in_w_spin_->value(),
        .height = in_h_spin_->value(),
        .par = {par_num_spin_->value(), par_den_spin_->value()},
    };
    candidates_ = engine::generateResizeCandidates(in, config_);
    const int def_idx = engine::findDefaultResizeCandidateIndex(candidates_, preferred_width);
    {
        const QSignalBlocker b(result_slider_);
        result_slider_->setRange(0, std::max(0, static_cast<int>(candidates_.size()) - 1));
        result_slider_->setValue(std::max(0, def_idx));
    }
    refreshResultDisplay();
}

void ResizeCalculatorDialog::refreshResultDisplay() {
    if (candidates_.empty()) {
        res_label_->setText(QStringLiteral("--"));
        prev_btn_->setEnabled(false);
        next_btn_->setEnabled(false);
        return;
    }
    const int idx = result_slider_->value();
    const auto c = currentCandidate();
    res_label_->setText(QStringLiteral("%1 \u00D7 %2").arg(c.width).arg(c.height));
    scale_label_->setText(QStringLiteral("(%1%)").arg(c.scale_percent, 0, 'f', 1));
    ar_err_label_->setText(
        QStringLiteral("Aspect ratio error: %1 %").arg(c.ar_error_pct, 0, 'f', 2));

    const auto col = ThemeManager::colors(theme_);
    const QColor err_col = c.within_error_limit ? col.cache_bar : col.warning;
    ar_err_label_->setStyleSheet(QStringLiteral("color: %1; font-weight: 500;").arg(err_col.name()));

    pixel_count_btn_->setText(QStringLiteral("Pixel count: %1").arg(c.pixel_count));
    cmd_label_->setText(formattedCommand());

    prev_btn_->setEnabled(
        engine::findPrevLowErrorCandidate(candidates_, idx, config_.max_ar_error_pct).has_value());
    next_btn_->setEnabled(
        engine::findNextLowErrorCandidate(candidates_, idx, config_.max_ar_error_pct).has_value());
}

void ResizeCalculatorDialog::refreshSettingsSummary() {
    sum_target_par_->setText(QStringLiteral("Target pixel aspect ratio:  %1 : %2")
                                 .arg(config_.target_par_num)
                                 .arg(config_.target_par_den));
    sum_blocks_->setText(QStringLiteral("Resize block constraints:  %1 \u00D7 %2")
                             .arg(config_.block_w)
                             .arg(config_.block_h));
    sum_percent_->setText(QStringLiteral("Resize percent ranges:  %1% \u2013 %2%")
                              .arg(config_.min_percent)
                              .arg(config_.max_percent));
    sum_max_err_->setText(QStringLiteral("Max search aspect ratio error:  %1%")
                              .arg(config_.max_ar_error_pct, 0, 'f', 2));
}

void ResizeCalculatorDialog::refreshDynamicStyles() {
    const auto c = ThemeManager::colors(theme_);
    const QString card_qss =
        QStringLiteral("QFrame#ResizeCard { background: %1; border: 1px solid %2; "
                       "border-radius: 8px; }")
            .arg(c.panel_bg.name(), c.border.name());
    for (QFrame* f : {input_card_, result_card_, settings_card_}) {
        f->setStyleSheet(card_qss);
    }
    cmd_card_->setStyleSheet(
        QStringLiteral("QFrame#ResizeCmdCard { background: %1; border: 1px solid %2; "
                       "border-radius: 6px; }")
            .arg(c.control_bg.name(), c.border.name()));
    cmd_label_->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(c.accent.name()));
    pixel_count_btn_->setStyleSheet(
        QStringLiteral("QPushButton { color: %1; border: none; padding: 0 2px; }"
                       "QPushButton:hover { color: %2; }")
            .arg(c.text_secondary.name(), c.accent.name()));
    apply_btn_->setStyleSheet(
        QStringLiteral("QPushButton#ResizeApplyBtn { background: %1; color: %2; "
                       "border: 1px solid %1; border-radius: 6px; font-weight: 600; }"
                       "QPushButton#ResizeApplyBtn:hover { background: %3; }")
            .arg(c.accent.name(), c.accent_fg.name(), c.accent.lighter(112).name()));
}

}  // namespace avsprism::ui
