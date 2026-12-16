cmake_minimum_required(VERSION 3.28)

if(POLICY CMP0141)
    cmake_policy(SET CMP0141 NEW)
endif()

project(
    AvsPrism
    VERSION 0.3.2
    DESCRIPTION "Modern C++23 AviSynth+ script editor for Windows 11"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

option(AVSPRISM_BUILD_TESTS "Build AvsPrism unit and integration tests" ON)
option(AVSPRISM_ENABLE_QT "Enable Qt 6 UI targets" ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(CompilerWarnings)
include(FetchAviSynthHeaders)
include(FetchLua)
if(WIN32)
    include(FetchScintilla)
endif()

if(AVSPRISM_ENABLE_QT)
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg OPTIONAL_COMPONENTS Test)
    qt_standard_project_setup(REQUIRES 6.8)
    set(CMAKE_AUTOMOC OFF)
    set(CMAKE_AUTORCC OFF)
    set(CMAKE_AUTOUIC OFF)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/CMakeLists.txt")
    add_subdirectory(src)
endif()

if(AVSPRISM_BUILD_TESTS)
    include(CTest)
    include(FetchTestDeps)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()

if(CMAKE_EXPORT_COMPILE_COMMANDS)
    add_custom_target(avsprism_sync_compile_commands ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_BINARY_DIR}/compile_commands.json"
            "${CMAKE_SOURCE_DIR}/compile_commands.json"
        COMMENT "Syncing compile_commands.json to workspace root"
    )
endif()
