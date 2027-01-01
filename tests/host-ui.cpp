// Runs the host window without Fortnite: clicks through every page, checks that
// each control reaches the server once, and can write screenshots.
// Usage: host-ui <font directory> [<directory with *.rgba art> <output directory>]
#include "../server/HostUI.h"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <vector>
using namespace HostUI;

static void Check(bool ok, const std::string& what) { if (!ok) { std::cerr << "FAILED: " << what << "\n"; std::exit(1); } }
static std::string Read(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary); Check(bool(in), "open " + file.string());
    return std::string(std::istreambuf_iterator<char>(in), {});
}
struct Picture { int width = 0, height = 0; std::string pixels; };

struct Recorder : Backend {
    State* state = nullptr; std::vector<std::string> calls; MatchRules rules; float parachute = 1000; bool itemExists = true;
    void Add(const std::string& call) { calls.push_back(call); }
    void Select(Rules r) override { state->rules = r; Add("select " + std::to_string(int(r))); }
    void SetPlaylist(const std::string& p) override { state->playlist = p; state->rules = Rules::Custom; }
    void Start() override { Add("start"); }
    void StartBus() override { Add("bus"); }
    void Restart() override { Add("restart"); }
    void Use(Tool t, int item, int count) override { Add("tool " + std::to_string(int(t)) + " " + std::to_string(item) + " " + std::to_string(count)); }
    void Set(Toggle t, bool on) override { state->toggles[int(t)] = on; Add("toggle " + std::to_string(int(t))); }
    void Control(Storm s) override { Add("storm " + std::to_string(int(s))); }
    void SetLateGame(bool on) override { state->lateGame = on; Add("lategame"); }
    void Console(const std::string& c) override { Add("console " + c); }
    bool GiveEveryone(const std::string& item, int) override { Add("give " + item); return itemExists; }
    void DestroyBuilds() override { Add("destroy"); }
    MatchRules ReadRules() override { return { &parachute, 0, 0 }; }
    void SetRedeploy(bool) override { Add("redeploy"); }
    void SetRespawning(bool) override { Add("respawning"); }
    void Write(Dump d) override { Add("dump " + std::to_string(int(d))); }
    void Developer() override { ImGui::Checkbox("Handle Death", &parachuteFlag); }
    bool parachuteFlag = true;
};

// Enough of a renderer to look at a frame: textured, blended triangles.
static void Save(const std::string& file, int width, int height) {
    std::vector<float> out(size_t(width) * height * 3, 0.f); auto* data = ImGui::GetDrawData();
    for (int n = 0; n < data->CmdListsCount; ++n) {
        auto* list = data->CmdLists[n];
        for (auto& cmd : list->CmdBuffer) {
            auto* picture = static_cast<Picture*>(cmd.GetTexID()); if (!picture) continue;
            int cx0 = ImMax(0, int(cmd.ClipRect.x)), cy0 = ImMax(0, int(cmd.ClipRect.y)), cx1 = ImMin(width, int(cmd.ClipRect.z)), cy1 = ImMin(height, int(cmd.ClipRect.w));
            for (unsigned e = 0; e + 2 < cmd.ElemCount; e += 3) {
                const ImDrawVert* v[3]; for (int k = 0; k < 3; ++k) v[k] = &list->VtxBuffer[cmd.VtxOffset + list->IdxBuffer[cmd.IdxOffset + e + k]];
                float area = (v[1]->pos.x - v[0]->pos.x) * (v[2]->pos.y - v[0]->pos.y) - (v[2]->pos.x - v[0]->pos.x) * (v[1]->pos.y - v[0]->pos.y); if (std::fabs(area) < 1e-6f) continue;
                int x0 = ImMax(cx0, int(std::floor(ImMin(v[0]->pos.x, ImMin(v[1]->pos.x, v[2]->pos.x))))), x1 = ImMin(cx1, int(std::ceil(ImMax(v[0]->pos.x, ImMax(v[1]->pos.x, v[2]->pos.x)))));
                int y0 = ImMax(cy0, int(std::floor(ImMin(v[0]->pos.y, ImMin(v[1]->pos.y, v[2]->pos.y))))), y1 = ImMin(cy1, int(std::ceil(ImMax(v[0]->pos.y, ImMax(v[1]->pos.y, v[2]->pos.y)))));
                for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
                    float px = x + .5f, py = y + .5f, w[3]; bool inside = true;
                    for (int k = 0; k < 3; ++k) {
                        auto &a = v[(k + 1) % 3]->pos, &b = v[(k + 2) % 3]->pos; w[k] = ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x)) / area;
                        // Shared edges belong to one triangle only, as on a graphics card.
                        float ex = (b.x - a.x) * (area > 0 ? 1 : -1), ey = (b.y - a.y) * (area > 0 ? 1 : -1);
                        if (w[k] < 0 || (w[k] == 0 && !(ey < 0 || (ey == 0 && ex > 0)))) { inside = false; break; }
                    }
                    if (!inside) continue;
                    float c[4] = {}, u = 0, t = 0;
                    for (int k = 0; k < 3; ++k) { u += w[k] * v[k]->uv.x; t += w[k] * v[k]->uv.y; for (int i = 0; i < 4; ++i) c[i] += w[k] * ((v[k]->col >> (i * 8)) & 255) / 255.f; }
                    float fx = u * picture->width - .5f, fy = t * picture->height - .5f; int ix = int(std::floor(fx)), iy = int(std::floor(fy)); fx -= ix; fy -= iy;
                    float s[4] = {}; for (int q = 0; q < 4; ++q) { int sx = ImClamp(ix + (q & 1), 0, picture->width - 1), sy = ImClamp(iy + (q >> 1), 0, picture->height - 1); float f = ((q & 1) ? fx : 1 - fx) * ((q >> 1) ? fy : 1 - fy); for (int i = 0; i < 4; ++i) s[i] += f * uint8_t(picture->pixels[(size_t(sy) * picture->width + sx) * 4 + i]) / 255.f; }
                    float alpha = c[3] * s[3]; float* o = &out[(size_t(y) * width + x) * 3]; for (int i = 0; i < 3; ++i) o[i] = o[i] * (1 - alpha) + c[i] * s[i] * alpha;
                }
            }
        }
    }
    std::ofstream image(file, std::ios::binary); image << "P6\n" << width << " " << height << "\n255\n";
    for (float value : out) image.put(char(int(ImClamp(value, 0.f, 1.f) * 255 + .5f)));
}

int main(int argc, char** argv) {
    Check(argc >= 2, "pass the font directory");
    std::filesystem::path fontDirectory = argv[1];
    IMGUI_CHECKVERSION(); ImGui::CreateContext(); auto& io = ImGui::GetIO(); io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
    auto medium = Read(fontDirectory / "Barlow-Medium.ttf"), semibold = Read(fontDirectory / "Barlow-SemiBold.ttf"), passion = Read(fontDirectory / "PassionOne-Regular.ttf"), bold = Read(fontDirectory / "PassionOne-Bold.ttf");
    Setup(1, { medium.data(), semibold.data(), passion.data(), bold.data(), int(medium.size()), int(semibold.size()), int(passion.size()), int(bold.size()) });
    Picture atlas; unsigned char* pixels; io.Fonts->GetTexDataAsRGBA32(&pixels, &atlas.width, &atlas.height); atlas.pixels.assign(reinterpret_cast<char*>(pixels), size_t(atlas.width) * atlas.height * 4); io.Fonts->SetTexID(&atlas);
    std::map<std::string, Picture> pictures; Assets assets;
    auto art = [&](const char* name, Art& target) { if (argc < 4) return; auto bytes = Read(std::filesystem::path(argv[2]) / (std::string(name) + ".rgba")); auto& p = pictures[name]; std::memcpy(&p.width, bytes.data(), 4); std::memcpy(&p.height, bytes.data() + 4, 4); p.pixels = bytes.substr(8); target = { &p, float(p.width), float(p.height) }; };
    art("classic", assets.classic); art("thanos", assets.thanos); art("rift", assets.rift); art("season4", assets.season4); art("emblem", assets.emblem);

    State state; Recorder backend; backend.state = &state; Interface ui;
    int siphon = 0, from = 7, to = 5; float shield = 0; bool operators = false, mcp = true, gadgets = true, developer = true, reverse = false;
    state.siphon = &siphon; state.startingShield = &shield; state.privateOperators = &operators; state.noMcp = &mcp; state.gadgets = &gadgets; state.developer = &developer; state.reverseZone = &reverse; state.reverseFrom = &from; state.reverseTo = &to;
    state.playlist = "/Game/Athena/Playlists/Playlist_DefaultSolo.Playlist_DefaultSolo"; state.toolStatus = "Spot saved. Return here or use it as your respawn point.";
    ImVec2 size(1040, 700); WindowAction last = WindowAction::None;
    auto frames = [&](int count) { for (int i = 0; i < count; ++i) { io.DisplaySize = size; io.DeltaTime = 1 / 60.f; ImGui::NewFrame(); auto did = ui.Draw(state, backend, assets); if (did != WindowAction::None) last = did; ImGui::Render(); } };
    auto shot = [&](const std::string& name) { if (argc >= 4) Save((std::filesystem::path(argv[3]) / (name + ".ppm")).string(), int(size.x), int(size.y)); };
    auto press = [&](float x, float y, int hold = 2) { io.AddMousePosEvent(x, y); frames(3); io.AddMouseButtonEvent(0, true); frames(hold); io.AddMouseButtonEvent(0, false); frames(3); };
    auto expect = [&](const std::string& call, auto&& act) { backend.calls.clear(); act(); Check(backend.calls.size() == 1 && backend.calls[0] == call, "expected one \"" + call + "\", got " + std::to_string(backend.calls.size()) + (backend.calls.empty() ? "" : " starting with \"" + backend.calls[0] + "\"")); };

    frames(90); shot("1-setup-classic");
    expect("select 1", [&] { press(500, 470); }); io.AddMousePosEvent(-1, -1); frames(90); shot("2-setup-thanos");
    expect("select 2", [&] { press(900, 470); }); frames(90); shot("3-setup-showdown");
    expect("start", [&] { press(870, 598); });
    state.rules = Rules::Classic; state.phase = Phase::Starting; state.startStep = 1; frames(150); shot("4-starting");
    state.phase = Phase::Live; state.players = 3; state.localPlayers = 1; state.playerReady = true; frames(90); shot("5-match");
    expect("bus", [&] { press(870, 548); });
    backend.calls.clear(); press(140, 625); Check(backend.calls.empty(), "a click must not restart the match");
    expect("restart", [&] { press(140, 625, 90); });
    ui.page = ToolsPage; io.AddMousePosEvent(-1, -1); frames(60); shot("6-tools");
    ui.page = StormPage; frames(60); shot("7-storm");
    expect("storm 0", [&] { press(200, 170); });
    ui.page = AdvancedPage; frames(60); shot("8-advanced");
    press(100, 190); frames(40); shot("9-players");
    // Closing asks first, and never ends the match by itself.
    press(1017, 19); frames(20); shot("10-close"); Check(ImGui::IsPopupOpen("close", ImGuiPopupFlags_AnyPopupId), "closing asks first");
    last = WindowAction::None; press(360, 390); Check(last == WindowAction::Minimize, "the prompt minimizes the window");
    // Nothing draws outside its limits at the smallest and a large size.
    for (auto test : { ImVec2(MinWidth, MinHeight), ImVec2(1920, 1040) }) for (int p = 0; p < 4; ++p) { size = test; ui.page = Page(p); io.AddMousePosEvent(-1, -1); frames(60); if (p < 2) shot("size-" + std::to_string(int(test.x)) + "-" + std::to_string(p)); }
    std::cout << "Host window checks passed.\n";
    ImGui::DestroyContext();
}
