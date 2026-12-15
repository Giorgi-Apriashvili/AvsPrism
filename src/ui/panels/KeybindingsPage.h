#pragma once

#include "engine/Keybindings.h"
#include "ui/ThemeManager.h"
#include "ui/panels/KeyCaptureButton.h"

#include <QWidget>

#include <optional>
#include <vector>

class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace avsprism::ui {

class KeybindingsPage final : public QWidget {
    Q_OBJECT

public:
    explicit KeybindingsPage(AppTheme theme, QWidget* parent = nullptr);

    void setKeybindings(const engine::KeybindingMap& keybindings);
    [[nodiscard]] const engine::KeybindingMap& keybindings() const noexcept { return keybindings_; }
    void applyTheme(AppTheme theme);

    [[nodiscard]] QLineEdit* searchEdit() noexcept { return search_edit_; }
    [[nodiscard]] QComboBox* categoryCombo() noexcept { return category_combo_; }
    [[nodiscard]] QTableWidget* table() noexcept { return table_; }
    [[nodiscard]] KeyCaptureButton* captureButton() noexcept { return capture_btn_; }
    [[nodiscard]] QPushButton* clearButton() noexcept { return clear_btn_; }
    [[nodiscard]] QPushButton* resetActionButton() noexcept { return reset_action_btn_; }
    [[nodiscard]] QPushButton* resetAllButton() noexcept { return reset_all_btn_; }
    [[nodiscard]] QPushButton* reassignButton() noexcept { return reassign_btn_; }
    [[nodiscard]] QLabel* statusLabel() noexcept { return status_label_; }
    [[nodiscard]] bool hasPendingConflict() const noexcept { return pending_chord_.has_value(); }

    void selectAction(engine::ActionId id);

private:
    void rebuildTable();
    void syncRecorderPanel();
    void onChordCaptured(engine::KeyChord chord);
    void applyPendingReassign();
    void clearPendingConflict();
    void styleRecorderCard();
    [[nodiscard]] std::optional<engine::ActionId> selectedAction() const noexcept;

    AppTheme theme_ = AppTheme::Dark;
    engine::KeybindingMap keybindings_;
    std::vector<engine::ActionId> visible_actions_;

    QLineEdit* search_edit_ = nullptr;
    QComboBox* category_combo_ = nullptr;
    QPushButton* reset_all_btn_ = nullptr;
    QTableWidget* table_ = nullptr;

    QFrame* recorder_card_ = nullptr;
    QLabel* selected_title_ = nullptr;
    QLabel* selected_meta_ = nullptr;
    KeyCaptureButton* capture_btn_ = nullptr;
    QPushButton* clear_btn_ = nullptr;
    QPushButton* reset_action_btn_ = nullptr;
    QLabel* status_label_ = nullptr;
    QPushButton* reassign_btn_ = nullptr;
    QPushButton* cancel_conflict_btn_ = nullptr;

    std::optional<engine::ActionId> pending_action_;
    std::optional<engine::KeyChord> pending_chord_;
    std::vector<engine::ActionId> pending_conflicts_;
};

}  // namespace avsprism::ui
