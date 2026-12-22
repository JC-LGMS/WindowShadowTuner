// SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
// WindowShadowTunerGui.cpp — interface graphique Win32 native (GDI+, thème
// clair/sombre + accent système, DPI par moniteur, position mémorisée),
// calquée sur les principes de BacklightSync / SoundIconHider.
//
// Réglages dans HKCU\Software\WindowShadowTuner (partagés avec le CLI) :
// Enabled, Intensity, Size, Language, GuiTheme, GuiX, GuiY.
//
// L'interface n'est pas résidente : la fermer n'arrête pas le réglage, qui
// vit dans le payload injecté dans dwm.exe. Quand le payload est absent
// (démarrage de Windows, redémarrage de DWM), l'activation lance le CLI
// WindowShadowTuner.exe « on » élevé (une invite UAC), seul chemin qui peut
// injecter dans dwm.exe ; une fois le payload chargé, tout est appliqué sans
// élévation par la section de mémoire partagée.
//
// Licence : GPL-3.0-or-later (voir LICENSE).

#include <windows.h>
#include <windowsx.h>
#include <algorithm>
using std::max;
using std::min;
#include <objidl.h>
#include <gdiplus.h>
#include <commctrl.h>
#include <shellapi.h>

#include "../common/AppCommon.h"
#include "../common/UpdateCheck.h"
#include "../common/Version.h"
#include "../common/WindowShadowShared.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <tuple>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace {

using namespace Gdiplus;
using namespace app;

// ---------------------------------------------------------------------------
// Constantes
// ---------------------------------------------------------------------------
constexpr wchar_t kMutexName[] = L"Local\\WindowShadowTunerGui";
constexpr wchar_t kWindowClass[] = L"WindowShadowTunerGuiWindow";
constexpr wchar_t kAboutClass[] = L"WindowShadowTunerAbout";

// Langue : 0 = auto (langue de Windows), 1 = français, 2 = anglais.
int g_langMode = 0;
bool g_english = false;

const wchar_t* T(const wchar_t* fr, const wchar_t* en) {
    return g_english ? en : fr;
}

void ReloadLanguage() {
    LoadLanguageFromRegistry(g_langMode, g_english);
}

constexpr wchar_t kPersonalizeKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
constexpr wchar_t kAccentKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent";
constexpr wchar_t kDwmKey[] = L"Software\\Microsoft\\Windows\\DWM";

constexpr UINT kMsgShow = WM_APP + 1;
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerMs = 1000;
constexpr ULONGLONG kThemeCheckMs = 10000;

constexpr int kIntensityStep = 5;
constexpr int kSizeStep = 5;

// Dimensions en unités 96 DPI (zone cliente).
constexpr int kClientWidth = 460;
constexpr int kClientHeight = 512;

// Identifiants des contrôles.
constexpr int kIdEnabled = 101;
constexpr int kIdIntDec = 102;
constexpr int kIdIntInc = 103;
constexpr int kIdSizeDec = 104;
constexpr int kIdSizeInc = 105;
constexpr int kIdThemeAuto = 106;
constexpr int kIdThemeLight = 107;
constexpr int kIdThemeDark = 108;
constexpr int kIdAutostart = 109;
constexpr int kIdLangAuto = 110;
constexpr int kIdLangFr = 111;
constexpr int kIdLangEn = 112;
constexpr int kIdAbout = 113;
constexpr int kIdReset = 114;
constexpr int kIdMax = 115;

// ---------------------------------------------------------------------------
// Thème : clair/sombre (Auto = réglage Windows) + couleur d'accentuation
// ---------------------------------------------------------------------------
struct Theme {
    bool dark = false;
    COLORREF accentBase = RGB(0, 103, 192);
    COLORREF bg = RGB(243, 243, 243);
    COLORREF card = RGB(255, 255, 255);
    COLORREF border = RGB(224, 224, 224);
    COLORREF text = RGB(26, 26, 26);
    COLORREF muted = RGB(96, 96, 96);
    COLORREF accent = RGB(0, 103, 192);
    COLORREF onAccent = RGB(255, 255, 255);
    COLORREF green = RGB(15, 123, 15);
    COLORREF switchOff = RGB(234, 234, 234);
    COLORREF switchOffBorder = RGB(178, 178, 178);
    COLORREF switchKnob = RGB(92, 92, 92);
};

COLORREF MixColor(COLORREF a, COLORREF b, int percentB) {
    const int pa = 100 - percentB;
    return RGB((GetRValue(a) * pa + GetRValue(b) * percentB) / 100,
               (GetGValue(a) * pa + GetGValue(b) * percentB) / 100,
               (GetBValue(a) * pa + GetBValue(b) * percentB) / 100);
}

int Luma(COLORREF c) {
    return (GetRValue(c) * 299 + GetGValue(c) * 587 + GetBValue(c) * 114) /
           1000;
}

bool SystemUsesDarkTheme() {
    DWORD value = 1;
    DWORD size = sizeof(value);
    DWORD type = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kPersonalizeKey, L"AppsUseLightTheme",
                     RRF_RT_REG_DWORD, &type, &value, &size) != ERROR_SUCCESS) {
        return false;
    }
    return value == 0;
}

COLORREF SystemAccentColor() {
    DWORD value = 0;
    DWORD size = sizeof(value);
    DWORD type = 0;
    // AccentColorMenu est stocké en 0xAABBGGRR (COLORREF).
    if (RegGetValueW(HKEY_CURRENT_USER, kAccentKey, L"AccentColorMenu",
                     RRF_RT_REG_DWORD, &type, &value, &size) == ERROR_SUCCESS &&
        (value & 0xFFFFFF) != 0) {
        return RGB(value & 0xFF, (value >> 8) & 0xFF, (value >> 16) & 0xFF);
    }
    size = sizeof(value);
    // Repli : ColorizationColor du DWM, stocké en 0xAARRGGBB.
    if (RegGetValueW(HKEY_CURRENT_USER, kDwmKey, L"ColorizationColor",
                     RRF_RT_REG_DWORD, &type, &value, &size) == ERROR_SUCCESS) {
        const COLORREF color =
            RGB((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF);
        if ((color & 0xFFFFFF) != 0) {
            return color;
        }
    }
    return RGB(0, 103, 192);
}

// ---------------------------------------------------------------------------
// État runtime du payload (section partagée avec dwm.exe)
// ---------------------------------------------------------------------------
struct RuntimeState {
    bool mappingPresent = false;
    LONG ready = 0;
    LONG appliedSeq = 0;
    LONG requestSeq = 0;
    DWORD sharedEnabled = 0;
    DWORD sharedIntensity = wst::kDefaultIntensity;
    DWORD sharedSize = wst::kDefaultSize;
    wchar_t message[240] = L"";
};

volatile LONG g_pendingRefreshes = 0;

DWORD WINAPI RefreshShadowThreadProc(LPVOID) {
    wst::RefreshDropShadowSetting();
    InterlockedDecrement(&g_pendingRefreshes);
    return 0;
}

void StartShadowRefresh() {
    InterlockedIncrement(&g_pendingRefreshes);
    HANDLE thread = CreateThread(nullptr, 0, RefreshShadowThreadProc, nullptr,
                                 0, nullptr);
    if (thread) {
        CloseHandle(thread);
    } else {
        InterlockedDecrement(&g_pendingRefreshes);
    }
}

bool ReadRuntime(RuntimeState& out) {
    out = RuntimeState{};
    HANDLE mapping =
        OpenFileMappingW(FILE_MAP_READ, FALSE, wst::kSharedName);
    if (!mapping) {
        return false;
    }
    const auto* shared = static_cast<const wst::SharedState*>(
        MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(wst::SharedState)));
    if (shared) {
        out.mappingPresent = true;
        out.ready = shared->ready;
        out.appliedSeq = shared->appliedSeq;
        out.requestSeq = shared->requestSeq;
        bool enabled = false;
        DWORD intensity = wst::kDefaultIntensity;
        DWORD size = wst::kDefaultSize;
        wst::UnpackRequest(wst::ReadRequest(shared), &enabled, &intensity,
                           &size);
        out.sharedEnabled = enabled ? 1 : 0;
        out.sharedIntensity = intensity;
        out.sharedSize = size;
        // Les noms sont fixes et le tampon non nul-terminé possible : borner.
        const size_t len =
            wcsnlen(shared->message, ARRAYSIZE(shared->message) - 1);
        wmemcpy_s(out.message, ARRAYSIZE(out.message), shared->message, len);
        out.message[len] = L'\0';
        UnmapViewOfFile(shared);
    }
    CloseHandle(mapping);
    return out.mappingPresent;
}

bool IsActive(const RuntimeState& rt) {
    return rt.mappingPresent && rt.ready == 1 && rt.sharedEnabled != 0;
}

bool IsApplied(const RuntimeState& rt) {
    return rt.mappingPresent && rt.ready == 1 &&
           rt.appliedSeq == rt.requestSeq;
}

enum class PublishResult { Ok, NotFound, Timeout };

PublishResult PublishToPayload(const Config& cfg, DWORD timeoutMs) {
    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE,
                                      wst::kSharedName);
    if (!mapping) {
        return PublishResult::NotFound;
    }
    auto* shared = static_cast<wst::SharedState*>(
        MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0,
                      sizeof(wst::SharedState)));
    if (!shared) {
        CloseHandle(mapping);
        return PublishResult::NotFound;
    }
    const LONG refreshBefore = wst::ReadRefreshSeq(shared);
    const LONG seq = PublishShared(
        shared, cfg.enabled ? 1 : 0,
        static_cast<DWORD>(ClampInt(cfg.intensity,
                                    static_cast<int>(wst::kIntensityMin),
                                    static_cast<int>(wst::kIntensityMax))),
        static_cast<DWORD>(ClampInt(cfg.size, static_cast<int>(wst::kSizeMin),
                                    static_cast<int>(wst::kSizeMax))));
    const bool applied = WaitApplied(shared, seq, timeoutMs);
    const bool changed =
        applied && wst::ReadRefreshSeq(shared) != refreshBefore;
    UnmapViewOfFile(shared);
    CloseHandle(mapping);
    if (changed) {
        StartShadowRefresh();
    }
    return applied ? PublishResult::Ok : PublishResult::Timeout;
}

int MonitorDpi(HMONITOR monitor) {
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static GetDpiForMonitorFn getDpi = []() {
        HMODULE shcore = LoadLibraryW(L"shcore.dll");
        return shcore ? reinterpret_cast<GetDpiForMonitorFn>(
                            GetProcAddress(shcore, "GetDpiForMonitor"))
                      : nullptr;
    }();
    UINT dx = 0, dy = 0;
    if (getDpi && monitor &&
        SUCCEEDED(getDpi(monitor, 0 /* MDT_EFFECTIVE_DPI */, &dx, &dy)) &&
        dx > 0) {
        return static_cast<int>(dx);
    }
    return 96;
}

bool MonitorWorkArea(HMONITOR monitor, RECT& work) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (monitor && GetMonitorInfoW(monitor, &info)) {
        work = info.rcWork;
        return true;
    }
    return false;
}

HRESULT SetDwmAttribute(HWND hwnd, DWORD attribute, LPCVOID value, DWORD size) {
    using DwmSetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static DwmSetWindowAttributeFn setAttribute = []() {
        HMODULE dwmapi = LoadLibraryW(L"dwmapi.dll");
        return dwmapi ? reinterpret_cast<DwmSetWindowAttributeFn>(
                            GetProcAddress(dwmapi, "DwmSetWindowAttribute"))
                      : nullptr;
    }();
    return setAttribute ? setAttribute(hwnd, attribute, value, size)
                        : static_cast<HRESULT>(E_NOTIMPL);
}

// ---------------------------------------------------------------------------
// État global
// ---------------------------------------------------------------------------
struct UiState {
    int cfgEnabled = 0, intensity = 0, size = 0;
    int present = 0, ready = 0, appliedSeq = 0, requestSeq = 0,
        sharedEnabled = 0, sharedIntensity = 0, sharedSize = 0;
    int themeMode = 0, dark = 0, accent = 0;
    int autostart = 0;
    int stale = 0;
    int langMode = 0, english = 0;
    std::wstring message;
    bool operator==(const UiState& o) const {
        return std::tie(cfgEnabled, intensity, size, present, ready,
                        appliedSeq, requestSeq, sharedEnabled, sharedIntensity,
                        sharedSize, themeMode, dark, accent, autostart, stale,
                        langMode, english, message) ==
               std::tie(o.cfgEnabled, o.intensity, o.size, o.present, o.ready,
                        o.appliedSeq, o.requestSeq, o.sharedEnabled,
                        o.sharedIntensity, o.sharedSize, o.themeMode, o.dark,
                        o.accent, o.autostart, o.stale, o.langMode, o.english,
                        o.message);
    }
};

struct App {
    HWND window = nullptr;
    HWND controls[kIdMax] = {};
    HFONT fontCardTitle = nullptr;
    HFONT fontSmall = nullptr;
    HFONT fontLabel = nullptr;
    HFONT fontValue = nullptr;
    HFONT fontSegment = nullptr;
    Theme theme;
    int themeMode = 0;
    bool themeReady = false;
    int dpi = 96;
    Config cfg;
    RuntimeState rt;
    bool autostart = false;
    bool payloadStale = false;
    UiState lastState;
    bool hasLastState = false;
    ULONGLONG lastThemeCheckMs = 0;
    ULONGLONG lastPayloadCheckMs = 0;
    bool payloadChecked = false;
};

App g;

HWND g_aboutWindow = nullptr;
RECT g_aboutLink{};
RECT g_aboutRelease{};
RECT g_aboutClose{};
RECT g_aboutUpdate{};
std::wstring g_aboutUpdateStatus;
std::wstring g_aboutReleaseUrl;
bool g_aboutUpdateBusy = false;

enum AboutFocus {
    kAboutFocusRepo = 0,
    kAboutFocusRelease,
    kAboutFocusUpdate,
    kAboutFocusClose
};
int g_aboutFocus = kAboutFocusClose;
constexpr UINT kMsgUpdateDone = WM_APP + 2;

struct UpdateResult {
    bool ok = false;
    std::wstring latest;
    std::wstring error;
};

DWORD WINAPI UpdateCheckThread(LPVOID param) {
    auto* result = new UpdateResult();
    result->ok = CheckForUpdate(L"WindowShadowTuner", result->latest,
                                result->error);
    if (!PostMessageW(static_cast<HWND>(param), kMsgUpdateDone, 0,
                      reinterpret_cast<LPARAM>(result))) {
        delete result;
    }
    return 0;
}

void ShowAbout();

int Px(int value) {
    return MulDiv(value, g.dpi, 96);
}

Color GdiColor(COLORREF color, BYTE alpha = 255) {
    return Color(alpha, GetRValue(color), GetGValue(color), GetBValue(color));
}

void BuildTheme(bool dark, COLORREF accentBase) {
    Theme t;
    t.dark = dark;
    t.accentBase = accentBase;
    // En thème sombre, l'accent système est éclairci pour rester lisible.
    t.accent = dark ? MixColor(accentBase, RGB(255, 255, 255), 22)
                    : accentBase;
    t.onAccent = Luma(t.accent) > 150 ? RGB(20, 20, 20) : RGB(255, 255, 255);
    if (dark) {
        t.bg = RGB(28, 28, 28);
        t.card = RGB(40, 40, 40);
        t.border = RGB(64, 64, 64);
        t.text = RGB(240, 240, 240);
        t.muted = RGB(170, 170, 170);
        t.green = RGB(108, 203, 119);
        t.switchOff = RGB(70, 70, 70);
        t.switchOffBorder = RGB(105, 105, 105);
        t.switchKnob = RGB(200, 200, 200);
    } else {
        t.bg = RGB(243, 243, 243);
        t.card = RGB(255, 255, 255);
        t.border = RGB(224, 224, 224);
        t.text = RGB(26, 26, 26);
        t.muted = RGB(96, 96, 96);
        t.green = RGB(15, 123, 15);
        t.switchOff = RGB(234, 234, 234);
        t.switchOffBorder = RGB(178, 178, 178);
        t.switchKnob = RGB(92, 92, 92);
    }
    g.theme = t;
    g.themeReady = true;
}

// Relit le thème système et l'accent pour le mode mémorisé (g.themeMode) ;
// true si changement.
bool ComputeTheme() {
    const int mode = (g.themeMode < 0 || g.themeMode > 2) ? 0 : g.themeMode;
    const bool dark = mode == 2 || (mode == 0 && SystemUsesDarkTheme());
    const COLORREF accentBase = SystemAccentColor();
    const bool changed = !g.themeReady || g.theme.dark != dark ||
                         g.theme.accentBase != accentBase;
    if (changed) {
        BuildTheme(dark, accentBase);
    }
    return changed;
}

void ApplyDarkTitleBar(HWND hwnd) {
    const BOOL dark = g.theme.dark ? TRUE : FALSE;
    // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE (barre de titre sombre/clair).
    SetDwmAttribute(hwnd, 20, &dark, sizeof(dark));
}

void ShowError(const wchar_t* text) {
    MessageBoxW(g.window, text, L"WindowShadowTuner", MB_ICONWARNING | MB_OK);
}

// Lance WindowShadowTuner.exe élevé (verb « runas ») et attend sa fin.
bool RunCliElevated(const std::wstring& exePath, const wchar_t* args,
                    DWORD* exitCode, DWORD* shellError,
                    bool* timedOut = nullptr) {
    if (timedOut) {
        *timedOut = false;
    }
    const std::wstring dir = ModuleDir();
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = exePath.c_str();
    sei.lpParameters = args;
    sei.lpDirectory = dir.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) {
        *shellError = GetLastError();
        return false;
    }
    *shellError = 0;
    const DWORD wait = WaitForSingleObject(sei.hProcess, 60000);
    DWORD code = 1;
    if (wait == WAIT_TIMEOUT) {
        // Toujours en cours (PowerShell lent...) : ne pas faire croire à fini.
        code = 0;
        if (timedOut) {
            *timedOut = true;
        }
    } else if (wait != WAIT_OBJECT_0 ||
               !GetExitCodeProcess(sei.hProcess, &code)) {
        code = 1;
    }
    CloseHandle(sei.hProcess);
    *exitCode = code;
    return true;
}

// ---------------------------------------------------------------------------
// Dessin (GDI+ pour les formes, GDI pour le texte)
// ---------------------------------------------------------------------------
void AddRoundRect(GraphicsPath& path, REAL x, REAL y, REAL w, REAL h,
                  REAL radius) {
    if (radius * 2 > w) {
        radius = w / 2;
    }
    if (radius * 2 > h) {
        radius = h / 2;
    }
    REAL d = radius * 2;
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
}

void DrawCard(Graphics& graphics, const RECT& rect) {
    const REAL radius = static_cast<REAL>(Px(10));
    const REAL x = static_cast<REAL>(rect.left);
    const REAL y = static_cast<REAL>(rect.top);
    const REAL w = static_cast<REAL>(rect.right - rect.left - 1);
    const REAL h = static_cast<REAL>(rect.bottom - rect.top - 1);
    GraphicsPath path;
    AddRoundRect(path, x + 0.5f, y + 0.5f, w, h, radius);
    SolidBrush fill(GdiColor(g.theme.card));
    graphics.FillPath(&fill, &path);
    Pen border(GdiColor(g.theme.border), 1.0f);
    graphics.DrawPath(&border, &path);
}

void DrawSwitch(HDC dc, const RECT& rc, bool on, bool focus) {
    Graphics graphics(dc);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(PixelOffsetModeHalf);

    SolidBrush card(GdiColor(g.theme.card));
    graphics.FillRectangle(&card, static_cast<INT>(rc.left), static_cast<INT>(rc.top), static_cast<INT>(rc.right - rc.left), static_cast<INT>(rc.bottom - rc.top));

    const int width = rc.right - rc.left;
    const int height = rc.bottom - rc.top;
    const int trackW = Px(40);
    const int trackH = Px(22);
    const int tx = rc.left + (width - trackW) / 2;
    const int ty = rc.top + (height - trackH) / 2;

    GraphicsPath track;
    AddRoundRect(track, static_cast<REAL>(tx), static_cast<REAL>(ty),
                 static_cast<REAL>(trackW), static_cast<REAL>(trackH),
                 trackH / 2.0f);

    SolidBrush fill(GdiColor(on ? g.theme.accent : g.theme.switchOff));
    graphics.FillPath(&fill, &track);
    if (!on) {
        Pen pen(GdiColor(g.theme.switchOffBorder), 1.5f);
        graphics.DrawPath(&pen, &track);
    }

    const int knobD = trackH - Px(6);
    const REAL kx = on ? static_cast<REAL>(tx + trackW - knobD - Px(3))
                       : static_cast<REAL>(tx + Px(3));
    const REAL ky = static_cast<REAL>(ty + (trackH - knobD) / 2);
    SolidBrush knob(on ? Color(255, 255, 255, 255) : GdiColor(g.theme.switchKnob));
    graphics.FillEllipse(&knob, kx, ky, static_cast<REAL>(knobD),
                         static_cast<REAL>(knobD));

    if (focus) {
        RECT focusRect = rc;
        InflateRect(&focusRect, -Px(2), -Px(2));
        GraphicsPath ring;
        AddRoundRect(ring, static_cast<REAL>(focusRect.left),
                     static_cast<REAL>(focusRect.top),
                     static_cast<REAL>(focusRect.right - focusRect.left - 1),
                     static_cast<REAL>(focusRect.bottom - focusRect.top - 1),
                     static_cast<REAL>(Px(6)));
        Pen pen(GdiColor(g.theme.accent), 1.5f);
        graphics.DrawPath(&pen, &ring);
    }
}

void DrawSegment(HDC dc, const RECT& rc, const wchar_t* text, bool selected,
                 bool focus, HFONT font) {
    Graphics graphics(dc);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
    SolidBrush card(GdiColor(g.theme.card));
    graphics.FillRectangle(&card, static_cast<INT>(rc.left), static_cast<INT>(rc.top), static_cast<INT>(rc.right - rc.left), static_cast<INT>(rc.bottom - rc.top));
    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        return;
    }
    GraphicsPath path;
    AddRoundRect(path, static_cast<REAL>(rc.left) + 0.5f,
                 static_cast<REAL>(rc.top) + 0.5f,
                 static_cast<REAL>(rc.right - rc.left - 1),
                 static_cast<REAL>(rc.bottom - rc.top - 1),
                 static_cast<REAL>(Px(6)));
    if (selected) {
        SolidBrush fill(GdiColor(g.theme.accent));
        graphics.FillPath(&fill, &path);
    } else {
        SolidBrush fill(GdiColor(g.theme.card));
        graphics.FillPath(&fill, &path);
        Pen border(GdiColor(g.theme.border), 1.0f);
        graphics.DrawPath(&border, &path);
    }
    if (focus) {
        Pen ring(GdiColor(selected ? g.theme.onAccent : g.theme.accent), 1.5f);
        graphics.DrawPath(&ring, &path);
    }
    HGDIOBJ old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, selected ? g.theme.onAccent : g.theme.text);
    RECT tr = rc;
    DrawTextW(dc, text, -1, &tr,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old);
}

void DrawStepButton(HDC dc, const RECT& rc, const wchar_t* glyph, bool focus) {
    Graphics graphics(dc);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
    SolidBrush card(GdiColor(g.theme.card));
    graphics.FillRectangle(&card, static_cast<INT>(rc.left), static_cast<INT>(rc.top), static_cast<INT>(rc.right - rc.left), static_cast<INT>(rc.bottom - rc.top));
    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        return;
    }
    GraphicsPath path;
    AddRoundRect(path, static_cast<REAL>(rc.left) + 0.5f,
                 static_cast<REAL>(rc.top) + 0.5f,
                 static_cast<REAL>(rc.right - rc.left - 1),
                 static_cast<REAL>(rc.bottom - rc.top - 1),
                 static_cast<REAL>(Px(5)));
    SolidBrush fill(GdiColor(g.theme.bg));
    graphics.FillPath(&fill, &path);
    Pen border(GdiColor(focus ? g.theme.accent : g.theme.border),
               focus ? 1.5f : 1.0f);
    graphics.DrawPath(&border, &path);
    HGDIOBJ old = SelectObject(dc, g.fontValue);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, g.theme.text);
    RECT tr = rc;
    DrawTextW(dc, glyph, -1, &tr,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old);
}

void DrawActionButton(HDC dc, const RECT& rc, const wchar_t* text, bool focus,
                      bool accent = false, bool disabled = false) {
    Graphics graphics(dc);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
    SolidBrush card(GdiColor(g.theme.card));
    graphics.FillRectangle(&card, static_cast<INT>(rc.left), static_cast<INT>(rc.top), static_cast<INT>(rc.right - rc.left), static_cast<INT>(rc.bottom - rc.top));
    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        return;
    }
    GraphicsPath path;
    AddRoundRect(path, static_cast<REAL>(rc.left) + 0.5f,
                 static_cast<REAL>(rc.top) + 0.5f,
                 static_cast<REAL>(rc.right - rc.left - 1),
                 static_cast<REAL>(rc.bottom - rc.top - 1),
                 static_cast<REAL>(Px(6)));
    COLORREF fillColor = accent ? g.theme.accent : g.theme.card;
    COLORREF textColor = accent ? g.theme.onAccent : g.theme.text;
    if (disabled) {
        fillColor = MixColor(fillColor, g.theme.card, 55);
        textColor = g.theme.muted;
    }
    {
        SolidBrush fill(GdiColor(fillColor));
        graphics.FillPath(&fill, &path);
    }
    if (!accent || disabled) {
        Pen border(GdiColor(g.theme.border), 1.0f);
        graphics.DrawPath(&border, &path);
    }
    if (focus) {
        Pen ring(GdiColor(accent ? g.theme.onAccent : g.theme.accent), 1.5f);
        graphics.DrawPath(&ring, &path);
    }
    HGDIOBJ old = SelectObject(dc, g.fontSegment);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, textColor);
    RECT tr = rc;
    DrawTextW(dc, text, -1, &tr,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old);
}

void DrawLabel(HDC dc, const std::wstring& text, const RECT& rect, HFONT font,
               COLORREF color, UINT flags) {
    HGDIOBJ old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    RECT r = rect;
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &r,
              flags | DT_SINGLELINE | DT_NOPREFIX | DT_VCENTER);
    SelectObject(dc, old);
}

// ---------------------------------------------------------------------------
// Disposition
// ---------------------------------------------------------------------------
struct LayoutRects {
    RECT cardMain{};
    RECT cardAutostart{};
    RECT cardTheme{};
    RECT cardLang{};
    RECT cardState{};
    RECT footer{};
    RECT aboutButton{};
    RECT resetButton{};
    RECT control[kIdMax]{};
};

void PlaceStepper(RECT& dec, RECT& inc, int rowTop, int rightEdge) {
    const int stepW = Px(26);
    const int stepH = Px(24);
    const int valueW = Px(48);
    const int cy = rowTop + (Px(30) - stepH) / 2;
    inc = {rightEdge - stepW, cy, rightEdge, cy + stepH};
    dec = {rightEdge - stepW - Px(4) - valueW - Px(4) - stepW, cy,
           rightEdge - stepW - Px(4) - valueW - Px(4), cy + stepH};
}

LayoutRects ComputeLayout(int width, int height) {
    LayoutRects l;
    const int margin = Px(10);
    const int gap = Px(5);
    const int cardW = width - 2 * margin;
    int y = margin;
    auto placeCard = [&](RECT& r, int h) {
        r = {margin, y, margin + cardW, y + h};
        y = r.bottom + gap;
    };
    placeCard(l.cardMain, Px(148));
    placeCard(l.cardAutostart, Px(72));
    placeCard(l.cardTheme, Px(62));
    placeCard(l.cardLang, Px(62));
    placeCard(l.cardState, Px(100));

    // Pied de fenêtre : « À propos » à gauche, « Réinitialiser » à droite,
    // version centrée.
    const int footerTop = height - margin - Px(22);
    l.footer = {margin, footerTop, margin + cardW, footerTop + Px(22)};
    l.aboutButton = {margin, footerTop, margin + Px(76), footerTop + Px(22)};
    l.control[kIdAbout] = l.aboutButton;
    const int resetW = Px(104);
    l.resetButton = {margin + cardW - resetW, footerTop, margin + cardW,
                     footerTop + Px(22)};
    l.control[kIdReset] = l.resetButton;

    const int switchW = Px(48);
    const int switchH = Px(32);
    auto placeSwitch = [&](const RECT& card, int id) {
        l.control[id] = {card.right - Px(10) - switchW, card.top + Px(20),
                         card.right - Px(10), card.top + Px(20) + switchH};
    };
    placeSwitch(l.cardMain, kIdEnabled);
    placeSwitch(l.cardAutostart, kIdAutostart);
    PlaceStepper(l.control[kIdIntDec], l.control[kIdIntInc],
                 l.cardMain.top + Px(72), l.cardMain.right - Px(10));
    PlaceStepper(l.control[kIdSizeDec], l.control[kIdSizeInc],
                 l.cardMain.top + Px(106), l.cardMain.right - Px(10));

    // Carte « Thème ».
    const int tSegW = Px(56);
    const int tSegH = Px(28);
    const int tGap = Px(4);
    const int tTotal = 3 * tSegW + 2 * tGap;
    const int tLeft = l.cardTheme.right - Px(10) - tTotal;
    const int tY = l.cardTheme.top + (Px(62) - tSegH) / 2;
    const int themeIds[3] = {kIdThemeAuto, kIdThemeLight, kIdThemeDark};
    for (int i = 0; i < 3; ++i) {
        const int x = tLeft + i * (tSegW + tGap);
        l.control[themeIds[i]] = {x, tY, x + tSegW, tY + tSegH};
    }

    // Carte « Langue ».
    const int lLeft = l.cardLang.right - Px(10) - tTotal;
    const int lY = l.cardLang.top + (Px(62) - tSegH) / 2;
    const int langIds[3] = {kIdLangAuto, kIdLangFr, kIdLangEn};
    for (int i = 0; i < 3; ++i) {
        const int x = lLeft + i * (tSegW + tGap);
        l.control[langIds[i]] = {x, lY, x + tSegW, lY + tSegH};
    }
    return l;
}

// ---------------------------------------------------------------------------
// Peinture
// ---------------------------------------------------------------------------
std::wstring CardSubtitle() {
    if (IsActive(g.rt)) {
        wchar_t text[192];
        _snwprintf_s(text, _TRUNCATE,
                     T(L"Actif : intensité %lu %%, taille et flou %lu %%.",
                       L"Active: intensity %lu %%, size and blur %lu %%."),
                     g.rt.sharedIntensity, g.rt.sharedSize);
        return text;
    }
    if (g.rt.mappingPresent && g.rt.ready == 2) {
        if (g.rt.message[0]) {
            return g.rt.message;
        }
        return T(L"Payload refusé (uDWM.dll non prise en charge, voir README).",
                 L"Payload refused (unsupported uDWM.dll, see README).");
    }
    if (g.cfg.enabled) {
        return T(L"Enregistré mais non appliqué : activez pour injecter dans "
                 L"dwm.exe.",
                 L"Saved but not applied: turn on to inject into dwm.exe.");
    }
    return T(L"Désactivé : ombres d'origine de Windows.",
             L"Off: original Windows shadows.");
}

void PaintWindow(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
    HGDIOBJ oldBitmap = SelectObject(mem, bitmap);

    const LayoutRects L = ComputeLayout(width, height);

    {
        Graphics graphics(mem);
        graphics.SetSmoothingMode(SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
        SolidBrush background(GdiColor(g.theme.bg));
        graphics.FillRectangle(&background, 0, 0, width, height);
        DrawCard(graphics, L.cardMain);
        DrawCard(graphics, L.cardAutostart);
        DrawCard(graphics, L.cardTheme);
        DrawCard(graphics, L.cardLang);
        DrawCard(graphics, L.cardState);
    }

    const UINT leftEllipsis =
        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS;
    const UINT centered =
        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;

    // ---- Carte Ombres des fenêtres ----
    {
        const int mainL = L.cardMain.left + Px(10);
        const int titleRight = L.control[kIdEnabled].left - Px(8);
        RECT r = {mainL, L.cardMain.top + Px(10), titleRight,
                  L.cardMain.top + Px(34)};
        DrawLabel(mem, T(L"Ombres des fenêtres", L"Window shadows"), r,
                  g.fontCardTitle, g.theme.text, leftEllipsis);
        r = {mainL, L.cardMain.top + Px(34), titleRight,
             L.cardMain.top + Px(56)};
        DrawLabel(mem, CardSubtitle(), r, g.fontSmall, g.theme.muted,
                  leftEllipsis);

        // Ligne intensité.
        int rowTop = L.cardMain.top + Px(72);
        const RECT& intDec = L.control[kIdIntDec];
        const RECT& intInc = L.control[kIdIntInc];
        r = {mainL, rowTop, intDec.left - Px(8), rowTop + Px(30)};
        DrawLabel(mem, T(L"Intensité", L"Intensity"), r, g.fontLabel,
                  g.theme.muted, leftEllipsis);
        wchar_t value[16];
        _snwprintf_s(value, _TRUNCATE, L"%d %%", g.cfg.intensity);
        RECT vr = {intDec.right + Px(4), rowTop, intInc.left - Px(4),
                   rowTop + Px(30)};
        DrawLabel(mem, value, vr, g.fontValue, g.theme.text, centered);

        // Ligne taille et flou.
        rowTop = L.cardMain.top + Px(106);
        const RECT& sizeDec = L.control[kIdSizeDec];
        const RECT& sizeInc = L.control[kIdSizeInc];
        r = {mainL, rowTop, sizeDec.left - Px(8), rowTop + Px(30)};
        DrawLabel(mem, T(L"Taille et flou", L"Size and blur"), r,
                  g.fontLabel, g.theme.muted, leftEllipsis);
        _snwprintf_s(value, _TRUNCATE, L"%d %%", g.cfg.size);
        vr = {sizeDec.right + Px(4), rowTop, sizeInc.left - Px(4),
              rowTop + Px(30)};
        DrawLabel(mem, value, vr, g.fontValue, g.theme.text, centered);
    }

    // ---- Carte Démarrer avec Windows ----
    {
        const int autoL = L.cardAutostart.left + Px(10);
        const int titleRight = L.control[kIdAutostart].left - Px(8);
        RECT r = {autoL, L.cardAutostart.top + Px(12), titleRight,
                  L.cardAutostart.top + Px(36)};
        DrawLabel(mem, T(L"Démarrer avec Windows", L"Start with Windows"),
                  r, g.fontCardTitle, g.theme.text, leftEllipsis);
        r = {autoL, L.cardAutostart.top + Px(36), titleRight,
             L.cardAutostart.top + Px(58)};
        DrawLabel(mem,
                  T(L"Réapplique le réglage à l'ouverture de session.",
                    L"Reapplies the setting at sign-in."),
                  r, g.fontSmall, g.theme.muted, leftEllipsis);
    }

    // ---- Carte Thème ----
    {
        const int themeL = L.cardTheme.left + Px(10);
        const int titleRight = L.control[kIdThemeAuto].left - Px(8);
        RECT r = {themeL, L.cardTheme.top + Px(10), titleRight,
                  L.cardTheme.top + Px(34)};
        DrawLabel(mem, T(L"Thème", L"Theme"), r, g.fontCardTitle,
                  g.theme.text, leftEllipsis);
        const wchar_t* themeSubtitle =
            g.themeMode == 1
                ? T(L"Clair (choix manuel)", L"Light (manual choice)")
            : g.themeMode == 2
                ? T(L"Sombre (choix manuel)", L"Dark (manual choice)")
                : T(L"Suit le réglage Windows", L"Follows Windows setting");
        r = {themeL, L.cardTheme.top + Px(34), titleRight,
             L.cardTheme.top + Px(54)};
        DrawLabel(mem, themeSubtitle, r, g.fontSmall, g.theme.muted,
                  leftEllipsis);
    }

    // ---- Carte Langue ----
    {
        const int langL = L.cardLang.left + Px(10);
        const int titleRight = L.control[kIdLangAuto].left - Px(8);
        RECT r = {langL, L.cardLang.top + Px(10), titleRight,
                  L.cardLang.top + Px(34)};
        DrawLabel(mem, T(L"Langue", L"Language"), r, g.fontCardTitle,
                  g.theme.text, leftEllipsis);
        const wchar_t* langSubtitle =
            g_langMode == 1
                ? T(L"Français (choix manuel)",
                    L"French (manual choice)")
            : g_langMode == 2
                ? T(L"Anglais (choix manuel)",
                    L"English (manual choice)")
                : T(L"Suit la langue de Windows",
                    L"Follows Windows language");
        r = {langL, L.cardLang.top + Px(34), titleRight,
             L.cardLang.top + Px(54)};
        DrawLabel(mem, langSubtitle, r, g.fontSmall, g.theme.muted,
                  leftEllipsis);
    }

    // ---- Carte État : grille de 3 colonnes x 2 lignes ----
    {
        const int sx = L.cardState.left + Px(12);
        const int rightEdge = L.cardState.right - Px(12);
        const int colWidth = (rightEdge - sx) / 3;
        const int rowHeight = Px(38);
        const int sy = L.cardState.top + Px(12);

        wchar_t intensityText[16];
        wchar_t sizeText[16];
        _snwprintf_s(intensityText, _TRUNCATE, L"%d %%", g.cfg.intensity);
        _snwprintf_s(sizeText, _TRUNCATE, L"%d %%", g.cfg.size);

        const bool active = IsActive(g.rt);
        const bool applied = IsApplied(g.rt);

        wchar_t payloadText[32];
        COLORREF payloadColor = g.theme.text;
        if (!g.rt.mappingPresent) {
            wcscpy_s(payloadText, T(L"Absent", L"Absent"));
            payloadColor = g.theme.muted;
        } else if (g.rt.ready == 0) {
            wcscpy_s(payloadText, T(L"Démarrage", L"Starting"));
            payloadColor = g.theme.muted;
        } else if (g.rt.ready == 2) {
            wcscpy_s(payloadText, T(L"Refusé", L"Refused"));
            payloadColor = g.theme.muted;
        } else if (g.payloadStale) {
            wcscpy_s(payloadText, T(L"À recharger", L"Reload needed"));
            payloadColor = g.theme.muted;
        } else {
            wcscpy_s(payloadText,
                     T(L"Hooks installés", L"Hooks installed"));
        }

        struct Item {
            const wchar_t* label;
            std::wstring value;
            COLORREF color;
        };
        const Item items[6] = {
            {T(L"Réglage", L"Setting"),
             active ? T(L"Actif", L"Active") : T(L"Inactif", L"Inactive"),
             g.theme.text},
            {T(L"Intensité", L"Intensity"), intensityText, g.theme.text},
            {T(L"Taille et flou", L"Size and blur"), sizeText, g.theme.text},
            {T(L"Payload dwm", L"dwm payload"), payloadText, payloadColor},
            {T(L"Appliqué", L"Applied"),
             applied ? T(L"Oui", L"Yes") : T(L"Non", L"No"),
             applied ? g.theme.text : g.theme.muted},
            {L"uDWM",
             g.rt.mappingPresent && g.rt.ready == 1 ? wst::kUdwmVersion
                                                    : L"—",
             g.rt.mappingPresent && g.rt.ready == 1 ? g.theme.green
                                                    : g.theme.muted},
        };
        for (int i = 0; i < 6; ++i) {
            const int column = i % 3;
            const int row = i / 3;
            const int x = sx + column * colWidth;
            const int y = sy + row * rowHeight;
            RECT r = {x, y, x + colWidth - Px(10), y + Px(17)};
            DrawLabel(mem, items[i].label, r, g.fontLabel, g.theme.muted,
                      leftEllipsis);
            r = {x, y + Px(17), x + colWidth - Px(10), y + Px(36)};
            DrawLabel(mem, items[i].value, r, g.fontValue, items[i].color,
                      leftEllipsis);
        }
    }

    // Numéro de version centré en pied de fenêtre.
    {
        RECT versionRect = L.footer;
        DrawLabel(mem, L"v" WST_VERSION_WSTRING, versionRect, g.fontSmall,
                  g.theme.muted, centered);
    }

    BitBlt(dc, 0, 0, width, height, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

// ---------------------------------------------------------------------------
// Rafraîchissement
// ---------------------------------------------------------------------------
UiState MakeUiState() {
    UiState s;
    s.cfgEnabled = g.cfg.enabled ? 1 : 0;
    s.intensity = g.cfg.intensity;
    s.size = g.cfg.size;
    s.present = g.rt.mappingPresent ? 1 : 0;
    s.ready = static_cast<int>(g.rt.ready);
    s.appliedSeq = static_cast<int>(g.rt.appliedSeq);
    s.requestSeq = static_cast<int>(g.rt.requestSeq);
    s.sharedEnabled = static_cast<int>(g.rt.sharedEnabled);
    s.sharedIntensity = static_cast<int>(g.rt.sharedIntensity);
    s.sharedSize = static_cast<int>(g.rt.sharedSize);
    s.themeMode = g.themeMode;
    s.dark = g.theme.dark ? 1 : 0;
    s.accent = static_cast<int>(g.theme.accentBase & 0xFFFFFF);
    s.autostart = g.autostart ? 1 : 0;
    s.stale = g.payloadStale ? 1 : 0;
    s.langMode = g_langMode;
    s.english = g_english ? 1 : 0;
    s.message = g.rt.message;
    return s;
}

void InvalidateAllControls() {
    if (!g.window) {
        return;
    }
    InvalidateRect(g.window, nullptr, FALSE);
    for (int id = 0; id < kIdMax; ++id) {
        if (g.controls[id]) {
            InvalidateRect(g.controls[id], nullptr, TRUE);
        }
    }
}

void Refresh() {
    if (!g.window) {
        return;
    }
    const UiState state = MakeUiState();
    if (g.hasLastState && state == g.lastState) {
        return;
    }
    g.hasLastState = true;
    g.lastState = state;

    auto setControlName = [](int id, const std::wstring& name) {
        HWND ctl = g.controls[id];
        if (!ctl) {
            return;
        }
        wchar_t old[200];
        if (GetWindowTextW(ctl, old, 200) == 0 || name != old) {
            SetWindowTextW(ctl, name.c_str());
        }
    };
    auto setSwitchName = [&](int id, const wchar_t* label, bool on) {
        std::wstring name = label;
        name += on ? T(L" (activé)", L" (on)")
                   : T(L" (désactivé)", L" (off)");
        setControlName(id, name);
    };
    setSwitchName(kIdEnabled,
                  T(L"Activer le réglage des ombres",
                    L"Enable shadow tuning"),
                  IsActive(g.rt));
    setSwitchName(kIdAutostart, T(L"Démarrer avec Windows",
                                  L"Start with Windows"),
                  g.autostart);
    setControlName(kIdIntDec, T(L"Diminuer l'intensité",
                                L"Decrease intensity"));
    setControlName(kIdIntInc, T(L"Augmenter l'intensité",
                                L"Increase intensity"));
    setControlName(kIdSizeDec, T(L"Diminuer la taille et le flou",
                                 L"Decrease size and blur"));
    setControlName(kIdSizeInc, T(L"Augmenter la taille et le flou",
                                 L"Increase size and blur"));
    setControlName(kIdThemeAuto, T(L"Thème auto", L"Theme auto"));
    setControlName(kIdThemeLight, T(L"Thème clair", L"Theme light"));
    setControlName(kIdThemeDark, T(L"Thème sombre", L"Theme dark"));
    setControlName(kIdLangAuto, T(L"Langue auto", L"Language auto"));
    setControlName(kIdLangFr, T(L"Langue française", L"French language"));
    setControlName(kIdLangEn, T(L"Langue anglaise", L"English language"));
    setControlName(kIdAbout, T(L"À propos", L"About"));
    setControlName(kIdReset,
                   T(L"Réinitialiser l'intensité et la taille par défaut",
                     L"Reset intensity and size to defaults"));
    SetWindowTextW(g.window,
                   T(L"WindowShadowTuner — ombres des fenêtres",
                     L"WindowShadowTuner — window shadows"));
    InvalidateAllControls();
}

// Interroge l'état de la tâche planifiée (lecture du XML local, sans processus).
void RefreshAutostartState() {
    g.autostart = (QueryTaskState() == TaskState::Enabled);
}

// La copie chargée dans dwm.exe (fichier de %ProgramData%) diffère-t-elle de
// bin\WindowShadowTunerPayload.dll ? (lecture des deux fichiers, sans processus)
void RefreshPayloadStale() {
    g.payloadStale = g.rt.mappingPresent && g.rt.ready == 1 &&
                     PayloadBinaryDiffers();
}

void ReloadState() {
    g.cfg = LoadConfig();
    ReadRuntime(g.rt);
    ReloadLanguage();
    // Comparer les deux DLL payload coûte ~260 Ko de lecture : inutile de le
    // refaire à chaque tick d'une seconde, les fichiers ne changent qu'après
    // une compilation ou un reload.
    const ULONGLONG now = GetTickCount64();
    if (!g.payloadChecked || now - g.lastPayloadCheckMs >= 10000) {
        g.payloadChecked = true;
        g.lastPayloadCheckMs = now;
        RefreshPayloadStale();
    }
    Refresh();
}

void RefreshTheme() {
    if (!ComputeTheme() || !g.window) {
        return;
    }
    ApplyDarkTitleBar(g.window);
    g.hasLastState = false;
    Refresh();
}

// ---------------------------------------------------------------------------
// Polices et contrôles
// ---------------------------------------------------------------------------
HFONT MakeFont(int pixelHeight, int weight, const wchar_t* face) {
    return CreateFontW(-pixelHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

void CreateAppFonts() {
    g.fontCardTitle = MakeFont(Px(16), 600, L"Segoe UI");
    g.fontSmall = MakeFont(Px(13), 400, L"Segoe UI");
    g.fontLabel = MakeFont(Px(12), 400, L"Segoe UI");
    g.fontValue = MakeFont(Px(14), 600, L"Segoe UI");
    g.fontSegment = MakeFont(Px(13), 600, L"Segoe UI");
}

void DeleteAppFonts() {
    for (HFONT* font : {&g.fontCardTitle, &g.fontSmall, &g.fontLabel,
                        &g.fontValue, &g.fontSegment}) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
}

void RecreateAppFonts() {
    const HFONT oldFonts[] = {g.fontCardTitle, g.fontSmall, g.fontLabel,
                              g.fontValue, g.fontSegment};
    g.fontCardTitle = g.fontSmall = g.fontLabel = g.fontValue = g.fontSegment =
        nullptr;
    CreateAppFonts();
    for (HFONT font : oldFonts) {
        if (font) {
            DeleteObject(font);
        }
    }
    InvalidateAllControls();
}

LRESULT CALLBACK ButtonSubclassProc(HWND hwnd, UINT msg, WPARAM wParam,
                                    LPARAM lParam, UINT_PTR, DWORD_PTR) {
    if (msg == WM_ERASEBKGND) {
        return 1;  // pas de fond système avant le dessin owner-draw
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

HWND MakeButton(HINSTANCE inst, HWND parent, int id, const wchar_t* name) {
    HWND button = CreateWindowExW(
        0, L"BUTTON", name,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst, nullptr);
    if (button) {
        SetWindowSubclass(button, ButtonSubclassProc, 1, 0);
    }
    return button;
}

void CreateControls(HWND hwnd) {
    HINSTANCE inst = reinterpret_cast<HINSTANCE>(
        GetWindowLongPtrW(hwnd, GWLP_HINSTANCE));
    struct Def {
        int id;
        const wchar_t* name;
    };
    const Def defs[] = {
        {kIdEnabled, L"Activer le réglage des ombres"},
        {kIdAutostart, L"Démarrer avec Windows"},
        {kIdIntDec, L"Diminuer l'intensité"},
        {kIdIntInc, L"Augmenter l'intensité"},
        {kIdSizeDec, L"Diminuer la taille et le flou"},
        {kIdSizeInc, L"Augmenter la taille et le flou"},
        {kIdThemeAuto, L"Thème auto"},
        {kIdThemeLight, L"Thème clair"},
        {kIdThemeDark, L"Thème sombre"},
        {kIdLangAuto, L"Langue auto"},
        {kIdLangFr, L"Langue française"},
        {kIdLangEn, L"Langue anglaise"},
        {kIdAbout, L"À propos"},
        {kIdReset, L"Réinitialiser"},
    };
    for (const Def& def : defs) {
        g.controls[def.id] = MakeButton(inst, hwnd, def.id, def.name);
    }
}

void Layout(int width, int height) {
    if (!g.window) {
        return;
    }
    const LayoutRects L = ComputeLayout(width, height);
    int count = 0;
    for (int id = 0; id < kIdMax; ++id) {
        if (g.controls[id]) {
            ++count;
        }
    }
    HDWP hdwp = BeginDeferWindowPos(count);
    for (int id = 0; id < kIdMax; ++id) {
        HWND ctl = g.controls[id];
        if (!ctl) {
            continue;
        }
        const RECT& r = L.control[id];
        const int w = r.right - r.left;
        const int h = r.bottom - r.top;
        if (w <= 0 || h <= 0) {
            continue;
        }
        if (hdwp) {
            hdwp = DeferWindowPos(hdwp, ctl, nullptr, r.left, r.top, w, h,
                                  SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
        } else {
            SetWindowPos(ctl, nullptr, r.left, r.top, w, h,
                         SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
        }
    }
    if (hdwp) {
        EndDeferWindowPos(hdwp);
    }
    // Un seul passage de peinture pour la fenêtre et tous ses contrôles.
    RedrawWindow(g.window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_NOERASE);
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------
void CommitConfigChange(const Config& cfg) {
    g.cfg = cfg;
    if (!SaveConfig(g.cfg)) {
        ShowError(T(L"Impossible d'enregistrer le réglage dans HKCU.",
                    L"Unable to save the setting in HKCU."));
        ReloadState();
        return;
    }
    ReadRuntime(g.rt);
    if (g.rt.mappingPresent && g.rt.ready == 1) {
        if (PublishToPayload(g.cfg, 1500) == PublishResult::Timeout) {
            ShowError(T(L"Le payload n'a pas confirmé le réglage (délai "
                        L"dépassé).",
                        L"The payload did not confirm the setting (timed "
                        L"out)."));
        }
    }
    ReloadState();
}

void AdjustValue(bool adjustIntensity, int delta) {
    Config cfg = LoadConfig();  // relit pour ne pas écraser un changement CLI
    if (adjustIntensity) {
        cfg.intensity = ClampInt(cfg.intensity + delta,
                                 static_cast<int>(wst::kIntensityMin),
                                 static_cast<int>(wst::kIntensityMax));
    } else {
        cfg.size = ClampInt(cfg.size + delta, static_cast<int>(wst::kSizeMin),
                            static_cast<int>(wst::kSizeMax));
    }
    CommitConfigChange(cfg);
}

// Remet intensité et taille/flou à 100 % (ombre d'origine) sans changer
// l'état activé/désactivé.
void ResetValues() {
    const Config cfg = ResetConfigValues(LoadConfig());
    CommitConfigChange(cfg);
}

void ToggleEnabled() {
    ReadRuntime(g.rt);
    if (IsActive(g.rt)) {
        // Désactivation : immédiate, sans élévation.
        g.cfg = LoadConfig();
        g.cfg.enabled = false;
        if (!SaveConfig(g.cfg)) {
            ShowError(T(L"Impossible d'enregistrer le réglage dans HKCU.",
                        L"Unable to save the setting in HKCU."));
            ReloadState();
            return;
        }
        if (g.rt.mappingPresent && g.rt.ready == 1) {
            PublishToPayload(g.cfg, 1500);
        }
        ReloadState();
        return;
    }

    // Attendre la fin d'une éventuelle initialisation en cours.
    if (g.rt.mappingPresent && g.rt.ready == 0) {
        for (int i = 0; i < 40 && g.rt.ready == 0; ++i) {
            Sleep(50);
            ReadRuntime(g.rt);
        }
    }
    if (g.rt.mappingPresent && g.rt.ready == 2) {
        ShowError(g.rt.message[0]
                      ? g.rt.message
                      : T(L"Le payload a refusé de s'installer (uDWM.dll non "
                          L"prise en charge).",
                          L"The payload refused to install (unsupported "
                          L"uDWM.dll)."));
        ReloadState();
        return;
    }

    g.cfg = LoadConfig();
    if (g.rt.mappingPresent && g.rt.ready == 1) {
        // Payload déjà chargé : application directe, sans élévation.
        g.cfg.enabled = true;
        if (!SaveConfig(g.cfg)) {
            ShowError(T(L"Impossible d'enregistrer le réglage dans HKCU.",
                        L"Unable to save the setting in HKCU."));
            ReloadState();
            return;
        }
        if (PublishToPayload(g.cfg, 2000) == PublishResult::Timeout) {
            ShowError(T(L"Le payload n'a pas confirmé le réglage (délai "
                        L"dépassé).",
                        L"The payload did not confirm the setting (timed "
                        L"out)."));
        }
        ReloadState();
        return;
    }

    // Payload absent (démarrage de Windows, redémarrage de DWM) : l'injection
    // exige l'élévation, on passe par le CLI « on » (invite UAC).
    g.cfg.enabled = true;
    if (!SaveConfig(g.cfg)) {
        ShowError(T(L"Impossible d'enregistrer le réglage dans HKCU.",
                    L"Unable to save the setting in HKCU."));
        ReloadState();
        return;
    }
    const std::wstring cli = ModuleDir() + L"WindowShadowTuner.exe";
    if (GetFileAttributesW(cli.c_str()) == INVALID_FILE_ATTRIBUTES) {
        g.cfg.enabled = false;
        SaveConfig(g.cfg);
        ReloadState();
        ShowError(T(L"WindowShadowTuner.exe est introuvable à côté de "
                    L"l'interface.",
                    L"WindowShadowTuner.exe was not found next to the UI."));
        return;
    }
    DWORD exitCode = 0;
    DWORD shellError = 0;
    bool timedOut = false;
    const bool launched =
        RunCliElevated(cli, L"on", &exitCode, &shellError, &timedOut);
    if (!launched) {
        g.cfg.enabled = false;
        SaveConfig(g.cfg);
        ReloadState();
        if (shellError != ERROR_CANCELLED) {
            ShowError(T(L"Impossible de lancer l'injection dans dwm.exe "
                        L"(élévation refusée ou indisponible).",
                        L"Unable to start injection into dwm.exe (elevation "
                        L"denied or unavailable)."));
        }
        return;
    }
    // Le payload vient d'être injecté : laisser la section apparaître.
    for (int i = 0; i < 20; ++i) {
        RuntimeState rt;
        ReadRuntime(rt);
        if (rt.mappingPresent && rt.ready != 0) {
            break;
        }
        Sleep(50);
    }
    ReloadState();
    if (timedOut) {
        ShowError(T(L"L'injection dans dwm.exe est toujours en cours ; "
                    L"l'état sera actualisé automatiquement.",
                    L"Injection into dwm.exe is still running; the state "
                    L"will refresh automatically."));
        return;
    }
    if (exitCode != 0) {
        // Le CLI a pu activer le payload puis échouer seulement à confirmer
        // (ou être interrompu) : se fier à l'état réel de la section.
        ReadRuntime(g.rt);
        if (g.rt.mappingPresent && g.rt.ready == 1 &&
            g.rt.sharedEnabled != 0) {
            g.cfg = LoadConfig();
            g.cfg.enabled = true;
            SaveConfig(g.cfg);
            PublishToPayload(g.cfg, 1500);
            ReloadState();
            return;
        }
        g.cfg = LoadConfig();
        g.cfg.enabled = false;
        SaveConfig(g.cfg);
        ReloadState();
        if (g.rt.mappingPresent && g.rt.ready == 2 && g.rt.message[0]) {
            ShowError(g.rt.message);
        } else {
            wchar_t text[300];
            _snwprintf_s(
                text, _TRUNCATE,
                T(L"L'injection dans dwm.exe a échoué (code %lu).\n"
                  L"Exécutez « WindowShadowTuner.exe on » dans un terminal "
                  L"administrateur pour plus de détails.",
                  L"Injection into dwm.exe failed (code %lu).\n"
                  L"Run \"WindowShadowTuner.exe on\" in an administrator "
                  L"terminal for details."),
                exitCode);
            ShowError(text);
        }
    }
}

// Active/retire la tâche planifiée d'ouverture de session. Le GUI n'étant pas
// élevé, la modification passe par le CLI « autostart on|off » lancé avec
// l'invite UAC.
void ToggleAutostart() {
    const bool want = !g.autostart;
    const std::wstring cli = ModuleDir() + L"WindowShadowTuner.exe";
    if (GetFileAttributesW(cli.c_str()) == INVALID_FILE_ATTRIBUTES) {
        ShowError(T(L"WindowShadowTuner.exe est introuvable à côté de "
                    L"l'interface.",
                    L"WindowShadowTuner.exe was not found next to the UI."));
        return;
    }
    DWORD exitCode = 0;
    DWORD shellError = 0;
    bool timedOut = false;
    const bool launched = RunCliElevated(
        cli, want ? L"autostart on" : L"autostart off", &exitCode,
        &shellError, &timedOut);
    RefreshAutostartState();
    if (!launched) {
        if (shellError != ERROR_CANCELLED) {
            ShowError(T(L"Impossible de modifier le démarrage avec Windows "
                        L"(élévation refusée ou indisponible).",
                        L"Unable to change Start with Windows (elevation "
                        L"denied or unavailable)."));
        }
    } else if (timedOut) {
        ShowError(T(L"La modification du démarrage avec Windows est toujours "
                    L"en cours ; l'état sera actualisé automatiquement.",
                    L"The Start with Windows change is still running; the "
                    L"state will refresh automatically."));
    } else if (exitCode != 0) {
        ShowError(want ? T(L"Impossible de créer la tâche planifiée "
                          L"d'ouverture de session.",
                          L"Unable to create the sign-in scheduled task.")
                       : T(L"Impossible de retirer la tâche planifiée "
                           L"d'ouverture de session.",
                           L"Unable to remove the sign-in scheduled task."));
    }
    g.hasLastState = false;
    Refresh();
}

void OnCommand(int id, int code) {
    if (code != BN_CLICKED) {
        return;
    }
    if (id == kIdEnabled) {
        ToggleEnabled();
    } else if (id == kIdAutostart) {
        ToggleAutostart();
    } else if (id == kIdAbout) {
        ShowAbout();
    } else if (id == kIdReset) {
        ResetValues();
    } else if (id == kIdIntDec) {
        AdjustValue(true, -kIntensityStep);
    } else if (id == kIdIntInc) {
        AdjustValue(true, kIntensityStep);
    } else if (id == kIdSizeDec) {
        AdjustValue(false, -kSizeStep);
    } else if (id == kIdSizeInc) {
        AdjustValue(false, kSizeStep);
    } else if (id >= kIdThemeAuto && id <= kIdThemeDark) {
        const int mode = id - kIdThemeAuto;
        if (mode != g.themeMode) {
            if (!WriteDword(L"GuiTheme", static_cast<DWORD>(mode))) {
                ShowError(T(L"Impossible d'enregistrer le thème dans HKCU.",
                            L"Unable to save the theme in HKCU."));
                return;
            }
            g.themeMode = mode;
            RefreshTheme();
            ReloadState();
        }
    } else if (id >= kIdLangAuto && id <= kIdLangEn) {
        const int mode = id - kIdLangAuto;
        if (mode != g_langMode) {
            if (!WriteDword(L"Language", static_cast<DWORD>(mode))) {
                ShowError(T(L"Impossible d'enregistrer la langue dans HKCU.",
                            L"Unable to save the language in HKCU."));
                return;
            }
            g_langMode = mode;
            g_english = ResolveEnglish(mode);
            g.hasLastState = false;
            Refresh();
        }
    }
    Refresh();
}

void OnTimer() {
    const ULONGLONG now = GetTickCount64();
    if (now >= g.lastThemeCheckMs + kThemeCheckMs) {
        g.lastThemeCheckMs = now;
        RefreshTheme();
        RefreshAutostartState();
    }
    ReloadState();
}

// ---------------------------------------------------------------------------
// Panneau « À propos »
// ---------------------------------------------------------------------------
int DrawAboutWrapped(HDC dc, const std::wstring& text, int x, int y, int width,
                     HFONT font, COLORREF color) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    RECT r = {x, y, x + width, y};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &r,
              DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    const int h = r.bottom - r.top;
    r = {x, y, x + width, y + h};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &r,
              DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, oldFont);
    return h;
}

void DrawAboutLink(HDC dc, const std::wstring& url, int x, int y,
                   RECT& hit) {
    HGDIOBJ oldFont = SelectObject(dc, g.fontSmall);
    RECT measure = {0, 0, 0, 0};
    DrawTextW(dc, url.c_str(), static_cast<int>(url.size()), &measure,
              DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, oldFont);
    const int linkW = measure.right - measure.left;
    hit = {x, y - Px(2), x + linkW, y + Px(20)};
    RECT r = {x, y, x + linkW, y + Px(20)};
    DrawLabel(dc, url, r, g.fontSmall, g.theme.accent,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    HPEN pen = CreatePen(PS_SOLID, 1, g.theme.accent);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    MoveToEx(dc, x, y + Px(16), nullptr);
    LineTo(dc, x + linkW, y + Px(16));
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void DrawAboutFocusRing(HDC dc, const RECT& rc) {
    Graphics graphics(dc);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
    GraphicsPath path;
    AddRoundRect(path, static_cast<REAL>(rc.left) + 0.5f,
                 static_cast<REAL>(rc.top) + 0.5f,
                 static_cast<REAL>(rc.right - rc.left - 1),
                 static_cast<REAL>(rc.bottom - rc.top - 1),
                 static_cast<REAL>(Px(4)));
    Pen ring(GdiColor(g.theme.accent), 1.5f);
    graphics.DrawPath(&ring, &path);
}

void PaintAbout(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT client;
    GetClientRect(hwnd, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
    HGDIOBJ oldBitmap = SelectObject(mem, bitmap);
    {
        Graphics graphics(mem);
        graphics.SetSmoothingMode(SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
        SolidBrush background(GdiColor(g.theme.bg));
        graphics.FillRectangle(&background, 0, 0, width, height);
        DrawCard(graphics, client);
    }
    const int pad = Px(18);
    const int textLeft = pad;
    const int textWidth = width - 2 * pad;
    int y = pad;
    g_aboutLink = {};
    g_aboutRelease = {};

    HFONT titleFont = MakeFont(Px(22), 700, L"Segoe UI");
    RECT r = {textLeft, y, width - pad, y + Px(32)};
    DrawLabel(mem, L"WindowShadowTuner", r, titleFont, g.theme.text,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    DeleteObject(titleFont);
    y += Px(32);

    r = {textLeft, y, width - pad, y + Px(20)};
    DrawLabel(mem, std::wstring(L"Version ") + WST_VERSION_WSTRING, r,
              g.fontSmall, g.theme.muted,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    y += Px(26);

    y += DrawAboutWrapped(
             mem,
             T(L"Règle la taille/le flou et l'intensité des ombres natives "
               L"des fenêtres de Windows 11.",
               L"Tunes the size/blur and intensity of native Windows 11 "
               L"window shadows."),
             textLeft, y, textWidth, g.fontSmall, g.theme.text) +
         Px(12);

    r = {textLeft, y, width - pad, y + Px(20)};
    DrawLabel(mem, T(L"Licence : GPL-3.0-or-later", L"License: GPL-3.0-or-later"),
              r, g.fontSmall, g.theme.text,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    y += Px(20);
    r = {textLeft, y, width - pad, y + Px(20)};
    DrawLabel(mem, L"Copyright (C) 2026 Jean-Cyril Poiraud <jclgms@gmail.com>",
              r, g.fontSmall, g.theme.text,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    y += Px(24);

    DrawAboutLink(mem, kWstRepoUrl, textLeft, y, g_aboutLink);
    if (g_aboutFocus == kAboutFocusRepo) {
        DrawAboutFocusRing(mem, g_aboutLink);
    }
    y += Px(28);

    y += DrawAboutWrapped(
        mem,
        T(L"Remerciements : HaVeN80 (mod Windhawk « Windows Shadows Tuner », "
          L"GPL-3.0), MinHook de Tsuda Kageyu (BSD 2-Clause), Pillow.",
          L"Acknowledgements: HaVeN80 (Windhawk mod \"Windows Shadows Tuner\", "
          L"GPL-3.0), MinHook by Tsuda Kageyu (BSD 2-Clause), Pillow."),
        textLeft, y, textWidth, g.fontLabel, g.theme.muted);

    if (!g_aboutUpdateStatus.empty()) {
        y += Px(14);
        y += DrawAboutWrapped(mem, g_aboutUpdateStatus, textLeft, y, textWidth,
                              g.fontSmall, g.theme.text);
        if (!g_aboutReleaseUrl.empty()) {
            y += Px(8);
            DrawAboutLink(mem, g_aboutReleaseUrl, textLeft, y, g_aboutRelease);
            if (g_aboutFocus == kAboutFocusRelease) {
                DrawAboutFocusRing(mem, g_aboutRelease);
            }
            y += Px(20);
        }
    }

    const int closeW = Px(92);
    const int closeH = Px(30);
    g_aboutUpdate = {pad, height - pad - closeH, pad + Px(210),
                     height - pad};
    DrawActionButton(mem, g_aboutUpdate,
                     T(L"Vérifier les mises à jour", L"Check for updates"),
                     g_aboutFocus == kAboutFocusUpdate, false,
                     g_aboutUpdateBusy);
    g_aboutClose = {width - pad - closeW, height - pad - closeH, width - pad,
                    height - pad};
    DrawActionButton(mem, g_aboutClose, T(L"Fermer", L"Close"),
                     g_aboutFocus == kAboutFocusClose, true, false);

    BitBlt(dc, 0, 0, width, height, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

bool AboutFocusable(int control) {
    if (control == kAboutFocusRelease) {
        return !g_aboutReleaseUrl.empty();
    }
    if (control == kAboutFocusUpdate) {
        return !g_aboutUpdateBusy;
    }
    return true;
}

void SetAboutFocus(HWND hwnd, int control) {
    g_aboutFocus = control;
    InvalidateRect(hwnd, nullptr, FALSE);
}

void MoveAboutFocus(HWND hwnd, int direction) {
    const int order[] = {kAboutFocusRepo, kAboutFocusRelease, kAboutFocusUpdate,
                         kAboutFocusClose};
    const int count = static_cast<int>(sizeof(order) / sizeof(order[0]));
    int index = 0;
    for (int i = 0; i < count; ++i) {
        if (order[i] == g_aboutFocus) {
            index = i;
            break;
        }
    }
    for (int i = 0; i < count; ++i) {
        index = (index + direction + count) % count;
        if (AboutFocusable(order[index])) {
            SetAboutFocus(hwnd, order[index]);
            return;
        }
    }
}

void StartAboutUpdateCheck(HWND hwnd) {
    if (g_aboutUpdateBusy) {
        return;
    }
    g_aboutUpdateBusy = true;
    if (g_aboutFocus == kAboutFocusUpdate ||
        g_aboutFocus == kAboutFocusRelease) {
        g_aboutFocus = kAboutFocusClose;
    }
    g_aboutUpdateStatus =
        T(L"Vérification en cours…", L"Checking for updates…");
    g_aboutReleaseUrl.clear();
    InvalidateRect(hwnd, nullptr, FALSE);
    HANDLE thread = CreateThread(nullptr, 0, UpdateCheckThread, hwnd, 0,
                                 nullptr);
    if (thread) {
        CloseHandle(thread);
    } else {
        g_aboutUpdateBusy = false;
        g_aboutUpdateStatus =
            T(L"Impossible de lancer la vérification.",
              L"Unable to start the update check.");
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void ActivateAboutControl(HWND hwnd, int control) {
    switch (control) {
    case kAboutFocusClose:
        DestroyWindow(hwnd);
        break;
    case kAboutFocusRepo:
        ShellExecuteW(nullptr, L"open", kWstRepoUrl, nullptr, nullptr,
                      SW_SHOWNORMAL);
        break;
    case kAboutFocusRelease:
        if (!g_aboutReleaseUrl.empty()) {
            ShellExecuteW(nullptr, L"open", g_aboutReleaseUrl.c_str(), nullptr,
                          nullptr, SW_SHOWNORMAL);
        }
        break;
    case kAboutFocusUpdate:
        StartAboutUpdateCheck(hwnd);
        break;
    default:
        break;
    }
}

LRESULT CALLBACK AboutWndProc(HWND hwnd, UINT msg, WPARAM wParam,
                              LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        PaintAbout(hwnd);
        return 0;
    case WM_LBUTTONDOWN: {
        POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (PtInRect(&g_aboutClose, pt)) {
            DestroyWindow(hwnd);
        } else if (PtInRect(&g_aboutLink, pt)) {
            g_aboutFocus = kAboutFocusRepo;
            InvalidateRect(hwnd, nullptr, FALSE);
            ActivateAboutControl(hwnd, kAboutFocusRepo);
        } else if (!g_aboutReleaseUrl.empty() &&
                   PtInRect(&g_aboutRelease, pt)) {
            g_aboutFocus = kAboutFocusRelease;
            InvalidateRect(hwnd, nullptr, FALSE);
            ActivateAboutControl(hwnd, kAboutFocusRelease);
        } else if (!g_aboutUpdateBusy && PtInRect(&g_aboutUpdate, pt)) {
            g_aboutFocus = kAboutFocusUpdate;
            ActivateAboutControl(hwnd, kAboutFocusUpdate);
        }
        return 0;
    }
    case kMsgUpdateDone: {
        auto* result = reinterpret_cast<UpdateResult*>(lParam);
        if (result) {
            if (!result->ok) {
                g_aboutUpdateStatus =
                    std::wstring(T(L"Impossible de vérifier les mises à jour : ",
                                   L"Cannot check for updates: ")) +
                    result->error;
                g_aboutReleaseUrl.clear();
            } else if (IsNewerVersion(result->latest,
                                      WST_VERSION_WSTRING)) {
                g_aboutUpdateStatus =
                    std::wstring(T(L"Nouvelle version disponible : ",
                                   L"Update available: ")) +
                    result->latest + T(L" (actuelle : ", L" (current: ") +
                    WST_VERSION_WSTRING + L")";
                g_aboutReleaseUrl =
                    std::wstring(kWstRepoUrl) + L"/releases/tag/v" +
                    result->latest;
            } else {
                g_aboutUpdateStatus =
                    std::wstring(T(L"Vous utilisez déjà la dernière version (",
                                   L"You are already using the latest version (")) +
                    WST_VERSION_WSTRING + L").";
                g_aboutReleaseUrl.clear();
            }
            delete result;
        }
        g_aboutUpdateBusy = false;
        if (g_aboutFocus == kAboutFocusRelease &&
            g_aboutReleaseUrl.empty()) {
            g_aboutFocus = kAboutFocusClose;
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            if (PtInRect(&g_aboutClose, pt) || PtInRect(&g_aboutLink, pt) ||
                (!g_aboutReleaseUrl.empty() && PtInRect(&g_aboutRelease, pt)) ||
                (!g_aboutUpdateBusy && PtInRect(&g_aboutUpdate, pt))) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
        }
        break;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            DestroyWindow(hwnd);
            return 0;
        }
        if (wParam == VK_TAB) {
            MoveAboutFocus(hwnd,
                           (GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1);
            return 0;
        }
        if (wParam == VK_RETURN || wParam == VK_SPACE) {
            ActivateAboutControl(hwnd, g_aboutFocus);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_aboutWindow = nullptr;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowAbout() {
    if (g_aboutWindow) {
        SetForegroundWindow(g_aboutWindow);
        return;
    }
    HINSTANCE inst = reinterpret_cast<HINSTANCE>(
        GetWindowLongPtrW(g.window, GWLP_HINSTANCE));
    RECT parent{};
    GetWindowRect(g.window, &parent);
    const int w = Px(480);
    const int h = Px(470);
    g_aboutUpdateStatus.clear();
    g_aboutReleaseUrl.clear();
    g_aboutLink = {};
    g_aboutRelease = {};
    g_aboutClose = {};
    g_aboutUpdate = {};
    g_aboutUpdateBusy = false;
    g_aboutFocus = kAboutFocusClose;
    int x = parent.left + ((parent.right - parent.left) - w) / 2;
    int y = parent.top + ((parent.bottom - parent.top) - h) / 2;
    RECT work{};
    if (MonitorWorkArea(MonitorFromWindow(g.window, MONITOR_DEFAULTTONEAREST),
                        work)) {
        if (x + w > work.right) {
            x = work.right - w;
        }
        if (y + h > work.bottom) {
            y = work.bottom - h;
        }
        if (x < work.left) {
            x = work.left;
        }
        if (y < work.top) {
            y = work.top;
        }
    }
    EnableWindow(g.window, FALSE);
    g_aboutWindow = CreateWindowExW(
        WS_EX_DLGMODALFRAME, kAboutClass,
        T(L"À propos de WindowShadowTuner", L"About WindowShadowTuner"),
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x, y, w, h, g.window,
        nullptr, inst, nullptr);
    if (!g_aboutWindow) {
        EnableWindow(g.window, TRUE);
        return;
    }
    DWORD corner = 2;  // DWMWCP_ROUND
    SetDwmAttribute(g_aboutWindow, 33, &corner, sizeof(corner));
    ApplyDarkTitleBar(g_aboutWindow);
    SetForegroundWindow(g_aboutWindow);
    SetFocus(g_aboutWindow);
    MSG msg{};
    while (g_aboutWindow && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_aboutWindow) {
        DestroyWindow(g_aboutWindow);
    }
    if (msg.message == WM_QUIT) {
        PostQuitMessage(static_cast<int>(msg.wParam));
    }
    EnableWindow(g.window, TRUE);
    SetForegroundWindow(g.window);
}

// ---------------------------------------------------------------------------
// Fenêtre
// ---------------------------------------------------------------------------
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g.window = hwnd;
        if (!g.themeReady) {
            ComputeTheme();
        }
        CreateAppFonts();
        CreateControls(hwnd);
        SetWindowTextW(hwnd, T(L"WindowShadowTuner — ombres des fenêtres",
                               L"WindowShadowTuner — window shadows"));
        SetTimer(hwnd, kTimerId, kTimerMs, nullptr);
        g.lastThemeCheckMs = GetTickCount64();
        RECT client;
        GetClientRect(hwnd, &client);
        Layout(client.right, client.bottom);
        ReloadState();
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        PaintWindow(hwnd);
        return 0;
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED) {
            Layout(LOWORD(lParam), HIWORD(lParam));
        }
        return 0;
    case WM_DPICHANGED: {
        const int newDpi = HIWORD(wParam);
        if (newDpi > 0 && newDpi != g.dpi) {
            g.dpi = newDpi;
            RecreateAppFonts();
        }
        const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left,
                     suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_DRAWITEM: {
        auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        const bool focus = (item->itemState & ODS_FOCUS) != 0;
        const int id = static_cast<int>(item->CtlID);
        if (id == kIdEnabled) {
            DrawSwitch(item->hDC, item->rcItem, IsActive(g.rt), focus);
            return TRUE;
        }
        if (id == kIdAutostart) {
            DrawSwitch(item->hDC, item->rcItem, g.autostart, focus);
            return TRUE;
        }
        if (id == kIdIntDec || id == kIdSizeDec) {
            DrawStepButton(item->hDC, item->rcItem, L"−", focus);
            return TRUE;
        }
        if (id == kIdIntInc || id == kIdSizeInc) {
            DrawStepButton(item->hDC, item->rcItem, L"+", focus);
            return TRUE;
        }
        if (id == kIdAbout) {
            DrawActionButton(item->hDC, item->rcItem,
                             T(L"À propos", L"About"), focus);
            return TRUE;
        }
        if (id == kIdReset) {
            DrawActionButton(item->hDC, item->rcItem,
                             T(L"Réinitialiser", L"Reset"), focus);
            return TRUE;
        }
        if (id >= kIdThemeAuto && id <= kIdThemeDark) {
            const int mode = id - kIdThemeAuto;
            const wchar_t* label = mode == 0   ? L"Auto"
                                   : mode == 1 ? T(L"Clair", L"Light")
                                               : T(L"Sombre", L"Dark");
            DrawSegment(item->hDC, item->rcItem, label, g.themeMode == mode,
                         focus, g.fontSegment);
            return TRUE;
        }
        if (id >= kIdLangAuto && id <= kIdLangEn) {
            const int mode = id - kIdLangAuto;
            const wchar_t* label = mode == 0   ? L"Auto"
                                   : mode == 1 ? L"FR"
                                               : L"EN";
            DrawSegment(item->hDC, item->rcItem, label, g_langMode == mode,
                         focus, g.fontSegment);
            return TRUE;
        }
        return FALSE;
    }
    case WM_COMMAND:
        OnCommand(LOWORD(wParam), HIWORD(wParam));
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wParam) != WA_INACTIVE) {
            RefreshAutostartState();
            ReloadState();
        }
        return 0;
    case kMsgShow:
        if (IsIconic(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        }
        ShowWindow(hwnd, SW_SHOWNORMAL);
        SetForegroundWindow(hwnd);
        return 0;
    case WM_SETTINGCHANGE:
        if (lParam && wcscmp(reinterpret_cast<LPCWSTR>(lParam),
                             L"ImmersiveColorSet") == 0) {
            RefreshTheme();
        }
        return 0;
    case WM_TIMER:
        if (wParam == kTimerId) {
            OnTimer();
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY: {
        KillTimer(hwnd, kTimerId);
        // Laisse les bascules SPI_SETDROPSHADOW en cours se terminer (≈300 ms
        // max) pour ne pas laisser les ombres système désactivées.
        for (int i = 0;
             i < 100 && InterlockedCompareExchange(&g_pendingRefreshes, 0, 0) > 0;
             ++i) {
            Sleep(10);
        }
        WINDOWPLACEMENT wp{};
        wp.length = sizeof(wp);
        if (GetWindowPlacement(hwnd, &wp)) {
            const RECT normal = wp.rcNormalPosition;
            WriteDword(L"GuiX", static_cast<DWORD>(normal.left));
            WriteDword(L"GuiY", static_cast<DWORD>(normal.top));
        }
        DeleteAppFonts();
        g.window = nullptr;
        PostQuitMessage(0);
        return 0;
    }
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    // Instance unique : une deuxième exécution rouvre la fenêtre existante.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(kWindowClass, nullptr);
        if (existing) {
            PostMessageW(existing, kMsgShow, 0, 0);
        }
        CloseHandle(mutex);
        return 0;
    }

    // Conscience DPI par moniteur (v2) : l'interface s'adapte à chaque écran.
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
        SetProcessDPIAware();
    }

    // Position mémorisée en pixels physiques.
    DWORD rawX = 0, rawY = 0, type = 0;
    DWORD cb = sizeof(DWORD);
    bool hasPos = RegGetValueW(HKEY_CURRENT_USER, kRegSubKey, L"GuiX",
                               RRF_RT_REG_DWORD, &type, &rawX, &cb) ==
                  ERROR_SUCCESS;
    cb = sizeof(DWORD);
    if (hasPos) {
        hasPos = RegGetValueW(HKEY_CURRENT_USER, kRegSubKey, L"GuiY",
                              RRF_RT_REG_DWORD, &type, &rawY, &cb) ==
                 ERROR_SUCCESS;
    }
    HMONITOR targetMonitor = nullptr;
    if (hasPos) {
        const POINT pt = {static_cast<LONG>(rawX), static_cast<LONG>(rawY)};
        targetMonitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    } else {
        const POINT origin = {0, 0};
        targetMonitor = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    }
    g.dpi = MonitorDpi(targetMonitor);
    RECT work{};
    if (!MonitorWorkArea(targetMonitor, work)) {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    }

    ReloadLanguage();
    g.cfg = LoadConfig();
    ReadRuntime(g.rt);
    RefreshAutostartState();
    g.themeMode = ClampInt(static_cast<int>(ReadDword(L"GuiTheme", 0)), 0, 2);
    ComputeTheme();

    GdiplusStartupInput gdiplusInput;
    ULONG_PTR gdiplusToken = 0;
    if (GdiplusStartup(&gdiplusToken, &gdiplusInput, nullptr) != Ok) {
        CloseHandle(mutex);
        return 1;
    }
    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClass;
    wc.hIcon = reinterpret_cast<HICON>(
        LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, Px(32), Px(32),
                   LR_DEFAULTCOLOR));
    wc.hIconSm = reinterpret_cast<HICON>(
        LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, Px(16), Px(16),
                   LR_DEFAULTCOLOR));
    if (!RegisterClassExW(&wc)) {
        if (SUCCEEDED(comHr)) {
            CoUninitialize();
        }
        GdiplusShutdown(gdiplusToken);
        CloseHandle(mutex);
        return 1;
    }

    WNDCLASSEXW aboutWc{};
    aboutWc.cbSize = sizeof(aboutWc);
    aboutWc.lpfnWndProc = AboutWndProc;
    aboutWc.hInstance = instance;
    aboutWc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    aboutWc.lpszClassName = kAboutClass;
    aboutWc.hIcon = wc.hIcon;
    aboutWc.hIconSm = wc.hIconSm;
    RegisterClassExW(&aboutWc);

    const DWORD style =
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    const DWORD exStyle = 0;
    RECT wr = {0, 0, Px(kClientWidth), Px(kClientHeight)};
    static auto adjustForDpi = []() {
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        return user32 ? reinterpret_cast<BOOL(WINAPI*)(LPRECT, DWORD, BOOL,
                                                       DWORD, UINT)>(
                            GetProcAddress(user32, "AdjustWindowRectExForDpi"))
                      : nullptr;
    }();
    if (adjustForDpi) {
        adjustForDpi(&wr, style, FALSE, exStyle, static_cast<UINT>(g.dpi));
    } else {
        AdjustWindowRectEx(&wr, style, FALSE, exStyle);
    }
    const int outerW = wr.right - wr.left;
    const int outerH = wr.bottom - wr.top;

    int windowX = CW_USEDEFAULT;
    int windowY = CW_USEDEFAULT;
    if (hasPos) {
        int x = static_cast<LONG>(rawX);
        int y = static_cast<LONG>(rawY);
        int maxX = work.right - outerW;
        int maxY = work.bottom - outerH;
        if (maxX < work.left) {
            maxX = work.left;
        }
        if (maxY < work.top) {
            maxY = work.top;
        }
        if (x < work.left) {
            x = work.left;
        } else if (x > maxX) {
            x = maxX;
        }
        if (y < work.top) {
            y = work.top;
        } else if (y > maxY) {
            y = maxY;
        }
        windowX = x;
        windowY = y;
    }

    HWND hwnd = CreateWindowExW(
        exStyle, kWindowClass,
        T(L"WindowShadowTuner — ombres des fenêtres",
          L"WindowShadowTuner — window shadows"),
        style, windowX, windowY, outerW, outerH, nullptr, nullptr, instance,
        nullptr);
    if (!hwnd) {
        if (SUCCEEDED(comHr)) {
            CoUninitialize();
        }
        GdiplusShutdown(gdiplusToken);
        CloseHandle(mutex);
        return 1;
    }

    // Coins arrondis Windows 11 (attribut 33 = DWMWA_WINDOW_CORNER_PREFERENCE)
    // et barre de titre accordée au thème.
    DWORD corner = 2;  // DWMWCP_ROUND
    SetDwmAttribute(hwnd, 33, &corner, sizeof(corner));
    ApplyDarkTitleBar(hwnd);

    ShowWindow(hwnd, showCommand ? showCommand : SW_SHOWNORMAL);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }
    GdiplusShutdown(gdiplusToken);
    if (mutex) {
        CloseHandle(mutex);
    }
    return static_cast<int>(msg.wParam);
}
