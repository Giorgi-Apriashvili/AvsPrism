#include "ui/preview/PreviewPane.h"

#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace avsprism::ui {

namespace {

double steadyNowSec() noexcept {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

}  // namespace

PreviewPane::PreviewPane(std::shared_ptr<render::D3D11Device> device, QWidget* parent)
    : QWidget(parent) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    viewport_ = new VideoViewport(std::move(device), this);
    timeline_ = new TimelineWidget(this);
    transport_ = new TransportBar(this);

    lay->addWidget(viewport_, 1);
    lay->addWidget(timeline_);
    lay->addWidget(transport_);

    playback_timer_ = new QTimer(this);
    playback_timer_->setTimerType(Qt::PreciseTimer);
    playback_timer_->setInterval(4);

    auto handlePreviewKey = [this](PreviewKeyAction act) {
        const int fps_step = std::max(1, static_cast<int>(std::lround(playback_.nominalFps())));
        switch (act) {
            case PreviewKeyAction::TogglePlay: togglePlayback(); break;
            case PreviewKeyAction::StepPrevFrame: stepFrames(-1); break;
            case PreviewKeyAction::StepNextFrame: stepFrames(1); break;
            case PreviewKeyAction::StepPrevSecond: stepFrames(-fps_step); break;
            case PreviewKeyAction::StepNextSecond: stepFrames(fps_step); break;
            case PreviewKeyAction::StepPrev50: stepFrames(-50); break;
            case PreviewKeyAction::StepNext50: stepFrames(50); break;
            case PreviewKeyAction::StepPrev100: stepFrames(-100); break;
            case PreviewKeyAction::StepNext100: stepFrames(100); break;
            case PreviewKeyAction::JumpFirstFrame: jumpToFrame(0); break;
            case PreviewKeyAction::JumpLastFrame:
                jumpToFrame(std::max(0, timeline_->totalFrames() - 1));
                break;
            case PreviewKeyAction::ZoomIn: viewport_->zoomByFactor(1.25); break;
            case PreviewKeyAction::ZoomOut: viewport_->zoomByFactor(1.0 / 1.25); break;
            case PreviewKeyAction::Zoom100: viewport_->setZoomPercent(100.0); break;
            case PreviewKeyAction::ZoomFit: viewport_->setFitToWindow(); break;
            case PreviewKeyAction::SelectTab1: emit selectTabRequested(0); break;
            case PreviewKeyAction::SelectTab2: emit selectTabRequested(1); break;
            case PreviewKeyAction::SelectTab3: emit selectTabRequested(2); break;
            case PreviewKeyAction::SelectTab4: emit selectTabRequested(3); break;
            case PreviewKeyAction::SelectTab5: emit selectTabRequested(4); break;
            case PreviewKeyAction::SelectTab6: emit selectTabRequested(5); break;
            case PreviewKeyAction::SelectTab7: emit selectTabRequested(6); break;
            case PreviewKeyAction::SelectTab8: emit selectTabRequested(7); break;
            case PreviewKeyAction::SelectTab9: emit selectTabRequested(8); break;
            case PreviewKeyAction::FocusEditor: emit focusEditorRequested(); break;
        }
    };

    connect(viewport_, &VideoViewport::keyActionRequested, this, handlePreviewKey);
    connect(timeline_, &TimelineWidget::keyActionRequested, this, handlePreviewKey);
    connect(viewport_, &VideoViewport::focusChanged, this, &PreviewPane::previewFocusChanged);
    connect(viewport_, &VideoViewport::previewClicked, this, &PreviewPane::previewClicked);
    connect(viewport_, &VideoViewport::errorBannerClicked, this, &PreviewPane::errorBannerClicked);
    connect(viewport_, &VideoViewport::contextMenuRequested, this,
            &PreviewPane::contextMenuRequested);
    connect(viewport_, &VideoViewport::clearCompareRequested, this,
            &PreviewPane::clearCompareRequested);
    connect(viewport_, &VideoViewport::filesDropped, this, &PreviewPane::filesDropped);
    connect(viewport_, &VideoViewport::wheelStepRequested, this, &PreviewPane::stepFrames);

    connect(timeline_, &TimelineWidget::seekRequested, this, [this](int frame) {
        playback_.setCurrentFrame(frame);
        transport_->setCurrentFrame(frame);
        emit userScrubbed(frame);
        emit seekRequested(frame);
    });
    connect(transport_, &TransportBar::playPauseToggled, this, &PreviewPane::togglePlayback);
    connect(transport_, &TransportBar::stopClicked, this, &PreviewPane::stopPlayback);
    connect(transport_, &TransportBar::stepRequested, this, &PreviewPane::stepFrames);
    connect(transport_, &TransportBar::frameJumpRequested, this, [this](int frame) {
        playback_.setCurrentFrame(frame);
        timeline_->setCurrentFrame(frame);
        emit userScrubbed(frame);
        emit seekRequested(frame);
    });
    connect(transport_, &TransportBar::zoomFitRequested, this,
            [this]() { viewport_->setFitToWindow(); });
    connect(transport_, &TransportBar::zoomPercentRequested, this,
            [this](double pct) { viewport_->setZoomPercent(pct); });
    connect(transport_, &TransportBar::compareModeChanged, this, [this](render::CompareMode mode) {
        auto st = viewport_->viewportState();
        st.compare_mode = mode;
        viewport_->setViewportState(st);
        emit compareModeRequested(mode);
    });
    connect(transport_, &TransportBar::channelViewChanged, this, [this](render::ChannelView ch) {
        auto st = viewport_->viewportState();
        st.colorimetry.channel_view = ch;
        viewport_->setViewportState(st);
    });
    connect(transport_, &TransportBar::colorMatrixChanged, this, [this](render::ColorMatrix mat) {
        auto st = viewport_->viewportState();
        st.colorimetry.matrix = mat;
        viewport_->setViewportState(st);
    });
    connect(viewport_, &VideoViewport::zoomChanged, transport_, &TransportBar::setZoomLabel);

    connect(playback_timer_, &QTimer::timeout, this, [this]() {
        if (const auto next = playback_.tick(); next.has_value()) {
            timeline_->setCurrentFrame(*next);
            transport_->setCurrentFrame(*next);
            emit seekRequested(*next);
        }
    });
}

PreviewPane::~PreviewPane() {
    playback_timer_->stop();
}

void PreviewPane::configureClip(int total_frames, std::uint32_t fps_num, std::uint32_t fps_den) {
    playback_.configureClip(total_frames, fps_num, fps_den);
    timeline_->setTotalFrames(total_frames);
    transport_->setClipBounds(total_frames, playback_.nominalFps());
}

void PreviewPane::presentPrimaryFrame(int frame_number,
                                      std::shared_ptr<const avs::FrameBuffer> frame) {
    viewport_->setPrimaryFrame(std::move(frame));
    timeline_->setCurrentFrame(frame_number);
    transport_->setCurrentFrame(frame_number);
    playback_.recordPresentedFrame(steadyNowSec());
}

void PreviewPane::presentCompareFrame(std::shared_ptr<const avs::FrameBuffer> frame) {
    viewport_->setCompareFrame(std::move(frame));
}

void PreviewPane::clearCompareFrame() { viewport_->clearCompareFrame(); }

void PreviewPane::setCachedRanges(std::vector<engine::FrameRange> ranges) {
    timeline_->setCachedRanges(std::move(ranges));
}

void PreviewPane::setTelemetryText(const QString& text) {
    transport_->setTelemetryText(text);
}

void PreviewPane::applyViewportState(const render::ViewportState& state) {
    viewport_->setViewportState(state);
    transport_->syncDisplayControls(state.compare_mode, state.colorimetry.channel_view,
                                    state.colorimetry.matrix);
}

void PreviewPane::applyTheme(AppTheme theme) {
    const auto c = ThemeManager::colors(theme);
    viewport_->applyTheme(theme);
    timeline_->applyTheme(theme);
    transport_->refreshIcons(c.text_primary);
}

void PreviewPane::focusPreview() {
    viewport_->focusPreview();
}

void PreviewPane::togglePlayback() {
    if (playback_.state() == engine::PlaybackState::Playing) {
        playback_.pause();
        playback_timer_->stop();
        transport_->setPlaying(false);
        emit playbackStateChanged(false);
    } else {
        playback_.play(timeline_->currentFrame());
        playback_timer_->start();
        transport_->setPlaying(true);
        emit playbackStateChanged(true);
    }
}

void PreviewPane::stopPlayback() {
    playback_.stop();
    playback_timer_->stop();
    transport_->setPlaying(false);
    emit playbackStateChanged(false);
    const int f = playback_.currentFrame();
    timeline_->setCurrentFrame(f);
    transport_->setCurrentFrame(f);
    emit seekRequested(f);
}

void PreviewPane::stepFrames(int delta) {
    if (playback_.state() == engine::PlaybackState::Playing) {
        togglePlayback();
    }
    jumpToFrame(timeline_->currentFrame() + delta);
}

void PreviewPane::jumpToFrame(int frame) {
    const int max_f = std::max(0, timeline_->totalFrames() - 1);
    const int clamped = std::clamp(frame, 0, max_f);
    playback_.setCurrentFrame(clamped);
    timeline_->setCurrentFrame(clamped);
    transport_->setCurrentFrame(clamped);
    emit userScrubbed(clamped);
    emit seekRequested(clamped);
}

}  // namespace avsprism::ui
