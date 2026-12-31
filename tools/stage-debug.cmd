@echo off
call "%~dp0stage-package.cmd" Debug cl
exit /b %ERRORLEVEL%
