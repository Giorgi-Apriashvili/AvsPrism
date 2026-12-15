#include "ui/editor/AvsScintillaEditor.h"
#include "ui/editor/EditorTheme.h"
#include "ui/editor/ScintillaDropTarget.h"

#include <QCursor>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFocusEvent>
#include <QMetaObject>
#include <QMimeData>
#include <QResizeEvent>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <mutex>

#ifdef _WIN32
#include <Scintilla.h>
#include <commctrl.h>
#include <ole2.h>
#endif

namespace avsprism::ui {

namespace {

#ifdef _WIN32
void ensureScintillaRegistered() {
    static std::once_flag once;
    std::call_once(once, []() { Scintilla_RegisterClasses(GetModuleHandleW(nullptr)); });
}
#endif

}  // namespace

AvsScintillaEditor::AvsScintillaEditor(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_NativeWindow, true);
    setAcceptDrops(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumHeight(110);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

AvsScintillaEditor::~AvsScintillaEditor() {
#ifdef _WIN32
    if (drop_target_ != nullptr) {
        drop_target_->detach();
        if (sci_hwnd_ != nullptr) {
            RevokeDragDrop(sci_hwnd_);
        }
        drop_target_->Release();
        drop_target_ = nullptr;
    }
    if (sci_hwnd_ != nullptr) {
        RemoveWindowSubclass(sci_hwnd_, &AvsScintillaEditor::subclassProc, 1);
        DestroyWindow(sci_hwnd_);
        sci_hwnd_ = nullptr;
    }
#endif
}

#ifdef _WIN32
std::intptr_t AvsScintillaEditor::send(unsigned int msg, std::uintptr_t wp,
                                       std::intptr_t lp) const noexcept {
    if (sci_hwnd_ == nullptr) {
        return 0;
    }
    return static_cast<std::intptr_t>(SendMessageW(sci_hwnd_, msg, wp, lp));
}

bool AvsScintillaEditor::handleGlobalShortcut(unsigned int vk, bool ctrl, bool shift, bool alt) {
    if (!ctrl && !alt && !shift && vk == VK_F5) {
        emit appShortcutRequested(EditorAppShortcut::Reload);
        return true;
    }
    if (!ctrl && !alt && !shift && vk == VK_F6) {
        emit appShortcutRequested(EditorAppShortcut::ToggleFocus);
        return true;
    }
    if (!ctrl && !alt && !shift && vk == VK_F12) {
        emit appShortcutRequested(EditorAppShortcut::GotoDefinition);
        return true;
    }
    if (!ctrl && !alt && vk == VK_F2) {
        emit appShortcutRequested(shift ? EditorAppShortcut::PrevBookmark
                                        : EditorAppShortcut::NextBookmark);
        return true;
    }
    if (!ctrl && alt && (vk == VK_LEFT || vk == VK_RIGHT)) {
        if (vk == VK_LEFT) {
            emit appShortcutRequested(shift ? EditorAppShortcut::StepPrevSec
                                            : EditorAppShortcut::StepPrevFrame);
        } else {
            emit appShortcutRequested(shift ? EditorAppShortcut::StepNextSec
                                            : EditorAppShortcut::StepNextFrame);
        }
        return true;
    }
    if (ctrl && !alt) {
        if (!shift && vk == VK_SPACE) {
            emit completionRequested();
            return true;
        }
        if (!shift && vk == 'F') {
            emit findRequested(false);
            return true;
        }
        if (!shift && vk == 'H') {
            emit findRequested(true);
            return true;
        }
        if (!shift && (vk == 'Q' || vk == VK_OEM_2 || vk == VK_DIVIDE)) {
            toggleCommentSelection();
            return true;
        }
        if (vk == 'S') {
            emit appShortcutRequested(shift ? EditorAppShortcut::SaveAs : EditorAppShortcut::Save);
            return true;
        }
        if (shift && vk == 'C') {
            emit appShortcutRequested(EditorAppShortcut::CopyFrame);
            return true;
        }
        if (shift && vk == 'I') {
            emit appShortcutRequested(EditorAppShortcut::InsertSource);
            return true;
        }
        if (vk == 'P') {
            emit appShortcutRequested(shift ? EditorAppShortcut::CommandPalette
                                            : EditorAppShortcut::PlayPause);
            return true;
        }
        if (!shift && vk == 'N') {
            emit appShortcutRequested(EditorAppShortcut::NewTab);
            return true;
        }
        if (!shift && vk == 'O') {
            emit appShortcutRequested(EditorAppShortcut::OpenFile);
            return true;
        }
        if (!shift && (vk == 'W' || vk == VK_F4)) {
            emit appShortcutRequested(EditorAppShortcut::CloseTab);
            return true;
        }
        if (vk == VK_TAB) {
            emit appShortcutRequested(shift ? EditorAppShortcut::PrevTab
                                            : EditorAppShortcut::NextTab);
            return true;
        }
        if (!shift && vk == VK_NEXT) {
            emit appShortcutRequested(EditorAppShortcut::NextTab);
            return true;
        }
        if (!shift && vk == VK_PRIOR) {
            emit appShortcutRequested(EditorAppShortcut::PrevTab);
            return true;
        }
        if (!shift && vk == 'B') {
            emit appShortcutRequested(EditorAppShortcut::ToggleBookmark);
            return true;
        }
        if (!shift && vk == 'G') {
            emit appShortcutRequested(EditorAppShortcut::GotoFrame);
            return true;
        }
        if (!shift && vk == '1') {
            emit appShortcutRequested(EditorAppShortcut::ZoomFit);
            return true;
        }
        if (!shift && vk == '0') {
            emit appShortcutRequested(EditorAppShortcut::Zoom100);
            return true;
        }
        if (!shift && vk == VK_OEM_5) {
            emit appShortcutRequested(EditorAppShortcut::ToggleDrawer);
            return true;
        }
        if (!shift && vk == VK_OEM_COMMA) {
            emit appShortcutRequested(EditorAppShortcut::OpenSettings);
            return true;
        }
        if (vk == VK_OEM_PLUS || vk == VK_ADD) {
            adjustZoom(1);
            return true;
        }
        if (vk == VK_OEM_MINUS || vk == VK_SUBTRACT) {
            adjustZoom(-1);
            return true;
        }
    }
    if (ctrl && alt && !shift && vk == 'S') {
        emit appShortcutRequested(EditorAppShortcut::SaveSnapshot);
        return true;
    }
    if (ctrl && alt && !shift && vk == 'C') {
        emit appShortcutRequested(EditorAppShortcut::CropEditor);
        return true;
    }
    if (ctrl && alt && !shift && vk == 'R') {
        emit appShortcutRequested(EditorAppShortcut::ResizeCalculator);
        return true;
    }
    if (ctrl && alt && !shift && vk == 'T') {
        emit appShortcutRequested(EditorAppShortcut::AudioTrimHelper);
        return true;
    }
    if (ctrl && alt && !shift && vk == VK_LEFT) {
        emit appShortcutRequested(EditorAppShortcut::NavigateBack);
        return true;
    }
    if (ctrl && alt && !shift && vk == '0') {
        resetZoom();
        return true;
    }
    return false;
}

LRESULT CALLBACK AvsScintillaEditor::subclassProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                                  UINT_PTR, DWORD_PTR ref_data) {
    auto* self = reinterpret_cast<AvsScintillaEditor*>(ref_data);
    if (self == nullptr) {
        return DefSubclassProc(hwnd, msg, wparam, lparam);
    }

    if (msg == WM_SETFOCUS) {
        if (!self->hasFocus()) {
            self->QWidget::setFocus(Qt::MouseFocusReason);
        }
        emit self->focusGained();
    } else if (msg == WM_KILLFOCUS) {
        self->clearLinkIndicator();
        emit self->hoverDwellEnded();
        emit self->focusLost(reinterpret_cast<void*>(wparam));
    } else if (msg == WM_MOUSEWHEEL) {
        self->clearLinkIndicator();
        emit self->hoverDwellEnded();
    } else if (msg == WM_KEYUP && wparam == VK_CONTROL) {
        if (self->has_link_indicator_) {
            self->clearLinkIndicator();
        }
    } else if (msg == WM_MOUSEMOVE) {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        if (ctrl && !alt) {
            const int x = static_cast<short>(LOWORD(lparam));
            const int y = static_cast<short>(HIWORD(lparam));
            const auto pos = SendMessageW(hwnd, SCI_POSITIONFROMPOINTCLOSE,
                                          static_cast<WPARAM>(x), static_cast<LPARAM>(y));
            if (pos >= 0) {
                emit self->ctrlHoverMoved(static_cast<std::size_t>(pos));
            } else {
                self->clearLinkIndicator();
            }
        } else if (self->has_link_indicator_) {
            self->clearLinkIndicator();
        }
    } else if (msg == WM_SETCURSOR) {
        if (self->has_link_indicator_ && (GetKeyState(VK_CONTROL) & 0x8000) != 0 &&
            LOWORD(lparam) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
    } else if (msg == WM_LBUTTONDOWN) {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        if (ctrl && !shift && !alt) {
            const int x = static_cast<short>(LOWORD(lparam));
            const int y = static_cast<short>(HIWORD(lparam));
            const auto pos = SendMessageW(hwnd, SCI_POSITIONFROMPOINTCLOSE,
                                          static_cast<WPARAM>(x), static_cast<LPARAM>(y));
            if (pos >= 0) {
                self->clearLinkIndicator();
                emit self->gotoDefinitionAtOffsetRequested(static_cast<std::size_t>(pos));
                return 0;
            }
        }
    } else if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        const auto vk = static_cast<unsigned int>(wparam);

        if (self->key_interceptor_ && self->key_interceptor_(vk, ctrl, shift, alt)) {
            if (vk == VK_RETURN || vk == VK_TAB || vk == VK_ESCAPE) {
                self->swallow_next_char_ = true;
            }
            return 0;
        }
        if (self->handleGlobalShortcut(vk, ctrl, shift, alt)) {
            self->swallow_next_char_ = true;
            return 0;
        }
    } else if (msg == WM_CHAR) {
        if (self->swallow_next_char_) {
            self->swallow_next_char_ = false;
            return 0;
        }
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        if (ctrl && !alt &&
            (wparam == ' ' || (wparam < 32 && wparam != '\t' && wparam != '\r' && wparam != '\n'))) {
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void AvsScintillaEditor::ensureCreated() {
    if (sci_hwnd_ != nullptr) {
        return;
    }
    ensureScintillaRegistered();
    auto* parent_hwnd = reinterpret_cast<HWND>(winId());
    if (parent_hwnd == nullptr) {
        return;
    }

    const double dpr = devicePixelRatioF();
    const int pw = std::max(1, static_cast<int>(std::lround(width() * dpr)));
    const int ph = std::max(1, static_cast<int>(std::lround(height() * dpr)));

    sci_hwnd_ = CreateWindowExW(
        0, L"Scintilla", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPCHILDREN, 0, 0, pw, ph,
        parent_hwnd, reinterpret_cast<HMENU>(static_cast<std::intptr_t>(1001)),
        GetModuleHandleW(nullptr), nullptr);
    if (sci_hwnd_ == nullptr) {
        return;
    }

    SetWindowSubclass(sci_hwnd_, &AvsScintillaEditor::subclassProc, 1,
                      reinterpret_cast<DWORD_PTR>(this));
    RevokeDragDrop(sci_hwnd_);
    drop_target_ = new ScintillaDropTarget(
        sci_hwnd_, [this](const QStringList& paths, std::size_t offset) {
            QMetaObject::invokeMethod(
                this, [this, paths, offset]() { emit filesDropped(paths, offset); },
                Qt::QueuedConnection);
        });
    if (FAILED(RegisterDragDrop(sci_hwnd_, drop_target_))) {
        drop_target_->detach();
        drop_target_->Release();
        drop_target_ = nullptr;
    }
    configureScintillaControl(sci_hwnd_, dpr);
    applyTheme(theme_);

    if (!pending_initial_text_.isEmpty()) {
        setText(pending_initial_text_);
        pending_initial_text_.clear();
    }
}

void AvsScintillaEditor::applyRestyle() {
    if (sci_hwnd_ == nullptr) {
        return;
    }
    const std::string src = utf8Text();
    const auto lexed = lexer_.lex(src);

    send(SCI_STARTSTYLING, 0, 0);
    if (!lexed.styles.empty()) {
        send(SCI_SETSTYLINGEX, lexed.styles.size(),
             reinterpret_cast<std::intptr_t>(lexed.styles.data()));
    }

    const int line_count = static_cast<int>(send(SCI_GETLINECOUNT));
    const int n = std::min(line_count, static_cast<int>(lexed.line_fold_levels.size()));
    for (int line = 0; line < n; ++line) {
        send(SCI_SETFOLDLEVEL, static_cast<std::uintptr_t>(line),
             lexed.line_fold_levels[static_cast<std::size_t>(line)]);
    }
    updateLineNumberMarginWidth();
}

void AvsScintillaEditor::updateLineNumberMarginWidth() {
    if (!editor_settings_.show_line_numbers) {
        send(SCI_SETMARGINWIDTHN, kMarginLineNumbers, 0);
        return;
    }
    const int lines = std::max(1, static_cast<int>(send(SCI_GETLINECOUNT)));
    const int digits = std::max(3, static_cast<int>(std::to_string(lines).size()) + 1);
    const std::string sample(static_cast<std::size_t>(digits), '9');
    const int px = static_cast<int>(
        send(SCI_TEXTWIDTH, STYLE_LINENUMBER, reinterpret_cast<std::intptr_t>(sample.c_str())));
    const int pad = static_cast<int>(std::lround(14.0 * std::max(1.0, devicePixelRatioF())));
    send(SCI_SETMARGINWIDTHN, kMarginLineNumbers, px + pad);
}

void AvsScintillaEditor::updateBraceMatch() {
    const auto pos = send(SCI_GETCURRENTPOS);
    const auto is_brace = [](int ch) {
        return ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '{' || ch == '}';
    };
    std::intptr_t brace_pos = -1;
    if (pos > 0 &&
        is_brace(static_cast<int>(send(SCI_GETCHARAT, static_cast<std::uintptr_t>(pos - 1))))) {
        brace_pos = pos - 1;
    } else if (is_brace(static_cast<int>(send(SCI_GETCHARAT, static_cast<std::uintptr_t>(pos))))) {
        brace_pos = pos;
    }
    if (brace_pos >= 0) {
        const auto match = send(SCI_BRACEMATCH, static_cast<std::uintptr_t>(brace_pos), 0);
        if (match >= 0) {
            send(SCI_BRACEHIGHLIGHT, static_cast<std::uintptr_t>(brace_pos), match);
        } else {
            send(SCI_BRACEBADLIGHT, static_cast<std::uintptr_t>(brace_pos), 0);
        }
    } else {
        send(SCI_BRACEHIGHLIGHT, static_cast<std::uintptr_t>(-1), -1);
    }
}
#endif

void AvsScintillaEditor::setText(const QString& text) {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        pending_initial_text_ = text;
        return;
    }
    suppress_text_changed_ = true;
    const QByteArray utf8 = text.toUtf8();
    send(SCI_SETTEXT, 0, reinterpret_cast<std::intptr_t>(utf8.constData()));
    send(SCI_EMPTYUNDOBUFFER);
    suppress_text_changed_ = false;
    applyRestyle();
#else
    pending_initial_text_ = text;
#endif
}

void AvsScintillaEditor::setTextPreservingState(const QString& text) {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        pending_initial_text_ = text;
        return;
    }
    const auto old_pos = send(SCI_GETCURRENTPOS);
    const auto old_first_line = send(SCI_GETFIRSTVISIBLELINE);
    const QByteArray utf8 = text.toUtf8();

    suppress_text_changed_ = true;
    send(SCI_BEGINUNDOACTION);
    send(SCI_SETTARGETSTART, 0);
    send(SCI_SETTARGETEND, static_cast<std::uintptr_t>(send(SCI_GETTEXTLENGTH)));
    send(SCI_REPLACETARGET, static_cast<std::uintptr_t>(utf8.size()),
         reinterpret_cast<std::intptr_t>(utf8.constData()));
    send(SCI_ENDUNDOACTION);

    const auto new_len = send(SCI_GETTEXTLENGTH);
    send(SCI_GOTOPOS, static_cast<std::uintptr_t>(std::clamp(old_pos, std::intptr_t{0}, new_len)));
    send(SCI_SETFIRSTVISIBLELINE, static_cast<std::uintptr_t>(std::max<std::intptr_t>(0, old_first_line)));
    suppress_text_changed_ = false;
    applyRestyle();
#else
    pending_initial_text_ = text;
#endif
}

QString AvsScintillaEditor::text() const {
    return QString::fromUtf8(utf8Text());
}

std::string AvsScintillaEditor::utf8Text() const {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        const QByteArray b = pending_initial_text_.toUtf8();
        return std::string(b.constData(), static_cast<std::size_t>(b.size()));
    }
    const auto len = static_cast<std::size_t>(send(SCI_GETTEXTLENGTH));
    std::string buf(len + 1, '\0');
    send(SCI_GETTEXT, len + 1, reinterpret_cast<std::intptr_t>(buf.data()));
    buf.resize(len);
    return buf;
#else
    return {};
#endif
}

std::size_t AvsScintillaEditor::cursorByteOffset() const noexcept {
#ifdef _WIN32
    return static_cast<std::size_t>(std::max<std::intptr_t>(0, send(SCI_GETCURRENTPOS)));
#else
    return 0;
#endif
}

std::size_t AvsScintillaEditor::byteOffsetAtPoint(const QPoint& local_pos) const noexcept {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return 0;
    }
    const double dpr = devicePixelRatioF();
    const int px = static_cast<int>(std::lround(local_pos.x() * dpr));
    const int py = static_cast<int>(std::lround(local_pos.y() * dpr));
    const auto pos = send(SCI_POSITIONFROMPOINT, static_cast<std::uintptr_t>(px),
                          static_cast<std::intptr_t>(py));
    return static_cast<std::size_t>(std::max<std::intptr_t>(0, pos));
#else
    (void)local_pos;
    return 0;
#endif
}

int AvsScintillaEditor::currentLine1Based() const noexcept {
#ifdef _WIN32
    const auto pos =
        static_cast<std::uintptr_t>(std::max<std::intptr_t>(0, send(SCI_GETCURRENTPOS)));
    return static_cast<int>(send(SCI_LINEFROMPOSITION, pos)) + 1;
#else
    return 1;
#endif
}

int AvsScintillaEditor::currentColumn1Based() const noexcept {
#ifdef _WIN32
    const auto pos =
        static_cast<std::uintptr_t>(std::max<std::intptr_t>(0, send(SCI_GETCURRENTPOS)));
    return static_cast<int>(send(SCI_GETCOLUMN, pos)) + 1;
#else
    return 1;
#endif
}

void AvsScintillaEditor::replaceByteRange(std::size_t start, std::size_t end,
                                          const std::string& utf8_replacement,
                                          std::size_t caret_offset) {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return;
    }
    send(SCI_BEGINUNDOACTION);
    send(SCI_SETTARGETSTART, start);
    send(SCI_SETTARGETEND, end);
    send(SCI_REPLACETARGET, utf8_replacement.size(),
         reinterpret_cast<std::intptr_t>(utf8_replacement.c_str()));
    send(SCI_ENDUNDOACTION);
    const std::size_t rel = std::min(caret_offset, utf8_replacement.size());
    send(SCI_GOTOPOS, start + rel);
#else
    (void)start;
    (void)end;
    (void)utf8_replacement;
    (void)caret_offset;
#endif
}

void AvsScintillaEditor::insertTextAtCursor(const QString& text) {
    const auto pos = cursorByteOffset();
    const QByteArray utf8 = text.toUtf8();
    replaceByteRange(pos, pos, std::string(utf8.constData(), static_cast<std::size_t>(utf8.size())));
}

void AvsScintillaEditor::gotoLineColumn(int line_1based, int column_1based) {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return;
    }
    const int line = std::max(0, line_1based - 1);
    const auto ls = send(SCI_POSITIONFROMLINE, static_cast<std::uintptr_t>(line));
    const auto le = send(SCI_GETLINEENDPOSITION, static_cast<std::uintptr_t>(line));
    const auto target = std::clamp(ls + std::max(0, column_1based - 1), ls, le);
    send(SCI_ENSUREVISIBLEENFORCEPOLICY, static_cast<std::uintptr_t>(line));
    send(SCI_GOTOPOS, static_cast<std::uintptr_t>(target));
    send(SCI_SCROLLCARET);
    focusEditor();
#else
    (void)line_1based;
    (void)column_1based;
#endif
}

void AvsScintillaEditor::toggleCommentSelection() {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return;
    }
    const auto ss = static_cast<std::uintptr_t>(send(SCI_GETSELECTIONSTART));
    const auto se = static_cast<std::uintptr_t>(send(SCI_GETSELECTIONEND));
    const int first = static_cast<int>(send(SCI_LINEFROMPOSITION, ss));
    int last = static_cast<int>(send(SCI_LINEFROMPOSITION, se));
    if (last > first &&
        se == static_cast<std::uintptr_t>(
                  send(SCI_POSITIONFROMLINE, static_cast<std::uintptr_t>(last)))) {
        --last;
    }

    send(SCI_BEGINUNDOACTION);
    for (int line = first; line <= last; ++line) {
        const auto ls = static_cast<std::uintptr_t>(
            send(SCI_POSITIONFROMLINE, static_cast<std::uintptr_t>(line)));
        const auto indent = static_cast<std::uintptr_t>(
            send(SCI_GETLINEINDENTPOSITION, static_cast<std::uintptr_t>(line)));
        if (send(SCI_GETCHARAT, indent) == '#') {
            const int del_len = (send(SCI_GETCHARAT, indent + 1) == ' ') ? 2 : 1;
            send(SCI_DELETERANGE, indent, del_len);
        } else {
            send(SCI_INSERTTEXT, ls, reinterpret_cast<std::intptr_t>("# "));
        }
    }
    send(SCI_ENDUNDOACTION);
#endif
}

void AvsScintillaEditor::adjustZoom(int delta) {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return;
    }
    const int cur = static_cast<int>(send(SCI_GETZOOM));
    send(SCI_SETZOOM, static_cast<std::uintptr_t>(std::clamp(cur + delta, -6, 16)));
    updateLineNumberMarginWidth();
#else
    (void)delta;
#endif
}

void AvsScintillaEditor::resetZoom() {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return;
    }
    send(SCI_SETZOOM, 0);
    updateLineNumberMarginWidth();
#endif
}

void AvsScintillaEditor::setCatalogFunctions(const std::vector<avs::FunctionSignature>& signatures) {
    lexer_.setCatalogFunctions(signatures);
#ifdef _WIN32
    applyRestyle();
#endif
}

void AvsScintillaEditor::applyTheme(AppTheme theme) {
    theme_ = theme;
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return;
    }
    applyScintillaPalette(sci_hwnd_, theme, devicePixelRatioF(), &editor_settings_);
    applyRestyle();
#endif
}

void AvsScintillaEditor::applyEditorSettings(const engine::EditorSettings& settings) {
    editor_settings_ = settings;
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return;
    }
    applyScintillaPalette(sci_hwnd_, theme_, devicePixelRatioF(), &editor_settings_);
    applyRestyle();
#endif
}

void AvsScintillaEditor::setErrorSquiggle(int line_1based, int column_1based,
                                          const QString& message) {
    error_line_1based_ = line_1based;
    error_message_ = message;
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return;
    }
    send(SCI_MARKERDELETEALL, kMarkerError);
    send(SCI_SETINDICATORCURRENT, kIndicatorError);
    send(SCI_INDICATORCLEARRANGE, 0, send(SCI_GETTEXTLENGTH));
    if (line_1based <= 0) {
        return;
    }
    const int line = line_1based - 1;
    send(SCI_MARKERADD, static_cast<std::uintptr_t>(line), kMarkerError);
    const auto ls = send(SCI_POSITIONFROMLINE, static_cast<std::uintptr_t>(line));
    const auto le = send(SCI_GETLINEENDPOSITION, static_cast<std::uintptr_t>(line));
    const auto start = (column_1based > 0) ? std::clamp(ls + column_1based - 1, ls, le) : ls;
    send(SCI_SETINDICATORCURRENT, kIndicatorError);
    send(SCI_INDICATORFILLRANGE, static_cast<std::uintptr_t>(start),
         std::max<std::intptr_t>(1, le - start));
#else
    (void)column_1based;
#endif
}

void AvsScintillaEditor::clearErrorSquiggle() {
    error_line_1based_ = 0;
    error_message_.clear();
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return;
    }
    send(SCI_MARKERDELETEALL, kMarkerError);
    send(SCI_SETINDICATORCURRENT, kIndicatorError);
    send(SCI_INDICATORCLEARRANGE, 0, send(SCI_GETTEXTLENGTH));
#endif
}

int AvsScintillaEditor::lineForByteOffset(std::size_t byte_offset) const noexcept {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return 1;
    }
    return static_cast<int>(send(SCI_LINEFROMPOSITION, byte_offset)) + 1;
#else
    (void)byte_offset;
    return 1;
#endif
}

void AvsScintillaEditor::setLinkIndicator(std::size_t start, std::size_t end) {
    if (end <= start) {
        clearLinkIndicator();
        return;
    }
    if (has_link_indicator_ && link_start_ == start && link_end_ == end) {
        return;
    }
#ifdef _WIN32
    if (sci_hwnd_ != nullptr) {
        send(SCI_SETINDICATORCURRENT, kIndicatorLink);
        send(SCI_INDICATORCLEARRANGE, 0, send(SCI_GETTEXTLENGTH));
        send(SCI_INDICATORFILLRANGE, start, static_cast<std::intptr_t>(end - start));
    }
#endif
    has_link_indicator_ = true;
    link_start_ = start;
    link_end_ = end;
}

void AvsScintillaEditor::clearLinkIndicator() {
    if (!has_link_indicator_) {
        return;
    }
#ifdef _WIN32
    if (sci_hwnd_ != nullptr) {
        send(SCI_SETINDICATORCURRENT, kIndicatorLink);
        send(SCI_INDICATORCLEARRANGE, 0, send(SCI_GETTEXTLENGTH));
    }
#endif
    has_link_indicator_ = false;
    link_start_ = 0;
    link_end_ = 0;
}

QPoint AvsScintillaEditor::pointGlobalTopForOffset(std::size_t byte_offset) const {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return mapToGlobal(QPoint(12, 0));
    }
    const auto pos = static_cast<std::intptr_t>(byte_offset);
    const int x = static_cast<int>(send(SCI_POINTXFROMPOSITION, 0, pos));
    const int y = static_cast<int>(send(SCI_POINTYFROMPOSITION, 0, pos));
    const double dpr = devicePixelRatioF();
    return mapToGlobal(QPoint(static_cast<int>(std::lround(x / dpr)),
                              static_cast<int>(std::lround((y - 3) / dpr))));
#else
    (void)byte_offset;
    return {};
#endif
}

QPoint AvsScintillaEditor::pointGlobalBottomForOffset(std::size_t byte_offset) const {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return mapToGlobal(QPoint(12, 24));
    }
    const auto pos = static_cast<std::intptr_t>(byte_offset);
    const int x = static_cast<int>(send(SCI_POINTXFROMPOSITION, 0, pos));
    const int y = static_cast<int>(send(SCI_POINTYFROMPOSITION, 0, pos));
    const int lh = static_cast<int>(send(
        SCI_TEXTHEIGHT, static_cast<std::uintptr_t>(send(SCI_LINEFROMPOSITION, byte_offset))));
    const double dpr = devicePixelRatioF();
    return mapToGlobal(QPoint(static_cast<int>(std::lround(x / dpr)),
                              static_cast<int>(std::lround((y + lh + 3) / dpr))));
#else
    (void)byte_offset;
    return {};
#endif
}

QPoint AvsScintillaEditor::caretGlobalBottom() const {
    return pointGlobalBottomForOffset(cursorByteOffset());
}

QPoint AvsScintillaEditor::caretGlobalTop() const {
    return pointGlobalTopForOffset(cursorByteOffset());
}

bool AvsScintillaEditor::isCaretInViewport() const noexcept {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr) {
        return false;
    }
    const auto pos = send(SCI_GETCURRENTPOS);
    const int x = static_cast<int>(send(SCI_POINTXFROMPOSITION, 0, pos));
    const int y = static_cast<int>(send(SCI_POINTYFROMPOSITION, 0, pos));
    const double dpr = devicePixelRatioF();
    const int lx = static_cast<int>(std::lround(x / dpr));
    const int ly = static_cast<int>(std::lround(y / dpr));
    return lx >= 0 && lx <= width() && ly >= 0 && ly <= height();
#else
    return false;
#endif
}

void AvsScintillaEditor::undo() {
#ifdef _WIN32
    send(SCI_UNDO);
#endif
}

void* AvsScintillaEditor::nativeScintillaHwnd() const noexcept {
#ifdef _WIN32
    return sci_hwnd_;
#else
    return nullptr;
#endif
}

void AvsScintillaEditor::focusEditor() {
#ifdef _WIN32
    QWidget::setFocus(Qt::OtherFocusReason);
    if (sci_hwnd_ != nullptr) {
        SetFocus(sci_hwnd_);
    }
#endif
}

bool AvsScintillaEditor::hasEditorFocus() const noexcept {
#ifdef _WIN32
    return sci_hwnd_ != nullptr && GetFocus() == sci_hwnd_;
#else
    return hasFocus();
#endif
}

void AvsScintillaEditor::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
#ifdef _WIN32
    ensureCreated();
#endif
}

void AvsScintillaEditor::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
#ifdef _WIN32
    ensureCreated();
    if (sci_hwnd_ != nullptr) {
        const double dpr = devicePixelRatioF();
        const int pw = std::max(1, static_cast<int>(std::lround(width() * dpr)));
        const int ph = std::max(1, static_cast<int>(std::lround(height() * dpr)));
        MoveWindow(sci_hwnd_, 0, 0, pw, ph, TRUE);
    }
#endif
}

void AvsScintillaEditor::focusInEvent(QFocusEvent* event) {
    QWidget::focusInEvent(event);
#ifdef _WIN32
    if (sci_hwnd_ != nullptr && GetFocus() != sci_hwnd_) {
        SetFocus(sci_hwnd_);
    }
#endif
}

void AvsScintillaEditor::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData() != nullptr && event->mimeData()->hasUrls()) {
        for (const QUrl& url : event->mimeData()->urls()) {
            if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile()) {
                event->acceptProposedAction();
                return;
            }
        }
    }
    QWidget::dragEnterEvent(event);
}

void AvsScintillaEditor::dropEvent(QDropEvent* event) {
    if (event->mimeData() != nullptr && event->mimeData()->hasUrls()) {
        QStringList paths;
        for (const QUrl& url : event->mimeData()->urls()) {
            if (url.isLocalFile()) {
                const QString local = url.toLocalFile();
                if (QFileInfo(local).isFile()) {
                    paths.push_back(local);
                }
            }
        }
        if (!paths.isEmpty()) {
            event->acceptProposedAction();
            emit filesDropped(paths, byteOffsetAtPoint(event->position().toPoint()));
            return;
        }
    }
    QWidget::dropEvent(event);
}

bool AvsScintillaEditor::nativeEvent(const QByteArray& eventType, void* message, qintptr* result) {
#ifdef _WIN32
    if (eventType == "windows_generic_MSG" && message != nullptr) {
        const auto* msg = static_cast<const MSG*>(message);
        if (msg->message == WM_NOTIFY && msg->lParam != 0) {
            const auto* scn = reinterpret_cast<const SCNotification*>(msg->lParam);
            if (scn->nmhdr.hwndFrom == sci_hwnd_) {
                switch (scn->nmhdr.code) {
                    case SCN_MODIFIED:
                        if ((scn->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) != 0) {
                            applyRestyle();
                            if (!suppress_text_changed_) {
                                emit textChanged();
                                emit documentModified((scn->modificationType & SC_MOD_DELETETEXT) != 0);
                            }
                        }
                        break;
                    case SCN_CHARADDED:
                        if (scn->ch > 0 && scn->ch < 128) {
                            emit charAdded(static_cast<char>(scn->ch));
                        }
                        break;
                    case SCN_UPDATEUI:
                        updateBraceMatch();
                        if ((scn->updated & (SC_UPDATE_SELECTION | SC_UPDATE_CONTENT)) != 0) {
                            emit cursorMoved(cursorByteOffset());
                        }
                        break;
                    case SCN_DWELLSTART:
                        if (scn->position >= 0) {
                            const auto off = static_cast<std::size_t>(scn->position);
                            emit hoverDwellStarted(off, pointGlobalTopForOffset(off),
                                                   pointGlobalBottomForOffset(off));
                        }
                        break;
                    case SCN_DWELLEND:
                        emit hoverDwellEnded();
                        break;
                    default: break;
                }
                if (result != nullptr) {
                    *result = 0;
                }
                return true;
            }
        }
    }
#endif
    return QWidget::nativeEvent(eventType, message, result);
}

}  // namespace avsprism::ui
