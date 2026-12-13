#pragma once

#include "engine/AutocompleteEngine.h"
#include "engine/FunctionDocs.h"
#include "ui/ThemeManager.h"

#include <QFrame>
#include <QPoint>

#include <vector>

class QLabel;
class QListWidget;

namespace avsprism::ui {

class CompletionPopup final : public QFrame {
    Q_OBJECT

public:
    explicit CompletionPopup(QWidget* parent = nullptr);

    void setFunctionDocs(const engine::FunctionDocs* docs) noexcept { docs_ = docs; }
    void applyTheme(AppTheme theme);

    void showCompletions(const std::vector<engine::CompletionItem>& items,
                         const QPoint& global_bottom_anchor,
                         const QPoint& global_top_anchor);
    void hidePopup();

    void selectNext();
    void selectPrevious();
    void pageDown();
    void pageUp();
    bool acceptCurrent();

    [[nodiscard]] const engine::CompletionItem* currentItem() const noexcept;
    [[nodiscard]] bool ownsNativeHwnd(void* hwnd) const noexcept;

signals:
    void itemAccepted(const avsprism::engine::CompletionItem& item);

protected:
    bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;

private:
    void updateDetailFooter();

    QListWidget* list_ = nullptr;
    QLabel* detail_label_ = nullptr;
    QLabel* doc_label_ = nullptr;
    const engine::FunctionDocs* docs_ = nullptr;
    std::vector<engine::CompletionItem> items_;
    AppTheme theme_ = AppTheme::Dark;
    int row_height_ = 26;
};

}  // namespace avsprism::ui
