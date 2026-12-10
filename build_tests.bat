@echo off
setlocal
cd /d "%~dp0"
if exist "C:\Users\caoyi\tools\mingw64\bin\g++.exe" set "PATH=C:\Users\caoyi\tools\mingw64\bin;%PATH%"
if not exist bin mkdir bin

set FLAGS=-std=c++17 -static -Wall -Wextra -I.
set FAILED=0

echo === Build^&Run: agent mock test ===
g++ %FLAGS% tests/agent_mock_test.cpp core/agent/agent_hooks.cpp core/agent/assistant.cpp -o bin/agent_mock_test.exe
if errorlevel 1 exit /b 1
bin\agent_mock_test.exe
if errorlevel 1 set FAILED=1

echo === Build^&Run: llm parse test ===
g++ %FLAGS% tests/llm_parse_test.cpp core/agent/agent_hooks.cpp core/agent/http_llm_client.cpp -lwinhttp -o bin/llm_parse_test.exe
if errorlevel 1 exit /b 1
bin\llm_parse_test.exe
if errorlevel 1 set FAILED=1

if exist tests\backend_test.cpp (
    echo === Build^&Run: backend integration test ===
    g++ %FLAGS% tests/backend_test.cpp -o bin/backend_test.exe
    if errorlevel 1 exit /b 1
    bin\backend_test.exe
    if errorlevel 1 set FAILED=1
) else (
    echo [WARN] tests/backend_test.cpp not found
)

if "%FAILED%"=="1" ( echo [FAILED] & exit /b 1 )
echo [ALL TESTS PASSED]
