# Genere build\Version.generated.h : X.Y.Z en CI (APP_VERSION / -Version),
# sinon X.Y.Z[-dev][-dirty] a partir du dernier tag Git.
param([string]$RequestedVersion = $env:APP_VERSION)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$major = 1
$minor = 0
$patch = 0
$suffix = '-dev'
$version = $null

if (-not [string]::IsNullOrWhiteSpace($RequestedVersion)) {
    $version = $RequestedVersion.Trim()
    if ($version -notmatch '^v?(\d+)\.(\d+)\.(\d+)$') {
        throw "Version invalide : $RequestedVersion (attendu X.Y.Z)"
    }
    $major = [int]$Matches[1]
    $minor = [int]$Matches[2]
    $patch = [int]$Matches[3]
    $version = "$major.$minor.$patch"
} else {
    $dirty = $false
    $ahead = $true
    if (Get-Command git -ErrorAction SilentlyContinue) {
        Push-Location $root
        $oldPref = $ErrorActionPreference
        $ErrorActionPreference = 'SilentlyContinue'
        try {
            $status = & git status --porcelain --untracked-files=no 2>$null
            if ($LASTEXITCODE -eq 0 -and $status) {
                $dirty = $true
            }
            $exact = & git describe --tags --exact-match HEAD 2>$null
            $tag = $null
            if ($LASTEXITCODE -eq 0 -and $exact) {
                $tag = ($exact | Select-Object -First 1).ToString().Trim()
                $ahead = $false
            } else {
                $near = & git describe --tags --abbrev=0 2>$null
                if ($LASTEXITCODE -eq 0 -and $near) {
                    $tag = ($near | Select-Object -First 1).ToString().Trim()
                }
            }
            if ($tag -match '^v?(\d+)\.(\d+)\.(\d+)$') {
                $major = [int]$Matches[1]
                $minor = [int]$Matches[2]
                $patch = [int]$Matches[3]
            }
        } finally {
            $ErrorActionPreference = $oldPref
            Pop-Location
        }
    }
    $suffix = ''
    if ($ahead) {
        $suffix += '-dev'
    }
    if ($dirty) {
        $suffix += '-dirty'
    }
    $version = "$major.$minor.$patch$suffix"
}

$header = @"
// Genere automatiquement par tools\version.ps1 : ne pas modifier.
#pragma once
#define APP_VERSION_MAJOR $major
#define APP_VERSION_MINOR $minor
#define APP_VERSION_PATCH $patch
#define APP_VERSION_STRING "$version"
#define APP_VERSION_WSTRING L"$version"
"@
$out = Join-Path $root 'build\Version.generated.h'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $out) | Out-Null
Set-Content -Path $out -Value $header -Encoding ASCII
Write-Host "Version $version"
