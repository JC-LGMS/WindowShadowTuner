# Genere build\Version.generated.h : 1.0.<nombre de commits git>[-dirty].
# Le numero augmente donc automatiquement a chaque commit pousse, sans bump manuel.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$count = 0
$dirty = $false
if (Get-Command git -ErrorAction SilentlyContinue) {
    Push-Location $root
    try {
        $text = & git rev-list --count HEAD 2>$null
        if ($LASTEXITCODE -eq 0 -and $text) {
            $parsed = 0
            if ([int]::TryParse((($text | Select-Object -First 1) + '').Trim(), [ref]$parsed)) {
                $count = $parsed
            }
        }
        $status = & git status --porcelain --untracked-files=no 2>$null
        if ($LASTEXITCODE -eq 0 -and $status) {
            $dirty = $true
        }
    } finally {
        Pop-Location
    }
}
$major = 1
$minor = 0
$patch = $count
$suffix = if ($dirty) { '-dirty' } else { '' }
$version = "$major.$minor.$patch$suffix"
$header = @"
// Genere automatiquement par tools\version.ps1 : ne pas modifier.
#pragma once
#define WST_VERSION_MAJOR $major
#define WST_VERSION_MINOR $minor
#define WST_VERSION_PATCH $patch
#define WST_VERSION_STRING "$version"
#define WST_VERSION_WSTRING L"$version"
"@
$out = Join-Path $root 'build\Version.generated.h'
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $out) | Out-Null
Set-Content -Path $out -Value $header -Encoding ASCII
Write-Host "Version $version"
