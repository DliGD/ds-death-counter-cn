#include "app.h"
#include "platform.h"
#include "util.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include <dwmapi.h>
#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>
#include <vector>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxgi.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

const wchar_t* kMainWindowClass = L"DSDeathCounterMain";

namespace {
constexpr int kHotkeyId = 1;
constexpr UINT kTrayMenuOpen = 100, kTrayMenuOverlay = 101, kTrayMenuExit = 102;

// {mortes}/{deaths} become the count and {nome}/{name} the character name.
std::string FillObsFormat(const std::string& format, int deaths, const std::string& name)
{
    const std::string count = std::to_string(deaths);
    const std::pair<std::string_view, const std::string*> tags[] = {
        { "{mortes}", &count }, { "{deaths}", &count }, { "{nome}", &name }, { "{name}", &name },
    };
    std::string out;
    for (size_t i = 0; i < format.size();) {
        bool replaced = false;
        for (const auto& [tag, value] : tags) {
            if (format.compare(i, tag.size(), tag) == 0) {
                out += *value;
                i += tag.size();
                replaced = true;
                break;
            }
        }
        if (!replaced) out += format[i++];
    }
    return out;
}
}

// ---------------------------------------------------------------------------------------------
// Main loop

int App::Run(bool startInTray)
{
    store_.Load();
    Settings& s = store_.settings;
    // Keep the "start with Windows" entry pointing at this exe, even if it was moved.
    if (s.firstRunDone && s.startWithWindows) SetAutostart(true);

    if (!CreateMainWindow()) return 1;
    if (!CreateDeviceD3D()) {
        MessageBoxW(nullptr, L"Não foi possível iniciar o Direct3D 11.", L"DS Death Counter", MB_ICONERROR);
        return 1;
    }
    overlay_.Create(inst_);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui_ImplWin32_Init(hwnd_);
    ImGui_ImplDX11_Init(device_, context_);
    dpiScale_ = ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd_);
    LoadFonts(dpiScale_);

    AddTray();
    RegisterOverlayHotkey();
    if (!startInTray || !s.firstRunDone) ShowMain();

    ULONGLONG lastTick = 0, lastSave = GetTickCount64();
    while (running_) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) running_ = false;
        }
        if (!running_) break;

        ULONGLONG now = GetTickCount64();
        if (now - lastTick >= 100) {
            lastTick = now;
            Tick();
        }
        if (now - lastSave >= 30000) {
            lastSave = now;
            store_.SaveIfDirty();
        }

        if (!visible_ || IsIconic(hwnd_)) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_ALLINPUT);
            continue;
        }
        if (occluded_ && swapChain_->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_ALLINPUT);
            continue;
        }
        occluded_ = false;
        RenderFrame();
        // Keep the UI cheap while the user is playing.
        if (GetForegroundWindow() != hwnd_) MsgWaitForMultipleObjects(0, nullptr, FALSE, 66, QS_ALLINPUT);
    }

    store_.Save();
    UnregisterHotKey(hwnd_, kHotkeyId);
    Shell_NotifyIconW(NIM_DELETE, &nid_);
    overlay_.Destroy();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    DestroyWindow(hwnd_);
    return 0;
}

void App::Tick()
{
    tracker_.Tick(reader_);
    Settings& s = store_.settings;
    if (reader_.IsReady() && s.gameExePath.empty() && reader_.GameId() == "dsr") {   // "Iniciar Dark Souls" button
        std::wstring path = reader_.ProcessPath();
        if (!path.empty()) {
            s.gameExePath = WideToUtf8(path);
            store_.MarkDirty();
        }
    }
    UpdateOverlay();
    UpdateObsText();
    UpdateTrayTip();
}

void App::UpdateOverlay()
{
    const Settings& s = store_.settings;
    ULONGLONG now = GetTickCount64();
    if (!reader_.IsReady()) {
        gameHwnd_ = nullptr;
    } else if (!gameHwnd_ || !IsWindow(gameHwnd_) || now - gameHwndCheck_ > 2000) {
        gameHwnd_ = FindMainWindow(reader_.pid());
        gameHwndCheck_ = now;
    }

    OverlayContent c;
    Profile* p = tracker_.active();
    bool haveRect = gameHwnd_ && !IsIconic(gameHwnd_) && GetClientScreenRect(gameHwnd_, c.anchorRect);
    int count = 0;
    bool edited = false;
    std::wstring name;

    if (overlayPreview_) {
        if (!haveRect) {
            MONITORINFO mi{ sizeof(mi) };
            GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
            c.anchorRect = mi.rcMonitor;
        }
        c.visible = true;
        count = p ? p->Shown() : 42;
        edited = previewAsEdited_ || (p && p->edited);
        name = p ? Utf8ToWide(p->name) : L"Chosen Undead";
    } else if (p && haveRect && s.overlayEnabled) {
        bool focused = !s.overlayOnlyWhenFocused || GetForegroundWindow() == gameHwnd_;
        c.visible = focused && (!s.overlayHideInMenu || tracker_.inGame());
        count = p->Shown();
        edited = p->edited;
        name = Utf8ToWide(p->name);
    }

    if (c.visible) {
        c.text = (s.overlayShowName ? name + L"\n" : L"") + Utf8ToWide(s.overlayLabel) + std::to_wstring(count);
        c.color = edited ? s.colorEdited : s.colorNormal;
    }
    overlay_.Update(c, s);
}

std::wstring App::ObsTextPath() const
{
    const std::string& path = store_.settings.obsTextPath;
    return path.empty() ? GetAppDataDir() + L"\\obs.txt" : Utf8ToWide(path);
}

std::string App::ObsText()
{
    // The character being played or, with the game closed, the last one played.
    const Profile* p = tracker_.active();
    if (!p)
        for (const auto& q : store_.profiles)
            if (!p || q.lastSeen > p->lastSeen) p = &q;
    return FillObsFormat(store_.settings.obsTextFormat, p ? p->Shown() : 0, p ? p->name : std::string());
}

// Keeps the text file read by OBS ("Text (GDI+)" source) in sync with the count.
void App::UpdateObsText()
{
    if (!store_.settings.obsTextEnabled) {
        obsWrittenPath_.clear();   // write again as soon as it is turned back on
        obsWriteFailed_ = false;
        return;
    }
    std::wstring path = ObsTextPath();
    std::string text = ObsText();
    if (path == obsWrittenPath_ && text == obsWrittenText_) return;
    ULONGLONG now = GetTickCount64();
    if (obsWriteFailed_ && now < obsRetryAt_) return;
    // Atomic replace, so OBS never reads a half-written file. Replacing can fail while OBS is
    // reading it; then just try again a moment later.
    obsWriteFailed_ = !WriteFileAtomic(path, text);
    if (obsWriteFailed_) {
        obsRetryAt_ = now + 1000;
    } else {
        obsWrittenPath_ = path;
        obsWrittenText_ = text;
    }
}

// ---------------------------------------------------------------------------------------------
// Window

bool App::CreateMainWindow()
{
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = inst_;
    wc.hIcon = LoadIconW(inst_, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(inst_, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), 0);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kMainWindowClass;
    RegisterClassExW(&wc);

    // Size for the monitor DPI the window is going to appear on.
    POINT pt{ 0, 0 };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(mon);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    int w = std::min((int)(1100 * scale), (int)(mi.rcWork.right - mi.rcWork.left));
    int h = std::min((int)(720 * scale), (int)(mi.rcWork.bottom - mi.rcWork.top));
    int x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - w) / 2;
    int y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - h) / 2;

    hwnd_ = CreateWindowExW(0, kMainWindowClass, L"DS Death Counter", WS_OVERLAPPEDWINDOW, x, y, w, h,
                            nullptr, nullptr, inst_, this);
    if (hwnd_) {
        BOOL dark = TRUE;   // dark title bar to match the UI (Windows 10 2004+ / 11)
        DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    }
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");
    return hwnd_ != nullptr;
}

void App::ShowMain()
{
    ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(hwnd_);
    visible_ = true;
}

void App::HideMain()
{
    ShowWindow(hwnd_, SW_HIDE);
    visible_ = false;
    overlayPreview_ = false;
    if (!trayHintShown_) {
        trayHintShown_ = true;
        NOTIFYICONDATAW n = nid_;
        n.uFlags = NIF_INFO;
        wcscpy_s(n.szInfoTitle, L"DS Death Counter");
        wcscpy_s(n.szInfo, L"Continuo contando suas mortes aqui na bandeja.");
        n.dwInfoFlags = NIIF_INFO;
        Shell_NotifyIconW(NIM_MODIFY, &n);
    }
}

void App::AddTray()
{
    nid_ = NOTIFYICONDATAW{};
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = hwnd_;
    nid_.uID = 1;
    nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid_.uCallbackMessage = WM_APP_TRAY;
    nid_.hIcon = (HICON)LoadImageW(inst_, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), 0);
    wcscpy_s(nid_.szTip, L"DS Death Counter");
    Shell_NotifyIconW(NIM_ADD, &nid_);
    trayTip_.clear();
}

void App::UpdateTrayTip()
{
    std::wstring tip = L"DS Death Counter";
    if (Profile* p = tracker_.active())
        tip += L"\n" + Utf8ToWide(p->name) + L": " + std::to_wstring(p->Shown()) + L" mortes";
    else if (reader_.state() == GameReader::State::NotRunning)
        tip += L"\nAguardando o jogo";
    if (tip == trayTip_) return;
    trayTip_ = tip;
    wcsncpy_s(nid_.szTip, tip.c_str(), _TRUNCATE);
    nid_.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
    nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
}

void App::ShowTrayMenu()
{
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kTrayMenuOpen, L"Abrir DS Death Counter");
    AppendMenuW(menu, MF_STRING | (store_.settings.overlayEnabled ? MF_CHECKED : 0), kTrayMenuOverlay,
                L"Mostrar overlay\tCtrl+Shift+D");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTrayMenuExit, L"Sair");
    SetMenuDefaultItem(menu, kTrayMenuOpen, FALSE);
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    switch (cmd) {
        case kTrayMenuOpen: ShowMain(); break;
        case kTrayMenuOverlay:
            store_.settings.overlayEnabled = !store_.settings.overlayEnabled;
            store_.MarkDirty();
            break;
        case kTrayMenuExit: running_ = false; break;
    }
}

void App::RegisterOverlayHotkey()
{
    UnregisterHotKey(hwnd_, kHotkeyId);
    if (store_.settings.hotkeyEnabled)
        RegisterHotKey(hwnd_, kHotkeyId, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, 'D');
}

LRESULT CALLBACK App::StaticWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
    }
    auto* app = (App*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    return app ? app->WndProc(hwnd, msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT App::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;

    if (msg == taskbarCreatedMsg_ && taskbarCreatedMsg_) {   // Explorer restarted
        AddTray();
        return 0;
    }
    switch (msg) {
        case WM_SIZE:
            if (wp == SIZE_MINIMIZED) return 0;
            resizeW_ = LOWORD(lp);
            resizeH_ = HIWORD(lp);
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = (MINMAXINFO*)lp;
            mmi->ptMinTrackSize = { (LONG)(760 * dpiScale_), (LONG)(480 * dpiScale_) };
            return 0;
        }
        case WM_DPICHANGED: {
            pendingDpi_ = HIWORD(wp) / 96.0f;
            const RECT* r = (RECT*)lp;
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU) return 0;   // no ALT menu
            break;
        case WM_CLOSE:
            if (store_.settings.closeToTray) HideMain();
            else running_ = false;
            return 0;
        case WM_HOTKEY:
            if (wp == kHotkeyId) {
                store_.settings.overlayEnabled = !store_.settings.overlayEnabled;
                store_.MarkDirty();
            }
            return 0;
        case WM_APP_SHOWME:
            ShowMain();
            return 0;
        case WM_APP_TRAY:
            switch (LOWORD(lp)) {
                case WM_LBUTTONUP:
                case WM_LBUTTONDBLCLK: ShowMain(); break;
                case WM_RBUTTONUP:
                case WM_CONTEXTMENU: ShowTrayMenu(); break;
            }
            return 0;
        case WM_ENDSESSION:
            if (wp) store_.Save();
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------------------------------------
// Direct3D 11

bool App::CreateDeviceD3D()
{
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate = { 60, 1 };
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd_;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL got;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                                               D3D11_SDK_VERSION, &sd, &swapChain_, &device_, &got, &context_);
    if (hr == DXGI_ERROR_UNSUPPORTED)
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2,
                                           D3D11_SDK_VERSION, &sd, &swapChain_, &device_, &got, &context_);
    if (FAILED(hr)) return false;
    CreateRenderTarget();
    return true;
}

void App::CleanupDeviceD3D()
{
    CleanupRenderTarget();
    if (swapChain_) { swapChain_->Release(); swapChain_ = nullptr; }
    if (context_) { context_->Release(); context_ = nullptr; }
    if (device_) { device_->Release(); device_ = nullptr; }
}

void App::CreateRenderTarget()
{
    ID3D11Texture2D* back = nullptr;
    swapChain_->GetBuffer(0, IID_PPV_ARGS(&back));
    if (back) {
        device_->CreateRenderTargetView(back, nullptr, &rtv_);
        back->Release();
    }
}

void App::CleanupRenderTarget()
{
    if (rtv_) { rtv_->Release(); rtv_ = nullptr; }
}

void App::RenderFrame()
{
    if (resizeW_ && resizeH_) {
        CleanupRenderTarget();
        swapChain_->ResizeBuffers(0, resizeW_, resizeH_, DXGI_FORMAT_UNKNOWN, 0);
        resizeW_ = resizeH_ = 0;
        CreateRenderTarget();
    }
    if (pendingDpi_ > 0.0f) {
        dpiScale_ = pendingDpi_;
        pendingDpi_ = 0.0f;
        ImGui_ImplDX11_InvalidateDeviceObjects();   // font texture is rebuilt on the next NewFrame
        LoadFonts(dpiScale_);
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    DrawUI();
    ImGui::Render();

    const float clear[4] = { 0.07f, 0.06f, 0.055f, 1.0f };
    context_->OMSetRenderTargets(1, &rtv_, nullptr);
    context_->ClearRenderTargetView(rtv_, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    HRESULT hr = swapChain_->Present(1, 0);
    occluded_ = (hr == DXGI_STATUS_OCCLUDED);
}

void App::LoadFonts(float scale)
{
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    // Start with ImGui's compact 2,500-character Simplified Chinese set, then add
    // every CJK character used by this localized source. This avoids the huge
    // 21,000-character atlas that caused startup failures in the previous build.
    std::vector<ImWchar> glyphs;
    const ImWchar* common = io.Fonts->GetGlyphRangesChineseSimplifiedCommon();
    for (const ImWchar* p = common; p[0] && p[1]; p += 2)
        for (unsigned int c = p[0]; c <= p[1]; ++c)
            glyphs.push_back(static_cast<ImWchar>(c));

    static const ImWchar extraGlyphs[] = {
        0x4E00, 0x4E03, 0x4E0A, 0x4E0B, 0x4E0D, 0x4E0E, 0x4E16, 0x4E22, 0x4E24, 0x4E2A, 0x4E2D, 0x4E3A,
        0x4E3B, 0x4E48, 0x4E49, 0x4E4B, 0x4E5F, 0x4E86, 0x4E8C, 0x4E8E, 0x4E91, 0x4E9B, 0x4EA1, 0x4EA4,
        0x4EBA, 0x4EC0, 0x4EC5, 0x4ECB, 0x4ECD, 0x4ECE, 0x4ED6, 0x4ED9, 0x4EE3, 0x4EE5, 0x4EF6, 0x4EFB,
        0x4EFD, 0x4F0F, 0x4F17, 0x4F1A, 0x4F46, 0x4F4D, 0x4F50, 0x4F51, 0x4F53, 0x4F55, 0x4F5B, 0x4F5C,
        0x4F60, 0x4F7F, 0x4F9B, 0x4FDD, 0x4FE1, 0x4FEE, 0x503C, 0x504F, 0x505C, 0x50E7, 0x5165, 0x5168,
        0x5173, 0x5176, 0x5177, 0x5178, 0x5185, 0x518D, 0x5199, 0x51B3, 0x51C6, 0x51DB, 0x51E0, 0x51FA,
        0x51FB, 0x5200, 0x5206, 0x5217, 0x5219, 0x521A, 0x521B, 0x5220, 0x5229, 0x522B, 0x5230, 0x5236,
        0x524D, 0x5251, 0x529F, 0x52A0, 0x52A1, 0x52A8, 0x52A9, 0x52FE, 0x5305, 0x5316, 0x533A, 0x5355,
        0x5361, 0x5373, 0x5386, 0x539F, 0x53CA, 0x53CC, 0x53D1, 0x53D6, 0x53D8, 0x53E3, 0x53EA, 0x53EF,
        0x53F0, 0x53F2, 0x53F3, 0x53F7, 0x5409, 0x540C, 0x540D, 0x540E, 0x5411, 0x5417, 0x5426, 0x542B,
        0x542F, 0x5458, 0x5468, 0x547D, 0x548C, 0x54EA, 0x5668, 0x56E0, 0x56FE, 0x5706, 0x5723, 0x5728,
        0x5730, 0x5740, 0x5750, 0x5760, 0x5782, 0x578B, 0x57CB, 0x57CE, 0x57DF, 0x57FA, 0x586B, 0x58EB,
        0x5904, 0x5907, 0x590D, 0x591A, 0x5927, 0x592A, 0x592B, 0x5931, 0x5934, 0x5939, 0x5982, 0x59CB,
        0x5B50, 0x5B57, 0x5B58, 0x5B64, 0x5B83, 0x5B85, 0x5B89, 0x5B9A, 0x5BAB, 0x5BB9, 0x5BFA, 0x5BFC,
        0x5C01, 0x5C06, 0x5C0F, 0x5C1A, 0x5C4F, 0x5C71, 0x5CF0, 0x5DE5, 0x5DE6, 0x5DE8, 0x5DF2, 0x5DF4,
        0x5E38, 0x5E55, 0x5E73, 0x5E74, 0x5E76, 0x5E87, 0x5E8F, 0x5E95, 0x5EA6, 0x5EAD, 0x5EF6, 0x5EFA,
        0x5F00, 0x5F02, 0x5F0F, 0x5F25, 0x5F26, 0x5F53, 0x5F55, 0x5F62, 0x5F71, 0x5F84, 0x5F85, 0x5FC3,
        0x5FCC, 0x5FCD, 0x5FEB, 0x6001, 0x6028, 0x603B, 0x6050, 0x6062, 0x6068, 0x606F, 0x60AC, 0x60E7,
        0x610F, 0x613F, 0x620F, 0x6210, 0x6212, 0x6216, 0x6240, 0x624B, 0x624D, 0x6253, 0x6258, 0x6267,
        0x627E, 0x6280, 0x62DF, 0x62E9, 0x6301, 0x6309, 0x6355, 0x636E, 0x6377, 0x6392, 0x63A5, 0x63A8,
        0x63CF, 0x63D0, 0x64AD, 0x64CD, 0x652F, 0x6539, 0x653E, 0x654C, 0x6570, 0x6574, 0x6587, 0x65AD,
        0x65B0, 0x65B9, 0x65E0, 0x65E5, 0x65F6, 0x660E, 0x6613, 0x662F, 0x663E, 0x666E, 0x6682, 0x66F4,
        0x6700, 0x6709, 0x670D, 0x671F, 0x672A, 0x672C, 0x672F, 0x6751, 0x6761, 0x6765, 0x6797, 0x679C,
        0x67AA, 0x67E5, 0x6807, 0x6837, 0x6839, 0x6846, 0x6863, 0x68C0, 0x68EE, 0x69CC, 0x6A21, 0x6A31,
        0x6B21, 0x6B22, 0x6B63, 0x6B64, 0x6B66, 0x6B7B, 0x6BB5, 0x6BCF, 0x6BD2, 0x6C0F, 0x6C34, 0x6C38,
        0x6C42, 0x6CA1, 0x6CD5, 0x6CE8, 0x6D3B, 0x6D41, 0x6D4B, 0x6D4F, 0x6D6E, 0x6D88, 0x6DE4, 0x6E38,
        0x6E90, 0x6FD1, 0x706B, 0x707C, 0x70B9, 0x70C1, 0x70E7, 0x7130, 0x7136, 0x7236, 0x7248, 0x725B,
        0x7262, 0x72B6, 0x72EC, 0x72EE, 0x72FC, 0x730E, 0x732B, 0x7334, 0x733F, 0x7387, 0x73A9, 0x73B0,
        0x7406, 0x751A, 0x751F, 0x7528, 0x7530, 0x7531, 0x7535, 0x753B, 0x754C, 0x767D, 0x767E, 0x7684,
        0x76D6, 0x76D8, 0x76EE, 0x76F4, 0x76F8, 0x770B, 0x771F, 0x773C, 0x77E5, 0x7801, 0x7814, 0x7834,
        0x786E, 0x793A, 0x793E, 0x7981, 0x79BB, 0x79CB, 0x79CD, 0x79D2, 0x79D8, 0x79F0, 0x79FB, 0x7A0B,
        0x7A33, 0x7A76, 0x7A97, 0x7ACB, 0x7B49, 0x7B5B, 0x7BA1, 0x7BDD, 0x7C97, 0x7C98, 0x7CFB, 0x7D2F,
        0x7EA7, 0x7EBF, 0x7EC6, 0x7EC8, 0x7ECD, 0x7ECF, 0x7ED8, 0x7EDF, 0x7EE7, 0x7EED, 0x7F16, 0x7F29,
        0x7F6E, 0x7F8E, 0x7FA4, 0x8001, 0x8005, 0x8054, 0x80DC, 0x80FD, 0x81B3, 0x81EA, 0x81F4, 0x8272,
        0x82C7, 0x82E5, 0x8350, 0x83B7, 0x83DC, 0x843D, 0x85CF, 0x85E4, 0x86BA, 0x86C7, 0x8774, 0x8776,
        0x8840, 0x884C, 0x8868, 0x88AB, 0x88C5, 0x8981, 0x8986, 0x89C8, 0x89D2, 0x89E6, 0x8BA1, 0x8BA4,
        0x8BAE, 0x8BB0, 0x8BB8, 0x8BBE, 0x8BBF, 0x8BC1, 0x8BC6, 0x8BCA, 0x8BD5, 0x8BE5, 0x8BE6, 0x8BF7,
        0x8BFB, 0x8C03, 0x8C37, 0x8D2E, 0x8D34, 0x8D35, 0x8D64, 0x8DB3, 0x8DEF, 0x8EAB, 0x8F6F, 0x8F7B,
        0x8F7D, 0x8F85, 0x8F91, 0x8FA8, 0x8FB9, 0x8FC7, 0x8FCE, 0x8FD0, 0x8FD1, 0x8FD8, 0x8FD9, 0x8FDB,
        0x8FDE, 0x8FDF, 0x9002, 0x9009, 0x901A, 0x901D, 0x9091, 0x90B8, 0x90CE, 0x90E8, 0x90FD, 0x91C7,
        0x91CC, 0x91CD, 0x91D1, 0x94AE, 0x952E, 0x957F, 0x95EA, 0x95ED, 0x95EE, 0x95F4, 0x9631, 0x9662,
        0x9664, 0x9677, 0x968F, 0x9690, 0x96C5, 0x96C6, 0x96F7, 0x96FE, 0x9700, 0x9759, 0x9762, 0x9875,
        0x9879, 0x9884, 0x9898, 0x989C, 0x98CE, 0x9996, 0x9A6C, 0x9A71, 0x9B3C, 0x9CA4, 0x9E70, 0x9E92,
        0x9E9F, 0x9ED8, 0x9F99,
        0
    };
    for (const ImWchar* p = extraGlyphs; *p; ++p)
        glyphs.push_back(*p);
    std::sort(glyphs.begin(), glyphs.end());
    glyphs.erase(std::unique(glyphs.begin(), glyphs.end()), glyphs.end());

    // ImGui keeps the range pointer until the atlas is built, so this storage must persist.
    static std::vector<ImWchar> chineseRanges;
    chineseRanges.clear();
    for (size_t i = 0; i < glyphs.size();) {
        ImWchar first = glyphs[i];
        ImWchar last = first;
        while (++i < glyphs.size() && glyphs[i] == static_cast<ImWchar>(last + 1))
            last = glyphs[i];
        chineseRanges.push_back(first);
        chineseRanges.push_back(last);
    }
    chineseRanges.push_back(0);

    static const ImWchar latinRanges[] = {
        0x0020, 0x00FF, 0x0100, 0x017F, 0x2010, 0x2027,
        0x2030, 0x205E, 0x2190, 0x2193, 0x25CF, 0x25CF, 0
    };

    wchar_t winDir[MAX_PATH];
    GetWindowsDirectoryW(winDir, MAX_PATH);
    std::string fontsDir = WideToUtf8(winDir) + "\\Fonts\\";
    auto load = [&](const char* file, float px, const ImWchar* ranges) -> ImFont* {
        std::string path = fontsDir + file;
        if (!FileExists(Utf8ToWide(path))) return nullptr;
        return io.Fonts->AddFontFromFileTTF(path.c_str(), std::round(px * scale), nullptr, ranges);
    };

    // Use standalone TTF files; the default stb_truetype loader cannot reliably
    // read Windows TTC collections such as msyh.ttc or simsun.ttc.
    const char* chineseFont = nullptr;
    const char* candidates[] = { "simhei.ttf", "Deng.ttf", "msyh.ttf", "simsun.ttf" };
    for (const char* file : candidates) {
        std::string path = fontsDir + file;
        if (FileExists(Utf8ToWide(path))) { chineseFont = file; break; }
    }

    if (chineseFont) {
        fontUi_ = load(chineseFont, 17.0f, chineseRanges.data());
        fontBold_ = fontUi_; // avoid loading a duplicate 17 px CJK atlas
        fontTitle_ = load(chineseFont, 24.0f, chineseRanges.data());
        fontMid_ = load(chineseFont, 30.0f, chineseRanges.data());
    }
    if (!fontUi_) fontUi_ = load("segoeui.ttf", 17.0f, latinRanges);
    if (!fontUi_) fontUi_ = io.Fonts->AddFontDefault();
    if (!fontBold_) fontBold_ = fontUi_;
    if (!fontTitle_) {
        fontTitle_ = load("segoeuib.ttf", 24.0f, latinRanges);
        if (!fontTitle_) fontTitle_ = fontBold_;
    }
    if (!fontMid_) {
        fontMid_ = load("georgiab.ttf", 30.0f, latinRanges);
        if (!fontMid_) fontMid_ = fontTitle_;
    }
    fontBig_ = load("georgiab.ttf", 76.0f, latinRanges);
    if (!fontBig_) fontBig_ = load("segoeuib.ttf", 76.0f, latinRanges);
    if (!fontBig_) fontBig_ = fontTitle_;

    io.FontDefault = fontUi_;
    ApplyStyle(scale);
}

void App::ApplyStyle(float scale)
{
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    ImGui::StyleColorsDark(&st);
    st.WindowRounding = 0.0f;
    st.ChildRounding = 6.0f;
    st.FrameRounding = 4.0f;
    st.PopupRounding = 6.0f;
    st.GrabRounding = 4.0f;
    st.TabRounding = 4.0f;
    st.ScrollbarRounding = 6.0f;
    st.WindowPadding = ImVec2(16, 14);
    st.FramePadding = ImVec2(9, 5);
    st.ItemSpacing = ImVec2(9, 8);
    st.CellPadding = ImVec2(8, 5);
    st.WindowBorderSize = 0.0f;
    st.ChildBorderSize = 1.0f;
    st.ScrollbarSize = 13.0f;

    ImVec4* c = st.Colors;
    c[ImGuiCol_Text]                 = ImVec4(0.92f, 0.89f, 0.82f, 1.00f);
    c[ImGuiCol_TextDisabled]         = ImVec4(0.56f, 0.52f, 0.46f, 1.00f);
    c[ImGuiCol_WindowBg]             = ImVec4(0.07f, 0.06f, 0.055f, 1.00f);
    c[ImGuiCol_ChildBg]              = ImVec4(0.10f, 0.09f, 0.08f, 1.00f);
    c[ImGuiCol_PopupBg]              = ImVec4(0.11f, 0.10f, 0.09f, 0.98f);
    c[ImGuiCol_Border]               = ImVec4(0.27f, 0.22f, 0.17f, 0.65f);
    c[ImGuiCol_FrameBg]              = ImVec4(0.16f, 0.14f, 0.12f, 1.00f);
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.22f, 0.18f, 0.15f, 1.00f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.28f, 0.21f, 0.16f, 1.00f);
    c[ImGuiCol_TitleBg]              = ImVec4(0.10f, 0.09f, 0.08f, 1.00f);
    c[ImGuiCol_TitleBgActive]        = ImVec4(0.16f, 0.12f, 0.09f, 1.00f);
    c[ImGuiCol_CheckMark]            = ImVec4(1.00f, 0.62f, 0.25f, 1.00f);
    c[ImGuiCol_SliderGrab]           = ImVec4(0.85f, 0.50f, 0.20f, 1.00f);
    c[ImGuiCol_SliderGrabActive]     = ImVec4(1.00f, 0.62f, 0.25f, 1.00f);
    c[ImGuiCol_Button]               = ImVec4(0.25f, 0.18f, 0.12f, 1.00f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.45f, 0.28f, 0.13f, 1.00f);
    c[ImGuiCol_ButtonActive]         = ImVec4(0.62f, 0.36f, 0.14f, 1.00f);
    c[ImGuiCol_Header]               = ImVec4(0.38f, 0.23f, 0.11f, 0.60f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.52f, 0.31f, 0.13f, 0.70f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.66f, 0.39f, 0.15f, 0.80f);
    c[ImGuiCol_Separator]            = ImVec4(0.30f, 0.24f, 0.18f, 1.00f);
    c[ImGuiCol_Tab]                  = ImVec4(0.15f, 0.12f, 0.10f, 1.00f);
    c[ImGuiCol_TabHovered]           = ImVec4(0.52f, 0.31f, 0.13f, 1.00f);
    c[ImGuiCol_TabSelected]          = ImVec4(0.38f, 0.23f, 0.11f, 1.00f);
    c[ImGuiCol_TabSelectedOverline]  = ImVec4(1.00f, 0.62f, 0.25f, 1.00f);
    c[ImGuiCol_TableHeaderBg]        = ImVec4(0.16f, 0.13f, 0.11f, 1.00f);
    c[ImGuiCol_TableBorderStrong]    = ImVec4(0.27f, 0.22f, 0.17f, 1.00f);
    c[ImGuiCol_TableBorderLight]     = ImVec4(0.20f, 0.17f, 0.14f, 1.00f);
    c[ImGuiCol_TableRowBgAlt]        = ImVec4(1.00f, 1.00f, 1.00f, 0.03f);
    c[ImGuiCol_PlotHistogram]        = ImVec4(0.85f, 0.45f, 0.15f, 1.00f);
    c[ImGuiCol_ModalWindowDimBg]     = ImVec4(0.00f, 0.00f, 0.00f, 0.55f);
    c[ImGuiCol_NavCursor]            = ImVec4(1.00f, 0.62f, 0.25f, 1.00f);
    st.ScaleAllSizes(scale);
}
