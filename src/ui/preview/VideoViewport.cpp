#include "ui/preview/VideoViewport.h"

#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::ui {

namespace {

std::optional<PreviewKeyAction> mapPreviewKey(const QKeyEvent* e) noexcept {
    const auto mods = e->modifiers();
    const bool ctrl = (mods & Qt::ControlModifier) != 0;
    const bool shift = (mods & Qt::ShiftModifier) != 0;
    const bool alt = (mods & Qt::AltModifier) != 0;
    if (alt) {
        return std::nullopt;
    }
    switch (e->key()) {
        case Qt::Key_Space:
            if (!ctrl && !shift) return PreviewKeyAction::TogglePlay;
            break;
        case Qt::Key_Left:
            if (ctrl) return PreviewKeyAction::StepPrev100;
            if (shift) return PreviewKeyAction::StepPrevSecond;
            return PreviewKeyAction::StepPrevFrame;
        case Qt::Key_Right:
            if (ctrl) return PreviewKeyAction::StepNext100;
            if (shift) return PreviewKeyAction::StepNextSecond;
            return PreviewKeyAction::StepNextFrame;
        case Qt::Key_Home: return PreviewKeyAction::JumpFirstFrame;
        case Qt::Key_End: return PreviewKeyAction::JumpLastFrame;
        case Qt::Key_PageUp:
            if (!ctrl) return PreviewKeyAction::StepPrev50;
            break;
        case Qt::Key_PageDown:
            if (!ctrl) return PreviewKeyAction::StepNext50;
            break;
        case Qt::Key_Plus:
        case Qt::Key_Equal:
            if (!ctrl) return PreviewKeyAction::ZoomIn;
            break;
        case Qt::Key_Minus:
            if (!ctrl) return PreviewKeyAction::ZoomOut;
            break;
        case Qt::Key_0:
            if (!ctrl) return PreviewKeyAction::Zoom100;
            break;
        case Qt::Key_F:
            if (!ctrl) return PreviewKeyAction::ZoomFit;
            break;
        case Qt::Key_Escape:
        case Qt::Key_F6:
            return PreviewKeyAction::FocusEditor;
        default: break;
    }
    return std::nullopt;
}

}  // namespace

class VideoViewport::NativeD3DCanvas final : public QWidget {
public:
    NativeD3DCanvas(VideoViewport* owner, std::shared_ptr<render::D3D11Device> device)
        : QWidget(owner), owner_(owner), renderer_(std::move(device)) {
        setAttribute(Qt::WA_NativeWindow, true);
        setAttribute(Qt::WA_PaintOnScreen, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAttribute(Qt::WA_OpaquePaintEvent, true);
        setAcceptDrops(true);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumHeight(140);
    }

    QPaintEngine* paintEngine() const override { return nullptr; }

    void setPrimaryFrame(std::shared_ptr<const avs::FrameBuffer> frame) {
        primary_frame_ = std::move(frame);
        if (primary_frame_) {
            auto st = renderer_.viewportState();
            clampPanForState(st);
            renderer_.setViewportState(st);
            if (attached_) {
                (void)renderer_.uploadPrimaryFrame(*primary_frame_);
                presentNow();
            }
        }
    }

    void clearPrimaryFrame() {
        primary_frame_.reset();
        renderer_.clearPrimaryFrame();
        if (attached_) {
            presentNow();
        }
    }

    void setCompareFrame(std::shared_ptr<const avs::FrameBuffer> frame) {
        compare_frame_ = std::move(frame);
        auto st = renderer_.viewportState();
        clampPanForState(st);
        renderer_.setViewportState(st);
        if (compare_frame_ && attached_) {
            (void)renderer_.uploadCompareFrame(*compare_frame_);
            presentNow();
        }
    }

    void clearCompareFrame() {
        compare_frame_.reset();
        renderer_.clearCompareFrame();
        auto st = renderer_.viewportState();
        clampPanForState(st);
        renderer_.setViewportState(st);
        if (attached_) {
            presentNow();
        }
    }

    void setViewportState(const render::ViewportState& st) {
        auto clamped = st;
        clamped.dpi_scale = static_cast<float>(std::max(1.0, devicePixelRatioF()));
        clampPanForState(clamped);
        renderer_.setViewportState(clamped);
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

    [[nodiscard]] bool hasCompareFrame() const noexcept { return compare_frame_ != nullptr; }

    [[nodiscard]] const render::ViewportState& viewportState() const noexcept {
        return renderer_.viewportState();
    }

    [[nodiscard]] float effectiveZoom() const noexcept {
        const auto sz = physicalSize();
        return renderer_.effectiveZoom(sz.width(), sz.height());
    }

    [[nodiscard]] std::pair<float, float> maxPanBoundsFor(
        const render::ViewportState& st) const noexcept {
        if (!primary_frame_ || primary_frame_->width <= 0 || primary_frame_->height <= 0 ||
            st.fit_to_window) {
            return {0.0f, 0.0f};
        }
        const auto sz = physicalSize();
        const float eff_w =
            (st.compare_mode == render::CompareMode::SideBySide && compare_frame_ != nullptr)
                ? (static_cast<float>(sz.width()) * 0.5f)
                : static_cast<float>(sz.width());
        const float eff_h = static_cast<float>(sz.height());
        const float z = std::clamp(st.zoom, 0.05f, 32.0f);
        const float disp_w = static_cast<float>(primary_frame_->width) * z;
        const float disp_h = static_cast<float>(primary_frame_->height) * z;
        const float mx =
            (disp_w > eff_w + 0.5f) ? std::max(0.0f, 0.5f * (1.0f - eff_w / disp_w)) : 0.0f;
        const float my =
            (disp_h > eff_h + 0.5f) ? std::max(0.0f, 0.5f * (1.0f - eff_h / disp_h)) : 0.0f;
        return {mx, my};
    }

    [[nodiscard]] bool canPan() const noexcept {
        const auto [mx, my] = maxPanBoundsFor(renderer_.viewportState());
        return mx > 1e-5f || my > 1e-5f;
    }

    void clampPanForState(render::ViewportState& st) const noexcept {
        const auto [mx, my] = maxPanBoundsFor(st);
        st.pan_x = (mx > 1e-5f) ? std::clamp(st.pan_x, -mx, mx) : 0.0f;
        st.pan_y = (my > 1e-5f) ? std::clamp(st.pan_y, -my, my) : 0.0f;
    }

    [[nodiscard]] bool isHdrOutputActive() const noexcept {
        return renderer_.isHdrOutputActive();
    }

    [[nodiscard]] render::D3D11VideoRenderer* renderer() noexcept { return &renderer_; }

    void focusNative() {
        setFocus(Qt::MouseFocusReason);
#ifdef _WIN32
        if (auto* h = reinterpret_cast<HWND>(winId())) {
            SetFocus(h);
        }
#endif
    }

    void setWheelFunction(engine::WheelFunction fn) noexcept { wheel_fn_ = fn; }

    void setCropInteractive(bool enabled) {
        crop_interactive_ = enabled;
        dragging_crop_edge_ = render::CropEdge::None;
        auto st = renderer_.viewportState();
        st.crop_overlay.enabled = enabled;
        if (!enabled) {
            st.crop_overlay.highlight_edge = render::CropEdge::None;
            setCursor(Qt::ArrowCursor);
        }
        renderer_.setViewportState(st);
        presentNow();
    }

    [[nodiscard]] bool isCropInteractive() const noexcept { return crop_interactive_; }

    void setCropOverlay(const render::CropOverlayState& overlay) {
        auto st = renderer_.viewportState();
        st.crop_overlay = overlay;
        renderer_.setViewportState(st);
        presentNow();
    }

    [[nodiscard]] render::CropOverlayState cropOverlay() const noexcept {
        return renderer_.viewportState().crop_overlay;
    }

    void zoomByFactor(double factor) {
        auto st = renderer_.viewportState();
        const float cur_zoom = effectiveZoom();
        st.fit_to_window = false;
        st.zoom = std::clamp(static_cast<float>(cur_zoom * factor), 0.1f, 32.0f);
        clampPanForState(st);
        renderer_.setViewportState(st);
        presentNow();
        emit owner_->zoomChanged(static_cast<double>(st.zoom) * 100.0, false);
    }

    void presentNow() {
        if (!attached_) {
            ensureAttached();
        }
        if (attached_) {
            auto st = renderer_.viewportState();
            const float dpr = static_cast<float>(std::max(1.0, devicePixelRatioF()));
            if (std::abs(st.dpi_scale - dpr) > 0.01f) {
                st.dpi_scale = dpr;
                renderer_.setViewportState(st);
            }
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
            auto st = renderer_.viewportState();
            clampPanForState(st);
            renderer_.setViewportState(st);
            (void)renderer_.resize(sz.width(), sz.height());
            presentNow();
        }
    }

    void paintEvent(QPaintEvent*) override { presentNow(); }

    void dragEnterEvent(QDragEnterEvent* event) override {
        if (event->mimeData() != nullptr && event->mimeData()->hasUrls()) {
            for (const QUrl& url : event->mimeData()->urls()) {
                if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile()) {
                    event->acceptProposedAction();
                    return;
                }
            }
        }
        QWidget::dragEnterEvent(event);
    }

    void dropEvent(QDropEvent* event) override {
        if (event->mimeData() != nullptr && event->mimeData()->hasUrls()) {
            QStringList paths;
            for (const QUrl& url : event->mimeData()->urls()) {
                if (url.isLocalFile()) {
                    const QString local = url.toLocalFile();
                    if (QFileInfo(local).isFile()) {
                        paths.push_back(local);
                    }
                }
            }
            if (!paths.isEmpty()) {
                event->acceptProposedAction();
                emit owner_->filesDropped(paths);
                return;
            }
        }
        QWidget::dropEvent(event);
    }

    void focusInEvent(QFocusEvent* event) override {
        QWidget::focusInEvent(event);
        owner_->updateFocusIndicator(true);
    }

    void focusOutEvent(QFocusEvent* event) override {
        QWidget::focusOutEvent(event);
        owner_->updateFocusIndicator(false);
    }

    void keyPressEvent(QKeyEvent* event) override {
        if (const auto act = mapPreviewKey(event); act.has_value()) {
            emit owner_->keyActionRequested(*act);
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void wheelEvent(QWheelEvent* event) override {
        const double delta = event->angleDelta().y();
        if (std::abs(delta) < 1.0) {
            return;
        }
        const bool ctrl = (event->modifiers() & Qt::ControlModifier) != 0;
        const bool do_zoom = (wheel_fn_ == engine::WheelFunction::Zoom) ||
                             (wheel_fn_ == engine::WheelFunction::FrameStepCtrlZoom && ctrl);
        if (do_zoom) {
            zoomByFactor(delta > 0.0 ? 1.15 : (1.0 / 1.15));
        } else {
            emit owner_->wheelStepRequested(delta > 0.0 ? 1 : -1);
        }
        event->accept();
    }

    void mousePressEvent(QMouseEvent* event) override {
        focusNative();
        const auto& st = renderer_.viewportState();
        if (crop_interactive_ && event->button() == Qt::LeftButton && primary_frame_) {
            const double dpr = devicePixelRatioF();
            const auto sz = physicalSize();
            if (const auto coord = renderer_.screenToImageCoordClamped(
                    event->position().x() * dpr, event->position().y() * dpr, sz.width(),
                    sz.height());
                coord.has_value()) {
                dragging_crop_edge_ = pickClosestCropEdge(coord->first, coord->second);
                const bool snap_even = (event->modifiers() & Qt::ShiftModifier) != 0;
                applyCropEdgeCoord(dragging_crop_edge_, coord->first, coord->second, snap_even,
                                   /*dragging=*/true);
                setCursor(cursorForCropEdge(dragging_crop_edge_));
                event->accept();
                return;
            }
        }
        if (event->button() == Qt::LeftButton) {
            emit owner_->previewClicked();
        }
        if (event->button() == Qt::LeftButton &&
            st.compare_mode == render::CompareMode::SplitWipe && compare_frame_ != nullptr) {
            const auto hit = hitTestSplitHandle(event->position());
            if (hit != SplitHit::None) {
                dragging_split_ = true;
                dragging_split_knob_ = (hit == SplitHit::Knob);
                auto next = st;
                next.split_hovered = true;
                next.split_dragging = true;
                renderer_.setViewportState(next);
                presentNow();
                setCursor(st.split_orientation == render::SplitOrientation::Horizontal
                              ? Qt::SplitVCursor
                              : Qt::SplitHCursor);
                event->accept();
                return;
            }
        }
        if ((event->button() == Qt::MiddleButton ||
             (!crop_interactive_ && event->button() == Qt::LeftButton)) &&
            canPan()) {
            panning_ = true;
            last_drag_pos_ = event->position();
            setCursor(Qt::ClosedHandCursor);
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (crop_interactive_ && dragging_crop_edge_ != render::CropEdge::None && primary_frame_) {
            const double dpr = devicePixelRatioF();
            const auto sz = physicalSize();
            if (const auto coord = renderer_.screenToImageCoordClamped(
                    event->position().x() * dpr, event->position().y() * dpr, sz.width(),
                    sz.height());
                coord.has_value()) {
                const bool snap_even = (event->modifiers() & Qt::ShiftModifier) != 0;
                applyCropEdgeCoord(dragging_crop_edge_, coord->first, coord->second, snap_even,
                                   /*dragging=*/true);
            }
            return;
        }

        if (dragging_split_) {
            auto st = renderer_.viewportState();
            const bool horiz = (st.split_orientation == render::SplitOrientation::Horizontal);
            const double primary_dim = static_cast<double>(std::max(1, horiz ? height() : width()));
            const double cross_dim = static_cast<double>(std::max(1, horiz ? width() : height()));
            double next_pos = (horiz ? event->position().y() : event->position().x()) / primary_dim;
            next_pos = std::clamp(next_pos, 0.0, 1.0);
            if ((event->modifiers() & Qt::ShiftModifier) != 0) {
                next_pos = std::clamp(std::round(next_pos * 20.0) / 20.0, 0.0, 1.0);
            }
            st.split_pos = static_cast<float>(next_pos);
            if (dragging_split_knob_) {
                const double cross =
                    (horiz ? event->position().x() : event->position().y()) / cross_dim;
                st.split_handle_pos = static_cast<float>(std::clamp(cross, 0.08, 0.92));
            }
            st.split_hovered = true;
            st.split_dragging = true;
            renderer_.setViewportState(st);
            presentNow();
            owner_->syncCompareStrip();
            emit owner_->splitPositionChanged(st.split_pos);
            return;
        }

        if (panning_) {
            if (!canPan()) {
                panning_ = false;
                setCursor(Qt::ArrowCursor);
                return;
            }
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
                clampPanForState(st);
                renderer_.setViewportState(st);
                presentNow();
            }
            return;
        }

        const auto& st = renderer_.viewportState();
        if (crop_interactive_ && primary_frame_) {
            const double dpr = devicePixelRatioF();
            const auto sz = physicalSize();
            if (const auto coord = renderer_.screenToImageCoordClamped(
                    event->position().x() * dpr, event->position().y() * dpr, sz.width(),
                    sz.height());
                coord.has_value()) {
                const auto edge = pickClosestCropEdge(coord->first, coord->second);
                setCursor(cursorForCropEdge(edge));
                if (st.crop_overlay.highlight_edge != edge) {
                    auto next = st;
                    next.crop_overlay.highlight_edge = edge;
                    renderer_.setViewportState(next);
                    presentNow();
                }
            }
        } else if (st.compare_mode == render::CompareMode::SplitWipe && compare_frame_ != nullptr) {
            const bool hit = (hitTestSplitHandle(event->position()) != SplitHit::None);
            setCursor(hit ? (st.split_orientation == render::SplitOrientation::Horizontal
                                 ? Qt::SplitVCursor
                                 : Qt::SplitHCursor)
                          : Qt::ArrowCursor);
            if (st.split_hovered != hit) {
                auto next = st;
                next.split_hovered = hit;
                renderer_.setViewportState(next);
                presentNow();
            }
        } else {
            setCursor(Qt::ArrowCursor);
            if (st.split_hovered || st.split_dragging) {
                auto next = st;
                next.split_hovered = false;
                next.split_dragging = false;
                renderer_.setViewportState(next);
                presentNow();
            }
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

    void mouseReleaseEvent(QMouseEvent* event) override {
        const bool was_split = dragging_split_;
        const bool was_crop = (dragging_crop_edge_ != render::CropEdge::None);
        panning_ = false;
        dragging_split_ = false;
        dragging_split_knob_ = false;
        dragging_crop_edge_ = render::CropEdge::None;

        if (was_split || was_crop) {
            auto st = renderer_.viewportState();
            if (was_split) {
                st.split_dragging = false;
                st.split_hovered = (event != nullptr &&
                                    hitTestSplitHandle(event->position()) != SplitHit::None);
            }
            if (was_crop) {
                st.crop_overlay.dragging = false;
            }
            renderer_.setViewportState(st);
            presentNow();
        }
        if (!crop_interactive_) {
            const auto& st = renderer_.viewportState();
            if (st.compare_mode == render::CompareMode::SplitWipe && compare_frame_ != nullptr &&
                st.split_hovered) {
                setCursor(st.split_orientation == render::SplitOrientation::Horizontal
                              ? Qt::SplitVCursor
                              : Qt::SplitHCursor);
            } else {
                setCursor(Qt::ArrowCursor);
            }
        }
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (crop_interactive_) {
            return;
        }
        auto st = renderer_.viewportState();
        if (st.compare_mode == render::CompareMode::SplitWipe && compare_frame_ != nullptr &&
            event != nullptr && hitTestSplitHandle(event->position()) != SplitHit::None) {
            owner_->resetSplitWipeCenter();
            event->accept();
            return;
        }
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

    void leaveEvent(QEvent*) override {
        emit owner_->pixelHoverLeft();
        auto st = renderer_.viewportState();
        bool changed = false;
        if (crop_interactive_ && dragging_crop_edge_ == render::CropEdge::None &&
            st.crop_overlay.highlight_edge != render::CropEdge::None) {
            st.crop_overlay.highlight_edge = render::CropEdge::None;
            changed = true;
        }
        if (!dragging_split_ && st.split_hovered) {
            st.split_hovered = false;
            changed = true;
        }
        if (changed) {
            renderer_.setViewportState(st);
            presentNow();
        }
    }

    void contextMenuEvent(QContextMenuEvent* event) override {
        focusNative();
        emit owner_->contextMenuRequested(event->globalPos());
        event->accept();
    }

private:
    enum class SplitHit : std::uint8_t {
        None = 0,
        Line,
        Knob,
    };

    [[nodiscard]] SplitHit hitTestSplitHandle(const QPointF& pos) const noexcept {
        const auto& st = renderer_.viewportState();
        if (st.compare_mode != render::CompareMode::SplitWipe || compare_frame_ == nullptr) {
            return SplitHit::None;
        }
        const bool horiz = (st.split_orientation == render::SplitOrientation::Horizontal);
        const double w = static_cast<double>(std::max(1, width()));
        const double h = static_cast<double>(std::max(1, height()));
        const double cx = horiz ? (static_cast<double>(st.split_handle_pos) * w)
                                : (static_cast<double>(st.split_pos) * w);
        const double cy = horiz ? (static_cast<double>(st.split_pos) * h)
                                : (static_cast<double>(st.split_handle_pos) * h);
        const double dx = pos.x() - cx;
        const double dy = pos.y() - cy;
        if (std::hypot(dx, dy) <= 18.0) {
            return SplitHit::Knob;
        }
        const double line_dist = horiz ? std::abs(dy) : std::abs(dx);
        if (line_dist <= 8.0) {
            return SplitHit::Line;
        }
        return SplitHit::None;
    }

    static Qt::CursorShape cursorForCropEdge(render::CropEdge edge) noexcept {
        switch (edge) {
            case render::CropEdge::Left:
            case render::CropEdge::Right: return Qt::SizeHorCursor;
            case render::CropEdge::Top:
            case render::CropEdge::Bottom: return Qt::SizeVerCursor;
            case render::CropEdge::TopLeft:
            case render::CropEdge::BottomRight: return Qt::SizeFDiagCursor;
            case render::CropEdge::TopRight:
            case render::CropEdge::BottomLeft: return Qt::SizeBDiagCursor;
            case render::CropEdge::None: break;
        }
        return Qt::ArrowCursor;
    }

    [[nodiscard]] render::CropEdge pickClosestCropEdge(double img_x, double img_y) const noexcept {
        if (!primary_frame_ || primary_frame_->width <= 0 || primary_frame_->height <= 0) {
            return render::CropEdge::None;
        }
        const auto& ov = renderer_.viewportState().crop_overlay;
        const double w = static_cast<double>(primary_frame_->width);
        const double h = static_cast<double>(primary_frame_->height);
        const double cl = static_cast<double>(ov.left);
        const double ct = static_cast<double>(ov.top);
        const double cr_x = w - static_cast<double>(ov.right);
        const double cb_y = h - static_cast<double>(ov.bottom);

        // Prioritize corner handles when pointer is close to an active crop rectangle corner
        const double corner_thresh =
            std::max(8.0, 16.0 / std::max<double>(effectiveZoom(), 0.25));
        struct Corner {
            render::CropEdge edge;
            double dist;
        };
        const Corner corners[4] = {
            {render::CropEdge::TopLeft, std::hypot(img_x - cl, img_y - ct)},
            {render::CropEdge::TopRight, std::hypot(img_x - cr_x, img_y - ct)},
            {render::CropEdge::BottomLeft, std::hypot(img_x - cl, img_y - cb_y)},
            {render::CropEdge::BottomRight, std::hypot(img_x - cr_x, img_y - cb_y)},
        };
        render::CropEdge best_corner = render::CropEdge::None;
        double best_corner_d = corner_thresh;
        for (const auto& c : corners) {
            if (c.dist <= best_corner_d) {
                best_corner = c.edge;
                best_corner_d = c.dist;
            }
        }
        if (best_corner != render::CropEdge::None) {
            return best_corner;
        }

        const double dl = std::abs(img_x - cl);
        const double dt = std::abs(img_y - ct);
        const double dr = std::abs(img_x - cr_x);
        const double db = std::abs(img_y - cb_y);

        render::CropEdge best = render::CropEdge::Top;
        double best_d = dt;
        if (db < best_d) {
            best = render::CropEdge::Bottom;
            best_d = db;
        }
        if (dl < best_d) {
            best = render::CropEdge::Left;
            best_d = dl;
        }
        if (dr < best_d) {
            best = render::CropEdge::Right;
        }
        return best;
    }

    void applyCropEdgeCoord(render::CropEdge edge, double img_x, double img_y, bool snap_even,
                            bool dragging = false) {
        if (!primary_frame_ || primary_frame_->width <= 0 || primary_frame_->height <= 0) {
            return;
        }
        auto st = renderer_.viewportState();
        const int w = primary_frame_->width;
        const int h = primary_frame_->height;
        auto snap = [snap_even](int v, int max_v) {
            int c = std::clamp(v, 0, std::max(0, max_v));
            if (snap_even) {
                c = std::clamp(((c + 1) / 2) * 2, 0, std::max(0, max_v));
            }
            return c;
        };

        auto applyLeft = [&]() {
            st.crop_overlay.left =
                snap(static_cast<int>(std::lround(img_x)), w - 1 - st.crop_overlay.right);
        };
        auto applyTop = [&]() {
            st.crop_overlay.top =
                snap(static_cast<int>(std::lround(img_y)), h - 1 - st.crop_overlay.bottom);
        };
        auto applyRight = [&]() {
            st.crop_overlay.right =
                snap(static_cast<int>(std::lround(static_cast<double>(w) - img_x)),
                     w - 1 - st.crop_overlay.left);
        };
        auto applyBottom = [&]() {
            st.crop_overlay.bottom =
                snap(static_cast<int>(std::lround(static_cast<double>(h) - img_y)),
                     h - 1 - st.crop_overlay.top);
        };

        switch (edge) {
            case render::CropEdge::Left: applyLeft(); break;
            case render::CropEdge::Top: applyTop(); break;
            case render::CropEdge::Right: applyRight(); break;
            case render::CropEdge::Bottom: applyBottom(); break;
            case render::CropEdge::TopLeft:
                applyLeft();
                applyTop();
                break;
            case render::CropEdge::TopRight:
                applyRight();
                applyTop();
                break;
            case render::CropEdge::BottomLeft:
                applyLeft();
                applyBottom();
                break;
            case render::CropEdge::BottomRight:
                applyRight();
                applyBottom();
                break;
            case render::CropEdge::None:
                return;
        }
        st.crop_overlay.enabled = true;
        st.crop_overlay.highlight_edge = edge;
        st.crop_overlay.dragging = dragging;
        renderer_.setViewportState(st);
        presentNow();
        emit owner_->cropMarginsChanged(st.crop_overlay.left, st.crop_overlay.top,
                                        st.crop_overlay.right, st.crop_overlay.bottom);
    }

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
    bool dragging_split_knob_ = false;
    bool crop_interactive_ = false;
    render::CropEdge dragging_crop_edge_ = render::CropEdge::None;
    engine::WheelFunction wheel_fn_ = engine::WheelFunction::Zoom;
    QPointF last_drag_pos_;
};

VideoViewport::VideoViewport(std::shared_ptr<render::D3D11Device> device, QWidget* parent)
    : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // Subtle 2px top focus indicator bar (glows cyan when Video Preview owns keyboard focus)
    focus_bar_ = new QWidget(this);
    focus_bar_->setFixedHeight(2);
    layout->addWidget(focus_bar_);

    // Sleek Compare HUD Strip above the D3D11 HWND (auto-shown when comparing A vs B)
    compare_strip_ = new QFrame(this);
    compare_strip_->setObjectName(QStringLiteral("CompareStrip"));
    compare_strip_->setFixedHeight(28);
    auto* cmp_lay = new QHBoxLayout(compare_strip_);
    cmp_lay->setContentsMargins(10, 2, 8, 2);
    cmp_lay->setSpacing(6);

    cmp_side_a_ = new QLabel(compare_strip_);
    cmp_side_a_->setFont(ThemeManager::makeMonoFont(8.5));
    cmp_swap_btn_ = new QToolButton(compare_strip_);
    cmp_swap_btn_->setProperty("compact", true);
    cmp_swap_btn_->setText(QStringLiteral("\u21C4 Swap"));
    cmp_swap_btn_->setToolTip(QStringLiteral("Swap Compare A and B sides"));
    cmp_side_b_ = new QLabel(compare_strip_);
    cmp_side_b_->setFont(ThemeManager::makeMonoFont(8.5));

    cmp_orient_btn_ = new QToolButton(compare_strip_);
    cmp_orient_btn_->setProperty("compact", true);
    cmp_orient_btn_->setToolTip(QStringLiteral("Toggle Vertical vs Horizontal Split-Wipe"));

    cmp_pos_btn_ = new QToolButton(compare_strip_);
    cmp_pos_btn_->setProperty("compact", true);
    cmp_pos_btn_->setFont(ThemeManager::makeMonoFont(8.5));
    cmp_pos_btn_->setToolTip(QStringLiteral("Split position (click or double-click handle to center at 50%)"));

    cmp_gain_btn_ = new QToolButton(compare_strip_);
    cmp_gain_btn_->setProperty("compact", true);
    cmp_gain_btn_->setFont(ThemeManager::makeMonoFont(8.5));
    cmp_gain_btn_->setToolTip(QStringLiteral("Cycle Difference Heatmap gain (4x / 8x / 16x / 32x)"));

    cmp_clear_btn_ = new QToolButton(compare_strip_);
    cmp_clear_btn_->setProperty("compact", true);
    cmp_clear_btn_->setText(QStringLiteral("Clear"));
    cmp_clear_btn_->setToolTip(QStringLiteral("Clear Compare B and return to Single view"));

    cmp_lay->addWidget(cmp_side_a_);
    cmp_lay->addWidget(cmp_swap_btn_);
    cmp_lay->addWidget(cmp_side_b_);
    cmp_lay->addStretch(1);
    cmp_lay->addWidget(cmp_orient_btn_);
    cmp_lay->addWidget(cmp_pos_btn_);
    cmp_lay->addWidget(cmp_gain_btn_);
    cmp_lay->addWidget(cmp_clear_btn_);
    compare_strip_->hide();
    layout->addWidget(compare_strip_);

    connect(cmp_swap_btn_, &QToolButton::clicked, this, &VideoViewport::toggleSplitSwap);
    connect(cmp_orient_btn_, &QToolButton::clicked, this, &VideoViewport::toggleSplitOrientation);
    connect(cmp_pos_btn_, &QToolButton::clicked, this, &VideoViewport::resetSplitWipeCenter);
    connect(cmp_gain_btn_, &QToolButton::clicked, this, [this]() {
        const float cur = canvas_->viewportState().diff_gain;
        float next = 8.0f;
        if (cur < 6.0f) next = 8.0f;
        else if (cur < 12.0f) next = 16.0f;
        else if (cur < 24.0f) next = 32.0f;
        else next = 4.0f;
        setDiffGain(next);
    });
    connect(cmp_clear_btn_, &QToolButton::clicked, this, &VideoViewport::clearCompareRequested);

    // Dedicated layout-managed error strip above the D3D11 HWND so DXGI never clips it
    error_strip_ = new QFrame(this);
    error_strip_->setObjectName(QStringLiteral("ErrorStrip"));
    auto* err_lay = new QHBoxLayout(error_strip_);
    err_lay->setContentsMargins(12, 6, 8, 6);
    err_lay->setSpacing(8);

    error_label_ = new QLabel(error_strip_);
    error_label_->setWordWrap(true);
    error_label_->setStyleSheet(QStringLiteral("color: #FFF5F5; font-weight: 500;"));
    err_lay->addWidget(error_label_, 1);

    error_jump_btn_ = new QToolButton(error_strip_);
    error_jump_btn_->setProperty("compact", true);
    error_jump_btn_->setText(QStringLiteral("Go to Error"));
    error_jump_btn_->setStyleSheet(QStringLiteral(
        "background: rgba(255,255,255,0.16); color: #FFFFFF; border: 1px solid rgba(255,255,255,0.3);"));
    connect(error_jump_btn_, &QToolButton::clicked, this, &VideoViewport::errorBannerClicked);
    err_lay->addWidget(error_jump_btn_);

    error_strip_->hide();
    layout->addWidget(error_strip_);

    canvas_ = new NativeD3DCanvas(this, std::move(device));
    layout->addWidget(canvas_, 1);

    applyTheme(AppTheme::Dark);
}

VideoViewport::~VideoViewport() = default;

void VideoViewport::setPrimaryFrame(std::shared_ptr<const avs::FrameBuffer> frame) {
    canvas_->setPrimaryFrame(std::move(frame));
}

void VideoViewport::clearPrimaryFrame() {
    canvas_->clearPrimaryFrame();
}

void VideoViewport::setCompareFrame(std::shared_ptr<const avs::FrameBuffer> frame) {
    canvas_->setCompareFrame(std::move(frame));
    syncCompareStrip();
}

void VideoViewport::clearCompareFrame() {
    canvas_->clearCompareFrame();
    auto st = canvas_->viewportState();
    st.split_hovered = false;
    st.split_dragging = false;
    st.split_swap = false;
    canvas_->setViewportState(st);
    syncCompareStrip();
}

bool VideoViewport::hasCompareFrame() const noexcept {
    return canvas_->hasCompareFrame();
}

void VideoViewport::setCompareLabels(const QString& primary_label, const QString& compare_label) {
    primary_label_ = primary_label.isEmpty() ? QStringLiteral("Tab A") : primary_label;
    compare_label_ = compare_label.isEmpty() ? QStringLiteral("Compare B") : compare_label;
    syncCompareStrip();
}

void VideoViewport::resetSplitWipeCenter() {
    auto st = canvas_->viewportState();
    st.split_pos = 0.5f;
    st.split_handle_pos = 0.5f;
    canvas_->setViewportState(st);
    syncCompareStrip();
    emit splitPositionChanged(st.split_pos);
}

void VideoViewport::toggleSplitOrientation() {
    auto st = canvas_->viewportState();
    st.split_orientation = (st.split_orientation == render::SplitOrientation::Vertical)
                               ? render::SplitOrientation::Horizontal
                               : render::SplitOrientation::Vertical;
    st.split_handle_pos = 0.5f;
    canvas_->setViewportState(st);
    syncCompareStrip();
}

void VideoViewport::toggleSplitSwap() {
    auto st = canvas_->viewportState();
    st.split_swap = !st.split_swap;
    canvas_->setViewportState(st);
    syncCompareStrip();
}

void VideoViewport::setDiffGain(float gain) {
    auto st = canvas_->viewportState();
    st.diff_gain = std::clamp(gain, 1.0f, 64.0f);
    canvas_->setViewportState(st);
    syncCompareStrip();
}

void VideoViewport::setViewportState(const render::ViewportState& state) {
    canvas_->setViewportState(state);
    syncCompareStrip();
}
const render::ViewportState& VideoViewport::viewportState() const noexcept {
    return canvas_->viewportState();
}
float VideoViewport::effectiveZoom() const noexcept { return canvas_->effectiveZoom(); }
bool VideoViewport::canPan() const noexcept { return canvas_->canPan(); }
bool VideoViewport::isHdrOutputActive() const noexcept { return canvas_->isHdrOutputActive(); }
render::D3D11VideoRenderer* VideoViewport::renderer() noexcept { return canvas_->renderer(); }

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

void VideoViewport::zoomByFactor(double factor) {
    canvas_->zoomByFactor(factor);
}

void VideoViewport::setCropInteractive(bool enabled) {
    canvas_->setCropInteractive(enabled);
}

bool VideoViewport::isCropInteractive() const noexcept {
    return canvas_->isCropInteractive();
}

void VideoViewport::setCropOverlay(const render::CropOverlayState& overlay) {
    canvas_->setCropOverlay(overlay);
}

render::CropOverlayState VideoViewport::cropOverlay() const noexcept {
    return canvas_->cropOverlay();
}

QWidget* VideoViewport::canvasWidget() noexcept {
    return canvas_;
}

void VideoViewport::showErrorBanner(const QString& message, bool show_jump_button,
                                    const QString& button_text) {
    error_label_->setText(message);
    if (error_jump_btn_ != nullptr) {
        error_jump_btn_->setText(button_text);
        error_jump_btn_->setVisible(show_jump_button);
    }
    error_strip_->show();
}

void VideoViewport::clearErrorBanner() {
    error_strip_->hide();
}

void VideoViewport::focusPreview() {
    canvas_->focusNative();
}

bool VideoViewport::hasPreviewFocus() const noexcept {
    return focused_;
}

void VideoViewport::setWheelFunction(engine::WheelFunction fn) noexcept {
    canvas_->setWheelFunction(fn);
}

void VideoViewport::applyTheme(AppTheme theme) {
    theme_ = theme;
    updateFocusIndicator(focused_);
    styleCompareStrip();
}

void VideoViewport::styleCompareStrip() {
    if (compare_strip_ == nullptr) {
        return;
    }
    const auto c = ThemeManager::colors(theme_);
    compare_strip_->setStyleSheet(
        QStringLiteral("#CompareStrip { background: %1; border-bottom: 1px solid %2; }")
            .arg(c.panel_bg.name(), c.border.name()));
    cmp_side_a_->setStyleSheet(
        QStringLiteral("color: %1; font-weight: 600; background: transparent;")
            .arg(c.accent.name()));
    cmp_side_b_->setStyleSheet(
        QStringLiteral("color: %1; font-weight: 600; background: transparent;")
            .arg(c.text_primary.name()));
}

void VideoViewport::syncCompareStrip() {
    if (compare_strip_ == nullptr) {
        return;
    }
    const auto& st = canvas_->viewportState();
    const bool active =
        canvas_->hasCompareFrame() && st.compare_mode != render::CompareMode::Single;
    compare_strip_->setVisible(active);
    if (!active) {
        return;
    }

    const bool is_wipe = (st.compare_mode == render::CompareMode::SplitWipe);
    const bool is_sbs = (st.compare_mode == render::CompareMode::SideBySide);
    const bool is_diff = (st.compare_mode == render::CompareMode::DiffHeatmap);
    const bool horiz = (is_wipe && st.split_orientation == render::SplitOrientation::Horizontal);

    const QString first_side = horiz ? QStringLiteral("Top") : QStringLiteral("Left");
    const QString second_side = horiz ? QStringLiteral("Bottom") : QStringLiteral("Right");
    const QString first_tag = st.split_swap
                                  ? QStringLiteral("%1 (B): %2").arg(first_side, compare_label_)
                                  : QStringLiteral("%1 (A): %2").arg(first_side, primary_label_);
    const QString second_tag = st.split_swap
                                   ? QStringLiteral("%1 (A): %2").arg(second_side, primary_label_)
                                   : QStringLiteral("%1 (B): %2").arg(second_side, compare_label_);

    if (is_diff) {
        cmp_side_a_->setText(
            QStringLiteral("Diff Heatmap  |A \u2212 B|  \u2022  A: %1").arg(primary_label_));
        cmp_side_b_->setText(QStringLiteral("\u2022  B: %1").arg(compare_label_));
    } else {
        cmp_side_a_->setText(first_tag);
        cmp_side_b_->setText(second_tag);
    }

    cmp_swap_btn_->setVisible(is_wipe || is_sbs);
    cmp_orient_btn_->setVisible(is_wipe);
    cmp_pos_btn_->setVisible(is_wipe);
    cmp_gain_btn_->setVisible(is_diff);

    if (is_wipe) {
        cmp_orient_btn_->setText(horiz ? QStringLiteral("\u2014 Horizontal")
                                       : QStringLiteral("| Vertical"));
        cmp_pos_btn_->setText(
            QStringLiteral("%1%").arg(static_cast<int>(std::lround(st.split_pos * 100.0f))));
    }
    if (is_diff) {
        cmp_gain_btn_->setText(
            QStringLiteral("Gain %1\u00D7").arg(static_cast<int>(std::lround(st.diff_gain))));
    }
}

void VideoViewport::updateFocusIndicator(bool focused) {
    focused_ = focused;
    const auto c = ThemeManager::colors(theme_);
    focus_bar_->setStyleSheet(QStringLiteral("background: %1;")
                                  .arg(focused ? c.accent.name() : QStringLiteral("transparent")));
    emit focusChanged(focused);
}

}  // namespace avsprism::ui
