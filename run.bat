@echo off
setlocal
cd /d "%~dp0"
if not exist bin\score_manager.exe (
    echo [INFO] 未找到 bin\score_manager.exe，先构建...
    call build.bat || exit /b 1
)
start "" bin\score_manager.exe
