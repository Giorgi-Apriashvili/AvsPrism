set(AVSPRISM_LUA_VERSION "5.4.7" CACHE STRING "Pinned Lua 5.4 source release")
set(AVSPRISM_LUA_DIR "" CACHE PATH "Optional local path to extracted Lua source directory")

if(AVSPRISM_LUA_DIR STREQUAL "")
    set(_lua_cache_dir "${CMAKE_SOURCE_DIR}/build/_cache")
    set(_lua_archive "${_lua_cache_dir}/lua-${AVSPRISM_LUA_VERSION}.tar.gz")
    set(_lua_extract_dir "${CMAKE_BINARY_DIR}/_deps/lua-src")
    set(_lua_root "${_lua_extract_dir}/lua-${AVSPRISM_LUA_VERSION}")

    if(NOT EXISTS "${_lua_root}/src/lua.h")
        file(MAKE_DIRECTORY "${_lua_cache_dir}")
        if(NOT EXISTS "${_lua_archive}")
            set(_lua_url "https://www.lua.org/ftp/lua-${AVSPRISM_LUA_VERSION}.tar.gz")
            message(STATUS "Downloading Lua ${_lua_url}")
            file(
                DOWNLOAD "${_lua_url}" "${_lua_archive}"
                STATUS _lua_dl_status
                SHOW_PROGRESS
            )
            list(GET _lua_dl_status 0 _lua_dl_code)
            if(NOT _lua_dl_code EQUAL 0)
                file(REMOVE "${_lua_archive}")
                list(GET _lua_dl_status 1 _lua_dl_msg)
                message(FATAL_ERROR "Failed to download Lua: ${_lua_dl_msg}")
            endif()
        endif()

        file(MAKE_DIRECTORY "${_lua_extract_dir}")
        file(
            ARCHIVE_EXTRACT
            INPUT "${_lua_archive}"
            DESTINATION "${_lua_extract_dir}"
        )
    endif()
    set(AVSPRISM_LUA_DIR "${_lua_root}")
endif()

set(_lua_sources
    "${AVSPRISM_LUA_DIR}/src/lapi.c"
    "${AVSPRISM_LUA_DIR}/src/lauxlib.c"
    "${AVSPRISM_LUA_DIR}/src/lbaselib.c"
    "${AVSPRISM_LUA_DIR}/src/lcode.c"
    "${AVSPRISM_LUA_DIR}/src/lcorolib.c"
    "${AVSPRISM_LUA_DIR}/src/lctype.c"
    "${AVSPRISM_LUA_DIR}/src/ldblib.c"
    "${AVSPRISM_LUA_DIR}/src/ldebug.c"
    "${AVSPRISM_LUA_DIR}/src/ldo.c"
    "${AVSPRISM_LUA_DIR}/src/ldump.c"
    "${AVSPRISM_LUA_DIR}/src/lfunc.c"
    "${AVSPRISM_LUA_DIR}/src/lgc.c"
    "${AVSPRISM_LUA_DIR}/src/linit.c"
    "${AVSPRISM_LUA_DIR}/src/liolib.c"
    "${AVSPRISM_LUA_DIR}/src/llex.c"
    "${AVSPRISM_LUA_DIR}/src/lmathlib.c"
    "${AVSPRISM_LUA_DIR}/src/lmem.c"
    "${AVSPRISM_LUA_DIR}/src/loadlib.c"
    "${AVSPRISM_LUA_DIR}/src/lobject.c"
    "${AVSPRISM_LUA_DIR}/src/lopcodes.c"
    "${AVSPRISM_LUA_DIR}/src/loslib.c"
    "${AVSPRISM_LUA_DIR}/src/lparser.c"
    "${AVSPRISM_LUA_DIR}/src/lstate.c"
    "${AVSPRISM_LUA_DIR}/src/lstring.c"
    "${AVSPRISM_LUA_DIR}/src/lstrlib.c"
    "${AVSPRISM_LUA_DIR}/src/ltable.c"
    "${AVSPRISM_LUA_DIR}/src/ltablib.c"
    "${AVSPRISM_LUA_DIR}/src/ltm.c"
    "${AVSPRISM_LUA_DIR}/src/lundump.c"
    "${AVSPRISM_LUA_DIR}/src/lutf8lib.c"
    "${AVSPRISM_LUA_DIR}/src/lvm.c"
    "${AVSPRISM_LUA_DIR}/src/lzio.c"
)

add_library(avsprism_lua54 STATIC ${_lua_sources})
add_library(AvsPrism::Lua54 ALIAS avsprism_lua54)

target_include_directories(avsprism_lua54
    SYSTEM PUBLIC
        "${AVSPRISM_LUA_DIR}/src"
)

target_compile_definitions(avsprism_lua54
    PRIVATE
        _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    target_compile_options(avsprism_lua54 PRIVATE /W0 /MP)
endif()
