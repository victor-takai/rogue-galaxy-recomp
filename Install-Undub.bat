@echo off
rem Rogue Galaxy Recompiled: the Japanese voices (undub) from your own Japanese
rem disc image. Run Install.bat first. Double-click this, or drop the Japanese
rem .iso onto it. The work is done by tools\install\install-undub.ps1.
setlocal
rem Before the game is installed, this installs it (as Install.bat does):
rem the game started at the end closes this window when it closes.
set "RG_CLOSE_WITH_GAME=1"
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\install\install-undub.ps1" %*
if %ERRORLEVEL% equ 10 exit /b 0
echo.
pause
