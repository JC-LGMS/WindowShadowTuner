@echo off
rem SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
rem SPDX-License-Identifier: GPL-3.0-or-later
setlocal
set "ROOT=%~dp0"
cd /d "%ROOT%"

if not defined VCINSTALLDIR (
  call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
  if errorlevel 1 (
    echo vcvars64.bat introuvable
    exit /b 1
  )
)

if not exist build mkdir build
if not exist bin mkdir bin

powershell -NoProfile -ExecutionPolicy Bypass -File tools\version.ps1
if errorlevel 1 (
  echo Generation de la version impossible.
  exit /b 1
)

rc /nologo /I src /I build /fo build\WindowShadowTuner.res src\WindowShadowTuner.rc
if errorlevel 1 exit /b 1

cl /nologo /c /O2 /MT /TC /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN ^
  third_party\minhook\src\buffer.c ^
  third_party\minhook\src\hook.c ^
  third_party\minhook\src\trampoline.c ^
  third_party\minhook\src\hde\hde64.c ^
  /I"third_party\minhook\src" /I"third_party\minhook\src\hde" /I"third_party\minhook\include" ^
  /Fo:build\
if errorlevel 1 exit /b 1

cl /nologo /O2 /std:c++17 /EHsc /MT /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
  /I"third_party\minhook\include" ^
  src\payload\WindowShadowTunerPayload.cpp ^
  build\buffer.obj build\hde64.obj build\hook.obj build\trampoline.obj ^
  /Fo:build\WindowShadowTunerPayload.obj ^
  /LD /Fe:build\WindowShadowTunerPayload.dll ^
  /link /DLL /OUT:build\WindowShadowTunerPayload.dll advapi32.lib user32.lib
if errorlevel 1 exit /b 1

copy /Y build\WindowShadowTunerPayload.dll bin\WindowShadowTunerPayload.dll >nul 2>&1
if errorlevel 1 (
  echo ATTENTION : impossible de copier bin\WindowShadowTunerPayload.dll.
  echo             Fichier verrouille par un autre programme ? Le nouveau fichier
  echo             est enregistre en bin\WindowShadowTunerPayload.dll.new
  copy /Y build\WindowShadowTunerPayload.dll bin\WindowShadowTunerPayload.dll.new >nul
  exit /b 1
)

cl /nologo /O2 /std:c++17 /EHsc /MT /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
  /I build src\injector\WindowShadowTuner.cpp build\WindowShadowTuner.res ^
  /Fo:build\WindowShadowTuner.obj /Fe:bin\WindowShadowTuner.exe ^
  /link advapi32.lib user32.lib crypt32.lib
if errorlevel 1 exit /b 1

cl /nologo /O2 /std:c++17 /EHsc /MT /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
  /I build src\gui\WindowShadowTunerGui.cpp build\WindowShadowTuner.res ^
  /Fo:build\WindowShadowTunerGui.obj /Fe:bin\WindowShadowTunerGui.exe ^
  /link /SUBSYSTEM:WINDOWS /ENTRY:wWinMainCRTStartup /MANIFEST:EMBED ^
  advapi32.lib user32.lib gdi32.lib gdiplus.lib comctl32.lib shell32.lib ole32.lib
if errorlevel 1 exit /b 1

echo Build OK
