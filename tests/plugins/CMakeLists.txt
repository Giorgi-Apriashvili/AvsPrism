add_library(avsprism_test_cpp_plugin SHARED
    test_cpp_plugin.cpp
)
target_link_libraries(avsprism_test_cpp_plugin
    PRIVATE
        AvsPrism::AviSynthHeaders
        AvsPrism::Warnings
)

add_library(avsprism_test_c_plugin SHARED
    test_c_plugin.c
)
target_link_libraries(avsprism_test_c_plugin
    PRIVATE
        AvsPrism::AviSynthHeaders
        AvsPrism::Warnings
)
