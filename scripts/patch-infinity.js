import fs from 'node:fs';
import path from 'node:path';

export function patchInfinity(root) {
  const directory = path.join(root, 'Project Reboot 3.0');
  const edit = (file, edits) => {
    const target = path.join(directory, file);
    let text = fs.readFileSync(target, 'utf8').replaceAll('\r\n','\n');
    if (text.includes('// Infinity Showdown v2')) return;
    if (text.includes('// Infinity Showdown v1')) throw new Error('Infinity v2 requires a fresh pinned upstream checkout.');
    for (const [before, after] of edits) {
      if (text.split(before).length !== 2) throw new Error(`Infinity patch mismatch in ${file}: ${before.slice(0,70)}`);
      text = text.replace(before,after);
    }
    fs.writeFileSync(target,'// Infinity Showdown v2\n'+text);
  };
  edit('NetDriver.cpp', [
    ['#include "LocalTools.inl"','#include "LocalTools.inl"\n#include "InfinityShowdown.inl"'],
    ['\tLocalTools::Tick(NetDriver);','\tInfinityShowdown::Tick(NetDriver);\n\tLocalTools::Tick(NetDriver);']
  ]);
  edit('FortInventory.cpp', [
    ['#include "FortInventory.h"','#include "FortInventory.h"\n#include "InfinityShowdown.h"'],
    ['if (GadgetItemDefinition->ShouldDropAllItemsOnEquip())','if (GadgetItemDefinition->ShouldDropAllItemsOnEquip() && !InfinityShowdown::Enabled.load())'],
    ['LOG_INFO(LogDev, "DidApplyingGadgetSucceed: {}", DidApplyingGadgetSucceed);','InfinityShowdown::GadgetApplied(FortPlayerController, ItemDefinition, DidApplyingGadgetSucceed);\n\t\t\t\t\tLOG_INFO(LogDev, "DidApplyingGadgetSucceed: {}", DidApplyingGadgetSucceed);']
  ]);
  edit('FortPlayerController.cpp', [
    ['#include "LocalTools.h"','#include "LocalTools.h"\n#include "InfinityShowdown.h"'],
    ['\tif (Engine_Version < 424 && !Globals::bLateGame.load())',
     '\tif (InfinityShowdown::Enabled.load()) {\n\t\tif (!InfinityShowdown::CanJumpFromBus(PlayerController)) return;\n\t\treturn ServerAttemptAircraftJumpOriginal(PC, ClientRotation);\n\t}\n\n\tif (Engine_Version < 424 && !Globals::bLateGame.load())'],
    ['bool bDropInventory = true;','bool bDropInventory = !InfinityShowdown::Enabled.load();']
  ]);
  edit('extra.cpp', [
    ['#include "gui.h"','#include "gui.h"\n#include "InfinityShowdown.h"'],
    ['\tstatic auto ZoneDurationsOffset =', '\tif (InfinityShowdown::Enabled.load()) {\n\t\tif (InfinityShowdown::BeginZone(GameModeAthena)) {\n\t\t\tSetZoneToIndexOriginal(GameModeAthena, OverridePhaseMaybeIDFK);\n\t\t}\n\t\treturn;\n\t}\n\tstatic auto ZoneDurationsOffset =']
  ]);
  edit('FortGameModeAthena.cpp', [
    ['#include "FortGameModeAthena.h"', '#include "FortGameModeAthena.h"\n#include "InfinityShowdown.h"'],
    ['auto SetPlaylist = [&GameState, &GameMode](UObject* Playlist, bool bOnRep) -> void {',
     'auto SetPlaylist = [&GameState, &GameMode](UObject* Playlist, bool bOnRep) -> void {\n\t\tif (InfinityShowdown::Enabled.load()) InfinityShowdown::ConfigurePlaylist(Playlist);'],
    ['OnAircraftEnteredDropZoneOriginal(GameModeAthena, Aircraft);\n\n\tif (Globals::bLateGame.load())',
     'OnAircraftEnteredDropZoneOriginal(GameModeAthena, Aircraft);\n\n\tif (Globals::bLateGame.load() && !InfinityShowdown::Enabled.load())']
  ]);
  edit('FortPlayerControllerAthena.h', [
    ['if (!CID)\n\t\treturn false;',
     'if (!CID || !Pawn || !Pawn->IsValidLowLevel() || Pawn->IsActorBeingDestroyed())\n\t\treturn false;']
  ]);
  edit('gui.h', [
    ['#include "LocalTools.h"','#include "LocalTools.h"\n#include "InfinityShowdown.h"'],
    // Existing late-game kit mutates inventory from its GUI thread. Our kit runs only on the game thread.
    ['for (int z = 0; z < ClientConnections.Num(); z++)','for (int z = 0; !InfinityShowdown::Enabled.load() && z < ClientConnections.Num(); z++)']
  ]);
}
