@echo off
rem Chay file nay trong "x64 Native Tools Command Prompt for VS"
rem Can co tinyasr.lib (build tu tinyasr c-api, x86_64-pc-windows-msvc) trong cung thu muc.
cd /d "%~dp0"
if not exist tinyasr.lib (echo MISSING tinyasr.lib & exit /b 1)
cl /nologo /c /O2 /EHsc /MT /utf-8 /std:c++17 /D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS ocr.cpp
if errorlevel 1 exit /b 1
cl /nologo /O2 /EHsc /MT /utf-8 /Iengine /Ivn main.cpp ocr.obj engine\vietkey.cpp engine\encode.cpp vn\convert.cpp vn\charset.cpp vn\data.cpp vn\error.cpp vn\pattern.cpp vn\byteio.cpp /Fe:UniKeyCN.exe /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED comctl32.lib user32.lib gdi32.lib shell32.lib advapi32.lib winhttp.lib windowsapp.lib crypt32.lib ole32.lib uuid.lib bcrypt.lib winmm.lib tinyasr.lib ws2_32.lib userenv.lib ntdll.lib synchronization.lib dbghelp.lib
if errorlevel 1 exit /b 1
if exist *.obj del *.obj
