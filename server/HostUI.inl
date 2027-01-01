// Connects the NOVA DROP host window to the game server. Included by dllmain.cpp.
#include "HostWindow.h"

namespace HostBridge {
    static const char* const SoloPlaylist = "/Game/Athena/Playlists/Playlist_DefaultSolo.Playlist_DefaultSolo";
    static const char* const ThanosPlaylist = "/Game/Athena/Playlists/Carmine/Playlist_Carmine.Playlist_Carmine";
    static bool PlaylistMissing = false;

    static bool Flag(const char* name) {
        char value[2] = {};
        return GetEnvironmentVariableA(name, value, sizeof(value)) == 1 && value[0] == '1';
    }
    static AFortGameModeAthena* GameMode() { auto world = GetWorld(); return world ? Cast<AFortGameModeAthena>(world->GetGameMode()) : nullptr; }
    static AFortGameStateAthena* GameState() { auto world = GetWorld(); return world ? Cast<AFortGameStateAthena>(world->GetGameState()) : nullptr; }
    static void Command(const std::wstring& text) {
        FString command = text.c_str();
        UKismetSystemLibrary::ExecuteConsoleCommand(GetWorld(), command, nullptr);
    }

    struct Server final : HostUI::Backend {
        void Select(HostUI::Rules rules) override {
            const bool showdown = rules == HostUI::Rules::Showdown, classic = rules == HostUI::Rules::Classic;
            PlaylistMissing = false;
            InfinityShowdown::Enabled.store(showdown);
            SetIsLategame(showdown);
            if (!classic) Globals::bEnableAGIDs = true;
            PlaylistName = classic ? SoloPlaylist : ThanosPlaylist;
            LocalTools::PracticeRespawn.store(classic && !Flag("FORTNITE_LAUNCHER_MULTIPLAYER"));
            if (showdown) InfinityShowdown::Report("Waiting for the Battle Bus. Every player has 10 respawns.");
        }
        void SetPlaylist(const std::string& playlist) override {
            PlaylistMissing = false;
            if (InfinityShowdown::Enabled.exchange(false)) SetIsLategame(false);
            PlaylistName = playlist;
        }
        void Start() override {
            if (LauncherStartRequested.load()) return;
            if (InfinityShowdown::Enabled.load()) Select(HostUI::Rules::Showdown);
            PlaylistMissing = FindObject<UObject>(PlaylistName) == nullptr;
            if (!PlaylistMissing) { LauncherSignal("server-started.flag"); LauncherStartRequested.store(true); }
        }
        void StartBus() override {
            auto gameMode = GameMode(); auto gameState = GameState();
            if (bStartedBus || !gameMode || !gameState) return;
            bStartedBus = true;
            AmountOfPlayersWhenBusStart = gameState->GetPlayersLeft();
            if (InfinityShowdown::Enabled.load()) { InfinityShowdown::BusRequested.store(true); return; }
            if (Globals::bLateGame.load()) { CreateThread(0, 0, LateGameThread, 0, 0, 0); return; }
            // Shorten the native warm-up countdown to ten seconds.
            static auto endTime = gameState->GetOffset("WarmupCountdownEndTime");
            static auto duration = gameMode->GetOffset("WarmupCountdownDuration");
            static auto earlyDuration = gameMode->GetOffset("WarmupEarlyCountdownDuration");
            gameState->Get<float>(endTime) = gameState->GetServerWorldTimeSeconds() + 10.f;
            gameMode->Get<float>(duration) = 10.f;
            gameMode->Get<float>(earlyDuration) = 10.f;
        }
        void Restart() override {
            LocalTools::ConnectedPlayers.store(0);
            ::Restart();
        }
        void Use(HostUI::Tool tool, int item, int count) override {
            using namespace LocalTools;
            static constexpr Action actions[] = { Respawn, Heal, FullReset, SaveSpot, ReturnSpot, ForgetSpot, SpawnItem, Loot, Kit, ClearInventory, ClearLoot, Ammo, Materials, ClearBuilds };
            Queue(actions[int(tool)], item, count);
        }
        void Set(HostUI::Toggle toggle, bool enabled) override {
            std::atomic<bool>* values[] = { &LocalTools::PracticeRespawn, &LocalTools::AutoHeal, &LocalTools::InfiniteAmmo, &LocalTools::InfiniteMaterials };
            values[int(toggle)]->store(enabled);
        }
        void Control(HostUI::Storm storm) override {
            static const wchar_t* const commands[] = { L"startsafezone", L"pausesafezone", L"skipsafezone", L"startshrinksafezone" };
            if (storm != HostUI::Storm::SkipShrink) { Command(commands[int(storm)]); return; }
            auto gameMode = GameMode(); auto zone = gameMode ? gameMode->GetSafeZoneIndicator() : nullptr;
            if (zone) zone->SkipShrinkSafeZone();
        }
        void SetLateGame(bool enabled) override { SetIsLategame(enabled); }
        void Console(const std::string& command) override { Command(std::wstring(command.begin(), command.end())); }
        bool GiveEveryone(const std::string& name, int count) override {
            auto definition = FindObject<UFortItemDefinition>(name, nullptr, ANY_PACKAGE);
            if (!definition) return false;
            static auto netDriver = GetWorld()->GetOffset("NetDriver");
            auto driver = GetWorld()->Get<UNetDriver*>(netDriver);
            if (!driver) return true;
            auto& connections = driver->GetClientConnections();
            for (int i = 0; i < connections.Num(); ++i) {
                auto controller = Cast<AFortPlayerController>(connections.at(i)->GetPlayerController());
                if (!controller || !controller->IsValidLowLevel()) continue;
                auto inventory = controller->GetWorldInventory();
                if (!inventory || !inventory->IsValidLowLevel()) continue;
                bool update = false;
                inventory->AddItem(definition, &update, count);
                if (update) inventory->Update();
            }
            return true;
        }
        void DestroyBuilds() override { bShouldDestroyAllPlayerBuilds = true; }
        static UFortPlaylistAthena* Playlist(AFortGameStateAthena* GameState) { GET_PLAYLIST(GameState); return CurrentPlaylist; }
        static int RedeployOffset() { static int offset = FindOffsetStruct("/Script/FortniteGame.FortGameStateAthena", "DefaultGliderRedeployCanRedeploy", false); return offset; }
        HostUI::MatchRules ReadRules() override {
            HostUI::MatchRules rules; auto gameState = GameState();
            if (!gameState) return rules;
            static auto parachute = gameState->GetOffset("DefaultParachuteDeployTraceForGroundDistance", false);
            if (parachute != -1 && Globals::bStartedListening) rules.parachute = gameState->GetPtr<float>(parachute);
            if (RedeployOffset() != -1) rules.redeploy = gameState->Get<float>(RedeployOffset()) != 0;
            if (auto playlist = Playlist(gameState)) {
                const auto type = playlist->GetRespawnType();
                rules.respawning = type == EAthenaRespawnType::InfiniteRespawn || type == EAthenaRespawnType::InfiniteRespawnExceptStorm;
            }
            return rules;
        }
        void SetRedeploy(bool enabled) override { if (auto gameState = GameState()) gameState->Get<float>(RedeployOffset()) = enabled; }
        void SetRespawning(bool enabled) override {
            auto gameState = GameState(); auto playlist = gameState ? Playlist(gameState) : nullptr;
            if (playlist) playlist->GetRespawnType() = (EAthenaRespawnType)enabled;
        }
        void Write(HostUI::Dump dump) override { LauncherDump(int(dump)); }
        void Developer() override {
            if (ImGui::Checkbox("Log ProcessEvent", &Globals::bLogProcessEvent)) {
                UObject::ProcessEventOriginal = decltype(UObject::ProcessEventOriginal)(Addresses::ProcessEvent);
                Hooking::MinHook::Hook((PVOID)Addresses::ProcessEvent, ProcessEventHook, (PVOID*)&UObject::ProcessEventOriginal);
            }
            LauncherDeveloperTools();
        }
    };

    static const HostUI::State& Read() {
        using namespace HostUI;
        static State state;
        state.phase = Globals::bStartedListening ? Phase::Live : LauncherStartRequested.load() ? Phase::Starting : Phase::Setup;
        state.startStep = Globals::bStartedListening ? 2 : Globals::bInitializedPlaylist ? 1 : 0;
        state.rules = InfinityShowdown::Enabled.load() ? Rules::Showdown : PlaylistName == ThanosPlaylist ? Rules::Thanos : PlaylistName == SoloPlaylist ? Rules::Classic : Rules::Custom;
        state.playlist = PlaylistName; state.playlistMissing = PlaylistMissing;
        state.busStarted = bStartedBus; state.lateGame = Globals::bLateGame.load(); state.canRestart = !bIsInAutoRestart && Engine_Version < 424;
        state.players = LocalTools::ConnectedPlayers.load(); state.localPlayers = LocalTools::LocalPlayerCount.load();
        state.playerReady = LocalTools::PlayerReady.load(); state.hasSpot = LocalTools::HasSavedSpot.load(); state.spawnedLoot = LocalTools::SpawnedLootCount.load();
        state.toggles[0] = LocalTools::PracticeRespawn.load(); state.toggles[1] = LocalTools::AutoHeal.load(); state.toggles[2] = LocalTools::InfiniteAmmo.load(); state.toggles[3] = LocalTools::InfiniteMaterials.load();
        state.toolStatus = LocalTools::ReadStatus(); state.showdownInfo = InfinityShowdown::ReadInfo();
        state.siphon = &AmountOfHealthSiphon; state.startingShield = &StartingShield;
        state.privateOperators = &Globals::bPrivateIPsAreOperator; state.noMcp = &Globals::bNoMCP; state.developer = &Globals::bDeveloperMode;
        state.gadgets = Addresses::ApplyGadgetData && Addresses::RemoveGadgetData && Engine_Version < 424 ? &Globals::bEnableAGIDs : nullptr;
        state.reverseZone = &bEnableReverseZone; state.reverseFrom = &StartReverseZonePhase; state.reverseTo = &EndReverseZonePhase;
        return state;
    }
}

DWORD WINAPI GuiThread(LPVOID) {
    static HostBridge::Server server;
    // The launcher already knows the mode; start with it selected.
    const bool showdown = HostBridge::Flag("FORTNITE_LAUNCHER_SHOWDOWN"), thanos = HostBridge::Flag("FORTNITE_LAUNCHER_THANOS");
    if (showdown || thanos) server.Select(showdown ? HostUI::Rules::Showdown : HostUI::Rules::Thanos);
    if (HostBridge::Flag("FORTNITE_LAUNCHER_MULTIPLAYER")) { WarmupRequiredPlayerCount = 1; LocalTools::PracticeRespawn.store(false); }
    HostWindow::Callbacks host;
    host.backend = &server;
    host.state = [] () -> const HostUI::State& { return HostBridge::Read(); };
    host.opened = [] { LauncherSignal("server-settings.flag"); };
    // Direct3D is unavailable while the game holds the screen exclusively.
    host.deviceBusy = [] { HostBridge::Command(L"r.setres 1280x720w"); };
    const auto error = HostWindow::Run(host);
    if (!error.empty()) { LOG_ERROR(LogDev, "{}", error); MessageBoxA(0, error.c_str(), "NOVA DROP Host", MB_ICONERROR); }
    return 0;
}
