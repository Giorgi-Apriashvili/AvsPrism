#pragma once

#include "engine/BookmarkManager.h"
#include "engine/FrameCache.h"
#include "ui/ThemeManager.h"
#include "ui/preview/VideoViewport.h"

#include <QWidget>

#include <vector>

namespace avsprism::ui {

class TimelineWidget final : public QWidget {
    Q_OBJECT

public:
    explicit TimelineWidget(QWidget* parent = nullptr);

    void setTotalFrames(int total_frames);
    void setCurrentFrame(int frame);
    void setCachedRanges(std::vector<engine::FrameRange> ranges);
    void setBookmarks(std::vector<int> bookmarks);
    void setTrimRanges(std::vector<engine::TrimRange> trims);
    void setLoopRange(int start_frame, int end_frame);
    void clearLoopRange();
    void setUpdateWhileDragging(bool enabled) noexcept { update_while_dragging_ = enabled; }
    void setKeybindings(const engine::KeybindingMap* kb) noexcept { keybindings_ = kb; }
    void applyTheme(AppTheme theme);

    [[nodiscard]] int currentFrame() const noexcept { return current_frame_; }
    [[nodiscard]] int totalFrames() const noexcept { return total_frames_; }

signals:
    void seekRequested(int frame);
    void keyActionRequested(avsprism::ui::PreviewKeyAction action);

protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    [[nodiscard]] QRectF trackRect() const noexcept;
    [[nodiscard]] int xToFrame(double x) const noexcept;
    [[nodiscard]] double frameToX(int frame) const noexcept;

    int total_frames_ = 0;
    int current_frame_ = 0;
    int hover_frame_ = -1;
    bool scrubbing_ = false;
    bool update_while_dragging_ = true;
    bool has_loop_ = false;
    int loop_start_ = 0;
    int loop_end_ = 0;

    std::vector<engine::FrameRange> cached_ranges_;
    std::vector<int> bookmarks_;
    std::vector<engine::TrimRange> trims_;
    const engine::KeybindingMap* keybindings_ = nullptr;
    AppTheme theme_ = AppTheme::Dark;
};

}  // namespace avsprism::ui
