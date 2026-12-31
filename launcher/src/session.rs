//! Runs one session at a time: the launcher state shown in the window, and the
//! Node worker that prepares components and starts the backend and the game.
use crate::{runtime::{self, Runtime}, settings::{Settings, valid_player_name, write_json}};
use serde::Serialize;
use serde_json::{Value, json};
use std::{path::{Path, PathBuf}, process::Stdio, sync::{Arc, Mutex}};
use tokio::{io::{AsyncBufReadExt, AsyncRead, AsyncWriteExt, BufReader}, sync::{OnceCell, mpsc, watch}};

const MARK: &str = "@nova:";

#[derive(Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct State {
    pub busy: bool,
    pub phase: String,
    pub action: Option<String>,
    pub message: String,
    pub events: Vec<Value>,
    pub addresses: Vec<Value>,
    pub progress: Option<Value>,
    pub installed_path: Option<String>,
    pub version: String,
}
type Listener = Box<dyn Fn(&State) + Send + Sync>;
pub struct Session {
    pub data: PathBuf,
    state: Mutex<State>,
    workspace: Mutex<Option<PathBuf>>,
    control: Mutex<Option<mpsc::UnboundedSender<Value>>>,
    running: watch::Sender<bool>,
    runtime: OnceCell<Runtime>,
    changed: Listener,
}

impl Session {
    pub fn new(data: PathBuf, version: &str, changed: Listener) -> Arc<Self> {
        let state = State { busy: false, phase: "idle".into(), action: None, message: "Ready when you are.".into(), events: vec![], addresses: vec![], progress: None, installed_path: None, version: version.into() };
        Arc::new(Self { data, state: Mutex::new(state), workspace: Mutex::new(None), control: Mutex::new(None), running: watch::Sender::new(false), runtime: OnceCell::new(), changed })
    }
    pub fn snapshot(&self) -> State {
        self.state.lock().unwrap().clone()
    }
    pub fn busy(&self) -> bool {
        self.state.lock().unwrap().busy
    }
    fn settings_file(&self) -> PathBuf {
        self.data.join("settings.json")
    }
    pub fn has_settings(&self) -> bool {
        self.settings_file().exists()
    }
    pub fn settings(&self) -> Settings {
        Settings::load(&self.settings_file())
    }
    pub fn save_settings(&self, value: &Value) -> Result<bool, String> {
        if self.busy() {
            return Ok(false);
        }
        let next = Settings { multiplayer_name: self.settings().multiplayer_name, ..Settings::normalize(value) };
        write_json(&self.settings_file(), &next).map_err(|error| format!("Settings could not be saved: {error}"))?;
        Ok(true)
    }
    pub fn logs(&self) -> PathBuf {
        self.workspace.lock().unwrap().as_ref().map(|root| root.join("logs")).filter(|logs| logs.exists()).unwrap_or_else(|| self.data.clone())
    }
    /// Unpacks the embedded engine once; early callers and a launch share it.
    pub async fn runtime(self: &Arc<Self>) -> Result<&Runtime, String> {
        self.runtime.get_or_try_init(|| async {
            let data = self.data.clone();
            tokio::task::spawn_blocking(move || runtime::prepare(&data)).await.map_err(|error| error.to_string())?
        }).await
    }

    fn update(&self, edit: impl FnOnce(&mut State)) {
        let state = {
            let mut state = self.state.lock().unwrap();
            edit(&mut state);
            state.clone()
        };
        (self.changed)(&state);
    }
    fn status(&self, message: &str) {
        let _ = self.apply(json!({"type": "status", "message": message, "state": "pending"}));
    }
    /// Applies one worker event to the visible state.
    fn apply(&self, mut event: Value) -> Result<(), String> {
        let kind = event["type"].as_str().unwrap_or_default().to_owned();
        if matches!(&*kind, "config" | "installed") {
            let saved = Settings { game_path: event["gamePath"].as_str().unwrap_or_default().into(), ..self.settings() };
            write_json(&self.settings_file(), &saved).map_err(|error| format!("Could not save launcher settings: {error}"))?;
        }
        if kind == "workspace" {
            *self.workspace.lock().unwrap() = event["root"].as_str().map(PathBuf::from);
        }
        self.update(|state| match &*kind {
            "download-progress" => state.progress = Some(event["progress"].take()),
            "status" | "failure" => {
                state.message = event["message"].as_str().unwrap_or_default().into();
                event["time"] = json!(chrono::Utc::now().to_rfc3339_opts(chrono::SecondsFormat::Millis, true));
                state.events.push(event);
                let excess = state.events.len().saturating_sub(150);
                state.events.drain(..excess);
                if kind == "failure" {
                    state.phase = "error".into();
                    state.addresses.clear();
                }
            }
            "addresses" => state.addresses = event["addresses"].as_array().cloned().unwrap_or_default(),
            "installed" => state.installed_path = event["gamePath"].as_str().map(str::to_owned),
            "done" => {
                let (cancelled, download) = (event["cancelled"] == true, state.action.as_deref() == Some("download"));
                state.addresses.clear();
                state.phase = if cancelled { "idle" } else { "complete" }.into();
                state.message = match (download, cancelled) {
                    (true, true) => "Installation cancelled. Choose the same location to resume the download.",
                    (true, false) => "Fortnite 4.2 installed. Ready to launch.",
                    (false, true) => "Session stopped.",
                    (false, false) => "All done. Ready for your next drop.",
                }.into();
            }
            _ => {}
        });
        Ok(())
    }

    pub fn start(self: &Arc<Self>, action: &str, options: &Value) -> Result<(), String> {
        if !matches!(action, "launch" | "check" | "prepare" | "download") {
            return Err("Unknown action.".into());
        }
        let options = Settings::for_launch(options)?;
        let previous = self.settings();
        let player = previous.multiplayer_name.clone().filter(|name| valid_player_name(name)).unwrap_or_else(|| format!("Player_{}", &uuid::Uuid::new_v4().simple().to_string()[..12]));
        {
            let mut state = self.state.lock().unwrap();
            if state.busy {
                return Err("A session is already running. Stop it before starting another.".into());
            }
            // A download keeps the old game folder until the new one is ready.
            let saved = if action == "download" { previous } else { options.clone() };
            write_json(&self.settings_file(), &Settings { multiplayer_name: Some(player.clone()), ..saved }).map_err(|error| format!("Settings could not be saved: {error}"))?;
            *state = State { busy: true, phase: action.into(), action: Some(action.into()), message: String::new(), events: vec![], addresses: vec![], progress: None, installed_path: None, version: state.version.clone() };
        }
        let (control, commands) = mpsc::unbounded_channel();
        *self.control.lock().unwrap() = Some(control);
        self.running.send_replace(true);
        self.status("Getting things ready...");
        let (session, action) = (self.clone(), action.to_owned());
        tokio::spawn(async move {
            if let Err(message) = session.run(&action, options, &player, commands).await {
                let _ = session.apply(json!({"type": "failure", "message": message}));
            }
            *session.control.lock().unwrap() = None;
            session.update(|state| state.busy = false);
            session.running.send_replace(false);
        });
        Ok(())
    }
    pub async fn stop(&self) {
        let control = self.control.lock().unwrap().clone();
        if let Some(control) = control {
            let download = self.state.lock().unwrap().action.as_deref() == Some("download");
            self.update(|state| state.phase = "stopping".into());
            self.status(if download { "Stopping the installation..." } else { "Stopping your session..." });
            let _ = control.send(json!({"type": "stop"}));
        }
        let _ = self.running.subscribe().wait_for(|running| !running).await;
    }

    async fn run(self: &Arc<Self>, action: &str, options: Settings, player: &str, mut commands: mpsc::UnboundedReceiver<Value>) -> Result<(), String> {
        let runtime = self.runtime().await?;
        let log = tokio::fs::OpenOptions::new().create(true).append(true).open(self.data.join("launcher.log")).await.map_err(|error| format!("Could not write the launcher log: {error}"))?;
        let log = Arc::new(tokio::sync::Mutex::new(log));
        let mut command = tokio::process::Command::new(&runtime.node);
        command.arg(&runtime.worker).current_dir(&self.data).stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::piped());
        for name in ["NODE_OPTIONS", "ELECTRON_RUN_AS_NODE", "NODE_CHANNEL_FD"] {
            command.env_remove(name);
        }
        #[cfg(windows)]
        command.creation_flags(0x0800_0000); // CREATE_NO_WINDOW
        let mut child = command.spawn().map_err(|error| format!("The session helper could not start: {error}"))?;
        let mut input = child.stdin.take().expect("piped");
        let request = json!({"type": "start", "action": action, "options": options, "playerName": player, "root": runtime.root, "payload": runtime.payload,
            "workspace": self.data.join("workspaces")});
        send(&mut input, &request).await;

        let errors = tokio::spawn(copy_log(child.stderr.take().expect("piped"), log.clone()));
        let mut output = BufReader::new(child.stdout.take().expect("piped"));
        let (mut line, mut result, mut failure) = (Vec::new(), false, None);
        loop {
            tokio::select! {
                Some(value) = commands.recv() => send(&mut input, &value).await,
                read = output.read_until(b'\n', &mut line) => {
                    // read_until keeps partial data in `line`, so losing a select race is safe.
                    if !matches!(read, Ok(1..)) { break; }
                    let text = String::from_utf8_lossy(&line).into_owned();
                    line.clear();
                    let Some(event) = text.trim_end().strip_prefix(MARK).and_then(|json| serde_json::from_str::<Value>(json).ok()) else {
                        if !text.trim().is_empty() { let _ = log.lock().await.write_all(text.as_bytes()).await; }
                        continue;
                    };
                    // The first failure stays visible; cleanup messages must not hide it.
                    if failure.is_some() { continue; }
                    if matches!(event["type"].as_str(), Some("done" | "failure")) { result = true; }
                    if event["type"] == "failure" { failure = Some(()); }
                    if let Err(message) = self.apply(event) {
                        (result, failure) = (true, Some(()));
                        let _ = self.apply(json!({"type": "failure", "message": message}));
                        send(&mut input, &json!({"type": "stop"})).await;
                    }
                }
            }
        }
        // stdin stays open until here: closing it tells the worker we are gone.
        let _ = child.wait().await;
        drop(input);
        let _ = errors.await;
        let _ = log.lock().await.flush().await;
        if result { Ok(()) } else { Err("The session helper stopped unexpectedly. Open logs for details.".into()) }
    }
}
async fn send(input: &mut tokio::process::ChildStdin, value: &Value) {
    // A worker that already exited is reported by its closed output instead.
    let _ = input.write_all(format!("{value}\n").as_bytes()).await;
    let _ = input.flush().await;
}
async fn copy_log(mut from: impl AsyncRead + Unpin, log: Arc<tokio::sync::Mutex<tokio::fs::File>>) {
    let mut buffer = [0; 8192];
    while let Ok(count @ 1..) = tokio::io::AsyncReadExt::read(&mut from, &mut buffer).await {
        let _ = log.lock().await.write_all(&buffer[..count]).await;
    }
}

pub fn data_folder() -> Result<PathBuf, String> {
    if let Some(folder) = std::env::var_os("LAUNCHER_TEST_DATA") {
        return Ok(folder.into());
    }
    let base = std::env::var_os("APPDATA").or_else(|| std::env::var_os("XDG_CONFIG_HOME")).map(PathBuf::from).or_else(|| std::env::var_os("HOME").map(|home| Path::new(&home).join(".config")));
    base.map(|base| base.join("FortniteLauncher")).ok_or("Windows did not provide an application data folder.".into())
}

/// These use the real worker, so they need Node on PATH like the other tests.
#[cfg(all(test, not(feature = "bundled")))]
mod tests {
    use super::*;

    fn session(folder: &Path) -> Arc<Session> {
        Session::new(folder.into(), "0.5.0", Box::new(|_| {}))
    }
    async fn settled(session: &Session) -> State {
        let _ = session.running.subscribe().wait_for(|running| !running).await;
        session.snapshot()
    }
    #[tokio::test]
    async fn a_missing_game_fails_visibly_and_allows_another_attempt() {
        let folder = tempfile::tempdir().unwrap();
        let session = session(folder.path());
        let options = json!({"mode": "solo", "gamePath": folder.path().join("missing Ü"), "host": ""});
        for _ in 0..2 {
            session.start("check", &options).unwrap();
            let state = settled(&session).await;
            assert_eq!(state.phase, "error");
            assert!(state.message.contains("missing FortniteGame"), "{}", state.message);
            assert!(!state.busy);
        }
        assert!(valid_player_name(session.settings().multiplayer_name.as_deref().unwrap()));
    }
    #[tokio::test]
    async fn overlapping_starts_are_rejected_and_an_immediate_stop_settles() {
        let folder = tempfile::tempdir().unwrap();
        let session = session(folder.path());
        let options = json!({"mode": "solo", "gamePath": "C:/missing", "host": ""});
        session.start("launch", &options).unwrap();
        assert!(session.start("launch", &options).unwrap_err().contains("already running"));
        assert!(!session.save_settings(&json!({})).unwrap());
        session.stop().await;
        assert!(!session.busy());
        assert!(session.start("format", &options).is_err());
    }
    #[tokio::test]
    async fn an_existing_download_folder_and_the_saved_game_are_preserved() {
        let folder = tempfile::tempdir().unwrap();
        let session = session(folder.path());
        session.save_settings(&json!({"mode": "host", "gamePath": "C:/My game"})).unwrap();
        let target = folder.path().join("Fortnite-4.2");
        std::fs::create_dir(&target).unwrap();
        std::fs::write(target.join("keep.txt"), "keep").unwrap();
        session.start("download", &json!({"mode": "solo", "gamePath": folder.path()})).unwrap();
        let state = settled(&session).await;
        assert_eq!(state.phase, "error", "{}", state.message);
        assert_eq!(session.settings().game_path, "C:/My game");
        assert_eq!(std::fs::read_to_string(target.join("keep.txt")).unwrap(), "keep");
    }
}
