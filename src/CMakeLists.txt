add_subdirectory(avs)
add_subdirectory(engine)
add_subdirectory(render)
add_subdirectory(scripting)

if(AVSPRISM_ENABLE_QT)
    add_subdirectory(ui)

    qt_add_executable(AvsPrism
        main.cpp
        version.h
    )

    target_include_directories(AvsPrism PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(AvsPrism
        PRIVATE
            AvsPrism::Warnings
            AvsPrism::Ui
    )

    set_target_properties(AvsPrism PROPERTIES
        AUTOMOC ON
        AUTORCC ON
        WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>
    )
endif()
