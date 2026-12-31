# NOVA DROP 0.5.0

The launcher is rebuilt in Rust with a completely new, animated interface. Gameplay, the game server and the backend are unchanged from 0.4.5.

## New

- **Rust instead of Electron.** NOVA DROP uses the WebView2 component of Windows and no longer ships its own copy of Chrome.
- **Full-window Season 4 scenes.** Each mode has its own world, and switching modes snaps one into the next.
- **Follow your drop.** A glider tracks each real startup step, from the game check to the lobby. "Your move" appears when Reboot waits for you to click Start server.
- **Classic, Thanos and Infinity Showdown** each have their own card.
- **Game downloads** show speed and time left.
- **Lighter while you play.** The scene pauses while Fortnite is in front. Reduced motion in Windows turns animation off.

## Updating

From 0.4.5, use **Launcher updates, Download update, Update and restart**, or run the new installer. The old Electron files are removed. Your settings, locker, Fortnite folder and game files are kept. Versions 0.4.2 to 0.4.4 need the installer or portable EXE once, because their updater is broken.

The launcher needs Microsoft Edge WebView2. Windows 11 and up-to-date Windows 10 include it. The EXEs are unsigned, as before. Auto-Sprint remains Beta.
