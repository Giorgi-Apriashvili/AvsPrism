add_library(avsprism_warnings INTERFACE)
add_library(AvsPrism::Warnings ALIAS avsprism_warnings)

target_compile_definitions(
    avsprism_warnings
    INTERFACE
        $<$<PLATFORM_ID:Windows>:WIN32_LEAN_AND_MEAN>
        $<$<PLATFORM_ID:Windows>:NOMINMAX>
        $<$<PLATFORM_ID:Windows>:UNICODE>
        $<$<PLATFORM_ID:Windows>:_UNICODE>
        $<$<PLATFORM_ID:Windows>:_WIN32_WINNT=0x0A00>
)

if(MSVC)
    target_compile_options(
        avsprism_warnings
        INTERFACE
            /W4
            /permissive-
            /utf-8
            /Zc:__cplusplus
            /Zc:preprocessor
            /EHsc
            /MP
    )
else()
    target_compile_options(
        avsprism_warnings
        INTERFACE
            -Wall
            -Wextra
            -Wpedantic
            -Wconversion
    )
endif()
