include(FetchContent)

set(AVSPRISM_CATCH2_VERSION "3.16.1" CACHE STRING "Pinned Catch2 v3 release tag")
set(_catch2_cache_dir "${CMAKE_SOURCE_DIR}/build/_cache")
set(_catch2_archive "${_catch2_cache_dir}/Catch2-v${AVSPRISM_CATCH2_VERSION}.tar.gz")

if(EXISTS "${_catch2_archive}")
    set(_catch2_url "${_catch2_archive}")
else()
    set(_catch2_url "https://github.com/catchorg/Catch2/archive/refs/tags/v${AVSPRISM_CATCH2_VERSION}.tar.gz")
endif()

FetchContent_Declare(
    Catch2
    URL "${_catch2_url}"
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)
