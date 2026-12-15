#include "ui/editor/ScintillaDropTarget.h"

#ifdef _WIN32

#include <QFileInfo>
#include <QString>

#include <Scintilla.h>
#include <shellapi.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace avsprism::ui {

ScintillaDropTarget::ScintillaDropTarget(HWND sci_hwnd, FilesDroppedCallback on_files_dropped)
    : sci_hwnd_(sci_hwnd), on_files_dropped_(std::move(on_files_dropped)) {}

void ScintillaDropTarget::detach() noexcept {
    sci_hwnd_ = nullptr;
    on_files_dropped_ = {};
}

HRESULT STDMETHODCALLTYPE ScintillaDropTarget::QueryInterface(REFIID riid, void** ppv) {
    if (ppv == nullptr) {
        return E_POINTER;
    }
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDropTarget)) {
        *ppv = static_cast<IDropTarget*>(this);
        AddRef();
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE ScintillaDropTarget::AddRef() {
    return ref_count_.fetch_add(1, std::memory_order_relaxed) + 1;
}

ULONG STDMETHODCALLTYPE ScintillaDropTarget::Release() {
    const ULONG next = ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) {
        delete this;
    }
    return next;
}

bool ScintillaDropTarget::hasFormat(IDataObject* data, CLIPFORMAT cf) noexcept {
    if (data == nullptr) {
        return false;
    }
    FORMATETC fmt{cf, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    return data->QueryGetData(&fmt) == S_OK;
}

QStringList ScintillaDropTarget::extractFiles(IDataObject* data) {
    QStringList out;
    if (data == nullptr) {
        return out;
    }
    FORMATETC fmt{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM med{};
    if (FAILED(data->GetData(&fmt, &med))) {
        return out;
    }
    if (auto* hdrop = static_cast<HDROP>(med.hGlobal)) {
        const UINT count = DragQueryFileW(hdrop, 0xFFFFFFFFu, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            const UINT len = DragQueryFileW(hdrop, i, nullptr, 0);
            if (len == 0) {
                continue;
            }
            std::wstring buf(len + 1, L'\0');
            if (DragQueryFileW(hdrop, i, buf.data(), len + 1) > 0) {
                buf.resize(len);
                const QString path = QString::fromStdWString(buf);
                if (QFileInfo(path).isFile()) {
                    out.push_back(path);
                }
            }
        }
    }
    ReleaseStgMedium(&med);
    return out;
}

std::string ScintillaDropTarget::extractUtf8Text(IDataObject* data) {
    if (data == nullptr) {
        return {};
    }
    FORMATETC fmt{CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM med{};
    if (FAILED(data->GetData(&fmt, &med))) {
        return {};
    }
    std::string utf8;
    if (med.hGlobal != nullptr) {
        if (const auto* wide = static_cast<const wchar_t*>(GlobalLock(med.hGlobal))) {
            const QByteArray bytes = QString::fromWCharArray(wide).toUtf8();
            utf8.assign(bytes.constData(), static_cast<std::size_t>(bytes.size()));
            GlobalUnlock(med.hGlobal);
        }
    }
    ReleaseStgMedium(&med);
    return utf8;
}

std::size_t ScintillaDropTarget::positionFromScreenPoint(POINTL pt) const noexcept {
    if (sci_hwnd_ == nullptr) {
        return 0;
    }
    POINT cpt{pt.x, pt.y};
    ScreenToClient(sci_hwnd_, &cpt);
    const auto pos = static_cast<std::intptr_t>(SendMessageW(
        sci_hwnd_, SCI_POSITIONFROMPOINT, static_cast<WPARAM>(cpt.x), static_cast<LPARAM>(cpt.y)));
    return static_cast<std::size_t>(std::max<std::intptr_t>(0, pos));
}

void ScintillaDropTarget::previewDropCaret(POINTL pt) noexcept {
    if (sci_hwnd_ == nullptr) {
        return;
    }
    const std::size_t pos = positionFromScreenPoint(pt);
    SendMessageW(sci_hwnd_, SCI_SETEMPTYSELECTION, static_cast<WPARAM>(pos), 0);
}

void ScintillaDropTarget::restoreSavedSelection() noexcept {
    if (sci_hwnd_ != nullptr && has_saved_selection_) {
        SendMessageW(sci_hwnd_, SCI_SETSEL, static_cast<WPARAM>(saved_anchor_),
                     static_cast<LPARAM>(saved_caret_));
    }
    has_saved_selection_ = false;
}

HRESULT STDMETHODCALLTYPE ScintillaDropTarget::DragEnter(IDataObject* data, DWORD key_state,
                                                         POINTL pt, DWORD* effect) {
    if (effect == nullptr) {
        return E_POINTER;
    }
    payload_ = DragPayload::None;
    has_saved_selection_ = false;

    if (sci_hwnd_ == nullptr || data == nullptr) {
        *effect = DROPEFFECT_NONE;
        return S_OK;
    }
    if (hasFormat(data, CF_HDROP)) {
        payload_ = DragPayload::Files;
        saved_anchor_ = static_cast<std::intptr_t>(SendMessageW(sci_hwnd_, SCI_GETANCHOR, 0, 0));
        saved_caret_ = static_cast<std::intptr_t>(SendMessageW(sci_hwnd_, SCI_GETCURRENTPOS, 0, 0));
        has_saved_selection_ = true;
        previewDropCaret(pt);
        *effect = DROPEFFECT_COPY;
        return S_OK;
    }
    if (hasFormat(data, CF_UNICODETEXT) && SendMessageW(sci_hwnd_, SCI_GETREADONLY, 0, 0) == 0) {
        payload_ = DragPayload::UnicodeText;
        saved_anchor_ = static_cast<std::intptr_t>(SendMessageW(sci_hwnd_, SCI_GETANCHOR, 0, 0));
        saved_caret_ = static_cast<std::intptr_t>(SendMessageW(sci_hwnd_, SCI_GETCURRENTPOS, 0, 0));
        has_saved_selection_ = true;
        previewDropCaret(pt);
        *effect = ((key_state & MK_CONTROL) != 0) ? DROPEFFECT_COPY : DROPEFFECT_MOVE;
        return S_OK;
    }
    *effect = DROPEFFECT_NONE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE ScintillaDropTarget::DragOver(DWORD key_state, POINTL pt, DWORD* effect) {
    if (effect == nullptr) {
        return E_POINTER;
    }
    if (sci_hwnd_ == nullptr || payload_ == DragPayload::None) {
        *effect = DROPEFFECT_NONE;
        return S_OK;
    }
    previewDropCaret(pt);
    if (payload_ == DragPayload::Files) {
        *effect = DROPEFFECT_COPY;
    } else {
        *effect = ((key_state & MK_CONTROL) != 0) ? DROPEFFECT_COPY : DROPEFFECT_MOVE;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE ScintillaDropTarget::DragLeave() {
    restoreSavedSelection();
    payload_ = DragPayload::None;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE ScintillaDropTarget::Drop(IDataObject* data, DWORD key_state, POINTL pt,
                                                    DWORD* effect) {
    if (effect == nullptr) {
        return E_POINTER;
    }
    const DragPayload active = payload_;
    payload_ = DragPayload::None;
    has_saved_selection_ = false;

    if (sci_hwnd_ == nullptr || data == nullptr || active == DragPayload::None) {
        *effect = DROPEFFECT_NONE;
        return S_OK;
    }

    const std::size_t drop_offset = positionFromScreenPoint(pt);

    if (active == DragPayload::Files) {
        const QStringList paths = extractFiles(data);
        if (paths.isEmpty()) {
            *effect = DROPEFFECT_NONE;
            return S_OK;
        }
        *effect = DROPEFFECT_COPY;
        if (on_files_dropped_) {
            on_files_dropped_(paths, drop_offset);
        }
        return S_OK;
    }

    if (active == DragPayload::UnicodeText) {
        const std::string utf8 = extractUtf8Text(data);
        if (utf8.empty()) {
            *effect = DROPEFFECT_NONE;
            return S_OK;
        }
        SendMessageW(sci_hwnd_, SCI_BEGINUNDOACTION, 0, 0);
        SendMessageW(sci_hwnd_, SCI_SETTARGETSTART, static_cast<WPARAM>(drop_offset), 0);
        SendMessageW(sci_hwnd_, SCI_SETTARGETEND, static_cast<WPARAM>(drop_offset), 0);
        SendMessageW(sci_hwnd_, SCI_REPLACETARGET, static_cast<WPARAM>(utf8.size()),
                     reinterpret_cast<LPARAM>(utf8.c_str()));
        SendMessageW(sci_hwnd_, SCI_SETSEL, static_cast<WPARAM>(drop_offset),
                     static_cast<LPARAM>(drop_offset + utf8.size()));
        SendMessageW(sci_hwnd_, SCI_ENDUNDOACTION, 0, 0);
        *effect = ((key_state & MK_CONTROL) != 0) ? DROPEFFECT_COPY : DROPEFFECT_MOVE;
        return S_OK;
    }

    *effect = DROPEFFECT_NONE;
    return S_OK;
}

}  // namespace avsprism::ui

#endif  // _WIN32
