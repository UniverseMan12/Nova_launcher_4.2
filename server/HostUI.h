#pragma once
// NOVA DROP host window. Draws the interface with Dear ImGui only: no engine or
// Windows types, so tests/host-ui.cpp can run it without Fortnite.
#include <ImGui/imgui.h>
#include <ImGui/imgui_internal.h>
#include <ImGui/imgui_stdlib.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include "LocalToolsCatalog.h"

namespace HostUI {
    enum class Phase { Setup, Starting, Live };
    enum class Rules { Classic, Thanos, Showdown, Custom };
    enum class Tool { Respawn, Heal, Reset, SaveSpot, ReturnSpot, ForgetSpot, SpawnItem, Loot, Kit, ClearInventory, ClearLoot, Ammo, Materials, ClearBuilds };
    enum class Toggle { Practice, AutoHeal, Ammo, Materials };
    enum class Storm { Start, Pause, Skip, Shrink, SkipShrink };
    enum class Dump { Objects, Skins, Playlists, Weapons };

    struct State {
        Phase phase = Phase::Setup;
        int startStep = 0;                  // 0 requested, 1 island loaded, 2 open
        Rules rules = Rules::Classic;
        std::string playlist;
        bool playlistMissing = false, busStarted = false, lateGame = false, canRestart = true;
        int players = 0;                    // everyone connected to this server
        int localPlayers = 0;               // the host's own game
        bool playerReady = false, hasSpot = false;
        bool toggles[4] = {};
        int spawnedLoot = 0;
        std::string toolStatus, showdownInfo;
        // Live settings edited in place.
        int* siphon = nullptr; float* startingShield = nullptr;
        bool *privateOperators = nullptr, *noMcp = nullptr, *gadgets = nullptr, *developer = nullptr;
        bool *reverseZone = nullptr; int *reverseFrom = nullptr, *reverseTo = nullptr;
    };
    struct MatchRules { float* parachute = nullptr; int redeploy = -1, respawning = -1; }; // -1: not in this build

    struct Backend {
        virtual ~Backend() = default;
        virtual void Select(Rules) = 0;
        virtual void SetPlaylist(const std::string&) = 0;
        virtual void Start() = 0;
        virtual void StartBus() = 0;
        virtual void Restart() = 0;
        virtual void Use(Tool, int item, int count) = 0;
        virtual void Set(Toggle, bool) = 0;
        virtual void Control(Storm) = 0;
        virtual void SetLateGame(bool) = 0;
        virtual void Console(const std::string&) = 0;
        virtual bool GiveEveryone(const std::string& item, int count) = 0;
        virtual void DestroyBuilds() = 0;
        virtual MatchRules ReadRules() = 0;
        virtual void SetRedeploy(bool) = 0;
        virtual void SetRespawning(bool) = 0;
        virtual void Write(Dump) = 0;
        virtual void Developer() = 0;       // draws upstream's debugging fields
    };
    struct Art { ImTextureID texture = nullptr; float width = 1, height = 1; };
    struct Assets { Art classic, thanos, rift, season4, emblem; };
    enum class WindowAction { None, Minimize, ToggleMaximize };

    // ---------------------------------------------------------------- theme
    inline float S = 1.f;                   // pixels per design unit
    inline ImFont *Body, *Strong, *Small, *Heading, *Display, *Action;
    inline float Fade = 1.f;                // alpha of the page being drawn
    constexpr float TitleHeight = 50, FooterHeight = 38, Gutter = 36;
    constexpr float MinWidth = 960, MinHeight = 660;

    inline ImU32 C(unsigned rgb, float alpha = 1.f) {
        return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, int(ImClamp(alpha * Fade, 0.f, 1.f) * 255.f + .5f));
    }
    inline ImVec4 V(unsigned rgb, float alpha = 1.f) {
        return ImVec4(((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, alpha);
    }
    constexpr unsigned White = 0xffffff, Soft = 0xddd3ea, Quiet = 0xb9abca, Gold = 0xffe53b, GoldDark = 0xb98a00, GoldInk = 0x241300, Good = 0x3ff0c4, Bad = 0xff6b62;

    struct Look { Art Assets::* art; float focusX, focusY, anchorX, anchorY, zoom; unsigned tint, theme, deep, ember; };
    inline constexpr Look Looks[] = {
        { &Assets::classic, .56f, .47f, .74f, .46f, 1.06f, 0xf4dcff, 0xff5d8f, 0x1c0a2b, 0xff9e57 },
        { &Assets::thanos,  .60f, .46f, .74f, .50f, 1.12f, 0xd2b8ff, 0xffc75a, 0x170d2e, 0xffc75c },
        { &Assets::thanos,  .50f, .42f, .74f, .46f, 1.55f, 0xb07cff, 0xc07bff, 0x12062a, 0xcc75ff },
        { &Assets::rift,    .48f, .53f, .74f, .52f, 1.34f, 0xdce6ff, 0x7db4ff, 0x0c0e2e, 0x9ecbff }
    };

    struct Fonts { const void *medium, *semibold, *passion, *passionBold; int mediumSize, semiboldSize, passionSize, passionBoldSize; };
    inline void Setup(float scale, const Fonts& data) {
        S = scale;
        auto& io = ImGui::GetIO();
        ImFontConfig config; config.FontDataOwnedByAtlas = false;
        static const ImWchar text[] = { 0x20, 0x7e, 0xa0, 0xff, 0x2013, 0x2026, 0 };
        static const ImWchar caps[] = { 0x20, 0x5a, 0 };
        auto add = [&](const void* bytes, int size, float px, const ImWchar* ranges) {
            return io.Fonts->AddFontFromMemoryTTF(const_cast<void*>(bytes), size, std::floor(px * S), &config, ranges);
        };
        Body = add(data.medium, data.mediumSize, 18, text);
        Strong = add(data.semibold, data.semiboldSize, 18, text);
        Small = add(data.medium, data.mediumSize, 16, text);
        Heading = add(data.passion, data.passionSize, 27, text);
        Display = add(data.passionBold, data.passionBoldSize, 92, caps);
        Action = add(data.passionBold, data.passionBoldSize, 30, text);

        auto& style = ImGui::GetStyle();
        style = ImGuiStyle();
        style.WindowPadding = ImVec2(0, 0); style.WindowBorderSize = 0;
        style.FramePadding = ImVec2(12, 8); style.ItemSpacing = ImVec2(10, 10); style.ItemInnerSpacing = ImVec2(10, 6);
        style.FrameRounding = 5; style.FrameBorderSize = 1; style.PopupRounding = 7; style.ScrollbarSize = 10; style.ScrollbarRounding = 5; style.GrabRounding = 4;
        style.ScaleAllSizes(S);
        auto* c = style.Colors;
        c[ImGuiCol_Text] = V(White); c[ImGuiCol_TextDisabled] = V(Quiet);
        c[ImGuiCol_WindowBg] = c[ImGuiCol_ChildBg] = V(0, 0); c[ImGuiCol_PopupBg] = V(0x1a1030, .98f);
        c[ImGuiCol_Border] = V(White, .16f); c[ImGuiCol_BorderShadow] = V(0, 0);
        c[ImGuiCol_FrameBg] = V(0, .34f); c[ImGuiCol_FrameBgHovered] = V(0, .45f); c[ImGuiCol_FrameBgActive] = V(0, .55f);
        c[ImGuiCol_Button] = V(White, .13f); c[ImGuiCol_ButtonHovered] = V(White, .24f); c[ImGuiCol_ButtonActive] = V(White, .32f);
        c[ImGuiCol_CheckMark] = V(Gold); c[ImGuiCol_TextSelectedBg] = V(Gold, .35f); c[ImGuiCol_NavHighlight] = V(Gold);
        c[ImGuiCol_ScrollbarBg] = V(0, 0); c[ImGuiCol_ScrollbarGrab] = V(White, .22f); c[ImGuiCol_ScrollbarGrabHovered] = V(White, .34f); c[ImGuiCol_ScrollbarGrabActive] = V(White, .44f);
        c[ImGuiCol_Separator] = V(White, .16f); c[ImGuiCol_ModalWindowDimBg] = V(0x05020c, .68f);
    }

    // ---------------------------------------------------------------- motion
    inline std::unordered_map<ImGuiID, float> Motion;
    // Eases a stored value towards target; starts at the target unless given a start.
    inline float Ease(const char* id, float target, float speed = 12.f, float start = -1e9f) {
        auto key = ImGui::GetID(id);
        auto found = Motion.find(key);
        if (found == Motion.end()) found = Motion.emplace(key, start > -1e8f ? start : target).first;
        float step = 1.f - std::exp(-speed * ImMin(ImGui::GetIO().DeltaTime, .1f));
        found->second += (target - found->second) * step;
        if (std::fabs(target - found->second) < .001f) found->second = target;
        return found->second;
    }
    inline float Now() { return float(ImGui::GetTime()); }
    inline float Random(float n) { float v = std::sin(n * 127.1f) * 43758.547f; return v - std::floor(v); }
    inline float Out(float t) { t = 1.f - ImClamp(t, 0.f, 1.f); return 1.f - t * t * t * t; }

    // --------------------------------------------------------------- drawing
    inline ImDrawList* D() { return ImGui::GetWindowDrawList(); }
    inline ImVec2 P(float x, float y) { return ImVec2(x * S, y * S); }
    inline ImVec2 Measure(ImFont* font, const char* text, float wrap = 0) { return font->CalcTextSizeA(font->FontSize, FLT_MAX, wrap, text); }
    inline void Text(ImFont* font, ImVec2 at, ImU32 color, const char* text, float wrap = 0) {
        D()->AddText(font, font->FontSize, ImVec2(std::floor(at.x), std::floor(at.y)), color, text, nullptr, wrap);
    }
    inline void Skew(int from, float baseY, float amount = .123f) {
        auto& vertices = D()->VtxBuffer;
        for (int i = from; i < vertices.Size; ++i) vertices[i].pos.x += (baseY - vertices[i].pos.y) * amount;
    }
    inline void Glow(ImVec2 at, float radius, unsigned color, float alpha) {
        auto* d = D(); constexpr int n = 28; const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        d->PrimReserve(n * 3, n + 1);
        auto base = ImDrawIdx(d->_VtxCurrentIdx);
        d->PrimWriteVtx(at, uv, C(color, alpha));
        for (int i = 0; i < n; ++i) {
            float a = i * 2.f * IM_PI / n;
            d->PrimWriteVtx(ImVec2(at.x + std::cos(a) * radius, at.y + std::sin(a) * radius), uv, C(color, 0));
        }
        for (int i = 0; i < n; ++i) { d->PrimWriteIdx(base); d->PrimWriteIdx(ImDrawIdx(base + 1 + i)); d->PrimWriteIdx(ImDrawIdx(base + 1 + (i + 1) % n)); }
    }
    inline void Gradient(ImVec2 a, ImVec2 b, ImU32 tl, ImU32 tr, ImU32 br, ImU32 bl) { D()->AddRectFilledMultiColor(a, b, tl, tr, br, bl); }
    // Covers a rectangle without ever sampling past the edge of the picture.
    inline void Cover(const Art& art, ImVec2 a, ImVec2 b, ImVec2 focus, ImVec2 anchor, float zoom, ImU32 tint, float rounding = 0) {
        if (!art.texture) return;
        float view = (b.x - a.x) / (b.y - a.y), image = art.width / art.height;
        ImVec2 size = view < image ? ImVec2(view / image, 1) : ImVec2(1, image / view);
        size.x /= zoom; size.y /= zoom;
        ImVec2 uv(ImClamp(focus.x - anchor.x * size.x, 0.f, 1 - size.x), ImClamp(focus.y - anchor.y * size.y, 0.f, 1 - size.y));
        D()->AddImageRounded(art.texture, a, b, uv, ImVec2(uv.x + size.x, uv.y + size.y), tint, rounding);
    }
    inline void Chevrons(ImVec2 at, float size, ImU32 (*color)(int)) {
        for (int i = 0; i < 3; ++i) {
            float x = at.x + i * size * .62f;
            ImVec2 points[] = { { x, at.y - size * .5f }, { x + size * .42f, at.y }, { x, at.y + size * .5f } };
            D()->AddPolyline(points, 3, color(i), 0, 2.6f * S);
        }
    }

    // -------------------------------------------------------------- controls
    struct Hit { bool clicked, hovered, held; float hover; };
    inline Hit Touch(const char* id, ImVec2 a, ImVec2 size, bool enabled = true, float rounding = 6) {
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(id);
        ImGui::BeginDisabled(!enabled);
        bool clicked = ImGui::InvisibleButton("hit", size);
        bool hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
        if (ImGui::IsItemFocused() && GImGui->NavDisableHighlight == false)
            D()->AddRect(ImVec2(a.x - 3 * S, a.y - 3 * S), ImVec2(a.x + size.x + 3 * S, a.y + size.y + 3 * S), C(Gold), rounding * S, 0, 2 * S);
        ImGui::EndDisabled();
        float hover = Ease("hover", hovered ? 1.f : 0.f, 16);
        ImGui::PopID();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        return { clicked && enabled, hovered, held, hover };
    }
    inline float ButtonWidth(const char* label) { return Measure(Strong, label).x + 34 * S; }
    inline bool Button(const char* label, ImVec2 a, float width = 0, bool enabled = true, bool accent = false, const char* id = nullptr) {
        ImVec2 size(width > 0 ? width : ButtonWidth(label), 38 * S);
        auto hit = Touch(id ? id : label, a, size, enabled);
        float lift = hit.held ? 1.f * S : -2.f * S * hit.hover, dim = enabled ? 1.f : .42f;
        ImVec2 p(a.x, a.y + lift), q(a.x + size.x, a.y + size.y + lift);
        D()->AddRectFilled(p, q, accent ? C(hit.hovered ? 0xfff07c : Gold, dim) : C(White, (.13f + .11f * hit.hover) * dim), 5 * S);
        auto text = Measure(Strong, label);
        Text(Strong, ImVec2(p.x + (size.x - text.x) / 2, p.y + (size.y - text.y) / 2), C(accent ? GoldInk : White, dim), label);
        return hit.clicked;
    }
    // The one big action of a page.
    inline bool Primary(const char* label, ImVec2 a, ImVec2 size, bool enabled = true) {
        auto hit = Touch(label, a, size, enabled, 4);
        float press = Ease((std::string(label) + "press").c_str(), hit.held ? 1.f : 0.f, 26), dim = enabled ? 1.f : .45f;
        float y = a.y - 3 * S * hit.hover + 6 * S * press, lip = 6 * S + 3 * S * hit.hover - 6 * S * press;
        if (enabled) Glow(ImVec2(a.x + size.x / 2, a.y + size.y * .8f), size.x * .62f, Gold, .13f + .05f * std::sin(Now() * 2.2f) + .12f * hit.hover);
        int from = D()->VtxBuffer.Size;
        D()->AddRectFilled(ImVec2(a.x, y + lip), ImVec2(a.x + size.x, y + size.y + lip), C(GoldDark, dim), 6 * S);
        D()->AddRectFilled(ImVec2(a.x, y), ImVec2(a.x + size.x, y + size.y), C(hit.hovered ? 0xfff07c : Gold, dim), 6 * S);
        if (enabled) {                      // a light sweeps across now and then
            float sweep = std::fmod(Now(), 4.2f) / .9f;
            if (sweep < 1) {
                D()->PushClipRect(ImVec2(a.x + 4 * S, y), ImVec2(a.x + size.x - 4 * S, y + size.y), true);
                float x = a.x - 60 * S + (size.x + 120 * S) * sweep;
                Gradient(ImVec2(x - 30 * S, y), ImVec2(x, y + size.y), C(White, 0), C(White, .55f), C(White, .55f), C(White, 0));
                Gradient(ImVec2(x, y), ImVec2(x + 30 * S, y + size.y), C(White, .55f), C(White, 0), C(White, 0), C(White, .55f));
                D()->PopClipRect();
            }
        }
        Skew(from, a.y + size.y, .08f);
        auto text = Measure(Action, label);
        float block = text.x + 14 * S + 31 * S, x = a.x + (size.x - block) / 2 + 2 * S;
        Text(Action, ImVec2(x, y + (size.y - text.y) / 2), C(GoldInk, dim), label);
        static bool moving; moving = enabled;
        Chevrons(ImVec2(x + text.x + 14 * S, y + size.y / 2), 15 * S, [](int i) { return C(GoldInk, moving ? .35f + .65f * ImMax(0.f, std::sin(Now() * 4.5f - i * .8f)) : .35f); });
        return hit.clicked;
    }
    inline bool Switch(const char* label, const char* hint, bool value, ImVec2 a, float width, bool enabled = true) {
        auto hit = Touch(label, a, ImVec2(width, 46 * S), enabled);
        float on = Ease((std::string(label) + "on").c_str(), value ? 1.f : 0.f, 16), dim = enabled ? 1.f : .45f;
        Text(Strong, a, C(White, dim), label);
        Text(Small, ImVec2(a.x, a.y + 21 * S), C(Quiet, dim), hint);
        ImVec2 p(a.x + width - 46 * S, a.y + 6 * S), q(p.x + 46 * S, p.y + 25 * S);
        D()->AddRectFilled(p, q, C(White, (.16f + .08f * hit.hover) * dim), 13 * S);
        D()->AddRectFilled(p, q, C(Gold, on * dim), 13 * S);
        float knob = (8.5f + (hit.held ? 1.f : 0.f)) * S;
        D()->AddCircleFilled(ImVec2(p.x + (12.5f + 21 * on) * S, p.y + 12.5f * S), knob, on > .5f ? C(GoldInk, dim) : C(White, dim), 24);
        return hit.clicked;
    }
    inline bool Link(const char* label, ImVec2 a, bool enabled = true) {
        auto size = Measure(Strong, label);
        auto hit = Touch(label, a, size, enabled, 3);
        auto color = hit.hovered ? C(Gold) : C(White, enabled ? 1.f : .45f);
        Text(Strong, a, color, label);
        D()->AddLine(ImVec2(a.x, a.y + size.y + S), ImVec2(a.x + size.x, a.y + size.y + S), C(hit.hovered ? Gold : White, .35f + .65f * hit.hover), S);
        return hit.clicked;
    }
    // Destructive actions fill up while held, so a stray click does nothing.
    inline bool HoldButton(const char* label, ImVec2 a, float width, bool enabled = true) {
        ImVec2 size(width, 38 * S);
        auto hit = Touch(label, a, size, enabled);
        ImGui::PushID(label); auto key = ImGui::GetID("hold"); ImGui::PopID();
        float& held = Motion[key];
        bool fired = false;
        if (hit.held && enabled) { if (held >= 0) { held += ImGui::GetIO().DeltaTime / .9f; if (held >= 1) { fired = true; held = -1; } } }
        else held = held < 0 ? 0 : ImMax(0.f, held - ImGui::GetIO().DeltaTime * 4);
        D()->AddRectFilled(a, ImVec2(a.x + size.x, a.y + size.y), C(White, (.13f + .11f * hit.hover) * (enabled ? 1.f : .42f)), 5 * S);
        if (held > 0) D()->AddRectFilled(a, ImVec2(a.x + size.x * held, a.y + size.y), C(Bad, .85f), 5 * S);
        auto text = Measure(Strong, label);
        Text(Strong, ImVec2(a.x + (size.x - text.x) / 2, a.y + (size.y - text.y) / 2), C(White, enabled ? 1.f : .42f), label);
        return fired;
    }
    inline void Headline(const char* first, const char* second, unsigned theme, ImVec2 a, float age) {
        const float line = 78 * S;
        for (int i = 0; i < 2; ++i) {
            float in = Out((age - i * .09f) / .75f), y = a.y + i * line;
            const char* text = i ? second : first;
            D()->PushClipRect(ImVec2(a.x - 20 * S, y - 2 * S), ImVec2(a.x + 2000 * S, y + 92 * S), true);
            int from = D()->VtxBuffer.Size;
            Text(Display, ImVec2(a.x, y + (1 - in) * line + 5 * S), C(0x000000, .38f), text);
            Text(Display, ImVec2(a.x, y + (1 - in) * line), C(i ? theme : White), text);
            Skew(from, a.y + 2 * line);
            D()->PopClipRect();
        }
    }
    inline void Dot(ImVec2 at, unsigned color, bool pulse) {
        if (pulse) { float t = std::fmod(Now(), 1.5f) / 1.5f; D()->AddCircleFilled(at, (4 + 9 * t) * S, C(color, .5f * (1 - t)), 24); }
        D()->AddCircleFilled(at, 4 * S, C(color), 20);
    }

    // ------------------------------------------------------------- interface
    enum Page { MatchPage, ToolsPage, StormPage, AdvancedPage };
    class Interface {
    public:
        bool closeRequested = false;        // set by the window when the user closes it
        bool maximized = false;
        Page page = MatchPage;

        WindowAction Draw(const State& state, Backend& backend, const Assets& assets) {
            auto& io = ImGui::GetIO();
            width = io.DisplaySize.x; height = io.DisplaySize.y; action = WindowAction::None; Fade = 1;
            ImGui::SetNextWindowPos(ImVec2(0, 0)); ImGui::SetNextWindowSize(io.DisplaySize);
            ImGui::PushFont(Body);
            ImGui::Begin("NOVA DROP Host", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
            if (state.phase != lastPhase || state.busStarted != lastBus) { if (state.phase != lastPhase && page != AdvancedPage) page = MatchPage; lastPhase = state.phase; lastBus = state.busStarted; entered = Now(); }
            if (state.phase != Phase::Live && page != MatchPage && page != AdvancedPage) page = MatchPage;
            if (page != lastPage) { lastPage = page; entered = Now(); }
            if (state.rules != lastRules) { lastRules = state.rules; headlineAt = Now(); }

            int scene = page == MatchPage && state.phase != Phase::Starting ? (state.rules == Rules::Showdown ? 2 : state.rules == Rules::Thanos ? 1 : 0) : 3;
            Backdrop(assets, scene);
            TitleBar(state, assets);
            float in = Out((Now() - entered) / .55f);
            Fade = in; rise = (1 - in) * 24 * S;
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImMax(in, .01f));
            if (page == AdvancedPage) Advanced(state, backend);
            else if (state.phase == Phase::Setup) SetupPage(state, backend, assets);
            else if (state.phase == Phase::Starting) Starting(state);
            else if (page == ToolsPage) Tools(state, backend);
            else if (page == StormPage) Zone(state, backend);
            else Match(state, backend);
            ImGui::PopStyleVar();
            Fade = 1; rise = 0;
            Footer(state);
            ClosePrompt(state);
            ImGui::End();
            ImGui::PopFont();
            return action;
        }
        // Screen areas the window may be dragged by, in pixels.
        bool IsDragArea(float x, float y) const { return y < TitleHeight * S && x > navEnd && x < width - 138 * S; }

    private:
        float width = 0, height = 0, rise = 0, navEnd = 0, entered = 0, headlineAt = 0, sceneAt = -10;
        int scene = -1, oldScene = -1, item = 1, stack = 1, section = 0, giveCount = 1;
        bool lastBus = false, customOpen = false;
        Phase lastPhase = Phase::Setup; Page lastPage = MatchPage; Rules lastRules = Rules::Classic;
        WindowAction action = WindowAction::None;
        std::string playlist, command, giveItem, lastToolStatus, notice; float toolStatusAt = -10, noticeAt = -10;

        float Left() const { return Gutter * S; }
        float Right() const { return width - Gutter * S; }
        float Bottom() const { return height - FooterHeight * S; }
        const Look& Theme() const { return Looks[scene < 0 ? 0 : scene]; }

        void DrawScene(const Assets& assets, int index, float alpha, float zoom) {
            auto& look = Looks[index]; float t = Now();
            auto mouse = ImGui::GetIO().MousePos;
            float mx = ImGui::IsMousePosValid() ? ImClamp(mouse.x / width - .5f, -.5f, .5f) : 0, my = ImGui::IsMousePosValid() ? ImClamp(mouse.y / height - .5f, -.5f, .5f) : 0;
            mx = Ease("parallax-x", mx, 4); my = Ease("parallax-y", my, 4);
            float outer = Fade; Fade = alpha;
            Cover(assets.*look.art, ImVec2(0, 0), ImVec2(width, height),
                ImVec2(look.focusX + std::sin(t * .11f) * .005f + mx * .018f, look.focusY + std::cos(t * .09f) * .005f + my * .014f),
                ImVec2(look.anchorX, look.anchorY), look.zoom * (1.03f + .018f * std::sin(t * .13f) + zoom), C(look.tint));
            Fade = outer;
        }
        void Backdrop(const Assets& assets, int wanted) {
            if (scene != wanted) { oldScene = scene; scene = wanted; sceneAt = Now(); }
            auto& look = Theme(); ImVec2 end(width, height); auto* d = D(); float t = Now(), change = (t - sceneAt) / .8f;
            d->AddRectFilled(ImVec2(0, 0), end, C(look.deep));
            if (change < 1 && oldScene >= 0) DrawScene(assets, oldScene, 1, 0);
            DrawScene(assets, scene, ImClamp(change, 0.f, 1.f), .12f * (1 - Out(change)));
            bool hero = page == MatchPage;
            Gradient(ImVec2(0, 0), ImVec2(width * .62f, height), C(look.deep, .90f), C(look.deep, 0), C(look.deep, 0), C(look.deep, .90f));
            Gradient(ImVec2(0, height * .34f), end, C(look.deep, 0), C(look.deep, 0), C(look.deep, .97f), C(look.deep, .97f));
            Gradient(ImVec2(0, 0), ImVec2(width, 110 * S), C(look.deep, .78f), C(look.deep, .78f), C(look.deep, 0), C(look.deep, 0));
            float shade = Ease("shade", hero ? 0.f : .66f, 7);
            if (shade > 0) d->AddRectFilled(ImVec2(0, 0), end, C(look.deep, shade));
            // Embers rise through the picture; a comet falls now and then.
            for (int i = 0; i < 34; ++i) {
                float life = std::fmod(t * (.035f + .05f * Random(i + 3.f)) + Random(float(i)), 1.f);
                float x = (.34f + .7f * Random(i + 9.f)) * width + std::sin(t * .7f + i) * 16 * S, y = height * (1.02f - life * .95f);
                float r = (.9f + 1.9f * Random(i + 5.f)) * S, a = std::sin(life * IM_PI) * (hero ? .85f : .3f);
                Glow(ImVec2(x, y), r * 5, look.ember, a * .35f); d->AddCircleFilled(ImVec2(x, y), r, C(look.ember, a), 8);
            }
            float cycle = std::fmod(t, 7.5f) / 1.5f;
            if (hero && cycle < 1) {
                float seed = std::floor(t / 7.5f); ImVec2 head((1.08f - cycle * .5f) * width, (.02f + .2f * Random(seed) + cycle * .42f) * height), dir(.84f, -.54f), side(.54f, .84f);
                float length = 190 * S, a = std::sin(cycle * IM_PI);
                const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
                d->PrimReserve(3, 3); auto base = ImDrawIdx(d->_VtxCurrentIdx);
                d->PrimWriteIdx(base); d->PrimWriteIdx(ImDrawIdx(base + 1)); d->PrimWriteIdx(ImDrawIdx(base + 2));
                d->PrimWriteVtx(ImVec2(head.x + side.x * 2.5f * S, head.y + side.y * 2.5f * S), uv, C(look.ember, a));
                d->PrimWriteVtx(ImVec2(head.x - side.x * 2.5f * S, head.y - side.y * 2.5f * S), uv, C(look.ember, a));
                d->PrimWriteVtx(ImVec2(head.x + dir.x * length, head.y + dir.y * length), uv, C(look.ember, 0));
                Glow(head, 15 * S, 0xfff0d0, a);
            }
        }
        void TitleBar(const State& state, const Assets& assets) {
            auto* d = D(); float middle = TitleHeight * S / 2;
            if (assets.emblem.texture) d->AddImage(assets.emblem.texture, ImVec2(18 * S, middle - 15 * S), ImVec2(48 * S, middle + 15 * S));
            auto brand = Measure(Action, "NOVA DROP"); float size = 23 * S, ratio = size / Action->FontSize;
            d->AddText(Action, size, ImVec2(57 * S, middle - size / 2), C(White), "NOVA DROP");
            float x = 57 * S + brand.x * ratio + 9 * S;
            auto host = Measure(Small, "HOST");
            d->AddRectFilled(ImVec2(x, middle - 9 * S), ImVec2(x + host.x + 12 * S, middle + 9 * S), C(Gold), 3 * S);
            Text(Small, ImVec2(x + 6 * S, middle - host.y / 2), C(GoldInk), "HOST");
            x += host.x + 44 * S;
            struct { const char* label; Page page; bool live; } tabs[] = { { "Match", MatchPage, false }, { "Tools", ToolsPage, true }, { "Storm", StormPage, true }, { "Advanced", AdvancedPage, false } };
            float markX = 0, markW = 0;
            for (auto& tab : tabs) {
                if (tab.live && state.phase != Phase::Live) continue;
                auto text = Measure(Strong, tab.label);
                auto hit = Touch(tab.label, ImVec2(x - 6 * S, 8 * S), ImVec2(text.x + 12 * S, TitleHeight * S - 16 * S));
                Text(Strong, ImVec2(x, middle - text.y / 2), C(page == tab.page || hit.hovered ? White : Soft), tab.label);
                if (page == tab.page) { markX = x; markW = text.x; }
                if (hit.clicked) page = tab.page;
                x += text.x + 28 * S;
            }
            navEnd = x;
            markX = Ease("mark-x", markX, 15); markW = Ease("mark-w", markW, 15);
            int from = d->VtxBuffer.Size;
            d->AddRectFilled(ImVec2(markX, TitleHeight * S - 11 * S), ImVec2(markX + markW, TitleHeight * S - 8 * S), C(Gold)); Skew(from, TitleHeight * S - 8 * S, .6f);
            // Window buttons
            for (int i = 0; i < 3; ++i) {
                ImVec2 a(width - (3 - i) * 46 * S, 0), c(a.x + 23 * S, middle);
                auto hit = Touch(i == 0 ? "Minimize" : i == 1 ? "Maximize" : "Close", a, ImVec2(46 * S, TitleHeight * S), true, 0);
                if (hit.hover > 0) d->AddRectFilled(a, ImVec2(a.x + 46 * S, TitleHeight * S), i == 2 ? C(0xe23b3b, hit.hover) : C(White, .14f * hit.hover));
                auto color = C(hit.hovered ? White : Soft); float r = 5 * S;
                if (i == 0) d->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), color, 1.4f * S);
                else if (i == 1) { if (maximized) d->AddRect(ImVec2(c.x - r + 3 * S, c.y - r - S), ImVec2(c.x + r + 2 * S, c.y + r - 3 * S), color, 0, 0, 1.2f * S); d->AddRect(ImVec2(c.x - r, c.y - r + (maximized ? 2 * S : 0)), ImVec2(c.x + r - (maximized ? 2 * S : 0), c.y + r), color, 0, 0, 1.4f * S); }
                else { d->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), color, 1.4f * S); d->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), color, 1.4f * S); }
                if (hit.clicked) { if (i == 0) action = WindowAction::Minimize; else if (i == 1) action = WindowAction::ToggleMaximize; else closeRequested = true; }
            }
            const char* status = state.phase == Phase::Setup ? "Waiting for you" : state.phase == Phase::Starting ? "Starting" : "Server open";
            auto text = Measure(Small, status); float sx = width - 156 * S - text.x;
            if (sx > navEnd + 20 * S) { Dot(ImVec2(sx - 13 * S, middle), state.phase == Phase::Live ? Good : Gold, state.phase != Phase::Setup); Text(Small, ImVec2(sx, middle - text.y / 2), C(Soft), status); }
        }
        void Footer(const State& state) {
            float y = Bottom();
            D()->AddLine(ImVec2(Left(), y), ImVec2(Right(), y), C(White, .14f), S);
            const char* text = Now() - noticeAt < 6 && !notice.empty() ? notice.c_str()
                : state.phase == Phase::Setup ? "Keep NOVA DROP open while you host." : state.phase == Phase::Starting ? "Fortnite opens once the server is ready."
                : "To stop hosting, click Stop session in NOVA DROP.";
            Text(Small, ImVec2(Left(), y + 10 * S), C(Now() - noticeAt < 6 ? White : Quiet), text);
            const char* credit = "Game server: Project Reboot"; auto size = Measure(Small, credit);
            Text(Small, ImVec2(Right() - size.x, y + 10 * S), C(Quiet, .8f), credit);
        }
        void Notice(const char* text) { notice = text; noticeAt = Now(); }

        void Hero(const char* first, const char* second, const char* text, float top) {
            float age = Now() - ImMax(entered, headlineAt);
            Headline(first, second, Theme().theme, ImVec2(Left(), top), age);
            float in = Out((age - .16f) / .7f), outer = Fade; Fade *= in;
            Text(Body, ImVec2(Left() + 2 * S, top + 176 * S + (1 - in) * 20 * S), C(Soft), text, 430 * S);
            Fade = outer;
        }
        void SetupPage(const State& state, Backend& backend, const Assets& assets) {
            bool showdown = state.rules == Rules::Showdown, thanos = state.rules == Rules::Thanos, custom = state.rules == Rules::Custom;
            float dock = Bottom() - 96 * S + rise, cardsHeight = 136 * S, cards = dock - 54 * S - cardsHeight;
            Hero(showdown ? "INFINITY." : thanos ? "WIELD" : custom ? "YOUR" : "OPEN", showdown ? "YOUR WAY." : thanos ? "THE POWER." : custom ? "PLAYLIST." : "THE ISLAND.",
                showdown ? "One random Thanos. Ten second chances. A fixed endgame arena." : thanos ? "The whole island. Find the Infinity Gauntlet. Become Thanos." : custom ? "Your own playlist path, started as written." : "Choose your rules, start the server, then drop in.",
                TitleHeight * S + ImMax(18 * S, (cards - TitleHeight * S - 232 * S) / 2));
            struct { Rules rules; const char *title, *text; const Art& art; ImVec2 focus; float zoom; unsigned tint; } posters[] = {
                { Rules::Classic, "Classic", "The original island and practice tools", assets.season4, ImVec2(.5f, .38f), 1, 0xffffff },
                { Rules::Thanos, "Thanos", "Full island, find the Infinity Gauntlet", assets.thanos, ImVec2(.64f, .34f), 1, 0xffffff },
                { Rules::Showdown, "Infinity Showdown", "Random Thanos, ten respawns", assets.thanos, ImVec2(.47f, .42f), 1.75f, 0xc896ff } };
            float space = 12 * S, total = ImMin(Right() - Left(), 1180 * S) - 2 * space, grow[3], sum = 0, x = Left();
            for (int i = 0; i < 3; ++i) sum += grow[i] = Ease(posters[i].title, state.rules == posters[i].rules ? 1.6f : 1.f, 9);
            for (int i = 0; i < 3; ++i) {
                auto& poster = posters[i]; bool selected = state.rules == poster.rules; float w = total * grow[i] / sum;
                ImVec2 a(x, cards), b(x + w, cards + cardsHeight); x += w + space;
                auto hit = Touch(poster.title, a, ImVec2(w, cardsHeight), true, 9);
                D()->AddRectFilled(a, b, C(Theme().deep), 9 * S);
                unsigned shade = selected || hit.hovered ? poster.tint : poster.tint == 0xffffff ? 0xb4b0c0 : 0x8d6bb8;
                Cover(poster.art, a, b, poster.focus, ImVec2(.5f, .5f), poster.zoom * (1 + .07f * hit.hover), C(shade), 9 * S);
                D()->PushClipRect(a, b, true);
                Gradient(ImVec2(a.x, a.y + cardsHeight * .25f), ImVec2(b.x, b.y - 9 * S), C(Theme().deep, 0), C(Theme().deep, 0), C(Theme().deep, .9f), C(Theme().deep, .9f));
                D()->AddRectFilled(ImVec2(a.x, b.y - 9 * S), b, C(Theme().deep, .9f), 9 * S, ImDrawFlags_RoundCornersBottom);
                Text(Heading, ImVec2(a.x + 15 * S, b.y - 57 * S), C(White), poster.title);
                Text(Small, ImVec2(a.x + 15 * S, b.y - 29 * S), C(Soft), poster.text);
                if (i) { ImVec2 tag(b.x - 57 * S, a.y + 11 * S); D()->AddRectFilled(tag, ImVec2(tag.x + 46 * S, tag.y + 20 * S), C(Gold, selected ? 1.f : .7f), 3 * S); auto m = Measure(Small, "Alpha"); Text(Small, ImVec2(tag.x + (46 * S - m.x) / 2, tag.y + (20 * S - m.y) / 2), C(GoldInk), "Alpha"); }
                D()->PopClipRect();
                float ring = Ease((std::string(poster.title) + "ring").c_str(), selected ? 1.f : 0.f, 14);
                if (ring > 0) D()->AddRect(ImVec2(a.x - 2 * S, a.y - 2 * S), ImVec2(b.x + 2 * S, b.y + 2 * S), C(Gold, ring), 10 * S, 0, 3 * S);
                if (hit.clicked) { backend.Select(poster.rules); customOpen = false; }
            }
            const char* note = showdown ? "Random Thanos, 10 respawns, retained loot and a fixed arena. Experimental."
                : thanos ? "Full map, Gauntlet drop and a normal storm. No Showdown respawns. Experimental."
                : custom ? "Practice tools work as in Classic." : "Solo practice or a private match with friends.";
            Text(Small, ImVec2(Left(), cards + cardsHeight + 13 * S), C(Soft), note);
            ImVec2 size(262 * S, 62 * S);
            if (Primary("Start server", ImVec2(Right() - size.x - 6 * S, dock + 4 * S), size)) { if (customOpen && !playlist.empty() && !showdown) backend.SetPlaylist(playlist); backend.Start(); }
            if (!customOpen) {
                if (Link("Use another playlist", ImVec2(Left(), dock + 24 * S))) { customOpen = true; playlist = state.playlist; }
            } else {
                Text(Small, ImVec2(Left(), dock - 2 * S), C(state.playlistMissing ? Bad : Soft), state.playlistMissing ? "This playlist is not in Fortnite 4.2. Check the path." : "Playlist path");
                ImGui::SetCursorScreenPos(ImVec2(Left(), dock + 22 * S)); ImGui::SetNextItemWidth(ImMin(470 * S, Right() - Left() - size.x - 130 * S));
                if (ImGui::InputText("##playlist", &playlist)) backend.SetPlaylist(playlist);
                ImVec2 edge = ImGui::GetItemRectMax();
                if (Link("Cancel", ImVec2(edge.x + 14 * S, dock + 31 * S))) { customOpen = false; backend.Select(Rules::Classic); }
            }
            if (!customOpen && state.playlistMissing) Text(Small, ImVec2(Left(), dock + 52 * S), C(Bad), "These rules are not in this Fortnite build. Choose another card.");
        }
        void Starting(const State& state) {
            Hero("HOLD", "TIGHT.", "Loading the island for everyone. This can take a minute.", TitleHeight * S + 44 * S);
            // The same flight route as the launcher: a glider passes each finished step.
            const char* names[] = { "Server", "Island", "Open" };
            ImVec2 a(Left() + 24 * S, height * .62f + rise), b(ImMin(Right() - 60 * S, Left() + 800 * S), height * .76f + rise);
            auto at = [&](float t) { return ImBezierCubicCalc(a, ImVec2(a.x + (b.x - a.x) * .35f, a.y + 4 * S), ImVec2(a.x + (b.x - a.x) * .6f, b.y - 8 * S), b, t); };
            float progress = Ease("route", ImClamp(state.startStep / 2.f + (state.startStep < 2 ? .32f * (1 - std::exp(-(Now() - entered) * .09f)) : 0), 0.f, 1.f), 2.2f, 0);
            for (int i = 0; i < 74; i += 2) { float t = i / 74.f; D()->AddLine(at(t), at(t + 1 / 74.f), C(t < progress ? Gold : White, t < progress ? .95f : .38f), 2.2f * S); }
            for (int i = 0; i < 3; ++i) {
                auto p = at(i / 2.f); bool done = progress >= i / 2.f - .001f; auto text = Measure(Small, names[i]);
                if (done) D()->AddCircleFilled(p, 6 * S, C(Gold), 24); else { D()->AddCircleFilled(p, 5.5f * S, C(Looks[3].deep), 24); D()->AddCircle(p, 5.5f * S, C(White, .7f), 24, 1.8f * S); }
                Text(Small, ImVec2(p.x - text.x / 2, p.y + 15 * S), C(done ? White : Quiet), names[i]);
            }
            auto p = at(progress); p.y -= 27 * S + std::sin(Now() * 2.4f) * 3 * S; float sway = std::sin(Now() * 1.7f) * 3 * S;
            Glow(ImVec2(p.x, p.y), 44 * S, Gold, .25f);
            D()->PathArcTo(ImVec2(p.x + sway, p.y + 3 * S), 17 * S, IM_PI, IM_PI * 2, 20); D()->PathFillConvex(C(Gold));
            for (int i = -1; i <= 1; ++i) D()->AddLine(ImVec2(p.x + sway + i * 15 * S, p.y + 3 * S), ImVec2(p.x, p.y + 17 * S), C(White, .85f), 1.3f * S);
            D()->AddCircleFilled(ImVec2(p.x, p.y + 18 * S), 3.6f * S, C(White), 16);
        }
        void Match(const State& state, Backend& backend) {
            bool showdown = state.rules == Rules::Showdown;
            float dock = Bottom() - 148 * S + rise;
            Hero(state.busStarted ? "BUS IS" : "ISLAND", state.busStarted ? "AWAY." : "IS OPEN.",
                showdown && state.busStarted ? state.showdownInfo.c_str() : state.busStarted ? "Good luck out there. Restart when you want another round." : "Press Play in Fortnite. Start the bus when everyone is on the island.",
                TitleHeight * S + ImMax(24 * S, (dock - TitleHeight * S - 250 * S) / 2));
            char number[16]; std::snprintf(number, sizeof number, "%d", state.players);
            static int shown = -1; static float changed = -10; if (shown != state.players) { shown = state.players; changed = Now(); }
            float pop = 1 - Out((Now() - changed) / .5f);
            auto size = Measure(Display, number);
            int from = D()->VtxBuffer.Size;
            Text(Display, ImVec2(Left(), dock - 10 * S - pop * 14 * S), pop > .05f ? C(Gold) : C(White), number); Skew(from, dock + 70 * S);
            float x = Left() + size.x + 22 * S;
            Text(Heading, ImVec2(x, dock + 9 * S), C(White), state.players == 1 ? "player connected" : "players connected");
            Text(Small, ImVec2(x, dock + 40 * S), C(Soft), state.players ? showdown ? "10 respawns each. Thanos is chosen at random." : "Start the bus when everyone is here." : "Nobody has joined yet. Press Play in Fortnite.");
            ImVec2 big(262 * S, 62 * S);
            if (!state.busStarted) {
                if (Primary("Start Bus", ImVec2(Right() - big.x - 6 * S, dock + 4 * S), big)) backend.StartBus();
                const char* hint = state.lateGame ? "The bus leaves straight away." : "The bus leaves after 10 seconds."; auto m = Measure(Small, hint);
                Text(Small, ImVec2(Right() - 6 * S - big.x / 2 - m.x / 2, dock + 84 * S), C(Quiet), hint);
            }
            if (state.canRestart && HoldButton("Hold to restart match", ImVec2(Left(), dock + 92 * S), 210 * S)) { backend.Restart(); Notice("Restarting the match."); }
        }
        float ColumnTitle(const char* title, float x, float y) { Text(Heading, ImVec2(x, y), C(White), title); return y + 42 * S; }
        void PageTitle(const char* title) {
            int from = D()->VtxBuffer.Size; float size = 56 * S, y = TitleHeight * S + 14 * S + rise;
            D()->AddText(Display, size, ImVec2(Left(), y), C(White), title); Skew(from, y + size);
        }
        void Tools(const State& state, Backend& backend) {
            PageTitle("TOOLS");
            float y = TitleHeight * S + 90 * S + rise, gap = 34 * S, total = ImMin(Right() - Left(), 1240 * S), side = (total - 2 * gap) * .29f, center = total - 2 * gap - 2 * side;
            if (state.rules == Rules::Showdown) {
                Text(Heading, ImVec2(Left(), y), C(White), "Off during Infinity Showdown");
                Text(Body, ImVec2(Left(), y + 38 * S), C(Soft), "Showdown hands out its own loot, respawns and Thanos. Restart with Classic or Thanos rules from the launcher to use the practice tools.", 560 * S); return;
            }
            bool one = state.localPlayers == 1, alive = one && state.playerReady;
            auto flip = [&](Toggle which, const char* label, const char* hint, ImVec2 at) { bool on = state.toggles[int(which)]; if (Switch(label, hint, on, at, side)) backend.Set(which, !on); };
            // You
            float x = Left(), cy = ColumnTitle("You", x, y), half = (side - 8 * S) / 2;
            flip(Toggle::Practice, "Practice respawn", "Keep your items after death", ImVec2(x, cy)); cy += 58 * S;
            flip(Toggle::AutoHeal, "Auto-heal", "Refill health and shield", ImVec2(x, cy)); cy += 64 * S;
            if (Button("Respawn", ImVec2(x, cy), half, one)) backend.Use(Tool::Respawn, 0, 1);
            if (Button("Heal", ImVec2(x + half + 8 * S, cy), half, alive)) backend.Use(Tool::Heal, 0, 1);
            cy += 46 * S;
            if (Button("Save spot", ImVec2(x, cy), half, alive)) backend.Use(Tool::SaveSpot, 0, 1);
            if (Button("Go to spot", ImVec2(x + half + 8 * S, cy), half, alive && state.hasSpot)) backend.Use(Tool::ReturnSpot, 0, 1);
            cy += 46 * S;
            if (HoldButton("Hold for full reset", ImVec2(x, cy), side, one)) backend.Use(Tool::Reset, 0, 1);
            cy += 48 * S;
            if (state.hasSpot) { if (Link("Forget saved spot", ImVec2(x, cy + 2 * S))) backend.Use(Tool::ForgetSpot, 0, 1); }
            else Text(Small, ImVec2(x, cy), C(Quiet), "Reset also takes off the Gauntlet.");
            // Items
            x += side + gap; cy = ColumnTitle("Items", x, y);
            static const unsigned rarity[] = { 0xffc75a, 0x4aa8ff, 0xffa238, 0xb9bcc4, 0xffa238, 0xffa238, 0x6fd63f, 0x4aa8ff, 0x6fd63f, 0xb9bcc4 };
            float cell = (center - 8 * S) / 2, row = 41 * S;
            for (int i = 0; i < LocalTools::CatalogSize; ++i) {
                ImVec2 a(x + (i % 2) * (cell + 8 * S), cy + (i / 2) * (row + 6 * S)), b(a.x + cell, a.y + row);
                auto& entry = LocalTools::Catalog[i]; bool selected = item == i;
                auto hit = Touch(entry.label, a, ImVec2(cell, row));
                float on = Ease((std::string(entry.label) + "on").c_str(), selected ? 1.f : 0.f, 16);
                D()->AddRectFilled(a, b, C(0, .34f), 5 * S); D()->AddRectFilled(a, b, C(rarity[i % 10], .10f + .10f * hit.hover + .22f * on), 5 * S);
                D()->AddRectFilled(a, ImVec2(a.x + (4 + 2 * on) * S, b.y), C(rarity[i % 10]), 5 * S, ImDrawFlags_RoundCornersLeft);
                if (on > 0) D()->AddRect(a, b, C(Gold, on), 5 * S, 0, 2 * S);
                // "SCAR - Legendary" becomes a name; the edge colour shows the rarity.
                std::string name = entry.label; auto cut = name.find(" - "); if (cut == std::string::npos) cut = name.find(" ("); if (cut != std::string::npos) name.resize(cut);
                auto m = Measure(Strong, name.c_str()); D()->PushClipRect(a, b, true); Text(Strong, ImVec2(a.x + 15 * S, a.y + (row - m.y) / 2), C(White), name.c_str()); D()->PopClipRect();
                if (hit.clicked) { item = i; stack = ImMin(stack, entry.maxStack); }
            }
            cy += ((LocalTools::CatalogSize + 1) / 2) * (row + 6 * S) + 6 * S;
            int most = LocalTools::Catalog[item].maxStack; stack = ImClamp(stack, 1, most);
            if (Button("-", ImVec2(x, cy), 36 * S, stack > 1)) --stack;
            char count[16]; std::snprintf(count, sizeof count, "%d", stack); auto m = Measure(Action, count);
            Text(Action, ImVec2(x + 60 * S - m.x / 2, cy + 19 * S - m.y / 2), C(White), count);
            if (Button("+", ImVec2(x + 84 * S, cy), 36 * S, stack < most)) ++stack;
            if (Button("Spawn item", ImVec2(x + 134 * S, cy), center - 134 * S, alive, true)) backend.Use(Tool::SpawnItem, item, stack);
            cy += 46 * S;
            if (Button("Chest loot", ImVec2(x, cy), cell, alive)) backend.Use(Tool::Loot, 0, 1);
            if (Button("Starter kit", ImVec2(x + cell + 8 * S, cy), cell, alive)) backend.Use(Tool::Kit, 0, 1);
            cy += 46 * S; char loot[48]; std::snprintf(loot, sizeof loot, "Clear loot (%d/%d)", state.spawnedLoot, LocalTools::LootLimit);
            if (Button(loot, ImVec2(x, cy), cell, alive && state.spawnedLoot > 0, false, "clear-loot")) backend.Use(Tool::ClearLoot, 0, 1);
            if (HoldButton("Hold: clear inventory", ImVec2(x + cell + 8 * S, cy), cell, one)) backend.Use(Tool::ClearInventory, 0, 1);
            // Supplies
            x += center + gap; cy = ColumnTitle("Building & ammo", x, y);
            flip(Toggle::Ammo, "Infinite ammo", "Refills twice a second", ImVec2(x, cy)); cy += 58 * S;
            flip(Toggle::Materials, "Infinite materials", "Wood, stone and metal", ImVec2(x, cy)); cy += 64 * S;
            if (Button("Refill ammo", ImVec2(x, cy), side, alive)) backend.Use(Tool::Ammo, 0, 1);
            cy += 46 * S;
            if (Button("Refill materials", ImVec2(x, cy), side, alive)) backend.Use(Tool::Materials, 0, 1);
            cy += 46 * S;
            if (HoldButton("Hold: clear player builds", ImVec2(x, cy), side, alive)) backend.Use(Tool::ClearBuilds, 0, 1);
            cy += 48 * S;
            Text(Small, ImVec2(x, cy), C(Quiet), "Map buildings are kept.");
            // Feedback
            if (state.toolStatus != lastToolStatus) { lastToolStatus = state.toolStatus; toolStatusAt = Now(); }
            float fresh = 1 - ImClamp((Now() - toolStatusAt) / 1.6f, 0.f, 1.f), sy = Bottom() - 24 * S;
            const char* connection = state.localPlayers == 0 ? "Join your match to use the tools." : state.localPlayers > 1 ? "The tools need exactly one player on this PC." : !state.playerReady ? "Waiting for your player. Respawn if you are out." : lastToolStatus.c_str();
            Dot(ImVec2(Left() + 5 * S, sy), alive ? Good : Gold, fresh > 0);
            auto line = Measure(Small, connection); Text(Small, ImVec2(Left() + 20 * S, sy - line.y / 2), fresh > .4f ? C(Gold) : C(Soft), connection);
        }
        void Zone(const State& state, Backend& backend) {
            PageTitle("STORM");
            float y = TitleHeight * S + 96 * S + rise, w = 380 * S, x = Left();
            struct { const char *label, *text; Storm storm; } rows[] = {
                { "Start the storm", "Begin the first circle now", Storm::Start }, { "Pause", "Hold the circle where it is", Storm::Pause },
                { "Skip to next circle", "Jump one phase ahead", Storm::Skip }, { "Close the circle", "Start shrinking now", Storm::Shrink }, { "Finish closing", "Snap to the final size of this phase", Storm::SkipShrink } };
            static float used[5] = { -10, -10, -10, -10, -10 };
            bool showdown = state.rules == Rules::Showdown;
            if (showdown) { Text(Heading, ImVec2(x, y), C(White), "Showdown runs its own storm"); Text(Body, ImVec2(x, y + 38 * S), C(Soft), "The arena stays fixed for the whole match.", w); }
            else for (int i = 0; i < 5; ++i) {
                ImVec2 a(x, y + i * 72 * S), b(x + w, a.y + 62 * S); auto hit = Touch(rows[i].label, a, ImVec2(w, 62 * S), true, 7); float flash = 1 - ImClamp((Now() - used[i]) / .7f, 0.f, 1.f);
                D()->AddRectFilled(a, b, C(0, .32f), 7 * S); D()->AddRectFilled(a, b, C(0xa05cff, .14f + .20f * hit.hover), 7 * S); if (flash > 0) D()->AddRectFilled(a, b, C(Gold, flash * .8f), 7 * S);
                Text(Strong, ImVec2(a.x + 18 * S, a.y + 10 * S), C(White), rows[i].label); Text(Small, ImVec2(a.x + 18 * S, a.y + 32 * S), C(Soft), rows[i].text);
                static float shift; shift = hit.hover; Chevrons(ImVec2(b.x - 44 * S + 5 * S * shift, a.y + 31 * S), 11 * S, [](int i) { return C(Gold, shift * (.4f + .3f * i)); });
                if (hit.clicked) { backend.Control(rows[i].storm); used[i] = Now(); }
            }
            // A storm circle closing around the island. Decorative, not a live map.
            float cx = (x + w + Right()) / 2 + 20 * S, cy = (TitleHeight * S + Bottom()) / 2 + rise, r = ImMin((Right() - x - w) * .44f, (Bottom() - TitleHeight * S) * .40f), t = Now();
            Glow(ImVec2(cx, cy), r * 1.5f, 0x8a3cff, .38f);
            for (int k = 0; k < 3; ++k) { float beat = std::fmod(t * .16f + k / 3.f, 1.f); D()->AddCircle(ImVec2(cx, cy), r * (1.25f - .75f * beat), C(0xc07bff, std::sin(beat * IM_PI) * .55f), 72, 2 * S); }
            for (int i = 0; i < 60; ++i) { float angle = i * IM_PI * 2 / 60 + t * .05f, len = (i % 5 ? 7 : 15) * S; ImVec2 dir(std::cos(angle), std::sin(angle)); D()->AddLine(ImVec2(cx + dir.x * r, cy + dir.y * r), ImVec2(cx + dir.x * (r - len), cy + dir.y * (r - len)), C(White, i % 5 ? .3f : .7f), 1.6f * S); }
            float safe = r * (.44f + .03f * std::sin(t * 1.3f)); D()->AddCircleFilled(ImVec2(cx, cy), safe, C(0x7db4ff, .16f), 64); D()->AddCircle(ImVec2(cx, cy), safe, C(White, .95f), 64, 2.4f * S);
            if (state.lateGame && !showdown && state.reverseZone) {
                float ry = y + 5 * 72 * S + 6 * S;
                if (Switch("Reverse the storm", "Circles grow again in late game", *state.reverseZone, ImVec2(x, ry), w)) *state.reverseZone = !*state.reverseZone;
                if (*state.reverseZone) { ImGui::SetCursorScreenPos(ImVec2(x + w + 24 * S, ry)); ImGui::SetNextItemWidth(130 * S); ImGui::InputInt("From phase", state.reverseFrom); ImGui::SetCursorScreenPos(ImVec2(x + w + 270 * S, ry)); ImGui::SetNextItemWidth(130 * S); ImGui::InputInt("To phase", state.reverseTo); }
            }
        }
        void Advanced(const State& state, Backend& backend) {
            PageTitle("ADVANCED");
            float y = TitleHeight * S + 92 * S + rise, x = Left(); bool live = state.phase == Phase::Live;
            const char* names[] = { "Server", "Players", "Console", "Export lists", "Developer" };
            if (section == 4 && !(state.developer && *state.developer)) section = 0;
            if (!live && section) section = 0;
            for (int i = 0; i < 5; ++i) {
                if (i == 4 && !(state.developer && *state.developer)) continue;
                bool enabled = live || i == 0; ImVec2 a(x, y + i * 44 * S); auto hit = Touch(names[i], a, ImVec2(160 * S, 38 * S), enabled); float on = Ease((std::string(names[i]) + "tab").c_str(), section == i ? 1.f : 0.f, 16);
                D()->AddRectFilled(a, ImVec2(a.x + 160 * S, a.y + 38 * S), C(White, .10f * hit.hover + .95f * on), 5 * S);
                Text(Strong, ImVec2(a.x + 14 * S, a.y + 9 * S), on > .5f ? C(GoldInk) : C(enabled ? White : Quiet, enabled ? 1.f : .5f), names[i]); if (hit.clicked) section = i;
            }
            if (!live) Text(Small, ImVec2(x, y + 190 * S), C(Quiet), "More opens once the server is running.", 160 * S);
            x += 200 * S; float w = ImMin(Right() - x, 620 * S);
            ImGui::SetCursorScreenPos(ImVec2(x - 6 * S, y)); ImGui::BeginChild("advanced", ImVec2(w + 24 * S, Bottom() - y - 8 * S));
            ImVec2 at = ImGui::GetCursorScreenPos(); at.x += 6 * S; at.y += 2 * S; w -= 6 * S;
            auto flip = [&](const char* label, const char* hint, bool* value, bool enabled = true) { if (value) { if (Switch(label, hint, *value, at, w, enabled)) *value = !*value; at.y += 60 * S; } };
            auto here = [&] { ImGui::SetCursorScreenPos(at); };
            if (section == 0) {
                if (Switch("Late game", state.rules == Rules::Showdown ? "Always on for Infinity Showdown" : "Start near the final circles with full shield", state.lateGame, at, w, state.rules != Rules::Showdown && !state.busStarted)) backend.SetLateGame(!state.lateGame);
                at.y += 60 * S;
                flip("Friends may use admin commands", "Everyone on your LAN or VPN can use the console", state.privateOperators);
                flip("Gauntlet support", "Needed for Thanos. Leave on.", state.gadgets, state.rules == Rules::Classic || state.rules == Rules::Custom);
                flip("Offline profiles", "Leave on. Turning it off can break joining.", state.noMcp);
                flip("Developer mode", "Adds a page with debugging tools", state.developer);
                here(); ImGui::SetNextItemWidth(170 * S); if (state.siphon) { ImGui::InputInt("Health or shield per elimination", state.siphon); *state.siphon = ImClamp(*state.siphon, 0, 200); } at.y += 50 * S;
                here(); ImGui::SetNextItemWidth(170 * S); if (state.startingShield) { ImGui::InputFloat("Starting shield", state.startingShield, 10, 50, "%.0f"); *state.startingShield = ImClamp(*state.startingShield, 0.f, 100.f); } at.y += 46 * S;
            } else if (section == 1) {
                Text(Heading, at, C(White), "Give everyone an item"); at.y += 40 * S; here(); ImGui::SetNextItemWidth(w - 250 * S); ImGui::InputTextWithHint("##item", "Item name, such as Athena_Medkit", &giveItem);
                ImGui::SetCursorScreenPos(ImVec2(at.x + w - 238 * S, at.y)); ImGui::SetNextItemWidth(130 * S); ImGui::InputInt("##count", &giveCount); giveCount = ImClamp(giveCount, 1, 999);
                if (Button("Give", ImVec2(at.x + w - 96 * S, at.y), 96 * S, !giveItem.empty(), true)) Notice(backend.GiveEveryone(giveItem, giveCount) ? "Item given to every player." : "This item is not in Fortnite 4.2.");
                at.y += 62 * S; Text(Heading, at, C(White), "Match rules"); at.y += 40 * S;
                auto rules = backend.ReadRules();
                if (rules.respawning >= 0) { if (Switch("Respawning", "Eliminated players come back", rules.respawning > 0, at, w, state.rules != Rules::Showdown)) backend.SetRespawning(!rules.respawning); at.y += 60 * S; }
                if (rules.redeploy >= 0) { if (Switch("Glider redeploy", "Open the glider again in the air", rules.redeploy > 0, at, w)) backend.SetRedeploy(!rules.redeploy); at.y += 60 * S; }
                if (rules.parachute) { here(); ImGui::SetNextItemWidth(170 * S); ImGui::InputFloat("Glider opens this far above ground", rules.parachute, 0, 0, "%.0f"); at.y += 52 * S; }
                if (HoldButton("Hold: destroy all player builds", at, 270 * S)) { backend.DestroyBuilds(); Notice("Destroying all player builds."); } at.y += 46 * S;
            } else if (section == 2) {
                Text(Heading, at, C(White), "Server console"); at.y += 38 * S; Text(Small, at, C(Soft), "Runs an Unreal command on the server."); at.y += 32 * S; here(); ImGui::SetNextItemWidth(w - 108 * S);
                bool enter = ImGui::InputTextWithHint("##command", "Command", &command, ImGuiInputTextFlags_EnterReturnsTrue);
                if ((Button("Run", ImVec2(at.x + w - 96 * S, at.y), 96 * S, !command.empty(), true) || enter) && !command.empty()) { backend.Console(command); Notice("Command sent to the server."); } at.y += 46 * S;
            } else if (section == 3) {
                Text(Heading, at, C(White), "Export lists"); at.y += 38 * S; Text(Small, at, C(Soft), "Saves a text file in the game's Win64 folder. The server pauses briefly."); at.y += 34 * S;
                struct { const char *label, *done; Dump dump; } files[] = { { "Skins", "Saved Skins.txt.", Dump::Skins }, { "Weapons and items", "Saved Weapons.txt.", Dump::Weapons }, { "Playlists", "Saved Playlists.txt.", Dump::Playlists }, { "All objects", "Saved ObjectsDump.txt.", Dump::Objects } };
                for (auto& file : files) { if (Button(file.label, at, 230 * S)) { backend.Write(file.dump); Notice(file.done); } at.y += 46 * S; }
            } else { here(); ImGui::BeginGroup(); ImGui::PushItemWidth(260 * S); backend.Developer(); ImGui::PopItemWidth(); ImGui::EndGroup(); at.y = ImGui::GetItemRectMax().y + 10 * S; }
            here(); ImGui::Dummy(ImVec2(1, 1));
            ImGui::EndChild();
        }
        void ClosePrompt(const State& state) {
            if (closeRequested) { closeRequested = false; ImGui::OpenPopup("close"); }
            ImGui::SetNextWindowPos(ImVec2(width / 2, height / 2), ImGuiCond_Always, ImVec2(.5f, .5f)); ImGui::SetNextWindowSize(P(470, 206));
            if (ImGui::BeginPopupModal("close", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove)) {
                ImVec2 a = ImGui::GetWindowPos(); a.x += 26 * S; a.y += 24 * S;
                Text(Heading, a, C(White), state.phase == Phase::Setup ? "The server is not running yet" : "The server is still running");
                Text(Body, ImVec2(a.x, a.y + 38 * S), C(Soft), "Minimize this window to keep hosting. To stop, click Stop session in NOVA DROP.", 418 * S);
                if (Button("Minimize", ImVec2(a.x, a.y + 116 * S), 130 * S, true, true, "prompt-minimize")) { action = WindowAction::Minimize; ImGui::CloseCurrentPopup(); }
                if (Button("Keep open", ImVec2(a.x + 140 * S, a.y + 116 * S), 130 * S) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        }
    };
}
