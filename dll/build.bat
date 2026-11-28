@echo off
rem Builds HZInternal.dll and HZInject.exe into bin\ (needs Visual Studio C++ tools and vcpkg packages installed).
setlocal
cd /d "%~dp0"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
set VCPKG=vcpkg_installed\x64-windows-static
if not exist bin mkdir bin
if not exist obj mkdir obj

cl /nologo /std:c++20 /O2 /MT /EHsc /W3 /utf-8 /LD /DWIN32_LEAN_AND_MEAN ^
   /I "%VCPKG%\include" /Fo:obj\ src\main.cpp src\game.cpp src\features.cpp src\loot.cpp src\ue.cpp ^
   /Fe:bin\HZInternal.dll /link /LIBPATH:"%VCPKG%\lib" imgui.lib minhook.x64.lib d3d11.lib dxgi.lib user32.lib || exit /b 1

cl /nologo /O2 /MT /EHsc /W3 /utf-8 /Fo:obj\ injector\inject.cpp /Fe:bin\HZInject.exe /link user32.lib || exit /b 1
echo BUILD_OK
