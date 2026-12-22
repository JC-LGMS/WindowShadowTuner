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
if ($LASTEXITCODE -ne 0 -or $help -notmatch 'update-check' -or $help -notmatch 'selfcheck' -or $help -notmatch '\breset\b' -or $help -notmatch '--json') {
    throw "help output invalid"
}
$about = (& $cli about | Out-String)
if ($LASTEXITCODE -ne 0 -or $about -notmatch 'WindowShadowTuner \d+\.\d+\.\d+') {
    throw "about output invalid"
}
$statusJson = (& $cli status --json | Out-String)
if ($LASTEXITCODE -ne 0) {
    throw "status --json failed ($LASTEXITCODE)"
}
$status = $statusJson | ConvertFrom-Json
$isInt = { param($v) ($v -is [int]) -or ($v -is [long]) }
if ($status.version -notmatch '^\d+\.\d+\.\d+' -or
    $status.enabled -isnot [bool] -or
    -not (& $isInt $status.intensity) -or $status.intensity -lt 0 -or $status.intensity -gt 300 -or
    -not (& $isInt $status.size) -or $status.size -lt 0 -or $status.size -gt 150 -or
    $status.autostart -notin @('enabled','disabled','stale','absent') -or
    [string]::IsNullOrWhiteSpace($status.udwmVersion) -or
    $status.payload -isnot [pscustomobject] -or
    $status.payload.present -isnot [bool] -or
    $status.payload.state -notin @('absent','initializing','refused','ready')) {
    throw "status --json output invalid: $statusJson"
}
& $cli status --option-invalide 2>$null | Out-Null
if ($LASTEXITCODE -ne 2) {
    throw "status with unknown option should return 2 (got $LASTEXITCODE)"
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
