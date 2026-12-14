#include "ui/preview/TimelineWidget.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace avsprism::ui {

TimelineWidget::TimelineWidget(QWidget* parent) : QWidget(parent) {
    setFixedHeight(34);
    setMouseTracking(true);
    setFocusPolicy(Qt::ClickFocus);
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

void TimelineWidget::applyTheme(AppTheme theme) {
    theme_ = theme;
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

    const auto c = ThemeManager::colors(theme_);
    p.fillRect(rect(), c.rail_bg);

    const QRectF tr = trackRect();

    // Base track groove (high-contrast in both Obsidian Dark and Daylight Light)
    const QColor groove_bg = (theme_ == AppTheme::Light) ? c.border : c.control_bg;
    p.setPen(QPen(c.border, 1.0));
    p.setBrush(groove_bg);
    p.drawRoundedRect(tr, 4.0, 4.0);
    p.setPen(Qt::NoPen);

    // Subtle precision ruler ticks above the track
    if (tr.width() > 160.0) {
        QColor tick_col = c.text_muted;
        tick_col.setAlpha(theme_ == AppTheme::Light ? 90 : 70);
        p.setPen(QPen(tick_col, 1.0));
        constexpr int kTicks = 20;
        for (int i = 0; i <= kTicks; ++i) {
            const double tx = tr.left() + (tr.width() * i) / kTicks;
            const double th = (i % 5 == 0) ? 4.5 : 2.5;
            p.drawLine(QPointF(tx, tr.top() - 2.0 - th), QPointF(tx, tr.top() - 2.0));
        }
        p.setPen(Qt::NoPen);
    }

    if (total_frames_ <= 0) {
        return;
    }

    // Cached-frame map rendered directly on the lower strip of the track (emerald green)
    QColor cache_col = c.cache_bar;
    cache_col.setAlpha(210);
    p.setBrush(cache_col);
    for (const auto& range : cached_ranges_) {
        const double x0 = frameToX(range.start);
        const double x1 = frameToX(range.end);
        const double seg_w = std::max(2.0, x1 - x0);
        p.drawRoundedRect(QRectF(x0, tr.bottom() - 3.0, seg_w, 3.0), 1.5, 1.5);
    }

    // Trim selection ranges rendered on the upper track strip (indigo/violet)
    QColor trim_col = c.secondary_accent;
    trim_col.setAlpha(220);
    p.setBrush(trim_col);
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
        QColor loop_col = c.accent;
        loop_col.setAlpha(60);
        p.setBrush(loop_col);
        p.drawRect(QRectF(lx0, tr.top() - 3.0, std::max(2.0, lx1 - lx0), tr.height() + 6.0));
    }

    // Accent progress up to playhead
    const double head_x = frameToX(current_frame_);
    QColor prog_col = c.accent;
    prog_col.setAlpha(200);
    p.setBrush(prog_col);
    p.drawRoundedRect(QRectF(tr.left(), tr.top(), std::max(0.0, head_x - tr.left()), 4.0), 2.0,
                      2.0);

    // Bookmark diamonds
    p.setBrush(c.warning);
    for (int bm : bookmarks_) {
        const double bx = frameToX(bm);
        QPolygonF diamond;
        diamond << QPointF(bx, tr.top() - 7.0) << QPointF(bx + 3.5, tr.top() - 3.5)
                << QPointF(bx, tr.top()) << QPointF(bx - 3.5, tr.top() - 3.5);
        p.drawPolygon(diamond);
    }

    // Theme-aware hover hairline
    if (hover_frame_ >= 0 && !scrubbing_) {
        const double hx = frameToX(hover_frame_);
        QColor hover_col = c.text_primary;
        hover_col.setAlpha(95);
        p.setPen(QPen(hover_col, 1.0));
        p.drawLine(QPointF(hx, tr.top() - 4.0), QPointF(hx, tr.bottom() + 4.0));
    }

    // Playhead knob
    const double cy = tr.center().y();
    p.setPen(QPen(c.window_bg, 2.0));
    p.setBrush(c.accent);
    p.drawEllipse(QPointF(head_x, cy), 6.5, 6.5);
}

void TimelineWidget::keyPressEvent(QKeyEvent* event) {
    const auto mods = event->modifiers();
    const bool ctrl = (mods & Qt::ControlModifier) != 0;
    const bool shift = (mods & Qt::ShiftModifier) != 0;
    if ((mods & Qt::AltModifier) == 0) {
        switch (event->key()) {
            case Qt::Key_Space: emit keyActionRequested(PreviewKeyAction::TogglePlay); return;
            case Qt::Key_Left:
                emit keyActionRequested(ctrl ? PreviewKeyAction::StepPrev100
                                             : (shift ? PreviewKeyAction::StepPrevSecond
                                                      : PreviewKeyAction::StepPrevFrame));
                return;
            case Qt::Key_Right:
                emit keyActionRequested(ctrl ? PreviewKeyAction::StepNext100
                                             : (shift ? PreviewKeyAction::StepNextSecond
                                                      : PreviewKeyAction::StepNextFrame));
                return;
            case Qt::Key_Home: emit keyActionRequested(PreviewKeyAction::JumpFirstFrame); return;
            case Qt::Key_End: emit keyActionRequested(PreviewKeyAction::JumpLastFrame); return;
            case Qt::Key_PageUp:
                if (!ctrl) {
                    emit keyActionRequested(PreviewKeyAction::StepPrev50);
                    return;
                }
                break;
            case Qt::Key_PageDown:
                if (!ctrl) {
                    emit keyActionRequested(PreviewKeyAction::StepNext50);
                    return;
                }
                break;
            case Qt::Key_F6:
            case Qt::Key_Escape:
                emit keyActionRequested(PreviewKeyAction::FocusEditor);
                return;
            default: break;
        }
    }
    QWidget::keyPressEvent(event);
}

void TimelineWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && total_frames_ > 0) {
        scrubbing_ = true;
        const int f = xToFrame(event->position().x());
        setCurrentFrame(f);
        if (update_while_dragging_) {
            emit seekRequested(f);
        }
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
        if (update_while_dragging_) {
            emit seekRequested(f);
        } else {
            QToolTip::showText(event->globalPosition().toPoint(),
                               QStringLiteral("Frame %1 / %2").arg(f).arg(total_frames_ - 1), this);
        }
    } else {
        QToolTip::showText(event->globalPosition().toPoint(),
                           QStringLiteral("Frame %1 / %2").arg(f).arg(total_frames_ - 1), this);
    }
    update();
}

void TimelineWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const bool was_scrubbing = scrubbing_;
        scrubbing_ = false;
        if (was_scrubbing && !update_while_dragging_ && total_frames_ > 0) {
            emit seekRequested(current_frame_);
        }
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
