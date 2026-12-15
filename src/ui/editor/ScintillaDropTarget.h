#pragma once

#ifdef _WIN32

#include <QStringList>

#include <atomic>
#include <cstddef>
#include <functional>
#include <string>

#include <oleidl.h>
#include <windows.h>

namespace avsprism::ui {

// Win32 OLE IDropTarget installed on the native Scintilla HWND so Windows Explorer file drops
// (CF_HDROP) are accepted with live caret preview while keeping Unicode text drag-and-drop working.
class ScintillaDropTarget final : public IDropTarget {
public:
    using FilesDroppedCallback = std::function<void(const QStringList& paths, std::size_t offset)>;

    ScintillaDropTarget(HWND sci_hwnd, FilesDroppedCallback on_files_dropped);

    void detach() noexcept;

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // IDropTarget
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD key_state, POINTL pt,
                                        DWORD* effect) override;
    HRESULT STDMETHODCALLTYPE DragOver(DWORD key_state, POINTL pt, DWORD* effect) override;
    HRESULT STDMETHODCALLTYPE DragLeave() override;
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD key_state, POINTL pt,
                                   DWORD* effect) override;

private:
    ~ScintillaDropTarget() = default;

    enum class DragPayload : unsigned char {
        None = 0,
        Files,
        UnicodeText,
    };

    [[nodiscard]] std::size_t positionFromScreenPoint(POINTL pt) const noexcept;
    void previewDropCaret(POINTL pt) noexcept;
    void restoreSavedSelection() noexcept;
    [[nodiscard]] static bool hasFormat(IDataObject* data, CLIPFORMAT cf) noexcept;
    [[nodiscard]] static QStringList extractFiles(IDataObject* data);
    [[nodiscard]] static std::string extractUtf8Text(IDataObject* data);

    std::atomic<ULONG> ref_count_{1};
    HWND sci_hwnd_ = nullptr;
    FilesDroppedCallback on_files_dropped_;
    DragPayload payload_ = DragPayload::None;
    bool has_saved_selection_ = false;
    std::intptr_t saved_anchor_ = 0;
    std::intptr_t saved_caret_ = 0;
};

}  // namespace avsprism::ui

#endif  // _WIN32
