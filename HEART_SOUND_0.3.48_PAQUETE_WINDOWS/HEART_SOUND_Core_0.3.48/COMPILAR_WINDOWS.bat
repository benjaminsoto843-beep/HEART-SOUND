@echo off
chcp 65001 >nul
where cmake >nul 2>nul || (echo Falta CMake. Instala Visual Studio 2022 con Desarrollo para escritorio con C++. & pause & exit /b 1)
if not exist build mkdir build
cmake -S . -B build -A x64 -DHEART_BUILD_TESTS=ON
if errorlevel 1 goto error
cmake --build build --config Release --parallel
if errorlevel 1 goto error
ctest --test-dir build -C Release --output-on-failure
if errorlevel 1 goto error
echo.
echo Compilacion terminada. Busca heart_player_gui.exe en build\Release.
pause
exit /b 0
:error
echo.
echo La compilacion fallo. Revisa el mensaje anterior.
pause
exit /b 1
