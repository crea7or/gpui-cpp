@echo off
setlocal
cd /d "%~dp0.." || exit /b 1
if not defined VSINSTALLDIR (
 for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Llvm.Clang -property installationPath`) do set "VSINSTALLDIR=%%i\"
)
if not defined VSINSTALLDIR (
 echo Run from an x64 Visual Studio developer prompt with LLVM installed.
 exit /b 1
)
call "%VSINSTALLDIR%VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
set "PATH=%VSINSTALLDIR%VC\Tools\Llvm\x64\bin;%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
if "%~1"=="--report" goto report
set "dir=build\coverage"
cmake -S . -B "%dir%" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=clang-cl -DGPUI_WINDOWS=ON -DGPUI_COVERAGE=ON -DGPUI_D3D_DIAGNOSTICS=ON -DGPUI_DESKTOP_TESTS=OFF -DBUILD_TESTING=ON || exit /b 1
cmake --build "%dir%" --target coverage --parallel 4
exit /b %ERRORLEVEL%

:report
set "dir=%~2"
if not defined GPUI_PYTHON (
 for %%p in (python3.15.exe python3.14.exe python3.13.exe python3.12.exe python3.11.exe python3.10.exe python.exe) do if not defined GPUI_PYTHON if not "%%~$PATH:p"=="" set "GPUI_PYTHON=%%~$PATH:p"
)
if not defined GPUI_PYTHON (
 echo Set GPUI_PYTHON to the path of a Python 3.10 or newer interpreter.
 exit /b 1
)
"%GPUI_PYTHON%" tools\coverage.py "%dir%"
exit /b %ERRORLEVEL%
