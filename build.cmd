@echo off
rem SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
rem SPDX-License-Identifier: GPL-3.0-or-later
setlocal
set "ROOT=%~dp0"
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

rem Derniere norme C++ stable supportee par le compilateur detecte.
set "CXXSTD=/std:c++20"
for /f "tokens=1,2 delims=." %%a in ("%VCToolsVersion%") do set /a VCTOOLS_NUM=%%a*100+%%b
if %VCTOOLS_NUM% GEQ 1452 (set "CXXSTD=/std:c++23") else if %VCTOOLS_NUM% GEQ 1443 set "CXXSTD=/std:c++23preview"

if not exist build mkdir build
if not exist bin mkdir bin

powershell -NoProfile -ExecutionPolicy Bypass -File tools\version.ps1
if errorlevel 1 (
  echo Generation de la version impossible.
  exit /b 1
)

rc /nologo /I src /I src\common /I build /fo build\WindowShadowTuner.res src\WindowShadowTuner.rc
if errorlevel 1 exit /b 1

cl /nologo /c /O2 /MT /TC /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN ^
  third_party\minhook\src\buffer.c ^
  third_party\minhook\src\hook.c ^
  third_party\minhook\src\trampoline.c ^
  third_party\minhook\src\hde\hde64.c ^
  /I"third_party\minhook\src" /I"third_party\minhook\src\hde" /I"third_party\minhook\include" ^
  /Fo:build\
if errorlevel 1 exit /b 1

cl /nologo /O2 %CXXSTD% /EHsc /MT /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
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
  echo             est enregistre en bin\WindowShadowTunerPayload.dll.new.
  copy /Y build\WindowShadowTunerPayload.dll bin\WindowShadowTunerPayload.dll.new >nul
  exit /b 1
)

cl /nologo /c /O2 %CXXSTD% /EHsc /MT /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
  src\common\UpdateCheck.cpp /Fo:build\UpdateCheck.obj
if errorlevel 1 exit /b 1

cl /nologo /O2 %CXXSTD% /EHsc /MT /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
  /I build src\injector\WindowShadowTuner.cpp build\WindowShadowTuner.res build\UpdateCheck.obj ^
  /Fo:build\WindowShadowTuner.obj /Fe:bin\WindowShadowTuner.exe ^
  /link advapi32.lib user32.lib crypt32.lib winhttp.lib
if errorlevel 1 exit /b 1

cl /nologo /O2 %CXXSTD% /EHsc /MT /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
  /I build src\gui\WindowShadowTunerGui.cpp build\WindowShadowTuner.res build\UpdateCheck.obj ^
  /Fo:build\WindowShadowTunerGui.obj /Fe:bin\WindowShadowTunerGui.exe ^
  /link /SUBSYSTEM:WINDOWS /ENTRY:wWinMainCRTStartup /MANIFEST:EMBED ^
  advapi32.lib user32.lib gdi32.lib gdiplus.lib comctl32.lib shell32.lib ole32.lib winhttp.lib
if errorlevel 1 exit /b 1

echo Build OK
