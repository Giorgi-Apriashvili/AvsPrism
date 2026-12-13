#include "ui/panels/ScopePanel.h"
#include "ui/ThemeManager.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace avsprism::ui {

ScopePanel::ScopePanel(std::shared_ptr<render::D3D11Device> device, QWidget* parent)
    : QWidget(parent) {
    if (device) {
        gpu_scopes_ = std::make_unique<render::GpuScopes>(std::move(device));
    }

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(8);

    auto* lbl_scope = new QLabel(QStringLiteral("DIRECTCOMPUTE MONITOR"), this);
    lbl_scope->setProperty("role", "section");
    root->addWidget(lbl_scope);

    // Segmented 1-click GPU Scope selector pills
    auto* pill_row = new QHBoxLayout();
    pill_row->setSpacing(4);
    mode_group_ = new QButtonGroup(this);
    mode_group_->setExclusive(true);

    struct ModeBtnSpec {
        const char* label;
        const char* tip;
        render::ScopeMode mode;
    };
    static constexpr ModeBtnSpec kSpecs[4] = {
        {"Hist", "RGB + Luma Histogram", render::ScopeMode::Histogram},
        {"Wave", "Luma Waveform Monitor", render::ScopeMode::WaveformLuma},
        {"Parade", "RGB Parade Scope", render::ScopeMode::RgbParade},
        {"Vector", "Cb / Cr Vectorscope", render::ScopeMode::Vectorscope},
    };
    for (int i = 0; i < 4; ++i) {
        auto* btn = new QToolButton(this);
        btn->setProperty("compact", true);
        btn->setCheckable(true);
        btn->setText(QString::fromLatin1(kSpecs[i].label));
        btn->setToolTip(QString::fromLatin1(kSpecs[i].tip));
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        mode_group_->addButton(btn, static_cast<int>(kSpecs[i].mode));
        mode_buttons_[static_cast<std::size_t>(i)] = btn;
        pill_row->addWidget(btn);
    }
    mode_buttons_[0]->setChecked(true);
    root->addLayout(pill_row);

    scope_canvas_ = new QLabel(QStringLiteral("DirectCompute GPU Scopes ready"), this);
    scope_canvas_->setAlignment(Qt::AlignCenter);
    scope_canvas_->setMinimumHeight(210);
    scope_canvas_->setMaximumHeight(285);
    scope_canvas_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    scope_canvas_->setStyleSheet(QStringLiteral(
        "background: #0B0E14; color: #94A3B8; border: 1px solid #262D3D; border-radius: 6px;"));
    root->addWidget(scope_canvas_);

    signal_label_ = new QLabel(QStringLiteral("Waiting for video frame..."), this);
    signal_label_->setProperty("role", "mono");
    signal_label_->setWordWrap(true);
    root->addWidget(signal_label_);

    auto* lbl_crop = new QLabel(QStringLiteral("GPU AUTOCROP"), this);
    lbl_crop->setProperty("role", "section");
    root->addWidget(lbl_crop);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(6);
    mod_combo_ = new QComboBox(this);
    mod_combo_->addItem(QStringLiteral("Mod2"), 2);
    mod_combo_->addItem(QStringLiteral("Mod4"), 4);
    mod_combo_->addItem(QStringLiteral("Mod8"), 8);
    mod_combo_->addItem(QStringLiteral("Mod16"), 16);
    mod_combo_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    mod_combo_->setMinimumWidth(78);
    bar->addWidget(mod_combo_);

    autocrop_btn_ = new QPushButton(QStringLiteral("Insert Autocrop"), this);
    autocrop_btn_->setProperty("compact", true);
    autocrop_btn_->setEnabled(false);
    bar->addWidget(autocrop_btn_, 1);
    root->addLayout(bar);

    crop_label_ = new QLabel(QStringLiteral("GPU Autocrop: waiting for frame"), this);
    crop_label_->setProperty("role", "badge");
    crop_label_->setWordWrap(true);
    root->addWidget(crop_label_);
    root->addStretch(1);

    connect(mode_group_, &QButtonGroup::idClicked, this, [this](int id) {
        active_mode_ = static_cast<render::ScopeMode>(id);
        recompute();
    });
    connect(mod_combo_, &QComboBox::currentIndexChanged, this, [this](int) { recompute(); });
    connect(autocrop_btn_, &QPushButton::clicked, this, [this]() {
        if (last_autocrop_.valid) {
            emit applyAutocropRequested(last_autocrop_);
        }
    });
}

void ScopePanel::updateFrame(const std::shared_ptr<const avs::FrameBuffer>& frame,
                             const render::ColorimetryOverrides& overrides) {
    last_frame_ = frame;
    last_overrides_ = overrides;
    if (isVisible()) {
        recompute();
    }
}

void ScopePanel::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    recompute();
}

void ScopePanel::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updatePixmap();
}

void ScopePanel::recompute() {
    if (!gpu_scopes_ || !last_frame_ || !isVisible()) {
        return;
    }
    const int mod = mod_combo_->currentData().toInt();
    auto res = gpu_scopes_->computeScope(*last_frame_, active_mode_, last_overrides_, mod);
    if (!res.has_value()) {
        crop_label_->setText(QStringLiteral("GPU Scope error: %1").arg(QString::fromUtf8(res.error())));
        return;
    }

    last_autocrop_ = res->autocrop;
    last_image_ = QImage(res->image.rgba8.data(), res->image.width, res->image.height,
                         res->image.width * 4, QImage::Format_RGBA8888)
                      .copy();
    updatePixmap();

    signal_label_->setText(
        QStringLiteral("Frame #%1 \u2022 %2\u00D7%3 \u2022 %4 \u2022 %5-bit")
            .arg(last_frame_->frame_number)
            .arg(last_frame_->width)
            .arg(last_frame_->height)
            .arg(QString::fromUtf8(last_frame_->format.name.data(),
                                   static_cast<qsizetype>(last_frame_->format.name.size())))
            .arg(last_frame_->format.bits_per_component));

    if (last_autocrop_.valid) {
        crop_label_->setText(
            QStringLiteral("%1  \u2192  %2\u00D7%3")
                .arg(QString::fromStdString(last_autocrop_.formatAvsCrop()))
                .arg(last_autocrop_.croppedWidth())
                .arg(last_autocrop_.croppedHeight()));
        autocrop_btn_->setEnabled(true);
    } else {
        crop_label_->setText(QStringLiteral("GPU Autocrop: all-black frame"));
        autocrop_btn_->setEnabled(false);
    }
}

void ScopePanel::updatePixmap() {
    if (last_image_.isNull() || scope_canvas_->width() <= 6 || scope_canvas_->height() <= 6) {
        return;
    }
    const double dpr = devicePixelRatioF();
    const QSize target_px(std::max(1, static_cast<int>(std::lround((scope_canvas_->width() - 6) * dpr))),
                          std::max(1, static_cast<int>(std::lround((scope_canvas_->height() - 6) * dpr))));
    QPixmap pm = QPixmap::fromImage(last_image_).scaled(target_px, Qt::KeepAspectRatio,
                                                        Qt::SmoothTransformation);
    pm.setDevicePixelRatio(dpr);
    scope_canvas_->setPixmap(pm);
}

}  // namespace avsprism::ui
