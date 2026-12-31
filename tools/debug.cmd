@echo off
setlocal
cd /d "%~dp0.."
set "vs=%ProgramFiles%\Microsoft Visual Studio\2022\Professional"
call "%vs%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
set "PATH=%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "dir=build\cl-Debug"
cmake -S . -B %dir% -G Ninja -DCMAKE_CXX_COMPILER=cl -DCMAKE_BUILD_TYPE=Debug -DGPUI_WINDOWS=ON || exit /b 1
if "%~1"=="" (
 cmake --build %dir% --target gallery --parallel 3
) else (
 cmake --build %dir% --parallel 3 --target %*
)
exit /b %ERRORLEVEL%
