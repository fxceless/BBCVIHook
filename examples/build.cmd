@echo off
setlocal
cd /d "%~dp0"
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /I..\sdk FrameClock.cpp /Fe:FrameClock.dll || exit /b 1
set "HOOK_LIB=..\sdk\BBCVIHook.lib"
if not exist "%HOOK_LIB%" set "HOOK_LIB=..\build\Release\BBCVIHook.lib"
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /I..\sdk ClockASI.cpp "%HOOK_LIB%" /link /OUT:ClockASI.asi || exit /b 1
where rustc >nul 2>&1 || exit /b 0
rustc --edition=2024 --crate-name rust_clock --crate-type=cdylib -O -C panic=abort -C target-feature=+crt-static RustClock.rs -o RustClock.dll
