add_library(avsprism_engine STATIC
    AppSettings.h
    AppSettings.cpp
    AudioRingBuffer.h
    AutocompleteEngine.h
    AutocompleteEngine.cpp
    AvsLexer.h
    AvsLexer.cpp
    BookmarkManager.h
    BookmarkManager.cpp
    FrameCache.h
    FrameCache.cpp
    FrameScheduler.h
    FrameScheduler.cpp
    FunctionDocs.h
    FunctionDocs.cpp
    IAudioBackend.h
    ISessionBackend.h
    InProcessSession.h
    InProcessSession.cpp
    PlaybackController.h
    PlaybackController.cpp
    ScriptAnalyzer.h
    ScriptAnalyzer.cpp
    SessionStore.h
    SessionStore.cpp
    SliderParser.h
    SliderParser.cpp
    ThreadPool.h
    ThreadPool.cpp
    Updater.h
    Updater.cpp
    UpdaterWinHttp.cpp
    WasapiAudioEngine.h
    WasapiAudioEngine.cpp
)

add_library(AvsPrism::Engine ALIAS avsprism_engine)

target_include_directories(avsprism_engine
    PUBLIC
        "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(avsprism_engine
    PUBLIC
        AvsPrism::Warnings
        AvsPrism::Avs
    PRIVATE
        $<$<PLATFORM_ID:Windows>:ole32>
        $<$<PLATFORM_ID:Windows>:avrt>
        $<$<PLATFORM_ID:Windows>:winhttp>
        $<$<PLATFORM_ID:Windows>:bcrypt>
)
