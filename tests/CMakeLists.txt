add_subdirectory(plugins)

add_executable(avsprism_tests
    smoke_test.cpp
    release_integrity_test.cpp
    avs/environment_test.cpp
    avs/frame_buffer_test.cpp
    avs/library_test.cpp
    avs/pixel_format_test.cpp
    avs/plugin_catalog_test.cpp
    avs/plugin_compat_test.cpp
    engine/app_settings_test.cpp
    engine/audio_test.cpp
    engine/audio_trim_test.cpp
    engine/autocomplete_test.cpp
    engine/bookmark_test.cpp
    engine/crop_analyzer_test.cpp
    engine/extension_templates_test.cpp
    engine/frame_cache_test.cpp
    engine/function_docs_test.cpp
    engine/keybindings_test.cpp
    engine/lexer_test.cpp
    engine/out_of_process_session_test.cpp
    engine/playback_test.cpp
    engine/resize_calculator_test.cpp
    engine/scheduler_test.cpp
    engine/script_analyzer_test.cpp
    engine/script_file_watcher_test.cpp
    engine/session_store_test.cpp
    engine/session_test.cpp
    engine/shutdown_lifecycle_test.cpp
    engine/slider_parser_test.cpp
    engine/symbol_navigator_test.cpp
    engine/thread_pool_test.cpp
    engine/updater_test.cpp
    render/colorimetry_test.cpp
    render/d3d11_renderer_test.cpp
    render/frame_export_test.cpp
    render/gpu_scopes_test.cpp
    scripting/cli_runner_test.cpp
    scripting/lua_macro_test.cpp
)

add_dependencies(avsprism_tests
    AvsPrismWorker
    avsprism_test_cpp_plugin
    avsprism_test_c_plugin
)

target_compile_definitions(avsprism_tests
    PRIVATE
        AVSPRISM_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
        AVSPRISM_WORKER_EXE_PATH="$<TARGET_FILE:AvsPrismWorker>"
        AVSPRISM_TEST_CPP_PLUGIN_PATH="$<TARGET_FILE:avsprism_test_cpp_plugin>"
        AVSPRISM_TEST_C_PLUGIN_PATH="$<TARGET_FILE:avsprism_test_c_plugin>"
)

target_include_directories(avsprism_tests
    PRIVATE
        "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(avsprism_tests
    PRIVATE
        AvsPrism::Warnings
        AvsPrism::Avs
        AvsPrism::Engine
        AvsPrism::Render
        AvsPrism::Scripting
        Catch2::Catch2WithMain
        $<$<PLATFORM_ID:Windows>:ws2_32>
)

catch_discover_tests(avsprism_tests)

if(AVSPRISM_ENABLE_QT AND TARGET Qt6::Test)
    add_executable(avsprism_ui_tests
        ui/ui_integration_test.cpp
    )
    set_target_properties(avsprism_ui_tests PROPERTIES
        AUTOMOC ON
    )
    target_include_directories(avsprism_ui_tests
        PRIVATE
            "${CMAKE_SOURCE_DIR}/src"
    )
    target_link_libraries(avsprism_ui_tests
        PRIVATE
            AvsPrism::Warnings
            AvsPrism::Ui
            Qt6::Test
            $<$<PLATFORM_ID:Windows>:dwmapi>
    )
    add_test(NAME avsprism_ui_tests COMMAND avsprism_ui_tests)

    add_executable(avsprism_settings_ui_tests
        ui/ui_settings_test.cpp
    )
    add_dependencies(avsprism_settings_ui_tests
        AvsPrismWorker
        avsprism_test_cpp_plugin
    )
    target_compile_definitions(avsprism_settings_ui_tests
        PRIVATE
            AVSPRISM_TEST_CPP_PLUGIN_PATH="$<TARGET_FILE:avsprism_test_cpp_plugin>"
    )
    set_target_properties(avsprism_settings_ui_tests PROPERTIES
        AUTOMOC ON
    )
    target_include_directories(avsprism_settings_ui_tests
        PRIVATE
            "${CMAKE_SOURCE_DIR}/src"
    )
    target_link_libraries(avsprism_settings_ui_tests
        PRIVATE
            AvsPrism::Warnings
            AvsPrism::Ui
            AvsPrism::Scintilla5
            Qt6::Test
            $<$<PLATFORM_ID:Windows>:dwmapi>
    )
    add_test(NAME avsprism_settings_ui_tests COMMAND avsprism_settings_ui_tests)

    add_executable(avsprism_dnd_ui_tests
        ui/ui_dnd_templates_test.cpp
    )
    add_dependencies(avsprism_dnd_ui_tests
        AvsPrism
    )
    set_target_properties(avsprism_dnd_ui_tests PROPERTIES
        AUTOMOC ON
    )
    target_include_directories(avsprism_dnd_ui_tests
        PRIVATE
            "${CMAKE_SOURCE_DIR}/src"
    )
    target_link_libraries(avsprism_dnd_ui_tests
        PRIVATE
            AvsPrism::Warnings
            AvsPrism::Ui
            AvsPrism::Scintilla5
            Qt6::Test
            $<$<PLATFORM_ID:Windows>:dwmapi>
            $<$<PLATFORM_ID:Windows>:ole32>
            $<$<PLATFORM_ID:Windows>:shell32>
    )
    add_test(NAME avsprism_dnd_ui_tests COMMAND avsprism_dnd_ui_tests)

    add_executable(avsprism_compare_ui_tests
        ui/ui_compare_overlay_test.cpp
    )
    set_target_properties(avsprism_compare_ui_tests PROPERTIES
        AUTOMOC ON
    )
    target_include_directories(avsprism_compare_ui_tests
        PRIVATE
            "${CMAKE_SOURCE_DIR}/src"
    )
    target_link_libraries(avsprism_compare_ui_tests
        PRIVATE
            AvsPrism::Warnings
            AvsPrism::Ui
            AvsPrism::Scintilla5
            Qt6::Test
            $<$<PLATFORM_ID:Windows>:dwmapi>
    )
    add_test(NAME avsprism_compare_ui_tests COMMAND avsprism_compare_ui_tests)

    add_executable(avsprism_navigation_ui_tests
        ui/ui_navigation_test.cpp
    )
    set_target_properties(avsprism_navigation_ui_tests PROPERTIES
        AUTOMOC ON
    )
    target_include_directories(avsprism_navigation_ui_tests
        PRIVATE
            "${CMAKE_SOURCE_DIR}/src"
    )
    target_link_libraries(avsprism_navigation_ui_tests
        PRIVATE
            AvsPrism::Warnings
            AvsPrism::Ui
            AvsPrism::Scintilla5
            Qt6::Test
            $<$<PLATFORM_ID:Windows>:dwmapi>
    )
    add_test(NAME avsprism_navigation_ui_tests COMMAND avsprism_navigation_ui_tests)

    add_executable(avsprism_keybindings_ui_tests
        ui/ui_keybindings_test.cpp
    )
    set_target_properties(avsprism_keybindings_ui_tests PROPERTIES
        AUTOMOC ON
    )
    target_include_directories(avsprism_keybindings_ui_tests
        PRIVATE
            "${CMAKE_SOURCE_DIR}/src"
    )
    target_link_libraries(avsprism_keybindings_ui_tests
        PRIVATE
            AvsPrism::Warnings
            AvsPrism::Ui
            AvsPrism::Scintilla5
            Qt6::Test
            $<$<PLATFORM_ID:Windows>:dwmapi>
    )
    add_test(NAME avsprism_keybindings_ui_tests COMMAND avsprism_keybindings_ui_tests)
endif()
