set(AVSPRISM_SCINTILLA_TAG "570" CACHE STRING "Pinned Scintilla 5 archive tag (e.g. 570 = 5.7.0)")
set(AVSPRISM_SCINTILLA_DIR "" CACHE PATH "Optional local path to extracted scintilla source root")

if(AVSPRISM_SCINTILLA_DIR STREQUAL "")
    set(_sci_cache_dir "${CMAKE_SOURCE_DIR}/build/_cache")
    set(_sci_archive "${_sci_cache_dir}/scintilla${AVSPRISM_SCINTILLA_TAG}.tgz")
    set(_sci_extract_dir "${CMAKE_BINARY_DIR}/_deps/scintilla-src")
    set(_sci_root "${_sci_extract_dir}/scintilla")

    if(NOT EXISTS "${_sci_root}/include/Scintilla.h")
        file(MAKE_DIRECTORY "${_sci_cache_dir}")
        if(NOT EXISTS "${_sci_archive}")
            set(_sci_urls
                "https://www.scintilla.org/scintilla${AVSPRISM_SCINTILLA_TAG}.tgz"
                "https://downloads.sourceforge.net/project/scintilla/scintilla/5.7.0/scintilla${AVSPRISM_SCINTILLA_TAG}.tgz"
                "https://www.scintilla.org/scintilla${AVSPRISM_SCINTILLA_TAG}.tgz"
            )
            set(_sci_ok FALSE)
            set(_sci_last_msg "unknown error")
            foreach(_sci_url IN LISTS _sci_urls)
                message(STATUS "Downloading Scintilla ${_sci_url}")
                file(
                    DOWNLOAD "${_sci_url}" "${_sci_archive}"
                    STATUS _sci_dl_status
                    INACTIVITY_TIMEOUT 30
                    TIMEOUT 90
                    SHOW_PROGRESS
                )
                list(GET _sci_dl_status 0 _sci_dl_code)
                if(_sci_dl_code EQUAL 0)
                    set(_sci_ok TRUE)
                    break()
                endif()
                file(REMOVE "${_sci_archive}")
                list(GET _sci_dl_status 1 _sci_last_msg)
                message(WARNING "Scintilla download failed (${_sci_url}): ${_sci_last_msg}")
            endforeach()
            if(NOT _sci_ok)
                message(FATAL_ERROR "Failed to download Scintilla from all mirrors: ${_sci_last_msg}")
            endif()
        endif()

        file(MAKE_DIRECTORY "${_sci_extract_dir}")
        file(
            ARCHIVE_EXTRACT
            INPUT "${_sci_archive}"
            DESTINATION "${_sci_extract_dir}"
        )
    endif()
    set(AVSPRISM_SCINTILLA_DIR "${_sci_root}")
endif()

set(_sci_core_sources
    "${AVSPRISM_SCINTILLA_DIR}/src/AutoComplete.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/CallTip.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/CaseConvert.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/CaseFolder.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/CellBuffer.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/ChangeHistory.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/CharClassify.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/CharacterCategoryMap.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/CharacterType.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/ContractionState.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/DBCS.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/Decoration.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/Document.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/EditModel.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/EditView.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/Editor.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/Geometry.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/Indicator.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/KeyMap.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/LineMarker.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/MarginView.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/PerLine.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/PositionCache.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/RESearch.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/RunStyles.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/ScintillaBase.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/Selection.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/Style.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/UniConversion.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/UndoHistory.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/UniqueString.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/ViewStyle.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/src/XPM.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/win32/HanjaDic.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/win32/ListBox.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/win32/PlatWin.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/win32/ScintillaWin.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/win32/SurfaceD2D.cxx"
    "${AVSPRISM_SCINTILLA_DIR}/win32/SurfaceGDI.cxx"
)

add_library(avsprism_scintilla5 STATIC ${_sci_core_sources})
add_library(AvsPrism::Scintilla5 ALIAS avsprism_scintilla5)

target_include_directories(avsprism_scintilla5
    SYSTEM PUBLIC
        "${AVSPRISM_SCINTILLA_DIR}/include"
    PRIVATE
        "${AVSPRISM_SCINTILLA_DIR}/src"
        "${AVSPRISM_SCINTILLA_DIR}/win32"
)

target_compile_definitions(avsprism_scintilla5
    PRIVATE
        STATIC_BUILD=1
        SCI_LEXER=0
        UNICODE
        _UNICODE
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    target_compile_options(avsprism_scintilla5 PRIVATE /W0 /EHsc /utf-8 /MP)
endif()

target_link_libraries(avsprism_scintilla5
    PUBLIC
        user32
        gdi32
        imm32
        ole32
        oleaut32
        advapi32
        msimg32
        uxtheme
        comctl32
)
