@echo off
rem SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Compile et lance tools\selfcheck.cpp (payload deja compile par build.cmd).
setlocal
set "ROOT=%~dp0.."
cd /d "%ROOT%"

if not defined VCINSTALLDIR (
  set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
  if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do if exist "%%i\VC\Auxiliary\Build\vcvars64.bat" call "%%i\VC\Auxiliary\Build\vcvars64.bat" >nul
  if not defined VCINSTALLDIR if exist "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
)
if not defined VCINSTALLDIR (
  echo vcvars64.bat introuvable
  exit /b 1
)

set "CXXSTD=/std:c++20"
for /f "tokens=1,2 delims=." %%a in ("%VCToolsVersion%") do set /a VCTOOLS_NUM=%%a*100+%%b
if %VCTOOLS_NUM% GEQ 1452 (set "CXXSTD=/std:c++23") else if %VCTOOLS_NUM% GEQ 1443 set "CXXSTD=/std:c++23preview"

if not exist build mkdir build
cl /nologo /O2 %CXXSTD% /EHsc /MT /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
  tools\selfcheck.cpp /Fo:build\selfcheck.obj /Fe:build\selfcheck.exe ^
  /link user32.lib
if errorlevel 1 exit /b 1

build\selfcheck.exe %*
exit /b %errorlevel%
