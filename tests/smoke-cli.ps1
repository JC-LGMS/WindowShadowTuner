# SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
# Smoke test CLI sans toucher au registre, a dwm.exe ni au reseau.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$cli = Join-Path $root 'bin\WindowShadowTuner.exe'
if (-not (Test-Path $cli)) {
    throw "CLI not found: $cli"
}
$version = (& $cli version | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $version -notmatch '^WindowShadowTuner \d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?$') {
    throw "version output invalid: $version"
}
$help = (& $cli help | Out-String)
if ($LASTEXITCODE -ne 0 -or $help -notmatch 'update-check' -or $help -notmatch 'selfcheck') {
    throw "help output invalid"
}
$about = (& $cli about | Out-String)
if ($LASTEXITCODE -ne 0 -or $about -notmatch 'WindowShadowTuner \d+\.\d+\.\d+') {
    throw "about output invalid"
}
& $cli selfcheck | Out-Null
if ($LASTEXITCODE -ne 0) {
    throw "CLI selfcheck failed ($LASTEXITCODE)"
}
& $cli command-inexistante 2>$null | Out-Null
if ($LASTEXITCODE -ne 2) {
    throw "unknown command should return 2 (got $LASTEXITCODE)"
}
Write-Output 'WST smoke-cli OK'
exit 0
