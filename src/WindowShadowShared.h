// SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
// WindowShadowShared.h — constantes et état partagé entre le CLI, l'interface,
// le payload injecté dans dwm.exe et l'auto-test.
//
// Pourquoi une section partagée : dwm.exe s'exécute dans un autre compte que
// l'utilisateur (DWM-1) ; son HKCU et le nôtre ne sont pas le même, et le CLI
// n'a pas besoin d'être administrateur pour ajuster un payload déjà chargé.
// La section est créée avec une DACL « Everyone : accès total » car elle est
// locale à la session (Local\\) et ne porte qu'un réglage cosmétique.

#pragma once

#include <windows.h>

namespace wst {

constexpr wchar_t kSharedName[] = L"Local\\WindowShadowTunerShared";
// Événement auto-reset signalé après chaque publication de requête : il
// réveille le payload (endormi entre deux réglages). Sans lui (repli), le
// payload interroge la requête toutes les 100 ms.
constexpr wchar_t kEventName[] = L"Local\\WindowShadowTunerEvent";
// Mutex qui sérialise les publications de requêtes entre le CLI et l'interface
// (écriture des champs + incrément de requestSeq + signalement de l'événement).
constexpr wchar_t kRequestMutexName[] = L"Local\\WindowShadowTunerRequest";

// Bornes des réglages, en pourcentage de l'ombre d'origine.
constexpr DWORD kIntensityMin = 0;
constexpr DWORD kIntensityMax = 300;
constexpr DWORD kSizeMin = 50;
constexpr DWORD kSizeMax = 150;
constexpr DWORD kDefaultIntensity = 100;
constexpr DWORD kDefaultSize = 100;

// Cible uDWM prise en charge : Windows 11 26H2, uDWM 10.0.26100.9949.
// Seule source de vérité : à mettre à jour ici après une mise à jour Windows
// (voir README.md, « Mettre à jour après une mise à jour Windows »).
constexpr wchar_t kUdwmVersion[] = L"10.0.26100.9949";
constexpr DWORD kUdwmTimeDateStamp = 0xD38D6597;
constexpr DWORD kUdwmSizeOfImage = 0x150000;
constexpr DWORD kUdwmGetShadowParametersRva = 0x1723C;
constexpr BYTE kUdwmExpectedPrologue[] = {
    0x4C, 0x8B, 0x54, 0x24, 0x28, 0x33, 0xC0, 0x4C,
    0x8B, 0x5C, 0x24, 0x30, 0x41, 0x89, 0x00, 0x41,
    0x89, 0x01, 0x41, 0x89, 0x02, 0x41, 0x89, 0x03,
};

// Disposition commune au CLI, à l'interface et au payload (même architecture
// x64).
struct SharedState {
    // Requête, écrite par le CLI ou l'interface puis publiée par
    // InterlockedIncrement sous le mutex kRequestMutexName.
    volatile LONG requestSeq;
    DWORD enabled;      // 0 = ombres d'origine, 1 = réglage appliqué
    DWORD intensity;    // % de l'opacité d'origine (0..kIntensityMax)
    DWORD size;         // % de l'étendue et du flou d'origine (kSizeMin..kSizeMax)

    // Réponse, écrite par le payload.
    volatile LONG ready;       // 0 = en cours, 1 = hooks installés, 2 = refusé
    volatile LONG appliedSeq;  // dernier requestSeq appliqué
    wchar_t message[240];      // état ou motif de refus
};

}  // namespace wst
