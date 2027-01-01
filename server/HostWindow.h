#pragma once
// The Windows side of the host window: a borderless, resizable Direct3D 9 window
// with the launcher's fonts and artwork. Free of engine types, like HostUI.h.
#include <Windows.h>
#include <d3d9.h>
#include <wincodec.h>
#include <functional>
#include <string>
#include <ImGui/imgui.h>
#include <ImGui/imgui_impl_dx9.h>
#include <ImGui/imgui_impl_win32.h>
#include "HostAssets.h"
#include "HostUI.h"
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "gdi32.lib")
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace HostWindow {
    inline HWND Window = nullptr;
    inline IDirect3D9* Direct3D = nullptr;
    inline IDirect3DDevice9* Device = nullptr;
    inline D3DPRESENT_PARAMETERS Present = {};
    inline HostUI::Interface Ui;
    inline bool Lost = false;
    inline int LoadedPictures = 0;

    inline UINT Dpi(HWND window) {
        // Windows 10 and later; older systems use the classic scale.
        auto get = reinterpret_cast<UINT(WINAPI*)(HWND)>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
        return get && window ? get(window) : 96;
    }
    inline LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wide, LPARAM value) {
        if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(window, message, wide, value)) return true;
        switch (message) {
        case WM_NCCALCSIZE:                 // the whole window is ours; keeps snapping and the shadow
            if (wide) {
                if (IsZoomed(window)) {
                    MONITORINFO monitor = { sizeof(monitor) };
                    if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor))
                        reinterpret_cast<NCCALCSIZE_PARAMS*>(value)->rgrc[0] = monitor.rcWork;
                }
                return 0;
            }
            break;
        case WM_NCACTIVATE: return DefWindowProcW(window, message, wide, -1); // no classic frame
        case WM_NCHITTEST: {
            POINT point = { short(LOWORD(value)), short(HIWORD(value)) }; RECT client;
            ScreenToClient(window, &point); GetClientRect(window, &client);
            if (!IsZoomed(window)) {
                const int edge = int(6 * HostUI::S);
                const bool left = point.x < edge, right = point.x >= client.right - edge, top = point.y < edge, bottom = point.y >= client.bottom - edge;
                if (top) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
                if (bottom) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
                if (left) return HTLEFT;
                if (right) return HTRIGHT;
            }
            return Ui.IsDragArea(float(point.x), float(point.y)) ? HTCAPTION : HTCLIENT;
        }
        case WM_GETMINMAXINFO: {
            auto& size = reinterpret_cast<MINMAXINFO*>(value)->ptMinTrackSize;
            size.x = LONG(HostUI::MinWidth * HostUI::S); size.y = LONG(HostUI::MinHeight * HostUI::S);
            return 0;
        }
        case WM_SIZE:
            if (wide != SIZE_MINIMIZED && Device) { Present.BackBufferWidth = LOWORD(value); Present.BackBufferHeight = HIWORD(value); Lost = true; }
            return 0;
        case WM_SYSCOMMAND:
            if ((wide & 0xfff0) == SC_KEYMENU) return 0;
            break;
        case WM_CLOSE:                      // the server must not lose its controls by accident
            Ui.closeRequested = true;
            return 0;
        case WM_ERASEBKGND: return 1;
        }
        return DefWindowProcW(window, message, wide, value);
    }
    inline HRESULT CreateDevice() {
        ZeroMemory(&Present, sizeof(Present));
        Present.Windowed = TRUE; Present.SwapEffect = D3DSWAPEFFECT_DISCARD; Present.BackBufferFormat = D3DFMT_UNKNOWN;
        Present.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
        HRESULT result = D3DERR_INVALIDCALL;
        for (DWORD mode : { D3DCREATE_HARDWARE_VERTEXPROCESSING, D3DCREATE_SOFTWARE_VERTEXPROCESSING }) {
            // FPU_PRESERVE: this thread belongs to the game process.
            result = Direct3D->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, Window, mode | D3DCREATE_FPU_PRESERVE, &Present, &Device);
            if (SUCCEEDED(result) || result == D3DERR_DEVICELOST) break;
        }
        return result;
    }
    // Decodes a bundled picture. A failure only leaves the plain background.
    inline HostUI::Art LoadArt(IWICImagingFactory* factory, const unsigned char* bytes, size_t size) {
        HostUI::Art art; if (!factory) return art;
        IWICStream* stream = nullptr; IWICBitmapDecoder* decoder = nullptr; IWICBitmapFrameDecode* frame = nullptr; IWICFormatConverter* converter = nullptr;
        IDirect3DTexture9* texture = nullptr; UINT width = 0, height = 0; D3DLOCKED_RECT lock;
        bool ready = SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes), DWORD(size)))
            && SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) && SUCCEEDED(decoder->GetFrame(0, &frame))
            && SUCCEEDED(factory->CreateFormatConverter(&converter))
            && SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))
            && SUCCEEDED(converter->GetSize(&width, &height))
            && SUCCEEDED(Device->CreateTexture(width, height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr)) && SUCCEEDED(texture->LockRect(0, &lock, nullptr, 0));
        if (ready) {
            ready = SUCCEEDED(converter->CopyPixels(nullptr, UINT(lock.Pitch), UINT(lock.Pitch) * height, static_cast<BYTE*>(lock.pBits)));
            texture->UnlockRect(0);
        }
        if (ready) { art = { texture, float(width), float(height) }; ++LoadedPictures; } else if (texture) texture->Release();
        if (converter) converter->Release();
        if (frame) frame->Release();
        if (decoder) decoder->Release();
        if (stream) stream->Release();
        return art;
    }
    inline HICON LoadIcon(int size) {      // Windows accepts PNG data for icons
        return CreateIconFromResourceEx(const_cast<PBYTE>(HostAssets::emblem), sizeof(HostAssets::emblem), TRUE, 0x00030000, size, size, LR_DEFAULTCOLOR);
    }
    struct Callbacks {
        std::function<void()> deviceBusy;               // another program holds the screen exclusively
        std::function<void()> opened;                   // after the first frame is visible
        std::function<const HostUI::State&()> state;
        HostUI::Backend* backend = nullptr;
        std::function<bool()> keepRunning = [] { return true; };
    };
    // Runs on its own thread until keepRunning is false. Returns an error, or nothing.
    inline std::string Run(const Callbacks& host) {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        WNDCLASSEXW type = { sizeof(type), CS_CLASSDC | CS_DBLCLKS, Procedure, 0, 0, GetModuleHandleW(nullptr), LoadIcon(GetSystemMetrics(SM_CXICON)), LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"NovaDropHost", nullptr };
        type.hIconSm = LoadIcon(GetSystemMetrics(SM_CXSMICON));
        RegisterClassExW(&type);
        Window = CreateWindowExW(0, type.lpszClassName, L"NOVA DROP Host", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1040, 700, nullptr, nullptr, type.hInstance, nullptr);
        if (!Window) return "Could not create the host window (error " + std::to_string(GetLastError()) + ").";
        // Follow the display scale, but always fit on the screen.
        MONITORINFO monitor = { sizeof(monitor) }; GetMonitorInfoW(MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST), &monitor);
        const float areaWidth = float(monitor.rcWork.right - monitor.rcWork.left), areaHeight = float(monitor.rcWork.bottom - monitor.rcWork.top);
        const float scale = ImClamp(ImMin(Dpi(Window) / 96.f, ImMin(areaWidth / 1060.f, areaHeight / 720.f)), .7f, 3.f);
        HostUI::S = scale;
        const int width = int(1040 * scale), height = int(700 * scale);
        SetWindowPos(Window, nullptr, monitor.rcWork.left + (int(areaWidth) - width) / 2, monitor.rcWork.top + (int(areaHeight) - height) / 2, width, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);

        Direct3D = Direct3DCreate9(D3D_SDK_VERSION);
        if (!Direct3D) return "Direct3D 9 is not available.";
        HRESULT result = CreateDevice();
        for (int attempt = 0; result == D3DERR_DEVICELOST && attempt < 40; ++attempt) {
            if (host.deviceBusy) host.deviceBusy();
            Sleep(100); result = CreateDevice();
        }
        if (FAILED(result)) return "Could not start Direct3D for the host window (error " + std::to_string(result) + ").";

        IMGUI_CHECKVERSION(); ImGui::CreateContext();
        auto& io = ImGui::GetIO(); io.IniFilename = nullptr; io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        using namespace HostAssets;
        HostUI::Setup(scale, { barlowMedium, barlowSemiBold, passionRegular, passionBold, int(sizeof(barlowMedium)), int(sizeof(barlowSemiBold)), int(sizeof(passionRegular)), int(sizeof(passionBold)) });
        ImGui_ImplWin32_Init(Window); ImGui_ImplDX9_Init(Device);
        HostUI::Assets assets;
        {
            IWICImagingFactory* factory = nullptr;
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
            assets.classic = LoadArt(factory, classic, sizeof(classic)); assets.thanos = LoadArt(factory, thanos, sizeof(thanos)); assets.rift = LoadArt(factory, rift, sizeof(rift));
            assets.season4 = LoadArt(factory, season4, sizeof(season4)); assets.emblem = LoadArt(factory, emblem, sizeof(emblem));
            if (factory) factory->Release();
        }
        ShowWindow(Window, SW_SHOWNORMAL);
        // The server starts hidden, which Windows may apply to the first window shown.
        if (!IsWindowVisible(Window)) ShowWindow(Window, SW_SHOWNORMAL);
        UpdateWindow(Window); SetForegroundWindow(Window);
        bool opened = false;
        while (host.keepRunning()) {
            const DWORD start = GetTickCount();
            MSG message;
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
            if (IsIconic(Window)) { Sleep(50); continue; }
            if (Lost) {
                const HRESULT level = Device->TestCooperativeLevel();
                if (level == D3DERR_DEVICELOST) { Sleep(50); continue; }
                ImGui_ImplDX9_InvalidateDeviceObjects();
                if (FAILED(Device->Reset(&Present))) { Sleep(50); continue; }
                Lost = false;
            }
            ImGui_ImplDX9_NewFrame(); ImGui_ImplWin32_NewFrame(); ImGui::NewFrame();
            Ui.maximized = IsZoomed(Window) != 0;
            const auto action = Ui.Draw(host.state(), *host.backend, assets);
            ImGui::Render();
            Device->SetRenderState(D3DRS_ZENABLE, FALSE); Device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE); Device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
            Device->Clear(0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB(12, 6, 26), 1, 0);
            if (SUCCEEDED(Device->BeginScene())) { ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData()); Device->EndScene(); }
            if (Device->Present(nullptr, nullptr, nullptr, nullptr) == D3DERR_DEVICELOST) Lost = true;
            if (!opened) { opened = true; if (host.opened) host.opened(); }
            if (action == HostUI::WindowAction::Minimize) ShowWindow(Window, SW_MINIMIZE);
            else if (action == HostUI::WindowAction::ToggleMaximize) ShowWindow(Window, Ui.maximized ? SW_RESTORE : SW_MAXIMIZE);
            // The game server needs this PC more than the animation does: 60 frames
            // a second in front, 15 while another window has the focus.
            const DWORD budget = GetForegroundWindow() == Window ? 16 : 66, spent = GetTickCount() - start;
            if (spent < budget) Sleep(budget - spent);
        }
        ImGui_ImplDX9_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext();
        for (auto* art : { &assets.classic, &assets.thanos, &assets.rift, &assets.season4, &assets.emblem }) if (art->texture) static_cast<IDirect3DTexture9*>(art->texture)->Release();
        Device->Release(); Device = nullptr; Direct3D->Release(); Direct3D = nullptr;
        DestroyWindow(Window); Window = nullptr;
        if (com) CoUninitialize();
        return {};
    }
}
