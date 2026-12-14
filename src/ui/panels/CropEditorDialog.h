#pragma once

#include "avs/AvsPixelFormat.h"
#include "engine/CropAnalyzer.h"
#include "ui/ThemeManager.h"

#include <QDialog>

class QComboBox;
class QFrame;
class QLabel;
class QPushButton;
class QSpinBox;

namespace avsprism::ui {

class CropEditorDialog final : public QDialog {
    Q_OBJECT

public:
    explicit CropEditorDialog(AppTheme theme, QWidget* parent = nullptr);
    ~CropEditorDialog() override = default;

    void setClipContext(int frame_width, int frame_height, int total_frames,
                        const avs::PixelFormatInfo& format);
    void setMargins(const engine::CropMargins& margins, bool emit_signal = false);
    [[nodiscard]] engine::CropMargins margins() const noexcept;

    void setModAlign(int mod);
    [[nodiscard]] int modAlign() const noexcept;
    void setSampleCount(int samples);
    [[nodiscard]] int sampleCount() const noexcept;
    void setInsertMode(engine::CropInsertMode mode);
    [[nodiscard]] engine::CropInsertMode insertMode() const noexcept;

    void setAutocropBusy(bool busy, const QString& status_text = {});
    [[nodiscard]] bool isAutocropBusy() const noexcept { return autocrop_busy_; }
    void applyTheme(AppTheme theme);

    [[nodiscard]] QSpinBox* leftSpin() noexcept { return left_spin_; }
    [[nodiscard]] QSpinBox* topSpin() noexcept { return top_spin_; }
    [[nodiscard]] QSpinBox* rightSpin() noexcept { return right_spin_; }
    [[nodiscard]] QSpinBox* bottomSpin() noexcept { return bottom_spin_; }
    [[nodiscard]] QComboBox* modCombo() noexcept { return mod_combo_; }
    [[nodiscard]] QSpinBox* samplesSpin() noexcept { return samples_spin_; }
    [[nodiscard]] QComboBox* insertModeCombo() noexcept { return insert_combo_; }
    [[nodiscard]] QPushButton* autocropButton() noexcept { return autocrop_btn_; }
    [[nodiscard]] QPushButton* resetButton() noexcept { return reset_btn_; }
    [[nodiscard]] QPushButton* applyButton() noexcept { return apply_btn_; }
    [[nodiscard]] QPushButton* cancelButton() noexcept { return cancel_btn_; }
    [[nodiscard]] QLabel* readoutLabel() noexcept { return readout_label_; }
    [[nodiscard]] QLabel* warningLabel() noexcept { return warning_label_; }

signals:
    void marginsChanged(const avsprism::engine::CropMargins& margins);
    void autocropRequested(int mod_align, int sample_count);
    void autocropCancelRequested();
    void applyRequested(const avsprism::engine::CropMargins& margins,
                        avsprism::engine::CropInsertMode mode);
    void dialogClosed();

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void reject() override;

private:
    void onSpinEdited();
    void updateSpinRanges();
    void updateReadout();
    void refreshDynamicStyles();

    AppTheme theme_ = AppTheme::Dark;
    bool chrome_applied_ = false;
    bool autocrop_busy_ = false;
    bool mod_user_selected_ = false;

    int frame_w_ = 0;
    int frame_h_ = 0;
    int total_frames_ = 0;
    avs::PixelFormatInfo format_;

    QFrame* cross_card_ = nullptr;
    QSpinBox* top_spin_ = nullptr;
    QSpinBox* left_spin_ = nullptr;
    QSpinBox* right_spin_ = nullptr;
    QSpinBox* bottom_spin_ = nullptr;

    QFrame* readout_card_ = nullptr;
    QLabel* readout_label_ = nullptr;
    QLabel* warning_label_ = nullptr;

    QPushButton* autocrop_btn_ = nullptr;
    QComboBox* mod_combo_ = nullptr;
    QSpinBox* samples_spin_ = nullptr;
    QLabel* autocrop_status_ = nullptr;

    QComboBox* insert_combo_ = nullptr;
    QLabel* hint_label_ = nullptr;

    QPushButton* reset_btn_ = nullptr;
    QPushButton* apply_btn_ = nullptr;
    QPushButton* cancel_btn_ = nullptr;
};

}  // namespace avsprism::ui
