@echo off
setlocal
if not "%~1"=="Release" if not "%~1"=="Debug" exit /b 2
if not "%~2"=="cl" if not "%~2"=="clang-cl" exit /b 2
set "config=%~1"
set "compiler=%~2"
cd /d "%~dp0.."
set "vs=%ProgramFiles%\Microsoft Visual Studio\2022\Professional"
call "%vs%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
set "PATH=%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%vs%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%vs%\VC\Tools\Llvm\x64\bin;%PATH%"
set "VULKAN_SDK="
set "PSModulePath=%SystemRoot%\System32\WindowsPowerShell\v1.0\Modules"
set "stage=%CD%\build\consumer-%compiler%-%config%-%RANDOM%-%RANDOM%"
if exist "%stage%" exit /b 1
echo Staging in "%stage%"
rem Preserve the selected runtime and optimization flags. Omit CodeView records
rem for this isolated distribution check only.
cmake -S . -B "%stage%\native" -G Ninja -DCMAKE_BUILD_TYPE=%config% -DCMAKE_CXX_COMPILER=%compiler% -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT= -DBUILD_TESTING=OFF -DGPUI_D3D_DIAGNOSTICS=OFF || exit /b 1
cmake --build "%stage%\native" --target gpui --parallel 3 || exit /b 1
rem MSVC includes absolute object names in .debug$S even without /Zi.
"%vs%\VC\Tools\Llvm\x64\bin\llvm-objcopy.exe" --strip-debug "%stage%\native\gpui.lib" "%stage%\native\portable.lib" || exit /b 1
cmake --install "%stage%\native" --prefix "%stage%\package" || exit /b 1
copy /y "%stage%\native\portable.lib" "%stage%\package\lib\gpui.lib" >nul || exit /b 1
cmake -S "%stage%\package\share\gpui\consumer" -B "%stage%\consumer" -G Ninja -DCMAKE_BUILD_TYPE=%config% -DCMAKE_CXX_COMPILER=%compiler% "-Dgpui_DIR=%stage%\package\lib\cmake\gpui" || exit /b 1
cmake --build "%stage%\consumer" || exit /b 1
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File tools\verify-package.ps1 -Configuration %config% -Compiler %compiler% -Stage "%stage%" || exit /b 1
pushd "%stage%\consumer" || exit /b 1
set "PATH=%SystemRoot%\System32;%SystemRoot%"
set "GPUI_VALIDATE_CAPTURE="
consumer.exe
set "result=%ERRORLEVEL%"
popd
exit /b %result%

