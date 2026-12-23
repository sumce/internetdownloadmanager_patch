@echo off
rem Build the native x64 patcher with MSVC (Visual Studio 2022/2026 C++ workload).
setlocal
set "ROOT=%~dp0.."
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo vswhere.exe not found. Install Visual Studio C++ Build Tools.
  exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
  echo MSVC x64 C++ tools were not found.
  exit /b 1
)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
if not exist "%ROOT%\dist" mkdir "%ROOT%\dist"
if not exist "%ROOT%\build" mkdir "%ROOT%\build"
cl /nologo /std:c++20 /O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro ^
  "%ROOT%\src\idm_patcher.cpp" /Fo:"%ROOT%\build\idm_patcher.obj" ^
  /Fe:"%ROOT%\dist\idm_patcher.exe" advapi32.lib bcrypt.lib
if errorlevel 1 exit /b 1
cl /nologo /std:c++20 /O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro ^
  "%ROOT%\src\idm_patcher_gui.cpp" /Fo:"%ROOT%\build\idm_patcher_gui.obj" ^
  /Fe:"%ROOT%\dist\idm_patcher_gui.exe" /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED ^
  user32.lib gdi32.lib advapi32.lib shell32.lib comctl32.lib comdlg32.lib bcrypt.lib
if errorlevel 1 exit /b 1
cl /nologo /std:c++20 /O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro ^
  "%ROOT%\src\idm_patcher.cpp" /Fo:"%ROOT%\build\idm_guard.obj" ^
  /Fe:"%ROOT%\dist\idm_guard.exe" advapi32.lib bcrypt.lib ^
  /link /SUBSYSTEM:WINDOWS /ENTRY:wmainCRTStartup
if errorlevel 1 exit /b 1
cl /nologo /std:c++20 /O2 /MT /EHsc /DUNICODE /D_UNICODE /W3 /utf-8 /Brepro ^
  "%ROOT%\src\idm_helper_stub.cpp" /Fo:"%ROOT%\build\idm_helper_stub.obj" ^
  /Fe:"%ROOT%\dist\IDMGrHlp.stub.exe" /link /SUBSYSTEM:WINDOWS
if errorlevel 1 exit /b 1
del /q "%ROOT%\build\idm_patcher.obj" >nul 2>nul
del /q "%ROOT%\build\idm_patcher_gui.obj" >nul 2>nul
del /q "%ROOT%\build\idm_guard.obj" >nul 2>nul
del /q "%ROOT%\build\idm_helper_stub.obj" >nul 2>nul
echo Built: %ROOT%\dist\idm_patcher.exe
echo Built: %ROOT%\dist\idm_patcher_gui.exe
echo Built: %ROOT%\dist\idm_guard.exe
echo Built: %ROOT%\dist\IDMGrHlp.stub.exe
@endlocal
