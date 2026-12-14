#pragma once

#include "engine/AppSettings.h"
#include "engine/AutocompleteEngine.h"
#include "engine/FunctionDocs.h"
#include "engine/SliderParser.h"
#include "ui/ThemeManager.h"

#include <QString>
#include <QWidget>

#include <string>
#include <vector>

class QButtonGroup;
class QDoubleSpinBox;
class QLabel;
class QScrollArea;
class QSlider;
class QTimer;
class QToolButton;
class QVBoxLayout;

namespace avsprism::ui {

class SliderPanel final : public QWidget {
    Q_OBJECT

public:
    explicit SliderPanel(QWidget* parent = nullptr);

    void setCatalogSource(const engine::AutocompleteEngine* autocomplete,
                          const engine::FunctionDocs* docs) noexcept {
        autocomplete_ = autocomplete;
        docs_ = docs;
    }

    // Parses script text and rebuilds or updates controls in-place.
    void syncFromScript(const QString& script_text, bool reset_baselines = false);
    void applySettings(const engine::SliderSettings& settings);
    void applyTheme(AppTheme theme);

signals:
    void scriptUpdated(const QString& new_script, bool compile_now);
    void insertSnippetRequested(const QString& snippet);

private:
    void rebuildControls();
    void applySliderChange(std::size_t index, double value, bool trigger_compile = true);
    void applyToggleChange(std::size_t index, bool enabled);
    void resetAllToBaseline();
    void openGenerateFilterDialog();

    struct SliderRowHandles {
        QDoubleSpinBox* spin = nullptr;
        QSlider* slider = nullptr;
        QToolButton* reset_btn = nullptr;
        double min_v = 0.0;
        double span = 1.0;
        int steps = 100;
    };

    const engine::AutocompleteEngine* autocomplete_ = nullptr;
    const engine::FunctionDocs* docs_ = nullptr;

    std::string current_script_;
    engine::ParsedSliders parsed_;
    std::vector<double> baseline_values_;
    std::vector<SliderRowHandles> slider_handles_;
    std::vector<QButtonGroup*> radio_groups_;
    std::string last_structure_key_;
    bool internal_update_ = false;
    engine::SliderSettings settings_;
    AppTheme theme_ = AppTheme::Dark;

    QScrollArea* scroll_area_ = nullptr;
    QWidget* container_ = nullptr;
    QVBoxLayout* content_layout_ = nullptr;
    QLabel* empty_label_ = nullptr;
    QTimer* compile_debounce_ = nullptr;
};

}  // namespace avsprism::ui
