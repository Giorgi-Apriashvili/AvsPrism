#pragma once

#include "avs/FrameBuffer.h"
#include "render/D3D11VideoRenderer.h"

#include <QLabel>
#include <QPointF>
#include <QWidget>

#include <memory>

namespace avsprism::ui {

class VideoViewport final : public QWidget {
    Q_OBJECT

public:
    explicit VideoViewport(std::shared_ptr<render::D3D11Device> device, QWidget* parent = nullptr);
    ~VideoViewport() override;

    void setPrimaryFrame(std::shared_ptr<const avs::FrameBuffer> frame);
    void setCompareFrame(std::shared_ptr<const avs::FrameBuffer> frame);
    void clearCompareFrame();

    void setViewportState(const render::ViewportState& state);
    [[nodiscard]] const render::ViewportState& viewportState() const noexcept;
    [[nodiscard]] float effectiveZoom() const noexcept;
    [[nodiscard]] bool isHdrOutputActive() const noexcept;
    [[nodiscard]] render::D3D11VideoRenderer* renderer() noexcept;

    void setFitToWindow();
    void setZoomPercent(double percent);
    void showErrorBanner(const QString& message);
    void clearErrorBanner();

signals:
    void zoomChanged(double percent, bool fit_mode);
    void splitPositionChanged(float split_pos);
    void pixelHovered(int x, int y, const avsprism::avs::PixelSample& sample,
                      const avsprism::avs::PixelFormatInfo& format);
    void pixelHoverLeft();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    class NativeD3DCanvas;

    void positionOverlay();

    NativeD3DCanvas* canvas_ = nullptr;
    QLabel* error_banner_ = nullptr;
};

}  // namespace avsprism::ui
