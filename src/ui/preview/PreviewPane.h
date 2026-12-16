#pragma once

#include "avs/FrameBuffer.h"
#include "engine/FrameCache.h"
#include "engine/PlaybackController.h"
#include "render/D3D11Device.h"
#include "ui/preview/TimelineWidget.h"
#include "ui/preview/TransportBar.h"
#include "ui/preview/VideoViewport.h"

#include <QStringList>
#include <QTimer>
#include <QWidget>

#include <memory>
#include <vector>

namespace avsprism::ui {

class PreviewPane final : public QWidget {
    Q_OBJECT

public:
    explicit PreviewPane(std::shared_ptr<render::D3D11Device> device, QWidget* parent = nullptr);
    ~PreviewPane() override;

    [[nodiscard]] VideoViewport* viewport() noexcept { return viewport_; }
    [[nodiscard]] TimelineWidget* timeline() noexcept { return timeline_; }
    [[nodiscard]] TransportBar* transport() noexcept { return transport_; }
    [[nodiscard]] engine::PlaybackController& playback() noexcept { return playback_; }

    void configureClip(int total_frames, std::uint32_t fps_num, std::uint32_t fps_den);
    void presentPrimaryFrame(int frame_number, std::shared_ptr<const avs::FrameBuffer> frame);
    void presentCompareFrame(std::shared_ptr<const avs::FrameBuffer> frame);
    void clearCompareFrame();
    void setCachedRanges(std::vector<engine::FrameRange> ranges);
    void setTelemetryText(const QString& text);
    void applyViewportState(const render::ViewportState& state);
    void setUpdateWhileDragging(bool enabled) noexcept {
        timeline_->setUpdateWhileDragging(enabled);
    }
    void setWheelFunction(engine::WheelFunction fn) noexcept { viewport_->setWheelFunction(fn); }
    void setKeybindings(const engine::KeybindingMap* kb) noexcept {
        viewport_->setKeybindings(kb);
        timeline_->setKeybindings(kb);
    }
    void applyTheme(AppTheme theme);
    void focusPreview();

    void togglePlayback();
    void stopPlayback();
    void stepFrames(int delta);
    void jumpToFrame(int frame);

signals:
    void seekRequested(int frame);
    void userScrubbed(int frame);
    void playbackStateChanged(bool playing);
    void focusEditorRequested();
    void selectTabRequested(int tab_index);
    void previewFocusChanged(bool focused);
    void previewClicked();
    void errorBannerClicked();
    void contextMenuRequested(const QPoint& global_pos);
    void clearCompareRequested();
    void compareModeRequested(avsprism::render::CompareMode mode);
    void filesDropped(const QStringList& paths);

private:
    VideoViewport* viewport_ = nullptr;
    TimelineWidget* timeline_ = nullptr;
    TransportBar* transport_ = nullptr;
    engine::PlaybackController playback_;
    QTimer* playback_timer_ = nullptr;
};

}  // namespace avsprism::ui
