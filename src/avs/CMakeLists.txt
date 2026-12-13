add_library(avsprism_avs STATIC
    AvsLibrary.h
    AvsLibrary.cpp
    AvsPixelFormat.h
    AvsPixelFormat.cpp
    AvsSehGuard.h
    AvsSehGuard.c
)

add_library(AvsPrism::Avs ALIAS avsprism_avs)

target_include_directories(avsprism_avs
    PUBLIC
        "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(avsprism_avs
    PUBLIC
        AvsPrism::Warnings
        AvsPrism::AviSynthHeaders
)
