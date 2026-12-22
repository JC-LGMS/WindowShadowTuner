// SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
// WindowShadowTuner.cpp — CLI de réglage des ombres des fenêtres.
//
//   WindowShadowTuner.exe status
//   WindowShadowTuner.exe on                 active le réglage enregistré
//   WindowShadowTuner.exe off                restaure les ombres d'origine
//   WindowShadowTuner.exe apply [--size N] [--intensity N]
//
// Les réglages sont enregistrés dans HKCU\Software\WindowShadowTuner.
// L'injection de WindowShadowTunerPayload.dll dans dwm.exe exige les droits
// administrateur (SeDebugPrivilege) ; une fois le payload chargé, les
// commandes suivantes fonctionnent sans élévation.
//
// Licence : GPL-3.0-or-later (voir LICENSE).

#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <tlhelp32.h>
#include <wincrypt.h>
#include <fcntl.h>
#include <io.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>

#include "../common/AppCommon.h"
#include "../common/UpdateCheck.h"
#include "../common/Version.h"
#include "../common/WindowShadowShared.h"

namespace {

using namespace app;

// Langue : 0 = auto (langue de Windows), 1 = français, 2 = anglais.
int g_langMode = 0;
bool g_english = false;

const wchar_t* T(const wchar_t* fr, const wchar_t* en) {
    return g_english ? en : fr;
}

void ReloadLanguage() {
    LoadLanguageFromRegistry(g_langMode, g_english);
}

bool SaveSettings(DWORD enabled, DWORD intensity, DWORD size) {
    Config c;
    c.enabled = enabled != 0;
    c.intensity = static_cast<int>(intensity);
    c.size = static_cast<int>(size);
    return SaveConfig(c);
}

bool IsElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation,
                                        sizeof(elevation), &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated != 0;
}

bool EnableDebugPrivilege() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(),
                          TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    BOOL ok = FALSE;
    if (LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME,
                              &privileges.Privileges[0].Luid)) {
        privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        SetLastError(ERROR_SUCCESS);
        ok = AdjustTokenPrivileges(token, FALSE, &privileges,
                                   sizeof(privileges), nullptr, nullptr);
        ok = ok && GetLastError() == ERROR_SUCCESS;
    }
    CloseHandle(token);
    return ok != FALSE;
}

bool ParseDword(const wchar_t* text, DWORD* out) {
    if (!text || !*text) {
        return false;
    }
    // Chiffres uniquement : wcstoul accepterait « -5 » (enroulé) ou « 5x ».
    for (const wchar_t* p = text; *p; ++p) {
        if (*p < L'0' || *p > L'9') {
            return false;
        }
    }
    wchar_t* end = nullptr;
    errno = 0;
    const unsigned long value = wcstoul(text, &end, 10);
    if (errno == ERANGE || end == text || *end != 0 ||
        value > 0xFFFFFFFFul) {
        return false;
    }
    *out = static_cast<DWORD>(value);
    return true;
}

// Thème de l'interface : 0 = auto, 1 = clair, 2 = sombre (HKCU\GuiTheme).
int ParseThemeMode(const wchar_t* action) {
    if (!action) {
        return -1;
    }
    if (_wcsicmp(action, L"auto") == 0) {
        return 0;
    }
    if (_wcsicmp(action, L"light") == 0 || _wcsicmp(action, L"clair") == 0) {
        return 1;
    }
    if (_wcsicmp(action, L"dark") == 0 || _wcsicmp(action, L"sombre") == 0) {
        return 2;
    }
    return -1;
}

const wchar_t* ThemeToken(int mode) {
    return mode == 1 ? L"light" : mode == 2 ? L"dark" : L"auto";
}

const wchar_t* TaskStateKey(TaskState state) {
    switch (state) {
    case TaskState::Enabled:
        return L"enabled";
    case TaskState::Disabled:
        return L"disabled";
    case TaskState::StalePath:
        return L"stale";
    case TaskState::Missing:
    default:
        return L"absent";
    }
}

// Échappe une chaîne pour une valeur JSON entre guillemets (UTF-8 en sortie).
std::wstring JsonEscape(const std::wstring& text) {
    std::wstring out;
    out.reserve(text.size() + 8);
    for (const wchar_t c : text) {
        switch (c) {
        case L'"':
            out += L"\\\"";
            break;
        case L'\\':
            out += L"\\\\";
            break;
        case L'\b':
            out += L"\\b";
            break;
        case L'\f':
            out += L"\\f";
            break;
        case L'\n':
            out += L"\\n";
            break;
        case L'\r':
            out += L"\\r";
            break;
        case L'\t':
            out += L"\\t";
            break;
        default:
            if (c < 0x20) {
                wchar_t escaped[8];
                swprintf(escaped, 8, L"\\u%04x",
                         static_cast<unsigned int>(c));
                out += escaped;
            } else {
                out += c;
            }
            break;
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Section partagée avec le payload
// ---------------------------------------------------------------------------
struct Mapping {
    HANDLE handle = nullptr;
    HANDLE event = nullptr;  // événement de réveil du payload (peut être nul)
    wst::SharedState* shared = nullptr;

    ~Mapping() {
        if (shared) {
            UnmapViewOfFile(shared);
        }
        if (handle) {
            CloseHandle(handle);
        }
        if (event) {
            CloseHandle(event);
        }
    }
};

// create = true : crée la section si besoin (DACL Everyone, cf. en-tête
// WindowShadowShared.h). create = false : ouvre seulement une section
// existante (donc un payload en cours de vie).
bool OpenMapping(bool create, Mapping& out, bool* existed = nullptr) {
    if (create) {
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        PSECURITY_DESCRIPTOR sd = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
                L"D:P(A;;GA;;;WD)", SDDL_REVISION_1, &sd, nullptr)) {
            return false;
        }
        sa.lpSecurityDescriptor = sd;
        SetLastError(0);
        out.handle = CreateFileMappingW(
            INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0,
            sizeof(wst::SharedState), wst::kSharedName);
        const DWORD error = GetLastError();
        if (existed) {
            *existed = error == ERROR_ALREADY_EXISTS;
        }
        if (out.handle) {
            // Même DACL que la section : dwm.exe (compte DWM-1) peut ouvrir
            // l'événement et être réveillé à chaque requête publiée.
            out.event =
                CreateEventW(&sa, FALSE, FALSE, wst::kEventName);
        }
        LocalFree(sd);
    } else {
        out.handle = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE,
                                      wst::kSharedName);
        if (out.handle) {
            out.event =
                OpenEventW(EVENT_MODIFY_STATE, FALSE, wst::kEventName);
        }
        if (existed) {
            *existed = out.handle != nullptr;
        }
    }
    if (!out.handle) {
        return false;
    }
    out.shared = static_cast<wst::SharedState*>(MapViewOfFile(
        out.handle, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
        sizeof(wst::SharedState)));
    return out.shared != nullptr;
}

// ---------------------------------------------------------------------------
// Injection dans dwm.exe
// ---------------------------------------------------------------------------
DWORD FindDwmPid() {
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    DWORD found = 0;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, L"dwm.exe") != 0) {
                continue;
            }
            DWORD entrySession = 0;
            if (ProcessIdToSessionId(entry.th32ProcessID, &entrySession) &&
                entrySession == session) {
                found = entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return found;
}

// Le dossier de dépôt doit être un vrai dossier (pas une jonction ou un lien
// symbolique) appartenant à Administrateurs, SYSTEM ou à l'utilisateur courant.
// Un autre compte qui l'aurait pré-créé ne doit pas pouvoir bloquer ou détourner
// le dépôt.
bool IsTrustedStagingDir(const std::wstring& dir) {
    const DWORD attrs = GetFileAttributesW(dir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES ||
        (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
        (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return false;
    }
    PSID owner = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (GetNamedSecurityInfoW(dir.c_str(), SE_FILE_OBJECT,
                              OWNER_SECURITY_INFORMATION, &owner, nullptr,
                              nullptr, nullptr, &sd) != ERROR_SUCCESS) {
        return false;
    }
    bool trusted = false;
    wchar_t* ownerSid = nullptr;
    if (owner && ConvertSidToStringSidW(owner, &ownerSid)) {
        // BUILTIN\Administrateurs ou NT AUTHORITY\SYSTEM.
        trusted = wcscmp(ownerSid, L"S-1-5-32-544") == 0 ||
                  wcscmp(ownerSid, L"S-1-5-18") == 0;
        if (!trusted) {
            HANDLE token = nullptr;
            if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
                BYTE buffer[256];
                DWORD size = 0;
                if (GetTokenInformation(token, TokenUser, buffer,
                                        sizeof(buffer), &size)) {
                    const auto* user =
                        reinterpret_cast<const TOKEN_USER*>(buffer);
                    wchar_t* userSid = nullptr;
                    if (ConvertSidToStringSidW(user->User.Sid, &userSid)) {
                        trusted = wcscmp(ownerSid, userSid) == 0;
                        LocalFree(userSid);
                    }
                }
                CloseHandle(token);
            }
        }
        LocalFree(ownerSid);
    }
    if (sd) {
        LocalFree(sd);
    }
    return trusted;
}

// dwm.exe tourne dans le compte DWM-1, qui n'a aucun droit sur les dossiers
// personnels (ex. C:\Perso) : LoadLibraryW y échouerait. On copie donc le
// payload dans %ProgramData%\WindowShadowTuner, lisible par Everyone, avant
// de l'injecter. Seuls les administrateurs et SYSTEM peuvent y écrire.
// Crée le dossier s'il manque, vérifie son propriétaire s'il existe, puis
// impose la DACL : lecture/exécution à Everyone, écriture aux admins et SYSTEM.
bool EnsureProtectedDir(const std::wstring& dir, DWORD* error) {
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;OICI;GRGX;;;WD)(A;OICI;GA;;;BA)(A;OICI;GA;;;SY)",
            SDDL_REVISION_1, &sd, nullptr)) {
        *error = GetLastError();
        return false;
    }
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = sd;
    if (!CreateDirectoryW(dir.c_str(), &sa)) {
        const DWORD createError = GetLastError();
        if (createError != ERROR_ALREADY_EXISTS) {
            *error = createError;
            LocalFree(sd);
            return false;
        }
        if (!IsTrustedStagingDir(dir)) {
            *error = ERROR_ACCESS_DENIED;
            LocalFree(sd);
            return false;
        }
    }
    if (!SetFileSecurityW(dir.c_str(),
                          DACL_SECURITY_INFORMATION |
                              PROTECTED_DACL_SECURITY_INFORMATION,
                          sd)) {
        *error = GetLastError();
        LocalFree(sd);
        return false;
    }
    LocalFree(sd);
    return true;
}

bool StagePayload(const std::wstring& source, std::wstring& stagedPath,
                  DWORD* error) {
    const std::wstring dir = ProgramDataWstDir();
    if (dir.empty()) {
        *error = ERROR_ENVVAR_NOT_FOUND;
        return false;
    }
    if (!EnsureProtectedDir(dir, error)) {
        return false;
    }
    stagedPath = dir + L"\\" + kPayloadDll;
    if (!CopyFileW(source.c_str(), stagedPath.c_str(), FALSE)) {
        *error = GetLastError();
        return false;
    }
    return true;
}

bool SamePath(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

// Copie l'exécutable et sa DLL payload dans un dossier protégé : la tâche
// d'ouverture de session les lance en administrateur, hors d'un dossier que
// l'utilisateur pourrait remplacer.
bool StageTaskFiles(std::wstring& stagedExe, DWORD* error) {
    const std::wstring root = ProgramDataWstDir();
    if (root.empty()) {
        *error = ERROR_ENVVAR_NOT_FOUND;
        return false;
    }
    const std::wstring taskDir = root + L"\\task";
    if (!EnsureProtectedDir(root, error) ||
        !EnsureProtectedDir(taskDir, error)) {
        return false;
    }
    const std::wstring sourceExe = ModuleDir() + L"WindowShadowTuner.exe";
    const std::wstring sourcePayload = PayloadBinPath();
    const std::wstring destPayload = taskDir + L"\\" + kPayloadDll;
    stagedExe = taskDir + L"\\WindowShadowTuner.exe";
    if (!SamePath(sourcePayload, destPayload) &&
        !CopyFileW(sourcePayload.c_str(), destPayload.c_str(), FALSE)) {
        *error = GetLastError();
        return false;
    }
    if (!SamePath(sourceExe, stagedExe) &&
        !CopyFileW(sourceExe.c_str(), stagedExe.c_str(), FALSE)) {
        *error = GetLastError();
        return false;
    }
    return true;
}

struct InjectionResult {
    bool ok = false;
    DWORD step = 0;
    DWORD error = 0;
};

// CreateRemoteThread + LoadLibraryW, comme tout injecteur DLL classique.
InjectionResult InjectDll(DWORD pid, const std::wstring& dllPath) {
    InjectionResult result;
    if (GetFileAttributesW(dllPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        result.step = 1;
        result.error = ERROR_FILE_NOT_FOUND;
        return result;
    }

    HANDLE process = OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
            PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ |
            SYNCHRONIZE,
        FALSE, pid);
    if (!process) {
        result.step = 2;
        result.error = GetLastError();
        return result;
    }

    const SIZE_T bytes = (dllPath.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process, nullptr, bytes,
                                  MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) {
        result.step = 3;
        result.error = GetLastError();
        CloseHandle(process);
        return result;
    }

    bool keepRemote = false;
    if (!WriteProcessMemory(process, remote, dllPath.c_str(), bytes,
                            nullptr)) {
        result.step = 4;
        result.error = GetLastError();
    } else {
        auto loadLibrary = reinterpret_cast<LPTHREAD_START_ROUTINE>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
                           "LoadLibraryW"));
        if (!loadLibrary) {
            result.step = 5;
            result.error = GetLastError();
        } else {
            HANDLE thread = CreateRemoteThread(process, nullptr, 0,
                                               loadLibrary, remote, 0,
                                               nullptr);
            if (!thread) {
                result.step = 6;
                result.error = GetLastError();
            } else {
                const DWORD wait = WaitForSingleObject(thread, 5000);
                DWORD moduleBase = 0;
                if (wait == WAIT_OBJECT_0) {
                    GetExitCodeThread(thread, &moduleBase);
                }
                CloseHandle(thread);
                if (wait != WAIT_OBJECT_0 || moduleBase == 0) {
                    result.step = 7;
                    result.error = wait == WAIT_OBJECT_0 ? moduleBase : wait;
                } else {
                    result.ok = true;
                }
                // En cas de timeout, le thread distant peut encore lire le
                // chemin : ne pas libérer ce bloc (fuite minime, DWM redémarre).
                keepRemote = wait != WAIT_OBJECT_0;
            }
        }
    }

    if (!keepRemote) {
        VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    }
    CloseHandle(process);
    return result;
}

// ---------------------------------------------------------------------------
// Démarrage avec Windows : tâche planifiée d'ouverture de session
// ---------------------------------------------------------------------------
// La tâche « WindowShadowTuner » exécute « WindowShadowTuner.exe resume » avec
// les privilèges les plus élevés à l'ouverture de session : le payload est
// réinjecté dans le nouveau dwm.exe sans invite UAC, et seulement si le réglage
// enregistré est activé. Création via PowerShell (cmdlets ScheduledTasks),
// suppression via schtasks.exe ; l'état (absente, activée, désactivée,
// périmée) est lu par QueryTaskState (AppCommon.h).

std::wstring PsSingleQuote(const std::wstring& text) {
    std::wstring out = L"'";
    for (wchar_t c : text) {
        if (c == L'\'') {
            out += L"''";
        } else {
            out += c;
        }
    }
    out += L"'";
    return out;
}

// ---------------------------------------------------------------------------
// Commandes
// ---------------------------------------------------------------------------
int CmdEnable(bool overrideIntensity, DWORD newIntensity, bool overrideSize,
              DWORD newSize) {
    DWORD intensity = std::clamp(ReadDword(L"Intensity", wst::kDefaultIntensity),
                                 wst::kIntensityMin, wst::kIntensityMax);
    DWORD size = std::clamp(ReadDword(L"Size", wst::kDefaultSize),
                            wst::kSizeMin, wst::kSizeMax);
    if (overrideIntensity) {
        intensity = newIntensity;
    }
    if (overrideSize) {
        size = newSize;
    }

    if (!SaveSettings(1, intensity, size)) {
        wprintf(T(L"Impossible d'enregistrer le réglage dans HKCU.\n",
                  L"Unable to save the setting in HKCU.\n"));
        return 2;
    }

    Mapping map;
    bool existed = false;
    if (!OpenMapping(true, map, &existed)) {
        wprintf(T(L"Impossible de créer la section partagée avec dwm.exe.\n",
                  L"Unable to create the shared section with dwm.exe.\n"));
        return 2;
    }
    const LONG refreshBefore = wst::ReadRefreshSeq(map.shared);
    const LONG seq = PublishShared(map.shared, 1, intensity, size);

    DWORD dwmPid = 0;
    if (!existed) {
        // Aucun payload en vie : il faut l'injecter dans dwm.exe.
        if (!IsElevated()) {
            wprintf(T(
                L"Réglage enregistré, mais non appliqué : l'injection dans "
                L"dwm.exe exige les droits administrateur.\n"
                L"Relancez cette commande en administrateur (une seule "
                L"fois par démarrage de Windows).\n",
                L"Setting saved but not applied: injecting into dwm.exe "
                L"requires administrator rights.\n"
                L"Run this command again as administrator (once per Windows "
                L"startup).\n"));
            return 1;
        }
        if (!EnableDebugPrivilege()) {
            wprintf(T(L"Impossible d'activer SeDebugPrivilege.\n",
                      L"Unable to enable SeDebugPrivilege.\n"));
            return 1;
        }
        dwmPid = FindDwmPid();
        if (!dwmPid) {
            wprintf(T(
                L"Processus dwm.exe introuvable dans la session.\n",
                L"dwm.exe process not found in this session.\n"));
            return 1;
        }
        std::wstring stagedPath;
        DWORD stageError = 0;
        if (!StagePayload(PayloadBinPath(), stagedPath, &stageError)) {
            wprintf(T(L"Impossible de copier le payload dans "
                      L"%%ProgramData%%\\WindowShadowTuner (erreur %lu).\n",
                      L"Unable to copy the payload to "
                      L"%%ProgramData%%\\WindowShadowTuner (error %lu).\n"),
                    stageError);
            return 1;
        }
        const InjectionResult injection = InjectDll(dwmPid, stagedPath);
        if (!injection.ok) {
            wprintf(T(L"Échec de l'injection dans dwm.exe (pid %lu, étape %lu, "
                      L"erreur %lu).\n",
                      L"Injection into dwm.exe failed (pid %lu, step %lu, "
                      L"error %lu).\n"),
                    dwmPid, injection.step, injection.error);
            return 1;
        }
    }

    const LONG ready = WaitReady(map.shared, 12000);
    if (ready == 0) {
        wprintf(T(
            L"Aucune réponse du payload dans dwm.exe (délai dépassé).\n",
            L"No response from the payload in dwm.exe (timed out).\n"));
        return 1;
    }
    if (ready == 2) {
        // Refus (uDWM non prise en charge, MinHook...) : ne pas laisser le
        // réglage activé dans le registre, sinon la tâche de logon réessaie
        // indéfiniment et l'interface affiche un état incohérent.
        const DWORD savedIntensity = ReadDword(L"Intensity", intensity);
        const DWORD savedSize = ReadDword(L"Size", size);
        SaveSettings(0, savedIntensity, savedSize);
        wprintf(T(L"Refus du payload : %s\n", L"Payload refused: %s\n"),
                map.shared->message);
        return 2;
    }

    if (!WaitApplied(map.shared, seq, 3000)) {
        wprintf(T(L"Réglage transmis, mais non confirmé par dwm.exe (délai "
                  L"dépassé).\n",
                  L"Setting sent but not confirmed by dwm.exe (timed out).\n"));
        return 1;
    }
    if (wst::ReadRefreshSeq(map.shared) != refreshBefore) {
        wst::RefreshDropShadowSetting();
    }

    if (dwmPid) {
        wprintf(T(L"OK : ombres des fenêtres réglées (intensité %lu %%, "
                  L"taille/flou %lu %%, dwm.exe pid %lu).\n",
                  L"OK: window shadows tuned (intensity %lu %%, "
                  L"size/blur %lu %%, dwm.exe pid %lu).\n"),
                intensity, size, dwmPid);
    } else {
        wprintf(T(L"OK : ombres des fenêtres réglées (intensité %lu %%, "
                  L"taille/flou %lu %%).\n",
                  L"OK: window shadows tuned (intensity %lu %%, "
                  L"size/blur %lu %%).\n"),
                intensity, size);
    }
    if (existed && PayloadBinaryDiffers()) {
        wprintf(T(L"Avertissement : le payload chargé dans dwm.exe est une "
                  L"version différente de bin\\WindowShadowTunerPayload.dll ; "
                  L"exécutez « reload » en administrateur pour le remplacer "
                  L"(redémarre dwm.exe).\n",
                  L"Warning: the payload loaded in dwm.exe is a different "
                  L"build from bin\\WindowShadowTunerPayload.dll; run "
                  L"\"reload\" as administrator to replace it (restarts "
                  L"dwm.exe).\n"));
    }
    return 0;
}

int CmdOff() {
    const DWORD intensity =
        std::clamp(ReadDword(L"Intensity", wst::kDefaultIntensity),
                   wst::kIntensityMin, wst::kIntensityMax);
    const DWORD size = std::clamp(ReadDword(L"Size", wst::kDefaultSize),
                                  wst::kSizeMin, wst::kSizeMax);
    if (!SaveSettings(0, intensity, size)) {
        wprintf(T(L"Impossible d'enregistrer le réglage dans HKCU.\n",
                  L"Unable to save the setting in HKCU.\n"));
        return 2;
    }

    Mapping map;
    if (!OpenMapping(false, map)) {
        wprintf(T(L"OK : réglage désactivé (aucun payload chargé dans dwm.exe, "
                  L"rien à restaurer).\n",
                  L"OK: setting disabled (no payload loaded in dwm.exe, "
                  L"nothing to restore).\n"));
        return 0;
    }
    const LONG refreshBefore = wst::ReadRefreshSeq(map.shared);
    const LONG seq = PublishShared(map.shared, 0, intensity, size);

    const LONG ready = WaitReady(map.shared, 12000);
    if (ready == 2) {
        wprintf(T(L"Payload inactif (refusé) : %s\n"
                  L"Aucune ombre à restaurer.\n",
                  L"Payload inactive (refused): %s\n"
                  L"No shadow to restore.\n"),
                map.shared->message);
        return 0;
    }
    if (ready == 0) {
        wprintf(T(L"Réglage enregistré ; payload non prêt (délai dépassé).\n",
                  L"Setting saved; payload not ready (timed out).\n"));
        return 1;
    }
    if (!WaitApplied(map.shared, seq, 3000)) {
        wprintf(T(L"Réglage transmis, mais non confirmé par dwm.exe (délai "
                  L"dépassé).\n",
                  L"Setting sent but not confirmed by dwm.exe (timed out).\n"));
        return 1;
    }
    if (wst::ReadRefreshSeq(map.shared) != refreshBefore) {
        wst::RefreshDropShadowSetting();
    }
    wprintf(T(L"OK : ombres d'origine restaurées par dwm.exe.\n",
              L"OK: original shadows restored by dwm.exe.\n"));
    return 0;
}

int CmdReset() {
    // Valeurs neutres (100 % / 100 % = ombre d'origine), sans changer l'état
    // activé/désactivé : un réglage désactivé ne déclenche donc pas d'UAC.
    const Config reset = ResetConfigValues(LoadConfig());
    if (reset.enabled) {
        return CmdEnable(true, reset.intensity, true, reset.size);
    }
    if (!SaveSettings(0, reset.intensity, reset.size)) {
        wprintf(T(L"Impossible d'enregistrer le réglage dans HKCU.\n",
                  L"Unable to save the setting in HKCU.\n"));
        return 2;
    }
    return CmdOff();
}

int CmdResume() {
    // Utilisé par la tâche planifiée d'ouverture de session : réapplique le
    // réglage enregistré sans le modifier, et seulement s'il est activé.
    if (ReadDword(L"Enabled", 0) == 0) {
        wprintf(T(L"Réglage désactivé : rien à réappliquer.\n",
                  L"Setting disabled: nothing to reapply.\n"));
        return 0;
    }
    return CmdEnable(false, 0, false, 0);
}

int CmdReload() {
    // Remplace le payload chargé dans dwm.exe par la version de bin\. Une DLL
    // déjà chargée ne peut pas être déchargée : il faut redémarrer dwm.exe
    // (brève coupure d'affichage), puis réinjecter.
    if (ReadDword(L"Enabled", 0) == 0) {
        wprintf(T(L"Réglage désactivé : rien à recharger (le payload sera "
                  L"injecté à la prochaine activation).\n",
                  L"Setting disabled: nothing to reload (the payload will be "
                  L"injected on next activation).\n"));
        return 0;
    }
    bool present = false;
    {
        Mapping map;
        present = OpenMapping(false, map);
    }
    if (!present) {
        return CmdEnable(false, 0, false, 0);
    }
    if (!IsElevated()) {
        wprintf(T(L"Rien n'a été modifié : recharger le payload exige les "
                  L"droits administrateur (cela redémarre dwm.exe).\n"
                  L"Relancez cette commande en administrateur.\n",
                  L"Nothing changed: reloading the payload requires "
                  L"administrator rights (it restarts dwm.exe).\n"
                  L"Run this command as administrator.\n"));
        return 1;
    }
    if (!EnableDebugPrivilege()) {
        wprintf(T(L"Impossible d'activer SeDebugPrivilege.\n",
                  L"Unable to enable SeDebugPrivilege.\n"));
        return 1;
    }
    const DWORD oldPid = FindDwmPid();
    if (!oldPid) {
        wprintf(T(L"Processus dwm.exe introuvable dans la session.\n",
                  L"dwm.exe process not found in this session.\n"));
        return 1;
    }
    HANDLE process =
        OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, oldPid);
    if (!process) {
        wprintf(T(L"Impossible d'arrêter dwm.exe (pid %lu, erreur %lu).\n",
                  L"Unable to stop dwm.exe (pid %lu, error %lu).\n"),
                oldPid, GetLastError());
        return 1;
    }
    TerminateProcess(process, 1);
    WaitForSingleObject(process, 5000);
    CloseHandle(process);

    DWORD newPid = 0;
    for (int i = 0; i < 120 && !newPid; i++) {
        Sleep(100);
        const DWORD pid = FindDwmPid();
        if (pid && pid != oldPid) {
            newPid = pid;
        }
    }
    if (!newPid) {
        wprintf(T(L"Échec : dwm.exe n'a pas redémarré après son arrêt.\n",
                  L"Failed: dwm.exe did not restart after being stopped.\n"));
        return 1;
    }
    // Laisse dwm.exe charger uDWM.dll (le payload réessaie aussi de son côté).
    Sleep(500);
    return CmdEnable(false, 0, false, 0);
}

int RunCliSelfCheck() {
    int failures = 0;
    auto check = [&failures](bool ok, const wchar_t* fr, const wchar_t* en) {
        wprintf(L"  [%s] %s\n", ok ? L"OK" : L"ECHEC", T(fr, en));
        if (!ok) {
            ++failures;
        }
    };

    DWORD value = 0;
    check(ParseDword(L"0", &value) && value == 0, L"ParseDword(0)",
          L"ParseDword(0)");
    check(ParseDword(L"300", &value) && value == 300, L"ParseDword(300)",
          L"ParseDword(300)");
    check(!ParseDword(nullptr, &value) && !ParseDword(L"", &value) &&
              !ParseDword(L"-5", &value) && !ParseDword(L"abc", &value) &&
              !ParseDword(L"12x", &value),
          L"ParseDword refuse les valeurs invalides",
          L"ParseDword rejects invalid values");

    check(IsValidIntensity(0) && IsValidIntensity(300) &&
              !IsValidIntensity(301),
          L"bornes d'intensité 0..300", L"intensity bounds 0..300");
    check(IsValidSize(0) && IsValidSize(150) && !IsValidSize(151),
          L"bornes taille/flou 0..150", L"size/blur bounds 0..150");

    Config cfg;
    cfg.intensity = 999;
    cfg.size = -10;
    NormalizeConfig(cfg);
    check(cfg.intensity == 300 && cfg.size == 0,
          L"NormalizeConfig borne intensité et taille",
          L"NormalizeConfig clamps intensity and size");

    Config resetCfg;
    resetCfg.enabled = false;
    resetCfg.intensity = 50;
    resetCfg.size = 120;
    const Config resetOff = ResetConfigValues(resetCfg);
    resetCfg.enabled = true;
    const Config resetOn = ResetConfigValues(resetCfg);
    check(!resetOff.enabled && resetOff.intensity == 100 &&
              resetOff.size == 100 && resetOn.enabled &&
              resetOn.intensity == 100 && resetOn.size == 100,
          L"ResetConfigValues : 100 %/100 %, état inchangé",
          L"ResetConfigValues: 100%/100%, state unchanged");

    check(!ResolveEnglish(1) && ResolveEnglish(2) &&
              NormalizeLanguageMode(7) == 0,
          L"résolution de la langue (fr, en, mode invalide)",
          L"language resolution (fr, en, invalid mode)");
    check(ParseThemeMode(L"auto") == 0 && ParseThemeMode(L"light") == 1 &&
              ParseThemeMode(L"dark") == 2 && ParseThemeMode(L"clair") == 1 &&
              ParseThemeMode(L"sombre") == 2 && ParseThemeMode(L"x") == -1 &&
              ParseThemeMode(nullptr) == -1,
          L"ParseThemeMode (auto, light/clair, dark/sombre, invalide)",
          L"ParseThemeMode (auto, light/clair, dark/sombre, invalid)");
    check(wcslen(WST_VERSION_WSTRING) > 0 && WST_VERSION_MAJOR >= 1,
          L"version generee non vide", L"non-empty generated version");

    std::wstring updateTag;
    check(IsNewerVersion(L"1.0.10", L"1.0.9") &&
              IsNewerVersion(L"1.1.0", L"1.0.9") &&
              !IsNewerVersion(L"1.0.9", L"1.0.9") &&
              !IsNewerVersion(L"1.0.2", L"1.0.3") &&
              IsNewerVersion(L"1.0.0", L"1.0.0-dev") &&
              !IsNewerVersion(L"1.0.0-dev", L"1.0.0"),
          L"comparaison de versions (1.0.10, 1.1.0, egal, inferieur)",
          L"version comparison (1.0.10, 1.1.0, equal, lower)");
    check(ExtractReleaseTag("{\"tag_name\":\"v1.2.3\"}", updateTag) &&
              updateTag == L"1.2.3" &&
              !ExtractReleaseTag("{\"body\":\"test\"}", updateTag) &&
              !ExtractReleaseTag("{\"tag_name\":\"v1.2.x\"}", updateTag),
          L"extraction du tag de release GitHub",
          L"GitHub release tag extraction");

    check(PsSingleQuote(L"a'b") == L"'a''b'",
          L"PsSingleQuote double l'apostrophe",
          L"PsSingleQuote doubles the apostrophe");

    const std::wstring exe = L"C:\\X\\WindowShadowTuner.exe";
    const std::wstring enabledXml =
        L"<Task><Settings></Settings><Actions><Exec><Command>" + exe +
        L"</Command><Arguments>resume</Arguments></Exec></Actions></Task>";
    check(ParseTaskXml(enabledXml, exe) == TaskState::Enabled,
          L"XML de tâche : chemin courant -> activée",
          L"task XML: current path -> enabled");
    check(ParseTaskXml(L"<Task><Settings><Enabled>false</Enabled></Settings>"
                       L"<Actions><Exec><Command>" +
                           exe + L"</Command></Exec></Actions></Task>",
                       exe) == TaskState::Disabled,
          L"XML de tâche : <Enabled>false</Enabled> -> désactivée",
          L"task XML: <Enabled>false</Enabled> -> disabled");
    check(ParseTaskXml(L"<Task><Actions><Exec><Command>C:\\Old\\Other.exe"
                       L"</Command></Exec></Actions></Task>",
                       exe) == TaskState::StalePath,
          L"XML de tâche : autre chemin -> périmée",
          L"task XML: other path -> stale");
    check(ParseTaskXml(L"", exe) == TaskState::Missing,
          L"XML de tâche vide -> absente", L"empty task XML -> missing");
    check(ParseTaskXml(L"<Task><Actions><Exec><Command>C:\\A&amp;B\\"
                       L"WindowShadowTuner.exe</Command></Exec></Actions>"
                       L"</Task>",
                       L"C:\\A&B\\WindowShadowTuner.exe") ==
              TaskState::Enabled,
          L"XML de tâche : entités XML décodées",
          L"task XML: XML entities decoded");
    check(wcscmp(TaskStateKey(TaskState::Enabled), L"enabled") == 0 &&
              wcscmp(TaskStateKey(TaskState::Disabled), L"disabled") == 0 &&
              wcscmp(TaskStateKey(TaskState::StalePath), L"stale") == 0 &&
              wcscmp(TaskStateKey(TaskState::Missing), L"absent") == 0,
          L"clés JSON de l'état de la tâche",
          L"task state JSON keys");

    std::wstring jsonInput = L"a\"b\\c\n\t";
    jsonInput.push_back(1);
    check(JsonEscape(jsonInput) == L"a\\\"b\\\\c\\n\\t\\u0001",
          L"JsonEscape (guillemets, antislash, contrôles)",
          L"JsonEscape (quotes, backslash, controls)");
    const std::string utf8Bom =
        std::string("\xEF\xBB\xBF") + "Caf\xC3\xA9";
    check(DecodeConsoleText(utf8Bom) == L"Caf\u00E9",
          L"DecodeConsoleText (UTF-8 avec BOM)",
          L"DecodeConsoleText (UTF-8 with BOM)");
    check(DecodeConsoleText("plain ASCII") == L"plain ASCII",
          L"DecodeConsoleText (ASCII)",
          L"DecodeConsoleText (ASCII)");

    std::string capture;
    DWORD captureCode = 1;
    const std::wstring echoCmd =
        L"\"" + SystemExe(L"\\cmd.exe") + L"\" /d /c echo WST-capture-ok";
    check(RunHiddenCapture(echoCmd, capture, &captureCode) &&
              captureCode == 0 &&
              DecodeConsoleText(capture).find(L"WST-capture-ok") !=
                  std::wstring::npos,
          L"RunHiddenCapture capture la sortie d'une commande",
          L"RunHiddenCapture captures command output");
    DWORD hiddenCode = 1;
    check(RunHidden(echoCmd, &hiddenCode) && hiddenCode == 0,
          L"RunHidden attend la fin de la commande",
          L"RunHidden waits for the command to finish");
    check(QueryTaskStateViaSchtasks(L"C:\\X\\WindowShadowTuner.exe",
                                    L"WindowShadowTunerSelfcheckAbsent") ==
              TaskState::Missing,
          L"QueryTaskStateViaSchtasks : tâche absente -> absente",
          L"QueryTaskStateViaSchtasks: missing task -> missing");

    if (failures == 0) {
        wprintf(T(L"Self-check OK\n", L"Self-check OK\n"));
        return 0;
    }
    wprintf(T(L"Self-check en échec : %d contrôle(s)\n",
              L"Self-check failed: %d check(s)\n"),
            failures);
    return 1;
}

int CmdLanguage(const wchar_t* action) {
    if (action == nullptr) {
        if (g_english) {
            const wchar_t* mode = g_langMode == 0   ? L"auto"
                                  : g_langMode == 1 ? L"French"
                                                    : L"English";
            wprintf(L"Language: %s — UI in English\n", mode);
        } else {
            const wchar_t* mode = g_langMode == 0   ? L"auto"
                                  : g_langMode == 1 ? L"français"
                                                    : L"anglais";
            wprintf(L"Langue : %s — interface en français\n", mode);
        }
        return 0;
    }
    int mode = -1;
    if (wcscmp(action, L"auto") == 0) {
        mode = 0;
    } else if (wcscmp(action, L"fr") == 0) {
        mode = 1;
    } else if (wcscmp(action, L"en") == 0) {
        mode = 2;
    } else {
        wprintf(T(L"Langue inconnue : %s (attendu : auto, fr ou en).\n",
                  L"Unknown language: %s (expected: auto, fr or en).\n"),
                action);
        return 2;
    }
    const DWORD value = static_cast<DWORD>(mode);
    if (RegSetKeyValueW(HKEY_CURRENT_USER, kRegSubKey, L"Language",
                        REG_DWORD, &value, sizeof(value)) != ERROR_SUCCESS) {
        wprintf(T(L"Impossible d'enregistrer la langue dans HKCU.\n",
                  L"Unable to save the language in HKCU.\n"));
        return 2;
    }
    g_langMode = mode;
    g_english = ResolveEnglish(mode);
    if (g_english) {
        wprintf(L"OK: language saved: %s.\n", mode == 0   ? L"auto"
                                              : mode == 1 ? L"French"
                                                          : L"English");
    } else {
        wprintf(L"OK : langue enregistrée : %s.\n", mode == 0   ? L"auto"
                                                   : mode == 1 ? L"français"
                                                               : L"anglais");
    }
    return 0;
}

// Règle le thème mémorisé de l'interface (même valeur HKCU\GuiTheme qu'elle).
int CmdTheme(const wchar_t* action) {
    if (!action || wcscmp(action, L"status") == 0) {
        const int mode = ClampInt(static_cast<int>(ReadDword(L"GuiTheme", 0)),
                                  0, 2);
        if (g_english) {
            wprintf(L"Theme: %s (%s)\n", ThemeToken(mode),
                    mode == 1   ? L"light, manual choice"
                    : mode == 2 ? L"dark, manual choice"
                                : L"auto, follows Windows");
        } else {
            wprintf(L"Thème : %s (%s)\n", ThemeToken(mode),
                    mode == 1   ? L"clair, choix manuel"
                    : mode == 2 ? L"sombre, choix manuel"
                                : L"auto, suit Windows");
        }
        return 0;
    }
    const int mode = ParseThemeMode(action);
    if (mode < 0) {
        wprintf(T(L"Thème inconnu : %s (attendu : auto, light, dark ou "
                  L"status).\n",
                  L"Unknown theme: %s (expected: auto, light, dark or "
                  L"status).\n"),
                action);
        return 2;
    }
    if (!WriteDword(L"GuiTheme", static_cast<DWORD>(mode))) {
        wprintf(T(L"Impossible d'enregistrer le thème dans HKCU.\n",
                  L"Unable to save the theme in HKCU.\n"));
        return 2;
    }
    wprintf(T(L"OK : thème de l'interface enregistré : %s.\n",
              L"OK: interface theme saved: %s.\n"),
            ThemeToken(mode));
    return 0;
}

int CmdVersion() {
    wprintf(L"WindowShadowTuner %s\n", WST_VERSION_WSTRING);
    return 0;
}

int CmdUpdateCheck() {
    std::wstring latest;
    std::wstring error;
    if (!CheckForUpdate(L"WindowShadowTuner", latest, error)) {
        wprintf(T(L"Impossible de vérifier les mises à jour : %ls\n",
                  L"Cannot check for updates: %ls\n"),
                error.c_str());
        return 1;
    }
    if (IsNewerVersion(latest, WST_VERSION_WSTRING)) {
        wprintf(T(L"Nouvelle version disponible : %ls (actuelle : %ls)\n"
                  L"Lien : %ls/releases/tag/v%ls\n",
                  L"Update available: %ls (current: %ls)\n"
                  L"Link: %ls/releases/tag/v%ls\n"),
                latest.c_str(), WST_VERSION_WSTRING, kWstRepoUrl,
                latest.c_str());
    } else {
        wprintf(T(L"Dernière version : %ls (à jour)\n",
                  L"Latest version: %ls (up to date)\n"),
                WST_VERSION_WSTRING);
    }
    return 0;
}

int CmdAbout() {
    wprintf(
        T(L"WindowShadowTuner %s\n"
          L"Règle la taille/le flou et l'intensité des ombres natives des "
          L"fenêtres de Windows 11.\n"
          L"Licence : GPL-3.0-or-later\n"
          L"Copyright (C) 2026 Jean-Cyril Poiraud <jclgms@gmail.com>\n"
          L"Dépôt : %ls\n"
          L"Remerciements : HaVeN80 (mod Windhawk « Windows Shadows Tuner », "
          L"GPL-3.0), MinHook de Tsuda Kageyu (BSD 2-Clause), Pillow.\n",
          L"WindowShadowTuner %s\n"
          L"Tunes the size/blur and intensity of native Windows 11 window "
          L"shadows.\n"
          L"License: GPL-3.0-or-later\n"
          L"Copyright (C) 2026 Jean-Cyril Poiraud <jclgms@gmail.com>\n"
          L"Repository: %ls\n"
          L"Acknowledgements: HaVeN80 (Windhawk mod \"Windows Shadows Tuner\", "
          L"GPL-3.0), MinHook by Tsuda Kageyu (BSD 2-Clause), Pillow.\n"),
        WST_VERSION_WSTRING, kWstRepoUrl);
    return 0;
}

const wchar_t* TaskStateText(TaskState state) {
    switch (state) {
    case TaskState::Enabled:
        return T(L"activé (tâche planifiée)", L"enabled (scheduled task)");
    case TaskState::Disabled:
        return T(L"tâche planifiée désactivée (à réactiver)",
                 L"scheduled task disabled (needs re-enabling)");
    case TaskState::StalePath:
        return T(L"tâche planifiée périmée (autre chemin) — relancez "
                 L"« autostart on »",
                 L"scheduled task stale (wrong path) — run \"autostart on\"");
    case TaskState::Missing:
    default:
        return T(L"désactivé", L"disabled");
    }
}

int CmdAutostart(const wchar_t* action) {
    if (wcscmp(action, L"status") == 0) {
        wprintf(T(L"Démarrage avec Windows (tâche « %s ») : %s\n",
                  L"Start with Windows (task \"%s\"): %s\n"),
                kTaskName, TaskStateText(QueryTaskState()));
        return 0;
    }
    const bool enable = wcscmp(action, L"on") == 0;
    if (!enable && wcscmp(action, L"off") != 0) {
        wprintf(T(L"Action autostart inconnue : %s (attendu : on, off ou "
                  L"status).\n",
                  L"Unknown autostart action: %s (expected: on, off or "
                  L"status).\n"),
                action);
        return 2;
    }
    if (!IsElevated()) {
        wprintf(T(L"Réglage non modifié : la tâche planifiée d'ouverture de "
                  L"session exige les droits administrateur.\nRelancez cette "
                  L"commande en administrateur.\n",
                  L"Nothing changed: the sign-in scheduled task requires "
                  L"administrator rights.\nRun this command as "
                  L"administrator.\n"));
        return 1;
    }
    if (!enable && QueryTaskState() == TaskState::Missing) {
        wprintf(T(L"OK : démarrage avec Windows déjà désactivé.\n",
                  L"OK: start with Windows already disabled.\n"));
        return 0;
    }
    if (enable) {
        const std::wstring sourceExe = ModuleDir() + L"WindowShadowTuner.exe";
        if (GetFileAttributesW(sourceExe.c_str()) == INVALID_FILE_ATTRIBUTES) {
            wprintf(T(L"WindowShadowTuner.exe introuvable.\n",
                      L"WindowShadowTuner.exe not found.\n"));
            return 1;
        }
        std::wstring exe;
        DWORD stageError = 0;
        if (!StageTaskFiles(exe, &stageError)) {
            wprintf(T(L"Impossible de préparer la copie protégée pour la "
                      L"tâche planifiée (erreur %lu).\n",
                      L"Unable to prepare the protected copy for the "
                      L"scheduled task (error %lu).\n"),
                    stageError);
            return 1;
        }
        // Enregistrement via les cmdlets ScheduledTasks (PowerShell encodé en
        // Base64 par crypt32 pour éviter tout problème de guillemets) : la
        // tâche s'exécute à l'ouverture de session avec les privilèges les
        // plus élevés (HighestAvailable), en jeton interactif donc sans
        // invitation UAC, et démarre même sur batterie (les valeurs par
        // défaut de schtasks /Create l'interdisent, ce qui ne convient pas à
        // un portable).
        const std::wstring script =
            L"$ErrorActionPreference='Stop';"
            L"$exe=" + PsSingleQuote(exe) + L";"
            L"$user=\"$env:USERDOMAIN\\$env:USERNAME\";"
            L"$a=New-ScheduledTaskAction -Execute $exe -Argument 'resume';"
            L"$t=New-ScheduledTaskTrigger -AtLogOn -User $user;"
            L"$p=New-ScheduledTaskPrincipal -UserId $user -LogonType "
            L"Interactive -RunLevel Highest;"
            L"$s=New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries "
            L"-DontStopIfGoingOnBatteries -StartWhenAvailable;"
            L"Register-ScheduledTask -TaskName " + PsSingleQuote(kTaskName) +
            L" -Action $a -Trigger $t -Principal $p -Settings $s "
            L"-Description " +
            PsSingleQuote(T(
                L"Reapplique le reglage des ombres des fenetres a l ouverture "
                L"de session",
                L"Reapply window shadow tuning at sign-in")) +
            L" -Force | Out-Null;";

        const DWORD scriptBytes =
            static_cast<DWORD>(script.size() * sizeof(wchar_t));
        DWORD base64Chars = 0;
        if (!CryptBinaryToStringW(
                reinterpret_cast<const BYTE*>(script.data()), scriptBytes,
                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr,
                &base64Chars) ||
            base64Chars == 0) {
            wprintf(T(L"Échec de l'encodage de la commande PowerShell "
                      L"(erreur %lu).\n",
                      L"Failed to encode the PowerShell command (error %lu).\n"),
                    GetLastError());
            return 1;
        }
        std::wstring encoded(base64Chars, L'\0');
        if (!CryptBinaryToStringW(
                reinterpret_cast<const BYTE*>(script.data()), scriptBytes,
                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, &encoded[0],
                &base64Chars)) {
            wprintf(T(L"Échec de l'encodage de la commande PowerShell "
                      L"(erreur %lu).\n",
                      L"Failed to encode the PowerShell command (error %lu).\n"),
                    GetLastError());
            return 1;
        }
        encoded.resize(wcslen(encoded.c_str()));
        const std::wstring powershell =
            SystemExe(L"\\WindowsPowerShell\\v1.0\\powershell.exe");
        const std::wstring cmd =
            L"\"" + powershell +
            L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass "
            L"-EncodedCommand " + encoded;
        DWORD code = 1;
        if (!RunHidden(cmd, &code) || code != 0 ||
            QueryTaskState() != TaskState::Enabled) {
            wprintf(T(L"Échec de la création de la tâche planifiée "
                      L"(code %lu).\n",
                      L"Failed to create the scheduled task (code %lu).\n"),
                    code);
            return 1;
        }
        wprintf(T(L"OK : le réglage enregistré sera réappliqué à chaque "
                  L"ouverture de session (tâche planifiée « %s », sans invite "
                  L"UAC).\n",
                  L"OK: the saved setting will be reapplied at every sign-in "
                  L"(scheduled task \"%s\", no UAC prompt).\n"),
                kTaskName);
        return 0;
    }
    const std::wstring cmd =
        L"\"" + SchtasksExe() + L"\" /Delete /F /TN \"" + kTaskName + L"\"";
    DWORD code = 1;
    RunHidden(cmd, &code);
    if (QueryTaskState() != TaskState::Missing) {
        wprintf(T(L"Échec du retrait de la tâche planifiée (schtasks code "
                  L"%lu).\n",
                  L"Failed to remove the scheduled task (schtasks code "
                  L"%lu).\n"),
                code);
        return 1;
    }
    wprintf(T(L"OK : tâche planifiée « %s » retirée ; le réglage ne sera plus "
              L"réappliqué à l'ouverture de session.\n",
              L"OK: scheduled task \"%s\" removed; the setting will no longer "
              L"be reapplied at sign-in.\n"),
            kTaskName);
    return 0;
}

int CmdStatus(bool json) {
    const DWORD enabled = ReadDword(L"Enabled", 0) ? 1 : 0;
    const DWORD intensity = ReadDword(L"Intensity", wst::kDefaultIntensity);
    const DWORD size = ReadDword(L"Size", wst::kDefaultSize);
    const TaskState task = QueryTaskState();

    bool present = false;
    LONG ready = 0;
    bool outdated = false;
    bool sharedEnabled = false;
    DWORD sharedIntensity = wst::kDefaultIntensity;
    DWORD sharedSize = wst::kDefaultSize;
    LONG requestSeq = 0;
    LONG appliedSeq = 0;
    std::wstring message;
    {
        Mapping map;
        if (OpenMapping(false, map)) {
            present = true;
            ready = ReadReady(map.shared);
            const size_t messageLen =
                wcsnlen(map.shared->message, ARRAYSIZE(map.shared->message));
            message.assign(map.shared->message, messageLen);
            if (ready == 1) {
                outdated = PayloadBinaryDiffers();
                wst::UnpackRequest(wst::ReadRequest(map.shared), &sharedEnabled,
                                   &sharedIntensity, &sharedSize);
                requestSeq = ReadRequestSeq(map.shared);
                appliedSeq = ReadAppliedSeq(map.shared);
            }
        }
    }
    const bool readyOk = present && ready != 0 && ready != 2;

    if (json) {
        const std::wstring escapedMessage = JsonEscape(message);
        wprintf(L"{\n");
        wprintf(L"  \"version\": \"%s\",\n",
                JsonEscape(WST_VERSION_WSTRING).c_str());
        wprintf(L"  \"enabled\": %s,\n", enabled ? L"true" : L"false");
        wprintf(L"  \"intensity\": %lu,\n", intensity);
        wprintf(L"  \"size\": %lu,\n", size);
        wprintf(L"  \"autostart\": \"%s\",\n", TaskStateKey(task));
        wprintf(L"  \"udwmVersion\": \"%s\",\n", wst::kUdwmVersion);
        wprintf(L"  \"payload\": {\n");
        wprintf(L"    \"present\": %s,\n", present ? L"true" : L"false");
        if (!present) {
            wprintf(L"    \"state\": \"absent\"\n");
        } else if (ready == 0) {
            wprintf(L"    \"state\": \"initializing\",\n");
            wprintf(L"    \"message\": \"%s\"\n", escapedMessage.c_str());
        } else if (ready == 2) {
            wprintf(L"    \"state\": \"refused\",\n");
            wprintf(L"    \"message\": \"%s\"\n", escapedMessage.c_str());
        } else {
            const bool pending = requestSeq != appliedSeq;
            wprintf(L"    \"state\": \"ready\",\n");
            wprintf(L"    \"message\": \"%s\",\n", escapedMessage.c_str());
            wprintf(L"    \"outdated\": %s,\n",
                    outdated ? L"true" : L"false");
            wprintf(L"    \"applied\": %s,\n",
                    (readyOk && !pending) ? L"true" : L"false");
            wprintf(L"    \"appliedEnabled\": %s,\n",
                    sharedEnabled ? L"true" : L"false");
            wprintf(L"    \"appliedIntensity\": %lu,\n", sharedIntensity);
            wprintf(L"    \"appliedSize\": %lu,\n", sharedSize);
            wprintf(L"    \"requestSeq\": %ld,\n", requestSeq);
            wprintf(L"    \"appliedSeq\": %ld,\n", appliedSeq);
            wprintf(L"    \"pending\": %s\n", pending ? L"true" : L"false");
        }
        wprintf(L"  }\n");
        wprintf(L"}\n");
        return 0;
    }

    if (g_english) {
        wprintf(L"Saved setting      : %s\n",
                enabled ? L"enabled" : L"disabled");
        wprintf(L"Intensity          : %lu %% (0 to 300, 100 = original "
                L"shadow)\n",
                intensity);
        wprintf(L"Size and blur      : %lu %% (0 to 150, 100 = original "
                L"shadow)\n",
                size);
        wprintf(L"Start with Windows : %s\n", TaskStateText(task));
        wprintf(L"Version            : %s\n", WST_VERSION_WSTRING);
    } else {
        wprintf(L"Réglage enregistré : %s\n",
                enabled ? L"activé" : L"désactivé");
        wprintf(L"Intensité          : %lu %% (0 à 300, 100 = ombre "
                L"d'origine)\n",
                intensity);
        wprintf(L"Taille et flou     : %lu %% (0 à 150, 100 = ombre "
                L"d'origine)\n",
                size);
        wprintf(L"Démarrage Windows  : %s\n", TaskStateText(task));
        wprintf(L"Version            : %s\n", WST_VERSION_WSTRING);
    }

    if (!present) {
        wprintf(T(L"Payload dans dwm   : absent (exécutez « on » ou « apply » "
                  L"pour l'injecter)\n",
                  L"Payload in dwm     : absent (run \"on\" or \"apply\" to "
                  L"inject it)\n"));
        return 0;
    }

    if (ready == 0) {
        wprintf(T(L"Payload dans dwm   : initialisation en cours\n",
                  L"Payload in dwm     : initializing\n"));
    } else if (ready == 2) {
        wprintf(T(L"Payload dans dwm   : refusé — %s\n",
                  L"Payload in dwm     : refused — %s\n"),
                message.c_str());
    } else {
        wprintf(T(L"Payload dans dwm   : hooks installés\n",
                  L"Payload in dwm     : hooks installed\n"));
        if (outdated) {
            wprintf(T(L"Payload binaire    : obsolète (bin\\WindowShadowTuner"
                      L"Payload.dll diffère de la copie chargée) — exécutez "
                      L"« reload » en administrateur\n",
                      L"Payload binary     : outdated (bin\\WindowShadowTuner"
                      L"Payload.dll differs from the loaded copy) — run "
                      L"\"reload\" as administrator\n"));
        }
        wprintf(T(L"Réglage appliqué   : %s, intensité %lu %%, taille/flou %lu "
                  L"%%\n",
                  L"Applied setting    : %s, intensity %lu %%, size/blur %lu "
                  L"%%\n"),
                sharedEnabled ? T(L"activé", L"enabled")
                              : T(L"désactivé", L"disabled"),
                sharedIntensity, sharedSize);
        if (requestSeq != appliedSeq) {
            wprintf(T(L"Attention          : requête %ld non appliquée "
                      L"(dernière appliquée : %ld)\n",
                      L"Warning            : request %ld not applied yet "
                      L"(last applied: %ld)\n"),
                    requestSeq, appliedSeq);
        }
    }
    return 0;
}

void PrintUsage() {
    wprintf(T(
        L"Utilisation :\n"
        L"  WindowShadowTuner.exe status [--json]\n"
        L"      affiche le réglage enregistré et l'état du payload dans dwm.exe\n"
        L"      (--json : même état en JSON, clés stables en anglais)\n"
        L"  WindowShadowTuner.exe on\n"
        L"      active le réglage enregistré (injecte le payload si besoin)\n"
        L"  WindowShadowTuner.exe off\n"
        L"      restaure les ombres d'origine de Windows\n"
        L"  WindowShadowTuner.exe apply [--size N] [--intensity N]\n"
        L"      enregistre puis applique ; intensité 0 à 300 %%, "
        L"taille/flou 0 à 150 %%\n"
        L"      (100 = ombre d'origine ; --size=120 et --intensity 80 sont "
        L"acceptés)\n"
        L"  WindowShadowTuner.exe reset\n"
        L"      remet l'intensité et la taille/flou à 100 %% (ombre d'origine),\n"
        L"      sans changer l'état activé/désactivé\n"
        L"  WindowShadowTuner.exe resume\n"
        L"      réapplique le réglage enregistré s'il est activé, sans le "
        L"modifier\n"
        L"      (utilisé par la tâche planifiée d'ouverture de session)\n"
        L"  WindowShadowTuner.exe autostart [on|off|status]\n"
        L"      gère la tâche planifiée qui réapplique le réglage à "
        L"l'ouverture de session\n"
        L"      (on/off exigent les droits administrateur)\n"
        L"  WindowShadowTuner.exe language [auto|fr|en]\n"
        L"      affiche ou règle la langue de l'interface et du CLI\n"
        L"      (auto suit la langue de Windows)\n"
        L"  WindowShadowTuner.exe theme [auto|light|dark|status]\n"
        L"      affiche ou règle le thème de l'interface (auto, clair, sombre)\n"
        L"  WindowShadowTuner.exe version\n"
        L"      affiche la version (alias : --version, -v)\n"
        L"  WindowShadowTuner.exe about\n"
        L"      informations sur l'application (version, licence, dépôt)\n"
        L"  WindowShadowTuner.exe update-check\n"
        L"      vérifie si une nouvelle version est publiée (opt-in, réseau)\n"
        L"  WindowShadowTuner.exe reload\n"
        L"      remplace le payload chargé dans dwm.exe par la version de "
        L"bin\\ (redémarre\n"
        L"      dwm.exe ; exige les droits administrateur)\n"
        L"  WindowShadowTuner.exe selfcheck\n"
        L"      auto-contrôle du CLI sans toucher à dwm.exe ni au registre\n"
        L"  WindowShadowTuner.exe help\n"
        L"      affiche cette aide\n",
        L"Usage:\n"
        L"  WindowShadowTuner.exe status [--json]\n"
        L"      show the saved setting and the payload state in dwm.exe\n"
        L"      (--json: same state as JSON, stable English keys)\n"
        L"  WindowShadowTuner.exe on\n"
        L"      enable the saved setting (injects the payload if needed)\n"
        L"  WindowShadowTuner.exe off\n"
        L"      restore the original Windows shadows\n"
        L"  WindowShadowTuner.exe apply [--size N] [--intensity N]\n"
        L"      save then apply; intensity 0 to 300 %%, size/blur 0 to 150 %%\n"
        L"      (100 = original shadow; --size=120 and --intensity 80 are "
        L"accepted)\n"
        L"  WindowShadowTuner.exe reset\n"
        L"      resets intensity and size/blur to 100 %% (original shadow),\n"
        L"      without changing the enabled/disabled state\n"
        L"  WindowShadowTuner.exe resume\n"
        L"      reapply the saved setting if enabled, without changing it\n"
        L"      (used by the sign-in scheduled task)\n"
        L"  WindowShadowTuner.exe autostart [on|off|status]\n"
        L"      manage the scheduled task that reapplies the setting at "
        L"sign-in\n"
        L"      (on/off require administrator rights)\n"
        L"  WindowShadowTuner.exe language [auto|fr|en]\n"
        L"      show or set the UI and CLI language\n"
        L"      (auto follows the Windows language)\n"
        L"  WindowShadowTuner.exe theme [auto|light|dark|status]\n"
        L"      show or set the interface theme (auto, light, dark)\n"
        L"  WindowShadowTuner.exe version\n"
        L"      show the version (aliases: --version, -v)\n"
        L"  WindowShadowTuner.exe about\n"
        L"      application information (version, license, repository)\n"
        L"  WindowShadowTuner.exe update-check\n"
        L"      checks for a newer published version (opt-in, network)\n"
        L"  WindowShadowTuner.exe reload\n"
        L"      replace the payload loaded in dwm.exe with the build from "
        L"bin\\ (restarts\n"
        L"      dwm.exe; requires administrator rights)\n"
        L"  WindowShadowTuner.exe selfcheck\n"
        L"      CLI self-check without touching dwm.exe or the registry\n"
        L"  WindowShadowTuner.exe help\n"
        L"      show this help\n"));
}

int ParseApply(int argc, wchar_t** argv) {
    bool overrideIntensity = false;
    bool overrideSize = false;
    DWORD intensity = 0;
    DWORD size = 0;

    for (int i = 2; i < argc; i++) {
        std::wstring arg = argv[i];
        const size_t equal = arg.find(L'=');
        const std::wstring name =
            equal == std::wstring::npos ? arg : arg.substr(0, equal);
        const bool isIntensity = name == L"--intensity";
        const bool isSize = name == L"--size";
        if (!isIntensity && !isSize) {
            wprintf(T(L"Option inconnue : %s\n", L"Unknown option: %s\n"),
                    arg.c_str());
            PrintUsage();
            return 2;
        }
        const wchar_t* value = nullptr;
        if (equal != std::wstring::npos) {
            value = arg.c_str() + equal + 1;
        } else if (i + 1 < argc) {
            value = argv[++i];
        }
        DWORD parsed = 0;
        if (!ParseDword(value, &parsed)) {
            wprintf(T(L"Valeur invalide pour %s.\n",
                      L"Invalid value for %s.\n"),
                    name.c_str());
            return 2;
        }
        if (isIntensity) {
            if (!IsValidIntensity(parsed)) {
                wprintf(T(L"Intensité hors bornes (0 à %lu).\n",
                          L"Intensity out of range (0 to %lu).\n"),
                        wst::kIntensityMax);
                return 2;
            }
            intensity = parsed;
            overrideIntensity = true;
        } else {
            if (!IsValidSize(parsed)) {
                wprintf(T(L"Taille/flou hors bornes (%lu à %lu).\n",
                          L"Size/blur out of range (%lu to %lu).\n"),
                        wst::kSizeMin, wst::kSizeMax);
                return 2;
            }
            size = parsed;
            overrideSize = true;
        }
    }
    return CmdEnable(overrideIntensity, intensity, overrideSize, size);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_U8TEXT);
    _setmode(_fileno(stderr), _O_U8TEXT);
    ReloadLanguage();

    if (argc < 2) {
        PrintUsage();
        return 2;
    }
    const std::wstring command = argv[1];
    if (command == L"help" || command == L"--help" || command == L"-h" ||
        command == L"/?") {
        PrintUsage();
        return 0;
    }
    if (command == L"status") {
        if (argc == 2) {
            return CmdStatus(false);
        }
        if (argc == 3 && wcscmp(argv[2], L"--json") == 0) {
            return CmdStatus(true);
        }
        PrintUsage();
        return 2;
    }
    if (command == L"on") {
        if (argc != 2) {
            PrintUsage();
            return 2;
        }
        return CmdEnable(false, 0, false, 0);
    }
    if (command == L"off") {
        if (argc != 2) {
            PrintUsage();
            return 2;
        }
        return CmdOff();
    }
    if (command == L"apply") {
        return ParseApply(argc, argv);
    }
    if (command == L"reset") {
        if (argc != 2) {
            PrintUsage();
            return 2;
        }
        return CmdReset();
    }
    if (command == L"resume") {
        if (argc != 2) {
            PrintUsage();
            return 2;
        }
        return CmdResume();
    }
    if (command == L"autostart") {
        if (argc > 3) {
            PrintUsage();
            return 2;
        }
        return CmdAutostart(argc == 3 ? argv[2] : L"status");
    }
    if (command == L"language") {
        if (argc > 3) {
            PrintUsage();
            return 2;
        }
        return CmdLanguage(argc == 3 ? argv[2] : nullptr);
    }
    if (command == L"theme") {
        if (argc > 3) {
            PrintUsage();
            return 2;
        }
        return CmdTheme(argc == 3 ? argv[2] : nullptr);
    }
    if ((command == L"version" || command == L"--version" ||
         command == L"-v") &&
        argc == 2) {
        return CmdVersion();
    }
    if (command == L"about" && argc == 2) {
        return CmdAbout();
    }
    if (command == L"update-check" && argc == 2) {
        return CmdUpdateCheck();
    }
    if (command == L"reload") {
        if (argc != 2) {
            PrintUsage();
            return 2;
        }
        return CmdReload();
    }
    if (command == L"selfcheck") {
        if (argc != 2) {
            PrintUsage();
            return 2;
        }
        return RunCliSelfCheck();
    }
    PrintUsage();
    return 2;
}
