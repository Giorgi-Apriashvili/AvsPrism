#include "ui/preview/TimelineWidget.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace avsprism::ui {

TimelineWidget::TimelineWidget(QWidget* parent) : QWidget(parent) {
    setFixedHeight(36);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
}

void TimelineWidget::setTotalFrames(int total_frames) {
    total_frames_ = std::max(0, total_frames);
    current_frame_ = (total_frames_ > 0) ? std::clamp(current_frame_, 0, total_frames_ - 1) : 0;
    update();
}

void TimelineWidget::setCurrentFrame(int frame) {
    const int clamped = (total_frames_ > 0) ? std::clamp(frame, 0, total_frames_ - 1) : 0;
    if (clamped != current_frame_) {
        current_frame_ = clamped;
        update();
    }
}

void TimelineWidget::setCachedRanges(std::vector<engine::FrameRange> ranges) {
    cached_ranges_ = std::move(ranges);
    update();
}

void TimelineWidget::setBookmarks(std::vector<int> bookmarks) {
    bookmarks_ = std::move(bookmarks);
    update();
}

void TimelineWidget::setTrimRanges(std::vector<engine::TrimRange> trims) {
    trims_ = std::move(trims);
    update();
}

void TimelineWidget::setLoopRange(int start_frame, int end_frame) {
    has_loop_ = true;
    loop_start_ = std::min(start_frame, end_frame);
    loop_end_ = std::max(start_frame, end_frame);
    update();
}

void TimelineWidget::clearLoopRange() {
    has_loop_ = false;
    update();
}

QRectF TimelineWidget::trackRect() const noexcept {
    constexpr double kPadX = 14.0;
    constexpr double kTrackH = 8.0;
    return QRectF(kPadX, (height() - kTrackH) * 0.5, std::max(1.0, width() - kPadX * 2.0), kTrackH);
}

int TimelineWidget::xToFrame(double x) const noexcept {
    if (total_frames_ <= 1) {
        return 0;
    }
    const QRectF r = trackRect();
    const double t = std::clamp((x - r.left()) / std::max(1.0, r.width()), 0.0, 1.0);
    return static_cast<int>(std::llround(t * (total_frames_ - 1)));
}

double TimelineWidget::frameToX(int frame) const noexcept {
    const QRectF r = trackRect();
    if (total_frames_ <= 1) {
        return r.left();
    }
    const double t =
        std::clamp(static_cast<double>(frame) / static_cast<double>(total_frames_ - 1), 0.0, 1.0);
    return r.left() + t * r.width();
}

void TimelineWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF tr = trackRect();

    // Base track groove
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x25, 0x2A, 0x36));
    p.drawRoundedRect(tr, 4.0, 4.0);

    if (total_frames_ <= 0) {
        return;
    }

    // Cached-frame map rendered directly on the lower strip of the track (emerald green)
    p.setBrush(QColor(0x2E, 0xCC, 0x71, 200));
    for (const auto& range : cached_ranges_) {
        const double x0 = frameToX(range.start);
        const double x1 = frameToX(range.end);
        const double seg_w = std::max(2.0, x1 - x0);
        p.drawRoundedRect(QRectF(x0, tr.bottom() - 3.0, seg_w, 3.0), 1.5, 1.5);
    }

    // Trim selection ranges rendered on the upper track strip (violet)
    p.setBrush(QColor(0xA7, 0x8B, 0xFA, 210));
    for (const auto& t : trims_) {
        const double x0 = frameToX(t.start_frame);
        const double x1 = frameToX(t.end_frame);
        const double seg_w = std::max(2.0, x1 - x0);
        p.drawRoundedRect(QRectF(x0, tr.top(), seg_w, 3.5), 1.5, 1.5);
    }

    // Optional A-B loop tint
    if (has_loop_) {
        const double lx0 = frameToX(loop_start_);
        const double lx1 = frameToX(loop_end_);
        p.setBrush(QColor(0x4C, 0xC2, 0xFF, 60));
        p.drawRect(QRectF(lx0, tr.top() - 3.0, std::max(2.0, lx1 - lx0), tr.height() + 6.0));
    }

    // Accent progress up to playhead
    const double head_x = frameToX(current_frame_);
    p.setBrush(QColor(0x4C, 0xC2, 0xFF, 180));
    p.drawRoundedRect(QRectF(tr.left(), tr.top(), std::max(0.0, head_x - tr.left()), 4.0), 2.0,
                      2.0);

    // Bookmark ticks
    p.setBrush(QColor(0xFB, 0xBF, 0x24));
    for (int bm : bookmarks_) {
        const double bx = frameToX(bm);
        QPolygonF diamond;
        diamond << QPointF(bx, tr.top() - 7.0) << QPointF(bx + 3.5, tr.top() - 3.5)
                << QPointF(bx, tr.top()) << QPointF(bx - 3.5, tr.top() - 3.5);
        p.drawPolygon(diamond);
    }

    // Hover hairline
    if (hover_frame_ >= 0 && !scrubbing_) {
        const double hx = frameToX(hover_frame_);
        p.setPen(QPen(QColor(0xFF, 0xFF, 0xFF, 90), 1.0));
        p.drawLine(QPointF(hx, tr.top() - 4.0), QPointF(hx, tr.bottom() + 4.0));
    }

    // Playhead knob
    const double cy = tr.center().y();
    p.setPen(QPen(QColor(0x0B, 0x0E, 0x14), 2.0));
    p.setBrush(QColor(0x4C, 0xC2, 0xFF));
    p.drawEllipse(QPointF(head_x, cy), 7.0, 7.0);
}

void TimelineWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && total_frames_ > 0) {
        scrubbing_ = true;
        const int f = xToFrame(event->position().x());
        setCurrentFrame(f);
        emit seekRequested(f);
    }
}

void TimelineWidget::mouseMoveEvent(QMouseEvent* event) {
    if (total_frames_ <= 0) {
        return;
    }
    const int f = xToFrame(event->position().x());
    hover_frame_ = f;
    if (scrubbing_) {
        setCurrentFrame(f);
        emit seekRequested(f);
    } else {
        QToolTip::showText(event->globalPosition().toPoint(),
                           QStringLiteral("Frame %1 / %2").arg(f).arg(total_frames_ - 1), this);
    }
    update();
}

void TimelineWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        scrubbing_ = false;
        update();
    }
}

void TimelineWidget::wheelEvent(QWheelEvent* event) {
    if (total_frames_ <= 1) {
        return;
    }
    const int step = (event->angleDelta().y() > 0) ? 1 : -1;
    const int target = std::clamp(current_frame_ + step, 0, total_frames_ - 1);
    if (target != current_frame_) {
        setCurrentFrame(target);
        emit seekRequested(target);
    }
    event->accept();
}

void TimelineWidget::leaveEvent(QEvent*) {
    hover_frame_ = -1;
    update();
}

}  // namespace avsprism::ui
