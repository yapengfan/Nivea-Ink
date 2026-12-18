@echo off
setlocal
rem Do not inherit incompatible PowerShell 7 modules through cmd.exe.
set "PSModulePath=%SystemRoot%\System32\WindowsPowerShell\v1.0\Modules"
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0Update-Bridge.ps1" %*
set "rc=%errorlevel%"
if not "%rc%"=="0" echo Update failed. See README-UPDATE.md for rollback.
exit /b %rc%
