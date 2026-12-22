// SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
// tools\selfcheck.cpp — vérification du payload sans toucher à dwm.exe :
// charge uDWM.dll et le payload dans ce processus de test, pilote la section
// partagée comme le fait le CLI, puis appelle GetShadowParameters et contrôle
// que les rayons et opacités sont bien mis à l'échelle.
//
// À lancer via tools\selfcheck.cmd, payload non actif dans dwm.exe de
// préférence (le test refuse de s'exécuter si la section existe déjà).

#include <windows.h>
#include <fcntl.h>
#include <io.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "../src/common/WindowShadowShared.h"

namespace {

using GetShadowParameters_t =
    void(__cdecl*)(int, int, float*, float*, float*, float*);

int g_failures = 0;
HANDLE g_notify = nullptr;  // événement de réveil du payload

bool Near(float a, float b) {
    return fabsf(a - b) < 1e-3f;
}

void Check(bool ok, const wchar_t* label) {
    wprintf(L"  [%s] %s\n", ok ? L"OK" : L"ECHEC", label);
    if (!ok) {
        g_failures++;
    }
}

bool WaitApplied(const wst::SharedState* shared, LONG seq, DWORD timeoutMs) {
    const ULONGLONG start = GetTickCount64();
    while (InterlockedCompareExchange(
               const_cast<volatile LONG*>(&shared->appliedSeq), 0, 0) != seq) {
        if (GetTickCount64() - start >= timeoutMs) {
            return false;
        }
        Sleep(20);
    }
    return true;
}

struct PendingRequest {
    LONG refreshBefore = 0;
    LONG seq = 0;
};

PendingRequest Request(wst::SharedState* shared, DWORD enabled,
                      DWORD intensity, DWORD size) {
    PendingRequest req;
    req.refreshBefore = wst::ReadRefreshSeq(shared);
    InterlockedExchange64(&shared->request,
                          wst::PackRequest(enabled != 0, intensity, size));
    req.seq = InterlockedIncrement(&shared->requestSeq);
    if (g_notify) {
        SetEvent(g_notify);
    }
    return req;
}

bool WaitAppliedAndRefresh(wst::SharedState* shared,
                           const PendingRequest& req, DWORD timeoutMs) {
    if (!WaitApplied(shared, req.seq, timeoutMs)) {
        return false;
    }
    if (wst::ReadRefreshSeq(shared) != req.refreshBefore) {
        wst::RefreshDropShadowSetting();
    }
    return true;
}

struct Sample {
    float r1 = 0;
    float r2 = 0;
    float a1 = 0;
    float a2 = 0;
};

Sample Call(GetShadowParameters_t fn) {
    Sample s;
    fn(3, 96, &s.r1, &s.r2, &s.a1, &s.a2);
    return s;
}

bool CheckScaled(const Sample& actual, const Sample& base, float sizeScale,
                 float opacityScale) {
    return Near(actual.r1, base.r1 * sizeScale) &&
           Near(actual.r2, base.r2 * sizeScale) &&
           Near(actual.a1, base.a1 * opacityScale > 1.0f
                               ? 1.0f
                               : base.a1 * opacityScale) &&
           Near(actual.a2, base.a2 * opacityScale > 1.0f
                               ? 1.0f
                               : base.a2 * opacityScale);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_U8TEXT);
    bool logicOnly = false;
    const wchar_t* payloadPath = L"bin\\WindowShadowTunerPayload.dll";
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--logic-only") == 0) {
            logicOnly = true;
        } else {
            payloadPath = argv[i];
        }
    }

    HMODULE udwm = nullptr;
    GetShadowParameters_t fn = nullptr;

    // Clé de cache et couleur codée (logique pure, sans uDWM).
    bool keysOk = true;
    bool seen[1u << 16] = {};
    for (DWORD intensity = wst::kIntensityMin; intensity <= wst::kIntensityMax;
         ++intensity) {
        for (DWORD size = wst::kSizeMin; size <= wst::kSizeMax; ++size) {
            const unsigned key = wst::ShadowCacheKey(true, intensity, size);
            const bool neutral = intensity == wst::kDefaultIntensity &&
                                 size == wst::kDefaultSize;
            if (neutral != (key == 0) || key > 0xFFFFu ||
                (key != 0 && seen[key])) {
                keysOk = false;
            }
            if (key != 0) {
                seen[key] = true;
            }
        }
    }
    keysOk = keysOk && wst::ShadowCacheKey(false, 50, 130) == 0;
    Check(keysOk, L"clé de cache : 0 pour l'ombre d'origine, unique sur 16 bits");

    const float input[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float out[4] = {};
    const unsigned testKey = wst::ShadowCacheKey(true, 150, 120);
    wst::MakeKeyedShadowColor(input, out, testKey);
    Check(input[0] == 0.0f && input[1] == 0.0f && input[2] == 0.0f &&
              input[3] == 1.0f && out[3] == 1.0f &&
              memcmp(input, out, sizeof(out)) != 0,
          L"couleur codée : clé non nulle -> couleur distincte, entrée intacte");
    float same[4] = {};
    wst::MakeKeyedShadowColor(input, same, 0);
    Check(memcmp(input, same, sizeof(same)) == 0,
          L"couleur codée : clé nulle -> couleur inchangée");
    const float typical[4] = {0.2f, 0.3f, 0.4f, 1.0f};
    float keyed[4] = {};
    wst::MakeKeyedShadowColor(typical, keyed, testKey);
    bool close = true;
    for (int i = 0; i < 3; ++i) {
        if (fabsf(keyed[i] - typical[i]) > 0.001f) {
            close = false;
        }
    }
    Check(close && typical[0] == 0.2f && keyed[3] == 1.0f &&
              memcmp(typical, keyed, 3 * sizeof(float)) != 0,
          L"couleur codée : écart visuel négligeable");

    bool packOk = true;
    for (DWORD i = 0; i <= wst::kIntensityMax; i += 37) {
        for (DWORD z = wst::kSizeMin; z <= wst::kSizeMax; z += 25) {
            bool enabled = false;
            DWORD outIntensity = 0;
            DWORD outSize = 0;
            wst::UnpackRequest(wst::PackRequest(true, i, z), &enabled,
                               &outIntensity, &outSize);
            packOk = packOk && enabled && outIntensity == i && outSize == z;
            wst::UnpackRequest(wst::PackRequest(false, i, z), &enabled,
                               &outIntensity, &outSize);
            packOk = packOk && !enabled && outIntensity == i && outSize == z;
        }
    }
    Check(packOk, L"PackRequest/UnpackRequest : aller-retour exact");

    if (logicOnly) {
        if (g_failures == 0) {
            wprintf(L"Self-check logique OK\n");
            return 0;
        }
        wprintf(L"Self-check en échec : %d contrôle(s)\n", g_failures);
        return 1;
    }

    udwm = LoadLibraryW(L"C:\\Windows\\System32\\uDWM.dll");
    if (!udwm) {
        wprintf(L"uDWM.dll : chargement impossible (erreur %lu) - test "
                L"payload ignoré\n",
                GetLastError());
        return 3;
    }
    // Mêmes contrôles que le payload, avec les constantes partagées.
    const auto* udwmBase = reinterpret_cast<const BYTE*>(udwm);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(udwmBase);
    const auto* nt = (dos->e_magic == IMAGE_DOS_SIGNATURE)
                         ? reinterpret_cast<const IMAGE_NT_HEADERS64*>(
                               udwmBase + dos->e_lfanew)
                         : nullptr;
    if (!nt || nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->FileHeader.TimeDateStamp != wst::kUdwmTimeDateStamp ||
        nt->OptionalHeader.SizeOfImage != wst::kUdwmSizeOfImage ||
        memcmp(udwmBase + wst::kUdwmGetShadowParametersRva,
               wst::kUdwmExpectedPrologue,
               sizeof(wst::kUdwmExpectedPrologue)) != 0 ||
        memcmp(udwmBase + wst::kUdwmGetBorderBrushRva,
               wst::kUdwmExpectedBorderBrushPrologue,
               sizeof(wst::kUdwmExpectedBorderBrushPrologue)) != 0) {
        wprintf(L"uDWM.dll ne correspond pas aux constantes de "
                L"WindowShadowShared.h : test payload ignoré (mettre à jour "
                L"la cible).\n");
        return 3;
    }
    fn = reinterpret_cast<GetShadowParameters_t>(
        reinterpret_cast<const BYTE*>(udwm) + wst::kUdwmGetShadowParametersRva);

    SetLastError(0);
    HANDLE mapping = CreateFileMappingW(
        INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
        sizeof(wst::SharedState), wst::kSharedName);
    if (!mapping) {
        wprintf(L"Section partagée : création impossible (erreur %lu)\n",
                GetLastError());
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        wprintf(L"Section partagée déjà présente : un payload tourne déjà "
                L"(dwm.exe ou autre test). Test annulé pour ne pas perturber "
                L"le réglage en cours.\n");
        return 2;
    }
    auto* shared = static_cast<wst::SharedState*>(
        MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
                      sizeof(wst::SharedState)));
    if (!shared) {
        wprintf(L"Section partagée : mappage impossible (erreur %lu)\n",
                GetLastError());
        return 1;
    }
    g_notify = CreateEventW(nullptr, FALSE, FALSE, wst::kEventName);
    if (!g_notify) {
        wprintf(L"Événement de réveil : création impossible (erreur %lu)\n",
                GetLastError());
        return 1;
    }

    const Sample base = Call(fn);
    wprintf(L"Ombres d'origine (style 3) : rayons %.3f / %.3f, opacités %.3f "
            L"/ %.3f\n",
            base.r1, base.r2, base.a1, base.a2);

    const PendingRequest initial = Request(shared, 1, 50, 120);
    if (!LoadLibraryW(payloadPath)) {
        wprintf(L"Payload : chargement impossible (erreur %lu)\n",
                GetLastError());
        return 1;
    }

    LONG ready = 0;
    for (int i = 0; i < 200 && ready == 0; i++) {
        ready = InterlockedCompareExchange(&shared->ready, 0, 0);
        if (ready == 0) {
            Sleep(25);
        }
    }
    if (ready != 1) {
        wprintf(L"Payload non prêt (ready=%ld) : %s\n", ready,
                shared->message);
        return 1;
    }
    wprintf(L"Payload prêt : %s\n", shared->message);
    // MinHook doit avoir remplacé le début des deux fonctions ciblées.
    Check(memcmp(udwmBase + wst::kUdwmGetShadowParametersRva,
                 wst::kUdwmExpectedPrologue,
                 sizeof(wst::kUdwmExpectedPrologue)) != 0,
          L"hook GetShadowParameters installé");
    Check(memcmp(udwmBase + wst::kUdwmGetBorderBrushRva,
                 wst::kUdwmExpectedBorderBrushPrologue,
                 sizeof(wst::kUdwmExpectedBorderBrushPrologue)) != 0,
          L"hook GetBorderBrush installé");
    Check(WaitAppliedAndRefresh(shared, initial, 3000),
          L"requête initiale appliquée");

    Sample s = Call(fn);
    Check(CheckScaled(s, base, 1.20f, 0.50f),
          L"intensité 50 %, taille/flou 120 %");
    wprintf(L"    rayons %.3f / %.3f, opacités %.3f / %.3f\n", s.r1, s.r2,
            s.a1, s.a2);

    PendingRequest req = Request(shared, 0, 50, 120);
    Check(WaitAppliedAndRefresh(shared, req, 3000),
          L"requête « désactivé » appliquée");
    s = Call(fn);
    Check(CheckScaled(s, base, 1.0f, 1.0f), L"désactivé : valeurs d'origine");
    wprintf(L"    rayons %.3f / %.3f, opacités %.3f / %.3f\n", s.r1, s.r2,
            s.a1, s.a2);

    req = Request(shared, 1, 0, 50);
    Check(WaitAppliedAndRefresh(shared, req, 3000),
          L"requête « 0 %, taille 50 % » appliquée");
    s = Call(fn);
    Check(CheckScaled(s, base, 0.50f, 0.0f), L"intensité 0 %, taille 50 %");
    wprintf(L"    rayons %.3f / %.3f, opacités %.3f / %.3f\n", s.r1, s.r2,
            s.a1, s.a2);

    req = Request(shared, 1, 300, 150);
    Check(WaitAppliedAndRefresh(shared, req, 3000),
          L"requête « 300 %, taille 150 % » appliquée");
    s = Call(fn);
    Check(CheckScaled(s, base, 1.50f, 3.0f),
          L"intensité 300 %, taille 150 % (opacités bornées à 1)");
    wprintf(L"    rayons %.3f / %.3f, opacités %.3f / %.3f\n", s.r1, s.r2,
            s.a1, s.a2);

    req = Request(shared, 1, 300, 0);
    Check(WaitAppliedAndRefresh(shared, req, 3000),
          L"requête « 300 %, taille 0 % » appliquée");
    s = Call(fn);
    Check(CheckScaled(s, base, 0.0f, 3.0f),
          L"intensité 300 %, taille 0 % (rayons nuls, opacités bornées à 1)");
    wprintf(L"    rayons %.3f / %.3f, opacités %.3f / %.3f\n", s.r1, s.r2,
            s.a1, s.a2);

    if (g_failures == 0) {
        wprintf(L"Self-check OK\n");
        return 0;
    }
    wprintf(L"Self-check en échec : %d contrôle(s)\n", g_failures);
    return 1;
}
