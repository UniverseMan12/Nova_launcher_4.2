//! Shows the changelog once after an upgrade, never on a fresh install.
use crate::{settings::write_json, updates::{is_newer, version_parts}};
use serde_json::{Value, json};
use std::{fs, path::{Path, PathBuf}};

const CHANGES: [(&str, &str); 4] = [
    ("Rebuilt in Rust", "NOVA DROP no longer ships its own copy of Chrome. The launcher is smaller and has its own Rust core for settings, sessions and updates."),
    ("A living launcher", "Season 4 fills the whole window. Switching modes snaps one world into the next, and the wind picks up while your session starts."),
    ("Follow your drop", "A glider tracks each real startup step, from the game check to the lobby. Game downloads show speed and time left."),
    ("Every mode up front", "Classic, Thanos and Infinity Showdown each have their own card. Your settings, locker and game folder are kept."),
];

pub struct WhatsNew {
    file: PathBuf,
    version: String,
    pub pending: bool,
}
impl WhatsNew {
    pub fn new(folder: &Path, version: &str, existing_settings: bool) -> Self {
        let file = folder.join("release-history.json");
        let previous = fs::read(&file).ok().and_then(|b| serde_json::from_slice::<Value>(&b).ok()).and_then(|v| v["seenVersion"].as_str().map(str::to_owned)).filter(|v| version_parts(v).is_some());
        let pending = previous.as_deref().map_or(existing_settings, |seen| is_newer(version, seen));
        let mut result = Self { file, version: version.into(), pending };
        if !pending && previous.is_none() {
            let _ = result.acknowledge();
        }
        result
    }
    pub fn snapshot(&self) -> Value {
        json!({"version": self.version, "show": self.pending, "changes": CHANGES.map(|(title, text)| json!({"title": title, "text": text}))})
    }
    pub fn acknowledge(&mut self) -> std::io::Result<()> {
        write_json(&self.file, &json!({"seenVersion": self.version}))?;
        self.pending = false;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn appears_once_after_an_upgrade_and_not_on_a_new_install() {
        let folder = tempfile::tempdir().unwrap();
        assert!(!WhatsNew::new(folder.path(), "0.4.5", false).pending);
        assert!(!WhatsNew::new(folder.path(), "0.4.5", true).pending);
        let mut upgraded = WhatsNew::new(folder.path(), "0.5.0", true);
        assert!(upgraded.pending);
        upgraded.acknowledge().unwrap();
        assert!(!WhatsNew::new(folder.path(), "0.5.0", true).pending);
        assert!(!WhatsNew::new(folder.path(), "0.4.9", true).pending);
        let legacy = tempfile::tempdir().unwrap();
        assert!(WhatsNew::new(legacy.path(), "0.5.0", true).pending);
    }
}
