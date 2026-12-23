@echo off
setlocal
"%~dp0dist\idm_patcher.exe" start
if errorlevel 1 pause
@endlocal
