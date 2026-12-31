//! Hands a verified update to a small PowerShell helper that waits for this
//! launcher to close, replaces it and starts the new version.
use crate::updates::{Install, Kind, file_hash};
use serde_json::{Value, json};
use std::{fs, path::{Path, PathBuf}, time::Duration};

const HELPER: &[u8] = include_bytes!("../../desktop/install-update.ps1");

pub fn update_kind(executable: &Path) -> Option<Kind> {
    if !cfg!(all(windows, feature = "bundled")) {
        return None;
    }
    let installed = executable.parent()?.join("Uninstall NOVA DROP.exe").exists();
    Some(if installed { Kind::Nsis } else { Kind::Portable })
}

/// Creation time of a running process, which tells it apart from a later
/// process that reused its id.
#[cfg(windows)]
pub fn process_started(pid: u32) -> Option<String> {
    use windows_sys::Win32::{Foundation::{CloseHandle, FILETIME, STILL_ACTIVE}, System::Threading::{GetExitCodeProcess, GetProcessTimes, OpenProcess, PROCESS_QUERY_LIMITED_INFORMATION}};
    let zero = FILETIME { dwLowDateTime: 0, dwHighDateTime: 0 };
    let (mut created, mut exited, mut kernel, mut user, mut code) = (zero, zero, zero, zero, 0);
    // SAFETY: the handle is checked, used only here and closed once; every out pointer is a live local.
    let running = unsafe {
        let handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, pid);
        if handle.is_null() {
            return None;
        }
        let known = GetProcessTimes(handle, &mut created, &mut exited, &mut kernel, &mut user) != 0 && GetExitCodeProcess(handle, &mut code) != 0;
        CloseHandle(handle);
        known && code == STILL_ACTIVE as u32
    };
    let ticks = ((created.dwHighDateTime as i64) << 32) | created.dwLowDateTime as i64;
    // Seven decimals, like .NET's "o" format in the helper; chrono only has 3, 6 or 9.
    let time = chrono::DateTime::from_timestamp(ticks / 10_000_000 - 11_644_473_600, 0)?;
    running.then(|| format!("{}.{:07}Z", time.format("%Y-%m-%dT%H:%M:%S"), ticks % 10_000_000))
}
#[cfg(not(windows))]
pub fn process_started(_pid: u32) -> Option<String> {
    None
}

/// True while an update helper is still replacing this exact launcher.
pub fn pending_update_is_running(cache: &Path, target: &Path, now_ms: i64, started: impl Fn(u32) -> Option<String>) -> bool {
    let Some(pending) = fs::read(cache.join("installing.json")).ok().and_then(|bytes| serde_json::from_slice::<Value>(&bytes).ok()) else { return false };
    let age = pending["startedAt"].as_i64().map(|at| now_ms - at);
    pending["target"].as_str() == target.to_str()
        && age.is_some_and(|age| (0..15 * 60 * 1000).contains(&age))
        && pending["pid"].as_u64().and_then(|pid| u32::try_from(pid).ok()).and_then(started).is_some_and(|time| pending["helperStarted"] == time.as_str())
}

pub async fn launch_helper(update: Install, target: PathBuf, cache: PathBuf, quit: impl FnOnce()) -> Result<(), String> {
    let text = |error: std::io::Error| format!("The update could not be prepared: {error}");
    if update.file.parent() != Some(&*cache) || target.extension().is_none_or(|e| !e.eq_ignore_ascii_case("exe")) {
        return Err("This launcher cannot be updated in place.".into());
    }
    let id = uuid::Uuid::new_v4().to_string();
    let at = |name: String| cache.join(name);
    let (request, helper, ready) = (at(format!("{id}.json")), at(format!("{id}.ps1")), at(format!("{id}.ready")));
    let (apply, pending) = (at(format!("{id}.json.apply")), at("installing.json".into()));
    let parent = std::process::id();
    let details = json!({"id": id, "parentPid": parent, "parentStarted": process_started(parent), "source": update.file, "target": target, "kind": update.kind.name(),
        "sha256": update.sha256, "currentSha256": file_hash(&target).await.map_err(text)?, "version": update.version, "ready": ready, "result": at("update-result.json".into()), "pending": pending});
    fs::write(&helper, HELPER).map_err(text)?;
    fs::write(&request, details.to_string()).map_err(text)?;
    let result = async {
        let mut command = std::process::Command::new("powershell.exe");
        command.args(["-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File"]).arg(&helper).arg("-RequestFile").arg(&request)
            .current_dir(&cache).stdin(std::process::Stdio::null()).stdout(std::process::Stdio::null()).stderr(std::process::Stdio::null());
        #[cfg(windows)]
        std::os::windows::process::CommandExt::creation_flags(&mut command, 0x0800_0000); // CREATE_NO_WINDOW
        // Unlike Electron's helper this child is in no kill-on-close job, so it
        // outlives the launcher without a second bootstrap process.
        let mut child = command.spawn().map_err(|error| format!("The update helper could not be started: {error}"))?;
        let started = process_started(child.id());
        for _ in 0..300 {
            if child.try_wait().map_err(text)?.is_some() {
                return Err("The update helper stopped before the installation was ready.".into());
            }
            if ready.exists() {
                fs::write(&pending, json!({"id": id, "pid": child.id(), "target": target, "helperStarted": started, "startedAt": chrono::Utc::now().timestamp_millis()}).to_string()).map_err(text)?;
                fs::write(&apply, "apply").map_err(text)?;
                return Ok(());
            }
            tokio::time::sleep(Duration::from_millis(100)).await;
        }
        let _ = child.kill();
        Err("The update helper did not become ready. The launcher was kept open.".to_owned())
    }.await;
    if result.is_err() {
        // Without the handoff file the helper must not replace anything.
        let _ = fs::remove_file(&apply);
        let _ = fs::remove_file(&pending);
        return result;
    }
    quit();
    Ok(())
}

/// Reads and removes the receipt left by the last update.
pub fn take_result(cache: &Path, version: &str) -> Option<(&'static str, String)> {
    let file = cache.join("update-result.json");
    let receipt: Value = serde_json::from_slice(&fs::read(&file).ok()?).ok()?;
    let _ = fs::remove_file(file);
    if receipt["success"] != true {
        let reason: String = receipt["message"].as_str().unwrap_or("Unknown error.").chars().take(300).collect();
        return Some(("error", format!("The last update could not finish: {reason}")));
    }
    (receipt["version"] == version).then(|| ("current", format!("Updated to NOVA DROP {version}.")))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_the_exact_recent_helper_blocks_a_launch() {
        let cache = tempfile::tempdir().unwrap();
        let target = Path::new("C:/Games/NOVA DROP.exe");
        let write = |value: Value| fs::write(cache.path().join("installing.json"), value.to_string()).unwrap();
        let running = |now, start: &'static str| pending_update_is_running(cache.path(), target, now, move |pid| (pid == 42).then(|| start.to_owned()));
        assert!(!running(1000, "a"));
        let valid = json!({"pid": 42, "target": target, "helperStarted": "a", "startedAt": 1000});
        write(valid.clone());
        assert!(running(2000, "a"));
        assert!(!running(2000, "reused pid") && !running(999, "a") && !running(1000 + 15 * 60 * 1000, "a"));
        for (key, value) in [("pid", json!(43)), ("pid", json!("42")), ("target", json!("C:/other.exe"))] {
            let mut changed = valid.clone();
            changed[key] = value;
            write(changed);
            assert!(!running(2000, "a"));
        }
    }
    #[test]
    fn update_receipts_are_shown_once() {
        let cache = tempfile::tempdir().unwrap();
        let write = |value: Value| fs::write(cache.path().join("update-result.json"), value.to_string()).unwrap();
        write(json!({"success": true, "version": "0.5.0"}));
        assert_eq!(take_result(cache.path(), "0.5.0").unwrap().0, "current");
        assert!(take_result(cache.path(), "0.5.0").is_none());
        write(json!({"success": false, "message": "locked"}));
        assert_eq!(take_result(cache.path(), "0.5.0").unwrap(), ("error", "The last update could not finish: locked".into()));
    }
    #[cfg(windows)]
    #[test]
    fn process_identity_covers_running_processes_only() {
        let started = process_started(std::process::id()).unwrap();
        assert!(started.len() == 28 && started.ends_with('Z') && chrono::DateTime::parse_from_rfc3339(&started).is_ok(), "{started}");
        assert_eq!(process_started(u32::MAX - 3), None);
    }
    /// Drives the real helper: it must become ready, then refuse to touch the
    /// old launcher because the handoff is cancelled once its parent is gone.
    #[cfg(windows)]
    #[tokio::test]
    async fn helper_leaves_the_launcher_alone_without_a_handoff() {
        let folder = tempfile::Builder::new().prefix("nova helper Ü & apostrophe's ").tempdir().unwrap();
        let (cache, target) = (folder.path().to_path_buf(), folder.path().join("old.exe"));
        let file = cache.join("new.exe");
        fs::write(&target, "old fixture").unwrap();
        fs::write(&file, "new fixture").unwrap();
        let sha256 = file_hash(&file).await.unwrap();
        let mut quit = false;
        launch_helper(Install { file, sha256, version: "0.5.1".into(), kind: Kind::Portable }, target.clone(), cache.clone(), || quit = true).await.unwrap();
        assert!(quit);
        // This test process is the "launcher", and it is still running.
        let now = chrono::Utc::now().timestamp_millis();
        assert!(pending_update_is_running(&cache, &target, now, process_started));
        for item in fs::read_dir(&cache).unwrap().flatten() {
            if item.file_name().to_string_lossy().ends_with(".apply") { fs::remove_file(item.path()).unwrap(); }
        }
        assert_eq!(fs::read_to_string(&target).unwrap(), "old fixture");
        let pid = serde_json::from_slice::<Value>(&fs::read(cache.join("installing.json")).unwrap()).unwrap()["pid"].to_string();
        std::process::Command::new("taskkill").args(["/PID", &pid, "/F"]).output().unwrap();
        std::thread::sleep(Duration::from_millis(500));
    }
}
