//! The session engine (Node, the worker and the verified backend payload) that
//! is embedded in released EXEs and unpacked once per version.
use std::path::{Path, PathBuf};

pub struct Runtime {
    pub node: PathBuf,
    pub worker: PathBuf,
    /// Source folder in development; ignored when a payload is present.
    pub root: PathBuf,
    pub payload: Option<PathBuf>,
}

#[cfg(not(feature = "bundled"))]
pub fn prepare(_data: &Path) -> Result<Runtime, String> {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).parent().expect("the crate lives in the repository").to_path_buf();
    Ok(Runtime { node: "node".into(), worker: root.join("desktop/worker.mjs"), root, payload: None })
}

#[cfg(feature = "bundled")]
pub fn prepare(data: &Path) -> Result<Runtime, String> {
    static BUNDLE: &[u8] = include_bytes!("../../build/bundle.zip");
    let root = unpack(BUNDLE, env!("NOVA_BUNDLE_SHA256"), &data.join("runtime")).map_err(|error| format!("Could not unpack the launcher files: {error}"))?;
    let node = root.join(if cfg!(windows) { "node.exe" } else { "node" });
    Ok(Runtime { node, worker: root.join("worker/worker.mjs"), payload: Some(root.join("payload")), root })
}

/// Unpacks beside the destination and renames, so an interrupted first start
/// never leaves a half-written runtime that looks complete.
#[cfg(any(test, feature = "bundled"))]
fn unpack(bundle: &[u8], digest: &str, folder: &Path) -> std::io::Result<PathBuf> {
    use std::fs;
    let name = &digest[..16];
    let destination = folder.join(name);
    if fs::read_to_string(destination.join(".complete")).is_ok_and(|text| text == digest) {
        return Ok(destination);
    }
    fs::create_dir_all(folder)?;
    let staging = folder.join(format!("{name}.{}.tmp", std::process::id()));
    if staging.exists() {
        fs::remove_dir_all(&staging)?;
    }
    // ZipArchive::extract rejects entries that would escape the folder.
    zip::ZipArchive::new(std::io::Cursor::new(bundle)).and_then(|mut archive| archive.extract(&staging)).map_err(std::io::Error::other)?;
    fs::write(staging.join(".complete"), digest)?;
    if destination.exists() {
        fs::remove_dir_all(&destination)?;
    }
    fs::rename(&staging, &destination)?;
    // Runtimes of earlier versions are ours, named by digest, and unused now.
    for item in fs::read_dir(folder)?.flatten() {
        let old = item.file_name().to_string_lossy().into_owned();
        let ours = old.get(..16).is_some_and(|id| id.bytes().all(|b| b.is_ascii_hexdigit())) && (old.len() == 16 || old.ends_with(".tmp"));
        if ours && old != name {
            let _ = fs::remove_dir_all(item.path());
        }
    }
    Ok(destination)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::{fs, io::Write};
    use zip::write::SimpleFileOptions;

    fn bundle(name: &str) -> Vec<u8> {
        let mut writer = zip::ZipWriter::new(std::io::Cursor::new(Vec::new()));
        writer.start_file(name, SimpleFileOptions::default()).unwrap();
        writer.write_all(b"engine").unwrap();
        writer.finish().unwrap().into_inner()
    }
    #[test]
    fn unpacks_once_repairs_partial_folders_and_removes_old_versions() {
        let folder = tempfile::tempdir().unwrap();
        let (first, second) = ("a".repeat(64), "b".repeat(64));
        let root = unpack(&bundle("worker/worker.mjs"), &first, folder.path()).unwrap();
        fs::write(root.join("kept"), "").unwrap();
        assert_eq!(unpack(b"never read again", &first, folder.path()).unwrap(), root);
        assert!(root.join("kept").exists());
        fs::remove_file(root.join(".complete")).unwrap();
        unpack(&bundle("worker/worker.mjs"), &first, folder.path()).unwrap();
        assert!(root.join("worker/worker.mjs").exists() && !root.join("kept").exists());
        fs::create_dir(folder.path().join("my own folder")).unwrap();
        unpack(&bundle("node.exe"), &second, folder.path()).unwrap();
        assert!(!root.exists() && folder.path().join("my own folder").exists());
    }
    #[test]
    fn rejects_entries_outside_the_runtime_folder() {
        let folder = tempfile::tempdir().unwrap();
        assert!(unpack(&bundle("../escaped"), &"c".repeat(64), &folder.path().join("runtime")).is_err());
        assert!(!folder.path().join("escaped").exists());
    }
}
