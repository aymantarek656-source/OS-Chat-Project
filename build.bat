@echo off
g++ -std=c++17 main_gui.cpp -o OSChatApp.exe -lws2_32 -lgdi32 -mwindows
if %errorlevel% neq 0 (
    echo Build Failed! Check compiler output above.
    pause
    exit /b %errorlevel%
)
echo Build Succeeded! Launching OSChatApp.exe...
start OSChatApp.exe