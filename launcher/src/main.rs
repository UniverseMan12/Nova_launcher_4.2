//! NOVA DROP: a small Rust launcher around the Season 4 interface in desktop/ui.
//! The page can only call the commands below; each one validates its input.
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]
mod runtime;
mod session;
mod settings;
mod update_install;
mod updates;
mod whats_new;

use serde_json::{Value, json};
use session::Session;
use std::{path::PathBuf, sync::{Arc, Mutex, atomic::{AtomicBool, Ordering::SeqCst}}, time::Duration};
use tauri::{AppHandle, Emitter, Manager, State, WebviewUrl, WebviewWindow, WebviewWindowBuilder, WindowEvent};
use tauri_plugin_clipboard_manager::ClipboardExt;
use tauri_plugin_dialog::DialogExt;
use tauri_plugin_opener::OpenerExt;
use updates::{GitHub, Hooks, Updates};
use whats_new::WhatsNew;

struct Launcher {
    session: Arc<Session>,
    updates: Arc<Updates>,
    check_on_start: Arc<AtomicBool>,
    whats_new: Mutex<WhatsNew>,
    choosing_folder: Arc<AtomicBool>,
    closing: AtomicBool,
}
type Reply<T> = Result<T, String>;
type App<'a> = State<'a, Launcher>;

const LINKS: [(&str, &str); 5] = [
    ("github", "https://github.com/UniverseMan12/Nova_launcher_4.2"),
    ("releases", "https://github.com/UniverseMan12/Nova_launcher_4.2/releases"),
    ("hamachi", "https://vpn.net/"),
    ("runtime", "https://aka.ms/vc14/vc_redist.x64.exe"),
    ("game", "https://drive.google.com/file/d/1m8VEUcKnxA0UYHt5-txPbRhfbn0OVhEm/view?usp=sharing"),
];

fn version() -> String {
    #[cfg(feature = "update-fixture")]
    if let Ok(version) = std::env::var("LAUNCHER_TEST_VERSION") {
        return version;
    }
    env!("CARGO_PKG_VERSION").into()
}
fn update_state(state: updates::UpdateState, check_on_start: bool) -> Value {
    let mut value = json!(state);
    value["checkOnStart"] = json!(check_on_start);
    value
}

#[tauri::command]
fn initial(app: App) -> Value {
    let mut value = json!(app.session.snapshot());
    value["settings"] = json!(app.session.settings());
    value["update"] = update_state(app.updates.snapshot(), app.check_on_start.load(SeqCst));
    value["whatsNew"] = app.whats_new.lock().unwrap().snapshot();
    value
}
#[tauri::command]
fn acknowledge_changes(app: App) -> Reply<bool> {
    app.whats_new.lock().unwrap().acknowledge().map_err(|error| format!("Could not save: {error}"))?;
    Ok(true)
}
#[tauri::command]
fn save_settings(app: App, options: Value) -> Reply<bool> {
    app.session.save_settings(&options)
}
async fn pick_folder(window: &WebviewWindow, title: &str) -> Option<PathBuf> {
    let (send, receive) = tokio::sync::oneshot::channel();
    window.dialog().file().set_parent(window).set_title(title).pick_folder(move |folder| { let _ = send.send(folder); });
    receive.await.ok().flatten()?.into_path().ok()
}
#[tauri::command]
async fn browse(window: WebviewWindow) -> Option<PathBuf> {
    pick_folder(&window, "Select the folder containing FortniteGame and Engine").await
}
#[tauri::command]
async fn start(app: App<'_>, action: String, options: Value) -> Reply<bool> {
    if app.updates.installing() {
        return Err("The launcher update is being installed.".into());
    }
    // Downloads only start from download_game, where Windows picks the folder.
    if action == "download" {
        return Err("Unknown action.".into());
    }
    app.session.start(&action, &options).map(|()| true)
}
#[tauri::command]
async fn download_game(window: WebviewWindow, app: App<'_>) -> Reply<bool> {
    if app.updates.installing() {
        return Err("The launcher update is being installed.".into());
    }
    if app.session.busy() || app.choosing_folder.swap(true, SeqCst) {
        return Err("Finish the current action before downloading the game.".into());
    }
    let folder = pick_folder(&window, "Choose where to create Fortnite-4.2 (about 32 GiB free required)").await;
    app.choosing_folder.store(false, SeqCst);
    let Some(folder) = folder else { return Ok(false) };
    let mut options = json!(app.session.settings());
    options["gamePath"] = json!(folder);
    app.session.start("download", &options).map(|()| true)
}
#[tauri::command]
async fn stop(app: App<'_>) -> Reply<()> {
    app.session.stop().await;
    Ok(())
}
#[tauri::command]
fn copy_invite(handle: AppHandle, app: App, address: String) -> Reply<bool> {
    let state = app.session.snapshot();
    if !state.busy || state.phase == "stopping" || !state.addresses.iter().any(|item| item["address"] == address.as_str()) {
        return Err("Start hosting before copying an invitation.".into());
    }
    handle.clipboard().write_text(format!("FN42:{address}")).map_err(|error| error.to_string())?;
    Ok(true)
}
#[tauri::command]
fn link(handle: AppHandle, key: String) -> Reply<()> {
    let (_, url) = LINKS.iter().find(|(name, _)| *name == key).ok_or("Unknown link.")?;
    handle.opener().open_url(*url, None::<&str>).map_err(|error| error.to_string())
}
#[tauri::command]
fn logs(handle: AppHandle, app: App) -> Reply<()> {
    handle.opener().open_path(app.session.logs().to_string_lossy(), None::<&str>).map_err(|error| error.to_string())
}
#[tauri::command]
fn minimize(window: WebviewWindow) -> Reply<()> {
    window.minimize().map_err(|error| error.to_string())
}
#[tauri::command]
fn maximize(window: WebviewWindow) -> Reply<()> {
    let result = if window.is_maximized().unwrap_or(false) { window.unmaximize() } else { window.maximize() };
    result.map_err(|error| error.to_string())
}
#[tauri::command]
fn close(window: WebviewWindow) -> Reply<()> {
    window.close().map_err(|error| error.to_string())
}
#[tauri::command]
async fn update_check(app: App<'_>) -> Reply<()> {
    app.updates.check().await;
    Ok(())
}
#[tauri::command]
async fn update_download(app: App<'_>) -> Reply<()> {
    app.updates.download().await;
    Ok(())
}
#[tauri::command]
fn update_cancel(app: App) {
    app.updates.cancel();
}
#[tauri::command]
async fn update_install(app: App<'_>) -> Reply<()> {
    app.updates.install().await
}
#[tauri::command]
fn update_preference(handle: AppHandle, app: App, value: bool) -> Reply<bool> {
    settings::write_json(&app.session.data.join("update-preferences.json"), &json!({"checkOnStart": value})).map_err(|error| format!("Settings could not be saved: {error}"))?;
    app.check_on_start.store(value, SeqCst);
    let _ = handle.emit("launcher:update", update_state(app.updates.snapshot(), value));
    Ok(true)
}

fn show_error(message: &str) {
    #[cfg(windows)]
    {
        use windows_sys::Win32::UI::WindowsAndMessaging::{MB_ICONERROR, MB_OK, MessageBoxW};
        let wide = |text: &str| text.encode_utf16().chain([0]).collect::<Vec<u16>>();
        // SAFETY: both strings are NUL-terminated and outlive the call.
        unsafe { MessageBoxW(std::ptr::null_mut(), wide(message).as_ptr(), wide("NOVA DROP").as_ptr(), MB_OK | MB_ICONERROR) };
    }
    eprintln!("{message}");
}

fn setup(app: &mut tauri::App, data: PathBuf) -> Result<(), Box<dyn std::error::Error>> {
    let (handle, version, cache) = (app.handle().clone(), version(), data.join("updates"));
    let executable = std::env::current_exe()?;
    let testing = std::env::var_os("LAUNCHER_TEST_DATA").is_some();
    let kind = update_install::update_kind(&executable);

    let emitter = handle.clone();
    let session = Session::new(data.clone(), &version, Box::new(move |state| { let _ = emitter.emit("launcher:state", state); }));
    let preferences = std::fs::read(data.join("update-preferences.json")).ok().and_then(|bytes| serde_json::from_slice::<Value>(&bytes).ok());
    let check_on_start = Arc::new(AtomicBool::new(preferences.is_none_or(|value| value["checkOnStart"] != false)));
    let choosing_folder = Arc::new(AtomicBool::new(false));
    let hooks = Hooks {
        changed: { let (handle, checking) = (handle.clone(), check_on_start.clone()); Box::new(move |state| { let _ = handle.emit("launcher:update", update_state(state, checking.load(SeqCst))); }) },
        can_install: { let (session, choosing) = (session.clone(), choosing_folder.clone()); Box::new(move || !session.busy() && !choosing.load(SeqCst)) },
        install: { let (handle, cache) = (handle.clone(), cache.clone()); Box::new(move |update| {
            let (handle, target, cache) = (handle.clone(), executable.clone(), cache.clone());
            Box::pin(update_install::launch_helper(update, target, cache, move || handle.exit(0)))
        }) },
    };
    let updates = Arc::new(Updates::new(&version, kind, cache.clone(), Box::new(GitHub::new()?), hooks));
    let whats_new = Mutex::new(WhatsNew::new(&data, &version, session.has_settings()));
    app.manage(Launcher { session: session.clone(), updates: updates.clone(), check_on_start: check_on_start.clone(), whats_new, choosing_folder, closing: AtomicBool::new(false) });
    let finished = update_install::take_result(&cache, &version);
    let failed_update = matches!(finished, Some(("error", _)));
    if let Some((phase, message)) = finished {
        updates.announce(phase, message);
    }

    WebviewWindowBuilder::new(app, "main", WebviewUrl::default())
        .title("NOVA DROP").inner_size(1200., 820.).min_inner_size(940., 700.).center()
        .decorations(false).shadow(true).background_color(tauri::window::Color(11, 6, 20, 255))
        .data_directory(data.join("webview")).disable_drag_drop_handler()
        .visible(std::env::var("LAUNCHER_TEST_HIDDEN").as_deref() != Ok("1"))
        .on_navigation(|url| url.scheme() == "tauri" || url.host_str() == Some("tauri.localhost"))
        .build()?;

    // Unpack the engine while the person is still looking at the menu.
    tauri::async_runtime::spawn(async move { let _ = session.runtime().await; });
    if kind.is_some() && !testing && !failed_update {
        tauri::async_runtime::spawn(async move {
            tokio::time::sleep(Duration::from_secs(5)).await;
            if check_on_start.load(SeqCst) {
                updates.check().await;
            }
        });
    }
    Ok(())
}

fn on_window_event(window: &tauri::Window, event: &WindowEvent) {
    let WindowEvent::CloseRequested { api, .. } = event else { return };
    let launcher = window.state::<Launcher>();
    if !launcher.updates.installing() {
        launcher.updates.cancel();
    }
    if !launcher.session.busy() {
        return;
    }
    // Closing the launcher also closes the game and backend it started.
    api.prevent_close();
    if !launcher.closing.swap(true, SeqCst) {
        let (session, handle) = (launcher.session.clone(), window.app_handle().clone());
        tauri::async_runtime::spawn(async move {
            session.stop().await;
            handle.exit(0);
        });
    }
}

fn main() {
    let data = match session::data_folder().and_then(|data| std::fs::create_dir_all(&data).map(|()| data).map_err(|error| format!("NOVA DROP could not open its settings folder: {error}"))) {
        Ok(data) => data,
        Err(message) => return show_error(&message),
    };
    let now = chrono::Utc::now().timestamp_millis();
    if std::env::current_exe().is_ok_and(|target| update_install::pending_update_is_running(&data.join("updates"), &target, now, update_install::process_started)) {
        return;
    }
    if cfg!(windows) && tauri::webview_version().is_err() {
        show_error("NOVA DROP needs Microsoft Edge WebView2, which is missing on this PC. Its download page opens next. Install it, then start NOVA DROP again.");
        let _ = tauri_plugin_opener::open_url("https://go.microsoft.com/fwlink/p/?LinkId=2124703", None::<&str>);
        return;
    }
    let mut context = tauri::generate_context!();
    if std::env::var_os("LAUNCHER_TEST_DATA").is_some() {
        // Isolated test profiles must not focus or block the person's launcher.
        use sha2::{Digest, Sha256};
        let id = format!("{:x}", Sha256::digest(data.to_string_lossy().as_bytes()));
        context.config_mut().identifier = format!("com.universeman.novatest{}", &id[..12]);
    }
    let result = tauri::Builder::default()
        .plugin(tauri_plugin_single_instance::init(|app, _, _| {
            if let Some(window) = app.get_webview_window("main") {
                let _ = window.unminimize();
                let _ = window.set_focus();
            }
        }))
        .plugin(tauri_plugin_dialog::init()).plugin(tauri_plugin_opener::init()).plugin(tauri_plugin_clipboard_manager::init())
        .invoke_handler(tauri::generate_handler![initial, acknowledge_changes, save_settings, browse, start, download_game, stop, copy_invite, link, logs, minimize, maximize, close,
            update_check, update_download, update_cancel, update_install, update_preference])
        .setup(move |app| setup(app, data))
        .on_window_event(on_window_event)
        .run(context);
    if let Err(error) = result {
        show_error(&format!("NOVA DROP could not start: {error}"));
    }
}
