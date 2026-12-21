// SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
// WindowShadowTunerPayload.cpp
// Injecté dans dwm.exe par WindowShadowTuner.exe.
// Ajuste la taille/le flou et l'intensité des ombres natives des fenêtres.
//
// Principe : on accroche CWindowBorder::GetShadowParameters (uDWM.dll), qui
// calcule les rayons et les opacités des ombres de chaque fenêtre, et on met
// ses sorties à l'échelle. On accroche aussi
// CWindowBorder::CCachedBorderBrush::GetBorderBrush pour glisser la clé du
// réglage dans la couleur de bordure : DWM met les pinceaux en cache sans
// inclure les paramètres d'ombre, et peut sinon resservir un pinceau calculé
// avec d'anciennes valeurs (barres de titre sombres notamment). Pour que les
// fenêtres déjà ouvertes reprennent les nouvelles valeurs, on force DWM à
// reconstruire ses ombres en cache par une bascule rapide de
// SPI_SETDROPSHADOW (sans écriture dans le profil).
//
// L'idée du hook, la mise à l'échelle des paramètres et la méthode de
// rafraîchissement sont adaptées du mod Windhawk « Windows Shadows Tuner » de
// HaVeN80 (GPL-3.0) : https://github.com/ramensoftware/windhawk-mods
//
// Licence : GPL-3.0-or-later (voir LICENSE).

#include <windows.h>
#include <unknwn.h>

#include <algorithm>
#include <atomic>
#include <cstring>

#include "MinHook.h"
#include "../WindowShadowShared.h"

namespace {

// Cible uDWM et constantes associées : voir WindowShadowShared.h
// (wst::kUdwmVersion, kUdwmTimeDateStamp, kUdwmSizeOfImage,
// kUdwmGetShadowParametersRva, kUdwmExpectedPrologue).

// void CWindowBorder::GetShadowParameters(ShadowStyle style, int dpi,
//                                         float* radius1, float* radius2,
//                                         float* alpha1, float* alpha2)
using GetShadowParameters_t =
    void(__cdecl*)(int, int, float*, float*, float*, float*);
GetShadowParameters_t g_getShadowParametersOriginal = nullptr;

// HRESULT __cdecl CWindowBorder::CCachedBorderBrush::GetBorderBrush(
//     float radius, int dpi, const D3DCOLORVALUE& color, int borderStyle,
//     int shadowStyle, std::shared_ptr<CCachedBorderBrush>* output)
using GetBorderBrush_t =
    HRESULT(__cdecl*)(float, int, const void*, int, int, void*);
GetBorderBrush_t g_getBorderBrushOriginal = nullptr;

// Réglage appliqué, publié en une seule valeur atomique : bit 0 = activé,
// bits 1..9 = intensité (0..300), bits 10..17 = taille (50..150). Échelles et
// clé de cache en dérivent, donc un pinceau construit sous une clé utilise
// toujours les paramètres de cette même clé.
std::atomic<uint64_t> g_applied{0};

struct EffectiveScales {
    float opacity;
    float size;
};

uint64_t PackApplied(bool enabled, DWORD intensity, DWORD size) {
    return (enabled ? 1ull : 0ull) |
           (static_cast<uint64_t>(intensity) << 1) |
           (static_cast<uint64_t>(size) << 10);
}

EffectiveScales EffectiveFromPacked(uint64_t packed) {
    if ((packed & 1u) == 0) {
        return {1.0f, 1.0f};
    }
    const DWORD intensity = static_cast<DWORD>((packed >> 1) & 0x1FFu);
    const DWORD size = static_cast<DWORD>((packed >> 10) & 0xFFu);
    return {intensity / 100.0f, size / 100.0f};
}

// Instantané pris à l'entrée de GetBorderBrush : GetShadowParameters, appelé
// pendant la construction du pinceau, lit le même réglage que la clé couleur.
thread_local uint64_t t_brushApplied = 0;
thread_local bool t_inBorderBrush = false;

// ---------------------------------------------------------------------------
// Hook
// ---------------------------------------------------------------------------
void __cdecl GetShadowParameters_Hook(int style, int dpi, float* radius1,
                                      float* radius2, float* alpha1,
                                      float* alpha2) {
    g_getShadowParametersOriginal(style, dpi, radius1, radius2, alpha1, alpha2);

    const uint64_t applied =
        t_inBorderBrush ? t_brushApplied
                        : g_applied.load(std::memory_order_acquire);
    const EffectiveScales scales = EffectiveFromPacked(applied);
    if (scales.size == 1.0f && scales.opacity == 1.0f) {
        return;
    }

    *radius1 *= scales.size;
    *radius2 *= scales.size;
    *alpha1 = std::clamp(*alpha1 * scales.opacity, 0.0f, 1.0f);
    *alpha2 = std::clamp(*alpha2 * scales.opacity, 0.0f, 1.0f);
}

HRESULT __cdecl GetBorderBrush_Hook(float radius, int dpi, const void* color,
                                    int borderStyle, int shadowStyle,
                                    void* output) {
    if (shadowStyle == 0 || !color) {
        return g_getBorderBrushOriginal(radius, dpi, color, borderStyle,
                                        shadowStyle, output);
    }

    const uint64_t applied = g_applied.load(std::memory_order_acquire);
    const bool enabled = (applied & 1u) != 0;
    const DWORD intensity = static_cast<DWORD>((applied >> 1) & 0x1FFu);
    const DWORD size = static_cast<DWORD>((applied >> 10) & 0xFFu);
    const unsigned key = wst::ShadowCacheKey(enabled, intensity, size);

    float keyed[4];
    const void* effectiveColor = color;
    if (key != 0) {
        wst::MakeKeyedShadowColor(static_cast<const float*>(color), keyed, key);
        effectiveColor = keyed;
    }

    const uint64_t previousApplied = t_brushApplied;
    const bool wasInBrush = t_inBorderBrush;
    t_brushApplied = applied;
    t_inBorderBrush = true;
    const HRESULT result = g_getBorderBrushOriginal(
        radius, dpi, effectiveColor, borderStyle, shadowStyle, output);
    t_brushApplied = previousApplied;
    t_inBorderBrush = wasInBrush;
    return result;
}

// ---------------------------------------------------------------------------
// Réglage appliqué
// ---------------------------------------------------------------------------
// Inspiré de RequestDwmRefresh du mod : DWM ne recharge ses ressources
// d'ombre qu'après un changement du réglage système. On bascule donc
// brièvement « Afficher les ombres sous les fenêtres » (sans fWinIni, donc
// sans écrire dans le profil) puis on le remet, uniquement s'il est actif.
// Vrai si la bascule a été exécutée (réglage actif), faux si les ombres sont
// désactivées globalement.
bool RequestDwmRefresh() {
    BOOL shadows = FALSE;
    if (!SystemParametersInfoW(SPI_GETDROPSHADOW, 0, &shadows, 0) ||
        !shadows) {
        return false;
    }

    SystemParametersInfoW(SPI_SETDROPSHADOW, 0,
                          reinterpret_cast<PVOID>(FALSE), 0);
    // DWM libère ses ressources d'ombre au prochain rendu. Attendre assez
    // longtemps pour que DWM traite le passage à FALSE même sous charge CPU
    // (100 ms suffisaient à vide mais pas sous charge : ombres figées).
    Sleep(300);
    SystemParametersInfoW(SPI_SETDROPSHADOW, 0,
                          reinterpret_cast<PVOID>(TRUE), 0);
    return true;
}

// Publie le réglage (échelles et clé de cache) ; retourne true si les valeurs
// effectives ont changé (il faut alors reconstruire les ombres via DWM).
bool ApplyRequestedScales(wst::SharedState* shared) {
    const bool enabled = shared->enabled != 0;
    const DWORD intensity = std::clamp(shared->intensity, wst::kIntensityMin,
                                       wst::kIntensityMax);
    const DWORD size =
        std::clamp(shared->size, wst::kSizeMin, wst::kSizeMax);

    const uint64_t next = PackApplied(enabled, intensity, size);
    const uint64_t previous =
        g_applied.exchange(next, std::memory_order_acq_rel);
    shared->appliedEnabled = enabled ? 1 : 0;
    shared->appliedIntensity = intensity;
    shared->appliedSize = size;
    const EffectiveScales oldScales = EffectiveFromPacked(previous);
    const EffectiveScales newScales = EffectiveFromPacked(next);
    return oldScales.opacity != newScales.opacity ||
           oldScales.size != newScales.size;
}

// ---------------------------------------------------------------------------
// Vérification de la cible
// ---------------------------------------------------------------------------
bool CheckUdwmBuild(HMODULE module, wchar_t* error, size_t errorCount) {
    const auto* base = reinterpret_cast<const BYTE*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        _snwprintf_s(error, errorCount, _TRUNCATE,
                     L"uDWM.dll: invalid DOS header");
        return false;
    }
    const auto* nt =
        reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) {
        _snwprintf_s(error, errorCount, _TRUNCATE,
                     L"uDWM.dll: invalid PE header");
        return false;
    }
    if (nt->FileHeader.TimeDateStamp != wst::kUdwmTimeDateStamp ||
        nt->OptionalHeader.SizeOfImage != wst::kUdwmSizeOfImage) {
        _snwprintf_s(error, errorCount, _TRUNCATE,
                     L"uDWM.dll: unsupported build (timestamp 0x%08lX, "
                     L"image 0x%lX)",
                     nt->FileHeader.TimeDateStamp,
                     static_cast<unsigned long>(nt->OptionalHeader.SizeOfImage));
        return false;
    }
    if (memcmp(base + wst::kUdwmGetShadowParametersRva,
               wst::kUdwmExpectedPrologue,
               sizeof(wst::kUdwmExpectedPrologue)) != 0) {
        _snwprintf_s(error, errorCount, _TRUNCATE,
                     L"uDWM.dll: GetShadowParameters prologue mismatch at "
                     L"RVA 0x%lX",
                     static_cast<unsigned long>(
                         wst::kUdwmGetShadowParametersRva));
        return false;
    }
    if (memcmp(base + wst::kUdwmGetBorderBrushRva,
               wst::kUdwmExpectedBorderBrushPrologue,
               sizeof(wst::kUdwmExpectedBorderBrushPrologue)) != 0) {
        _snwprintf_s(error, errorCount, _TRUNCATE,
                     L"uDWM.dll: GetBorderBrush prologue mismatch at "
                     L"RVA 0x%lX",
                     static_cast<unsigned long>(wst::kUdwmGetBorderBrushRva));
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Thread de travail
// ---------------------------------------------------------------------------
DWORD WINAPI WorkerThread(LPVOID) {
    // Le CLI crée la section avant d'injecter. Il peut y avoir un petit délai
    // entre la création du thread distant et l'exécution de DllMain.
    HANDLE mapping = nullptr;
    for (int i = 0; i < 100 && !mapping; i++) {
        mapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE,
                                   wst::kSharedName);
        if (!mapping) {
            Sleep(20);
        }
    }
    if (!mapping) {
        return 0;
    }
    auto* shared = static_cast<wst::SharedState*>(MapViewOfFile(
        mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
        sizeof(wst::SharedState)));
    if (!shared) {
        CloseHandle(mapping);
        return 0;
    }

    // Événement de réveil créé par le CLI avec la section. Absent (repli) :
    // le payload interroge la requête toutes les 100 ms.
    HANDLE notify = nullptr;
    for (int i = 0; i < 50 && !notify; i++) {
        notify = OpenEventW(SYNCHRONIZE, FALSE, wst::kEventName);
        if (!notify) {
            Sleep(20);
        }
    }

    wchar_t error[240] = L"";
    bool hooked = false;

    // uDWM.dll est normalement déjà chargé ; après un redémarrage de dwm.exe
    // déclenché par « reload », on patiente quelques secondes s'il ne l'est
    // pas encore.
    HMODULE udwm = nullptr;
    for (int i = 0; i < 100 && !udwm; i++) {
        udwm = GetModuleHandleW(L"uDWM.dll");
        if (!udwm) {
            Sleep(50);
        }
    }
    if (!udwm) {
        wcscpy_s(error, L"uDWM.dll not found in dwm.exe");
    } else if (!CheckUdwmBuild(udwm, error, ARRAYSIZE(error))) {
        // error déjà renseignée
    } else if (MH_Initialize() != MH_OK) {
        wcscpy_s(error, L"MinHook: init failed");
    } else {
        auto* shadowTarget = reinterpret_cast<LPVOID>(
            reinterpret_cast<BYTE*>(udwm) + wst::kUdwmGetShadowParametersRva);
        auto* borderTarget = reinterpret_cast<LPVOID>(
            reinterpret_cast<BYTE*>(udwm) + wst::kUdwmGetBorderBrushRva);
        MH_STATUS status = MH_CreateHook(
            shadowTarget, reinterpret_cast<LPVOID>(&GetShadowParameters_Hook),
            reinterpret_cast<LPVOID*>(&g_getShadowParametersOriginal));
        if (status == MH_OK) {
            status = MH_CreateHook(
                borderTarget, reinterpret_cast<LPVOID>(&GetBorderBrush_Hook),
                reinterpret_cast<LPVOID*>(&g_getBorderBrushOriginal));
        }
        if (status != MH_OK) {
            _snwprintf_s(error, ARRAYSIZE(error), _TRUNCATE,
                         L"MinHook: hook creation failed (%d)",
                         static_cast<int>(status));
        } else {
            status = MH_EnableHook(shadowTarget);
            if (status == MH_OK) {
                status = MH_EnableHook(borderTarget);
            }
            if (status != MH_OK) {
                _snwprintf_s(error, ARRAYSIZE(error), _TRUNCATE,
                             L"MinHook: hook enable failed (%d)",
                             static_cast<int>(status));
            } else {
                hooked = true;
            }
        }
    }

    if (!hooked) {
        wcsncpy_s(shared->message, error, _TRUNCATE);
        InterlockedExchange(&shared->ready, 2);
        // On ne ferme pas la section : tant que dwm.exe vit, le CLI peut lire
        // le refus (et ne réinjectera pas inutilement le payload).
        return 0;
    }

    // État initial puis publication. L'ordre importe : le CLI et l'interface
    // attendent appliedSeq == requestSeq avant de considérer le réglage
    // appliqué. La reconstruction des ombres (≈ 300 ms) est lancée après
    // l'ack, pour ne pas bloquer inutilement l'appelant.
    LONG seq = InterlockedCompareExchange(&shared->requestSeq, 0, 0);
    const bool initialChanged = ApplyRequestedScales(shared);
    InterlockedExchange(&shared->appliedSeq, seq);
    _snwprintf_s(shared->message, ARRAYSIZE(shared->message), _TRUNCATE,
                 L"uDWM %s", wst::kUdwmVersion);
    InterlockedExchange(&shared->ready, 1);
    if (initialChanged && RequestDwmRefresh()) {
        InterlockedIncrement(&shared->refreshCount);
    }

    LONG lastSeq = seq;
    for (;;) {
        // Endormi entre deux réglages : aucun réveil périodique dans dwm.exe
        // quand l'événement existe. Repli : interrogation toutes les 100 ms.
        if (notify) {
            WaitForSingleObject(notify, INFINITE);
        } else {
            Sleep(100);
        }
        seq = InterlockedCompareExchange(&shared->requestSeq, 0, 0);
        if (seq == lastSeq) {
            continue;
        }
        const bool changed = ApplyRequestedScales(shared);
        InterlockedExchange(&shared->appliedSeq, seq);
        lastSeq = seq;
        if (changed && RequestDwmRefresh()) {
            InterlockedIncrement(&shared->refreshCount);
        }
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        HANDLE thread =
            CreateThread(nullptr, 0, WorkerThread, nullptr, 0, nullptr);
        if (thread) {
            CloseHandle(thread);
        }
    }
    return TRUE;
}
