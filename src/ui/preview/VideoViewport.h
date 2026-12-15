#pragma once

#include "avs/FrameBuffer.h"
#include "engine/AppSettings.h"
#include "render/D3D11VideoRenderer.h"
#include "ui/ThemeManager.h"

#include <QFrame>
#include <QLabel>
#include <QPointF>
#include <QStringList>
#include <QToolButton>
#include <QWidget>

#include <cstdint>
#include <memory>

namespace avsprism::ui {

enum class PreviewKeyAction : std::uint8_t {
    TogglePlay = 0,
    StepPrevFrame,
    StepNextFrame,
    StepPrevSecond,
    StepNextSecond,
    StepPrev100,
    StepNext100,
    StepPrev50,
    StepNext50,
    JumpFirstFrame,
    JumpLastFrame,
    ZoomIn,
    ZoomOut,
    Zoom100,
    ZoomFit,
    FocusEditor,
};

class VideoViewport final : public QWidget {
    Q_OBJECT

public:
    explicit VideoViewport(std::shared_ptr<render::D3D11Device> device, QWidget* parent = nullptr);
    ~VideoViewport() override;

    void setPrimaryFrame(std::shared_ptr<const avs::FrameBuffer> frame);
    void clearPrimaryFrame();
    void setCompareFrame(std::shared_ptr<const avs::FrameBuffer> frame);
    void clearCompareFrame();

    void setViewportState(const render::ViewportState& state);
    [[nodiscard]] const render::ViewportState& viewportState() const noexcept;
    [[nodiscard]] float effectiveZoom() const noexcept;
    [[nodiscard]] bool canPan() const noexcept;
    [[nodiscard]] bool isHdrOutputActive() const noexcept;
    [[nodiscard]] render::D3D11VideoRenderer* renderer() noexcept;

    void setFitToWindow();
    void setZoomPercent(double percent);
    void zoomByFactor(double factor);
    void setCropInteractive(bool enabled);
    [[nodiscard]] bool isCropInteractive() const noexcept;
    void setCropOverlay(const render::CropOverlayState& overlay);
    [[nodiscard]] render::CropOverlayState cropOverlay() const noexcept;
    [[nodiscard]] QWidget* canvasWidget() noexcept;
    void showErrorBanner(const QString& message, bool show_jump_button = true,
                         const QString& button_text = QStringLiteral("Go to Error"));
    void clearErrorBanner();
    [[nodiscard]] bool isErrorBannerVisible() const noexcept {
        return error_strip_ != nullptr && error_strip_->isVisible();
    }
    [[nodiscard]] bool isErrorJumpButtonVisible() const noexcept {
        return error_jump_btn_ != nullptr && error_jump_btn_->isVisible();
    }
    [[nodiscard]] QString errorBannerButtonText() const {
        return error_jump_btn_ != nullptr ? error_jump_btn_->text() : QString();
    }

    void focusPreview();
    [[nodiscard]] bool hasPreviewFocus() const noexcept;
    void setWheelFunction(engine::WheelFunction fn) noexcept;
    void applyTheme(AppTheme theme);

signals:
    void zoomChanged(double percent, bool fit_mode);
    void wheelStepRequested(int delta);
    void splitPositionChanged(float split_pos);
    void pixelHovered(int x, int y, const avsprism::avs::PixelSample& sample,
                      const avsprism::avs::PixelFormatInfo& format);
    void pixelHoverLeft();
    void keyActionRequested(avsprism::ui::PreviewKeyAction action);
    void focusChanged(bool focused);
    void previewClicked();
    void errorBannerClicked();
    void contextMenuRequested(const QPoint& global_pos);
    void cropMarginsChanged(int left, int top, int right, int bottom);
    void filesDropped(const QStringList& paths);

private:
    class NativeD3DCanvas;

    void updateFocusIndicator(bool focused);

    QWidget* focus_bar_ = nullptr;
    QFrame* error_strip_ = nullptr;
    QLabel* error_label_ = nullptr;
    QToolButton* error_jump_btn_ = nullptr;
    NativeD3DCanvas* canvas_ = nullptr;
    AppTheme theme_ = AppTheme::Dark;
    bool focused_ = false;
};

}  // namespace avsprism::ui
