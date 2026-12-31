@echo off
setlocal
cd /d "%~dp0.."
set "vs=%ProgramFiles%\Microsoft Visual Studio\2022\Professional"
call "%vs%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
set "PATH=%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "dir=build\asan-win-Debug"
cmake -S . -B "%dir%" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=cl -DGPUI_WINDOWS=ON -DBUILD_TESTING=ON -DGPUI_D3D_DIAGNOSTICS=ON -DGPUI_ASAN=ON "-DCMAKE_CXX_FLAGS_DEBUG=/Zi /Od /Ob0" || exit /b 1
cmake --build "%dir%" --target interaction lifecycle task_checks --parallel 3 || exit /b 1
set "GPUI_VALIDATE_CAPTURE=1"
ctest --test-dir "%dir%" -R "^(interaction|close-active|shared-hardware|shared-warp|reverse-tab-hardware|reverse-tab-warp|upload-fallback)$" --output-on-failure || exit /b 1
"%dir%\task_checks.exe" --stress --hardware || exit /b 1
"%dir%\task_checks.exe" --stress --warp || exit /b 1
"%dir%\task_checks.exe" --stress || exit /b 1
exit /b 0
