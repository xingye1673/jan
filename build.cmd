@echo off
call "%VCVARS%" || exit /b 1
if not exist out mkdir out
if not exist build mkdir build
rc /nologo /fo build\plugin.res plugin.rc || exit /b 1
cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /LD /Ivendor plugin.cpp build\plugin.res /Fo:build\plugin.obj /link /OUT:out\TrafficMonitor-oMLX.dll winhttp.lib crypt32.lib shell32.lib user32.lib gdi32.lib || exit /b 1
cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /Ivendor tests.cpp /Fo:build\tests.obj /Fe:build\tests.exe || exit /b 1
build\tests.exe || exit /b 1
cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc smoke_host.cpp /Fo:build\smoke_host.obj /Fe:build\smoke_host.exe /link gdi32.lib user32.lib || exit /b 1
dumpbin /headers out\TrafficMonitor-oMLX.dll || exit /b 1
dumpbin /exports out\TrafficMonitor-oMLX.dll || exit /b 1
copy /Y README.md out\README.md >nul
copy /Y THIRD_PARTY-TrafficMonitor.txt out\THIRD_PARTY-TrafficMonitor.txt >nul
copy /Y THIRD_PARTY-json.txt out\THIRD_PARTY-json.txt >nul
