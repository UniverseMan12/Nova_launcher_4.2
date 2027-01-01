// Opens the real host window on Windows: Direct3D, bundled pictures, resizing
// and closing. Writes screenshots to the given directory.
#include "../server/HostWindow.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <vector>
#pragma comment(lib, "user32.lib")

static void Check(bool ok, const char* what) { if (!ok) { std::cerr << "FAILED: " << what << std::endl; std::_Exit(1); } }

struct Quiet : HostUI::Backend {
    void Select(HostUI::Rules) override {} void SetPlaylist(const std::string&) override {} void Start() override {} void StartBus() override {} void Restart() override {}
    void Use(HostUI::Tool, int, int) override {} void Set(HostUI::Toggle, bool) override {} void Control(HostUI::Storm) override {} void SetLateGame(bool) override {}
    void Console(const std::string&) override {} bool GiveEveryone(const std::string&, int) override { return true; } void DestroyBuilds() override {}
    HostUI::MatchRules ReadRules() override { return {}; } void SetRedeploy(bool) override {} void SetRespawning(bool) override {} void Write(HostUI::Dump) override {} void Developer() override {}
};

// Copies the window from the screen; returns how many different colours it shows.
static int Capture(const std::string& file) {
    RECT area; GetWindowRect(HostWindow::Window, &area);
    const int width = (area.right - area.left) & ~3, height = area.bottom - area.top;
    BITMAPINFOHEADER info = { sizeof(info), width, height, 1, 24, BI_RGB, DWORD(width * height * 3) };
    HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen); void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(memory, reinterpret_cast<BITMAPINFO*>(&info), DIB_RGB_COLORS, &pixels, nullptr, 0);
    auto old = SelectObject(memory, bitmap); BitBlt(memory, 0, 0, width, height, screen, area.left, area.top, SRCCOPY); GdiFlush();
    std::vector<bool> seen(1 << 15); int colors = 0; auto* p = static_cast<unsigned char*>(pixels);
    for (int i = 0; i < width * height; ++i) { int key = (p[i * 3] >> 3) | (p[i * 3 + 1] >> 3) << 5 | (p[i * 3 + 2] >> 3) << 10; if (!seen[key]) { seen[key] = true; ++colors; } }
    BITMAPFILEHEADER header = {}; header.bfType = 0x4d42; header.bfOffBits = sizeof(header) + sizeof(info); header.bfSize = header.bfOffBits + info.biSizeImage;
    std::ofstream out(file, std::ios::binary); out.write(reinterpret_cast<char*>(&header), sizeof(header)); out.write(reinterpret_cast<char*>(&info), sizeof(info)); out.write(static_cast<char*>(pixels), info.biSizeImage);
    SelectObject(memory, old); DeleteObject(bitmap); DeleteDC(memory); ReleaseDC(nullptr, screen);
    return colors;
}

int main(int, char** arguments) {
    const std::string folder = arguments[1]; HostUI::State state; Quiet backend; bool opened = false; int frame = 0;
    HostWindow::Callbacks host; host.backend = &backend; host.opened = [&] { opened = true; }; host.state = [&]() -> const HostUI::State& { return state; };
    const DWORD start = GetTickCount();
    host.keepRunning = [&] {
        ++frame;
        if (frame == 60) {
            Check(opened && IsWindowVisible(HostWindow::Window), "the window is visible although the process started hidden");
            Check(HostWindow::LoadedPictures == 5, "all bundled pictures load");
            Check(HostWindow::LoadIcon(32) != nullptr, "the icon loads");
            const int colors = Capture(folder + "/1-setup.bmp"); std::cout << "Colours: " << colors << ", scale: " << HostUI::S << std::endl; Check(colors > 300, "the artwork is drawn");
            state.phase = HostUI::Phase::Live; state.players = 2; state.localPlayers = 1; state.playerReady = true; state.toolStatus = "Ready."; HostWindow::Ui.page = HostUI::ToolsPage;
        }
        if (frame == 120) { Capture(folder + "/2-tools.bmp"); ShowWindow(HostWindow::Window, SW_MAXIMIZE); HostWindow::Ui.page = HostUI::MatchPage; }
        if (frame == 180) { Check(IsZoomed(HostWindow::Window) && Capture(folder + "/3-maximized.bmp") > 300, "drawing continues after a resize"); ShowWindow(HostWindow::Window, SW_RESTORE); PostMessageW(HostWindow::Window, WM_CLOSE, 0, 0); }
        if (frame == 240) { Check(IsWindow(HostWindow::Window), "closing asks first"); Capture(folder + "/4-close.bmp"); }
        Check(GetTickCount() - start < 50000, "frames are drawn in time");
        return frame < 245;
    };
    const auto error = HostWindow::Run(host);
    Check(error.empty(), error.c_str()); std::cout << "Host window opened, resized and closed. Frames: " << frame << std::endl;
}
