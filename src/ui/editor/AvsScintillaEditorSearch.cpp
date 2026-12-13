#include "ui/editor/AvsScintillaEditor.h"

#include <algorithm>

#ifdef _WIN32
#include <Scintilla.h>
#endif

namespace avsprism::ui {

#ifdef _WIN32
namespace {

int buildSearchFlags(bool match_case, bool whole_word, bool regex) noexcept {
    int flags = 0;
    if (match_case) {
        flags |= SCFIND_MATCHCASE;
    }
    if (whole_word) {
        flags |= SCFIND_WHOLEWORD;
    }
    if (regex) {
        flags |= SCFIND_REGEXP | SCFIND_CXX11REGEX;
    }
    return flags;
}

}  // namespace
#endif

bool AvsScintillaEditor::findNext(const QString& query, bool match_case, bool whole_word,
                                  bool regex, bool backwards) {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr || query.isEmpty()) {
        return false;
    }
    const QByteArray q = query.toUtf8();
    send(SCI_SETSEARCHFLAGS, static_cast<std::uintptr_t>(buildSearchFlags(match_case, whole_word, regex)));

    const auto doc_len = send(SCI_GETTEXTLENGTH);
    const auto start_pos = backwards ? send(SCI_GETSELECTIONSTART) : send(SCI_GETSELECTIONEND);

    const auto search_range = [&](std::intptr_t a, std::intptr_t b) -> std::intptr_t {
        send(SCI_SETTARGETSTART, static_cast<std::uintptr_t>(a));
        send(SCI_SETTARGETEND, static_cast<std::uintptr_t>(b));
        return send(SCI_SEARCHINTARGET, static_cast<std::uintptr_t>(q.size()),
                    reinterpret_cast<std::intptr_t>(q.constData()));
    };

    std::intptr_t found = backwards ? search_range(start_pos, 0) : search_range(start_pos, doc_len);
    if (found < 0) {
        found = backwards ? search_range(doc_len, 0) : search_range(0, doc_len);
    }
    if (found >= 0) {
        const auto ts = send(SCI_GETTARGETSTART);
        const auto te = send(SCI_GETTARGETEND);
        send(SCI_SETSEL, static_cast<std::uintptr_t>(ts), te);
        send(SCI_SCROLLCARET);
        return true;
    }
#else
    (void)query;
    (void)match_case;
    (void)whole_word;
    (void)regex;
    (void)backwards;
#endif
    return false;
}

bool AvsScintillaEditor::replaceCurrent(const QString& query, const QString& replacement,
                                        bool match_case, bool whole_word, bool regex) {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr || query.isEmpty()) {
        return false;
    }
    const auto ss = send(SCI_GETSELECTIONSTART);
    const auto se = send(SCI_GETSELECTIONEND);
    if (se > ss) {
        const QByteArray q = query.toUtf8();
        send(SCI_SETSEARCHFLAGS,
             static_cast<std::uintptr_t>(buildSearchFlags(match_case, whole_word, regex)));
        send(SCI_SETTARGETSTART, static_cast<std::uintptr_t>(ss));
        send(SCI_SETTARGETEND, static_cast<std::uintptr_t>(se));
        const auto matched = send(SCI_SEARCHINTARGET, static_cast<std::uintptr_t>(q.size()),
                                  reinterpret_cast<std::intptr_t>(q.constData()));
        if (matched == ss && send(SCI_GETTARGETEND) == se) {
            const QByteArray r = replacement.toUtf8();
            send(SCI_SETTARGETSTART, static_cast<std::uintptr_t>(ss));
            send(SCI_SETTARGETEND, static_cast<std::uintptr_t>(se));
            const auto rep_len =
                send(regex ? SCI_REPLACETARGETRE : SCI_REPLACETARGET,
                     static_cast<std::uintptr_t>(r.size()),
                     reinterpret_cast<std::intptr_t>(r.constData()));
            send(SCI_GOTOPOS, static_cast<std::uintptr_t>(ss + rep_len));
        }
    }
    return findNext(query, match_case, whole_word, regex, false);
#else
    (void)query;
    (void)replacement;
    (void)match_case;
    (void)whole_word;
    (void)regex;
    return false;
#endif
}

int AvsScintillaEditor::replaceAll(const QString& query, const QString& replacement,
                                   bool match_case, bool whole_word, bool regex) {
#ifdef _WIN32
    if (sci_hwnd_ == nullptr || query.isEmpty()) {
        return 0;
    }
    const QByteArray q = query.toUtf8();
    const QByteArray r = replacement.toUtf8();
    send(SCI_SETSEARCHFLAGS, static_cast<std::uintptr_t>(buildSearchFlags(match_case, whole_word, regex)));

    int count = 0;
    std::intptr_t pos = 0;
    send(SCI_BEGINUNDOACTION);
    while (pos <= send(SCI_GETTEXTLENGTH)) {
        const auto doc_len = send(SCI_GETTEXTLENGTH);
        send(SCI_SETTARGETSTART, static_cast<std::uintptr_t>(pos));
        send(SCI_SETTARGETEND, static_cast<std::uintptr_t>(doc_len));
        const auto found = send(SCI_SEARCHINTARGET, static_cast<std::uintptr_t>(q.size()),
                                reinterpret_cast<std::intptr_t>(q.constData()));
        if (found < 0) {
            break;
        }
        const auto rep_len =
            send(regex ? SCI_REPLACETARGETRE : SCI_REPLACETARGET,
                 static_cast<std::uintptr_t>(r.size()),
                 reinterpret_cast<std::intptr_t>(r.constData()));
        pos = found + std::max<std::intptr_t>(1, rep_len);
        ++count;
    }
    send(SCI_ENDUNDOACTION);
    return count;
#else
    (void)query;
    (void)replacement;
    (void)match_case;
    (void)whole_word;
    (void)regex;
    return 0;
#endif
}

}  // namespace avsprism::ui
