#pragma once

#include "engine/ResizeCalculator.h"
#include "ui/ThemeManager.h"

#include <QDialog>

#include <vector>

class QComboBox;
class QFrame;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QToolButton;

namespace avsprism::ui {

class ResizeCalculatorDialog final : public QDialog {
    Q_OBJECT

public:
    explicit ResizeCalculatorDialog(const engine::ResizeCalcConfig& config, AppTheme theme,
                                    QWidget* parent = nullptr);
    ~ResizeCalculatorDialog() override = default;

    void setInputResolution(int width, int height, engine::RationalPar par = {1, 1});
    void setConfig(const engine::ResizeCalcConfig& config);
    [[nodiscard]] const engine::ResizeCalcConfig& config() const noexcept { return config_; }

    [[nodiscard]] engine::ResizeCandidate currentCandidate() const noexcept;
    [[nodiscard]] QString formattedCommand() const;
    void setInsertMode(engine::CropInsertMode mode);
    [[nodiscard]] engine::CropInsertMode insertMode() const noexcept;

    void applyTheme(AppTheme theme);

    // Public widget accessors for thorough UI testing
    [[nodiscard]] QSpinBox* inputWidthSpin() noexcept { return in_w_spin_; }
    [[nodiscard]] QSpinBox* inputHeightSpin() noexcept { return in_h_spin_; }
    [[nodiscard]] QSpinBox* parNumSpin() noexcept { return par_num_spin_; }
    [[nodiscard]] QSpinBox* parDenSpin() noexcept { return par_den_spin_; }
    [[nodiscard]] QSlider* resultSlider() noexcept { return result_slider_; }
    [[nodiscard]] QPushButton* prevButton() noexcept { return prev_btn_; }
    [[nodiscard]] QPushButton* nextButton() noexcept { return next_btn_; }
    [[nodiscard]] QPushButton* configureButton() noexcept { return configure_btn_; }
    [[nodiscard]] QPushButton* applyButton() noexcept { return apply_btn_; }
    [[nodiscard]] QLabel* resolutionLabel() noexcept { return res_label_; }
    [[nodiscard]] QLabel* arErrorLabel() noexcept { return ar_err_label_; }
    [[nodiscard]] QLabel* commandLabel() noexcept { return cmd_label_; }
    [[nodiscard]] QComboBox* insertModeCombo() noexcept { return insert_combo_; }

signals:
    void configChanged(const avsprism::engine::ResizeCalcConfig& config);
    void applyRequested(const QString& resize_command, avsprism::engine::CropInsertMode mode);

protected:
    void showEvent(QShowEvent* event) override;

private:
    void rebuildCandidates(int preferred_width = 0);
    void refreshResultDisplay();
    void refreshSettingsSummary();
    void refreshDynamicStyles();
    void showParPresetMenu(QWidget* anchor, QSpinBox* num_spin, QSpinBox* den_spin,
                           bool allow_d2v);
    void openConfigureDialog();

    engine::ResizeCalcConfig config_;
    std::vector<engine::ResizeCandidate> candidates_;
    AppTheme theme_ = AppTheme::Dark;
    bool chrome_applied_ = false;

    QFrame* input_card_ = nullptr;
    QSpinBox* in_w_spin_ = nullptr;
    QSpinBox* in_h_spin_ = nullptr;
    QSpinBox* par_num_spin_ = nullptr;
    QSpinBox* par_den_spin_ = nullptr;
    QToolButton* par_preset_btn_ = nullptr;

    QFrame* result_card_ = nullptr;
    QLabel* res_label_ = nullptr;
    QLabel* scale_label_ = nullptr;
    QPushButton* prev_btn_ = nullptr;
    QSlider* result_slider_ = nullptr;
    QPushButton* next_btn_ = nullptr;
    QLabel* ar_err_label_ = nullptr;
    QPushButton* pixel_count_btn_ = nullptr;
    QFrame* cmd_card_ = nullptr;
    QLabel* cmd_label_ = nullptr;

    QFrame* settings_card_ = nullptr;
    QLabel* sum_target_par_ = nullptr;
    QLabel* sum_blocks_ = nullptr;
    QLabel* sum_percent_ = nullptr;
    QLabel* sum_max_err_ = nullptr;
    QPushButton* configure_btn_ = nullptr;

    QComboBox* insert_combo_ = nullptr;
    QPushButton* apply_btn_ = nullptr;
    QPushButton* cancel_btn_ = nullptr;
};

}  // namespace avsprism::ui
