add_subdirectory(avs)
add_subdirectory(engine)
add_subdirectory(render)
add_subdirectory(scripting)
add_subdirectory(worker)

if(AVSPRISM_ENABLE_QT)
    add_subdirectory(ui)

    set(AVSPRISM_APP_SOURCES
        main.cpp
        version.h
    )
    if(WIN32)
        configure_file(
            "${CMAKE_SOURCE_DIR}/cmake/version.rc.in"
            "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
            @ONLY
        )
        configure_file(
            "${CMAKE_SOURCE_DIR}/installer/AvsPrism.iss.in"
            "${CMAKE_BINARY_DIR}/AvsPrism.iss"
            @ONLY
        )
        list(APPEND AVSPRISM_APP_SOURCES
            AvsPrism.rc
            "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
        )
    endif()

    qt_add_executable(AvsPrism ${AVSPRISM_APP_SOURCES})
    add_dependencies(AvsPrism AvsPrismWorker)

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
