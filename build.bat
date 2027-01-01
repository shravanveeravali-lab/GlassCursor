@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 (
    echo Failed to initialize Visual Studio 2022 x64 environment.
    exit /b 1
)

if not exist build mkdir build

rc /nologo /fo build\resource.res src\resource.rc
if errorlevel 1 (
    echo Resource compilation FAILED.
    exit /b 1
)

cl /nologo /utf-8 /std:c++20 /O2 /EHsc /W4 /permissive- ^
   /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
   src\main.cpp ^
   /Fe:build\GlassCursor.exe ^
   /Fo:build\main.obj ^
   /link /SUBSYSTEM:WINDOWS build\resource.res ^
   d3d11.lib dxgi.lib d3dcompiler.lib dcomp.lib user32.lib gdi32.lib shell32.lib advapi32.lib ole32.lib comctl32.lib dwmapi.lib

if errorlevel 1 (
    echo Build FAILED.
    exit /b 1
)

echo Build SUCCEEDED: build\GlassCursor.exe
