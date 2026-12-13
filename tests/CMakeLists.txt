add_executable(avsprism_tests
    smoke_test.cpp
)

target_include_directories(avsprism_tests
    PRIVATE
        "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(avsprism_tests
    PRIVATE
        AvsPrism::Warnings
        AvsPrism::AviSynthHeaders
        Catch2::Catch2WithMain
)

catch_discover_tests(avsprism_tests)
