#pragma once

#include "render/Colorimetry.h"

#include <QComboBox>
#include <QLabel>
#include <QSlider>
#include <QSpinBox>
#include <QToolButton>
#include <QWidget>

namespace avsprism::ui {

class TransportBar final : public QWidget {
    Q_OBJECT

public:
    explicit TransportBar(QWidget* parent = nullptr);

    void setPlaying(bool playing);
    void setClipBounds(int total_frames, double fps);
    void setCurrentFrame(int frame);
    void setZoomLabel(double percent, bool fit_mode);
    void syncDisplayControls(render::CompareMode compare, render::ChannelView channel,
                             render::ColorMatrix matrix);
    [[nodiscard]] QString currentTimecode() const { return lbl_timecode_->text(); }
    void setTelemetryText(const QString& text);
    void refreshIcons(const QColor& icon_color);

signals:
    void playPauseToggled();
    void stopClicked();
    void stepRequested(int delta);
    void frameJumpRequested(int frame);
    void zoomFitRequested();
    void zoomPercentRequested(double percent);
    void compareModeChanged(avsprism::render::CompareMode mode);
    void channelViewChanged(avsprism::render::ChannelView view);
    void colorMatrixChanged(avsprism::render::ColorMatrix matrix);
    void muteToggled(bool muted);
    void volumeChanged(float linear_gain);

private:
    QString formatTimecode(int frame) const;

    QToolButton* btn_play_ = nullptr;
    QToolButton* btn_stop_ = nullptr;
    QToolButton* btn_prev_ = nullptr;
    QToolButton* btn_next_ = nullptr;
    QToolButton* btn_mute_ = nullptr;
    QSlider* slider_volume_ = nullptr;
    QSpinBox* spin_frame_ = nullptr;
    QLabel* lbl_total_ = nullptr;
    QLabel* lbl_timecode_ = nullptr;
    QComboBox* combo_zoom_ = nullptr;
    QComboBox* combo_compare_ = nullptr;
    QComboBox* combo_channel_ = nullptr;
    QComboBox* combo_matrix_ = nullptr;
    QLabel* lbl_telemetry_ = nullptr;

    bool playing_ = false;
    double fps_ = 24.0;
    QColor icon_color_{0xEC, 0xF0, 0xF8};
};

}  // namespace avsprism::ui
