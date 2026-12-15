#include "ui/editor/EditorPane.h"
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
    return std::isalpha(uc) != 0 || std::isdigit(uc) != 0 || ch == '_' || ch == '.' || ch == '<' ||
           ch == '"' || ch == '\\' || ch == '/';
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
    connect(editor_, &AvsScintillaEditor::appShortcutRequested, this,
            &EditorPane::appShortcutRequested);
    connect(editor_, &AvsScintillaEditor::focusGained, this, &EditorPane::focusGained);
    connect(editor_, &AvsScintillaEditor::filesDropped, this, &EditorPane::filesDropped);
    connect(editor_, &AvsScintillaEditor::completionRequested, this,
            [this]() { refreshCompletion(true); });
    connect(editor_, &AvsScintillaEditor::focusLost, this, [this](void* new_hwnd) {
        if (completion_popup_->ownsNativeHwnd(new_hwnd)) {
            return;
        }
        hidePopups();
    });
    connect(editor_, &AvsScintillaEditor::charAdded, this, [this](char ch) {
        if (ac_settings_.enabled && isCompletionTriggerChar(ch)) {
            refreshCompletion(false);
        } else if (ch == ' ' || ch == ')' || ch == ';' || ch == '\r' || ch == '\n') {
            explicit_popup_active_ = false;
            completion_popup_->hidePopup();
        }
        refreshCalltip();
    });
    connect(editor_, &AvsScintillaEditor::documentModified, this, [this](bool is_deletion) {
        if (is_deletion && completion_popup_->isVisible()) {
            refreshCompletion(explicit_popup_active_);
        }
    });
    connect(editor_, &AvsScintillaEditor::cursorMoved, this, [this](std::size_t) {
        emit cursorPositionChanged(editor_->currentLine1Based(), editor_->currentColumn1Based());
        refreshCalltip();
    });

    connect(completion_popup_, &CompletionPopup::itemAccepted, this,
            &EditorPane::onCompletionAccepted);

    // Intercept popup navigation & Esc-to-Preview without stealing Win32 Scintilla focus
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
            const bool accept_key =
                (vk == VK_TAB && ac_settings_.accept_on_tab) ||
                (vk == VK_RETURN && ac_settings_.accept_on_enter);
            if (accept_key && !shift) {
                explicit_popup_active_ = false;
                return completion_popup_->acceptCurrent();
            }
            if (vk == VK_ESCAPE) {
                explicit_popup_active_ = false;
                completion_popup_->hidePopup();
                return true;
            }
            if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_HOME || vk == VK_END) {
                explicit_popup_active_ = false;
                completion_popup_->hidePopup();
                return false;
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
            emit escapeToPreviewRequested();
            return true;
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
    hidePopups();
    editor_->setText(text);
}

void EditorPane::setTextPreservingState(const QString& text) {
    editor_->setTextPreservingState(text);
}

QString EditorPane::text() const { return editor_->text(); }
std::string EditorPane::utf8Text() const { return editor_->utf8Text(); }

void EditorPane::setCatalogFunctions(const std::vector<avs::FunctionSignature>& signatures) {
    editor_->setCatalogFunctions(signatures);
}

void EditorPane::applyTheme(AppTheme theme) {
    editor_->applyTheme(theme);
    completion_popup_->applyTheme(theme);
    calltip_widget_->applyTheme(theme);
    find_bar_->applyTheme(theme);
}

void EditorPane::applySettings(const engine::EditorSettings& editor_settings,
                               const engine::AutocompleteSettings& ac_settings) {
    ac_settings_ = ac_settings;
    editor_->applyEditorSettings(editor_settings);
    if (!ac_settings_.enabled) {
        explicit_popup_active_ = false;
        completion_popup_->hidePopup();
    }
    if (!ac_settings_.show_calltips) {
        calltip_widget_->hideCalltip();
    }
}

void EditorPane::setErrorSquiggle(int line_1based, int column_1based, const QString& message) {
    editor_->setErrorSquiggle(line_1based, column_1based, message);
}

void EditorPane::clearErrorSquiggle() { editor_->clearErrorSquiggle(); }

void EditorPane::gotoLineColumn(int line_1based, int column_1based) {
    editor_->gotoLineColumn(line_1based, column_1based);
}

void EditorPane::insertTextAtCursor(const QString& text) {
    editor_->insertTextAtCursor(text);
}

void EditorPane::openFindBar(bool show_replace) { find_bar_->open(show_replace); }
void EditorPane::triggerCompletion() { refreshCompletion(true); }
void EditorPane::toggleComment() { editor_->toggleCommentSelection(); }
void EditorPane::focusEditor() { editor_->focusEditor(); }

void EditorPane::hidePopups() {
    explicit_popup_active_ = false;
    completion_popup_->hidePopup();
    calltip_widget_->hideCalltip();
}

void EditorPane::refreshCompletion(bool explicit_trigger) {
    if (autocomplete_ == nullptr || !editor_->isCaretInViewport()) {
        return;
    }
    const std::string src = editor_->utf8Text();
    const std::size_t pos = editor_->cursorByteOffset();
    const auto res = autocomplete_->complete(src, pos, script_dir_, 40);

    const auto min_chars = static_cast<std::size_t>(std::max(1, ac_settings_.min_prefix_chars));
    const bool auto_eligible =
        res.context.prefix.size() >= min_chars || res.context.kind == engine::CursorKind::OopMember ||
        res.context.kind == engine::CursorKind::SliderTag ||
        res.context.kind == engine::CursorKind::StringPath;

    if (res.items.empty() || (!explicit_trigger && (!ac_settings_.enabled || !auto_eligible))) {
        explicit_popup_active_ = false;
        completion_popup_->hidePopup();
        return;
    }

    explicit_popup_active_ = explicit_trigger;
    last_replace_start_ = res.context.replace_start;
    last_replace_end_ = res.context.replace_end;
    completion_popup_->showCompletions(res.items, editor_->caretGlobalBottom(),
                                       editor_->caretGlobalTop());
    refreshCalltip();
}

void EditorPane::refreshCalltip() {
    if (!ac_settings_.show_calltips || autocomplete_ == nullptr || !editor_->isCaretInViewport()) {
        calltip_widget_->hideCalltip();
        return;
    }
    const std::string src = editor_->utf8Text();
    const std::size_t pos = editor_->cursorByteOffset();
    const auto tip = autocomplete_->resolveCalltip(src, pos);
    if (!tip.has_value()) {
        calltip_widget_->hideCalltip();
        return;
    }
    const QRect avoid =
        completion_popup_->isVisible() ? completion_popup_->frameGeometry() : QRect{};
    calltip_widget_->showCalltip(*tip, editor_->caretGlobalTop(), editor_->caretGlobalBottom(),
                                 avoid);
}

void EditorPane::onCompletionAccepted(const engine::CompletionItem& item) {
    const std::string src = editor_->utf8Text();
    std::string replacement = item.insert_text;
    std::size_t caret_offset = std::string::npos;

    if (ac_settings_.insert_parens && isFunctionCompletion(item.kind) && !replacement.empty() &&
        replacement.back() != '(') {
        const bool next_is_paren =
            (last_replace_end_ < src.size() && src[last_replace_end_] == '(');
        if (!next_is_paren) {
            caret_offset = replacement.size() + 1;
            replacement += "()";
        }
    }

    editor_->replaceByteRange(last_replace_start_, last_replace_end_, replacement, caret_offset);
    editor_->focusEditor();

    // If accepting a directory inside LoadPlugin("dir/"), keep path completion open!
    if (item.kind == engine::CompletionKind::FilePath && !replacement.empty() &&
        (replacement.back() == '/' || replacement.back() == '\\')) {
        refreshCompletion(true);
    } else {
        refreshCalltip();
    }
}

}  // namespace avsprism::ui
