#include "ui/panels/CropEditorDialog.h"
#include "ui/Win11Dwm.h"

#include <QCloseEvent>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

namespace avsprism::ui {

CropEditorDialog::CropEditorDialog(AppTheme theme, QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint),
      theme_(theme) {
    setWindowTitle(QStringLiteral("Crop Editor"));
    setWindowIcon(ThemeManager::makeAppIcon());
    setAttribute(Qt::WA_QuitOnClose, false);
    setModal(false);
    setMinimumWidth(428);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // 1. Spatial cross-layout for Top / Left / -Right / -Bottom
    cross_card_ = new QFrame(this);
    cross_card_->setObjectName(QStringLiteral("CropCrossCard"));
    auto* cross_lay = new QVBoxLayout(cross_card_);
    cross_lay->setContentsMargins(12, 10, 12, 10);
    cross_lay->setSpacing(8);

    auto makeSpin = [this]() {
        auto* sp = new QSpinBox(cross_card_);
        sp->setRange(0, 16384);
        sp->setSingleStep(1);
        sp->setFixedWidth(82);
        sp->setAlignment(Qt::AlignRight);
        return sp;
    };
    top_spin_ = makeSpin();
    left_spin_ = makeSpin();
    right_spin_ = makeSpin();
    bottom_spin_ = makeSpin();

    auto makeEdgeLabel = [this](const QString& text) {
        auto* lbl = new QLabel(text, cross_card_);
        lbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        lbl->setMinimumWidth(52);
        return lbl;
    };

    auto* top_row = new QHBoxLayout();
    top_row->setSpacing(6);
    top_row->addStretch(1);
    top_row->addWidget(makeEdgeLabel(QStringLiteral("Top")));
    top_row->addWidget(top_spin_);
    top_row->addSpacing(26);
    top_row->addStretch(1);
    cross_lay->addLayout(top_row);

    auto* mid_row = new QHBoxLayout();
    mid_row->setSpacing(6);
    mid_row->addWidget(makeEdgeLabel(QStringLiteral("Left")));
    mid_row->addWidget(left_spin_);
    mid_row->addStretch(1);
    mid_row->addWidget(makeEdgeLabel(QStringLiteral("-Right")));
    mid_row->addWidget(right_spin_);
    cross_lay->addLayout(mid_row);

    auto* bot_row = new QHBoxLayout();
    bot_row->setSpacing(6);
    bot_row->addStretch(1);
    bot_row->addWidget(makeEdgeLabel(QStringLiteral("-Bottom")));
    bot_row->addWidget(bottom_spin_);
    bot_row->addSpacing(26);
    bot_row->addStretch(1);
    cross_lay->addLayout(bot_row);

    root->addWidget(cross_card_);

    // 2. Live Crop() preview & output dimensions card (fixed warning slot prevents layout shift)
    readout_card_ = new QFrame(this);
    readout_card_->setObjectName(QStringLiteral("CropReadoutCard"));
    auto* ro_lay = new QVBoxLayout(readout_card_);
    ro_lay->setContentsMargins(10, 7, 10, 7);
    ro_lay->setSpacing(3);

    readout_label_ = new QLabel(QStringLiteral("Crop(0, 0, 0, 0)"), readout_card_);
    readout_label_->setFont(ThemeManager::makeMonoFont(9.0));
    readout_label_->setAlignment(Qt::AlignCenter);
    readout_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    ro_lay->addWidget(readout_label_);

    warning_label_ = new QLabel(readout_card_);
    warning_label_->setWordWrap(false);
    warning_label_->setAlignment(Qt::AlignCenter);
    warning_label_->setFixedHeight(warning_label_->fontMetrics().height() + 4);
    {
        QSizePolicy sp = warning_label_->sizePolicy();
        sp.setRetainSizeWhenHidden(true);
        warning_label_->setSizePolicy(sp);
    }
    warning_label_->hide();
    ro_lay->addWidget(warning_label_);

    root->addWidget(readout_card_);

    // 3. Auto-crop row: [ Auto-crop ]  [ mod N v ]  [ Samples (10) ^v ]
    auto* auto_row = new QHBoxLayout();
    auto_row->setSpacing(8);

    autocrop_btn_ = new QPushButton(QStringLiteral("Auto-crop"), this);
    autocrop_btn_->setMinimumWidth(94);
    autocrop_btn_->setToolTip(
        QStringLiteral("Sample frames across the clip and detect black bars automatically"));

    mod_combo_ = new QComboBox(this);
    for (int m : {1, 2, 4, 8, 16}) {
        mod_combo_->addItem(QStringLiteral("mod %1").arg(m), m);
    }
    mod_combo_->setCurrentIndex(0);
    mod_combo_->setMinimumWidth(78);
    mod_combo_->setToolTip(
        QStringLiteral("Target output width/height modulus for Auto-crop alignment"));

    samples_spin_ = new QSpinBox(this);
    samples_spin_->setRange(1, 100);
    samples_spin_->setValue(10);
    samples_spin_->setPrefix(QStringLiteral("Samples ("));
    samples_spin_->setSuffix(QStringLiteral(")"));
    samples_spin_->setMinimumWidth(122);
    samples_spin_->setToolTip(
        QStringLiteral("Number of evenly spaced frames to analyze during Auto-crop"));

    auto_row->addWidget(autocrop_btn_);
    auto_row->addWidget(mod_combo_);
    auto_row->addWidget(samples_spin_, 1);
    root->addLayout(auto_row);

    autocrop_status_ = new QLabel(this);
    autocrop_status_->setProperty("role", "muted");
    autocrop_status_->setFixedHeight(autocrop_status_->fontMetrics().height() + 2);
    {
        QSizePolicy sp = autocrop_status_->sizePolicy();
        sp.setRetainSizeWhenHidden(true);
        autocrop_status_->setSizePolicy(sp);
    }
    autocrop_status_->hide();
    root->addWidget(autocrop_status_);

    // 4. Insert Crop() command destination
    auto* insert_row = new QHBoxLayout();
    insert_row->setSpacing(8);
    auto* ins_lbl = new QLabel(QStringLiteral("Insert Crop() command:"), this);
    insert_combo_ = new QComboBox(this);
    insert_combo_->addItem(QStringLiteral("At script end"),
                           static_cast<int>(engine::CropInsertMode::AtScriptEnd));
    insert_combo_->addItem(QStringLiteral("At cursor"),
                           static_cast<int>(engine::CropInsertMode::AtCursor));
    insert_combo_->addItem(QStringLiteral("Replace existing Crop()"),
                           static_cast<int>(engine::CropInsertMode::ReplaceExistingOrEnd));
    insert_combo_->addItem(QStringLiteral("Copy to clipboard"),
                           static_cast<int>(engine::CropInsertMode::CopyToClipboard));
    insert_row->addWidget(ins_lbl);
    insert_row->addWidget(insert_combo_, 1);
    root->addLayout(insert_row);

    // 5. Helpful interactive drag note
    hint_label_ = new QLabel(
        QStringLiteral("Drag the crop regions on the video preview with the left mouse button "
                       "while this dialog is open, cropping the edge closest to your click. "
                       "Hold Shift while dragging to snap to even pixels."),
        this);
    hint_label_->setProperty("role", "muted");
    hint_label_->setWordWrap(true);
    root->addWidget(hint_label_);

    // 6. Footer buttons: Reset | stretch | Apply | Cancel
    auto* btn_row = new QHBoxLayout();
    btn_row->setSpacing(8);
    reset_btn_ = new QPushButton(QStringLiteral("Reset"), this);
    apply_btn_ = new QPushButton(QStringLiteral("Apply"), this);
    apply_btn_->setObjectName(QStringLiteral("CropApplyBtn"));
    apply_btn_->setDefault(true);
    apply_btn_->setMinimumWidth(84);
    cancel_btn_ = new QPushButton(QStringLiteral("Cancel"), this);
    cancel_btn_->setMinimumWidth(84);

    btn_row->addWidget(reset_btn_);
    btn_row->addStretch(1);
    btn_row->addWidget(apply_btn_);
    btn_row->addWidget(cancel_btn_);
    root->addLayout(btn_row);

    // Connections
    for (QSpinBox* sp : {left_spin_, top_spin_, right_spin_, bottom_spin_}) {
        connect(sp, &QSpinBox::valueChanged, this, [this](int) { onSpinEdited(); });
    }
    connect(mod_combo_, &QComboBox::activated, this, [this](int) { mod_user_selected_ = true; });
    connect(autocrop_btn_, &QPushButton::clicked, this, [this]() {
        if (autocrop_busy_) {
            emit autocropCancelRequested();
        } else {
            emit autocropRequested(modAlign(), sampleCount());
        }
    });
    connect(reset_btn_, &QPushButton::clicked, this,
            [this]() { setMargins(engine::CropMargins{}, /*emit_signal=*/true); });
    connect(apply_btn_, &QPushButton::clicked, this,
            [this]() { emit applyRequested(margins(), insertMode()); });
    connect(cancel_btn_, &QPushButton::clicked, this, &QDialog::reject);

    refreshDynamicStyles();
    updateReadout();
    adjustSize();
}

void CropEditorDialog::setClipContext(int frame_width, int frame_height, int total_frames,
                                      const avs::PixelFormatInfo& format) {
    frame_w_ = std::max(0, frame_width);
    frame_h_ = std::max(0, frame_height);
    total_frames_ = std::max(0, total_frames);
    format_ = format;

    if (!mod_user_selected_) {
        const auto req = engine::requiredAlignmentForFormat(format_);
        const int def_mod = std::max(req.x_mod, req.y_mod);
        const int idx = mod_combo_->findData(def_mod);
        if (idx >= 0) {
            const QSignalBlocker b(mod_combo_);
            mod_combo_->setCurrentIndex(idx);
        }
    }

    if (total_frames_ > 0) {
        samples_spin_->setMaximum(std::clamp(total_frames_, 1, 100));
    } else {
        samples_spin_->setMaximum(100);
    }

    updateSpinRanges();
    setMargins(engine::clampCropMargins(margins(), frame_w_, frame_h_), /*emit_signal=*/false);
    updateReadout();
}

void CropEditorDialog::setMargins(const engine::CropMargins& margins, bool emit_signal) {
    const engine::CropMargins clamped =
        (frame_w_ > 0 && frame_h_ > 0) ? engine::clampCropMargins(margins, frame_w_, frame_h_)
                                       : engine::CropMargins{std::max(0, margins.left),
                                                             std::max(0, margins.top),
                                                             std::max(0, margins.right),
                                                             std::max(0, margins.bottom)};
    {
        const QSignalBlocker b1(left_spin_);
        const QSignalBlocker b2(top_spin_);
        const QSignalBlocker b3(right_spin_);
        const QSignalBlocker b4(bottom_spin_);
        left_spin_->setValue(clamped.left);
        top_spin_->setValue(clamped.top);
        right_spin_->setValue(clamped.right);
        bottom_spin_->setValue(clamped.bottom);
    }
    updateSpinRanges();
    updateReadout();
    if (emit_signal) {
        emit marginsChanged(clamped);
    }
}

engine::CropMargins CropEditorDialog::margins() const noexcept {
    return engine::CropMargins{
        .left = left_spin_->value(),
        .top = top_spin_->value(),
        .right = right_spin_->value(),
        .bottom = bottom_spin_->value(),
    };
}

void CropEditorDialog::setModAlign(int mod) {
    const int idx = mod_combo_->findData(mod);
    if (idx >= 0) {
        const QSignalBlocker b(mod_combo_);
        mod_combo_->setCurrentIndex(idx);
        mod_user_selected_ = true;
    }
}

int CropEditorDialog::modAlign() const noexcept {
    return std::max(1, mod_combo_->currentData().toInt());
}

void CropEditorDialog::setSampleCount(int samples) {
    samples_spin_->setValue(std::clamp(samples, samples_spin_->minimum(), samples_spin_->maximum()));
}

int CropEditorDialog::sampleCount() const noexcept {
    return samples_spin_->value();
}

void CropEditorDialog::setInsertMode(engine::CropInsertMode mode) {
    const int idx = insert_combo_->findData(static_cast<int>(mode));
    if (idx >= 0) {
        insert_combo_->setCurrentIndex(idx);
    }
}

engine::CropInsertMode CropEditorDialog::insertMode() const noexcept {
    return static_cast<engine::CropInsertMode>(insert_combo_->currentData().toInt());
}

void CropEditorDialog::setAutocropBusy(bool busy, const QString& status_text) {
    autocrop_busy_ = busy;
    autocrop_btn_->setText(busy ? QStringLiteral("Stop Scan") : QStringLiteral("Auto-crop"));
    mod_combo_->setEnabled(!busy);
    samples_spin_->setEnabled(!busy);
    apply_btn_->setEnabled(!busy);
    reset_btn_->setEnabled(!busy);
    if (!status_text.isEmpty()) {
        autocrop_status_->setText(status_text);
        autocrop_status_->show();
    } else if (!busy) {
        autocrop_status_->clear();
        autocrop_status_->hide();
    }
}

void CropEditorDialog::applyTheme(AppTheme theme) {
    theme_ = theme;
    refreshDynamicStyles();
    if (chrome_applied_) {
        applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
    }
}

void CropEditorDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    if (!chrome_applied_) {
        applyWin11WindowChrome(this, theme_ == AppTheme::Dark);
        chrome_applied_ = true;
    }
}

void CropEditorDialog::closeEvent(QCloseEvent* event) {
    emit dialogClosed();
    QDialog::closeEvent(event);
}

void CropEditorDialog::reject() {
    QDialog::reject();
    emit dialogClosed();
}

void CropEditorDialog::onSpinEdited() {
    updateSpinRanges();
    updateReadout();
    emit marginsChanged(margins());
}

void CropEditorDialog::updateSpinRanges() {
    const QSignalBlocker b1(left_spin_);
    const QSignalBlocker b2(top_spin_);
    const QSignalBlocker b3(right_spin_);
    const QSignalBlocker b4(bottom_spin_);
    if (frame_w_ > 0 && frame_h_ > 0) {
        left_spin_->setMaximum(std::max(0, frame_w_ - 1 - right_spin_->value()));
        right_spin_->setMaximum(std::max(0, frame_w_ - 1 - left_spin_->value()));
        top_spin_->setMaximum(std::max(0, frame_h_ - 1 - bottom_spin_->value()));
        bottom_spin_->setMaximum(std::max(0, frame_h_ - 1 - top_spin_->value()));
    } else {
        left_spin_->setMaximum(16384);
        right_spin_->setMaximum(16384);
        top_spin_->setMaximum(16384);
        bottom_spin_->setMaximum(16384);
    }
}

void CropEditorDialog::updateReadout() {
    const auto m = margins();
    const QString call = QString::fromStdString(engine::formatCropCall(m));
    if (frame_w_ > 0 && frame_h_ > 0) {
        const int cw = m.croppedWidth(frame_w_);
        const int ch = m.croppedHeight(frame_h_);
        const int mw = engine::dimensionModulus(cw);
        const int mh = engine::dimensionModulus(ch);
        readout_label_->setText(
            QStringLiteral("%1  \u2022  %2\u00D7%3 (mod %4\u00D7%5)")
                .arg(call)
                .arg(cw)
                .arg(ch)
                .arg(mw)
                .arg(mh));
        if (format_.isValid() && !engine::satisfiesFormatAlignment(m, frame_w_, frame_h_, format_)) {
            const auto req = engine::requiredAlignmentForFormat(format_);
            warning_label_->setText(
                QStringLiteral("%1 requires mod %2\u00D7%3 crop alignment")
                    .arg(QString::fromUtf8(format_.name.data(),
                                           static_cast<qsizetype>(format_.name.size())))
                    .arg(req.x_mod)
                    .arg(req.y_mod));
            warning_label_->show();
        } else {
            warning_label_->clear();
            warning_label_->hide();
        }
    } else {
        readout_label_->setText(call);
        warning_label_->hide();
    }
}

void CropEditorDialog::refreshDynamicStyles() {
    const auto c = ThemeManager::colors(theme_);
    cross_card_->setStyleSheet(
        QStringLiteral("QFrame#CropCrossCard { background: %1; border: 1px solid %2; "
                       "border-radius: 8px; }")
            .arg(c.panel_bg.name(), c.border.name()));
    readout_card_->setStyleSheet(
        QStringLiteral("QFrame#CropReadoutCard { background: %1; border: 1px solid %2; "
                       "border-radius: 6px; }")
            .arg(c.control_bg.name(), c.border.name()));
    readout_label_->setStyleSheet(
        QStringLiteral("color: %1; font-weight: 600;").arg(c.accent.name()));
    warning_label_->setStyleSheet(
        QStringLiteral("color: %1; font-size: 8.5pt;").arg(c.warning.name()));
    apply_btn_->setStyleSheet(
        QStringLiteral("QPushButton#CropApplyBtn { background: %1; color: %2; "
                       "border: 1px solid %1; border-radius: 6px; font-weight: 600; }"
                       "QPushButton#CropApplyBtn:hover { background: %3; }"
                       "QPushButton#CropApplyBtn:disabled { opacity: 0.5; }")
            .arg(c.accent.name(), c.accent_fg.name(), c.accent.lighter(112).name()));
}

}  // namespace avsprism::ui
