@echo off
setlocal
cd /d "%~dp0\.."
cmake --preset windows-debug || exit /b 1
cmake --build --preset windows-debug --target brostu
