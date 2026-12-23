// The launcher (docs/DISTRIBUTION.md): updates the game, finds the player's
// Battlefront II and Galaxies installs with their permission, extracts the
// assets, and starts the game. A Win32 window drawn with Dear ImGui on D3D11.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shellapi.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include "app.h"
#include "extract/process.h"
#include "install.h"
#include "theme.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swap_chain = nullptr;
ID3D11RenderTargetView* g_target = nullptr;
UINT g_resize_w = 0, g_resize_h = 0;

void create_target() {
    ID3D11Texture2D* back = nullptr;
    g_swap_chain->GetBuffer(0, IID_PPV_ARGS(&back));
    if (back) {
        g_device->CreateRenderTargetView(back, nullptr, &g_target);
        back->Release();
    }
}

void release_target() {
    if (g_target) {
        g_target->Release();
        g_target = nullptr;
    }
}

bool create_device(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate = {60, 1};
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL level;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
                                               D3D11_SDK_VERSION, &sd, &g_swap_chain, &g_device, &level, &g_context);
    if (hr == DXGI_ERROR_UNSUPPORTED) {  // no GPU driver: software
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                           &sd, &g_swap_chain, &g_device, &level, &g_context);
    }
    if (FAILED(hr)) {
        return false;
    }
    create_target();
    return true;
}

void release_device() {
    release_target();
    if (g_swap_chain) g_swap_chain->Release();
    if (g_context) g_context->Release();
    if (g_device) g_device->Release();
}

LRESULT WINAPI wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam)) {
        return true;
    }
    switch (msg) {
    case WM_SIZE:
        if (wparam != SIZE_MINIMIZED) {
            g_resize_w = LOWORD(lparam);
            g_resize_h = HIWORD(lparam);
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wparam & 0xfff0) == SC_KEYMENU) {  // no ALT menu
            return 0;
        }
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

// A dark title bar in space's color (Windows 11; older ones keep theirs).
void dark_title_bar(HWND hwnd) {
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    const COLORREF caption = RGB(3, 5, 11);
    DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
}

// The command line after the exe.
std::vector<std::wstring> command_args() {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> out;
    for (int i = 1; argv && i < argc; ++i) {
        out.emplace_back(argv[i]);
    }
    LocalFree(argv);
    return out;
}

// The value after `name`, or empty.
std::wstring arg_value(const std::vector<std::wstring>& args, const wchar_t* name) {
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == name) {
            return args[i + 1];
        }
    }
    return {};
}

// `--preview <screen>`: the launcher's design with sample state (App::preview).
std::string preview_screen(const std::vector<std::wstring>& args) {
    std::string out;
    for (const wchar_t c : arg_value(args, L"--preview")) {
        out += char(c < 128 ? c : '?');
    }
    return out;
}

// `--remove-install <dir> --after <pid> [--keep-assets]`: the uninstaller's
// second half, run from a copy in %TEMP% (App::do_uninstall) once the
// installed launcher has exited. No window: a message at the end. Then the
// copy has itself deleted.
int remove_install_main(const std::vector<std::wstring>& args) {
    namespace fs = std::filesystem;
    const fs::path dir = arg_value(args, L"--remove-install");
    const std::wstring after = arg_value(args, L"--after");
    if (!after.empty()) {
        if (HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, DWORD(std::wcstoul(after.c_str(), nullptr, 10)))) {
            WaitForSingleObject(parent, 30000);
            CloseHandle(parent);
        }
    }
    std::error_code ec;
    int code = 0;
    if (dir.empty() || !fs::exists(dir / "launcher.exe", ec)) {
        MessageBoxW(nullptr, (L"There's no SWBFO install in " + dir.wstring() + L".").c_str(), L"SWBFO",
                    MB_ICONERROR);
        code = 1;
    } else {
        const bool keep = std::find(args.begin(), args.end(), L"--keep-assets") != args.end();
        const std::string err = swbfo::launcher::remove_install(dir, keep);
        if (err.empty()) {
            swbfo::launcher::unregister_install(dir);
            MessageBoxW(nullptr,
                        keep ? L"SWBFO was uninstalled. The files converted from your games were kept, so installing "
                               L"it in the same folder again skips that step."
                             : L"SWBFO was uninstalled.",
                        L"SWBFO", MB_ICONINFORMATION);
        } else {
            MessageBoxW(nullptr,
                        (L"Couldn't remove all of SWBFO: " + swbfo::extract::widen(err) +
                         L".\n\nClose the game if it's running, then uninstall it again.")
                            .c_str(),
                        L"SWBFO", MB_ICONWARNING);
            code = 1;
        }
    }
    // This copy, once it has exited.
    wchar_t self[MAX_PATH * 4] = {};
    GetModuleFileNameW(nullptr, self, DWORD(std::size(self)));
    std::wstring cmd = L"cmd.exe /d /c ping -n 3 127.0.0.1 >nul & del /f /q \"" + std::wstring(self) + L"\"";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return code;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    const std::vector<std::wstring> args = command_args();
    if (!arg_value(args, L"--remove-install").empty()) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        const int code = remove_install_main(args);
        CoUninitialize();
        return code;
    }
    // One launcher per install.
    wchar_t exe_path[MAX_PATH * 4] = {};
    GetModuleFileNameW(nullptr, exe_path, DWORD(std::size(exe_path)));
    std::wstring mutex_name = L"Local\\SwbfoLauncher_";
    for (const wchar_t c : std::wstring(exe_path)) {
        mutex_name += (c == L'\\' || c == L':') ? L'_' : c;
    }
    HANDLE single = CreateMutexW(nullptr, TRUE, mutex_name.substr(0, 250).c_str());
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // A launcher that just updated itself starts the new one while it exits.
        if (WaitForSingleObject(single, 5000) == WAIT_TIMEOUT) {
            if (std::find(args.begin(), args.end(), L"--uninstall") != args.end()) {
                MessageBoxW(nullptr, L"Close the SWBFO launcher (and the game), then uninstall again.", L"SWBFO",
                            MB_ICONINFORMATION);
            }
            return 0;
        }
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ImGui_ImplWin32_EnableDpiAwareness();

    WNDCLASSEXW wc{sizeof(wc), CS_CLASSDC, wnd_proc, 0, 0, instance, LoadIconW(instance, MAKEINTRESOURCEW(1)),
                   LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"SwbfoLauncher", nullptr};
    RegisterClassExW(&wc);
    const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));
    // Room for the ready screen's three columns (account, play, news), within the work area.
    RECT work{0, 0, 1920, 1040};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int win_w = std::min(int(1200 * scale), int(work.right - work.left));
    const int win_h = std::min(int(740 * scale), int(work.bottom - work.top));
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"SWBFO", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, win_w,
                              win_h, nullptr, nullptr, instance, nullptr);
    dark_title_bar(hwnd);
    if (!create_device(hwnd)) {
        release_device();
        MessageBoxW(nullptr, L"Couldn't start Direct3D 11.", L"SWBFO", MB_ICONERROR);
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    swbfo::launcher::theme::setup(scale);
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);

    swbfo::launcher::App app{std::filesystem::path(exe_path)};
    if (const std::string screen = preview_screen(args); !screen.empty()) {
        app.preview(screen);
    } else {
        app.start(args);
    }

    // start() may have handed over to the installed launcher already.
    bool running = !app.finished();
    if (running) {
        ShowWindow(hwnd, show);
        UpdateWindow(hwnd);
    }
    while (running) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            running = running && msg.message != WM_QUIT;
        }
        if (!running) {
            break;
        }
        if (g_resize_w && g_resize_h) {
            release_target();
            g_swap_chain->ResizeBuffers(0, g_resize_w, g_resize_h, DXGI_FORMAT_UNKNOWN, 0);
            g_resize_w = g_resize_h = 0;
            create_target();
        }
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        running = app.frame();
        ImGui::Render();
        const float clear[4] = {0.012f, 0.020f, 0.043f, 1};
        g_context->OMSetRenderTargets(1, &g_target, nullptr);
        g_context->ClearRenderTargetView(g_target, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_swap_chain->Present(1, 0);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    release_device();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
    if (single) {
        ReleaseMutex(single);
        CloseHandle(single);
    }
    return 0;
}
