add_library(avsprism_scripting STATIC
    CliToolRunner.h
    CliToolRunner.cpp
    LuaMacroHost.h
    LuaMacroHost.cpp
)

add_library(AvsPrism::Scripting ALIAS avsprism_scripting)

target_include_directories(avsprism_scripting
    PUBLIC
        "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(avsprism_scripting
    PUBLIC
        AvsPrism::Warnings
        AvsPrism::Avs
        AvsPrism::Engine
        AvsPrism::Lua54
)
