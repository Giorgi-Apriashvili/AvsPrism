add_executable(avsprism_tests
    smoke_test.cpp
    avs/environment_test.cpp
    avs/frame_buffer_test.cpp
    avs/library_test.cpp
    avs/pixel_format_test.cpp
    avs/plugin_catalog_test.cpp
)

target_include_directories(avsprism_tests
    PRIVATE
        "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(avsprism_tests
    PRIVATE
        AvsPrism::Warnings
        AvsPrism::Avs
        Catch2::Catch2WithMain
)

catch_discover_tests(avsprism_tests)
