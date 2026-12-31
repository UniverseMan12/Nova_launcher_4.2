//! Saved preferences and launch options. Field names and rules match earlier
//! launcher versions, so an existing settings.json keeps working.
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::{fs, io::Write, path::Path};

/// Bump when the experimental behavior or its known risks materially change.
/// Keep in step with desktop/options.mjs, which checks the same value again.
pub const AUTO_SPRINT_ACKNOWLEDGEMENT: u64 = 1;
const MODES: [&str; 3] = ["solo", "host", "join"];
const GAME_MODES: [&str; 3] = ["classic", "thanos", "infinity"];

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Settings {
    pub auto_sprint: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub auto_sprint_beta_acknowledged: Option<u64>,
    pub mode: String,
    pub game_mode: String,
    pub game_path: String,
    pub host: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub multiplayer_name: Option<String>,
}

pub fn valid_player_name(name: &str) -> bool {
    name.strip_prefix("Player_").is_some_and(|id| id.len() == 12 && id.bytes().all(|b| matches!(b, b'0'..=b'9' | b'a'..=b'f')))
}
fn length(text: &str) -> usize {
    text.encode_utf16().count()
}

impl Settings {
    /// Recovers what it can from damaged or older settings.
    pub fn normalize(value: &Value) -> Self {
        let text = |key: &str| value.get(key).and_then(Value::as_str);
        let one_of = |key: &str, allowed: &[&str]| text(key).filter(|v| allowed.contains(v)).unwrap_or(allowed[0]).to_owned();
        let bounded = |key: &str, limit| text(key).filter(|v| length(v) <= limit).unwrap_or_default().to_owned();
        let auto_sprint = value.get("autoSprint") == Some(&Value::Bool(true)) && acknowledged(value);
        Self {
            auto_sprint,
            auto_sprint_beta_acknowledged: auto_sprint.then_some(AUTO_SPRINT_ACKNOWLEDGEMENT),
            mode: one_of("mode", &MODES),
            game_mode: one_of("gameMode", &GAME_MODES),
            game_path: bounded("gamePath", 2048),
            host: bounded("host", 64),
            multiplayer_name: text("multiplayerName").filter(|v| valid_player_name(v)).map(str::to_owned),
        }
    }
    pub fn load(file: &Path) -> Self {
        let value = fs::read(file).ok().and_then(|bytes| serde_json::from_slice(&bytes).ok()).unwrap_or(Value::Null);
        Self::normalize(&value)
    }
    /// Strict check of a launch request from the page.
    pub fn for_launch(value: &Value) -> Result<Self, String> {
        let text = |key: &str| value.get(key).and_then(Value::as_str);
        let mode = text("mode").filter(|v| MODES.contains(v)).ok_or("Choose Solo, Host or Join.")?;
        let path = text("gamePath").filter(|v| !v.trim().is_empty() && length(v) <= 2048).ok_or("Choose the folder containing FortniteGame and Engine.")?;
        let host = text("host").unwrap_or_default().trim();
        if length(host) > 64 {
            return Err("The host address is too long.".into());
        }
        let game_mode = match value.get("gameMode") {
            None => "classic",
            Some(v) => v.as_str().filter(|v| GAME_MODES.contains(v)).ok_or("Choose Classic, Thanos or Infinity Showdown.")?,
        };
        let auto_sprint = match value.get("autoSprint") {
            None => false,
            Some(v) => v.as_bool().ok_or("Invalid Auto-Sprint setting.")?,
        };
        if auto_sprint && !acknowledged(value) {
            return Err("Auto-Sprint is an experimental beta. Enable it in Settings after reading the warning.".into());
        }
        Ok(Self {
            auto_sprint,
            auto_sprint_beta_acknowledged: auto_sprint.then_some(AUTO_SPRINT_ACKNOWLEDGEMENT),
            mode: mode.into(),
            game_mode: game_mode.into(),
            game_path: path.trim().into(),
            host: host.into(),
            multiplayer_name: None,
        })
    }
}
fn acknowledged(value: &Value) -> bool {
    value.get("autoSprintBetaAcknowledged").and_then(Value::as_u64) == Some(AUTO_SPRINT_ACKNOWLEDGEMENT)
}

/// Never truncates the last good file: the replacement is fully written and
/// flushed beside it before an atomic rename.
pub fn write_json(file: &Path, value: &impl Serialize) -> std::io::Result<()> {
    let folder = file.parent().unwrap_or(Path::new("."));
    fs::create_dir_all(folder)?;
    let temporary = file.with_file_name(format!("{}.{}.tmp", file.file_name().unwrap_or_default().to_string_lossy(), uuid::Uuid::new_v4()));
    let result = (|| {
        let mut output = fs::OpenOptions::new().write(true).create_new(true).open(&temporary)?;
        output.write_all(&serde_json::to_vec(value)?)?;
        output.sync_all()?;
        drop(output);
        fs::rename(&temporary, file)
    })();
    if result.is_err() {
        let _ = fs::remove_file(&temporary);
    }
    result
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn corrupt_settings_recover_without_losing_valid_choices() {
        for value in [Value::Null, json!("broken"), json!([]), json!(42), json!({"gamePath":[],"host":{},"mode":"invalid"})] {
            assert_eq!(serde_json::to_value(Settings::normalize(&value)).unwrap(), json!({"autoSprint":false,"mode":"solo","gameMode":"classic","gamePath":"","host":""}));
        }
        let saved = Settings::normalize(&json!({"mode":"join","gamePath":"C:/game","host":"FN42:25.1.2.3","gameMode":"infinity","multiplayerName":"Player_abcdef123456","unknown":1}));
        assert_eq!((saved.mode.as_str(), saved.game_mode.as_str(), saved.game_path.as_str(), saved.host.as_str()), ("join", "infinity", "C:/game", "FN42:25.1.2.3"));
        assert_eq!(saved.multiplayer_name.as_deref(), Some("Player_abcdef123456"));
        assert_eq!(Settings::normalize(&json!({"multiplayerName":"Player_ABC"})).multiplayer_name, None);
    }
    #[test]
    fn launch_requests_are_validated_and_trimmed() {
        for value in [Value::Null, json!({}), json!({"mode":"shell","gamePath":"C:/game"}), json!({"mode":"solo","gamePath":" "}), json!({"mode":"solo","gamePath":"C:/game","gameMode":"other"}), json!({"mode":"solo","gamePath":"C:/game","host":"1".repeat(65)})] {
            assert!(Settings::for_launch(&value).is_err(), "{value}");
        }
        let options = Settings::for_launch(&json!({"mode":"join","gamePath":" C:/game ","host":" 25.1.2.3 "})).unwrap();
        assert_eq!((options.game_path.as_str(), options.host.as_str(), options.game_mode.as_str()), ("C:/game", "25.1.2.3", "classic"));
    }
    #[test]
    fn auto_sprint_needs_the_current_warning_every_time() {
        for ack in [json!(null), json!(false), json!(true), json!(0), json!(2), json!("1")] {
            let value = json!({"mode":"solo","gamePath":"C:/game","autoSprint":true,"autoSprintBetaAcknowledged":ack});
            assert!(!Settings::normalize(&value).auto_sprint);
            assert!(Settings::for_launch(&value).unwrap_err().contains("experimental beta"));
        }
        let mut value = json!({"mode":"solo","gamePath":"C:/game","autoSprint":true,"autoSprintBetaAcknowledged":1});
        assert!(Settings::for_launch(&value).unwrap().auto_sprint);
        value["autoSprint"] = json!(false);
        assert_eq!(Settings::normalize(&value).auto_sprint_beta_acknowledged, None);
    }
    #[test]
    fn a_failed_save_keeps_the_previous_file_and_leaves_no_debris() {
        let folder = tempfile::tempdir().unwrap();
        let file = folder.path().join("settings.json");
        write_json(&file, &json!({"a":1})).unwrap();
        write_json(&file, &json!({"a":2})).unwrap();
        assert_eq!(fs::read_to_string(&file).unwrap(), r#"{"a":2}"#);
        // A folder in the way makes the final rename fail.
        let blocked = folder.path().join("blocked");
        fs::create_dir_all(blocked.join("child")).unwrap();
        assert!(write_json(&blocked, &json!(1)).is_err());
        assert_eq!(fs::read_dir(folder.path()).unwrap().count(), 2);
    }
}
