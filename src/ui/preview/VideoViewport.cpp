#include "ui/preview/VideoViewport.h"

#include <QMouseEvent>
#include <QResizeEvent>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace avsprism::ui {

class VideoViewport::NativeD3DCanvas final : public QWidget {
public:
    NativeD3DCanvas(VideoViewport* owner, std::shared_ptr<render::D3D11Device> device)
        : QWidget(owner), owner_(owner), renderer_(std::move(device)) {
        setAttribute(Qt::WA_NativeWindow, true);
        setAttribute(Qt::WA_PaintOnScreen, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAttribute(Qt::WA_OpaquePaintEvent, true);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
    }

    QPaintEngine* paintEngine() const override { return nullptr; }

    void setPrimaryFrame(std::shared_ptr<const avs::FrameBuffer> frame) {
        primary_frame_ = std::move(frame);
        if (primary_frame_ && attached_) {
            (void)renderer_.uploadPrimaryFrame(*primary_frame_);
            presentNow();
        }
    }

    void setCompareFrame(std::shared_ptr<const avs::FrameBuffer> frame) {
        compare_frame_ = std::move(frame);
        if (compare_frame_ && attached_) {
            (void)renderer_.uploadCompareFrame(*compare_frame_);
            presentNow();
        }
    }

    void clearCompareFrame() {
        compare_frame_.reset();
        renderer_.clearCompareFrame();
        if (attached_) {
            presentNow();
        }
    }

    void setViewportState(const render::ViewportState& st) {
        renderer_.setViewportState(st);
        if (attached_) {
            if (primary_frame_) {
                (void)renderer_.uploadPrimaryFrame(*primary_frame_);
            }
            if (compare_frame_) {
                (void)renderer_.uploadCompareFrame(*compare_frame_);
            }
            presentNow();
        }
    }

    [[nodiscard]] const render::ViewportState& viewportState() const noexcept {
        return renderer_.viewportState();
    }

    [[nodiscard]] float effectiveZoom() const noexcept {
        const auto sz = physicalSize();
        return renderer_.effectiveZoom(sz.width(), sz.height());
    }

    [[nodiscard]] bool isHdrOutputActive() const noexcept {
        return renderer_.isHdrOutputActive();
    }

    [[nodiscard]] render::D3D11VideoRenderer* renderer() noexcept { return &renderer_; }

    void presentNow() {
        if (!attached_) {
            ensureAttached();
        }
        if (attached_) {
            (void)renderer_.renderAndPresent(/*vsync=*/false);
        }
    }

protected:
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        ensureAttached();
        presentNow();
    }

    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        ensureAttached();
        if (attached_) {
            const auto sz = physicalSize();
            (void)renderer_.resize(sz.width(), sz.height());
            presentNow();
        }
    }

    void paintEvent(QPaintEvent*) override { presentNow(); }

    void wheelEvent(QWheelEvent* event) override {
        const double delta = event->angleDelta().y();
        if (std::abs(delta) < 1.0) {
            return;
        }
        auto st = renderer_.viewportState();
        const float cur_zoom = effectiveZoom();
        const float factor = (delta > 0.0) ? 1.15f : (1.0f / 1.15f);
        st.fit_to_window = false;
        st.zoom = std::clamp(cur_zoom * factor, 0.1f, 32.0f);
        renderer_.setViewportState(st);
        presentNow();
        emit owner_->zoomChanged(static_cast<double>(st.zoom) * 100.0, false);
        event->accept();
    }

    void mousePressEvent(QMouseEvent* event) override {
        const auto& st = renderer_.viewportState();
        if (event->button() == Qt::LeftButton &&
            st.compare_mode == render::CompareMode::SplitWipe && compare_frame_ != nullptr) {
            const double split_x = static_cast<double>(st.split_pos) * width();
            if (std::abs(event->position().x() - split_x) <= 8.0) {
                dragging_split_ = true;
                setCursor(Qt::SplitHCursor);
                return;
            }
        }
        if (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton) {
            panning_ = true;
            last_drag_pos_ = event->position();
            setCursor(Qt::ClosedHandCursor);
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (dragging_split_) {
            auto st = renderer_.viewportState();
            st.split_pos = std::clamp(
                static_cast<float>(event->position().x() / std::max(1, width())), 0.0f, 1.0f);
            renderer_.setViewportState(st);
            presentNow();
            emit owner_->splitPositionChanged(st.split_pos);
            return;
        }

        if (panning_) {
            const QPointF delta = event->position() - last_drag_pos_;
            last_drag_pos_ = event->position();
            auto st = renderer_.viewportState();
            const float z = std::max(effectiveZoom(), 0.05f);
            const double dpr = devicePixelRatioF();
            if (primary_frame_ && primary_frame_->width > 0 && primary_frame_->height > 0) {
                st.pan_x +=
                    static_cast<float>((delta.x() * dpr) / (primary_frame_->width * z));
                st.pan_y +=
                    static_cast<float>((delta.y() * dpr) / (primary_frame_->height * z));
                renderer_.setViewportState(st);
                presentNow();
            }
            return;
        }

        const auto& st = renderer_.viewportState();
        if (st.compare_mode == render::CompareMode::SplitWipe && compare_frame_ != nullptr) {
            const double split_x = static_cast<double>(st.split_pos) * width();
            setCursor(std::abs(event->position().x() - split_x) <= 8.0 ? Qt::SplitHCursor
                                                                       : Qt::ArrowCursor);
        } else {
            setCursor(Qt::ArrowCursor);
        }

        if (primary_frame_) {
            const double dpr = devicePixelRatioF();
            const auto sz = physicalSize();
            const auto pt = renderer_.screenToImagePixel(
                event->position().x() * dpr, event->position().y() * dpr, sz.width(), sz.height());
            if (pt.has_value()) {
                const auto sample = primary_frame_->samplePixel(pt->first, pt->second);
                emit owner_->pixelHovered(pt->first, pt->second, sample, primary_frame_->format);
            } else {
                emit owner_->pixelHoverLeft();
            }
        }
    }

    void mouseReleaseEvent(QMouseEvent*) override {
        panning_ = false;
        dragging_split_ = false;
        setCursor(Qt::ArrowCursor);
    }

    void mouseDoubleClickEvent(QMouseEvent*) override {
        auto st = renderer_.viewportState();
        if (st.fit_to_window) {
            st.fit_to_window = false;
            st.zoom = 1.0f;
            st.pan_x = 0.0f;
            st.pan_y = 0.0f;
            renderer_.setViewportState(st);
            presentNow();
            emit owner_->zoomChanged(100.0, false);
        } else {
            st.fit_to_window = true;
            st.pan_x = 0.0f;
            st.pan_y = 0.0f;
            renderer_.setViewportState(st);
            presentNow();
            emit owner_->zoomChanged(static_cast<double>(effectiveZoom()) * 100.0, true);
        }
    }

    void leaveEvent(QEvent*) override { emit owner_->pixelHoverLeft(); }

private:
    QSize physicalSize() const noexcept {
        const double dpr = devicePixelRatioF();
        return QSize(std::max(1, static_cast<int>(std::lround(width() * dpr))),
                     std::max(1, static_cast<int>(std::lround(height() * dpr))));
    }

    void ensureAttached() {
        if (attached_) {
            return;
        }
        auto* hwnd = reinterpret_cast<HWND>(winId());
        if (hwnd == nullptr) {
            return;
        }
        const auto sz = physicalSize();
        if (renderer_.attachToHwnd(hwnd, sz.width(), sz.height()).has_value()) {
            attached_ = true;
            if (primary_frame_) {
                (void)renderer_.uploadPrimaryFrame(*primary_frame_);
            }
            if (compare_frame_) {
                (void)renderer_.uploadCompareFrame(*compare_frame_);
            }
        }
    }

    VideoViewport* owner_ = nullptr;
    render::D3D11VideoRenderer renderer_;
    std::shared_ptr<const avs::FrameBuffer> primary_frame_;
    std::shared_ptr<const avs::FrameBuffer> compare_frame_;
    bool attached_ = false;
    bool panning_ = false;
    bool dragging_split_ = false;
    QPointF last_drag_pos_;
};

VideoViewport::VideoViewport(std::shared_ptr<render::D3D11Device> device, QWidget* parent)
    : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    canvas_ = new NativeD3DCanvas(this, std::move(device));
    layout->addWidget(canvas_);

    error_banner_ = new QLabel(this);
    error_banner_->setWordWrap(true);
    error_banner_->setVisible(false);
    error_banner_->setStyleSheet(QStringLiteral(
        "background: rgba(185, 28, 28, 232); color: #FFF5F5; "
        "border: 1px solid #F87171; border-radius: 6px; padding: 8px 12px; font-weight: 500;"));
}

VideoViewport::~VideoViewport() = default;

void VideoViewport::setPrimaryFrame(std::shared_ptr<const avs::FrameBuffer> frame) {
    canvas_->setPrimaryFrame(std::move(frame));
}

void VideoViewport::setCompareFrame(std::shared_ptr<const avs::FrameBuffer> frame) {
    canvas_->setCompareFrame(std::move(frame));
}

void VideoViewport::clearCompareFrame() {
    canvas_->clearCompareFrame();
}

void VideoViewport::setViewportState(const render::ViewportState& state) {
    canvas_->setViewportState(state);
}

const render::ViewportState& VideoViewport::viewportState() const noexcept {
    return canvas_->viewportState();
}

float VideoViewport::effectiveZoom() const noexcept {
    return canvas_->effectiveZoom();
}

bool VideoViewport::isHdrOutputActive() const noexcept {
    return canvas_->isHdrOutputActive();
}

render::D3D11VideoRenderer* VideoViewport::renderer() noexcept {
    return canvas_->renderer();
}

void VideoViewport::setFitToWindow() {
    auto st = canvas_->viewportState();
    st.fit_to_window = true;
    st.pan_x = 0.0f;
    st.pan_y = 0.0f;
    canvas_->setViewportState(st);
    emit zoomChanged(static_cast<double>(effectiveZoom()) * 100.0, true);
}

void VideoViewport::setZoomPercent(double percent) {
    auto st = canvas_->viewportState();
    st.fit_to_window = false;
    st.zoom = std::clamp(static_cast<float>(percent / 100.0), 0.1f, 32.0f);
    canvas_->setViewportState(st);
    emit zoomChanged(static_cast<double>(st.zoom) * 100.0, false);
}

void VideoViewport::showErrorBanner(const QString& message) {
    error_banner_->setText(message);
    error_banner_->setVisible(true);
    error_banner_->raise();
    positionOverlay();
}

void VideoViewport::clearErrorBanner() {
    error_banner_->setVisible(false);
}

void VideoViewport::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    positionOverlay();
}

void VideoViewport::positionOverlay() {
    if (!error_banner_ || !error_banner_->isVisible()) {
        return;
    }
    const int margin = 12;
    const int w = std::max(100, width() - margin * 2);
    error_banner_->setFixedWidth(w);
    error_banner_->adjustSize();
    error_banner_->move(margin, margin);
}

}  // namespace avsprism::ui
