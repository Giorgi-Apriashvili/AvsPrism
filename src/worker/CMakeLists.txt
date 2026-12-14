add_executable(AvsPrismWorker
    AvsPrismWorkerMain.cpp
)

target_include_directories(AvsPrismWorker
    PRIVATE
        "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(AvsPrismWorker
    PRIVATE
        AvsPrism::Warnings
        AvsPrism::Avs
        AvsPrism::Engine
        $<$<PLATFORM_ID:Windows>:ole32>
)

set_target_properties(AvsPrismWorker PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
