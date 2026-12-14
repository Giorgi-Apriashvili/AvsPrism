#include "ui/panels/AudioWaveformStrip.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace avsprism::ui {

AudioWaveformStrip::AudioWaveformStrip(AppTheme theme, QWidget* parent)
    : QWidget(parent), theme_(theme) {
    setFixedHeight(84);
    setCursor(Qt::PointingHandCursor);
}

void AudioWaveformStrip::setTheme(AppTheme theme) {
    theme_ = theme;
    update();
}

void AudioWaveformStrip::setData(const engine::AudioLoopWindow& window,
                                 std::vector<engine::WaveformPeak> peaks, double fps,
                                 bool has_audio) {
    window_ = window;
    peaks_ = std::move(peaks);
    fps_ = (fps > 0.0) ? fps : 24.0;
    has_audio_ = has_audio;
    update();
}

void AudioWaveformStrip::setPlayheadSeconds(double sec) {
    playhead_sec_ = sec;
    update();
}

void AudioWaveformStrip::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto c = ThemeManager::colors(theme_);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

    p.setPen(QPen(c.border, 1.0));
    p.setBrush(c.control_bg);
    p.drawRoundedRect(r, 6.0, 6.0);

    const qreal mid_y = r.center().y();
    p.setPen(QPen(c.border, 1.0, Qt::DashLine));
    p.drawLine(QPointF(r.left() + 4.0, mid_y), QPointF(r.right() - 4.0, mid_y));

    if (!has_audio_) {
        p.setPen(c.text_muted);
        p.drawText(r.adjusted(8, 0, -8, 0), Qt::AlignCenter,
                   QStringLiteral("No audio track \u2014 load audio (AudioDub / FFAudioSource)"));
        return;
    }
    if (peaks_.empty() || !window_.isValid()) {
        p.setPen(c.text_muted);
        p.drawText(r.adjusted(8, 0, -8, 0), Qt::AlignCenter,
                   QStringLiteral("Loading audio waveform..."));
        return;
    }

    const qreal pad_x = 6.0;
    const qreal draw_w = std::max(1.0, r.width() - pad_x * 2.0);
    const qreal half_h = (r.height() * 0.5) - 8.0;
    const double span_sec = std::max(1e-6, window_.end_seconds - window_.start_seconds);

    const std::size_t n = peaks_.size();
    const qreal step = draw_w / static_cast<qreal>(n);
    const qreal bar_w = std::max(1.0, step - 0.8);
    QColor peak_col = c.accent;
    peak_col.setAlpha(135);
    QColor rms_col = c.accent;
    rms_col.setAlpha(235);

    for (std::size_t i = 0; i < n; ++i) {
        const qreal x = r.left() + pad_x + static_cast<qreal>(i) * step;
        const auto& pk = peaks_[i];
        const qreal y_top = mid_y - static_cast<qreal>(std::clamp(pk.max_val, -1.0f, 1.0f)) * half_h;
        const qreal y_bot = mid_y - static_cast<qreal>(std::clamp(pk.min_val, -1.0f, 1.0f)) * half_h;
        p.fillRect(QRectF(x, std::min(y_top, y_bot), bar_w, std::max(1.0, std::abs(y_bot - y_top))),
                   peak_col);

        const qreal rms_h = static_cast<qreal>(std::clamp(pk.rms, 0.0f, 1.0f)) * half_h;
        if (rms_h > 0.5) {
            p.fillRect(QRectF(x, mid_y - rms_h, bar_w, rms_h * 2.0), rms_col);
        }
    }

    // Anchor cut marker (exact current frame boundary)
    const double anchor_t =
        std::clamp((window_.anchor_seconds - window_.start_seconds) / span_sec, 0.0, 1.0);
    const qreal ax = r.left() + pad_x + static_cast<qreal>(anchor_t) * draw_w;
    p.setPen(QPen(c.warning, 2.0));
    p.drawLine(QPointF(ax, r.top() + 2.0), QPointF(ax, r.bottom() - 2.0));

    // Live WASAPI playhead
    if (playhead_sec_ >= window_.start_seconds && playhead_sec_ <= window_.end_seconds) {
        const double pt = (playhead_sec_ - window_.start_seconds) / span_sec;
        const qreal px = r.left() + pad_x + static_cast<qreal>(pt) * draw_w;
        p.setPen(QPen(c.text_primary, 1.5));
        p.drawLine(QPointF(px, r.top() + 3.0), QPointF(px, r.bottom() - 3.0));
    }

    QFont f = font();
    f.setPointSizeF(7.5);
    p.setFont(f);
    p.setPen(c.text_muted);
    p.drawText(r.adjusted(8, 3, -8, -3), Qt::AlignLeft | Qt::AlignTop,
               QStringLiteral("F%1").arg(window_.start_frame));
    p.drawText(r.adjusted(8, 3, -8, -3), Qt::AlignRight | Qt::AlignTop,
               QStringLiteral("F%1").arg(window_.end_frame));
}

void AudioWaveformStrip::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && window_.isValid()) {
        emitFrameAtX(event->position().x());
    }
}

void AudioWaveformStrip::mouseMoveEvent(QMouseEvent* event) {
    if ((event->buttons() & Qt::LeftButton) != 0 && window_.isValid()) {
        emitFrameAtX(event->position().x());
    }
}

void AudioWaveformStrip::emitFrameAtX(double mx) {
    const double pad_x = 6.0;
    const double draw_w = std::max(1.0, static_cast<double>(width()) - pad_x * 2.0);
    const double t = std::clamp((mx - pad_x) / draw_w, 0.0, 1.0);
    const double sec = window_.start_seconds + t * (window_.end_seconds - window_.start_seconds);
    const int target_frame = std::max(0, static_cast<int>(std::floor(sec * fps_)));
    emit frameClicked(target_frame);
}

}  // namespace avsprism::ui
