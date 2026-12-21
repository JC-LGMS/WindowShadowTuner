// SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
// WindowShadowTunerPayload.cpp
// Injecté dans dwm.exe par WindowShadowTuner.exe.
// Ajuste la taille/le flou et l'intensité des ombres natives des fenêtres.
//
// Principe : on accroche CWindowBorder::GetShadowParameters (uDWM.dll), qui
// calcule les rayons et les opacités des ombres de chaque fenêtre, et on met
// ses sorties à l'échelle. Pour que les fenêtres déjà ouvertes reprennent les
// nouvelles valeurs, on force DWM à reconstruire ses ombres en cache par une
// bascule rapide de SPI_SETDROPSHADOW (sans écriture dans le profil).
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

std::atomic<float> g_sizeScale{1.0f};
std::atomic<float> g_opacityScale{1.0f};

// ---------------------------------------------------------------------------
// Hook
// ---------------------------------------------------------------------------
void __cdecl GetShadowParameters_Hook(int style, int dpi, float* radius1,
                                      float* radius2, float* alpha1,
                                      float* alpha2) {
    g_getShadowParametersOriginal(style, dpi, radius1, radius2, alpha1, alpha2);

    const float sizeScale = g_sizeScale.load(std::memory_order_relaxed);
    const float opacityScale = g_opacityScale.load(std::memory_order_relaxed);
    if (sizeScale == 1.0f && opacityScale == 1.0f) {
        return;
    }

    *radius1 *= sizeScale;
    *radius2 *= sizeScale;
    *alpha1 = std::clamp(*alpha1 * opacityScale, 0.0f, 1.0f);
    *alpha2 = std::clamp(*alpha2 * opacityScale, 0.0f, 1.0f);
}

// ---------------------------------------------------------------------------
// Réglage appliqué
// ---------------------------------------------------------------------------
// Inspiré de RequestDwmRefresh du mod : DWM ne recharge ses ressources
// d'ombre qu'après un changement du réglage système. On bascule donc
// brièvement « Afficher les ombres sous les fenêtres » (sans fWinIni, donc
// sans écrire dans le profil) puis on le remet, uniquement s'il est actif.
void RequestDwmRefresh() {
    BOOL shadows = FALSE;
    if (!SystemParametersInfoW(SPI_GETDROPSHADOW, 0, &shadows, 0) ||
        !shadows) {
        return;
    }

    SystemParametersInfoW(SPI_SETDROPSHADOW, 0,
                          reinterpret_cast<PVOID>(FALSE), 0);
    // DWM libère ses ressources d'ombre au prochain rendu.
    Sleep(100);
    SystemParametersInfoW(SPI_SETDROPSHADOW, 0,
                          reinterpret_cast<PVOID>(TRUE), 0);
}

// Met à jour les échelles atomiques lues par le hook ; retourne true si elles
// ont changé (il faut alors reconstruire les ombres en cache via DWM).
bool ApplyRequestedScales(const wst::SharedState* shared) {
    const bool enabled = shared->enabled != 0;
    const DWORD intensity = std::clamp(shared->intensity, wst::kIntensityMin,
                                       wst::kIntensityMax);
    const DWORD size =
        std::clamp(shared->size, wst::kSizeMin, wst::kSizeMax);

    const float newOpacity = enabled ? intensity / 100.0f : 1.0f;
    const float newSize = enabled ? size / 100.0f : 1.0f;

    const float oldOpacity = g_opacityScale.exchange(newOpacity);
    const float oldSize = g_sizeScale.exchange(newSize);
    return oldOpacity != newOpacity || oldSize != newSize;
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
                     L"uDWM.dll: prologue mismatch at RVA 0x%lX",
                     static_cast<unsigned long>(
                         wst::kUdwmGetShadowParametersRva));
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
        auto* target = reinterpret_cast<LPVOID>(
            reinterpret_cast<BYTE*>(udwm) + wst::kUdwmGetShadowParametersRva);
        const MH_STATUS created = MH_CreateHook(
            target, reinterpret_cast<LPVOID>(&GetShadowParameters_Hook),
            reinterpret_cast<LPVOID*>(&g_getShadowParametersOriginal));
        if (created != MH_OK) {
            _snwprintf_s(error, ARRAYSIZE(error), _TRUNCATE,
                         L"MinHook: hook creation failed (%d)",
                         static_cast<int>(created));
        } else {
            const MH_STATUS enabled = MH_EnableHook(target);
            if (enabled != MH_OK) {
                _snwprintf_s(error, ARRAYSIZE(error), _TRUNCATE,
                             L"MinHook: hook enable failed (%d)",
                             static_cast<int>(enabled));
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
    // appliqué. La reconstruction des ombres (110 ms) est lancée après l'ack,
    // pour ne pas bloquer inutilement l'appelant.
    LONG seq = InterlockedCompareExchange(&shared->requestSeq, 0, 0);
    const bool initialChanged = ApplyRequestedScales(shared);
    InterlockedExchange(&shared->appliedSeq, seq);
    _snwprintf_s(shared->message, ARRAYSIZE(shared->message), _TRUNCATE,
                 L"uDWM %s", wst::kUdwmVersion);
    InterlockedExchange(&shared->ready, 1);
    if (initialChanged) {
        RequestDwmRefresh();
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
        if (changed) {
            RequestDwmRefresh();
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
