@echo off
rem SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Compile et lance tools\selfcheck.cpp (payload deja compile par build.cmd).
setlocal
set "ROOT=%~dp0.."
cd /d "%ROOT%"

if not defined VCINSTALLDIR (
  call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
  if errorlevel 1 (
    echo vcvars64.bat introuvable
    exit /b 1
  )
)

if not exist build mkdir build
cl /nologo /O2 /std:c++17 /EHsc /MT /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
  tools\selfcheck.cpp /Fo:build\selfcheck.obj /Fe:build\selfcheck.exe ^
  /link user32.lib
if errorlevel 1 exit /b 1

build\selfcheck.exe bin\WindowShadowTunerPayload.dll
exit /b %errorlevel%
