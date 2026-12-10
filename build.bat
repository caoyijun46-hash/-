@echo off
setlocal
cd /d "%~dp0"

if exist "C:\Users\caoyi\tools\mingw64\bin\g++.exe" set "PATH=C:\Users\caoyi\tools\mingw64\bin;%PATH%"
where g++ >nul 2>nul
if errorlevel 1 ( echo [ERROR] g++ not found & exit /b 1 )

if not exist bin mkdir bin

echo Building score_manager.exe ...
g++ -std=c++17 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -static ^
    -I. -Ithird_party/imgui -Ithird_party/imgui/backends ^
    gui/main.cpp ^
    core/agent/agent_hooks.cpp ^
    core/agent/assistant.cpp ^
    core/agent/http_llm_client.cpp ^
    third_party/imgui/imgui.cpp ^
    third_party/imgui/imgui_draw.cpp ^
    third_party/imgui/imgui_tables.cpp ^
    third_party/imgui/imgui_widgets.cpp ^
    third_party/imgui/backends/imgui_impl_win32.cpp ^
    third_party/imgui/backends/imgui_impl_opengl3.cpp ^
    -lopengl32 -lgdi32 -limm32 -ldwmapi -luser32 -lwinhttp ^
    -mwindows -o bin/score_manager.exe
if errorlevel 1 ( echo [ERROR] Build failed. & exit /b 1 )
echo Build OK: bin\score_manager.exe
