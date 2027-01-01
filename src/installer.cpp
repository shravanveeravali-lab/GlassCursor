#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <dwmapi.h>
#include <commctrl.h>

#include <string>
#include <thread>
#include <atomic>
#include <fstream>
#include <vector>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

static constexpr int kAppIconRes  = 101;
static constexpr int kPayloadRes  = 201;
static constexpr UINT WM_PROGRESS = WM_APP + 10;
static constexpr UINT WM_DONE     = WM_APP + 11;

enum CtrlId : int
{
    IDC_BTN_INSTALL = 101,
    IDC_BTN_CANCEL  = 102,
    IDC_BTN_FINISH  = 103,
};

struct HitRect { RECT rc; int id; };

struct InstallerState
{
    HWND hwnd = nullptr;
    int  page = 0; // 0=Welcome, 1=Installing, 2=Finish
    bool optDesktop  = true;
    bool optStartup  = true;
    bool optUIAccess = true;
    bool optLaunch   = true;

    std::atomic<int> progress{ 0 };
    std::wstring statusText = L"Ready to install GlassCursor";
    std::wstring errorText;
    bool succeeded = false;

    HFONT titleFont = nullptr;
    HFONT boldFont  = nullptr;
    HFONT uiFont    = nullptr;
    std::vector<HitRect> hits;
    int hoverId = 0;
};

static InstallerState g_Inst;

static const wchar_t* kInstallDir = L"C:\\Program Files\\GlassCursor";
static const wchar_t* kInstallExe = L"C:\\Program Files\\GlassCursor\\GlassCursor.exe";

static void FillRound(HDC hdc, RECT rc, int rad, COLORREF fill, COLORREF border, int bw = 1)
{
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen  = bw > 0 ? CreatePen(PS_SOLID, bw, border) : CreatePen(PS_NULL, 0, 0);
    HGDIOBJ ob = SelectObject(hdc, br), op = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, rad, rad);
    SelectObject(hdc, op); SelectObject(hdc, ob);
    DeleteObject(pen); DeleteObject(br);
}

static void DrawCheckRow(HDC hdc, RECT rc, const wchar_t* title, const wchar_t* desc, bool checked, int id)
{
    g_Inst.hits.push_back({ rc, id });
    bool hov = (g_Inst.hoverId == id);
    FillRound(hdc, rc, 10, hov ? RGB(52, 52, 52) : RGB(43, 43, 43), RGB(60, 60, 60), 1);

    // Checkbox square
    RECT cb = { rc.left + 18, (rc.top + rc.bottom) / 2 - 10, rc.left + 38, (rc.top + rc.bottom) / 2 + 10 };
    FillRound(hdc, cb, 5, checked ? RGB(96, 205, 255) : RGB(36, 36, 36),
              checked ? RGB(96, 205, 255) : RGB(150, 150, 150), 1);
    if (checked)
    {
        HPEN cp = CreatePen(PS_SOLID, 2, RGB(16, 20, 26));
        HGDIOBJ op = SelectObject(hdc, cp);
        MoveToEx(hdc, cb.left + 4, cb.top + 10, nullptr);
        LineTo(hdc, cb.left + 8, cb.top + 14);
        LineTo(hdc, cb.left + 15, cb.top + 6);
        SelectObject(hdc, op);
        DeleteObject(cp);
    }

    SelectObject(hdc, g_Inst.boldFont);
    SetTextColor(hdc, RGB(248, 248, 248));
    RECT tr = { rc.left + 52, rc.top + 8, rc.right - 16, rc.top + 30 };
    DrawTextW(hdc, title, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, g_Inst.uiFont);
    SetTextColor(hdc, RGB(164, 164, 164));
    RECT dr = { rc.left + 52, rc.top + 29, rc.right - 16, rc.top + 49 };
    DrawTextW(hdc, desc, -1, &dr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

static bool CreateShortcut(const std::wstring& lnkPath, const std::wstring& targetPath)
{
    IShellLinkW* psl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&psl)))
        return false;
    psl->SetPath(targetPath.c_str());
    psl->SetDescription(L"GlassCursor - GPU Refractive Desktop Cursor");
    psl->SetIconLocation(targetPath.c_str(), 0);

    IPersistFile* ppf = nullptr;
    bool ok = false;
    if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, (void**)&ppf)))
    {
        ok = SUCCEEDED(ppf->Save(lnkPath.c_str(), TRUE));
        ppf->Release();
    }
    psl->Release();
    return ok;
}

static bool ExtractPayload(const std::wstring& destPath)
{
    HRSRC hRes = FindResourceW(nullptr, MAKEINTRESOURCEW(kPayloadRes), RT_RCDATA);
    if (!hRes) return false;
    HGLOBAL hData = LoadResource(nullptr, hRes);
    if (!hData) return false;
    DWORD sz = SizeofResource(nullptr, hRes);
    const void* ptr = LockResource(hData);
    if (!ptr || sz == 0) return false;

    std::ofstream out(destPath, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(ptr), sz);
    return out.good();
}

static bool RunHiddenPowerShell(const std::wstring& cmd)
{
    std::wstring full = L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"" + cmd + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buf(full.begin(), full.end());
    buf.push_back(L'\0');
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    WaitForSingleObject(pi.hProcess, 30000);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return exitCode == 0;
}

static void SetStatus(int pct, const wchar_t* text)
{
    g_Inst.progress = pct;
    g_Inst.statusText = text;
    PostMessageW(g_Inst.hwnd, WM_PROGRESS, 0, 0);
}

static void RunInstallWorker()
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    SetStatus(12, L"Stopping any running GlassCursor...");
    RunHiddenPowerShell(L"Get-Process -Name 'GlassCursor*' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue");
    Sleep(300);

    SetStatus(30, L"Creating C:\\Program Files\\GlassCursor...");
    CreateDirectoryW(kInstallDir, nullptr);

    SetStatus(48, L"Extracting GlassCursor.exe...");
    if (!ExtractPayload(kInstallExe))
    {
        g_Inst.succeeded = false;
        g_Inst.errorText = L"Failed to write C:\\Program Files\\GlassCursor\\GlassCursor.exe.";
        PostMessageW(g_Inst.hwnd, WM_DONE, 0, 0);
        CoUninitialize();
        return;
    }

    if (g_Inst.optUIAccess)
    {
        SetStatus(68, L"Creating & signing local UIAccess certificate...");
        std::wstring signCmd =
            L"$s='CN=GlassCursor Local UIAccess';"
            L"$c=Get-ChildItem Cert:\\LocalMachine\\My | Where-Object {$_.Subject -eq $s -and $_.HasPrivateKey} | Select-Object -First 1;"
            L"if(-not $c){$c=New-SelfSignedCertificate -Type CodeSigningCert -Subject $s -CertStoreLocation 'Cert:\\LocalMachine\\My' -NotAfter (Get-Date).AddYears(5) -KeyAlgorithm RSA -KeyLength 2048 -HashAlgorithm SHA256};"
            L"$r=New-Object System.Security.Cryptography.X509Certificates.X509Store('Root','LocalMachine');"
            L"$r.Open('ReadWrite');if(-not ($r.Certificates | Where-Object {$_.Thumbprint -eq $c.Thumbprint})){$r.Add($c)};$r.Close();"
            L"$sig=Set-AuthenticodeSignature -FilePath 'C:\\Program Files\\GlassCursor\\GlassCursor.exe' -Certificate $c -HashAlgorithm SHA256;"
            L"if($sig.Status -ne 'Valid'){exit 1}";

        if (!RunHiddenPowerShell(signCmd))
        {
            g_Inst.succeeded = false;
            g_Inst.errorText = L"Code signing failed. Please verify administrator permissions.";
            PostMessageW(g_Inst.hwnd, WM_DONE, 0, 0);
            CoUninitialize();
            return;
        }
    }

    SetStatus(84, L"Creating shortcuts...");
    wchar_t programsDir[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_COMMON_PROGRAMS, nullptr, 0, programsDir)))
    {
        CreateShortcut(std::wstring(programsDir) + L"\\GlassCursor.lnk", kInstallExe);
    }
    if (g_Inst.optDesktop)
    {
        wchar_t desktopDir[MAX_PATH]{};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_COMMON_DESKTOPDIRECTORY, nullptr, 0, desktopDir)))
            CreateShortcut(std::wstring(desktopDir) + L"\\GlassCursor.lnk", kInstallExe);
    }

    SetStatus(94, L"Configuring Windows startup...");
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS)
    {
        if (g_Inst.optStartup)
        {
            std::wstring val = L"\"C:\\Program Files\\GlassCursor\\GlassCursor.exe\"";
            RegSetValueExW(hKey, L"GlassCursor", 0, REG_SZ,
                           reinterpret_cast<const BYTE*>(val.c_str()),
                           static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
        }
        else
        {
            RegDeleteValueW(hKey, L"GlassCursor");
        }
        RegCloseKey(hKey);
    }

    SetStatus(100, L"Installation complete!");
    g_Inst.succeeded = true;
    PostMessageW(g_Inst.hwnd, WM_DONE, 0, 0);
    CoUninitialize();
}

static void Render(HWND hwnd, HDC targetDC)
{
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;
    if (w <= 0 || h <= 0) return;

    HDC hdc = CreateCompatibleDC(targetDC);
    HBITMAP bmp = CreateCompatibleBitmap(targetDC, w, h);
    HGDIOBJ obmp = SelectObject(hdc, bmp);

    g_Inst.hits.clear();
    SetBkMode(hdc, TRANSPARENT);

    HBRUSH bg = CreateSolidBrush(RGB(32, 32, 32));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    // Header
    HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(kAppIconRes));
    if (icon) DrawIconEx(hdc, 32, 28, icon, 52, 52, 0, nullptr, DI_NORMAL);

    SelectObject(hdc, g_Inst.titleFont);
    SetTextColor(hdc, RGB(255, 255, 255));
    RECT t1 = { 98, 28, w - 32, 60 };
    DrawTextW(hdc, L"GlassCursor Setup", -1, &t1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, g_Inst.uiFont);
    SetTextColor(hdc, RGB(164, 164, 164));
    RECT t2 = { 98, 58, w - 32, 80 };
    DrawTextW(hdc, L"Version 10.0  \u2022  Windows 10 / 11  (x64)", -1, &t2, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    if (g_Inst.page == 0)
    {
        DrawCheckRow(hdc, { 32, 108, w - 32, 166 },
                     L"Enable UIAccess (Recommended)",
                     L"Draws cursor on top of Start Menu, Search, Taskbar & Notifications",
                     g_Inst.optUIAccess, 301);
        DrawCheckRow(hdc, { 32, 178, w - 32, 236 },
                     L"Create Desktop shortcut",
                     L"Adds GlassCursor icon to your Desktop for quick access",
                     g_Inst.optDesktop, 302);
        DrawCheckRow(hdc, { 32, 248, w - 32, 306 },
                     L"Start automatically with Windows",
                     L"Launches GlassCursor smoothly every time you sign in",
                     g_Inst.optStartup, 303);

        // Cancel & Install buttons
        RECT cancelRc = { w - 268, h - 62, w - 154, h - 22 };
        g_Inst.hits.push_back({ cancelRc, IDC_BTN_CANCEL });
        FillRound(hdc, cancelRc, 8, g_Inst.hoverId == IDC_BTN_CANCEL ? RGB(58, 58, 58) : RGB(46, 46, 46), RGB(72, 72, 72), 1);
        SelectObject(hdc, g_Inst.uiFont);
        SetTextColor(hdc, RGB(230, 230, 230));
        DrawTextW(hdc, L"Cancel", -1, &cancelRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        RECT instRc = { w - 144, h - 62, w - 32, h - 22 };
        g_Inst.hits.push_back({ instRc, IDC_BTN_INSTALL });
        FillRound(hdc, instRc, 8, g_Inst.hoverId == IDC_BTN_INSTALL ? RGB(122, 216, 255) : RGB(96, 205, 255), RGB(96, 205, 255), 0);
        SelectObject(hdc, g_Inst.boldFont);
        SetTextColor(hdc, RGB(14, 20, 28));
        DrawTextW(hdc, L"Install", -1, &instRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    else if (g_Inst.page == 1)
    {
        RECT card = { 32, 128, w - 32, 260 };
        FillRound(hdc, card, 10, RGB(43, 43, 43), RGB(58, 58, 58), 1);

        SelectObject(hdc, g_Inst.boldFont);
        SetTextColor(hdc, RGB(248, 248, 248));
        RECT st = { 56, 154, w - 56, 184 };
        DrawTextW(hdc, g_Inst.statusText.c_str(), -1, &st, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        int pct = g_Inst.progress.load();
        RECT barBg = { 56, 200, w - 56, 212 };
        FillRound(hdc, barBg, 6, RGB(70, 72, 78), RGB(70, 72, 78), 0);
        int fillW = static_cast<int>((barBg.right - barBg.left) * (pct / 100.0f));
        if (fillW > 4)
        {
            RECT barFg = { barBg.left, barBg.top, barBg.left + fillW, barBg.bottom };
            FillRound(hdc, barFg, 6, RGB(96, 205, 255), RGB(96, 205, 255), 0);
        }

        SelectObject(hdc, g_Inst.uiFont);
        SetTextColor(hdc, RGB(164, 164, 164));
        wchar_t pbuf[32]{};
        swprintf_s(pbuf, L"%d%% complete", pct);
        RECT pr = { 56, 222, w - 56, 244 };
        DrawTextW(hdc, pbuf, -1, &pr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
    else
    {
        RECT card = { 32, 114, w - 32, 232 };
        FillRound(hdc, card, 10, RGB(43, 43, 43), RGB(58, 58, 58), 1);

        SelectObject(hdc, g_Inst.boldFont);
        SetTextColor(hdc, g_Inst.succeeded ? RGB(105, 220, 145) : RGB(248, 120, 120));
        RECT ht = { 56, 136, w - 56, 168 };
        DrawTextW(hdc, g_Inst.succeeded ? L"\u2713  GlassCursor is installed!" : L"Installation failed", -1, &ht, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        SelectObject(hdc, g_Inst.uiFont);
        SetTextColor(hdc, RGB(180, 184, 192));
        RECT dt = { 56, 172, w - 56, 214 };
        const wchar_t* msg = g_Inst.succeeded
            ? L"Installed to C:\\Program Files\\GlassCursor\\GlassCursor.exe\nReady to draw smoothly above Start Menu, Search & Taskbar."
            : g_Inst.errorText.c_str();
        DrawTextW(hdc, msg, -1, &dt, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);

        if (g_Inst.succeeded)
        {
            DrawCheckRow(hdc, { 32, 248, w - 32, 306 },
                         L"Launch GlassCursor now",
                         L"Opens the glass cursor immediately when you click Finish",
                         g_Inst.optLaunch, 304);
        }

        RECT finRc = { w - 144, h - 62, w - 32, h - 22 };
        g_Inst.hits.push_back({ finRc, IDC_BTN_FINISH });
        FillRound(hdc, finRc, 8, g_Inst.hoverId == IDC_BTN_FINISH ? RGB(122, 216, 255) : RGB(96, 205, 255), RGB(96, 205, 255), 0);
        SelectObject(hdc, g_Inst.boldFont);
        SetTextColor(hdc, RGB(14, 20, 28));
        DrawTextW(hdc, L"Finish", -1, &finRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    BitBlt(targetDC, 0, 0, w, h, hdc, 0, 0, SRCCOPY);
    SelectObject(hdc, obmp);
    DeleteObject(bmp);
    DeleteDC(hdc);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        Render(hwnd, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_PROGRESS:
    case WM_DONE:
        if (msg == WM_DONE) g_Inst.page = 2;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;

    case WM_MOUSEMOVE:
    {
        POINT pt = { static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
        int hov = 0;
        for (const auto& h : g_Inst.hits) if (PtInRect(&h.rc, pt)) { hov = h.id; break; }
        if (hov != g_Inst.hoverId) { g_Inst.hoverId = hov; InvalidateRect(hwnd, nullptr, FALSE); }
        return 0;
    }

    case WM_LBUTTONDOWN:
    {
        POINT pt = { static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
        for (const auto& h : g_Inst.hits)
        {
            if (!PtInRect(&h.rc, pt)) continue;
            if (h.id == 301) g_Inst.optUIAccess = !g_Inst.optUIAccess;
            else if (h.id == 302) g_Inst.optDesktop = !g_Inst.optDesktop;
            else if (h.id == 303) g_Inst.optStartup = !g_Inst.optStartup;
            else if (h.id == 304) g_Inst.optLaunch  = !g_Inst.optLaunch;
            else if (h.id == IDC_BTN_CANCEL) { DestroyWindow(hwnd); return 0; }
            else if (h.id == IDC_BTN_INSTALL)
            {
                g_Inst.page = 1;
                InvalidateRect(hwnd, nullptr, FALSE);
                std::thread(RunInstallWorker).detach();
                return 0;
            }
            else if (h.id == IDC_BTN_FINISH)
            {
                if (g_Inst.succeeded && g_Inst.optLaunch)
                    ShellExecuteW(nullptr, L"open", kInstallExe, nullptr, kInstallDir, SW_SHOWDEFAULT);
                DestroyWindow(hwnd);
                return 0;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        return 0;
    }

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    g_Inst.titleFont = CreateFontW(-24, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_Inst.boldFont  = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_Inst.uiFont    = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(kAppIconRes));
    wc.hIconSm = LoadIconW(hInst, MAKEINTRESOURCEW(kAppIconRes));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"GlassCursorSetupClass";
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT wr = { 0, 0, 560, 396 };
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - ww) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - wh) / 2;

    g_Inst.hwnd = CreateWindowExW(0, L"GlassCursorSetupClass", L"GlassCursor Setup", style,
                                  sx, sy, ww, wh, nullptr, nullptr, hInst, nullptr);

    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_Inst.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DWORD corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(g_Inst.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    ShowWindow(g_Inst.hwnd, SW_SHOW);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    DeleteObject(g_Inst.titleFont);
    DeleteObject(g_Inst.boldFont);
    DeleteObject(g_Inst.uiFont);
    CoUninitialize();
    return 0;
}
