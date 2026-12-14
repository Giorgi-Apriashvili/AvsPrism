#pragma once

#include "engine/AudioTrimHelper.h"
#include "ui/ThemeManager.h"

#include <QWidget>

#include <vector>

namespace avsprism::ui {

class AudioWaveformStrip final : public QWidget {
    Q_OBJECT

public:
    explicit AudioWaveformStrip(AppTheme theme, QWidget* parent = nullptr);

    void setTheme(AppTheme theme);
    void setData(const engine::AudioLoopWindow& window, std::vector<engine::WaveformPeak> peaks,
                 double fps, bool has_audio);
    void setPlayheadSeconds(double sec);

signals:
    void frameClicked(int frame);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

private:
    void emitFrameAtX(double mx);

    AppTheme theme_ = AppTheme::Dark;
    engine::AudioLoopWindow window_;
    std::vector<engine::WaveformPeak> peaks_;
    double fps_ = 24.0;
    double playhead_sec_ = -1.0;
    bool has_audio_ = false;
};

}  // namespace avsprism::ui
