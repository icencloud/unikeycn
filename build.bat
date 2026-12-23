@echo off
rem Build UniKeyCN.exe (x64). Run inside "x64 Native Tools Command Prompt for VS"
rem (or any shell where vcvars64.bat was loaded, e.g. GitHub Actions msvc-dev-cmd).
rem NOTE: no /utf-8 here - engine/encode.cpp and vn/data.cpp are cp1252-compatible
rem tables of char literals (TCVN3 bytes); main.cpp/ocr.cpp/parse.h are UTF-8 with BOM.
cd /d "%~dp0"
rem ocr.cpp: winrt headers pull <experimental/coroutine> under C++17; MSVC 14.5x turns the
rem deprecation into hard error STL1011 -> silence it explicitly.
cl /nologo /c /O2 /EHsc /MT /std:c++17 /D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS ocr.cpp
if errorlevel 1 exit /b 1
cl /nologo /O2 /EHsc /MT /std:c++17 /Iengine /Ivn main.cpp ocr.obj engine\vietkey.cpp engine\encode.cpp vn\convert.cpp vn\charset.cpp vn\data.cpp vn\error.cpp vn\pattern.cpp vn\byteio.cpp /Fe:UniKeyCN.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib shell32.lib advapi32.lib winhttp.lib windowsapp.lib
if errorlevel 1 exit /b 1
if exist *.obj del *.obj
