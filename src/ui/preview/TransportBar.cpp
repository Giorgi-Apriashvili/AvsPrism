#include "ui/preview/TransportBar.h"
#include "ui/ThemeManager.h"

#include <QHBoxLayout>
#include <QSignalBlocker>

#include <cmath>

namespace avsprism::ui {

namespace {

constexpr std::string_view kPlaySvg = "<polygon points='6,4 20,12 6,20' fill='currentColor'/>";
constexpr std::string_view kPauseSvg =
    "<rect x='6' y='4' width='4' height='16' fill='currentColor'/>"
    "<rect x='14' y='4' width='4' height='16' fill='currentColor'/>";
constexpr std::string_view kStopSvg =
    "<rect x='6' y='6' width='12' height='12' rx='1.5' fill='currentColor'/>";
constexpr std::string_view kPrevSvg =
    "<polygon points='19,19 9,12 19,5' fill='currentColor'/>"
    "<line x1='5' y1='5' x2='5' y2='19'/>";
constexpr std::string_view kNextSvg =
    "<polygon points='5,5 15,12 5,19' fill='currentColor'/>"
    "<line x1='19' y1='5' x2='19' y2='19'/>";
constexpr std::string_view kVolOnSvg =
    "<polygon points='11 5 6 9 2 9 2 15 6 15 11 19 11 5'/>"
    "<path d='M15.54 8.46a5 5 0 0 1 0 7.07'/><path d='M19.07 4.93a10 10 0 0 1 0 14.14'/>";
constexpr std::string_view kVolMuteSvg =
    "<polygon points='11 5 6 9 2 9 2 15 6 15 11 19 11 5'/>"
    "<line x1='23' y1='9' x2='17' y2='15'/><line x1='17' y1='9' x2='23' y2='15'/>";

}  // namespace

TransportBar::TransportBar(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("TransportFrame"));
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(10, 4, 10, 6);
    lay->setSpacing(5);

    auto makeIconBtn = [this](const QString& tip) {
        auto* b = new QToolButton(this);
        b->setProperty("iconOnly", true);
        b->setFixedSize(28, 26);
        b->setIconSize(QSize(15, 15));
        b->setToolTip(tip);
        return b;
    };

    btn_prev_ = makeIconBtn(QStringLiteral("Previous Frame (Left / Alt+Left)"));
    btn_play_ = makeIconBtn(QStringLiteral("Play / Pause (Space / Ctrl+P)"));
    btn_stop_ = makeIconBtn(QStringLiteral("Stop"));
    btn_next_ = makeIconBtn(QStringLiteral("Next Frame (Right / Alt+Right)"));

    btn_mute_ = makeIconBtn(QStringLiteral("Mute / Unmute WASAPI Audio"));
    btn_mute_->setCheckable(true);

    slider_volume_ = new QSlider(Qt::Horizontal, this);
    slider_volume_->setRange(0, 100);
    slider_volume_->setValue(100);
    slider_volume_->setFixedWidth(56);
    slider_volume_->setToolTip(QStringLiteral("WASAPI Audio Volume"));

    spin_frame_ = new QSpinBox(this);
    spin_frame_->setRange(0, 0);
    spin_frame_->setFixedWidth(78);
    spin_frame_->setAlignment(Qt::AlignRight);
    spin_frame_->setFont(ThemeManager::makeMonoFont(9.0));
    spin_frame_->setToolTip(QStringLiteral("Current Frame (Ctrl+G to jump)"));

    lbl_total_ = new QLabel(QStringLiteral("/ 0"), this);
    lbl_total_->setProperty("role", "mono");

    lbl_timecode_ = new QLabel(QStringLiteral("00:00:00.000"), this);
    lbl_timecode_->setProperty("role", "badge");

    combo_zoom_ = new QComboBox(this);
    combo_zoom_->addItems({QStringLiteral("Fit"), QStringLiteral("50%"), QStringLiteral("100%"),
                           QStringLiteral("200%"), QStringLiteral("400%"), QStringLiteral("800%")});
    combo_zoom_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    combo_zoom_->setMinimumWidth(68);
    combo_zoom_->setToolTip(QStringLiteral("Viewport Zoom (Ctrl+1 Fit, Ctrl+0 100%)"));

    combo_compare_ = new QComboBox(this);
    combo_compare_->addItems({QStringLiteral("Single"), QStringLiteral("Split Wipe"),
                              QStringLiteral("Side-by-Side"), QStringLiteral("Diff Map")});
    combo_compare_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    combo_compare_->setToolTip(QStringLiteral("A/B Tab Comparison Mode"));

    combo_channel_ = new QComboBox(this);
    combo_channel_->addItems({QStringLiteral("Composite"), QStringLiteral("Y / R"),
                              QStringLiteral("U / G"), QStringLiteral("V / B"),
                              QStringLiteral("Alpha")});
    combo_channel_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    combo_channel_->setToolTip(QStringLiteral("Channel View"));

    combo_matrix_ = new QComboBox(this);
    combo_matrix_->addItems({QStringLiteral("Matrix: Auto"), QStringLiteral("BT.709"),
                             QStringLiteral("BT.601"), QStringLiteral("BT.2020"),
                             QStringLiteral("YCgCo")});
    combo_matrix_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    combo_matrix_->setToolTip(QStringLiteral("YUV Colorimetry Matrix"));

    lbl_telemetry_ = new QLabel(QStringLiteral("Idle"), this);
    lbl_telemetry_->setProperty("role", "mono");
    lbl_telemetry_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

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
    lay->addSpacing(4);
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
        btn_mute_->setIcon(
            ThemeManager::makeSvgIcon(muted ? kVolMuteSvg : kVolOnSvg, icon_color_, 15));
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
    btn_prev_->setIcon(ThemeManager::makeSvgIcon(kPrevSvg, icon_color_, 15));
    btn_play_->setIcon(ThemeManager::makeSvgIcon(playing_ ? kPauseSvg : kPlaySvg, icon_color_, 15));
    btn_stop_->setIcon(ThemeManager::makeSvgIcon(kStopSvg, icon_color_, 15));
    btn_next_->setIcon(ThemeManager::makeSvgIcon(kNextSvg, icon_color_, 15));
    btn_mute_->setIcon(ThemeManager::makeSvgIcon(
        btn_mute_->isChecked() ? kVolMuteSvg : kVolOnSvg, icon_color_, 15));
}

void TransportBar::setPlaying(bool playing) {
    playing_ = playing;
    btn_play_->setIcon(ThemeManager::makeSvgIcon(playing_ ? kPauseSvg : kPlaySvg, icon_color_, 15));
}

void TransportBar::setClipBounds(int total_frames, double fps) {
    fps_ = (fps > 0.0) ? fps : 24.0;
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
        combo_zoom_->setItemText(0, QStringLiteral("Fit"));
        combo_zoom_->setCurrentIndex(0);
    } else {
        const int rounded = static_cast<int>(std::lround(percent));
        if (rounded == 50) combo_zoom_->setCurrentIndex(1);
        else if (rounded == 100) combo_zoom_->setCurrentIndex(2);
        else if (rounded == 200) combo_zoom_->setCurrentIndex(3);
        else if (rounded == 400) combo_zoom_->setCurrentIndex(4);
        else if (rounded == 800) combo_zoom_->setCurrentIndex(5);
        else {
            combo_zoom_->setItemText(0, QStringLiteral("%1%").arg(rounded));
            combo_zoom_->setCurrentIndex(0);
        }
    }
}

void TransportBar::setTelemetryText(const QString& text) {
    lbl_telemetry_->setText(text);
}

void TransportBar::syncDisplayControls(render::CompareMode compare, render::ChannelView channel,
                                       render::ColorMatrix matrix) {
    {
        const QSignalBlocker b(combo_compare_);
        const int idx = static_cast<int>(compare);
        if (idx >= 0 && idx < combo_compare_->count()) {
            combo_compare_->setCurrentIndex(idx);
        }
    }
    {
        const QSignalBlocker b(combo_channel_);
        const int idx = static_cast<int>(channel);
        if (idx >= 0 && idx < combo_channel_->count()) {
            combo_channel_->setCurrentIndex(idx);
        }
    }
    {
        const QSignalBlocker b(combo_matrix_);
        int idx = 0;
        switch (matrix) {
            case render::ColorMatrix::Bt709: idx = 1; break;
            case render::ColorMatrix::Bt601: idx = 2; break;
            case render::ColorMatrix::Bt2020Ncl: idx = 3; break;
            case render::ColorMatrix::YCgCo: idx = 4; break;
            default: idx = 0; break;
        }
        combo_matrix_->setCurrentIndex(idx);
    }
}

QString TransportBar::formatTimecode(int frame) const {
    const double sec = (fps_ > 0.0) ? (static_cast<double>(std::max(0, frame)) / fps_) : 0.0;
    const int total_ms = static_cast<int>(std::llround(sec * 1000.0));
    const int ms = total_ms % 1000;
    const int s = (total_ms / 1000) % 60;
    const int m = (total_ms / 60000) % 60;
    const int h = total_ms / 3600000;
    return QStringLiteral("%1:%2:%3.%4")
        .arg(h, 2, 10, QLatin1Char('0'))
        .arg(m, 2, 10, QLatin1Char('0'))
        .arg(s, 2, 10, QLatin1Char('0'))
        .arg(ms, 3, 10, QLatin1Char('0'));
}

}  // namespace avsprism::ui
