#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3dcompiler.h>
#include <dcomp.h>
#include <wrl/client.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <shlobj.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <chrono>
#include <fstream>

#include "shader.h"

using Microsoft::WRL::ComPtr;

// ---------------------------------------------------------------------------
// Constants & IDs
// ---------------------------------------------------------------------------
static constexpr int      kOverlayW      = 320;
static constexpr int      kOverlayH      = 260;
static constexpr float    kHotspotX      = 76.0f;
static constexpr float    kHotspotY      = 76.0f;
static constexpr int      kBadgeW        = 112;
static constexpr int      kBadgeH        = 32;
static constexpr int      kTrailCount    = 5;
static constexpr UINT     kTrayMsg       = WM_APP + 1;
static constexpr UINT     kTrayIconId    = 1;
static constexpr UINT_PTR kModalTimerId  = 42;
static constexpr int      kAppIconRes    = 101;

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

// Tint presets: Clear Ice, Smoke, Rose Quartz, Emerald, Amber Gold
struct TintPreset { const wchar_t* name; float r, g, b; };
static constexpr TintPreset kTintPresets[5] = {
    { L"Ice",     1.00f, 1.00f, 1.00f },
    { L"Smoke",   0.56f, 0.60f, 0.68f },
    { L"Rose",    1.00f, 0.72f, 0.78f },
    { L"Emerald", 0.58f, 0.96f, 0.80f },
    { L"Gold",    1.00f, 0.84f, 0.52f },
};

enum MenuId : UINT
{
    IDM_OPEN_SETTINGS    = 1000,
    IDM_MAT_GLASS        = 1001,
    IDM_MAT_METAL        = 1002,
    IDM_MAT_INK          = 1003,
    IDM_MAT_CLAY         = 1004,
    IDM_TOGGLE_REFRACT   = 1010,
    IDM_TOGGLE_BREATHE   = 1011,
    IDM_TOGGLE_SEARCH    = 1012,
    IDM_TOGGLE_BADGE     = 1013,
    IDM_TOGGLE_CAPSBADGE = 1014,
    IDM_TOGGLE_FADEVID   = 1015,
    IDM_TOGGLE_RIPPLE    = 1016,
    IDM_TOGGLE_HIDESYS   = 1017,
    IDM_TOGGLE_STARTUP   = 1018,
    IDM_TOGGLE_MIC       = 1019,
    IDM_TOGGLE_TRAIL     = 1025,
    IDM_TOGGLE_TYPING    = 1026,
    IDM_TOGGLE_SHORTCUTS = 1027,
    IDM_TOGGLE_SPOTLIGHT = 1028,
    IDM_SIZE_50          = 1020,
    IDM_SIZE_75          = 1021,
    IDM_SIZE_100         = 1022,
    IDM_SIZE_125         = 1023,
    IDM_SIZE_150         = 1024,
    IDM_EXPORT_CURS      = 1030,
    IDM_EXIT             = 1099,
};

enum SettingsCtrlId : int
{
    IDC_NAV_APPEAR    = 2100,
    IDC_NAV_MOTION    = 2101,
    IDC_NAV_SYSTEM    = 2102,
    IDC_PREVIEW       = 2000,
    IDC_BTN_GLASS     = 2001,
    IDC_BTN_METAL     = 2002,
    IDC_BTN_INK       = 2003,
    IDC_BTN_CLAY      = 2004,
    IDC_BTN_TINT0     = 2005,
    IDC_BTN_TINT1     = 2006,
    IDC_BTN_TINT2     = 2007,
    IDC_BTN_TINT3     = 2008,
    IDC_BTN_TINT4     = 2009,
    IDC_SLD_SIZE      = 2010,
    IDC_LBL_SIZE      = 2011,
    IDC_SLD_REFRACT   = 2012,
    IDC_LBL_REFRACT   = 2013,
    IDC_SLD_BLUR      = 2014,
    IDC_LBL_BLUR      = 2015,
    IDC_CHK_REFRACT   = 2020,
    IDC_CHK_BREATHE   = 2021,
    IDC_CHK_RIPPLE    = 2022,
    IDC_CHK_SEARCH    = 2023,
    IDC_CHK_TRAIL     = 2024,
    IDC_CHK_TYPING    = 2025,
    IDC_CHK_MUTEBADGE = 2026,
    IDC_CHK_CAPSBADGE = 2027,
    IDC_CHK_SHORTCUTS = 2028,
    IDC_CHK_FADEVID   = 2029,
    IDC_CHK_SPOTLIGHT = 2033,
    IDC_CHK_SHAKE     = 2036,
    IDC_CHK_HIDESYS   = 2034,
    IDC_CHK_STARTUP   = 2035,
    IDC_BTN_EXPORT    = 2040,
    IDC_BTN_MUTE      = 2041,
    IDC_BTN_EXIT      = 2042,
    IDC_HDR_PAGE      = 2110,
    IDC_SUB_PAGE      = 2111,
    IDC_LBL_MAT       = 2112,
    IDC_LBL_TINT      = 2113,
};

enum HotkeyId : int
{
    HK_GLASS     = 1,
    HK_METAL     = 2,
    HK_INK       = 3,
    HK_CLAY      = 4,
    HK_SEARCH    = 5,
    HK_MUTE      = 6,
    HK_SETTINGS  = 7,
    HK_HIDESYS   = 8,
    HK_SPOTLIGHT = 9,
    HK_QUIT      = 10,
};

static const wchar_t* kStartupRegPath = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* kStartupRegName = L"GlassCursor";

// ---------------------------------------------------------------------------
// Shader constant buffer (must match shader.h exactly)
// ---------------------------------------------------------------------------
struct alignas(16) ShaderConstants
{
    float windowSize[2];
    float hotspotUV[2];
    float scale;
    float time;
    float tilt[2];
    int   material;
    int   refractionOn;
    float refractStrength;
    float frostedBlur;
    float bgOriginUV[2];
    float bgSizeUV[2];
    int   shape;
    int   prevShape;
    float shapeMorph;
    int   searchAnim;
    float opacity;
    float clickRipple;
    int   showBadge;
    int   trailOn;
    float badgeOriginUV[2];
    float badgeSizeUV[2];
    float tintColor[4];
    float trail[kTrailCount][4];
};

// ---------------------------------------------------------------------------
// Global App State
// ---------------------------------------------------------------------------
struct AppState
{
    HWND  hwnd          = nullptr;
    HWND  settingsHwnd  = nullptr;
    HWND  spotlightHwnd = nullptr;
    HHOOK kbHook        = nullptr;
    bool  running       = true;

    // Persisted user settings
    int   material        = 0;     // 0=Glass, 1=Metal, 2=Ink, 3=Clay
    int   tintPreset      = 0;     // 0..4
    bool  refractionOn    = true;
    float refractStrength = 0.018f;
    float frostedBlur     = 0.0f;
    bool  breatheOn       = true;
    bool  rippleOn        = true;
    bool  searchAnimOn    = true;  // Only shows when busy/loading
    bool  trailOn         = true;  // Subtle comet motion glow
    bool  autoHideTyping  = true;  // Fade out while typing
    bool  mutedBadgeOn    = true;
    bool  lockBadgesOn    = true;
    bool  shortcutToastOn = true;  // Copied / Pasted / Undone
    bool  fadeVideoOn     = true;
    bool  spotlightOn      = false;
    bool  shakeSpotlightOn = true;  // MacBook-style shake/spin to spotlight
    bool  hideSysCur       = true;
    float userScale        = 1.0f;
    int   activeTab        = 0;     // 0=Appearance, 1=Motion, 2=Badges & System

    // Shake/spin detector for auto-spotlight
    float  shakeScore       = 0.0f;
    float  lastDirX         = 0.0f;
    float  lastDirY         = 0.0f;
    double autoSpotUntil    = 0.0;
    bool   autoSpotActive   = false;
    float  shakeBoostScale  = 1.0f;

    bool sysCurHidden = false;

    // Motion, morph & click state
    POINT  lastCursor     = { 0, 0 };
    POINT  trailPts[kTrailCount]{};
    float  trailAlpha[kTrailCount]{};
    double lastTrailSample = 0.0;
    double lastMoveTime   = 0.0;
    double lastKeyTime    = -10.0;
    double lastTickTime   = 0.0;
    float  smoothVx       = 0.0f;
    float  smoothVy       = 0.0f;
    float  smoothTiltX    = 0.0f;
    float  smoothTiltY    = 0.0f;
    float  clickSquish    = 1.0f;
    float  rippleProgress = 0.0f;
    bool   prevBtnDown    = false;
    float  opacity        = 1.0f;
    int    currentShape   = 0;
    int    prevShape      = 0;
    float  shapeMorph     = 1.0f;

    // Cached system cursor handles
    HCURSOR hCurHand = nullptr, hCurIBeam = nullptr, hCurWait = nullptr, hCurAppStart = nullptr;
    HCURSOR hCurSizeWE = nullptr, hCurSizeNS = nullptr, hCurSizeNWSE = nullptr, hCurSizeNESW = nullptr;
    HCURSOR hCurCross = nullptr, hCurSizeAll = nullptr;

    // Toast badges (0=none, 1=Muted, 2=CAPS, 3=NUM, 4=Copied, 5=Pasted, 6=Undone)
    bool   isMicMuted     = false;
    bool   prevMicMuted   = false;
    bool   prevCapsOn     = false;
    bool   prevNumOn      = false;
    bool   badgesInited   = false;
    double lastMuteCheck  = -1.0;
    int    activeBadgeId  = 0;
    double badgeShowUntil = 0.0;
    volatile int pendingShortcutBadge = 0;

    // D3D11 / DXGI / DirectComposition
    ComPtr<ID3D11Device>              device;
    ComPtr<ID3D11DeviceContext>       ctx;
    ComPtr<IDXGISwapChain1>           swapChain;
    ComPtr<ID3D11RenderTargetView>    rtv;
    ComPtr<ID3D11VertexShader>        vs;
    ComPtr<ID3D11PixelShader>         ps;
    ComPtr<ID3D11Buffer>              cb;
    ComPtr<ID3D11SamplerState>        sampler;
    ComPtr<IDCompositionDevice>       dcompDevice;
    ComPtr<IDCompositionTarget>       dcompTarget;
    ComPtr<IDCompositionVisual>       dcompVisual;

    // Multi-monitor desktop duplication
    ComPtr<IDXGIOutputDuplication>    dupl;
    ComPtr<ID3D11Texture2D>           bgTex;
    ComPtr<ID3D11ShaderResourceView>  bgSrv;
    UINT   bgTexW = 0, bgTexH = 0;
    bool   hasBgFrame = false;
    int    desktopLeft = 0, desktopTop = 0, desktopW = 1920, desktopH = 1080;
    int    activeOutputIdx = -1;
    double lastDuplRetry = 0.0;

    // Badge textures
    ComPtr<ID3D11ShaderResourceView> badgeSrv[7]; // index 1..6

    ComPtr<IAudioEndpointVolume> micVolume;

    NOTIFYICONDATAW nid{};
    HBRUSH darkBrush    = nullptr;
    HBRUSH sidebarBrush = nullptr;
    HBRUSH cardBrush    = nullptr;
    HFONT  uiFont       = nullptr;
    HFONT  boldFont     = nullptr;
    HFONT  titleFont    = nullptr;
};

static AppState g_App;

// ---------------------------------------------------------------------------
// Monotonic clock
// ---------------------------------------------------------------------------
static double NowSeconds()
{
    static auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// ---------------------------------------------------------------------------
// Passive Keyboard Hook (auto-hide while typing + Ctrl+C/V/Z shortcut toasts)
// Never blocks or logs keystrokes.
// ---------------------------------------------------------------------------
static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wp, LPARAM lp)
{
    if (nCode == HC_ACTION && (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN))
    {
        auto* k = reinterpret_cast<KBDLLHOOKSTRUCT*>(lp);
        DWORD vk = k->vkCode;
        bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        bool alt  = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;

        if (ctrl && !alt)
        {
            if (vk == 'C') g_App.pendingShortcutBadge = 4;      // Copied
            else if (vk == 'V') g_App.pendingShortcutBadge = 5; // Pasted
            else if (vk == 'Z') g_App.pendingShortcutBadge = 6; // Undone
        }
        else if (vk != VK_SHIFT && vk != VK_LSHIFT && vk != VK_RSHIFT &&
                 vk != VK_CONTROL && vk != VK_LCONTROL && vk != VK_RCONTROL &&
                 vk != VK_MENU && vk != VK_LMENU && vk != VK_RMENU &&
                 vk != VK_LWIN && vk != VK_RWIN)
        {
            g_App.lastKeyTime = NowSeconds();
        }
    }
    return CallNextHookEx(g_App.kbHook, nCode, wp, lp);
}

// ---------------------------------------------------------------------------
// Settings Persistence
// ---------------------------------------------------------------------------
static std::wstring GetSettingsPath()
{
    wchar_t appData[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appData)))
    {
        std::wstring dir = std::wstring(appData) + L"\\GlassCursor";
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir + L"\\settings.ini";
    }
    return L"settings.ini";
}

static void SaveSettings()
{
    std::wstring path = GetSettingsPath();
    auto w = [&](const wchar_t* k, int v) {
        WritePrivateProfileStringW(L"Settings", k, std::to_wstring(v).c_str(), path.c_str());
    };
    w(L"Material",        g_App.material);
    w(L"TintPreset",      g_App.tintPreset);
    w(L"ScalePct",        static_cast<int>(std::lround(g_App.userScale * 100.0f)));
    w(L"RefractionOn",    g_App.refractionOn ? 1 : 0);
    w(L"RefractStrength", static_cast<int>(std::lround(g_App.refractStrength / 0.045f * 100.0f)));
    w(L"FrostedBlur",     static_cast<int>(std::lround(g_App.frostedBlur * 100.0f)));
    w(L"BreatheOn",       g_App.breatheOn ? 1 : 0);
    w(L"RippleOn",        g_App.rippleOn ? 1 : 0);
    w(L"SearchAnimOn",    g_App.searchAnimOn ? 1 : 0);
    w(L"TrailOn",         g_App.trailOn ? 1 : 0);
    w(L"AutoHideTyping",  g_App.autoHideTyping ? 1 : 0);
    w(L"MutedBadgeOn",    g_App.mutedBadgeOn ? 1 : 0);
    w(L"LockBadgesOn",    g_App.lockBadgesOn ? 1 : 0);
    w(L"ShortcutToastOn", g_App.shortcutToastOn ? 1 : 0);
    w(L"FadeVideoOn",     g_App.fadeVideoOn ? 1 : 0);
    w(L"ShakeSpotlight",  g_App.shakeSpotlightOn ? 1 : 0);
    w(L"HideSysCur",      g_App.hideSysCur ? 1 : 0);
}

static void LoadSettings()
{
    std::wstring path = GetSettingsPath();
    auto r = [&](const wchar_t* k, int defVal) {
        return static_cast<int>(GetPrivateProfileIntW(L"Settings", k, defVal, path.c_str()));
    };
    g_App.material        = std::clamp(r(L"Material", 0), 0, 3);
    g_App.tintPreset      = std::clamp(r(L"TintPreset", 0), 0, 4);
    g_App.userScale       = std::clamp(r(L"ScalePct", 100), 40, 200) / 100.0f;
    g_App.refractionOn    = r(L"RefractionOn", 1) != 0;
    g_App.refractStrength = std::clamp(r(L"RefractStrength", 40), 0, 100) / 100.0f * 0.045f;
    g_App.frostedBlur     = std::clamp(r(L"FrostedBlur", 0), 0, 100) / 100.0f;
    g_App.breatheOn       = r(L"BreatheOn", 1) != 0;
    g_App.rippleOn        = r(L"RippleOn", 1) != 0;
    g_App.searchAnimOn    = r(L"SearchAnimOn", 1) != 0;
    g_App.trailOn         = r(L"TrailOn", 1) != 0;
    g_App.autoHideTyping  = r(L"AutoHideTyping", 1) != 0;
    g_App.mutedBadgeOn    = r(L"MutedBadgeOn", 1) != 0;
    g_App.lockBadgesOn    = r(L"LockBadgesOn", 1) != 0;
    g_App.shortcutToastOn = r(L"ShortcutToastOn", 1) != 0;
    g_App.fadeVideoOn      = r(L"FadeVideoOn", 1) != 0;
    g_App.shakeSpotlightOn = r(L"ShakeSpotlight", 1) != 0;
    g_App.hideSysCur       = r(L"HideSysCur", 1) != 0;
}

// ---------------------------------------------------------------------------
// System cursor hide / restore + shape detection
// ---------------------------------------------------------------------------
static const DWORD kSystemCursorIds[] = {
    32512, 32513, 32514, 32515, 32516,
    32642, 32643, 32644, 32645, 32646,
    32648, 32649, 32650,
};

static void SnapshotSystemCursorHandles()
{
    g_App.hCurHand     = LoadCursorW(nullptr, IDC_HAND);
    g_App.hCurIBeam    = LoadCursorW(nullptr, IDC_IBEAM);
    g_App.hCurWait     = LoadCursorW(nullptr, IDC_WAIT);
    g_App.hCurAppStart = LoadCursorW(nullptr, IDC_APPSTARTING);
    g_App.hCurSizeWE   = LoadCursorW(nullptr, IDC_SIZEWE);
    g_App.hCurSizeNS   = LoadCursorW(nullptr, IDC_SIZENS);
    g_App.hCurSizeNWSE = LoadCursorW(nullptr, IDC_SIZENWSE);
    g_App.hCurSizeNESW = LoadCursorW(nullptr, IDC_SIZENESW);
    g_App.hCurCross    = LoadCursorW(nullptr, IDC_CROSS);
    g_App.hCurSizeAll  = LoadCursorW(nullptr, IDC_SIZEALL);
}

static void RestoreSystemCursors()
{
    if (g_App.sysCurHidden)
    {
        SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0);
        g_App.sysCurHidden = false;
        SnapshotSystemCursorHandles();
    }
}

static void HideSystemCursors()
{
    if (g_App.sysCurHidden) return;
    BYTE andMask = 0xFF, xorMask = 0x00;
    for (DWORD id : kSystemCursorIds)
    {
        HCURSOR blank = CreateCursor(GetModuleHandleW(nullptr), 0, 0, 1, 1, &andMask, &xorMask);
        if (blank) SetSystemCursor(blank, id);
    }
    g_App.sysCurHidden = true;
    SnapshotSystemCursorHandles();
}

static int DetectCursorShape()
{
    CURSORINFO ci{};
    ci.cbSize = sizeof(ci);
    if (!GetCursorInfo(&ci) || !ci.hCursor) return 0;
    if (ci.hCursor == g_App.hCurHand)     return 1;
    if (ci.hCursor == g_App.hCurIBeam)    return 2;
    if (ci.hCursor == g_App.hCurWait ||
        ci.hCursor == g_App.hCurAppStart) return 3;
    if (ci.hCursor == g_App.hCurSizeWE)   return 4;
    if (ci.hCursor == g_App.hCurSizeNS)   return 5;
    if (ci.hCursor == g_App.hCurSizeNWSE) return 6;
    if (ci.hCursor == g_App.hCurSizeNESW) return 7;
    if (ci.hCursor == g_App.hCurCross)    return 8;
    if (ci.hCursor == g_App.hCurSizeAll)  return 9;
    return 0;
}

static LONG WINAPI CrashFilter(EXCEPTION_POINTERS*) { RestoreSystemCursors(); return EXCEPTION_CONTINUE_SEARCH; }
static void OnAtExit() { RestoreSystemCursors(); }

// ---------------------------------------------------------------------------
// Startup Registry Toggle
// ---------------------------------------------------------------------------
static bool IsStartupEnabled()
{
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kStartupRegPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return false;
    wchar_t buf[MAX_PATH * 2]{};
    DWORD size = sizeof(buf), type = 0;
    bool exists = (RegQueryValueExW(hKey, kStartupRegName, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size) == ERROR_SUCCESS);
    RegCloseKey(hKey);
    return exists;
}

static void SetStartupEnabled(bool enable)
{
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kStartupRegPath, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) return;
    if (enable)
    {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::wstring value = L"\"" + std::wstring(exePath) + L"\"";
        RegSetValueExW(hKey, kStartupRegName, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(value.c_str()),
                       static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    }
    else
    {
        RegDeleteValueW(hKey, kStartupRegName);
    }
    RegCloseKey(hKey);
}

// ---------------------------------------------------------------------------
// Spotlight / Presentation Mode overlay window
// ---------------------------------------------------------------------------
static void UpdateSpotlight(POINT cursor)
{
    bool showSpot = g_App.spotlightOn || g_App.autoSpotActive;
    if (!showSpot)
    {
        if (g_App.spotlightHwnd)
            ShowWindow(g_App.spotlightHwnd, SW_HIDE);
        return;
    }

    if (!g_App.spotlightHwnd)
    {
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = hInst;
        wc.hbrBackground = CreateSolidBrush(RGB(0, 0, 0));
        wc.lpszClassName = L"GlassCursorSpotlightClass";
        RegisterClassExW(&wc);

        g_App.spotlightHwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            L"GlassCursorSpotlightClass", L"", WS_POPUP,
            0, 0, 100, 100, nullptr, nullptr, hInst, nullptr);
        SetLayeredWindowAttributes(g_App.spotlightHwnd, 0, 140, LWA_ALPHA);
    }

    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);

    SetWindowPos(g_App.spotlightHwnd, g_App.hwnd, vx, vy, vw, vh,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);

    // Cut a smooth circular spotlight hole centered at the cursor
    int cx = cursor.x - vx;
    int cy = cursor.y - vy;
    int rad = 115;
    HRGN outer = CreateRectRgn(0, 0, vw, vh);
    HRGN hole  = CreateEllipticRgn(cx - rad, cy - rad, cx + rad, cy + rad);
    CombineRgn(outer, outer, hole, RGN_DIFF);
    DeleteObject(hole);
    SetWindowRgn(g_App.spotlightHwnd, outer, TRUE);
}

// ---------------------------------------------------------------------------
// Detect Windows Start Menu / Search / Shell flyouts so cursor never vanishes
// ---------------------------------------------------------------------------
static bool IsShellFlyoutActive()
{
    HWND fg = GetForegroundWindow();
    if (!fg) return false;

    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (!pid) return false;

    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return false;

    wchar_t path[MAX_PATH]{};
    DWORD len = MAX_PATH;
    bool isShell = false;
    if (QueryFullProcessImageNameW(proc, 0, path, &len))
    {
        wchar_t* file = wcsrchr(path, L'\\');
        const wchar_t* name = file ? (file + 1) : path;
        if (_wcsicmp(name, L"StartMenuExperienceHost.exe") == 0 ||
            _wcsicmp(name, L"SearchHost.exe") == 0 ||
            _wcsicmp(name, L"SearchApp.exe") == 0 ||
            _wcsicmp(name, L"ShellExperienceHost.exe") == 0)
        {
            isShell = true;
        }
    }
    CloseHandle(proc);
    return isShell;
}

// ---------------------------------------------------------------------------
// Fullscreen detection
// ---------------------------------------------------------------------------
static bool IsForegroundFullscreen()
{
    HWND fg = GetForegroundWindow();
    if (!fg || fg == g_App.hwnd || fg == g_App.settingsHwnd ||
        fg == g_App.spotlightHwnd || fg == GetDesktopWindow() || fg == GetShellWindow())
        return false;
    RECT r{};
    if (!GetWindowRect(fg, &r)) return false;
    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return false;
    return (r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top &&
            r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom);
}

// ---------------------------------------------------------------------------
// Core Audio Microphone Mute + Toast Badges
// ---------------------------------------------------------------------------
static void InitMicEndpoint()
{
    g_App.micVolume.Reset();
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator)))) return;
    ComPtr<IMMDevice> micDevice;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(eCapture, eCommunications, &micDevice)))
        if (FAILED(enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &micDevice))) return;
    micDevice->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                        reinterpret_cast<void**>(g_App.micVolume.GetAddressOf()));
}

static void ToggleMicMute()
{
    if (!g_App.micVolume) InitMicEndpoint();
    if (g_App.micVolume)
    {
        BOOL muted = FALSE;
        if (SUCCEEDED(g_App.micVolume->GetMute(&muted)))
        {
            g_App.micVolume->SetMute(!muted, nullptr);
            g_App.isMicMuted = (!muted != FALSE);
        }
    }
}

static void PollBadges(double now)
{
    if (g_App.mutedBadgeOn && (now - g_App.lastMuteCheck >= 0.20))
    {
        g_App.lastMuteCheck = now;
        if (!g_App.micVolume) InitMicEndpoint();
        if (g_App.micVolume)
        {
            BOOL muted = FALSE;
            if (SUCCEEDED(g_App.micVolume->GetMute(&muted))) g_App.isMicMuted = (muted != FALSE);
            else g_App.micVolume.Reset();
        }
    }
    else if (!g_App.mutedBadgeOn)
    {
        g_App.isMicMuted = false;
    }

    bool capsOn = (GetKeyState(VK_CAPITAL) & 1) != 0;
    bool numOn  = (GetKeyState(VK_NUMLOCK) & 1) != 0;

    if (!g_App.badgesInited)
    {
        g_App.prevMicMuted = g_App.isMicMuted;
        g_App.prevCapsOn   = capsOn;
        g_App.prevNumOn    = numOn;
        g_App.badgesInited = true;
        g_App.activeBadgeId = 0;
        return;
    }

    // Shortcut toast (Ctrl+C / Ctrl+V / Ctrl+Z)
    int sc = g_App.pendingShortcutBadge;
    if (sc != 0)
    {
        g_App.pendingShortcutBadge = 0;
        if (g_App.shortcutToastOn)
        {
            g_App.activeBadgeId  = sc;
            g_App.badgeShowUntil = now + 1.3;
        }
    }

    if (g_App.mutedBadgeOn && g_App.isMicMuted != g_App.prevMicMuted)
    {
        g_App.prevMicMuted = g_App.isMicMuted;
        if (g_App.isMicMuted) { g_App.activeBadgeId = 1; g_App.badgeShowUntil = now + 2.2; }
        else if (g_App.activeBadgeId == 1) g_App.badgeShowUntil = now;
    }
    else g_App.prevMicMuted = g_App.isMicMuted;

    if (g_App.lockBadgesOn && capsOn != g_App.prevCapsOn)
    {
        g_App.prevCapsOn = capsOn;
        if (capsOn) { g_App.activeBadgeId = 2; g_App.badgeShowUntil = now + 1.8; }
        else if (g_App.activeBadgeId == 2) g_App.badgeShowUntil = now;
    }
    else g_App.prevCapsOn = capsOn;

    if (g_App.lockBadgesOn && numOn != g_App.prevNumOn)
    {
        g_App.prevNumOn = numOn;
        if (numOn) { g_App.activeBadgeId = 3; g_App.badgeShowUntil = now + 1.8; }
        else if (g_App.activeBadgeId == 3) g_App.badgeShowUntil = now;
    }
    else g_App.prevNumOn = numOn;

    if (g_App.activeBadgeId != 0 && now >= g_App.badgeShowUntil)
        g_App.activeBadgeId = 0;
}

static ComPtr<ID3D11ShaderResourceView> CreateBadgeTexture(const wchar_t* label,
                                                           float dotR, float dotG, float dotB)
{
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = kBadgeW; bmi.bmiHeader.biHeight = -kBadgeH;
    bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC memDC = CreateCompatibleDC(nullptr);
    HBITMAP hBmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hBmp || !bits) { if (hBmp) DeleteObject(hBmp); DeleteDC(memDC); return nullptr; }

    HGDIOBJ oldBmp = SelectObject(memDC, hBmp);
    std::memset(bits, 0, kBadgeW * kBadgeH * 4);
    SetBkMode(memDC, TRANSPARENT);
    SetTextColor(memDC, RGB(255, 255, 255));
    HFONT font = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    HGDIOBJ oldFont = SelectObject(memDC, font);
    RECT textRc = { 28, 0, kBadgeW - 8, kBadgeH };
    DrawTextW(memDC, label, -1, &textRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(memDC, oldFont);
    DeleteObject(font);
    GdiFlush();

    std::vector<uint8_t> pixels(kBadgeW * kBadgeH * 4, 0);
    const uint8_t* textSrc = reinterpret_cast<const uint8_t*>(bits);
    float cx = kBadgeW * 0.5f, cy = kBadgeH * 0.5f;
    float hx = kBadgeW * 0.5f - 1.5f, hy = kBadgeH * 0.5f - 1.5f, r = hy;

    for (int y = 0; y < kBadgeH; ++y)
    {
        for (int x = 0; x < kBadgeW; ++x)
        {
            float px = x + 0.5f - cx, py = y + 0.5f - cy;
            float qx = std::fabs(px) - (hx - r), qy = std::fabs(py) - (hy - r);
            float dist = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) +
                         std::min(std::max(qx, qy), 0.0f) - r;
            float pillA = std::clamp(0.5f - dist, 0.0f, 1.0f);
            if (pillA <= 0.0f) continue;

            float border = std::clamp(1.0f - std::fabs(dist + 0.8f), 0.0f, 1.0f) * 0.22f;
            float outR = 248.0f * (1.0f - border) + 40.0f * border;
            float outG = 248.0f * (1.0f - border) + 44.0f * border;
            float outB = 250.0f * (1.0f - border) + 52.0f * border;
            float outA = pillA * 0.94f;

            float dotD = std::hypot((x + 0.5f) - 18.0f, (y + 0.5f) - cy) - 4.5f;
            float dotA = std::clamp(0.5f - dotD, 0.0f, 1.0f);
            if (dotA > 0.0f)
            {
                outR = outR * (1.0f - dotA) + dotR * dotA;
                outG = outG * (1.0f - dotA) + dotG * dotA;
                outB = outB * (1.0f - dotA) + dotB * dotA;
            }

            int idx = (y * kBadgeW + x) * 4;
            float textA = textSrc[idx + 2] / 255.0f;
            if (textA > 0.0f)
            {
                outR = outR * (1.0f - textA) + 32.0f * textA;
                outG = outG * (1.0f - textA) + 34.0f * textA;
                outB = outB * (1.0f - textA) + 40.0f * textA;
            }

            pixels[idx + 0] = static_cast<uint8_t>(std::clamp(outB * outA, 0.0f, 255.0f));
            pixels[idx + 1] = static_cast<uint8_t>(std::clamp(outG * outA, 0.0f, 255.0f));
            pixels[idx + 2] = static_cast<uint8_t>(std::clamp(outR * outA, 0.0f, 255.0f));
            pixels[idx + 3] = static_cast<uint8_t>(std::clamp(outA * 255.0f, 0.0f, 255.0f));
        }
    }

    SelectObject(memDC, oldBmp);
    DeleteObject(hBmp);
    DeleteDC(memDC);

    D3D11_TEXTURE2D_DESC td{};
    td.Width = kBadgeW; td.Height = kBadgeH; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init{ pixels.data(), kBadgeW * 4, 0 };

    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11ShaderResourceView> srv;
    if (SUCCEEDED(g_App.device->CreateTexture2D(&td, &init, &tex)))
        g_App.device->CreateShaderResourceView(tex.Get(), nullptr, &srv);
    return srv;
}

// ---------------------------------------------------------------------------
// Export Static .cur Files
// ---------------------------------------------------------------------------
static float CpuSdArrow(float px, float py)
{
    const float vx[4] = { 0.05f, 0.24f, 0.39f, 0.75f };
    const float vy[4] = { 0.05f, 0.80f, 0.50f, 0.35f };
    float d2 = (px - vx[0]) * (px - vx[0]) + (py - vy[0]) * (py - vy[0]);
    float s = 1.0f;
    for (int i = 0, j = 3; i < 4; j = i, i++)
    {
        float ex = vx[j] - vx[i], ey = vy[j] - vy[i];
        float wx = px - vx[i],    wy = py - vy[i];
        float t = std::clamp((wx * ex + wy * ey) / (ex * ex + ey * ey), 0.0f, 1.0f);
        float bx = wx - ex * t, by = wy - ey * t;
        d2 = std::min(d2, bx * bx + by * by);
        bool c1 = py >= vy[i], c2 = py < vy[j], c3 = ex * wy > ey * wx;
        if ((c1 && c2 && c3) || (!c1 && !c2 && !c3)) s = -s;
    }
    return s * std::sqrt(d2) - 0.068f;
}

static bool WriteStaticCurFile(const std::wstring& path, int material)
{
    constexpr int S = 64, hotspotX = 4, hotspotY = 4;
    std::vector<uint8_t> xorBits(S * S * 4, 0);
    int maskStride = ((S + 31) / 32) * 4;
    std::vector<uint8_t> andBits(maskStride * S, 0);
    const auto& tp = kTintPresets[g_App.tintPreset];

    for (int y = 0; y < S; ++y)
    {
        for (int x = 0; x < S; ++x)
        {
            float px = ((x + 0.5f) - hotspotX) / 52.0f + 0.02f;
            float py = ((y + 0.5f) - hotspotY) / 52.0f + 0.02f;
            float d  = CpuSdArrow(px, py);
            float aa = 0.022f;
            float mask = 1.0f - std::clamp((d + aa) / (2.0f * aa), 0.0f, 1.0f);
            float dSh  = CpuSdArrow(px - 0.05f, py - 0.07f);
            float shA  = (1.0f - std::clamp((dSh + 0.02f) / 0.20f, 0.0f, 1.0f)) * 0.26f;

            float depth = std::clamp(-d / 0.19f, 0.0f, 1.0f);
            float e = 0.004f;
            float gx = CpuSdArrow(px + e, py) - CpuSdArrow(px - e, py);
            float gy = CpuSdArrow(px, py + e) - CpuSdArrow(px, py - e);
            float gl = std::max(std::hypot(gx, gy), 1e-5f);
            float nx2 = gx / gl, ny2 = gy / gl;
            float nz = std::sqrt(std::clamp(depth * (2.0f - depth), 0.0f, 1.0f));
            float nw = std::sqrt(std::max(1.0f - nz * nz, 0.0f));
            float nx = nx2 * nw, ny = ny2 * nw;
            float nlen = std::max(std::sqrt(nx * nx + ny * ny + nz * nz), 1e-5f);
            nx /= nlen; ny /= nlen; nz /= nlen;

            float lx = -0.47f, ly = -0.56f, lz = 0.68f;
            float ndl = std::clamp(nx * lx + ny * ly + nz * lz, 0.0f, 1.0f);
            float fresnel = std::pow(1.0f - std::clamp(nz, 0.0f, 1.0f), 2.4f);
            float hx = lx, hy = ly, hz = lz + 1.0f;
            float hl = std::sqrt(hx * hx + hy * hy + hz * hz);
            float spec = std::pow(std::clamp((nx * hx + ny * hy + nz * hz) / hl, 0.0f, 1.0f), 42.0f);

            float r = 0.9f, g = 0.94f, b = 0.98f, a = 1.0f;
            if (material == 0)
            {
                r = std::clamp((0.86f + fresnel * 0.14f) * tp.r + spec * 0.9f, 0.0f, 1.0f);
                g = std::clamp((0.91f + fresnel * 0.09f) * tp.g + spec * 0.9f, 0.0f, 1.0f);
                b = std::clamp((0.96f + fresnel * 0.04f) * tp.b + spec * 0.9f, 0.0f, 1.0f);
                a = 0.42f + 0.48f * fresnel + 0.30f * spec;
            }
            else if (material == 1)
            {
                float t = std::clamp(0.5f - 0.5f * ny + 0.25f * nx, 0.0f, 1.0f);
                r = std::clamp((0.32f + 0.62f * t) * tp.r + spec * 0.9f + fresnel * 0.25f, 0.0f, 1.0f);
                g = std::clamp((0.34f + 0.62f * t) * tp.g + spec * 0.9f + fresnel * 0.25f, 0.0f, 1.0f);
                b = std::clamp((0.38f + 0.60f * t) * tp.b + spec * 0.9f + fresnel * 0.25f, 0.0f, 1.0f);
            }
            else if (material == 2)
            {
                float rim = 1.0f - std::clamp((-d - 0.015f) / 0.04f, 0.0f, 1.0f);
                r = std::clamp(0.08f + ndl * 0.08f + rim * 0.72f * tp.r + spec * 0.18f, 0.0f, 1.0f);
                g = std::clamp(0.09f + ndl * 0.08f + rim * 0.74f * tp.g + spec * 0.18f, 0.0f, 1.0f);
                b = std::clamp(0.11f + ndl * 0.08f + rim * 0.78f * tp.b + spec * 0.18f, 0.0f, 1.0f);
            }
            else
            {
                float wrap = std::clamp((ndl + 0.45f) / 1.45f, 0.0f, 1.0f);
                r = std::clamp(0.94f * tp.r * (0.58f + 0.52f * wrap) + fresnel * 0.12f, 0.0f, 1.0f);
                g = std::clamp(0.63f * tp.g * (0.58f + 0.52f * wrap) + fresnel * 0.10f, 0.0f, 1.0f);
                b = std::clamp(0.56f * tp.b * (0.58f + 0.52f * wrap) + fresnel * 0.10f, 0.0f, 1.0f);
            }

            float curA = mask * std::clamp(a, 0.0f, 1.0f);
            float outA = curA + shA * (1.0f - curA);
            float outR = (outA > 1e-4f) ? (r * curA) / outA : 0.0f;
            float outG = (outA > 1e-4f) ? (g * curA) / outA : 0.0f;
            float outB = (outA > 1e-4f) ? (b * curA) / outA : 0.0f;

            int idx = ((S - 1 - y) * S + x) * 4;
            xorBits[idx + 0] = static_cast<uint8_t>(std::clamp(outB * 255.0f, 0.0f, 255.0f));
            xorBits[idx + 1] = static_cast<uint8_t>(std::clamp(outG * 255.0f, 0.0f, 255.0f));
            xorBits[idx + 2] = static_cast<uint8_t>(std::clamp(outR * 255.0f, 0.0f, 255.0f));
            xorBits[idx + 3] = static_cast<uint8_t>(std::clamp(outA * 255.0f, 0.0f, 255.0f));
        }
    }

#pragma pack(push, 1)
    struct CurHeader { uint16_t reserved, type, count; };
    struct CurEntry  { uint8_t w, h, cc, res; uint16_t hx, hy; uint32_t bytes, off; };
#pragma pack(pop)

    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(bih); bih.biWidth = S; bih.biHeight = S * 2;
    bih.biPlanes = 1; bih.biBitCount = 32; bih.biCompression = BI_RGB;
    CurHeader hdr{ 0, 2, 1 };
    CurEntry ent{ S, S, 0, 0, hotspotX, hotspotY,
                  static_cast<uint32_t>(sizeof(bih) + xorBits.size() + andBits.size()),
                  sizeof(hdr) + sizeof(ent) };

    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
    f.write(reinterpret_cast<const char*>(&ent), sizeof(ent));
    f.write(reinterpret_cast<const char*>(&bih), sizeof(bih));
    f.write(reinterpret_cast<const char*>(xorBits.data()), static_cast<std::streamsize>(xorBits.size()));
    f.write(reinterpret_cast<const char*>(andBits.data()), static_cast<std::streamsize>(andBits.size()));
    return f.good();
}

static void ExportStaticCursors()
{
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring dir(exePath);
    auto slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) dir = dir.substr(0, slash);
    std::wstring outDir = dir + L"\\exports";
    CreateDirectoryW(outDir.c_str(), nullptr);

    WriteStaticCurFile(outDir + L"\\glass_static.cur", 0);
    WriteStaticCurFile(outDir + L"\\metal.cur",        1);
    WriteStaticCurFile(outDir + L"\\ink.cur",          2);
    WriteStaticCurFile(outDir + L"\\clay.cur",         3);
    ShellExecuteW(nullptr, L"open", outDir.c_str(), nullptr, nullptr, SW_SHOWDEFAULT);
}

// ---------------------------------------------------------------------------
// D3D11 + DirectComposition
// ---------------------------------------------------------------------------
static bool InitD3DAndDComp()
{
    D3D_FEATURE_LEVEL fls[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL fl{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                 D3D11_CREATE_DEVICE_BGRA_SUPPORT, fls, _countof(fls),
                                 D3D11_SDK_VERSION, &g_App.device, &fl, &g_App.ctx)))
        return false;

    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> dxgiAdapter;
    ComPtr<IDXGIFactory2> dxgiFactory;
    if (FAILED(g_App.device.As(&dxgiDevice))) return false;
    if (FAILED(dxgiDevice->GetAdapter(&dxgiAdapter))) return false;
    if (FAILED(dxgiAdapter->GetParent(IID_PPV_ARGS(&dxgiFactory)))) return false;

    DXGI_SWAP_CHAIN_DESC1 sc{};
    sc.Width = kOverlayW; sc.Height = kOverlayH;
    sc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sc.BufferCount = 2; sc.SampleDesc.Count = 1;
    sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    sc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    if (FAILED(dxgiFactory->CreateSwapChainForComposition(g_App.device.Get(), &sc, nullptr, &g_App.swapChain)))
        return false;

    ComPtr<ID3D11Texture2D> back;
    if (FAILED(g_App.swapChain->GetBuffer(0, IID_PPV_ARGS(&back)))) return false;
    if (FAILED(g_App.device->CreateRenderTargetView(back.Get(), nullptr, &g_App.rtv))) return false;

    if (FAILED(DCompositionCreateDevice(dxgiDevice.Get(), IID_PPV_ARGS(&g_App.dcompDevice)))) return false;
    if (FAILED(g_App.dcompDevice->CreateTargetForHwnd(g_App.hwnd, TRUE, &g_App.dcompTarget))) return false;
    if (FAILED(g_App.dcompDevice->CreateVisual(&g_App.dcompVisual))) return false;
    if (FAILED(g_App.dcompVisual->SetContent(g_App.swapChain.Get()))) return false;
    if (FAILED(g_App.dcompTarget->SetRoot(g_App.dcompVisual.Get()))) return false;
    if (FAILED(g_App.dcompDevice->Commit())) return false;

    ComPtr<ID3DBlob> vsB, psB, err;
    if (FAILED(D3DCompile(g_CursorHLSL, std::strlen(g_CursorHLSL), "shader.hlsl",
                          nullptr, nullptr, "VSMain", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &vsB, &err)))
        return false;
    if (FAILED(D3DCompile(g_CursorHLSL, std::strlen(g_CursorHLSL), "shader.hlsl",
                          nullptr, nullptr, "PSMain", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &psB, &err)))
        return false;

    if (FAILED(g_App.device->CreateVertexShader(vsB->GetBufferPointer(), vsB->GetBufferSize(), nullptr, &g_App.vs)))
        return false;
    if (FAILED(g_App.device->CreatePixelShader(psB->GetBufferPointer(), psB->GetBufferSize(), nullptr, &g_App.ps)))
        return false;

    D3D11_BUFFER_DESC cbd{};
    cbd.ByteWidth = sizeof(ShaderConstants);
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(g_App.device->CreateBuffer(&cbd, nullptr, &g_App.cb))) return false;

    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(g_App.device->CreateSamplerState(&sd, &g_App.sampler))) return false;

    g_App.badgeSrv[1] = CreateBadgeTexture(L"Muted",  225.0f,  65.0f,  68.0f);
    g_App.badgeSrv[2] = CreateBadgeTexture(L"CAPS",   245.0f, 165.0f,  45.0f);
    g_App.badgeSrv[3] = CreateBadgeTexture(L"NUM",     65.0f, 165.0f, 245.0f);
    g_App.badgeSrv[4] = CreateBadgeTexture(L"Copied",  55.0f, 195.0f, 115.0f);
    g_App.badgeSrv[5] = CreateBadgeTexture(L"Pasted",  90.0f, 165.0f, 250.0f);
    g_App.badgeSrv[6] = CreateBadgeTexture(L"Undone", 235.0f, 155.0f,  60.0f);
    return true;
}

// ---------------------------------------------------------------------------
// Multi-Monitor DXGI Desktop Duplication
// ---------------------------------------------------------------------------
static bool InitDesktopDuplicationForPoint(POINT pt)
{
    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> adapter;
    if (FAILED(g_App.device.As(&dxgiDevice))) return false;
    if (FAILED(dxgiDevice->GetAdapter(&adapter))) return false;

    int foundIdx = -1;
    ComPtr<IDXGIOutput> chosenOutput;
    DXGI_OUTPUT_DESC chosenDesc{};

    for (UINT i = 0; ; ++i)
    {
        ComPtr<IDXGIOutput> out;
        if (adapter->EnumOutputs(i, &out) == DXGI_ERROR_NOT_FOUND) break;
        DXGI_OUTPUT_DESC d{};
        if (SUCCEEDED(out->GetDesc(&d)))
        {
            if (i == 0 && !chosenOutput) { chosenOutput = out; chosenDesc = d; foundIdx = 0; }
            if (PtInRect(&d.DesktopCoordinates, pt)) { chosenOutput = out; chosenDesc = d; foundIdx = static_cast<int>(i); break; }
        }
    }

    if (!chosenOutput) return false;
    if (g_App.dupl && g_App.activeOutputIdx == foundIdx) return true;

    g_App.dupl.Reset();
    g_App.hasBgFrame = false;
    g_App.activeOutputIdx = foundIdx;
    g_App.desktopLeft = chosenDesc.DesktopCoordinates.left;
    g_App.desktopTop  = chosenDesc.DesktopCoordinates.top;
    g_App.desktopW    = chosenDesc.DesktopCoordinates.right - chosenDesc.DesktopCoordinates.left;
    g_App.desktopH    = chosenDesc.DesktopCoordinates.bottom - chosenDesc.DesktopCoordinates.top;

    ComPtr<IDXGIOutput1> out1;
    if (FAILED(chosenOutput.As(&out1))) return false;
    return SUCCEEDED(out1->DuplicateOutput(g_App.device.Get(), &g_App.dupl));
}

static void EnsureBgTexture(UINT w, UINT h, DXGI_FORMAT fmt)
{
    if (g_App.bgTex && g_App.bgTexW == w && g_App.bgTexH == h) return;
    g_App.bgSrv.Reset(); g_App.bgTex.Reset();

    D3D11_TEXTURE2D_DESC td{};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = fmt; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (SUCCEEDED(g_App.device->CreateTexture2D(&td, nullptr, &g_App.bgTex)))
    {
        g_App.device->CreateShaderResourceView(g_App.bgTex.Get(), nullptr, &g_App.bgSrv);
        g_App.bgTexW = w; g_App.bgTexH = h;
    }
}

static void UpdateDesktopFrame(double now, POINT cursor)
{
    if (!g_App.refractionOn || g_App.material != 0) return;

    RECT curRect = { g_App.desktopLeft, g_App.desktopTop,
                     g_App.desktopLeft + g_App.desktopW, g_App.desktopTop + g_App.desktopH };
    if (!g_App.dupl || !PtInRect(&curRect, cursor))
    {
        if (now - g_App.lastDuplRetry > 0.5 || !PtInRect(&curRect, cursor))
        {
            g_App.lastDuplRetry = now;
            InitDesktopDuplicationForPoint(cursor);
        }
        if (!g_App.dupl) return;
    }

    DXGI_OUTDUPL_FRAME_INFO info{};
    ComPtr<IDXGIResource> res;
    HRESULT hr = g_App.dupl->AcquireNextFrame(0, &info, &res);
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) return;
    if (FAILED(hr))
    {
        g_App.dupl.Reset(); g_App.hasBgFrame = false; g_App.lastDuplRetry = now;
        return;
    }

    ComPtr<ID3D11Texture2D> desktopTex;
    if (SUCCEEDED(res.As(&desktopTex)))
    {
        D3D11_TEXTURE2D_DESC desc{};
        desktopTex->GetDesc(&desc);
        EnsureBgTexture(desc.Width, desc.Height, desc.Format);
        if (g_App.bgTex)
        {
            g_App.ctx->CopyResource(g_App.bgTex.Get(), desktopTex.Get());
            g_App.hasBgFrame = true;
        }
    }
    g_App.dupl->ReleaseFrame();
}

// ---------------------------------------------------------------------------
// Frame Render
// ---------------------------------------------------------------------------
static void RenderFrame(double now, float dt, POINT cursor, bool& isActive)
{
    float dx = static_cast<float>(cursor.x - g_App.lastCursor.x);
    float dy = static_cast<float>(cursor.y - g_App.lastCursor.y);
    bool moved = (dx != 0.0f || dy != 0.0f);
    if (moved)
    {
        g_App.lastCursor   = cursor;
        g_App.lastMoveTime = now;
        g_App.opacity      = 1.0f;

        // MacBook-style shake / spin / rub detector to auto-trigger Spotlight
        if (g_App.shakeSpotlightOn)
        {
            float dist = std::hypot(dx, dy);
            if (dist > 6.0f)
            {
                bool flipX = (dx * g_App.lastDirX < -10.0f);
                bool flipY = (dy * g_App.lastDirY < -10.0f);
                if (flipX || flipY)
                {
                    g_App.shakeScore += std::min(1.6f, dist * 0.025f);
                }
                else
                {
                    // Calm straight scrolling away shortens auto-spotlight quickly
                    if (g_App.autoSpotActive && dist > 14.0f)
                        g_App.autoSpotUntil = std::min(g_App.autoSpotUntil, now + 0.45);
                }
                g_App.lastDirX = dx;
                g_App.lastDirY = dy;
            }
        }
    }

    // Decay shake energy smoothly
    g_App.shakeScore = std::max(0.0f, g_App.shakeScore - dt * 2.1f);
    if (g_App.shakeSpotlightOn && g_App.shakeScore >= 4.2f)
    {
        g_App.autoSpotActive = true;
        g_App.autoSpotUntil  = now + 2.2;
        g_App.shakeScore     = 2.8f; // Keep responsive while continuing to shake
    }
    if (g_App.autoSpotActive && now >= g_App.autoSpotUntil)
    {
        g_App.autoSpotActive = false;
    }

    // Subtle MacBook-style cursor swell while auto-spotlight is active
    float targetBoost = g_App.autoSpotActive ? 1.28f : 1.0f;
    g_App.shakeBoostScale += (targetBoost - g_App.shakeBoostScale) * std::min(1.0f, dt * 10.0f);

    // Trail history
    if (now - g_App.lastTrailSample >= 0.016)
    {
        g_App.lastTrailSample = now;
        for (int i = kTrailCount - 1; i > 0; --i)
        {
            g_App.trailPts[i]   = g_App.trailPts[i - 1];
            g_App.trailAlpha[i] = g_App.trailAlpha[i - 1] * 0.82f;
        }
        g_App.trailPts[0]   = cursor;
        g_App.trailAlpha[0] = moved ? std::min(1.0f, std::hypot(dx, dy) * 0.045f) : 0.0f;
    }

    // Click detection
    bool btnDown = ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) ||
                   ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);
    if (g_App.rippleOn && btnDown && !g_App.prevBtnDown)
    {
        g_App.rippleProgress = 0.002f;
        g_App.lastMoveTime   = now;
        g_App.opacity        = 1.0f;
    }
    g_App.prevBtnDown = btnDown;

    float targetSquish = (g_App.rippleOn && btnDown) ? 0.88f : 1.0f;
    g_App.clickSquish += (targetSquish - g_App.clickSquish) * std::min(1.0f, dt * 22.0f);

    if (g_App.rippleProgress > 0.0f)
    {
        g_App.rippleProgress += dt * 2.6f;
        if (g_App.rippleProgress >= 1.0f) g_App.rippleProgress = 0.0f;
    }

    // Auto-hide while typing (only when mouse hasn't moved recently)
    float idle = static_cast<float>(now - g_App.lastMoveTime);
    bool typingHidden = g_App.autoHideTyping &&
                        (now - g_App.lastKeyTime < 1.2) &&
                        (g_App.lastKeyTime > g_App.lastMoveTime) &&
                        (idle > 0.25f);

    if (typingHidden || (g_App.fadeVideoOn && idle > 1.5f && IsForegroundFullscreen()))
        g_App.opacity = std::max(0.0f, g_App.opacity - dt * 2.6f);
    else
        g_App.opacity = std::min(1.0f, g_App.opacity + dt * 6.0f);

    // Shape detection + smooth SDF morph
    int detected = DetectCursorShape();
    if (detected != g_App.currentShape)
    {
        g_App.prevShape    = g_App.currentShape;
        g_App.currentShape = detected;
        g_App.shapeMorph   = 0.0f;
    }
    if (g_App.shapeMorph < 1.0f)
        g_App.shapeMorph = std::min(1.0f, g_App.shapeMorph + dt * 8.5f);

    PollBadges(now);

    float vx = (dt > 0.0001f) ? (dx / dt) : 0.0f;
    float vy = (dt > 0.0001f) ? (dy / dt) : 0.0f;
    g_App.smoothVx += (vx - g_App.smoothVx) * std::min(1.0f, dt * 14.0f);
    g_App.smoothVy += (vy - g_App.smoothVy) * std::min(1.0f, dt * 14.0f);
    g_App.smoothTiltX += (std::clamp(g_App.smoothVx * 0.00009f, -0.18f, 0.18f) - g_App.smoothTiltX) * std::min(1.0f, dt * 12.0f);
    g_App.smoothTiltY += (std::clamp(g_App.smoothVy * 0.00008f, -0.25f, 0.25f) - g_App.smoothTiltY) * std::min(1.0f, dt * 12.0f);

    float breathe = 1.0f;
    if (g_App.breatheOn && idle > 0.8f)
    {
        float ramp = std::min(1.0f, (idle - 0.8f) * 1.2f);
        breathe = 1.0f + 0.032f * ramp * std::sin(static_cast<float>(now) * 2.2f);
    }

    // Auto-restore native cursor when Start Menu / Search / Shell flyout is open
    // (Windows protects those OS bands from normal non-UIAccess overlays)
    static bool s_shellOverride = false;
    if (g_App.hideSysCur)
    {
        bool shellActive = IsShellFlyoutActive();
        if (shellActive && !s_shellOverride)
        {
            s_shellOverride = true;
            RestoreSystemCursors();
        }
        else if (!shellActive && s_shellOverride)
        {
            s_shellOverride = false;
            HideSystemCursors();
        }
    }
    else
    {
        s_shellOverride = false;
    }

    if (s_shellOverride)
    {
        ShowWindow(g_App.hwnd, SW_HIDE);
        isActive = false;
        return;
    }

    int winX = cursor.x - static_cast<int>(kHotspotX);
    int winY = cursor.y - static_cast<int>(kHotspotY);
    SetWindowPos(g_App.hwnd, HWND_TOPMOST, winX, winY, kOverlayW, kOverlayH,
                 SWP_NOACTIVATE | SWP_NOSIZE | SWP_SHOWWINDOW);

    UpdateSpotlight(cursor);
    UpdateDesktopFrame(now, cursor);

    ID3D11ShaderResourceView* activeBadgeSrv = nullptr;
    if (g_App.activeBadgeId >= 1 && g_App.activeBadgeId <= 6)
        activeBadgeSrv = g_App.badgeSrv[g_App.activeBadgeId].Get();

    float badgeX = kHotspotX + 54.0f * g_App.userScale;
    float badgeY = kHotspotY + 46.0f * g_App.userScale;
    const auto& tp = kTintPresets[g_App.tintPreset];

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(g_App.ctx->Map(g_App.cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        auto* c = reinterpret_cast<ShaderConstants*>(mapped.pData);
        c->windowSize[0]    = static_cast<float>(kOverlayW);
        c->windowSize[1]    = static_cast<float>(kOverlayH);
        c->hotspotUV[0]     = kHotspotX / static_cast<float>(kOverlayW);
        c->hotspotUV[1]     = kHotspotY / static_cast<float>(kOverlayH);
        c->scale            = g_App.userScale * breathe * g_App.clickSquish * g_App.shakeBoostScale;
        c->time             = static_cast<float>(now);
        c->tilt[0]          = g_App.smoothTiltX;
        c->tilt[1]          = g_App.smoothTiltY;
        c->material         = g_App.material;
        c->refractionOn     = (g_App.refractionOn && g_App.hasBgFrame) ? 1 : 0;
        c->refractStrength  = g_App.refractStrength;
        c->frostedBlur      = g_App.frostedBlur;
        c->bgOriginUV[0]    = static_cast<float>(winX - g_App.desktopLeft) / static_cast<float>(std::max(1, g_App.desktopW));
        c->bgOriginUV[1]    = static_cast<float>(winY - g_App.desktopTop)  / static_cast<float>(std::max(1, g_App.desktopH));
        c->bgSizeUV[0]      = static_cast<float>(kOverlayW) / static_cast<float>(std::max(1, g_App.desktopW));
        c->bgSizeUV[1]      = static_cast<float>(kOverlayH) / static_cast<float>(std::max(1, g_App.desktopH));
        c->shape            = g_App.currentShape;
        c->prevShape        = g_App.prevShape;
        c->shapeMorph       = g_App.shapeMorph;
        c->searchAnim       = g_App.searchAnimOn ? 1 : 0;
        c->opacity          = g_App.opacity;
        c->clickRipple      = g_App.rippleProgress;
        c->showBadge        = (activeBadgeSrv != nullptr) ? 1 : 0;
        c->trailOn          = g_App.trailOn ? 1 : 0;
        c->badgeOriginUV[0] = badgeX / static_cast<float>(kOverlayW);
        c->badgeOriginUV[1] = badgeY / static_cast<float>(kOverlayH);
        c->badgeSizeUV[0]   = static_cast<float>(kBadgeW) / static_cast<float>(kOverlayW);
        c->badgeSizeUV[1]   = static_cast<float>(kBadgeH) / static_cast<float>(kOverlayH);
        c->tintColor[0]     = tp.r; c->tintColor[1] = tp.g; c->tintColor[2] = tp.b; c->tintColor[3] = 1.0f;
        for (int i = 0; i < kTrailCount; ++i)
        {
            c->trail[i][0] = static_cast<float>(g_App.trailPts[i].x - cursor.x);
            c->trail[i][1] = static_cast<float>(g_App.trailPts[i].y - cursor.y);
            c->trail[i][2] = g_App.trailAlpha[i];
            c->trail[i][3] = 0.0f;
        }
        g_App.ctx->Unmap(g_App.cb.Get(), 0);
    }

    const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    g_App.ctx->OMSetRenderTargets(1, g_App.rtv.GetAddressOf(), nullptr);
    g_App.ctx->ClearRenderTargetView(g_App.rtv.Get(), clearColor);

    D3D11_VIEWPORT vp{ 0.0f, 0.0f, static_cast<float>(kOverlayW), static_cast<float>(kOverlayH), 0.0f, 1.0f };
    g_App.ctx->RSSetViewports(1, &vp);
    g_App.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g_App.ctx->VSSetShader(g_App.vs.Get(), nullptr, 0);
    g_App.ctx->PSSetShader(g_App.ps.Get(), nullptr, 0);
    g_App.ctx->PSSetConstantBuffers(0, 1, g_App.cb.GetAddressOf());
    g_App.ctx->PSSetSamplers(0, 1, g_App.sampler.GetAddressOf());

    ID3D11ShaderResourceView* srvs[2] = { g_App.bgSrv.Get(), activeBadgeSrv };
    g_App.ctx->PSSetShaderResources(0, 2, srvs);
    g_App.ctx->Draw(3, 0);
    ID3D11ShaderResourceView* nullSrvs[2] = { nullptr, nullptr };
    g_App.ctx->PSSetShaderResources(0, 2, nullSrvs);
    g_App.swapChain->Present(1, 0);

    isActive = moved || btnDown || g_App.rippleProgress > 0.0f ||
               g_App.shapeMorph < 1.0f || g_App.currentShape == 3 ||
               idle < 1.2f || (g_App.opacity > 0.01f && g_App.opacity < 0.99f) ||
               g_App.breatheOn || g_App.activeBadgeId != 0;
}

// ---------------------------------------------------------------------------
// Live Preview Card inside Settings Window (owner-drawn)
// ---------------------------------------------------------------------------
static void DrawPreviewBox(HDC hdc, const RECT& rc)
{
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    std::vector<uint8_t> buf(w * h * 4, 0);
    const auto& tp = kTintPresets[g_App.tintPreset];
    float scalePx = 56.0f * std::clamp(g_App.userScale, 0.5f, 1.45f);
    float cx = w * 0.5f - scalePx * 0.34f;
    float cy = h * 0.5f - scalePx * 0.40f;

    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            // Subtle dark checkerboard/grid background to showcase glass transparency
            bool grid = ((x / 16) + (y / 16)) % 2 == 0;
            float bgR = grid ? 38.0f : 30.0f;
            float bgG = grid ? 44.0f : 35.0f;
            float bgB = grid ? 56.0f : 46.0f;

            // Soft tint glow in center
            float gd = std::hypot((x - w * 0.5f) / w, (y - h * 0.5f) / h);
            float gl = std::exp(-gd * gd * 9.0f) * 0.25f;
            bgR += gl * tp.r * 90.0f;
            bgG += gl * tp.g * 110.0f;
            bgB += gl * tp.b * 135.0f;

            float px = (x - cx) / scalePx + 0.02f;
            float py = (y - cy) / scalePx + 0.02f;
            float d  = CpuSdArrow(px, py);
            float aa = 0.025f;
            float mask = 1.0f - std::clamp((d + aa) / (2.0f * aa), 0.0f, 1.0f);

            if (mask > 0.001f)
            {
                float depth = std::clamp(-d / 0.19f, 0.0f, 1.0f);
                float fresnel = std::pow(1.0f - depth, 2.0f);
                float r = 0.9f, g = 0.9f, b = 0.9f, a = 1.0f;
                if (g_App.material == 0)
                {
                    r = (0.72f + 0.28f * fresnel) * tp.r;
                    g = (0.78f + 0.22f * fresnel) * tp.g;
                    b = (0.85f + 0.15f * fresnel) * tp.b;
                    a = 0.45f + 0.45f * fresnel + g_App.frostedBlur * 0.20f;
                }
                else if (g_App.material == 1)
                {
                    float t = std::clamp(0.65f - py * 0.55f, 0.2f, 1.0f);
                    r = t * tp.r; g = t * tp.g; b = t * tp.b;
                }
                else if (g_App.material == 2)
                {
                    float rim = 1.0f - std::clamp((-d - 0.02f) / 0.05f, 0.0f, 1.0f);
                    r = 0.09f + rim * 0.78f * tp.r;
                    g = 0.10f + rim * 0.80f * tp.g;
                    b = 0.12f + rim * 0.84f * tp.b;
                }
                else
                {
                    r = 0.94f * tp.r * (0.72f + 0.28f * depth);
                    g = 0.63f * tp.g * (0.72f + 0.28f * depth);
                    b = 0.56f * tp.b * (0.72f + 0.28f * depth);
                }
                float mix = mask * std::clamp(a, 0.0f, 1.0f);
                bgR = r * 255.0f * mix + bgR * (1.0f - mix);
                bgG = g * 255.0f * mix + bgG * (1.0f - mix);
                bgB = b * 255.0f * mix + bgB * (1.0f - mix);
            }

            int idx = (y * w + x) * 4;
            buf[idx + 0] = static_cast<uint8_t>(std::clamp(bgB, 0.0f, 255.0f));
            buf[idx + 1] = static_cast<uint8_t>(std::clamp(bgG, 0.0f, 255.0f));
            buf[idx + 2] = static_cast<uint8_t>(std::clamp(bgR, 0.0f, 255.0f));
            buf[idx + 3] = 255;
        }
    }
    StretchDIBits(hdc, rc.left, rc.top, w, h, 0, 0, w, h, buf.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
}

// ---------------------------------------------------------------------------
// Custom-Drawn Windows 11 Settings UI (double-buffered, #202020 / #2B2B2B)
// Matches native Win11 Settings cards, pill toggle switches, and flat sidebar
// ---------------------------------------------------------------------------
struct ToggleRow
{
    int id;
    const wchar_t* title;
    const wchar_t* desc;
    const wchar_t* glyph;
};

static const ToggleRow kMotionRows[7] = {
    { IDC_CHK_REFRACT,   L"Bend screen behind",      L"Real-time DXGI glass refraction",                  L"◈" },
    { IDC_CHK_BREATHE,   L"Breathe when still",      L"Gentle scale pulse while the mouse rests",         L"◎" },
    { IDC_CHK_RIPPLE,    L"Click squish & ripple",   L"Soft press feedback and expanding glass ring",     L"◉" },
    { IDC_CHK_SEARCH,    L"Loading ring when busy",  L"Animated scan ring only during Windows busy state",L"⟳" },
    { IDC_CHK_TRAIL,     L"Motion trail glow",       L"Subtle fading comet glow on fast sweeps",          L"≈" },
    { IDC_CHK_SHAKE,     L"Shake to Spotlight",      L"Rub or spin cursor like MacBook to highlight it",  L"✦" },
    { IDC_CHK_SPOTLIGHT, L"Keep Spotlight always ON",L"Shortcut: Ctrl + Alt + L",                         L"☼" },
};

static const ToggleRow kSystemRows[7] = {
    { IDC_CHK_MUTEBADGE, L"Muted toast badge",       L"Briefly pops up when microphone is muted",         L"⊘" },
    { IDC_CHK_CAPSBADGE, L"CAPS / NUM toast badges", L"Briefly shows when lock keys are toggled ON",      L"⌨" },
    { IDC_CHK_SHORTCUTS, L"Shortcut toasts",         L"Brief pills for Ctrl+C, Ctrl+V, and Ctrl+Z",       L"⌘" },
    { IDC_CHK_TYPING,    L"Auto-hide while typing",  L"Fades cursor out cleanly when typing text",        L"✎" },
    { IDC_CHK_FADEVID,   L"Fade during videos",      L"Hides cursor when idle over fullscreen windows",   L"▶" },
    { IDC_CHK_HIDESYS,   L"Hide default cursor",     L"Auto-restores in Start/Search menu  (Ctrl+Alt+H)", L"⬚" },
    { IDC_CHK_STARTUP,   L"Start with Windows",      L"Runs automatically when you sign in",              L"↻" },
};

struct UiHitRect { RECT rc; int id; };
static std::vector<UiHitRect> g_UiHits;
static int g_HoverId   = 0;
static int g_DragSldId = 0;

static void SyncSettingsUI()
{
    if (g_App.settingsHwnd)
        InvalidateRect(g_App.settingsHwnd, nullptr, FALSE);
}

static bool GetToggleValue(int id)
{
    switch (id)
    {
    case IDC_CHK_REFRACT:   return g_App.refractionOn;
    case IDC_CHK_BREATHE:   return g_App.breatheOn;
    case IDC_CHK_RIPPLE:    return g_App.rippleOn;
    case IDC_CHK_SEARCH:    return g_App.searchAnimOn;
    case IDC_CHK_TRAIL:     return g_App.trailOn;
    case IDC_CHK_SHAKE:     return g_App.shakeSpotlightOn;
    case IDC_CHK_SPOTLIGHT: return g_App.spotlightOn;
    case IDC_CHK_MUTEBADGE: return g_App.mutedBadgeOn;
    case IDC_CHK_CAPSBADGE: return g_App.lockBadgesOn;
    case IDC_CHK_SHORTCUTS: return g_App.shortcutToastOn;
    case IDC_CHK_TYPING:    return g_App.autoHideTyping;
    case IDC_CHK_FADEVID:   return g_App.fadeVideoOn;
    case IDC_CHK_HIDESYS:   return g_App.hideSysCur;
    case IDC_CHK_STARTUP:   return IsStartupEnabled();
    }
    return false;
}

static void FlipToggle(int id)
{
    switch (id)
    {
    case IDC_CHK_REFRACT:   g_App.refractionOn     = !g_App.refractionOn; break;
    case IDC_CHK_BREATHE:   g_App.breatheOn        = !g_App.breatheOn; break;
    case IDC_CHK_RIPPLE:    g_App.rippleOn         = !g_App.rippleOn; break;
    case IDC_CHK_SEARCH:    g_App.searchAnimOn     = !g_App.searchAnimOn; break;
    case IDC_CHK_TRAIL:     g_App.trailOn          = !g_App.trailOn; break;
    case IDC_CHK_SHAKE:     g_App.shakeSpotlightOn = !g_App.shakeSpotlightOn; break;
    case IDC_CHK_SPOTLIGHT: g_App.spotlightOn      = !g_App.spotlightOn; break;
    case IDC_CHK_MUTEBADGE: g_App.mutedBadgeOn     = !g_App.mutedBadgeOn; break;
    case IDC_CHK_CAPSBADGE: g_App.lockBadgesOn     = !g_App.lockBadgesOn; break;
    case IDC_CHK_SHORTCUTS: g_App.shortcutToastOn  = !g_App.shortcutToastOn; break;
    case IDC_CHK_TYPING:    g_App.autoHideTyping   = !g_App.autoHideTyping; break;
    case IDC_CHK_FADEVID:   g_App.fadeVideoOn      = !g_App.fadeVideoOn; break;
    case IDC_CHK_HIDESYS:
        g_App.hideSysCur = !g_App.hideSysCur;
        if (g_App.hideSysCur) HideSystemCursors();
        else RestoreSystemCursors();
        break;
    case IDC_CHK_STARTUP: SetStartupEnabled(!IsStartupEnabled()); break;
    }
    SaveSettings();
}

static void FillRoundBox(HDC hdc, RECT rc, int rad, COLORREF fill, COLORREF border, int bw = 1)
{
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen  = bw > 0 ? CreatePen(PS_SOLID, bw, border) : CreatePen(PS_NULL, 0, 0);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, rad, rad);
    SelectObject(hdc, op);
    SelectObject(hdc, ob);
    DeleteObject(pen);
    DeleteObject(br);
}

static void DrawFluentToggle(HDC hdc, int rx, int cy, bool on, bool hover)
{
    // Right-aligned Windows 11 pill toggle switch
    RECT tr = { rx - 44, cy - 10, rx, cy + 10 };
    COLORREF trackFill   = on ? (hover ? RGB(122, 216, 255) : RGB(96, 205, 255))
                              : (hover ? RGB(56, 56, 56) : RGB(43, 43, 43));
    COLORREF trackBorder = on ? trackFill : RGB(154, 154, 154);
    FillRoundBox(hdc, tr, 20, trackFill, trackBorder, on ? 0 : 1);

    int kx = on ? (tr.right - 10) : (tr.left + 10);
    int kr = hover ? 7 : 6;
    COLORREF knobCol = on ? RGB(18, 22, 28) : RGB(212, 212, 212);
    HBRUSH kb = CreateSolidBrush(knobCol);
    HPEN kp = CreatePen(PS_NULL, 0, 0);
    HGDIOBJ ob = SelectObject(hdc, kb);
    HGDIOBJ op = SelectObject(hdc, kp);
    Ellipse(hdc, kx - kr, cy - kr, kx + kr, cy + kr);
    SelectObject(hdc, op);
    SelectObject(hdc, ob);
    DeleteObject(kp);
    DeleteObject(kb);

    SetTextColor(hdc, RGB(218, 220, 225));
    RECT lbl = { tr.left - 36, cy - 10, tr.left - 8, cy + 10 };
    DrawTextW(hdc, on ? L"On" : L"Off", -1, &lbl, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
}

static void DrawFluentSlider(HDC hdc, RECT rc, const wchar_t* label, int pct, int id)
{
    g_UiHits.push_back({ rc, id });
    wchar_t txt[64]{};
    swprintf_s(txt, L"%s", label);

    HGDIOBJ of = SelectObject(hdc, g_App.uiFont);
    SetTextColor(hdc, RGB(238, 240, 244));
    RECT lr = { rc.left, rc.top, rc.right - 60, rc.top + 20 };
    DrawTextW(hdc, txt, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    swprintf_s(txt, L"%d%%", pct);
    SetTextColor(hdc, RGB(158, 166, 180));
    RECT vr = { rc.right - 56, rc.top, rc.right, rc.top + 20 };
    DrawTextW(hdc, txt, -1, &vr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, of);

    int trackY = rc.top + 32;
    int tx0 = rc.left + 8, tx1 = rc.right - 8;
    RECT bg = { tx0, trackY - 2, tx1, trackY + 2 };
    FillRoundBox(hdc, bg, 4, RGB(96, 98, 104), RGB(96, 98, 104), 0);

    float frac = std::clamp(pct / 100.0f, 0.0f, 1.0f);
    if (id == IDC_SLD_SIZE) frac = std::clamp((pct - 40) / 160.0f, 0.0f, 1.0f);
    int kx = tx0 + static_cast<int>((tx1 - tx0) * frac);

    RECT fg = { tx0, trackY - 2, std::max(tx0 + 2, kx), trackY + 2 };
    FillRoundBox(hdc, fg, 4, RGB(96, 205, 255), RGB(96, 205, 255), 0);

    bool active = (g_HoverId == id || g_DragSldId == id);
    int outerR = active ? 10 : 9;
    int innerR = active ? 6 : 5;
    HBRUSH ob1 = CreateSolidBrush(RGB(68, 68, 68));
    HPEN op1 = CreatePen(PS_SOLID, 1, RGB(90, 90, 90));
    HGDIOBJ prevB = SelectObject(hdc, ob1), prevP = SelectObject(hdc, op1);
    Ellipse(hdc, kx - outerR, trackY - outerR, kx + outerR, trackY + outerR);
    SelectObject(hdc, prevB); SelectObject(hdc, prevP);
    DeleteObject(ob1); DeleteObject(op1);

    HBRUSH ib = CreateSolidBrush(RGB(96, 205, 255));
    HPEN ip = CreatePen(PS_NULL, 0, 0);
    prevB = SelectObject(hdc, ib); prevP = SelectObject(hdc, ip);
    Ellipse(hdc, kx - innerR, trackY - innerR, kx + innerR, trackY + innerR);
    SelectObject(hdc, prevB); SelectObject(hdc, prevP);
    DeleteObject(ib); DeleteObject(ip);
}

static void ApplySliderAtX(int id, int x, const RECT& rc)
{
    int tx0 = rc.left + 8, tx1 = rc.right - 8;
    float frac = std::clamp(static_cast<float>(x - tx0) / std::max(1, tx1 - tx0), 0.0f, 1.0f);
    if (id == IDC_SLD_SIZE)
        g_App.userScale = (40.0f + frac * 160.0f) / 100.0f;
    else if (id == IDC_SLD_REFRACT)
        g_App.refractStrength = frac * 0.045f;
    else if (id == IDC_SLD_BLUR)
        g_App.frostedBlur = frac;
    SaveSettings();
    InvalidateRect(g_App.settingsHwnd, nullptr, FALSE);
}

static void RenderSettingsUI(HWND hwnd, HDC targetDC)
{
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;
    if (w <= 0 || h <= 0) return;

    // Double buffer for zero flicker
    HDC hdc = CreateCompatibleDC(targetDC);
    HBITMAP bmp = CreateCompatibleBitmap(targetDC, w, h);
    HGDIOBJ oldBmp = SelectObject(hdc, bmp);

    g_UiHits.clear();
    SetBkMode(hdc, TRANSPARENT);

    // True Windows 11 Dark canvas (#202020)
    HBRUSH bgBr = CreateSolidBrush(RGB(32, 32, 32));
    FillRect(hdc, &rc, bgBr);
    DeleteObject(bgBr);

    // Left Sidebar header (matches Win11 profile avatar header)
    HICON hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kAppIconRes));
    if (hIcon) DrawIconEx(hdc, 22, 26, hIcon, 44, 44, 0, nullptr, DI_NORMAL);

    HGDIOBJ of = SelectObject(hdc, g_App.boldFont);
    SetTextColor(hdc, RGB(248, 248, 248));
    RECT t1 = { 78, 29, 240, 50 };
    DrawTextW(hdc, L"GlassCursor", -1, &t1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, g_App.uiFont);
    SetTextColor(hdc, RGB(164, 164, 164));
    RECT t2 = { 78, 49, 240, 68 };
    DrawTextW(hdc, L"Version 9.0  •  Windows 11", -1, &t2, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Sidebar navigation items
    const wchar_t* navLabels[3] = { L"Appearance", L"Motion & Effects", L"Badges & System" };
    const wchar_t* navGlyphs[3] = { L"◈", L"✦", L"⚙" };
    for (int i = 0; i < 3; ++i)
    {
        int id = IDC_NAV_APPEAR + i;
        RECT nr = { 16, 96 + i * 44, 244, 134 + i * 44 };
        g_UiHits.push_back({ nr, id });
        bool active = (g_App.activeTab == i);
        bool hover  = (g_HoverId == id);
        if (active || hover)
            FillRoundBox(hdc, nr, 8, active ? RGB(45, 45, 45) : RGB(39, 39, 39), RGB(45, 45, 45), 0);

        if (active)
        {
            RECT ind = { nr.left, nr.top + 10, nr.left + 3, nr.bottom - 10 };
            FillRoundBox(hdc, ind, 3, RGB(96, 205, 255), RGB(96, 205, 255), 0);
        }

        SetTextColor(hdc, active ? RGB(96, 205, 255) : RGB(190, 190, 190));
        RECT gr = { nr.left + 14, nr.top, nr.left + 38, nr.bottom };
        DrawTextW(hdc, navGlyphs[i], -1, &gr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        SetTextColor(hdc, active ? RGB(255, 255, 255) : RGB(214, 214, 214));
        RECT lr = { nr.left + 44, nr.top, nr.right - 10, nr.bottom };
        DrawTextW(hdc, navLabels[i], -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    // Bottom sidebar flat Fluent action buttons
    const struct { int id; const wchar_t* label; COLORREF accent; } acts[3] = {
        { IDC_BTN_EXPORT, L"Export .cur files", RGB(214, 214, 214) },
        { IDC_BTN_MUTE,   L"Toggle Mic Mute",   RGB(214, 214, 214) },
        { IDC_BTN_EXIT,   L"Exit GlassCursor",  RGB(248, 130, 130) },
    };
    for (int i = 0; i < 3; ++i)
    {
        RECT ar = { 16, h - 144 + i * 42, 244, h - 108 + i * 42 };
        g_UiHits.push_back({ ar, acts[i].id });
        bool hover = (g_HoverId == acts[i].id);
        FillRoundBox(hdc, ar, 8, hover ? RGB(56, 56, 56) : RGB(43, 43, 43), RGB(60, 60, 60), 1);
        SetTextColor(hdc, acts[i].accent);
        DrawTextW(hdc, acts[i].label, -1, &ar, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    // Content area header (exact Win11 typography)
    int cx0 = 274, cx1 = w - 34;
    SelectObject(hdc, g_App.titleFont);
    SetTextColor(hdc, RGB(255, 255, 255));
    RECT hdr = { cx0, 22, cx1, 60 };
    const wchar_t* pageTitle = (g_App.activeTab == 0) ? L"Appearance"
                             : (g_App.activeTab == 1) ? L"Motion & Effects"
                             : L"Badges & System";
    DrawTextW(hdc, pageTitle, -1, &hdr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, g_App.uiFont);
    if (g_App.activeTab == 0)
    {
        // Card 1: Live Cursor Preview
        RECT prevCard = { cx0, 74, cx1, 206 };
        FillRoundBox(hdc, prevCard, 10, RGB(43, 43, 43), RGB(56, 56, 56), 1);
        RECT prevRc = { cx0 + 14, 88, cx1 - 14, 192 };
        DrawPreviewBox(hdc, prevRc);

        // Card 2: Material + Tint Presets
        RECT matCard = { cx0, 218, cx1, 356 };
        FillRoundBox(hdc, matCard, 10, RGB(43, 43, 43), RGB(56, 56, 56), 1);

        SelectObject(hdc, g_App.boldFont);
        SetTextColor(hdc, RGB(248, 248, 248));
        RECT ml = { cx0 + 20, 230, cx1 - 20, 252 };
        DrawTextW(hdc, L"Material", -1, &ml, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(hdc, g_App.uiFont);
        const wchar_t* matNames[4] = { L"Glass", L"Metal", L"Ink", L"Clay" };
        int mw = (cx1 - cx0 - 40 - 30) / 4;
        for (int i = 0; i < 4; ++i)
        {
            int id = IDC_BTN_GLASS + i;
            RECT br = { cx0 + 20 + i * (mw + 10), 256, cx0 + 20 + i * (mw + 10) + mw, 290 };
            g_UiHits.push_back({ br, id });
            bool sel = (g_App.material == i), hov = (g_HoverId == id);
            FillRoundBox(hdc, br, 8,
                         sel ? RGB(38, 66, 80) : (hov ? RGB(64, 64, 64) : RGB(52, 52, 52)),
                         sel ? RGB(96, 205, 255) : RGB(70, 70, 70), 1);
            SetTextColor(hdc, sel ? RGB(130, 218, 255) : RGB(238, 238, 238));
            DrawTextW(hdc, matNames[i], -1, &br, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }

        SetTextColor(hdc, RGB(175, 175, 175));
        RECT tl = { cx0 + 20, 298, cx1 - 20, 316 };
        DrawTextW(hdc, L"Tint Preset", -1, &tl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        int tw = (cx1 - cx0 - 40 - 32) / 5;
        for (int i = 0; i < 5; ++i)
        {
            int id = IDC_BTN_TINT0 + i;
            RECT tr = { cx0 + 20 + i * (tw + 8), 318, cx0 + 20 + i * (tw + 8) + tw, 346 };
            g_UiHits.push_back({ tr, id });
            bool sel = (g_App.tintPreset == i), hov = (g_HoverId == id);
            FillRoundBox(hdc, tr, 8,
                         sel ? RGB(38, 66, 80) : (hov ? RGB(64, 64, 64) : RGB(52, 52, 52)),
                         sel ? RGB(96, 205, 255) : RGB(70, 70, 70), 1);
            // Tiny color swatch dot
            const auto& tp = kTintPresets[i];
            HBRUSH sb = CreateSolidBrush(RGB(static_cast<int>(tp.r * 255), static_cast<int>(tp.g * 255), static_cast<int>(tp.b * 255)));
            HPEN sp = CreatePen(PS_NULL, 0, 0);
            HGDIOBJ prevB = SelectObject(hdc, sb), prevP = SelectObject(hdc, sp);
            Ellipse(hdc, tr.left + 10, (tr.top + tr.bottom) / 2 - 4, tr.left + 18, (tr.top + tr.bottom) / 2 + 4);
            SelectObject(hdc, prevB); SelectObject(hdc, prevP);
            DeleteObject(sb); DeleteObject(sp);

            SetTextColor(hdc, sel ? RGB(130, 218, 255) : RGB(228, 228, 228));
            RECT ttr = { tr.left + 22, tr.top, tr.right - 4, tr.bottom };
            DrawTextW(hdc, tp.name, -1, &ttr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }

        // Card 3: Sliders
        RECT sldCard = { cx0, 368, cx1, 558 };
        FillRoundBox(hdc, sldCard, 10, RGB(43, 43, 43), RGB(56, 56, 56), 1);
        int sizePct = static_cast<int>(std::lround(g_App.userScale * 100.0f));
        int refPct  = static_cast<int>(std::lround(g_App.refractStrength / 0.045f * 100.0f));
        int blurPct = static_cast<int>(std::lround(g_App.frostedBlur * 100.0f));
        DrawFluentSlider(hdc, { cx0 + 22, 384, cx1 - 22, 434 }, L"Cursor size",      sizePct, IDC_SLD_SIZE);
        DrawFluentSlider(hdc, { cx0 + 22, 442, cx1 - 22, 492 }, L"Glass refraction", refPct,  IDC_SLD_REFRACT);
        DrawFluentSlider(hdc, { cx0 + 22, 500, cx1 - 22, 550 }, L"Frosted blur",     blurPct, IDC_SLD_BLUR);
    }
    else
    {
        const ToggleRow* rows = (g_App.activeTab == 1) ? kMotionRows : kSystemRows;
        int y = 76;
        for (int i = 0; i < 7; ++i)
        {
            RECT card = { cx0, y, cx1, y + 64 };
            g_UiHits.push_back({ card, rows[i].id });
            bool hov = (g_HoverId == rows[i].id);
            FillRoundBox(hdc, card, 10, hov ? RGB(51, 51, 51) : RGB(43, 43, 43), RGB(56, 56, 56), 1);

            SetTextColor(hdc, RGB(210, 214, 222));
            RECT gr = { card.left + 14, card.top, card.left + 44, card.bottom };
            DrawTextW(hdc, rows[i].glyph, -1, &gr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            SelectObject(hdc, g_App.boldFont);
            SetTextColor(hdc, RGB(248, 248, 248));
            RECT tr = { card.left + 52, card.top + 11, card.right - 104, card.top + 34 };
            DrawTextW(hdc, rows[i].title, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            SelectObject(hdc, g_App.uiFont);
            SetTextColor(hdc, RGB(164, 164, 164));
            RECT dr = { card.left + 52, card.top + 33, card.right - 104, card.top + 54 };
            DrawTextW(hdc, rows[i].desc, -1, &dr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            DrawFluentToggle(hdc, card.right - 20, (card.top + card.bottom) / 2,
                             GetToggleValue(rows[i].id), hov);
            y += 70;
        }
    }

    SelectObject(hdc, of);
    BitBlt(targetDC, 0, 0, w, h, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(hdc);
}

static LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RenderSettingsUI(hwnd, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE:
    {
        POINT pt = { static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
        if (g_DragSldId != 0)
        {
            for (const auto& h : g_UiHits)
                if (h.id == g_DragSldId) { ApplySliderAtX(g_DragSldId, pt.x, h.rc); break; }
            return 0;
        }
        int newHover = 0;
        for (const auto& h : g_UiHits)
            if (PtInRect(&h.rc, pt)) { newHover = h.id; break; }
        if (newHover != g_HoverId)
        {
            g_HoverId = newHover;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);
        return 0;
    }

    case WM_MOUSELEAVE:
        if (g_HoverId != 0) { g_HoverId = 0; InvalidateRect(hwnd, nullptr, FALSE); }
        return 0;

    case WM_LBUTTONDOWN:
    {
        POINT pt = { static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
        for (const auto& h : g_UiHits)
        {
            if (!PtInRect(&h.rc, pt)) continue;
            int id = h.id;
            if (id == IDC_SLD_SIZE || id == IDC_SLD_REFRACT || id == IDC_SLD_BLUR)
            {
                g_DragSldId = id;
                SetCapture(hwnd);
                ApplySliderAtX(id, pt.x, h.rc);
                return 0;
            }
            if (id == IDC_NAV_APPEAR) g_App.activeTab = 0;
            else if (id == IDC_NAV_MOTION) g_App.activeTab = 1;
            else if (id == IDC_NAV_SYSTEM) g_App.activeTab = 2;
            else if (id >= IDC_BTN_GLASS && id <= IDC_BTN_CLAY) { g_App.material = id - IDC_BTN_GLASS; SaveSettings(); }
            else if (id >= IDC_BTN_TINT0 && id <= IDC_BTN_TINT4) { g_App.tintPreset = id - IDC_BTN_TINT0; SaveSettings(); }
            else if (id == IDC_BTN_EXPORT) ExportStaticCursors();
            else if (id == IDC_BTN_MUTE) ToggleMicMute();
            else if (id == IDC_BTN_EXIT) { g_App.running = false; DestroyWindow(g_App.hwnd); return 0; }
            else FlipToggle(id);

            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        return 0;
    }

    case WM_LBUTTONUP:
        if (g_DragSldId != 0)
        {
            g_DragSldId = 0;
            ReleaseCapture();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void OpenSettingsWindow()
{
    if (!g_App.settingsHwnd)
    {
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        const wchar_t* cls = L"GlassCursorSettingsClass";
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = SettingsWndProc;
        wc.hInstance = hInst;
        wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(kAppIconRes));
        wc.hIconSm = LoadIconW(hInst, MAKEINTRESOURCEW(kAppIconRes));
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = cls;
        RegisterClassExW(&wc);

        DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        RECT wr = { 0, 0, 880, 600 };
        AdjustWindowRectEx(&wr, style, FALSE, 0);

        g_App.settingsHwnd = CreateWindowExW(
            0, cls, L"GlassCursor Settings", style,
            CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
            nullptr, nullptr, hInst, nullptr);

        BOOL dark = TRUE;
        DwmSetWindowAttribute(g_App.settingsHwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        DWORD corner = DWMWCP_ROUND;
        DwmSetWindowAttribute(g_App.settingsHwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    }

    SyncSettingsUI();
    ShowWindow(g_App.settingsHwnd, SW_SHOW);
    SetForegroundWindow(g_App.settingsHwnd);
    SetWindowPos(g_App.hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

// ---------------------------------------------------------------------------
// Tray Icon & Menu
// ---------------------------------------------------------------------------
static void ShowTrayMenu()
{
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    AppendMenuW(menu, MF_STRING, IDM_OPEN_SETTINGS, L"Settings... (Ctrl+Alt+,)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (g_App.material == 0 ? MF_CHECKED : 0), IDM_MAT_GLASS, L"Glass (Refractive)");
    AppendMenuW(menu, MF_STRING | (g_App.material == 1 ? MF_CHECKED : 0), IDM_MAT_METAL, L"Metal");
    AppendMenuW(menu, MF_STRING | (g_App.material == 2 ? MF_CHECKED : 0), IDM_MAT_INK,   L"Ink");
    AppendMenuW(menu, MF_STRING | (g_App.material == 3 ? MF_CHECKED : 0), IDM_MAT_CLAY,  L"Clay");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    HMENU sizeMenu = CreatePopupMenu();
    AppendMenuW(sizeMenu, MF_STRING | (std::abs(g_App.userScale - 0.50f) < 0.05f ? MF_CHECKED : 0), IDM_SIZE_50,  L"50%");
    AppendMenuW(sizeMenu, MF_STRING | (std::abs(g_App.userScale - 0.75f) < 0.05f ? MF_CHECKED : 0), IDM_SIZE_75,  L"75%");
    AppendMenuW(sizeMenu, MF_STRING | (std::abs(g_App.userScale - 1.00f) < 0.05f ? MF_CHECKED : 0), IDM_SIZE_100, L"100%");
    AppendMenuW(sizeMenu, MF_STRING | (std::abs(g_App.userScale - 1.25f) < 0.05f ? MF_CHECKED : 0), IDM_SIZE_125, L"125%");
    AppendMenuW(sizeMenu, MF_STRING | (std::abs(g_App.userScale - 1.50f) < 0.05f ? MF_CHECKED : 0), IDM_SIZE_150, L"150%");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sizeMenu), L"Size");

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (g_App.trailOn ? MF_CHECKED : 0),        IDM_TOGGLE_TRAIL,     L"Motion trail glow");
    AppendMenuW(menu, MF_STRING | (g_App.autoHideTyping ? MF_CHECKED : 0), IDM_TOGGLE_TYPING,    L"Auto-hide while typing");
    AppendMenuW(menu, MF_STRING | (g_App.spotlightOn ? MF_CHECKED : 0),    IDM_TOGGLE_SPOTLIGHT, L"Spotlight mode (Ctrl+Alt+L)");
    AppendMenuW(menu, MF_STRING | (g_App.hideSysCur ? MF_CHECKED : 0),     IDM_TOGGLE_HIDESYS,   L"Hide system cursor (Ctrl+Alt+H)");
    AppendMenuW(menu, MF_STRING | (IsStartupEnabled() ? MF_CHECKED : 0),   IDM_TOGGLE_STARTUP,   L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXPORT_CURS, L"Export static .cur files...");
    AppendMenuW(menu, MF_STRING, IDM_EXIT,        L"Exit (restore cursor)");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(g_App.hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, g_App.hwnd, nullptr);
    DestroyMenu(menu);
}

static void AddTrayIcon()
{
    g_App.nid.cbSize = sizeof(g_App.nid);
    g_App.nid.hWnd = g_App.hwnd;
    g_App.nid.uID = kTrayIconId;
    g_App.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_App.nid.uCallbackMessage = kTrayMsg;
    g_App.nid.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kAppIconRes));
    wcscpy_s(g_App.nid.szTip, L"GlassCursor v7 — click for settings");
    Shell_NotifyIconW(NIM_ADD, &g_App.nid);
}

static void RemoveTrayIcon() { Shell_NotifyIconW(NIM_DELETE, &g_App.nid); }

// ---------------------------------------------------------------------------
// Overlay Window Proc
// ---------------------------------------------------------------------------
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_TIMER:
        if (wp == kModalTimerId && g_App.running)
        {
            double now = NowSeconds();
            float dt = static_cast<float>(std::clamp(now - g_App.lastTickTime, 0.001, 0.1));
            g_App.lastTickTime = now;
            POINT cursor{};
            GetCursorPos(&cursor);
            bool active = true;
            RenderFrame(now, dt, cursor, active);
        }
        return 0;

    case kTrayMsg:
        if (lp == WM_LBUTTONDBLCLK) OpenSettingsWindow();
        else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU || lp == WM_LBUTTONUP) ShowTrayMenu();
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wp))
        {
        case IDM_OPEN_SETTINGS:    OpenSettingsWindow(); return 0;
        case IDM_MAT_GLASS:        g_App.material = 0; break;
        case IDM_MAT_METAL:        g_App.material = 1; break;
        case IDM_MAT_INK:          g_App.material = 2; break;
        case IDM_MAT_CLAY:         g_App.material = 3; break;
        case IDM_SIZE_50:          g_App.userScale = 0.50f; break;
        case IDM_SIZE_75:          g_App.userScale = 0.75f; break;
        case IDM_SIZE_100:         g_App.userScale = 1.00f; break;
        case IDM_SIZE_125:         g_App.userScale = 1.25f; break;
        case IDM_SIZE_150:         g_App.userScale = 1.50f; break;
        case IDM_TOGGLE_TRAIL:     g_App.trailOn        = !g_App.trailOn; break;
        case IDM_TOGGLE_TYPING:    g_App.autoHideTyping = !g_App.autoHideTyping; break;
        case IDM_TOGGLE_SPOTLIGHT: g_App.spotlightOn    = !g_App.spotlightOn; break;
        case IDM_TOGGLE_HIDESYS:
            g_App.hideSysCur = !g_App.hideSysCur;
            if (g_App.hideSysCur) HideSystemCursors();
            else RestoreSystemCursors();
            break;
        case IDM_TOGGLE_STARTUP: SetStartupEnabled(!IsStartupEnabled()); break;
        case IDM_EXPORT_CURS:    ExportStaticCursors(); return 0;
        case IDM_EXIT:           g_App.running = false; DestroyWindow(hwnd); return 0;
        }
        SaveSettings();
        SyncSettingsUI();
        return 0;

    case WM_HOTKEY:
        switch (static_cast<int>(wp))
        {
        case HK_GLASS:     g_App.material = 0; break;
        case HK_METAL:     g_App.material = 1; break;
        case HK_INK:       g_App.material = 2; break;
        case HK_CLAY:      g_App.material = 3; break;
        case HK_SEARCH:    g_App.searchAnimOn = !g_App.searchAnimOn; break;
        case HK_MUTE:      ToggleMicMute(); return 0;
        case HK_SETTINGS:  OpenSettingsWindow(); return 0;
        case HK_SPOTLIGHT: g_App.spotlightOn = !g_App.spotlightOn; break;
        case HK_HIDESYS:
            g_App.hideSysCur = !g_App.hideSysCur;
            if (g_App.hideSysCur) HideSystemCursors();
            else RestoreSystemCursors();
            break;
        case HK_QUIT: g_App.running = false; DestroyWindow(hwnd); return 0;
        }
        SaveSettings();
        SyncSettingsUI();
        return 0;

    case WM_QUERYENDSESSION: RestoreSystemCursors(); return TRUE;
    case WM_ENDSESSION:      RestoreSystemCursors(); return 0;
    case WM_DESTROY:
        SaveSettings();
        RestoreSystemCursors();
        RemoveTrayIcon();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------------------
// Entry Point
// ---------------------------------------------------------------------------
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int)
{
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\GlassCursorSingleInstanceMutex");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(mutex); return 0; }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);
    SetUnhandledExceptionFilter(CrashFilter);
    std::atexit(OnAtExit);

    LoadSettings();

    g_App.darkBrush    = CreateSolidBrush(RGB(31, 35, 44));
    g_App.sidebarBrush = CreateSolidBrush(RGB(22, 25, 32));
    g_App.cardBrush    = CreateSolidBrush(RGB(41, 46, 58));
    g_App.uiFont       = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_App.boldFont     = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_App.titleFont    = CreateFontW(-24, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(kAppIconRes));
    wc.hIconSm = LoadIconW(hInst, MAKEINTRESOURCEW(kAppIconRes));
    wc.lpszClassName = L"GlassCursorOverlayClass";
    if (!RegisterClassExW(&wc)) return 1;

    DWORD exStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT | WS_EX_LAYERED |
                    WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;

    g_App.hwnd = CreateWindowExW(exStyle, L"GlassCursorOverlayClass", L"GlassCursor", WS_POPUP,
                                 0, 0, kOverlayW, kOverlayH, nullptr, nullptr, hInst, nullptr);
    if (!g_App.hwnd) return 1;

    SetWindowDisplayAffinity(g_App.hwnd, WDA_EXCLUDEFROMCAPTURE);

    if (!InitD3DAndDComp())
    {
        MessageBoxW(nullptr, L"Failed to initialize Direct3D 11 / DirectComposition.", L"GlassCursor", MB_ICONERROR);
        return 1;
    }

    POINT initPt{};
    GetCursorPos(&initPt);
    InitDesktopDuplicationForPoint(initPt);
    InitMicEndpoint();

    g_App.kbHook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, hInst, 0);

    RegisterHotKey(g_App.hwnd, HK_GLASS,     MOD_CONTROL | MOD_ALT, '1');
    RegisterHotKey(g_App.hwnd, HK_METAL,     MOD_CONTROL | MOD_ALT, '2');
    RegisterHotKey(g_App.hwnd, HK_INK,       MOD_CONTROL | MOD_ALT, '3');
    RegisterHotKey(g_App.hwnd, HK_CLAY,      MOD_CONTROL | MOD_ALT, '4');
    RegisterHotKey(g_App.hwnd, HK_SEARCH,    MOD_CONTROL | MOD_ALT, 'S');
    RegisterHotKey(g_App.hwnd, HK_MUTE,      MOD_CONTROL | MOD_ALT, 'M');
    RegisterHotKey(g_App.hwnd, HK_SETTINGS,  MOD_CONTROL | MOD_ALT, VK_OEM_COMMA);
    RegisterHotKey(g_App.hwnd, HK_HIDESYS,   MOD_CONTROL | MOD_ALT, 'H');
    RegisterHotKey(g_App.hwnd, HK_SPOTLIGHT, MOD_CONTROL | MOD_ALT, 'L');
    RegisterHotKey(g_App.hwnd, HK_QUIT,      MOD_CONTROL | MOD_ALT, 'Q');

    AddTrayIcon();
    ShowWindow(g_App.hwnd, SW_SHOWNOACTIVATE);

    g_App.lastCursor   = initPt;
    g_App.lastMoveTime = NowSeconds();
    for (int i = 0; i < kTrailCount; ++i) g_App.trailPts[i] = initPt;
    SnapshotSystemCursorHandles();

    if (g_App.hideSysCur) HideSystemCursors();

    double prevTime = NowSeconds();
    g_App.lastTickTime = prevTime;
    SetTimer(g_App.hwnd, kModalTimerId, 16, nullptr);

    MSG msg{};
    while (g_App.running)
    {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT) { g_App.running = false; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!g_App.running) break;

        double now = NowSeconds();
        float dt = static_cast<float>(std::clamp(now - prevTime, 0.001, 0.1));
        prevTime = now;
        g_App.lastTickTime = now;

        POINT cursor{};
        GetCursorPos(&cursor);
        bool isActive = true;
        RenderFrame(now, dt, cursor, isActive);
        if (!isActive) Sleep(40);
    }

    KillTimer(g_App.hwnd, kModalTimerId);
    if (g_App.kbHook) UnhookWindowsHookEx(g_App.kbHook);
    RestoreSystemCursors();
    for (int id = HK_GLASS; id <= HK_QUIT; ++id) UnregisterHotKey(g_App.hwnd, id);
    if (g_App.spotlightHwnd) DestroyWindow(g_App.spotlightHwnd);
    if (g_App.darkBrush)    DeleteObject(g_App.darkBrush);
    if (g_App.sidebarBrush) DeleteObject(g_App.sidebarBrush);
    if (g_App.cardBrush)    DeleteObject(g_App.cardBrush);
    if (g_App.uiFont)       DeleteObject(g_App.uiFont);
    if (g_App.boldFont)     DeleteObject(g_App.boldFont);
    if (g_App.titleFont)    DeleteObject(g_App.titleFont);
    CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return 0;
}
