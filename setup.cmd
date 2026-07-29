@echo off
REM First-machine bootstrap — forwards to setup.ps1 (see Docs/bootstrap.md).
setlocal
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup.ps1" %*
exit /b %ERRORLEVEL%
