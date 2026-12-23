@echo off
setlocal
set "PY=C:\Program Files\Python314\python.exe"
if not exist "%PY%" set "PY=python"
"%PY%" "%~dp0dist\idm_patcher.py" start
if errorlevel 1 pause
@endlocal
