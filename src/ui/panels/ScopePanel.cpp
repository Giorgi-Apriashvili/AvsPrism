#include "ui/panels/ScopePanel.h"
#include "ui/ThemeManager.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

#include <cmath>

namespace avsprism::ui {

ScopePanel::ScopePanel(std::shared_ptr<render::D3D11Device> device, QWidget* parent)
    : QWidget(parent) {
    if (device) {
        gpu_scopes_ = std::make_unique<render::GpuScopes>(std::move(device));
    }

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    root->setSpacing(6);

    mode_combo_ = new QComboBox(this);
    mode_combo_->addItem(QStringLiteral("Histogram (RGB + Luma)"),
                         static_cast<int>(render::ScopeMode::Histogram));
    mode_combo_->addItem(QStringLiteral("Luma Waveform"),
                         static_cast<int>(render::ScopeMode::WaveformLuma));
    mode_combo_->addItem(QStringLiteral("RGB Parade"),
                         static_cast<int>(render::ScopeMode::RgbParade));
    mode_combo_->addItem(QStringLiteral("Vectorscope (Cb / Cr)"),
                         static_cast<int>(render::ScopeMode::Vectorscope));
    root->addWidget(mode_combo_);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(6);
    mod_combo_ = new QComboBox(this);
    mod_combo_->addItem(QStringLiteral("Mod2"), 2);
    mod_combo_->addItem(QStringLiteral("Mod4"), 4);
    mod_combo_->addItem(QStringLiteral("Mod8"), 8);
    mod_combo_->addItem(QStringLiteral("Mod16"), 16);
    bar->addWidget(mod_combo_);

    autocrop_btn_ = new QPushButton(QStringLiteral("Insert Autocrop"), this);
    autocrop_btn_->setProperty("compact", true);
    autocrop_btn_->setEnabled(false);
    bar->addWidget(autocrop_btn_, 1);
    root->addLayout(bar);

    scope_canvas_ = new QLabel(QStringLiteral("DirectCompute GPU Scopes ready"), this);
    scope_canvas_->setAlignment(Qt::AlignCenter);
    scope_canvas_->setMinimumHeight(200);
    scope_canvas_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    scope_canvas_->setStyleSheet(QStringLiteral(
        "background: #0B0E14; color: #94A3B8; border: 1px solid #262D3D; border-radius: 6px;"));
    root->addWidget(scope_canvas_, 1);

    crop_label_ = new QLabel(QStringLiteral("GPU Autocrop: waiting for frame"), this);
    crop_label_->setProperty("role", "badge");
    crop_label_->setWordWrap(true);
    root->addWidget(crop_label_);

    connect(mode_combo_, &QComboBox::currentIndexChanged, this, [this](int) { recompute(); });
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
    const auto mode = static_cast<render::ScopeMode>(mode_combo_->currentData().toInt());
    const int mod = mod_combo_->currentData().toInt();
    auto res = gpu_scopes_->computeScope(*last_frame_, mode, last_overrides_, mod);
    if (!res.has_value()) {
        crop_label_->setText(QStringLiteral("GPU Scope error: %1").arg(QString::fromUtf8(res.error())));
        return;
    }

    last_autocrop_ = res->autocrop;
    last_image_ = QImage(res->image.rgba8.data(), res->image.width, res->image.height,
                         res->image.width * 4, QImage::Format_RGBA8888)
                      .copy();
    updatePixmap();

    if (last_autocrop_.valid) {
        crop_label_->setText(
            QStringLiteral("GPU Autocrop: %1  ->  %2x%3")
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
    if (last_image_.isNull() || scope_canvas_->width() <= 4 || scope_canvas_->height() <= 4) {
        return;
    }
    const double dpr = devicePixelRatioF();
    const QSize target_px(std::max(1, static_cast<int>(std::lround((scope_canvas_->width() - 4) * dpr))),
                          std::max(1, static_cast<int>(std::lround((scope_canvas_->height() - 4) * dpr))));
    QPixmap pm = QPixmap::fromImage(last_image_).scaled(target_px, Qt::KeepAspectRatio,
                                                        Qt::SmoothTransformation);
    pm.setDevicePixelRatio(dpr);
    scope_canvas_->setPixmap(pm);
}

}  // namespace avsprism::ui
