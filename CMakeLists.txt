cmake_minimum_required(VERSION 3.20)
project(GlassCursor LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(GlassCursor WIN32
    src/main.cpp
    src/shader.h
    src/resource.rc
)

target_compile_definitions(GlassCursor PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)

target_link_libraries(GlassCursor PRIVATE
    d3d11
    dxgi
    d3dcompiler
    dcomp
    user32
    gdi32
    shell32
    advapi32
    ole32
    comctl32
    dwmapi
)

if(MSVC)
    target_compile_options(GlassCursor PRIVATE /W4 /O2 /EHsc /permissive-)
endif()
