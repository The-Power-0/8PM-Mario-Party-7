@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp08PM-Validate.ps1" %*
set "RESULT=%ERRORLEVEL%"
echo.
pause
exit /b %RESULT%
