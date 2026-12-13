add_library(avsprism_render STATIC
    Colorimetry.h
    Colorimetry.cpp
    D3D11Device.h
    D3D11Device.cpp
    D3D11VideoRenderer.h
    D3D11VideoRenderer.cpp
    FrameExport.h
    FrameExport.cpp
    GpuScopeShaders.h
    GpuScopes.h
    GpuScopes.cpp
    PlaneTextureUploader.h
    PlaneTextureUploader.cpp
    VideoShaders.h
)

add_library(AvsPrism::Render ALIAS avsprism_render)

target_include_directories(avsprism_render
    PUBLIC
        "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(avsprism_render
    PUBLIC
        AvsPrism::Warnings
        AvsPrism::Avs
    PRIVATE
        $<$<PLATFORM_ID:Windows>:d3d11>
        $<$<PLATFORM_ID:Windows>:dxgi>
        $<$<PLATFORM_ID:Windows>:d3dcompiler>
        $<$<PLATFORM_ID:Windows>:windowscodecs>
        $<$<PLATFORM_ID:Windows>:ole32>
)
