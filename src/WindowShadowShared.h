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

#include <algorithm>
#include <cstdint>
#include <cstring>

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
constexpr DWORD kSizeMin = 0;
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

// CWindowBorder::CCachedBorderBrush::GetBorderBrush(float radius, int dpi,
//     const D3DCOLORVALUE& color, BorderStyle, ShadowStyle,
//     std::shared_ptr<CCachedBorderBrush>* output)
// DWM met les pinceaux de bordure en cache par (rayon, dpi, couleur, styles).
constexpr DWORD kUdwmGetBorderBrushRva = 0x1B590;
constexpr BYTE kUdwmExpectedBorderBrushPrologue[] = {
    0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x08, 0x48,
    0x89, 0x70, 0x10, 0x48, 0x89, 0x78, 0x18, 0x55,
    0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
};

// ---------------------------------------------------------------------------
// Clé de cache des ombres adaptées
// ---------------------------------------------------------------------------
// Les paramètres d'ombre renvoyés par GetShadowParameters ne font pas partie
// de la clé du cache des pinceaux de bordure : réutiliser la couleur d'origine
// peut donc ressortir un pinceau construit avec d'anciens paramètres (DWM ne
// vide pas toujours ce cache pour les barres de titre sombres). On glisse une
// clé de 16 bits propre au réglage dans les bits de mantisse de la couleur,
// sans effet visible, pour forcer une entrée de cache distincte. Clé 0
// (désactivé ou 100 %/100 %) : couleur inchangée, ombres d'origine.
inline unsigned ShadowCacheKey(bool enabled, DWORD intensity, DWORD size) {
    if (!enabled) {
        return 0;
    }
    intensity = std::clamp(intensity, kIntensityMin, kIntensityMax);
    size = std::clamp(size, kSizeMin, kSizeMax);
    if (intensity == kDefaultIntensity && size == kDefaultSize) {
        return 0;
    }
    // 301 valeurs d'intensité × 151 de taille = 45451 < 2^16.
    return 1u + intensity * (kSizeMax - kSizeMin + 1u) + (size - kSizeMin);
}

inline void SetStableColorBits(float* value, unsigned part,
                               unsigned payloadBits) {
    constexpr uint32_t kExponentMask = 0x7F800000u;
    // 2^-20 : flottant normal, jamais confondu avec 0 même avec FTZ/DAZ.
    constexpr uint32_t kNormalCarrier = 0x35800000u;
    const uint32_t payloadMask = (1u << payloadBits) - 1u;
    uint32_t bits;
    std::memcpy(&bits, value, sizeof(bits));
    const uint32_t exponent = bits & kExponentMask;
    if (exponent == 0 || exponent == kExponentMask) {
        bits = kNormalCarrier;
    }
    bits = (bits & ~payloadMask) | (part & payloadMask);
    std::memcpy(value, &bits, sizeof(bits));
}

// out reçoit la couleur (r, g, b, a) à passer à GetBorderBrush. Pour une clé
// non nulle, out diffère toujours de in (sinon le pinceau d'origine serait
// resservi) ; in n'est jamais modifiée.
inline void MakeKeyedShadowColor(const float in[4], float out[4],
                                 unsigned key) {
    std::memcpy(out, in, 4 * sizeof(float));
    if (key == 0) {
        return;
    }
    SetStableColorBits(&out[0], key, 12);
    SetStableColorBits(&out[1], (key >> 12) & 0xFu, 4);
    if (std::memcmp(in, out, 4 * sizeof(float)) != 0) {
        return;
    }
    // Cas rare où les bits d'origine coïncident déjà avec la clé : modifier
    // le bit de mantisse de b (ou remplacer une valeur spéciale).
    uint32_t bits;
    std::memcpy(&bits, &out[2], sizeof(bits));
    const uint32_t exponent = bits & 0x7F800000u;
    bits = (exponent != 0 && exponent != 0x7F800000u) ? (bits ^ 1u)
                                                       : 0x35800001u;
    std::memcpy(&out[2], &bits, sizeof(bits));
}

// Requête publiée par le CLI ou l'interface : bit 0 = activé, bits 1..9 =
// intensité (0..300), bits 10..17 = taille (0..150). Une seule valeur 64 bits
// écrite et relue atomiquement évite les lectures déchirées.
inline LONG64 PackRequest(bool enabled, DWORD intensity, DWORD size) {
    return static_cast<LONG64>((enabled ? 1ull : 0ull) |
                               (static_cast<uint64_t>(intensity & 0x1FFu)
                                << 1) |
                               (static_cast<uint64_t>(size & 0xFFu) << 10));
}

inline void UnpackRequest(LONG64 packed, bool* enabled, DWORD* intensity,
                          DWORD* size) {
    const uint64_t bits = static_cast<uint64_t>(packed);
    *enabled = (bits & 1u) != 0;
    *intensity = static_cast<DWORD>((bits >> 1) & 0x1FFu);
    *size = static_cast<DWORD>((bits >> 10) & 0xFFu);
}

// Disposition commune au CLI, à l'interface et au payload (même architecture
// x64).
struct SharedState {
    // Requête, écrite par le CLI ou l'interface puis publiée par
    // InterlockedIncrement sous le mutex kRequestMutexName.
    volatile LONG requestSeq;
    volatile LONG64 request;   // wst::PackRequest (écrit atomiquement)

    // Réponse, écrite par le payload.
    volatile LONG ready;       // 0 = en cours, 1 = hooks installés, 2 = refusé
    volatile LONG appliedSeq;  // dernier requestSeq appliqué
    // Incrémenté avant appliedSeq quand les échelles effectives ont changé :
    // le processus appelant (CLI, interface, auto-test) bascule alors
    // SPI_SETDROPSHADOW hors de dwm.exe, pour que la mort de DWM ne laisse
    // jamais les ombres système désactivées.
    volatile LONG refreshSeq;
    wchar_t message[240];      // état ou motif de refus
};

// Lecture simple (alignée 64 bits) : ne pas utiliser d'opération verrouillée
// ici, l'interface mappe la section en lecture seule.
inline LONG64 ReadRequest(const SharedState* shared) {
    return shared->request;
}

inline LONG ReadRefreshSeq(const SharedState* shared) {
    return shared->refreshSeq;
}

// Force DWM à reconstruire ses ombres en basculant brièvement « Afficher les
// ombres sous les fenêtres » (sans fWinIni, donc sans écrire dans le profil).
// Appelé par le processus appelant après acquittement, pas dans dwm.exe.
inline bool RefreshDropShadowSetting() {
    BOOL shadows = FALSE;
    if (!SystemParametersInfoW(SPI_GETDROPSHADOW, 0, &shadows, 0) ||
        !shadows) {
        return false;
    }
    SystemParametersInfoW(SPI_SETDROPSHADOW, 0,
                          reinterpret_cast<PVOID>(FALSE), 0);
    // DWM libère ses ressources d'ombre au prochain rendu.
    Sleep(300);
    SystemParametersInfoW(SPI_SETDROPSHADOW, 0,
                          reinterpret_cast<PVOID>(TRUE), 0);
    return true;
}

}  // namespace wst
