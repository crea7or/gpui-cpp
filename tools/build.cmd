@echo off
setlocal
cd /d "%~dp0.." || exit /b 1
set "vs=%ProgramFiles%\Microsoft Visual Studio\2022\Professional"
call "%vs%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
set "PATH=%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%vs%\VC\Tools\Llvm\x64\bin;%PATH%"
set "dir=build\%1-%2"
set "native=ON"
set "sanitizer=OFF"
if "%3"=="asan" (
 set "sanitizer=ON"
 set "native=OFF"
)
if "%3"=="headless" set "native=OFF"
set "diagnostics=OFF"
if "%3"=="diagnostics" set "diagnostics=ON"
cmake -S . -B %dir% -G Ninja -DCMAKE_CXX_COMPILER=%1 -DCMAKE_BUILD_TYPE=%2 -DGPUI_WINDOWS=%native% -DGPUI_D3D_DIAGNOSTICS=%diagnostics% -DGPUI_ASAN=%sanitizer% || exit /b 1
cmake --build %dir% --parallel 3 || exit /b 1
ctest --test-dir %dir% --output-on-failure || exit /b 1
if "%sanitizer%"=="ON" exit /b 0
cmake --install %dir% --prefix %dir%\package || exit /b 1
cmake -S tests/consumer -B %dir%\consumer -G Ninja -DCMAKE_CXX_COMPILER=%1 -DCMAKE_BUILD_TYPE=%2 "-DCMAKE_PREFIX_PATH=%CD%\%dir%\package" || exit /b 1
cmake --build %dir%\consumer || exit /b 1
%dir%\consumer\consumer.exe
