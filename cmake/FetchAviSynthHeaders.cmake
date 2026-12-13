set(AVSPRISM_AVISYNTH_VERSION "3.7.6" CACHE STRING "Pinned AviSynth+ header release tag")
set(AVSPRISM_AVISYNTH_INCLUDE_DIR "" CACHE PATH "Optional local path to AviSynth+ avs_core/include")

if(AVSPRISM_AVISYNTH_INCLUDE_DIR STREQUAL "")
    set(_avs_cache_dir "${CMAKE_SOURCE_DIR}/build/_cache")
    set(_avs_archive "${_avs_cache_dir}/AviSynthPlus-v${AVSPRISM_AVISYNTH_VERSION}.tar.gz")
    set(_avs_extract_dir "${CMAKE_BINARY_DIR}/_deps/avisynthplus-src")
    set(_avs_inc_dir "${_avs_extract_dir}/AviSynthPlus-${AVSPRISM_AVISYNTH_VERSION}/avs_core/include")

    if(NOT EXISTS "${_avs_inc_dir}/avisynth_c_loader.h")
        file(MAKE_DIRECTORY "${_avs_cache_dir}")
        if(NOT EXISTS "${_avs_archive}")
            set(_avs_url "https://github.com/AviSynth/AviSynthPlus/archive/refs/tags/v${AVSPRISM_AVISYNTH_VERSION}.tar.gz")
            message(STATUS "Downloading AviSynth+ v${AVSPRISM_AVISYNTH_VERSION} headers from ${_avs_url}")
            file(
                DOWNLOAD "${_avs_url}" "${_avs_archive}"
                STATUS _avs_dl_status
                SHOW_PROGRESS
            )
            list(GET _avs_dl_status 0 _avs_dl_code)
            if(NOT _avs_dl_code EQUAL 0)
                file(REMOVE "${_avs_archive}")
                list(GET _avs_dl_status 1 _avs_dl_msg)
                message(FATAL_ERROR "Failed to download AviSynth+ headers: ${_avs_dl_msg}")
            endif()
        endif()

        file(MAKE_DIRECTORY "${_avs_extract_dir}")
        file(
            ARCHIVE_EXTRACT
            INPUT "${_avs_archive}"
            DESTINATION "${_avs_extract_dir}"
            PATTERNS "AviSynthPlus-${AVSPRISM_AVISYNTH_VERSION}/avs_core/include/*"
        )
    endif()

    set(AVSPRISM_AVISYNTH_INCLUDE_DIR "${_avs_inc_dir}")
endif()

if(NOT EXISTS "${AVSPRISM_AVISYNTH_INCLUDE_DIR}/avisynth_c.h" OR
   NOT EXISTS "${AVSPRISM_AVISYNTH_INCLUDE_DIR}/avisynth_c_loader.h")
    message(FATAL_ERROR
        "AviSynth+ headers not found in '${AVSPRISM_AVISYNTH_INCLUDE_DIR}'. "
        "Expected avisynth_c.h and avisynth_c_loader.h."
    )
endif()

add_library(avsprism_avisynth_headers INTERFACE)
add_library(AvsPrism::AviSynthHeaders ALIAS avsprism_avisynth_headers)
target_include_directories(avsprism_avisynth_headers SYSTEM INTERFACE "${AVSPRISM_AVISYNTH_INCLUDE_DIR}")
