#include "ui/editor/EditorPane.h"
#include "ui/editor/AvsScintillaEditor.h"
#include "ui/editor/CalltipWidget.h"
#include "ui/editor/CompletionPopup.h"
#include "ui/editor/FindReplaceBar.h"

#include <QVBoxLayout>

#include <cctype>

#ifdef _WIN32
#include <windows.h>
#endif

namespace avsprism::ui {

namespace {

bool isCompletionTriggerChar(char ch) noexcept {
    const auto uc = static_cast<unsigned char>(ch);
    return std::isalnum(uc) != 0 || ch == '_' || ch == '.' || ch == '<' || ch == '"' ||
           ch == '\\' || ch == '/';
}

bool isFunctionCompletion(engine::CompletionKind kind) noexcept {
    return kind == engine::CompletionKind::Plugin || kind == engine::CompletionKind::Internal ||
           kind == engine::CompletionKind::ScriptFunction;
}

}  // namespace

EditorPane::EditorPane(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    find_bar_ = new FindReplaceBar(this);
    editor_ = new AvsScintillaEditor(this);
    completion_popup_ = new CompletionPopup(this);
    calltip_widget_ = new CalltipWidget(this);

    layout->addWidget(find_bar_);
    layout->addWidget(editor_, 1);

    // Find/Replace bar wiring
    connect(editor_, &AvsScintillaEditor::findRequested, find_bar_, &FindReplaceBar::open);
    connect(find_bar_, &FindReplaceBar::closed, editor_, &AvsScintillaEditor::focusEditor);
    connect(find_bar_, &FindReplaceBar::findRequested, this, [this](bool backwards) {
        const bool ok = editor_->findNext(find_bar_->query(), find_bar_->matchCase(),
                                          find_bar_->wholeWord(), find_bar_->useRegex(), backwards);
        find_bar_->setStatusMessage(ok ? QString() : QStringLiteral("No matches"));
    });
    connect(find_bar_, &FindReplaceBar::replaceRequested, this, [this]() {
        const bool ok = editor_->replaceCurrent(find_bar_->query(), find_bar_->replacement(),
                                                find_bar_->matchCase(), find_bar_->wholeWord(),
                                                find_bar_->useRegex());
        find_bar_->setStatusMessage(ok ? QStringLiteral("Replaced") : QStringLiteral("Done"));
    });
    connect(find_bar_, &FindReplaceBar::replaceAllRequested, this, [this]() {
        const int n = editor_->replaceAll(find_bar_->query(), find_bar_->replacement(),
                                          find_bar_->matchCase(), find_bar_->wholeWord(),
                                          find_bar_->useRegex());
        find_bar_->setStatusMessage(QStringLiteral("Replaced %1").arg(n));
    });

    // Editor signals
    connect(editor_, &AvsScintillaEditor::textChanged, this, &EditorPane::textChanged);
    connect(editor_, &AvsScintillaEditor::reloadRequested, this, &EditorPane::reloadRequested);
    connect(editor_, &AvsScintillaEditor::saveRequested, this, &EditorPane::saveRequested);
    connect(editor_, &AvsScintillaEditor::completionRequested, this,
            [this]() { refreshCompletion(true); });
    connect(editor_, &AvsScintillaEditor::focusLost, this, [this]() {
        completion_popup_->hidePopup();
        calltip_widget_->hideCalltip();
    });
    connect(editor_, &AvsScintillaEditor::charAdded, this, [this](char ch) {
        if (isCompletionTriggerChar(ch)) {
            refreshCompletion(false);
        } else if (ch == ' ' || ch == ')' || ch == ';' || ch == '\r' || ch == '\n') {
            completion_popup_->hidePopup();
        }
        refreshCalltip();
    });
    connect(editor_, &AvsScintillaEditor::cursorMoved, this, [this](std::size_t) {
        emit cursorPositionChanged(editor_->currentLine1Based(), editor_->currentColumn1Based());
        if (completion_popup_->isVisible()) {
            refreshCompletion(false);
        }
        refreshCalltip();
    });

    connect(completion_popup_, &CompletionPopup::itemAccepted, this,
            &EditorPane::onCompletionAccepted);

    // Intercept navigation keys while popups are visible without stealing Scintilla HWND focus
    editor_->setKeyInterceptor([this](unsigned int vk, bool, bool shift, bool) -> bool {
#ifdef _WIN32
        if (completion_popup_->isVisible()) {
            if (vk == VK_DOWN) {
                completion_popup_->selectNext();
                return true;
            }
            if (vk == VK_UP) {
                completion_popup_->selectPrevious();
                return true;
            }
            if (vk == VK_NEXT) {
                completion_popup_->pageDown();
                return true;
            }
            if (vk == VK_PRIOR) {
                completion_popup_->pageUp();
                return true;
            }
            if ((vk == VK_TAB || vk == VK_RETURN) && !shift) {
                return completion_popup_->acceptCurrent();
            }
            if (vk == VK_ESCAPE) {
                completion_popup_->hidePopup();
                return true;
            }
        } else if (vk == VK_ESCAPE) {
            if (calltip_widget_->isVisible()) {
                calltip_widget_->hideCalltip();
                return true;
            }
            if (find_bar_->isVisible()) {
                find_bar_->closeBar();
                return true;
            }
        }
#else
        (void)vk;
        (void)shift;
#endif
        return false;
    });
}

void EditorPane::setFunctionDocs(const engine::FunctionDocs* docs) {
    completion_popup_->setFunctionDocs(docs);
    calltip_widget_->setFunctionDocs(docs);
}

void EditorPane::setText(const QString& text) {
    completion_popup_->hidePopup();
    calltip_widget_->hideCalltip();
    editor_->setText(text);
}

QString EditorPane::text() const {
    return editor_->text();
}

std::string EditorPane::utf8Text() const {
    return editor_->utf8Text();
}

void EditorPane::setCatalogFunctions(const std::vector<avs::FunctionSignature>& signatures) {
    editor_->setCatalogFunctions(signatures);
}

void EditorPane::applyTheme(AppTheme theme) {
    editor_->applyTheme(theme);
    completion_popup_->applyTheme(theme);
    calltip_widget_->applyTheme(theme);
}

void EditorPane::setErrorSquiggle(int line_1based, int column_1based, const QString& message) {
    editor_->setErrorSquiggle(line_1based, column_1based, message);
}

void EditorPane::clearErrorSquiggle() {
    editor_->clearErrorSquiggle();
}

void EditorPane::gotoLineColumn(int line_1based, int column_1based) {
    editor_->gotoLineColumn(line_1based, column_1based);
}

void EditorPane::insertTextAtCursor(const QString& text) {
    editor_->insertTextAtCursor(text);
}

void EditorPane::openFindBar(bool show_replace) {
    find_bar_->open(show_replace);
}

void EditorPane::triggerCompletion() {
    refreshCompletion(true);
}

void EditorPane::toggleComment() {
    editor_->toggleCommentSelection();
}

void EditorPane::focusEditor() {
    editor_->focusEditor();
}

void EditorPane::refreshCompletion(bool explicit_trigger) {
    if (autocomplete_ == nullptr) {
        return;
    }
    const std::string src = editor_->utf8Text();
    const std::size_t pos = editor_->cursorByteOffset();
    const auto res = autocomplete_->complete(src, pos, script_dir_, 40);

    const bool auto_eligible =
        !res.context.prefix.empty() || res.context.kind == engine::CursorKind::OopMember ||
        res.context.kind == engine::CursorKind::SliderTag ||
        res.context.kind == engine::CursorKind::StringPath;

    if (res.items.empty() || (!explicit_trigger && !auto_eligible)) {
        completion_popup_->hidePopup();
        return;
    }

    last_replace_start_ = res.context.replace_start;
    last_replace_end_ = res.context.replace_end;
    completion_popup_->showCompletions(res.items, editor_->caretGlobalBottom(),
                                       editor_->caretGlobalTop());
}

void EditorPane::refreshCalltip() {
    if (autocomplete_ == nullptr) {
        return;
    }
    const std::string src = editor_->utf8Text();
    const std::size_t pos = editor_->cursorByteOffset();
    const auto tip = autocomplete_->resolveCalltip(src, pos);
    if (!tip.has_value()) {
        calltip_widget_->hideCalltip();
        return;
    }
    calltip_widget_->showCalltip(*tip, editor_->caretGlobalTop());
}

void EditorPane::onCompletionAccepted(const engine::CompletionItem& item) {
    const std::string src = editor_->utf8Text();
    std::string replacement = item.insert_text;
    std::size_t caret_offset = std::string::npos;

    if (isFunctionCompletion(item.kind) && !replacement.empty() && replacement.back() != '(') {
        const bool next_is_paren =
            (last_replace_end_ < src.size() && src[last_replace_end_] == '(');
        if (!next_is_paren) {
            caret_offset = replacement.size() + 1;
            replacement += "()";
        }
    }

    editor_->replaceByteRange(last_replace_start_, last_replace_end_, replacement, caret_offset);
    editor_->focusEditor();
    refreshCalltip();
}

}  // namespace avsprism::ui
