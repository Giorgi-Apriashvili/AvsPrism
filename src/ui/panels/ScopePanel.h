#pragma once

#include "avs/FrameBuffer.h"
#include "render/D3D11Device.h"
#include "render/GpuScopes.h"

#include <QImage>
#include <QWidget>

#include <array>
#include <memory>

class QButtonGroup;
class QComboBox;
class QLabel;
class QPushButton;
class QToolButton;

namespace avsprism::ui {

class ScopePanel final : public QWidget {
    Q_OBJECT

public:
    explicit ScopePanel(std::shared_ptr<render::D3D11Device> device, QWidget* parent = nullptr);

    void updateFrame(const std::shared_ptr<const avs::FrameBuffer>& frame,
                     const render::ColorimetryOverrides& overrides = {});
    [[nodiscard]] render::AutocropRect lastAutocrop() const noexcept { return last_autocrop_; }

signals:
    void applyAutocropRequested(const avsprism::render::AutocropRect& rect);

protected:
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void recompute();
    void updatePixmap();

    std::unique_ptr<render::GpuScopes> gpu_scopes_;
    std::shared_ptr<const avs::FrameBuffer> last_frame_;
    render::ColorimetryOverrides last_overrides_;
    render::AutocropRect last_autocrop_;
    QImage last_image_;
    render::ScopeMode active_mode_ = render::ScopeMode::Histogram;

    QButtonGroup* mode_group_ = nullptr;
    std::array<QToolButton*, 4> mode_buttons_{};
    QComboBox* mod_combo_ = nullptr;
    QPushButton* autocrop_btn_ = nullptr;
    QLabel* scope_canvas_ = nullptr;
    QLabel* signal_label_ = nullptr;
    QLabel* crop_label_ = nullptr;
};

}  // namespace avsprism::ui
