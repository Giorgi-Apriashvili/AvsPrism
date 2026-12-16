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
    SelectTab1,
    SelectTab2,
    SelectTab3,
    SelectTab4,
    SelectTab5,
    SelectTab6,
    SelectTab7,
    SelectTab8,
    SelectTab9,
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
    [[nodiscard]] bool hasCompareFrame() const noexcept;
    void setCompareLabels(const QString& primary_label, const QString& compare_label);
    void resetSplitWipeCenter();
    void toggleSplitOrientation();
    void toggleSplitSwap();
    void setDiffGain(float gain);

    [[nodiscard]] bool isCompareStripVisible() const noexcept {
        return compare_strip_ != nullptr && compare_strip_->isVisible();
    }
    [[nodiscard]] QToolButton* compareSwapButton() noexcept { return cmp_swap_btn_; }
    [[nodiscard]] QToolButton* compareOrientationButton() noexcept { return cmp_orient_btn_; }
    [[nodiscard]] QToolButton* compareSplitPosButton() noexcept { return cmp_pos_btn_; }
    [[nodiscard]] QToolButton* compareGainButton() noexcept { return cmp_gain_btn_; }
    [[nodiscard]] QToolButton* compareClearButton() noexcept { return cmp_clear_btn_; }
    [[nodiscard]] QLabel* compareSideALabel() noexcept { return cmp_side_a_; }
    [[nodiscard]] QLabel* compareSideBLabel() noexcept { return cmp_side_b_; }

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
    void setKeybindings(const engine::KeybindingMap* keybindings) noexcept;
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
    void clearCompareRequested();
    void filesDropped(const QStringList& paths);

private:
    class NativeD3DCanvas;

    void updateFocusIndicator(bool focused);
    void syncCompareStrip();
    void styleCompareStrip();

    QWidget* focus_bar_ = nullptr;
    QFrame* compare_strip_ = nullptr;
    QLabel* cmp_side_a_ = nullptr;
    QLabel* cmp_side_b_ = nullptr;
    QToolButton* cmp_swap_btn_ = nullptr;
    QToolButton* cmp_orient_btn_ = nullptr;
    QToolButton* cmp_pos_btn_ = nullptr;
    QToolButton* cmp_gain_btn_ = nullptr;
    QToolButton* cmp_clear_btn_ = nullptr;
    QString primary_label_ = QStringLiteral("Tab A");
    QString compare_label_ = QStringLiteral("Compare B");
    QFrame* error_strip_ = nullptr;
    QLabel* error_label_ = nullptr;
    QToolButton* error_jump_btn_ = nullptr;
    NativeD3DCanvas* canvas_ = nullptr;
    AppTheme theme_ = AppTheme::Dark;
    bool focused_ = false;
};

}  // namespace avsprism::ui
