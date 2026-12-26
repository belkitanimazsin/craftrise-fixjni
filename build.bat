@echo off
setlocal
g++ -std=c++20 -O2 -Wall -Wextra -Wno-cast-function-type -shared -static -static-libgcc -static-libstdc++ -Iinclude esp_dll.cpp -o esp.dll -lopengl32 -lgdi32
if errorlevel 1 exit /b %errorlevel%
g++ -std=c++20 -O2 -Wall -Wextra -Wno-cast-function-type -municode -static -static-libgcc -static-libstdc++ injector.cpp -o injector.exe
if errorlevel 1 exit /b %errorlevel%
echo Build succeeded: esp.dll + injector.exe
