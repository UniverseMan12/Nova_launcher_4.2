# Infinity Showdown (experimental)

A private Fortnite 4.2 late-game mode with a randomly assigned Thanos role. This is custom server logic, not a playlist name alone.

## Play

1. The host selects **Infinity Showdown** in the launcher, chooses their Fortnite folder and launches.
2. In the NOVA DROP Host window, select **Infinity Showdown**, then **Start server**. It has its own card beside **Classic** and **Thanos**. The mode uses the Carmine playlist for Thanos' ability HUD, with Solo gameplay rules, automatic supply drops disabled, gadget support and custom late-game rules.
3. Friends choose **Join** and enter the host's VPN/LAN IP. The host controls the rules.
4. Everyone presses Play to enter the island. Once everyone is connected, the host clicks **Start Bus** in the host window.
5. The bus flies across the arena with a 16-second jump window. Land first: you become eligible for random Thanos selection **20 seconds after touching the ground**. Selection only transforms a currently grounded player. No gauntlet drops from the sky.

## Rules

- Each player starts with one life and **10 additional respawns**. The eleventh death eliminates them normally. Duplicate death callbacks do not spend extra lives, and a failed pawn spawn retries without spending another life.
- Respawns take three seconds and place you **200 metres above the terrain** near the arena center, skydiving back into the safe zone. The new pawn gets three seconds of damage protection.
- Normal equipment stays in the inventory on death. Thanos's previous inventory is stored separately; after his death the gauntlet and its abilities are removed and the previous equipment is restored. No gauntlet pickup is created.
- After Thanos dies or disconnects, a shared **20-second cooldown** starts before another random selection. Every eligible live player has the same chance, including the previous Thanos once their respawn and landing delay are complete. The killer does not automatically inherit the role. If nobody is ready when the cooldown ends, selection waits for an eligible player without restarting the cooldown. Ordinary final-elimination/winner handling remains with the game server.
- The starter kit contains a legendary SCAR, the available blue pump (fallback to the older pump if that definition is absent), six mini shields and three medkits. Wood, stone, metal and ammo start at 999. Consumables use their normal stack sizes. The kit is granted once, not refilled after each death.
- The arena has a fixed radius **35% larger than the previous late-game circle**, with a minimum of 150 metres, around the fourth zone center. The storm is paused once instead of repeatedly starting a shrink. The bus moves immediately and is removed after its flight once everyone has exited.
- Each respawn starts a fresh 20-second landing delay. Jumping does not reset an existing landing timer, but a player cannot become Thanos while airborne.
- Practice respawn, healing and item-spawning tools are disabled in this mode. Classic retains its original tools.
- Disconnecting forfeits that player's participation in the current session. Reconnecting under the same player identity does not reset the life budget. Stop/restart the server for a new round.

## Compatibility and testing limits

The pinned DLL is built from `1562a467694f98444c16ee2284a1eff5057f2b81`, based on the restored Alpha.4 code. [Native build 41327999569](https://github.com/UniverseMan12/fortnite-4-2-launcher/actions/runs/41327999569) passed compilation and the engine-independent rules tests, including the shared 20-second reselection cooldown, selection across all eligible players, solo reassignment and guarded bus exit. The downloaded archive matches GitHub's SHA-256 digest; the DLL matches the included `reboot.sha256` and the dependency manifest. The new death-to-reselection flow still needs an in-game multiplayer test; the observations below describe earlier builds.

Earlier manual Fortnite 4.2 testing confirmed bus departure, the larger visible storm wall, Thanos ability icons, survival of Thanos death without a server crash, normal inventory restoration and airborne respawn. A November 1 solo test with the earlier `7fa0949` DLL confirmed the normal skin after Thanos death, airborne respawn with 100 health/100 shield and restored equipment, and successful reassignment to the same player after landing. It also exposed stretched proportions and the bus-start timing problem described below. The 20-second threshold and airborne exclusion are covered by native rules tests; the manual test was not a frame-accurate timing measurement. A real two-PC VPN match and multiplayer role rotation remain unverified in game.

The fixed storm timestamps are held approximately 24 hours ahead. With the pinned DLL, the tester confirmed the storm wall before and after leaving the bus. Read-only server diagnostics after the transition confirmed a fixed 150-metre radius, active zone, paused progression and unpaused indicator rendering. The HUD can show approximately 1439 minutes; the timer is not hidden or polished.

The pinned DLL saves the original six character-part slots, body type, gender and animation override before transformation, restores PlayerState before spawning, and refreshes the newly possessed pawn. The tester confirmed normal proportions with `92773e4` after Thanos death. That intermediate build survived bus startup but showed only the minimap circle, without the storm wall; the pinned `bda98ce` build fixes that subsequent regression.

The pinned DLL uses Fortnite's native `StartsWithAirCraft` setting to initialize the arena during departure and gates the native jump RPC on arena readiness, the drop-start time and actual aircraft membership. Forced end-of-route ejection remains allowed. A crashing intermediate build that called the phase routine before the zone indicator existed is excluded from publication. The zone lifecycle repair completes initialization once after the bus, preserves the original fixed radius and center, and repairs overwritten zone fields without repeatedly restarting the storm. The final solo test confirmed both initialization stages and the visible wall through the transition. Countdown boundaries are covered by native assertions; repeated early input was not separately measured in the manual test. See [RELEASE_QA.md](RELEASE_QA.md) for actual observations.

If the game cannot load the Thanos gadget, apply its abilities, or find the starter weapons, the mode reports a failure in the host window and the affected player's F8 console. Stop the session and select Classic. This experimental mode does not silently claim a successful transformation when the game's gadget hook reports failure.
