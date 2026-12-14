#pragma once

#include "avs/AvsClip.h"
#include "engine/AudioTrimHelper.h"
#include "ui/ThemeManager.h"

#include <QDialog>

#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QPushButton;
class QSpinBox;

namespace avsprism::ui {

class AudioWaveformStrip;

class AudioTrimDialog final : public QDialog {
    Q_OBJECT

public:
    explicit AudioTrimDialog(AppTheme theme, QWidget* parent = nullptr);
    ~AudioTrimDialog() override = default;

    void setClipContext(const std::optional<avs::ClipInfo>& clip_info, int current_frame);
    void setCurrentFrame(int frame);
    void setWaveformData(const engine::AudioLoopWindow& window,
                         std::vector<engine::WaveformPeak> peaks);
    void setPlayheadSeconds(double seconds);
    void setLoopPlaying(bool playing);
    void setAudioStatusNote(const QString& text, bool is_warning = false);

    [[nodiscard]] engine::AudioLoopMode loopMode() const noexcept;
    void setLoopMode(engine::AudioLoopMode mode);
    [[nodiscard]] double loopDurationSeconds() const noexcept;
    void setLoopDurationSeconds(double seconds);
    [[nodiscard]] int loopPauseMs() const noexcept;
    [[nodiscard]] engine::AudioLoopWindow currentLoopWindow() const noexcept;

    [[nodiscard]] int trimStartFrame() const noexcept;
    [[nodiscard]] int trimEndFrame() const noexcept;
    void setTrimRange(int start_frame, int end_frame);
    [[nodiscard]] engine::AudioTrimFormat trimFormat() const noexcept;
    void setTrimFormat(engine::AudioTrimFormat fmt);
    [[nodiscard]] engine::CropInsertMode insertMode() const noexcept;
    void setInsertMode(engine::CropInsertMode mode);
    [[nodiscard]] QString formattedTrimCommand() const;
    [[nodiscard]] bool isLoopPlaying() const noexcept { return loop_playing_; }

    void applyTheme(AppTheme theme);

    // Public accessors for UI testing
    [[nodiscard]] QPushButton* playLoopButton() noexcept { return play_btn_; }
    [[nodiscard]] QPushButton* setInButton() noexcept { return set_in_btn_; }
    [[nodiscard]] QPushButton* setOutButton() noexcept { return set_out_btn_; }
    [[nodiscard]] QPushButton* addRangeButton() noexcept { return add_range_btn_; }
    [[nodiscard]] QPushButton* applyButton() noexcept { return apply_btn_; }
    [[nodiscard]] QSpinBox* startSpin() noexcept { return start_spin_; }
    [[nodiscard]] QSpinBox* endSpin() noexcept { return end_spin_; }
    [[nodiscard]] QLabel* readoutLabel() noexcept { return readout_label_; }
    [[nodiscard]] QLabel* statusNoteLabel() noexcept { return status_note_; }
    [[nodiscard]] QComboBox* loopModeCombo() noexcept { return mode_combo_; }

signals:
    void loopToggleRequested(bool start_playing);
    void loopWindowChanged(const avsprism::engine::AudioLoopWindow& window, int pause_ms);
    void seekFrameRequested(int frame);
    void addTrimRangeRequested(int start_frame, int end_frame);
    void applyTrimRequested(const QString& trim_command, avsprism::engine::CropInsertMode mode);
    void dialogClosed();

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void reject() override;

private:
    void emitWindowUpdate();
    void updateReadout();
    void refreshDynamicStyles();

    AppTheme theme_ = AppTheme::Dark;
    bool chrome_applied_ = false;
    bool loop_playing_ = false;

    std::optional<avs::ClipInfo> clip_info_;
    int current_frame_ = 0;

    AudioWaveformStrip* waveform_ = nullptr;
    QFrame* loop_card_ = nullptr;
    QComboBox* mode_combo_ = nullptr;
    QDoubleSpinBox* dur_spin_ = nullptr;
    QSpinBox* pause_spin_ = nullptr;
    QPushButton* play_btn_ = nullptr;
    QLabel* cur_frame_lbl_ = nullptr;
    QLabel* status_note_ = nullptr;

    QFrame* trim_card_ = nullptr;
    QSpinBox* start_spin_ = nullptr;
    QSpinBox* end_spin_ = nullptr;
    QPushButton* set_in_btn_ = nullptr;
    QPushButton* set_out_btn_ = nullptr;
    QComboBox* fmt_combo_ = nullptr;
    QFrame* readout_card_ = nullptr;
    QLabel* readout_label_ = nullptr;

    QComboBox* insert_combo_ = nullptr;
    QPushButton* add_range_btn_ = nullptr;
    QPushButton* apply_btn_ = nullptr;
    QPushButton* close_btn_ = nullptr;
};

}  // namespace avsprism::ui
