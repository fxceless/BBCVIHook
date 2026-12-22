@echo off
setlocal
cd /d "%~dp0"
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 %* || exit /b 1
cmake --build build --config Release --parallel 1 -- /nr:false || exit /b 1
ctest --test-dir build -C Release --output-on-failure || exit /b 1
cmake --install build --config Release --prefix dist || exit /b 1
