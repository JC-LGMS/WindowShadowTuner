// SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
// AppCommon.h — aides partagées entre le CLI (WindowShadowTuner.exe) et
// l'interface (WindowShadowTunerGui.exe) : registre HKCU, langue, chemins,
// lancement caché, état de la tâche planifiée, détection d'un payload obsolète
// et publication vers la section partagée. Le payload (dwm.exe) n'inclut pas
// cet en-tête.

#pragma once

#include <windows.h>
#include <sddl.h>

#include <algorithm>
#include <cwchar>
#include <string>

#include "WindowShadowShared.h"

namespace app {

constexpr wchar_t kRegSubKey[] = L"Software\\WindowShadowTuner";
constexpr wchar_t kTaskName[] = L"WindowShadowTuner";
constexpr wchar_t kPayloadDll[] = L"WindowShadowTunerPayload.dll";

inline std::wstring TaskExePath();

// ---------------------------------------------------------------------------
// Configuration (HKCU\Software\WindowShadowTuner)
// ---------------------------------------------------------------------------
struct Config {
    bool enabled = false;
    int intensity = static_cast<int>(wst::kDefaultIntensity);
    int size = static_cast<int>(wst::kDefaultSize);
};

inline int ClampInt(int value, int lo, int hi) {
    return value < lo ? lo : (value > hi ? hi : value);
}

inline void NormalizeConfig(Config& c) {
    c.intensity = ClampInt(c.intensity, static_cast<int>(wst::kIntensityMin),
                           static_cast<int>(wst::kIntensityMax));
    c.size = ClampInt(c.size, static_cast<int>(wst::kSizeMin),
                      static_cast<int>(wst::kSizeMax));
}

// Valeurs par défaut sans changer l'état activé/désactivé.
inline Config ResetConfigValues(const Config& current) {
    Config c = current;
    c.intensity = static_cast<int>(wst::kDefaultIntensity);
    c.size = static_cast<int>(wst::kDefaultSize);
    return c;
}

inline bool IsValidIntensity(DWORD value) {
    return value >= wst::kIntensityMin && value <= wst::kIntensityMax;
}

inline bool IsValidSize(DWORD value) {
    return value >= wst::kSizeMin && value <= wst::kSizeMax;
}

inline DWORD ReadDword(const wchar_t* name, DWORD defaultValue = 0) {
    DWORD value = defaultValue;
    DWORD size = sizeof(value);
    DWORD type = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kRegSubKey, name, RRF_RT_REG_DWORD,
                     &type, &value, &size) != ERROR_SUCCESS) {
        return defaultValue;
    }
    return value;
}

inline bool WriteDword(const wchar_t* name, DWORD value) {
    return RegSetKeyValueW(HKEY_CURRENT_USER, kRegSubKey, name, REG_DWORD,
                           &value, sizeof(value)) == ERROR_SUCCESS;
}

inline Config LoadConfig() {
    Config c;
    c.enabled = ReadDword(L"Enabled", 0) != 0;
    c.intensity =
        static_cast<int>(ReadDword(L"Intensity", wst::kDefaultIntensity));
    c.size = static_cast<int>(ReadDword(L"Size", wst::kDefaultSize));
    NormalizeConfig(c);
    return c;
}

inline bool SaveConfig(const Config& c) {
    Config normalized = c;
    NormalizeConfig(normalized);
    bool ok = true;
    ok = WriteDword(L"Enabled", normalized.enabled ? 1 : 0) && ok;
    ok = WriteDword(L"Intensity",
                    static_cast<DWORD>(normalized.intensity)) &&
         ok;
    ok = WriteDword(L"Size", static_cast<DWORD>(normalized.size)) && ok;
    return ok;
}

// ---------------------------------------------------------------------------
// Langue : 0 = auto (langue de Windows), 1 = français, 2 = anglais.
// ---------------------------------------------------------------------------
inline bool ResolveEnglish(int mode) {
    if (mode == 2) {
        return true;
    }
    if (mode == 1) {
        return false;
    }
    return PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_FRENCH;
}

inline int NormalizeLanguageMode(DWORD raw) {
    return raw > 2 ? 0 : static_cast<int>(raw);
}

inline void LoadLanguageFromRegistry(int& mode, bool& english) {
    mode = NormalizeLanguageMode(ReadDword(L"Language", 0));
    english = ResolveEnglish(mode);
}

// ---------------------------------------------------------------------------
// Chemins et processus cachés
// ---------------------------------------------------------------------------
inline std::wstring ModuleDir() {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return L"";
    }
    std::wstring s(path, n);
    size_t slash = s.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : s.substr(0, slash + 1);
}

inline std::wstring PayloadBinPath() {
    return ModuleDir() + kPayloadDll;
}

inline std::wstring SystemExe(const wchar_t* relative) {
    wchar_t dir[MAX_PATH];
    const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    const std::wstring base =
        (n > 0 && n < MAX_PATH) ? std::wstring(dir, n) : L"C:\\Windows";
    return base + relative;
}

inline std::wstring SchtasksExe() {
    return SystemExe(L"\\schtasks.exe");
}

// Variante qui capture la sortie standard (et d'erreur) de la commande, sans
// fenêtre, avec un délai maximal et une taille bornée.
inline bool RunHiddenCapture(const std::wstring& commandLine, std::string& output,
                             DWORD* exitCode, DWORD timeoutMs = 30000) {
    output.clear();
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) {
        return false;
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = commandLine;
    const BOOL created =
        CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE,
                       CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(writePipe);
    if (!created) {
        CloseHandle(readPipe);
        return false;
    }
    constexpr size_t kMaxCapture = 1 << 20;
    char buffer[4096];
    auto drain = [&]() {
        DWORD available = 0;
        while (PeekNamedPipe(readPipe, nullptr, 0, nullptr, &available, nullptr) &&
               available > 0) {
            DWORD chunk = 0;
            const DWORD want = available < sizeof(buffer)
                                   ? available
                                   : static_cast<DWORD>(sizeof(buffer));
            if (!ReadFile(readPipe, buffer, want, &chunk, nullptr) ||
                chunk == 0) {
                break;
            }
            if (output.size() < kMaxCapture) {
                const size_t room = kMaxCapture - output.size();
                output.append(buffer, chunk < room ? chunk : room);
            }
        }
    };
    DWORD code = 1;
    const ULONGLONG start = GetTickCount64();
    for (;;) {
        drain();
        if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
            drain();
            GetExitCodeProcess(pi.hProcess, &code);
            break;
        }
        if (GetTickCount64() - start >= timeoutMs) {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 1000);
            code = WAIT_TIMEOUT;
            break;
        }
        Sleep(10);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(readPipe);
    *exitCode = code;
    return true;
}

// Lance une commande sans fenêtre et attend sa fin (au plus timeoutMs), sans
// exploiter sa sortie.
inline bool RunHidden(const std::wstring& commandLine, DWORD* exitCode,
                      DWORD timeoutMs = 30000) {
    std::string ignored;
    return RunHiddenCapture(commandLine, ignored, exitCode, timeoutMs);
}

// Décode la sortie d'un programme console : UTF-16 (BOM), UTF-8 strict, sinon
// page de codes OEM (sortie redirigée de schtasks sans console attachée).
inline std::wstring DecodeConsoleText(const std::string& data) {
    if (data.size() >= 2) {
        const unsigned char b0 = static_cast<unsigned char>(data[0]);
        const unsigned char b1 = static_cast<unsigned char>(data[1]);
        if ((b0 == 0xFF && b1 == 0xFE) || (b0 == 0xFE && b1 == 0xFF)) {
            const bool littleEndian = b0 == 0xFF;
            std::wstring out;
            out.reserve((data.size() - 2) / 2);
            for (size_t i = 2; i + 1 < data.size(); i += 2) {
                const unsigned char lo = static_cast<unsigned char>(
                    data[littleEndian ? i : i + 1]);
                const unsigned char hi = static_cast<unsigned char>(
                    data[littleEndian ? i + 1 : i]);
                out.push_back(static_cast<wchar_t>(lo | (hi << 8)));
            }
            return out;
        }
    }
    size_t offset = 0;
    if (data.size() >= 3 && static_cast<unsigned char>(data[0]) == 0xEF &&
        static_cast<unsigned char>(data[1]) == 0xBB &&
        static_cast<unsigned char>(data[2]) == 0xBF) {
        offset = 3;
    }
    const char* bytes = data.data() + offset;
    const int length = static_cast<int>(data.size() - offset);
    if (length <= 0) {
        return L"";
    }
    auto decode = [&](UINT codepage, DWORD flags) -> std::wstring {
        const int needed =
            MultiByteToWideChar(codepage, flags, bytes, length, nullptr, 0);
        if (needed <= 0) {
            return L"";
        }
        std::wstring out(static_cast<size_t>(needed), L'\0');
        if (MultiByteToWideChar(codepage, flags, bytes, length, out.data(),
                                needed) <= 0) {
            return L"";
        }
        return out;
    };
    std::wstring utf8 = decode(CP_UTF8, MB_ERR_INVALID_CHARS);
    return utf8.empty() ? decode(CP_OEMCP, 0) : utf8;
}

// ---------------------------------------------------------------------------
// Tâche planifiée « Démarrer avec Windows »
// ---------------------------------------------------------------------------
enum class TaskState { Missing, Enabled, Disabled, StalePath };

inline std::wstring XmlUnescape(std::wstring text) {
    struct Entity {
        const wchar_t* from;
        const wchar_t* to;
    };
    // &amp; en dernier pour ne pas réinterpréter les entités déjà décodées.
    const Entity entities[] = {{L"&lt;", L"<"},
                               {L"&gt;", L">"},
                               {L"&quot;", L"\""},
                               {L"&apos;", L"'"},
                               {L"&amp;", L"&"}};
    for (const Entity& e : entities) {
        const size_t fromLen = wcslen(e.from);
        size_t pos = 0;
        while ((pos = text.find(e.from, pos)) != std::wstring::npos) {
            text.replace(pos, fromLen, e.to);
            pos += wcslen(e.to);
        }
    }
    return text;
}

// Lit le XML d'une tâche (format Task Scheduler) : absente si vide, désactivée
// si <Enabled>false, périmée si la commande ne correspond pas à expectedExe.
inline TaskState ParseTaskXml(const std::wstring& xml,
                              const std::wstring& expectedExe) {
    if (xml.empty()) {
        return TaskState::Missing;
    }
    if (xml.find(L"<Enabled>false") != std::wstring::npos) {
        return TaskState::Disabled;
    }
    const std::wstring open = L"<Command>";
    const std::wstring close = L"</Command>";
    const size_t start = xml.find(open);
    if (start == std::wstring::npos) {
        return TaskState::StalePath;
    }
    const size_t end = xml.find(close, start + open.size());
    if (end == std::wstring::npos) {
        return TaskState::StalePath;
    }
    std::wstring command =
        xml.substr(start + open.size(), end - start - open.size());
    size_t first = 0;
    while (first < command.size() &&
           (command[first] == L' ' || command[first] == L'\t' ||
            command[first] == L'\r' || command[first] == L'\n')) {
        ++first;
    }
    size_t last = command.size();
    while (last > first &&
           (command[last - 1] == L' ' || command[last - 1] == L'\t' ||
            command[last - 1] == L'\r' || command[last - 1] == L'\n')) {
        --last;
    }
    command = XmlUnescape(command.substr(first, last - first));
    return _wcsicmp(command.c_str(), expectedExe.c_str()) == 0
               ? TaskState::Enabled
               : TaskState::StalePath;
}

// Repli : schtasks /Query /XML renvoie le même XML (désactivation et chemin
// d'action compris) que le fichier interne, illisible ici.
inline TaskState QueryTaskStateViaSchtasks(
    const std::wstring& expectedExe,
    const wchar_t* taskName = kTaskName) {
    std::string raw;
    DWORD code = 1;
    const std::wstring cmd = L"\"" + SchtasksExe() + L"\" /Query /TN \"" +
                             taskName + L"\" /XML";
    if (!RunHiddenCapture(cmd, raw, &code) || code != 0) {
        return TaskState::Missing;
    }
    const std::wstring xml = DecodeConsoleText(raw);
    return xml.empty() ? TaskState::Missing : ParseTaskXml(xml, expectedExe);
}

// Lit le fichier XML interne de la tâche (rapide, sans processus). Repli sur
// schtasks si ce fichier n'est pas lisible.
inline TaskState QueryTaskState() {
    const std::wstring expected = TaskExePath();
    const std::wstring path = SystemExe(L"\\Tasks\\") + kTaskName;
    HANDLE file = CreateFileW(
        path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER size{};
        std::wstring xml;
        if (GetFileSizeEx(file, &size) && size.QuadPart > 0 &&
            size.QuadPart <= (1 << 20)) {
            std::string raw(static_cast<size_t>(size.QuadPart), '\0');
            DWORD read = 0;
            if (ReadFile(file, &raw[0], static_cast<DWORD>(raw.size()), &read,
                         nullptr)) {
                raw.resize(read);
                const size_t count = raw.size() / sizeof(wchar_t);
                if (count > 0) {
                    xml.assign(reinterpret_cast<const wchar_t*>(raw.data()),
                               count);
                    if (!xml.empty() && xml[0] == 0xFEFF) {
                        xml.erase(0, 1);
                    }
                }
            }
        }
        CloseHandle(file);
        if (!xml.empty()) {
            return ParseTaskXml(xml, expected);
        }
        return QueryTaskStateViaSchtasks(expected);
    }
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
        return TaskState::Missing;
    }
    return QueryTaskStateViaSchtasks(expected);
}

// ---------------------------------------------------------------------------
// Payload binaire : la copie chargée dans dwm.exe est la DLL déposée dans
// %ProgramData% ; si bin\WindowShadowTunerPayload.dll diffère, le payload
// chargé est une autre version (il faut « reload » ou redémarrer dwm.exe).
// ---------------------------------------------------------------------------
inline std::wstring ProgramDataWstDir() {
    wchar_t base[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"ProgramData", base, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return L"";
    }
    return std::wstring(base, n) + L"\\WindowShadowTuner";
}

inline std::wstring StagedPayloadPath() {
    const std::wstring dir = ProgramDataWstDir();
    return dir.empty() ? L"" : dir + L"\\" + kPayloadDll;
}

// Copie protégée de WindowShadowTuner.exe utilisée par la tâche d'ouverture
// de session (le dossier du projet peut être modifiable par l'utilisateur).
inline std::wstring TaskExePath() {
    const std::wstring dir = ProgramDataWstDir();
    return dir.empty() ? L"" : dir + L"\\task\\WindowShadowTuner.exe";
}

inline bool ReadWholeFile(const std::wstring& path, std::string& out) {
    HANDLE file = CreateFileW(
        path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(file, &size) && size.QuadPart >= 0 &&
              size.QuadPart <= (16 << 20);
    if (ok) {
        out.resize(static_cast<size_t>(size.QuadPart));
        size_t total = 0;
        while (total < out.size()) {
            DWORD chunk = 0;
            if (!ReadFile(file, &out[total],
                          static_cast<DWORD>(out.size() - total), &chunk,
                          nullptr) ||
                chunk == 0) {
                ok = false;
                break;
            }
            total += chunk;
        }
    }
    CloseHandle(file);
    return ok;
}

inline bool FilesDiffer(const std::wstring& a, const std::wstring& b) {
    std::string left;
    std::string right;
    if (!ReadWholeFile(a, left) || !ReadWholeFile(b, right)) {
        return true;  // dans le doute, considérer la copie chargée comme périmée
    }
    return left != right;
}

inline bool PayloadBinaryDiffers() {
    const std::wstring staged = StagedPayloadPath();
    if (staged.empty()) {
        return true;
    }
    return FilesDiffer(PayloadBinPath(), staged);
}

// ---------------------------------------------------------------------------
// Section partagée : lecture des séquences, publication sérialisée
// ---------------------------------------------------------------------------
inline LONG ReadReady(const wst::SharedState* shared) {
    return InterlockedCompareExchange(
        const_cast<volatile LONG*>(&shared->ready), 0, 0);
}

inline LONG ReadAppliedSeq(const wst::SharedState* shared) {
    return InterlockedCompareExchange(
        const_cast<volatile LONG*>(&shared->appliedSeq), 0, 0);
}

inline LONG ReadRequestSeq(const wst::SharedState* shared) {
    return InterlockedCompareExchange(
        const_cast<volatile LONG*>(&shared->requestSeq), 0, 0);
}

// Mutex nommé (DACL Everyone, comme la section) : sérialise l'écriture des
// champs et l'incrément de requestSeq entre le CLI et l'interface.
struct RequestLock {
    HANDLE mutex = nullptr;

    RequestLock() {
        PSECURITY_DESCRIPTOR sd = nullptr;
        ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;GA;;;WD)", SDDL_REVISION_1, &sd, nullptr);
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.lpSecurityDescriptor = sd;
        mutex = CreateMutexW(sd ? &sa : nullptr, FALSE, wst::kRequestMutexName);
        if (sd) {
            LocalFree(sd);
        }
        if (mutex) {
            WaitForSingleObject(mutex, 5000);
        }
    }
    ~RequestLock() {
        if (mutex) {
            ReleaseMutex(mutex);
            CloseHandle(mutex);
        }
    }
    RequestLock(const RequestLock&) = delete;
    RequestLock& operator=(const RequestLock&) = delete;
};

// Publie une requête complète (champs + numéro + réveil du payload) sous le
// mutex ; retourne le numéro de séquence attribué.
inline LONG PublishShared(wst::SharedState* shared, DWORD enabled,
                          DWORD intensity, DWORD size) {
    RequestLock lock;
    InterlockedExchange64(&shared->request,
                          wst::PackRequest(enabled != 0, intensity, size));
    const LONG seq = InterlockedIncrement(&shared->requestSeq);
    HANDLE notify = OpenEventW(EVENT_MODIFY_STATE, FALSE, wst::kEventName);
    if (notify) {
        SetEvent(notify);
        CloseHandle(notify);
    }
    return seq;
}

// Attend que le payload sorte de l'état « en cours » (0).
inline LONG WaitReady(const wst::SharedState* shared, DWORD timeoutMs) {
    const ULONGLONG start = GetTickCount64();
    for (;;) {
        const LONG ready = ReadReady(shared);
        if (ready != 0 || GetTickCount64() - start >= timeoutMs) {
            return ready;
        }
        Sleep(5);
    }
}

// Vrai quand le payload a appliqué la requête seq ou une requête plus récente
// (une publication concurrente peut avoir pris le numéro suivant).
inline bool WaitApplied(const wst::SharedState* shared, LONG seq,
                        DWORD timeoutMs) {
    const ULONGLONG start = GetTickCount64();
    while (ReadAppliedSeq(shared) < seq) {
        if (GetTickCount64() - start >= timeoutMs) {
            return false;
        }
        Sleep(5);
    }
    return true;
}

}  // namespace app
