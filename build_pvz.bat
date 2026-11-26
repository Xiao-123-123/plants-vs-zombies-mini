@echo off
chcp 65001 >nul
set "VC=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025"
set "SDK=C:\Program Files (x86)\Windows Kits\10"
set "SDKVER=10.0.26100.0"
set "INCLUDE=%VC%\include;%SDK%\Include\%SDKVER%\um;%SDK%\Include\%SDKVER%\shared;%SDK%\Include\%SDKVER%\ucrt;%SDK%\Include\%SDKVER%\winrt"
set "LIB=%VC%\lib\x64;%SDK%\Lib\%SDKVER%\um\x64;%SDK%\Lib\%SDKVER%\ucrt\x64"
set "CL=" 
cd /d "C:\Users\lenovo\WorkBuddy\2026-11-25-15-46-02"
"%VC%\bin\Hostx64\x64\cl.exe" /utf-8 /EHsc /O2 /nologo pvz_3d.cpp /Fe:pvz_3d.exe /link gdiplus.lib user32.lib gdi32.lib
if errorlevel 1 goto :fail
echo COMPILE_OK
exit /b 0
:fail
echo COMPILE_FAILED
exit /b 1
