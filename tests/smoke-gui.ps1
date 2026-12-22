# SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
# Test de fumee de l'interface graphique (manuel, hors CI) :
# lance WindowShadowTunerGui.exe, verifie la fenetre et ses controles
# (dont les boutons A propos et Reinitialiser), ouvre puis ferme le panneau
# A propos, puis ferme l'interface. Ne modifie ni le reglage des ombres ni la
# tache planifiee ; refuse de s'executer si l'interface est deja ouverte.
$ErrorActionPreference = 'Stop'

$root = Split-Path $PSScriptRoot -Parent
$gui = Join-Path $root 'bin\WindowShadowTunerGui.exe'
if (-not (Test-Path $gui)) {
    throw "Interface introuvable : $gui (lancer build.cmd)"
}
$existing = Get-Process -Name 'WindowShadowTunerGui' -ErrorAction SilentlyContinue
if ($existing) {
    throw "WindowShadowTunerGui.exe est deja ouvert (PID $($existing[0].Id)) : fermez-le avant le test (le script n'arrete aucun processus existant)."
}

Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public static class WstSmokeNative {
    public delegate bool EnumProc(IntPtr hwnd, IntPtr lParam);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr lParam);
    [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr parent, EnumProc cb, IntPtr lParam);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassNameW(IntPtr hwnd, StringBuilder sb, int max);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowTextW(IntPtr hwnd, StringBuilder sb, int max);
    [DllImport("user32.dll")] public static extern int GetDlgCtrlID(IntPtr hwnd);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr hwnd, uint msg, IntPtr wParam, IntPtr lParam);

    public static string ClassOf(IntPtr hwnd) {
        var sb = new StringBuilder(128);
        GetClassNameW(hwnd, sb, sb.Capacity);
        return sb.ToString();
    }
    public static string TitleOf(IntPtr hwnd) {
        var sb = new StringBuilder(256);
        GetWindowTextW(hwnd, sb, sb.Capacity);
        return sb.ToString();
    }
    public static IntPtr FindWindow(uint pid, string cls) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, l) => {
            uint p;
            GetWindowThreadProcessId(h, out p);
            if (p == pid && IsWindowVisible(h) && ClassOf(h) == cls) {
                found = h;
                return false;
            }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static int[] ChildIds(IntPtr parent) {
        var ids = new List<int>();
        EnumChildWindows(parent, (h, l) => { ids.Add(GetDlgCtrlID(h)); return true; }, IntPtr.Zero);
        return ids.ToArray();
    }
    public static IntPtr ChildById(IntPtr parent, int id) {
        IntPtr found = IntPtr.Zero;
        EnumChildWindows(parent, (h, l) => {
            if (GetDlgCtrlID(h) == id) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
}
'@

function Wait-ForWindow([uint32]$ProcessId, [string]$ClassName, [int]$TimeoutMs) {
    $deadline = [DateTime]::UtcNow.AddMilliseconds($TimeoutMs)
    while ([DateTime]::UtcNow -lt $deadline) {
        $h = [WstSmokeNative]::FindWindow($ProcessId, $ClassName)
        if ($h -ne [IntPtr]::Zero) { return $h }
        Start-Sleep -Milliseconds 100
    }
    return [IntPtr]::Zero
}

$p = Start-Process -FilePath $gui -PassThru
try {
    $main = Wait-ForWindow ([uint32]$p.Id) 'WindowShadowTunerGuiWindow' 8000
    if ($main -eq [IntPtr]::Zero) {
        if ($p.HasExited) {
            throw "L'interface s'est fermee au demarrage (code $($p.ExitCode)) ; une autre instance est peut-etre ouverte."
        }
        throw "Fenetre principale introuvable apres 8 s."
    }
    $title = [WstSmokeNative]::TitleOf($main)
    if ([string]::IsNullOrWhiteSpace($title)) {
        throw "Titre de la fenetre principale vide."
    }

    # Les controles sont crees dans WM_CREATE ; laisser un court instant.
    $ids = @()
    for ($i = 0; $i -lt 30; $i++) {
        $ids = [WstSmokeNative]::ChildIds($main)
        if ($ids -contains 113 -and $ids -contains 114) { break }
        Start-Sleep -Milliseconds 100
    }
    foreach ($required in 101, 113, 114) {
        if ($ids -notcontains $required) {
            throw "Controle $required introuvable (trouves : $($ids -join ', '))."
        }
    }

    $aboutButton = [WstSmokeNative]::ChildById($main, 113)
    if ($aboutButton -eq [IntPtr]::Zero) { throw "Bouton A propos introuvable." }
    [void][WstSmokeNative]::PostMessageW($aboutButton, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero)
    $about = Wait-ForWindow ([uint32]$p.Id) 'WindowShadowTunerAbout' 5000
    if ($about -eq [IntPtr]::Zero) { throw "Panneau A propos non ouvert apres le clic." }
    $aboutTitle = [WstSmokeNative]::TitleOf($about)
    if ([string]::IsNullOrWhiteSpace($aboutTitle)) { throw "Titre du panneau A propos vide." }

    # Clavier : Tab ne ferme pas, Echap ferme, Entree sur Fermer ferme.
    function Close-About([IntPtr]$h) {
        $deadline = [DateTime]::UtcNow.AddMilliseconds(5000)
        while ([DateTime]::UtcNow -lt $deadline) {
            if ([WstSmokeNative]::FindWindow([uint32]$p.Id, 'WindowShadowTunerAbout') -eq [IntPtr]::Zero) { return $true }
            Start-Sleep -Milliseconds 100
        }
        return $false
    }
    [void][WstSmokeNative]::PostMessageW($about, 0x0100, [IntPtr]0x09, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 150
    if ([WstSmokeNative]::FindWindow([uint32]$p.Id, 'WindowShadowTunerAbout') -eq [IntPtr]::Zero) {
        throw "Tab a ferme le panneau A propos."
    }
    [void][WstSmokeNative]::PostMessageW($about, 0x0100, [IntPtr]0x1B, [IntPtr]::Zero)
    if (-not (Close-About $about)) { throw "Panneau A propos non ferme apres Echap." }
    [void][WstSmokeNative]::PostMessageW($aboutButton, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero)
    $about = Wait-ForWindow ([uint32]$p.Id) 'WindowShadowTunerAbout' 5000
    if ($about -eq [IntPtr]::Zero) { throw "Panneau A propos non rouvert." }
    [void][WstSmokeNative]::PostMessageW($about, 0x0100, [IntPtr]0x0D, [IntPtr]::Zero)
    if (-not (Close-About $about)) { throw "Panneau A propos non ferme apres Entree sur Fermer." }
    if ($p.HasExited) { throw "L'interface s'est fermee en fermant le panneau A propos." }
    [void][WstSmokeNative]::PostMessageW($aboutButton, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero)
    $about = Wait-ForWindow ([uint32]$p.Id) 'WindowShadowTunerAbout' 5000
    if ($about -eq [IntPtr]::Zero) { throw "Panneau A propos non rouvert." }
    [void][WstSmokeNative]::PostMessageW($about, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
    if (-not (Close-About $about)) { throw "Panneau A propos non ferme apres WM_CLOSE." }
    if ($p.HasExited) { throw "L'interface s'est fermee en fermant le panneau A propos." }

    [void][WstSmokeNative]::PostMessageW($main, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
    if (-not $p.WaitForExit(5000)) {
        throw "L'interface ne s'est pas fermee apres WM_CLOSE."
    }
    Write-Output 'WST smoke-gui OK'
    exit 0
} finally {
    if ($p -and -not $p.HasExited) {
        try { $p.Kill() } catch { }
    }
}
