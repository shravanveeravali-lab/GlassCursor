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
static constexpr int   kOverlayW    = 300;
static constexpr int   kOverlayH    = 240;
static constexpr float kHotspotX    = 68.0f;
static constexpr float kHotspotY    = 68.0f;
static constexpr int   kBadgeW      = 108;
static constexpr int   kBadgeH      = 32;
static constexpr UINT  kTrayMsg       = WM_APP + 1;
static constexpr UINT  kTrayIconId    = 1;
static constexpr UINT_PTR kModalTimerId = 42;
static constexpr int   kAppIconRes    = 101;

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

enum MenuId : UINT
{
    IDM_OPEN_SETTINGS   = 1000,
    IDM_MAT_GLASS       = 1001,
    IDM_MAT_METAL       = 1002,
    IDM_MAT_INK         = 1003,
    IDM_MAT_CLAY        = 1004,
    IDM_TOGGLE_REFRACT  = 1010,
    IDM_TOGGLE_BREATHE  = 1011,
    IDM_TOGGLE_SEARCH   = 1012,
    IDM_TOGGLE_BADGE    = 1013,
    IDM_TOGGLE_CAPSBADGE= 1014,
    IDM_TOGGLE_FADEVID  = 1015,
    IDM_TOGGLE_RIPPLE   = 1016,
    IDM_TOGGLE_HIDESYS  = 1017,
    IDM_TOGGLE_STARTUP  = 1018,
    IDM_TOGGLE_MIC      = 1019,
    IDM_SIZE_50         = 1020,
    IDM_SIZE_75         = 1021,
    IDM_SIZE_100        = 1022,
    IDM_SIZE_125        = 1023,
    IDM_SIZE_150        = 1024,
    IDM_EXPORT_CURS     = 1030,
    IDM_EXIT            = 1099,
};

enum SettingsCtrlId : int
{
    IDC_BTN_GLASS     = 2001,
    IDC_BTN_METAL     = 2002,
    IDC_BTN_INK       = 2003,
    IDC_BTN_CLAY      = 2004,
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
    IDC_CHK_MUTEBADGE = 2024,
    IDC_CHK_CAPSBADGE = 2025,
    IDC_CHK_FADEVID   = 2026,
    IDC_CHK_HIDESYS   = 2027,
    IDC_CHK_STARTUP   = 2028,
    IDC_BTN_EXPORT    = 2030,
    IDC_BTN_MUTE      = 2031,
    IDC_BTN_EXIT      = 2032,
};

enum HotkeyId : int
{
    HK_GLASS    = 1,
    HK_METAL    = 2,
    HK_INK      = 3,
    HK_CLAY     = 4,
    HK_SEARCH   = 5,
    HK_MUTE     = 6,
    HK_SETTINGS = 7,
    HK_HIDESYS  = 8,
    HK_QUIT     = 9,
};

static const wchar_t* kStartupRegPath = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* kStartupRegName = L"GlassCursor";

// ---------------------------------------------------------------------------
// Shader constant buffer (must match shader.h exactly: 112 bytes)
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
    int   searchAnim;
    float opacity;
    float clickRipple;
    int   showBadge;
    float pad0;
    float badgeOriginUV[2];
    float badgeSizeUV[2];
    float pad1[2];
};

// ---------------------------------------------------------------------------
// Global App State
// ---------------------------------------------------------------------------
struct AppState
{
    HWND hwnd         = nullptr;
    HWND settingsHwnd = nullptr;
    bool running      = true;

    // User settings (persisted in %APPDATA%\GlassCursor\settings.ini)
    int   material        = 0;     // 0=Glass, 1=Metal, 2=Ink, 3=Clay
    bool  refractionOn    = true;
    float refractStrength = 0.018f;// 0.0 .. 0.045
    float frostedBlur     = 0.0f;  // 0.0 .. 1.0
    bool  breatheOn       = true;
    bool  rippleOn        = true;
    bool  searchAnimOn    = true;
    bool  mutedBadgeOn    = true;
    bool  lockBadgesOn    = true;  // Caps Lock / Num Lock pill
    bool  fadeVideoOn     = true;
    bool  hideSysCur      = true;
    float userScale       = 1.0f;  // 0.4 .. 2.0

    bool sysCurHidden     = false;

    // Motion / click ripple state
    POINT  lastCursor     = { 0, 0 };
    double lastMoveTime   = 0.0;
    float  smoothVx       = 0.0f;
    float  smoothVy       = 0.0f;
    float  smoothTiltX    = 0.0f;
    float  smoothTiltY    = 0.0f;
    float  clickSquish    = 1.0f;
    float  rippleProgress = 0.0f;
    bool   prevBtnDown    = false;
    float  opacity        = 1.0f;
    int    currentShape   = 0;

    // Cached system cursor handles for shape detection
    HCURSOR hCurHand     = nullptr;
    HCURSOR hCurIBeam    = nullptr;
    HCURSOR hCurWait     = nullptr;
    HCURSOR hCurAppStart = nullptr;
    HCURSOR hCurSizeWE   = nullptr;
    HCURSOR hCurSizeNS   = nullptr;
    HCURSOR hCurSizeNWSE = nullptr;
    HCURSOR hCurSizeNESW = nullptr;
    HCURSOR hCurCross    = nullptr;
    HCURSOR hCurSizeAll  = nullptr;

    // Badges (toast-style: pop briefly on state change, then auto-hide)
    bool   isMicMuted    = false;
    bool   prevMicMuted  = false;
    bool   prevCapsOn    = false;
    bool   prevNumOn     = false;
    bool   badgesInited  = false;
    double lastMuteCheck = -1.0;
    bool   isInModalLoop = false;
    double lastTickTime  = 0.0;
    int    activeBadgeId = 0;    // 0=none, 1=Muted, 2=CAPS, 3=NUM
    double badgeShowUntil = 0.0; // monotonic timestamp when toast hides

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
    UINT   bgTexW = 0;
    UINT   bgTexH = 0;
    bool   hasBgFrame = false;
    int    desktopLeft = 0;
    int    desktopTop  = 0;
    int    desktopW    = 1920;
    int    desktopH    = 1080;
    int    activeOutputIdx = -1;
    double lastDuplRetry   = 0.0;

    // Badge textures
    ComPtr<ID3D11ShaderResourceView> badgeSrvMuted;
    ComPtr<ID3D11ShaderResourceView> badgeSrvCaps;
    ComPtr<ID3D11ShaderResourceView> badgeSrvNum;

    // Core Audio mic endpoint
    ComPtr<IAudioEndpointVolume> micVolume;

    NOTIFYICONDATAW nid{};
    HBRUSH darkBrush = nullptr;
    HFONT  uiFont    = nullptr;
    HFONT  boldFont  = nullptr;
};

static AppState g_App;

// ---------------------------------------------------------------------------
// Settings Persistence (%APPDATA%\GlassCursor\settings.ini)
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
    auto writeInt = [&](const wchar_t* k, int v) {
        WritePrivateProfileStringW(L"Settings", k, std::to_wstring(v).c_str(), path.c_str());
    };
    writeInt(L"Material",        g_App.material);
    writeInt(L"ScalePct",        static_cast<int>(std::lround(g_App.userScale * 100.0f)));
    writeInt(L"RefractionOn",    g_App.refractionOn ? 1 : 0);
    writeInt(L"RefractStrength", static_cast<int>(std::lround(g_App.refractStrength / 0.045f * 100.0f)));
    writeInt(L"FrostedBlur",     static_cast<int>(std::lround(g_App.frostedBlur * 100.0f)));
    writeInt(L"BreatheOn",       g_App.breatheOn ? 1 : 0);
    writeInt(L"RippleOn",        g_App.rippleOn ? 1 : 0);
    writeInt(L"SearchAnimOn",    g_App.searchAnimOn ? 1 : 0);
    writeInt(L"MutedBadgeOn",    g_App.mutedBadgeOn ? 1 : 0);
    writeInt(L"LockBadgesOn",    g_App.lockBadgesOn ? 1 : 0);
    writeInt(L"FadeVideoOn",     g_App.fadeVideoOn ? 1 : 0);
    writeInt(L"HideSysCur",      g_App.hideSysCur ? 1 : 0);
}

static void LoadSettings()
{
    std::wstring path = GetSettingsPath();
    auto readInt = [&](const wchar_t* k, int defVal) {
        return static_cast<int>(GetPrivateProfileIntW(L"Settings", k, defVal, path.c_str()));
    };
    g_App.material        = std::clamp(readInt(L"Material", 0), 0, 3);
    g_App.userScale       = std::clamp(readInt(L"ScalePct", 100), 40, 200) / 100.0f;
    g_App.refractionOn    = readInt(L"RefractionOn", 1) != 0;
    g_App.refractStrength = std::clamp(readInt(L"RefractStrength", 40), 0, 100) / 100.0f * 0.045f;
    g_App.frostedBlur     = std::clamp(readInt(L"FrostedBlur", 0), 0, 100) / 100.0f;
    g_App.breatheOn       = readInt(L"BreatheOn", 1) != 0;
    g_App.rippleOn        = readInt(L"RippleOn", 1) != 0;
    g_App.searchAnimOn    = readInt(L"SearchAnimOn", 1) != 0;
    g_App.mutedBadgeOn    = readInt(L"MutedBadgeOn", 1) != 0;
    g_App.lockBadgesOn    = readInt(L"LockBadgesOn", 1) != 0;
    g_App.fadeVideoOn     = readInt(L"FadeVideoOn", 1) != 0;
    g_App.hideSysCur      = readInt(L"HideSysCur", 1) != 0;
}

// ---------------------------------------------------------------------------
// System cursor hide / restore + shape handles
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
    if (g_App.sysCurHidden)
        return;
    BYTE andMask = 0xFF, xorMask = 0x00;
    for (DWORD id : kSystemCursorIds)
    {
        HCURSOR blank = CreateCursor(GetModuleHandleW(nullptr), 0, 0, 1, 1, &andMask, &xorMask);
        if (blank)
            SetSystemCursor(blank, id);
    }
    g_App.sysCurHidden = true;
    SnapshotSystemCursorHandles();
}

static int DetectCursorShape()
{
    CURSORINFO ci{};
    ci.cbSize = sizeof(ci);
    if (!GetCursorInfo(&ci) || !ci.hCursor)
        return 0;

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

static LONG WINAPI CrashFilter(EXCEPTION_POINTERS*)
{
    RestoreSystemCursors();
    return EXCEPTION_CONTINUE_SEARCH;
}

static void OnAtExit()
{
    RestoreSystemCursors();
}

// ---------------------------------------------------------------------------
// Windows Startup Registry Toggle (HKCU, no admin required)
// ---------------------------------------------------------------------------
static bool IsStartupEnabled()
{
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kStartupRegPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return false;
    wchar_t buf[MAX_PATH * 2]{};
    DWORD size = sizeof(buf), type = 0;
    bool exists = (RegQueryValueExW(hKey, kStartupRegName, nullptr, &type,
                                    reinterpret_cast<BYTE*>(buf), &size) == ERROR_SUCCESS);
    RegCloseKey(hKey);
    return exists;
}

static void SetStartupEnabled(bool enable)
{
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kStartupRegPath, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS)
        return;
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
// Fullscreen detection (Fade during videos)
// ---------------------------------------------------------------------------
static bool IsForegroundFullscreen()
{
    HWND fg = GetForegroundWindow();
    if (!fg || fg == g_App.hwnd || fg == g_App.settingsHwnd ||
        fg == GetDesktopWindow() || fg == GetShellWindow())
        return false;

    RECT r{};
    if (!GetWindowRect(fg, &r))
        return false;

    HMONITOR mon = MonitorFromWindow(fg, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi))
        return false;

    return (r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top &&
            r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom);
}

// ---------------------------------------------------------------------------
// Core Audio Microphone Mute Status + Toggle
// ---------------------------------------------------------------------------
static void InitMicEndpoint()
{
    g_App.micVolume.Reset();
    ComPtr<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&enumerator))))
        return;
    ComPtr<IMMDevice> micDevice;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(eCapture, eCommunications, &micDevice)))
        if (FAILED(enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &micDevice)))
            return;
    micDevice->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                        reinterpret_cast<void**>(g_App.micVolume.GetAddressOf()));
}

static void ToggleMicMute()
{
    if (!g_App.micVolume)
        InitMicEndpoint();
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
        if (!g_App.micVolume)
            InitMicEndpoint();
        if (g_App.micVolume)
        {
            BOOL muted = FALSE;
            if (SUCCEEDED(g_App.micVolume->GetMute(&muted)))
                g_App.isMicMuted = (muted != FALSE);
            else
                g_App.micVolume.Reset();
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

    // Trigger a brief 2.2s toast only when a state actually turns ON (or changes)
    if (g_App.mutedBadgeOn && g_App.isMicMuted != g_App.prevMicMuted)
    {
        g_App.prevMicMuted = g_App.isMicMuted;
        if (g_App.isMicMuted)
        {
            g_App.activeBadgeId  = 1; // Muted
            g_App.badgeShowUntil = now + 2.2;
        }
        else if (g_App.activeBadgeId == 1)
        {
            g_App.badgeShowUntil = now;
        }
    }
    else
    {
        g_App.prevMicMuted = g_App.isMicMuted;
    }

    if (g_App.lockBadgesOn && capsOn != g_App.prevCapsOn)
    {
        g_App.prevCapsOn = capsOn;
        if (capsOn)
        {
            g_App.activeBadgeId  = 2; // CAPS
            g_App.badgeShowUntil = now + 1.8;
        }
        else if (g_App.activeBadgeId == 2)
        {
            g_App.badgeShowUntil = now;
        }
    }
    else
    {
        g_App.prevCapsOn = capsOn;
    }

    if (g_App.lockBadgesOn && numOn != g_App.prevNumOn)
    {
        g_App.prevNumOn = numOn;
        if (numOn)
        {
            g_App.activeBadgeId  = 3; // NUM
            g_App.badgeShowUntil = now + 1.8;
        }
        else if (g_App.activeBadgeId == 3)
        {
            g_App.badgeShowUntil = now;
        }
    }
    else
    {
        g_App.prevNumOn = numOn;
    }

    if (g_App.activeBadgeId != 0 && now >= g_App.badgeShowUntil)
    {
        g_App.activeBadgeId = 0;
    }
}

// ---------------------------------------------------------------------------
// Crisp GDI pill badge texture generator
// ---------------------------------------------------------------------------
static ComPtr<ID3D11ShaderResourceView> CreateBadgeTexture(const wchar_t* label,
                                                            float dotR, float dotG, float dotB)
{
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = kBadgeW;
    bmi.bmiHeader.biHeight      = -kBadgeH;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC memDC = CreateCompatibleDC(nullptr);
    HBITMAP hBmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hBmp || !bits)
    {
        if (hBmp) DeleteObject(hBmp);
        DeleteDC(memDC);
        return nullptr;
    }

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
                r = std::clamp(0.86f + fresnel * 0.14f + spec * 0.9f, 0.0f, 1.0f);
                g = std::clamp(0.91f + fresnel * 0.09f + spec * 0.9f, 0.0f, 1.0f);
                b = std::clamp(0.96f + fresnel * 0.04f + spec * 0.9f, 0.0f, 1.0f);
                a = 0.42f + 0.48f * fresnel + 0.30f * spec;
            }
            else if (material == 1)
            {
                float t = std::clamp(0.5f - 0.5f * ny + 0.25f * nx, 0.0f, 1.0f);
                r = std::clamp(0.32f + 0.62f * t + spec * 0.9f + fresnel * 0.25f, 0.0f, 1.0f);
                g = std::clamp(0.34f + 0.62f * t + spec * 0.9f + fresnel * 0.25f, 0.0f, 1.0f);
                b = std::clamp(0.38f + 0.60f * t + spec * 0.9f + fresnel * 0.25f, 0.0f, 1.0f);
            }
            else if (material == 2)
            {
                float rim = 1.0f - std::clamp((-d - 0.015f) / 0.04f, 0.0f, 1.0f);
                r = std::clamp(0.08f + ndl * 0.08f + rim * 0.72f + spec * 0.18f, 0.0f, 1.0f);
                g = std::clamp(0.09f + ndl * 0.08f + rim * 0.74f + spec * 0.18f, 0.0f, 1.0f);
                b = std::clamp(0.11f + ndl * 0.08f + rim * 0.78f + spec * 0.18f, 0.0f, 1.0f);
            }
            else
            {
                float wrap = std::clamp((ndl + 0.45f) / 1.45f, 0.0f, 1.0f);
                r = std::clamp(0.94f * (0.58f + 0.52f * wrap) + fresnel * 0.12f, 0.0f, 1.0f);
                g = std::clamp(0.63f * (0.58f + 0.52f * wrap) + fresnel * 0.10f, 0.0f, 1.0f);
                b = std::clamp(0.56f * (0.58f + 0.52f * wrap) + fresnel * 0.10f, 0.0f, 1.0f);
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
// Monotonic clock
// ---------------------------------------------------------------------------
static double NowSeconds()
{
    static auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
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

    g_App.badgeSrvMuted = CreateBadgeTexture(L"Muted", 225.0f,  65.0f,  68.0f);
    g_App.badgeSrvCaps  = CreateBadgeTexture(L"CAPS",  245.0f, 165.0f,  45.0f);
    g_App.badgeSrvNum   = CreateBadgeTexture(L"NUM",    65.0f, 165.0f, 245.0f);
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

    // Find monitor containing pt (fallback to output 0)
    int foundIdx = -1;
    ComPtr<IDXGIOutput> chosenOutput;
    DXGI_OUTPUT_DESC chosenDesc{};

    for (UINT i = 0; ; ++i)
    {
        ComPtr<IDXGIOutput> out;
        if (adapter->EnumOutputs(i, &out) == DXGI_ERROR_NOT_FOUND)
            break;
        DXGI_OUTPUT_DESC d{};
        if (SUCCEEDED(out->GetDesc(&d)))
        {
            if (i == 0 && !chosenOutput)
            {
                chosenOutput = out;
                chosenDesc = d;
                foundIdx = 0;
            }
            if (PtInRect(&d.DesktopCoordinates, pt))
            {
                chosenOutput = out;
                chosenDesc = d;
                foundIdx = static_cast<int>(i);
                break;
            }
        }
    }

    if (!chosenOutput)
        return false;

    if (g_App.dupl && g_App.activeOutputIdx == foundIdx)
        return true;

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
    if (g_App.bgTex && g_App.bgTexW == w && g_App.bgTexH == h)
        return;
    g_App.bgSrv.Reset();
    g_App.bgTex.Reset();

    D3D11_TEXTURE2D_DESC td{};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = fmt; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (SUCCEEDED(g_App.device->CreateTexture2D(&td, nullptr, &g_App.bgTex)))
    {
        g_App.device->CreateShaderResourceView(g_App.bgTex.Get(), nullptr, &g_App.bgSrv);
        g_App.bgTexW = w;
        g_App.bgTexH = h;
    }
}

static void UpdateDesktopFrame(double now, POINT cursor)
{
    if (!g_App.refractionOn || g_App.material != 0)
        return;

    // Switch duplication automatically if cursor moved to another monitor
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
        g_App.dupl.Reset();
        g_App.hasBgFrame = false;
        g_App.lastDuplRetry = now;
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
    }

    // Click detection (left / right mouse button)
    bool btnDown = ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) ||
                   ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);
    if (g_App.rippleOn && btnDown && !g_App.prevBtnDown)
    {
        g_App.rippleProgress = 0.002f;
        g_App.lastMoveTime   = now;
        g_App.opacity        = 1.0f;
    }
    g_App.prevBtnDown = btnDown;

    // Click squish spring
    float targetSquish = (g_App.rippleOn && btnDown) ? 0.88f : 1.0f;
    g_App.clickSquish += (targetSquish - g_App.clickSquish) * std::min(1.0f, dt * 22.0f);

    // Expanding ripple animation
    if (g_App.rippleProgress > 0.0f)
    {
        g_App.rippleProgress += dt * 2.6f;
        if (g_App.rippleProgress >= 1.0f)
            g_App.rippleProgress = 0.0f;
    }

    float idle = static_cast<float>(now - g_App.lastMoveTime);

    // Fade during videos
    if (g_App.fadeVideoOn && idle > 1.5f && IsForegroundFullscreen())
        g_App.opacity = std::max(0.0f, g_App.opacity - dt * 1.8f);
    else
        g_App.opacity = std::min(1.0f, g_App.opacity + dt * 5.0f);

    g_App.currentShape = DetectCursorShape();
    PollBadges(now);

    // Spring-smoothed 2D velocity tilt
    float vx = (dt > 0.0001f) ? (dx / dt) : 0.0f;
    float vy = (dt > 0.0001f) ? (dy / dt) : 0.0f;
    g_App.smoothVx += (vx - g_App.smoothVx) * std::min(1.0f, dt * 14.0f);
    g_App.smoothVy += (vy - g_App.smoothVy) * std::min(1.0f, dt * 14.0f);
    float targetTX = std::clamp(g_App.smoothVx * 0.00009f, -0.18f, 0.18f);
    float targetTY = std::clamp(g_App.smoothVy * 0.00008f, -0.25f, 0.25f);
    g_App.smoothTiltX += (targetTX - g_App.smoothTiltX) * std::min(1.0f, dt * 12.0f);
    g_App.smoothTiltY += (targetTY - g_App.smoothTiltY) * std::min(1.0f, dt * 12.0f);

    // Breathing
    float breathe = 1.0f;
    if (g_App.breatheOn && idle > 0.8f)
    {
        float ramp = std::min(1.0f, (idle - 0.8f) * 1.2f);
        breathe = 1.0f + 0.032f * ramp * std::sin(static_cast<float>(now) * 2.2f);
    }

    int winX = cursor.x - static_cast<int>(kHotspotX);
    int winY = cursor.y - static_cast<int>(kHotspotY);
    SetWindowPos(g_App.hwnd, HWND_TOPMOST, winX, winY, kOverlayW, kOverlayH,
                 SWP_NOACTIVATE | SWP_NOSIZE | SWP_SHOWWINDOW);
    // Keep overlay above newly opened Settings controls, menus, and popups
    if (g_App.settingsHwnd && IsWindowVisible(g_App.settingsHwnd))
        BringWindowToTop(g_App.hwnd);

    UpdateDesktopFrame(now, cursor);

    // Badge selection
    ID3D11ShaderResourceView* activeBadgeSrv = nullptr;
    if (g_App.activeBadgeId == 1)      activeBadgeSrv = g_App.badgeSrvMuted.Get();
    else if (g_App.activeBadgeId == 2) activeBadgeSrv = g_App.badgeSrvCaps.Get();
    else if (g_App.activeBadgeId == 3) activeBadgeSrv = g_App.badgeSrvNum.Get();

    float badgeX = kHotspotX + 54.0f * g_App.userScale;
    float badgeY = kHotspotY + 46.0f * g_App.userScale;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(g_App.ctx->Map(g_App.cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        auto* c = reinterpret_cast<ShaderConstants*>(mapped.pData);
        c->windowSize[0]    = static_cast<float>(kOverlayW);
        c->windowSize[1]    = static_cast<float>(kOverlayH);
        c->hotspotUV[0]     = kHotspotX / static_cast<float>(kOverlayW);
        c->hotspotUV[1]     = kHotspotY / static_cast<float>(kOverlayH);
        c->scale            = g_App.userScale * breathe * g_App.clickSquish;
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
        c->searchAnim       = g_App.searchAnimOn ? 1 : 0;
        c->opacity          = g_App.opacity;
        c->clickRipple      = g_App.rippleProgress;
        c->showBadge        = (activeBadgeSrv != nullptr) ? 1 : 0;
        c->pad0             = 0.0f;
        c->badgeOriginUV[0] = badgeX / static_cast<float>(kOverlayW);
        c->badgeOriginUV[1] = badgeY / static_cast<float>(kOverlayH);
        c->badgeSizeUV[0]   = static_cast<float>(kBadgeW) / static_cast<float>(kOverlayW);
        c->badgeSizeUV[1]   = static_cast<float>(kBadgeH) / static_cast<float>(kOverlayH);
        c->pad1[0] = c->pad1[1] = 0.0f;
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

    // Report whether we need high-rate rendering or can sleep lightly
    isActive = moved || btnDown || g_App.rippleProgress > 0.0f ||
               g_App.searchAnimOn || g_App.currentShape == 3 ||
               idle < 1.2f || (g_App.opacity > 0.01f && g_App.opacity < 0.99f) ||
               g_App.breatheOn;
}

// ---------------------------------------------------------------------------
// Dark-Glass Settings Window
// ---------------------------------------------------------------------------
static void SyncSettingsUI()
{
    if (!g_App.settingsHwnd) return;
    HWND h = g_App.settingsHwnd;

    CheckDlgButton(h, IDC_CHK_REFRACT,   g_App.refractionOn ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, IDC_CHK_BREATHE,   g_App.breatheOn    ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, IDC_CHK_RIPPLE,    g_App.rippleOn     ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, IDC_CHK_SEARCH,    g_App.searchAnimOn ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, IDC_CHK_MUTEBADGE, g_App.mutedBadgeOn ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, IDC_CHK_CAPSBADGE, g_App.lockBadgesOn ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, IDC_CHK_FADEVID,   g_App.fadeVideoOn  ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, IDC_CHK_HIDESYS,   g_App.hideSysCur   ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(h, IDC_CHK_STARTUP,   IsStartupEnabled() ? BST_CHECKED : BST_UNCHECKED);

    int sizePct = static_cast<int>(std::lround(g_App.userScale * 100.0f));
    SendDlgItemMessageW(h, IDC_SLD_SIZE, TBM_SETPOS, TRUE, sizePct);
    wchar_t buf[64]{};
    swprintf_s(buf, L"Size: %d%%", sizePct);
    SetDlgItemTextW(h, IDC_LBL_SIZE, buf);

    int refPct = static_cast<int>(std::lround(g_App.refractStrength / 0.045f * 100.0f));
    SendDlgItemMessageW(h, IDC_SLD_REFRACT, TBM_SETPOS, TRUE, refPct);
    swprintf_s(buf, L"Refraction: %d%%", refPct);
    SetDlgItemTextW(h, IDC_LBL_REFRACT, buf);

    int blurPct = static_cast<int>(std::lround(g_App.frostedBlur * 100.0f));
    SendDlgItemMessageW(h, IDC_SLD_BLUR, TBM_SETPOS, TRUE, blurPct);
    swprintf_s(buf, L"Frosted blur: %d%%", blurPct);
    SetDlgItemTextW(h, IDC_LBL_BLUR, buf);

    const wchar_t* matNames[4] = { L"Glass", L"Metal", L"Ink", L"Clay" };
    for (int i = 0; i < 4; ++i)
    {
        wchar_t label[32]{};
        swprintf_s(label, g_App.material == i ? L"[ %s ]" : L"%s", matNames[i]);
        SetDlgItemTextW(h, IDC_BTN_GLASS + i, label);
    }
}

static LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    {
        HDC hdc = reinterpret_cast<HDC>(wp);
        SetTextColor(hdc, RGB(236, 240, 248));
        SetBkColor(hdc, RGB(24, 27, 35));
        return reinterpret_cast<LRESULT>(g_App.darkBrush);
    }

    case WM_HSCROLL:
    {
        HWND ctrl = reinterpret_cast<HWND>(lp);
        int id = GetDlgCtrlID(ctrl);
        int pos = static_cast<int>(SendMessageW(ctrl, TBM_GETPOS, 0, 0));
        wchar_t buf[64]{};
        if (id == IDC_SLD_SIZE)
        {
            g_App.userScale = std::clamp(pos, 40, 200) / 100.0f;
            swprintf_s(buf, L"Size: %d%%", pos);
            SetDlgItemTextW(hwnd, IDC_LBL_SIZE, buf);
        }
        else if (id == IDC_SLD_REFRACT)
        {
            g_App.refractStrength = std::clamp(pos, 0, 100) / 100.0f * 0.045f;
            swprintf_s(buf, L"Refraction: %d%%", pos);
            SetDlgItemTextW(hwnd, IDC_LBL_REFRACT, buf);
        }
        else if (id == IDC_SLD_BLUR)
        {
            g_App.frostedBlur = std::clamp(pos, 0, 100) / 100.0f;
            swprintf_s(buf, L"Frosted blur: %d%%", pos);
            SetDlgItemTextW(hwnd, IDC_LBL_BLUR, buf);
        }
        SaveSettings();
        return 0;
    }

    case WM_COMMAND:
    {
        int id = LOWORD(wp);
        switch (id)
        {
        case IDC_BTN_GLASS: g_App.material = 0; break;
        case IDC_BTN_METAL: g_App.material = 1; break;
        case IDC_BTN_INK:   g_App.material = 2; break;
        case IDC_BTN_CLAY:  g_App.material = 3; break;
        case IDC_CHK_REFRACT:   g_App.refractionOn = (IsDlgButtonChecked(hwnd, id) == BST_CHECKED); break;
        case IDC_CHK_BREATHE:   g_App.breatheOn    = (IsDlgButtonChecked(hwnd, id) == BST_CHECKED); break;
        case IDC_CHK_RIPPLE:    g_App.rippleOn     = (IsDlgButtonChecked(hwnd, id) == BST_CHECKED); break;
        case IDC_CHK_SEARCH:    g_App.searchAnimOn = (IsDlgButtonChecked(hwnd, id) == BST_CHECKED); break;
        case IDC_CHK_MUTEBADGE: g_App.mutedBadgeOn = (IsDlgButtonChecked(hwnd, id) == BST_CHECKED); break;
        case IDC_CHK_CAPSBADGE: g_App.lockBadgesOn = (IsDlgButtonChecked(hwnd, id) == BST_CHECKED); break;
        case IDC_CHK_FADEVID:   g_App.fadeVideoOn  = (IsDlgButtonChecked(hwnd, id) == BST_CHECKED); break;
        case IDC_CHK_HIDESYS:
            g_App.hideSysCur = (IsDlgButtonChecked(hwnd, id) == BST_CHECKED);
            if (g_App.hideSysCur) HideSystemCursors();
            else RestoreSystemCursors();
            break;
        case IDC_CHK_STARTUP:
            SetStartupEnabled(IsDlgButtonChecked(hwnd, id) == BST_CHECKED);
            break;
        case IDC_BTN_EXPORT: ExportStaticCursors(); return 0;
        case IDC_BTN_MUTE:   ToggleMicMute();       return 0;
        case IDC_BTN_EXIT:
            g_App.running = false;
            DestroyWindow(g_App.hwnd);
            return 0;
        default: return 0;
        }
        SaveSettings();
        SyncSettingsUI();
        return 0;
    }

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
        wc.hbrBackground = g_App.darkBrush;
        wc.lpszClassName = cls;
        RegisterClassExW(&wc);

        g_App.settingsHwnd = CreateWindowExW(
            0, cls, L"GlassCursor Settings",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
            CW_USEDEFAULT, CW_USEDEFAULT, 396, 515,
            nullptr, nullptr, hInst, nullptr);

        BOOL dark = TRUE;
        DwmSetWindowAttribute(g_App.settingsHwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        DWORD corner = DWMWCP_ROUND;
        DwmSetWindowAttribute(g_App.settingsHwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

        auto mk = [&](const wchar_t* c, const wchar_t* txt, DWORD st, int x, int y, int w, int h, int id, HFONT f) {
            HWND cw = CreateWindowExW(0, c, txt, WS_CHILD | WS_VISIBLE | st, x, y, w, h,
                                      g_App.settingsHwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst, nullptr);
            if (f) SendMessageW(cw, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
            return cw;
        };

        mk(L"STATIC", L"Material", 0, 20, 16, 200, 20, -1, g_App.boldFont);
        mk(L"BUTTON", L"Glass", BS_PUSHBUTTON, 20, 40, 80, 32, IDC_BTN_GLASS, g_App.uiFont);
        mk(L"BUTTON", L"Metal", BS_PUSHBUTTON, 108, 40, 80, 32, IDC_BTN_METAL, g_App.uiFont);
        mk(L"BUTTON", L"Ink",   BS_PUSHBUTTON, 196, 40, 80, 32, IDC_BTN_INK,   g_App.uiFont);
        mk(L"BUTTON", L"Clay",  BS_PUSHBUTTON, 284, 40, 80, 32, IDC_BTN_CLAY,  g_App.uiFont);

        mk(L"STATIC", L"Size: 100%", 0, 20, 86, 200, 18, IDC_LBL_SIZE, g_App.uiFont);
        HWND sSize = mk(TRACKBAR_CLASSW, L"", TBS_AUTOTICKS | TBS_HORZ, 20, 104, 344, 28, IDC_SLD_SIZE, nullptr);
        SendMessageW(sSize, TBM_SETRANGE, TRUE, MAKELPARAM(40, 200));
        SendMessageW(sSize, TBM_SETTICFREQ, 20, 0);

        mk(L"STATIC", L"Refraction: 40%", 0, 20, 136, 200, 18, IDC_LBL_REFRACT, g_App.uiFont);
        HWND sRef = mk(TRACKBAR_CLASSW, L"", TBS_HORZ, 20, 154, 344, 26, IDC_SLD_REFRACT, nullptr);
        SendMessageW(sRef, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));

        mk(L"STATIC", L"Frosted blur: 0%", 0, 20, 184, 200, 18, IDC_LBL_BLUR, g_App.uiFont);
        HWND sBlur = mk(TRACKBAR_CLASSW, L"", TBS_HORZ, 20, 202, 344, 26, IDC_SLD_BLUR, nullptr);
        SendMessageW(sBlur, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));

        int y = 240;
        mk(L"BUTTON", L"Bend what is behind (Glass)",   BS_AUTOCHECKBOX, 22, y, 320, 22, IDC_CHK_REFRACT,   g_App.uiFont); y += 24;
        mk(L"BUTTON", L"Breathe when still",            BS_AUTOCHECKBOX, 22, y, 320, 22, IDC_CHK_BREATHE,   g_App.uiFont); y += 24;
        mk(L"BUTTON", L"Click squish && ripple",        BS_AUTOCHECKBOX, 22, y, 320, 22, IDC_CHK_RIPPLE,    g_App.uiFont); y += 24;
        mk(L"BUTTON", L"Search/loading ring (when busy)", BS_AUTOCHECKBOX, 22, y, 320, 22, IDC_CHK_SEARCH,    g_App.uiFont); y += 24;
        mk(L"BUTTON", L"Muted badge (mic status)",      BS_AUTOCHECKBOX, 22, y, 320, 22, IDC_CHK_MUTEBADGE, g_App.uiFont); y += 24;
        mk(L"BUTTON", L"CAPS / NUM lock badges",        BS_AUTOCHECKBOX, 22, y, 320, 22, IDC_CHK_CAPSBADGE, g_App.uiFont); y += 24;
        mk(L"BUTTON", L"Fade during fullscreen videos", BS_AUTOCHECKBOX, 22, y, 320, 22, IDC_CHK_FADEVID,   g_App.uiFont); y += 24;
        mk(L"BUTTON", L"Hide system cursor",            BS_AUTOCHECKBOX, 22, y, 320, 22, IDC_CHK_HIDESYS,   g_App.uiFont); y += 24;
        mk(L"BUTTON", L"Start with Windows",            BS_AUTOCHECKBOX, 22, y, 320, 22, IDC_CHK_STARTUP,   g_App.uiFont);

        mk(L"BUTTON", L"Export .cur",  BS_PUSHBUTTON, 20, 434, 110, 30, IDC_BTN_EXPORT, g_App.uiFont);
        mk(L"BUTTON", L"Toggle Mute",  BS_PUSHBUTTON, 138, 434, 110, 30, IDC_BTN_MUTE,  g_App.uiFont);
        mk(L"BUTTON", L"Exit",         BS_PUSHBUTTON, 256, 434, 108, 30, IDC_BTN_EXIT,  g_App.uiFont);
    }

    SyncSettingsUI();
    ShowWindow(g_App.settingsHwnd, SW_SHOW);
    SetForegroundWindow(g_App.settingsHwnd);
    SetWindowPos(g_App.hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

// ---------------------------------------------------------------------------
// Tray Icon & Context Menu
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
    AppendMenuW(menu, MF_STRING | (g_App.refractionOn ? MF_CHECKED : 0), IDM_TOGGLE_REFRACT,   L"Bend what is behind");
    AppendMenuW(menu, MF_STRING | (g_App.breatheOn ? MF_CHECKED : 0),    IDM_TOGGLE_BREATHE,   L"Breathe when still");
    AppendMenuW(menu, MF_STRING | (g_App.rippleOn ? MF_CHECKED : 0),     IDM_TOGGLE_RIPPLE,    L"Click squish & ripple");
    AppendMenuW(menu, MF_STRING | (g_App.searchAnimOn ? MF_CHECKED : 0), IDM_TOGGLE_SEARCH,    L"Search/loading ring (when busy)");
    AppendMenuW(menu, MF_STRING | (g_App.mutedBadgeOn ? MF_CHECKED : 0), IDM_TOGGLE_BADGE,     L"Muted badge (mic status)");
    AppendMenuW(menu, MF_STRING | (g_App.lockBadgesOn ? MF_CHECKED : 0), IDM_TOGGLE_CAPSBADGE, L"CAPS / NUM badges");
    AppendMenuW(menu, MF_STRING | (g_App.fadeVideoOn ? MF_CHECKED : 0),  IDM_TOGGLE_FADEVID,   L"Fade during videos");
    AppendMenuW(menu, MF_STRING | (g_App.hideSysCur ? MF_CHECKED : 0),   IDM_TOGGLE_HIDESYS,   L"Hide system cursor");
    AppendMenuW(menu, MF_STRING | (IsStartupEnabled() ? MF_CHECKED : 0), IDM_TOGGLE_STARTUP,   L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TOGGLE_MIC,  L"Toggle Mic Mute (Ctrl+Alt+M)");
    AppendMenuW(menu, MF_STRING, IDM_EXPORT_CURS, L"Export static .cur files...");
    AppendMenuW(menu, MF_STRING, IDM_EXIT,        L"Exit (restore cursor)");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(g_App.hwnd);
    g_App.isInModalLoop = true;
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, g_App.hwnd, nullptr);
    g_App.isInModalLoop = false;
    DestroyMenu(menu);
}

static void AddTrayIcon()
{
    g_App.nid.cbSize           = sizeof(g_App.nid);
    g_App.nid.hWnd             = g_App.hwnd;
    g_App.nid.uID              = kTrayIconId;
    g_App.nid.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_App.nid.uCallbackMessage = kTrayMsg;
    g_App.nid.hIcon            = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kAppIconRes));
    wcscpy_s(g_App.nid.szTip, L"GlassCursor — click for settings");
    Shell_NotifyIconW(NIM_ADD, &g_App.nid);
}

static void RemoveTrayIcon()
{
    Shell_NotifyIconW(NIM_DELETE, &g_App.nid);
}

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
        if (lp == WM_LBUTTONDBLCLK)
            OpenSettingsWindow();
        else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU || lp == WM_LBUTTONUP)
            ShowTrayMenu();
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
        case IDM_TOGGLE_REFRACT:   g_App.refractionOn = !g_App.refractionOn; break;
        case IDM_TOGGLE_BREATHE:   g_App.breatheOn    = !g_App.breatheOn;    break;
        case IDM_TOGGLE_RIPPLE:    g_App.rippleOn     = !g_App.rippleOn;     break;
        case IDM_TOGGLE_SEARCH:    g_App.searchAnimOn = !g_App.searchAnimOn; break;
        case IDM_TOGGLE_BADGE:     g_App.mutedBadgeOn = !g_App.mutedBadgeOn; break;
        case IDM_TOGGLE_CAPSBADGE: g_App.lockBadgesOn = !g_App.lockBadgesOn; break;
        case IDM_TOGGLE_FADEVID:   g_App.fadeVideoOn  = !g_App.fadeVideoOn;  break;
        case IDM_TOGGLE_HIDESYS:
            g_App.hideSysCur = !g_App.hideSysCur;
            if (g_App.hideSysCur) HideSystemCursors();
            else RestoreSystemCursors();
            break;
        case IDM_TOGGLE_STARTUP:   SetStartupEnabled(!IsStartupEnabled()); break;
        case IDM_TOGGLE_MIC:       ToggleMicMute(); return 0;
        case IDM_EXPORT_CURS:      ExportStaticCursors(); return 0;
        case IDM_EXIT:
            g_App.running = false;
            DestroyWindow(hwnd);
            return 0;
        }
        SaveSettings();
        SyncSettingsUI();
        return 0;

    case WM_HOTKEY:
        switch (static_cast<int>(wp))
        {
        case HK_GLASS:    g_App.material = 0; break;
        case HK_METAL:    g_App.material = 1; break;
        case HK_INK:      g_App.material = 2; break;
        case HK_CLAY:     g_App.material = 3; break;
        case HK_SEARCH:   g_App.searchAnimOn = !g_App.searchAnimOn; break;
        case HK_MUTE:     ToggleMicMute(); return 0;
        case HK_SETTINGS: OpenSettingsWindow(); return 0;
        case HK_HIDESYS:
            g_App.hideSysCur = !g_App.hideSysCur;
            if (g_App.hideSysCur) HideSystemCursors();
            else RestoreSystemCursors();
            break;
        case HK_QUIT:
            g_App.running = false;
            DestroyWindow(hwnd);
            return 0;
        }
        SaveSettings();
        SyncSettingsUI();
        return 0;

    case WM_QUERYENDSESSION:
        RestoreSystemCursors();
        return TRUE;

    case WM_ENDSESSION:
        RestoreSystemCursors();
        return 0;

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
    // Single-instance mutex so two copies never fight over the system cursor
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\GlassCursorSingleInstanceMutex");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS)
    {
        CloseHandle(mutex);
        return 0;
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);
    SetUnhandledExceptionFilter(CrashFilter);
    std::atexit(OnAtExit);

    LoadSettings();

    g_App.darkBrush = CreateSolidBrush(RGB(24, 27, 35));
    g_App.uiFont    = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_App.boldFont  = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    const wchar_t* clsName = L"GlassCursorOverlayClass";
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hIcon         = LoadIconW(hInst, MAKEINTRESOURCEW(kAppIconRes));
    wc.hIconSm       = LoadIconW(hInst, MAKEINTRESOURCEW(kAppIconRes));
    wc.lpszClassName = clsName;
    if (!RegisterClassExW(&wc))
        return 1;

    DWORD exStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT | WS_EX_LAYERED |
                    WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;

    g_App.hwnd = CreateWindowExW(
        exStyle, clsName, L"GlassCursor", WS_POPUP,
        0, 0, kOverlayW, kOverlayH,
        nullptr, nullptr, hInst, nullptr);
    if (!g_App.hwnd)
        return 1;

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

    RegisterHotKey(g_App.hwnd, HK_GLASS,    MOD_CONTROL | MOD_ALT, '1');
    RegisterHotKey(g_App.hwnd, HK_METAL,    MOD_CONTROL | MOD_ALT, '2');
    RegisterHotKey(g_App.hwnd, HK_INK,      MOD_CONTROL | MOD_ALT, '3');
    RegisterHotKey(g_App.hwnd, HK_CLAY,     MOD_CONTROL | MOD_ALT, '4');
    RegisterHotKey(g_App.hwnd, HK_SEARCH,   MOD_CONTROL | MOD_ALT, 'S');
    RegisterHotKey(g_App.hwnd, HK_MUTE,     MOD_CONTROL | MOD_ALT, 'M');
    RegisterHotKey(g_App.hwnd, HK_SETTINGS, MOD_CONTROL | MOD_ALT, VK_OEM_COMMA);
    RegisterHotKey(g_App.hwnd, HK_HIDESYS,  MOD_CONTROL | MOD_ALT, 'H');
    RegisterHotKey(g_App.hwnd, HK_QUIT,     MOD_CONTROL | MOD_ALT, 'Q');

    AddTrayIcon();
    ShowWindow(g_App.hwnd, SW_SHOWNOACTIVATE);

    g_App.lastCursor   = initPt;
    g_App.lastMoveTime = NowSeconds();
    SnapshotSystemCursorHandles();

    if (g_App.hideSysCur)
        HideSystemCursors();

    double prevTime = NowSeconds();
    g_App.lastTickTime = prevTime;
    // Keep rendering smoothly even during modal drags/resizes/sliders
    SetTimer(g_App.hwnd, kModalTimerId, 16, nullptr);
    MSG msg{};
    while (g_App.running)
    {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                g_App.running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!g_App.running)
            break;

        double now = NowSeconds();
        float dt = static_cast<float>(std::clamp(now - prevTime, 0.001, 0.1));
        prevTime = now;
        g_App.lastTickTime = now;

        POINT cursor{};
        GetCursorPos(&cursor);
        bool isActive = true;
        RenderFrame(now, dt, cursor, isActive);

        // Adaptive low-idle pacing (saves CPU/GPU when resting)
        if (!isActive)
            Sleep(45);
    }

    KillTimer(g_App.hwnd, kModalTimerId);
    RestoreSystemCursors();
    UnregisterHotKey(g_App.hwnd, HK_GLASS);
    UnregisterHotKey(g_App.hwnd, HK_METAL);
    UnregisterHotKey(g_App.hwnd, HK_INK);
    UnregisterHotKey(g_App.hwnd, HK_CLAY);
    UnregisterHotKey(g_App.hwnd, HK_SEARCH);
    UnregisterHotKey(g_App.hwnd, HK_MUTE);
    UnregisterHotKey(g_App.hwnd, HK_SETTINGS);
    UnregisterHotKey(g_App.hwnd, HK_HIDESYS);
    UnregisterHotKey(g_App.hwnd, HK_QUIT);
    if (g_App.darkBrush) DeleteObject(g_App.darkBrush);
    if (g_App.uiFont)    DeleteObject(g_App.uiFont);
    if (g_App.boldFont)  DeleteObject(g_App.boldFont);
    CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return 0;
}
