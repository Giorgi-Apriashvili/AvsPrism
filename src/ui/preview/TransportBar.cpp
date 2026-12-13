#include "ui/preview/TransportBar.h"
#include "ui/ThemeManager.h"

#include <QHBoxLayout>
#include <QSignalBlocker>

#include <cmath>

namespace avsprism::ui {

namespace {

constexpr std::string_view kPlaySvg = "<polygon points='6,4 20,12 6,20' fill='currentColor'/>";
constexpr std::string_view kPauseSvg =
    "<rect x='6' y='4' width='4' height='16'/><rect x='14' y='4' width='4' height='16'/>";
constexpr std::string_view kStopSvg = "<rect x='6' y='6' width='12' height='12'/>";
constexpr std::string_view kPrevSvg =
    "<polygon points='19,20 9,12 19,4'/><line x1='5' y1='4' x2='5' y2='20'/>";
constexpr std::string_view kNextSvg =
    "<polygon points='5,4 15,12 5,20'/><line x1='19' y1='4' x2='19' y2='20'/>";

}  // namespace

TransportBar::TransportBar(QWidget* parent) : QWidget(parent) {
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(10, 4, 10, 6);
    lay->setSpacing(6);

    btn_prev_ = new QToolButton(this);
    btn_prev_->setToolTip(QStringLiteral("Previous Frame (Left)"));
    btn_play_ = new QToolButton(this);
    btn_play_->setToolTip(QStringLiteral("Play / Pause (Space)"));
    btn_stop_ = new QToolButton(this);
    btn_stop_->setToolTip(QStringLiteral("Stop"));
    btn_next_ = new QToolButton(this);
    btn_next_->setToolTip(QStringLiteral("Next Frame (Right)"));

    btn_mute_ = new QToolButton(this);
    btn_mute_->setCheckable(true);
    btn_mute_->setText(QStringLiteral("Vol"));
    btn_mute_->setToolTip(QStringLiteral("Mute / Unmute WASAPI Audio"));

    slider_volume_ = new QSlider(Qt::Horizontal, this);
    slider_volume_->setRange(0, 100);
    slider_volume_->setValue(100);
    slider_volume_->setFixedWidth(64);
    slider_volume_->setToolTip(QStringLiteral("WASAPI Audio Volume"));

    spin_frame_ = new QSpinBox(this);
    spin_frame_->setRange(0, 0);
    spin_frame_->setMinimumWidth(78);
    lbl_total_ = new QLabel(QStringLiteral("/ 0"), this);
    lbl_timecode_ = new QLabel(QStringLiteral("00:00:00.000"), this);
    lbl_timecode_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Mono', Consolas; padding: 0 6px;"));

    combo_zoom_ = new QComboBox(this);
    combo_zoom_->addItems({QStringLiteral("Fit"), QStringLiteral("50%"), QStringLiteral("100%"),
                           QStringLiteral("200%"), QStringLiteral("400%"), QStringLiteral("800%")});
    combo_zoom_->setToolTip(QStringLiteral("Viewport Zoom"));

    combo_compare_ = new QComboBox(this);
    combo_compare_->addItems({QStringLiteral("Single"), QStringLiteral("Split Wipe"),
                              QStringLiteral("Side-by-Side"), QStringLiteral("Diff Heatmap")});
    combo_compare_->setToolTip(QStringLiteral("Tab Comparison Mode"));

    combo_channel_ = new QComboBox(this);
    combo_channel_->addItems({QStringLiteral("Composite"), QStringLiteral("Plane 0 (Y/R)"),
                              QStringLiteral("Plane 1 (U/G)"), QStringLiteral("Plane 2 (V/B)"),
                              QStringLiteral("Alpha")});
    combo_channel_->setToolTip(QStringLiteral("Channel View"));

    combo_matrix_ = new QComboBox(this);
    combo_matrix_->addItems({QStringLiteral("Matrix: Auto"), QStringLiteral("BT.709"),
                             QStringLiteral("BT.601"), QStringLiteral("BT.2020"),
                             QStringLiteral("YCgCo")});
    combo_matrix_->setToolTip(QStringLiteral("YUV Color Matrix"));

    lbl_telemetry_ = new QLabel(QStringLiteral("Idle"), this);
    lbl_telemetry_->setStyleSheet(QStringLiteral("font-family: 'Cascadia Mono', Consolas; font-size: 11px;"));

    lay->addWidget(btn_prev_);
    lay->addWidget(btn_play_);
    lay->addWidget(btn_stop_);
    lay->addWidget(btn_next_);
    lay->addSpacing(4);
    lay->addWidget(btn_mute_);
    lay->addWidget(slider_volume_);
    lay->addSpacing(6);
    lay->addWidget(spin_frame_);
    lay->addWidget(lbl_total_);
    lay->addWidget(lbl_timecode_);
    lay->addStretch(1);
    lay->addWidget(combo_zoom_);
    lay->addWidget(combo_compare_);
    lay->addWidget(combo_channel_);
    lay->addWidget(combo_matrix_);
    lay->addSpacing(6);
    lay->addWidget(lbl_telemetry_);

    connect(btn_play_, &QToolButton::clicked, this, &TransportBar::playPauseToggled);
    connect(btn_stop_, &QToolButton::clicked, this, &TransportBar::stopClicked);
    connect(btn_prev_, &QToolButton::clicked, this, [this]() { emit stepRequested(-1); });
    connect(btn_next_, &QToolButton::clicked, this, [this]() { emit stepRequested(1); });
    connect(btn_mute_, &QToolButton::toggled, this, [this](bool muted) {
        btn_mute_->setText(muted ? QStringLiteral("Mute") : QStringLiteral("Vol"));
        emit muteToggled(muted);
    });
    connect(slider_volume_, &QSlider::valueChanged, this,
            [this](int v) { emit volumeChanged(static_cast<float>(v) / 100.0f); });
    connect(spin_frame_, &QSpinBox::valueChanged, this, &TransportBar::frameJumpRequested);

    connect(combo_zoom_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx == 0) {
            emit zoomFitRequested();
        } else {
            static constexpr double kZooms[] = {100.0, 50.0, 100.0, 200.0, 400.0, 800.0};
            if (idx > 0 && idx < 6) {
                emit zoomPercentRequested(kZooms[idx]);
            }
        }
    });
    connect(combo_compare_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        emit compareModeChanged(static_cast<render::CompareMode>(idx));
    });
    connect(combo_channel_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        emit channelViewChanged(static_cast<render::ChannelView>(idx));
    });
    connect(combo_matrix_, &QComboBox::currentIndexChanged, this, [this](int idx) {
        static constexpr render::ColorMatrix kMats[] = {
            render::ColorMatrix::Auto, render::ColorMatrix::Bt709, render::ColorMatrix::Bt601,
            render::ColorMatrix::Bt2020Ncl, render::ColorMatrix::YCgCo};
        if (idx >= 0 && idx < 5) {
            emit colorMatrixChanged(kMats[idx]);
        }
    });

    refreshIcons(icon_color_);
}

void TransportBar::refreshIcons(const QColor& icon_color) {
    icon_color_ = icon_color;
    btn_play_->setIcon(ThemeManager::makeSvgIcon(playing_ ? kPauseSvg : kPlaySvg, icon_color_));
    btn_stop_->setIcon(ThemeManager::makeSvgIcon(kStopSvg, icon_color_));
    btn_prev_->setIcon(ThemeManager::makeSvgIcon(kPrevSvg, icon_color_));
    btn_next_->setIcon(ThemeManager::makeSvgIcon(kNextSvg, icon_color_));
}

void TransportBar::setPlaying(bool playing) {
    playing_ = playing;
    btn_play_->setIcon(ThemeManager::makeSvgIcon(playing_ ? kPauseSvg : kPlaySvg, icon_color_));
}

void TransportBar::setClipBounds(int total_frames, double fps) {
    fps_ = fps > 0.0 ? fps : 24.0;
    const QSignalBlocker b(spin_frame_);
    spin_frame_->setRange(0, std::max(0, total_frames - 1));
    lbl_total_->setText(QStringLiteral("/ %1").arg(std::max(0, total_frames - 1)));
    lbl_timecode_->setText(formatTimecode(spin_frame_->value()));
}

void TransportBar::setCurrentFrame(int frame) {
    const QSignalBlocker b(spin_frame_);
    spin_frame_->setValue(frame);
    lbl_timecode_->setText(formatTimecode(frame));
}

void TransportBar::setZoomLabel(double percent, bool fit_mode) {
    const QSignalBlocker b(combo_zoom_);
    if (fit_mode) {
        combo_zoom_->setCurrentIndex(0);
    } else {
        combo_zoom_->setItemText(0, QStringLiteral("Fit (%1%)").arg(std::lround(percent)));
    }
}

void TransportBar::setTelemetryText(const QString& text) {
    lbl_telemetry_->setText(text);
}

QString TransportBar::formatTimecode(int frame) const {
    const double secs = (fps_ > 0.0 && frame >= 0) ? (static_cast<double>(frame) / fps_) : 0.0;
    const auto total_ms = static_cast<std::int64_t>(std::llround(secs * 1000.0));
    const auto hrs = total_ms / 3600000;
    const auto mins = (total_ms / 60000) % 60;
    const auto sec = (total_ms / 1000) % 60;
    const auto ms = total_ms % 1000;
    return QStringLiteral("%1:%2:%3.%4")
        .arg(hrs, 2, 10, QLatin1Char('0'))
        .arg(mins, 2, 10, QLatin1Char('0'))
        .arg(sec, 2, 10, QLatin1Char('0'))
        .arg(ms, 3, 10, QLatin1Char('0'));
}

}  // namespace avsprism::ui
