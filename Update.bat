@echo off
rem Rogue Galaxy Recompiled: brings this folder to the newest release and
rem rebuilds what changed. Double-click it, or drop a downloaded
rem RogueGalaxy-<version>.zip onto it. The work is done by
rem tools\install\update.ps1, which says more.
rem
rem The update replaces this file while it runs, and cmd reads a batch file
rem a line at a time as it goes. So the work is one line, which cmd reads
rem whole before it runs it, and the line ends with exit: nothing of this
rem file is read once the update has started. The line hands on
rem update.ps1's exit code: call reads ERRORLEVEL when it runs.
setlocal DisableDelayedExpansion
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\install\update.ps1" -Root "%~dp0." %* & call set "RG_CODE=%%ERRORLEVEL%%" & echo. & pause & call exit /b %%RG_CODE%%
