//! Finds, downloads and verifies launcher releases. Nothing is downloaded or
//! installed without the person asking for it.
use serde::Serialize;
use serde_json::Value;
use sha2::{Digest, Sha256};
use std::{future::Future, path::{Path, PathBuf}, pin::Pin, sync::{Arc, Mutex}, time::{Duration, Instant}};
use tokio::{io::{AsyncReadExt, AsyncWriteExt}, sync::Notify};

pub const REPOSITORY: &str = "UniverseMan12/Nova_launcher_4.2";
const MAX_EXE: u64 = 512 * 1024 * 1024;
const MAX_FEED: usize = 2 * 1024 * 1024;
const MAX_SUMS: usize = 65536;
pub type Task<'a, T> = Pin<Box<dyn Future<Output = Result<T, String>> + Send + 'a>>;

pub fn latest_url() -> String {
    format!("https://api.github.com/repos/{REPOSITORY}/releases/latest")
}
pub fn version_parts(value: &str) -> Option<[u64; 3]> {
    let mut parts = value.strip_prefix('v').unwrap_or(value).split('.').map(|part| {
        let plain = part.bytes().all(|b| b.is_ascii_digit()) && (part == "0" || !part.starts_with('0'));
        if plain { part.parse::<u64>().ok().filter(|n| *n < 1 << 53) } else { None }
    });
    let result = [parts.next()??, parts.next()??, parts.next()??];
    parts.next().is_none().then_some(result)
}
pub fn is_newer(candidate: &str, current: &str) -> bool {
    matches!((version_parts(candidate), version_parts(current)), (Some(a), Some(b)) if a > b)
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Kind {
    Nsis,
    Portable,
}
impl Kind {
    pub fn name(self) -> &'static str {
        match self { Kind::Nsis => "nsis", Kind::Portable => "portable" }
    }
}
#[derive(Clone, Debug, PartialEq)]
pub struct Asset {
    pub name: String,
    pub size: u64,
    pub url: String,
}
#[derive(Clone, Debug, PartialEq)]
pub struct Release {
    pub version: String,
    pub tag: String,
    pub asset: Asset,
    pub checksums: Asset,
    pub sha256: String,
}
pub fn select_release(release: &Value, current: &str, kind: Kind) -> Result<Option<Release>, String> {
    let tag = release["tag_name"].as_str().filter(|tag| version_parts(tag).is_some());
    let flagged = |key: &str| release[key].as_bool().unwrap_or(false);
    let Some(tag) = tag.filter(|_| !flagged("draft") && !flagged("prerelease")) else {
        return Err("The update feed did not return a regular release.".into());
    };
    if !is_newer(tag, current) {
        return Ok(None);
    }
    let version = tag.trim_start_matches('v').to_owned();
    let pick = |name: String, limit: u64| {
        let matches: Vec<_> = release["assets"].as_array().into_iter().flatten().filter(|asset| asset["name"] == name.as_str()).collect();
        let size = match matches[..] { [asset] => asset["size"].as_u64().filter(|size| (1..=limit).contains(size)), _ => None };
        let size = size.ok_or("This release is missing a complete update package. Try again later.")?;
        let url = format!("https://github.com/{REPOSITORY}/releases/download/{tag}/{name}");
        if matches[0]["browser_download_url"] != url.as_str() {
            return Err("The update download address is invalid.".to_owned());
        }
        Ok(Asset { name, size, url })
    };
    let asset = pick(format!("NOVA-DROP-{version}-x64-{}.exe", kind.name()), MAX_EXE)?;
    let checksums = pick("SHA256SUMS.txt".into(), MAX_SUMS as u64)?;
    Ok(Some(Release { version, tag: tag.into(), asset, checksums, sha256: String::new() }))
}
pub fn checksum_for(text: &str, name: &str) -> Result<String, String> {
    let mut matches = text.trim_start_matches('\u{feff}').lines().filter_map(|line| {
        let (hash, rest) = line.split_at_checked(64)?;
        let file = rest.strip_prefix("  ").or_else(|| rest.strip_prefix(" *"))?;
        (file == name && hash.bytes().all(|b| b.is_ascii_hexdigit())).then(|| hash.to_ascii_lowercase())
    });
    match (matches.next(), matches.next()) {
        (Some(hash), None) => Ok(hash),
        _ => Err("The release does not contain one valid checksum for this launcher.".into()),
    }
}
pub async fn file_hash(file: &Path) -> std::io::Result<String> {
    let mut input = tokio::fs::File::open(file).await?;
    let (mut hash, mut buffer) = (Sha256::new(), vec![0; 256 * 1024]);
    loop {
        match input.read(&mut buffer).await? {
            0 => return Ok(format!("{:x}", hash.finalize())),
            count => hash.update(&buffer[..count]),
        }
    }
}

/// Network access, replaceable in tests.
pub trait Source: Send + Sync {
    fn get<'a>(&'a self, url: &'a str) -> Task<'a, Reply>;
}
pub enum Body {
    Http(reqwest::Response),
    #[cfg(test)]
    Bytes(Vec<Vec<u8>>),
}
pub struct Reply {
    pub status: u16,
    pub length: Option<u64>,
    pub body: Body,
}
impl Reply {
    async fn chunk(&mut self) -> Result<Option<Vec<u8>>, String> {
        match &mut self.body {
            Body::Http(response) => response.chunk().await.map(|chunk| chunk.map(|bytes| bytes.to_vec())).map_err(|_| "The connection was interrupted. Try again.".into()),
            #[cfg(test)]
            Body::Bytes(chunks) => Ok((!chunks.is_empty()).then(|| chunks.remove(0))),
        }
    }
    async fn bounded(mut self, limit: usize) -> Result<Vec<u8>, String> {
        match self.status {
            200..=299 => {}
            403 | 429 => return Err("GitHub is limiting update checks. Please try again later.".into()),
            status => return Err(format!("Update service returned HTTP {status}. Please try again later.")),
        }
        let mut result = Vec::new();
        while let Some(chunk) = self.chunk().await? {
            if result.len() + chunk.len() > limit {
                return Err("The update response is too large.".into());
            }
            result.extend(chunk);
        }
        Ok(result)
    }
}
pub struct GitHub(reqwest::Client);
impl GitHub {
    pub fn new() -> Result<Self, String> {
        let builder = reqwest::Client::builder().user_agent("NOVA-DROP-updater").connect_timeout(Duration::from_secs(20));
        #[cfg(not(feature = "update-fixture"))]
        let builder = builder.https_only(true);
        builder.build().map(Self).map_err(|error| error.to_string())
    }
}
impl Source for GitHub {
    fn get<'a>(&'a self, url: &'a str) -> Task<'a, Reply> {
        #[cfg(feature = "update-fixture")]
        let url = &fixture_url(url);
        let request = self.0.get(url).header("Accept", if url.contains("/releases/latest") { "application/vnd.github+json" } else { "*/*" });
        Box::pin(async move {
            let response = request.send().await.map_err(|error| if error.is_timeout() { "The connection timed out." } else { "Check your internet connection and try again." })?;
            Ok(Reply { status: response.status().as_u16(), length: response.content_length(), body: Body::Http(response) })
        })
    }
}
#[cfg(feature = "update-fixture")]
fn fixture_url(url: &str) -> String {
    let feed = std::env::var("LAUNCHER_TEST_FEED").expect("LAUNCHER_TEST_FEED is required by the update fixture");
    format!("{feed}/{}", url.rsplit('/').next().unwrap())
}

struct Temporary(PathBuf);
impl Drop for Temporary {
    fn drop(&mut self) {
        let _ = std::fs::remove_file(&self.0);
    }
}
/// Streams to a temporary file, then renames it once size and hash both match.
pub async fn download(source: &dyn Source, release: &Release, destination: &Path, progress: impl Fn(u64)) -> Result<(), String> {
    let mut reply = source.get(&release.asset.url).await?;
    if !(200..300).contains(&reply.status) {
        return Err(format!("Update download failed (HTTP {}). Try again.", reply.status));
    }
    if reply.length.is_some_and(|length| length != release.asset.size) {
        return Err("The update download size does not match the release.".into());
    }
    let disk = |error: std::io::Error| format!("The update could not be saved: {error}");
    let temporary = Temporary(destination.with_file_name(format!("{}.{}.part", release.asset.name, uuid::Uuid::new_v4())));
    let mut output = tokio::fs::File::create_new(&temporary.0).await.map_err(disk)?;
    let (mut hash, mut received, mut reported) = (Sha256::new(), 0, Instant::now());
    while let Some(chunk) = reply.chunk().await? {
        received += chunk.len() as u64;
        if received > release.asset.size {
            return Err("The update download is larger than expected.".into());
        }
        output.write_all(&chunk).await.map_err(disk)?;
        hash.update(&chunk);
        if reported.elapsed() >= Duration::from_millis(100) || received == release.asset.size {
            progress(received);
            reported = Instant::now();
        }
    }
    if received != release.asset.size || format!("{:x}", hash.finalize()) != release.sha256 {
        return Err("Update verification failed. Download it again.".into());
    }
    output.sync_all().await.map_err(disk)?;
    drop(output);
    // Only this cached file is replaced, never the running launcher.
    tokio::fs::rename(&temporary.0, destination).await.map_err(disk)
}

#[derive(Clone, Debug, Serialize)]
pub struct UpdateState {
    pub phase: &'static str,
    pub version: Option<String>,
    pub received: u64,
    pub total: u64,
    pub message: String,
}
pub struct Install {
    pub file: PathBuf,
    pub sha256: String,
    pub version: String,
    pub kind: Kind,
}
pub struct Hooks {
    pub changed: Box<dyn Fn(UpdateState) + Send + Sync>,
    pub can_install: Box<dyn Fn() -> bool + Send + Sync>,
    pub install: Box<dyn Fn(Install) -> Task<'static, ()> + Send + Sync>,
}
struct Inner {
    state: UpdateState,
    release: Option<Release>,
    downloaded: Option<PathBuf>,
    operation: Option<Arc<Notify>>,
}
pub struct Updates {
    version: String,
    kind: Option<Kind>,
    cache: PathBuf,
    source: Box<dyn Source>,
    hooks: Hooks,
    inner: Mutex<Inner>,
}
impl Updates {
    pub fn new(version: &str, kind: Option<Kind>, cache: PathBuf, source: Box<dyn Source>, hooks: Hooks) -> Self {
        let (phase, message) = if kind.is_some() { ("idle", "Check for launcher updates whenever you like.") } else { ("unsupported", "Updates are available in installed and portable Windows builds.") };
        let state = UpdateState { phase, version: None, received: 0, total: 0, message: message.into() };
        Self { version: version.into(), kind, cache, source, hooks, inner: Mutex::new(Inner { state, release: None, downloaded: None, operation: None }) }
    }
    pub fn snapshot(&self) -> UpdateState {
        self.inner.lock().unwrap().state.clone()
    }
    pub fn installing(&self) -> bool {
        self.snapshot().phase == "installing"
    }
    fn change(&self, edit: impl FnOnce(&mut Inner)) {
        let state = {
            let mut inner = self.inner.lock().unwrap();
            edit(&mut inner);
            inner.state.clone()
        };
        (self.hooks.changed)(state);
    }
    pub fn announce(&self, phase: &'static str, message: String) {
        self.change(|inner| { inner.state.phase = phase; inner.state.message = message; });
    }
    /// Claims the single operation slot, unless something is already running.
    fn begin(&self, allowed: impl FnOnce(&Inner) -> bool) -> Option<Arc<Notify>> {
        let mut inner = self.inner.lock().unwrap();
        if self.kind.is_none() || inner.operation.is_some() || inner.state.phase == "installing" || !allowed(&inner) {
            return None;
        }
        let cancel = Arc::new(Notify::new());
        inner.operation = Some(cancel.clone());
        Some(cancel)
    }
    pub fn cancel(&self) {
        if let Some(operation) = &self.inner.lock().unwrap().operation {
            operation.notify_one();
        }
    }
    async fn fetch_release(&self) -> Result<(Value, Option<Release>), String> {
        let kind = self.kind.ok_or("Updates need an installed or portable Windows launcher.")?;
        let raw = self.source.get(&latest_url()).await?.bounded(MAX_FEED).await?;
        let latest: Value = serde_json::from_slice(&raw).map_err(|_| "The update feed could not be read.")?;
        let Some(mut release) = select_release(&latest, &self.version, kind)? else { return Ok((latest, None)) };
        let sums = self.source.get(&release.checksums.url).await?.bounded(MAX_SUMS).await?;
        release.sha256 = checksum_for(&String::from_utf8_lossy(&sums), &release.asset.name)?;
        Ok((latest, Some(release)))
    }
    pub async fn check(&self) {
        let Some(cancel) = self.begin(|_| true) else { return };
        // Even a cached offer is refreshed: a broken release may be withdrawn.
        self.change(|inner| {
            inner.downloaded = None;
            inner.state = UpdateState { phase: "checking", version: None, received: 0, total: 0, message: "Checking for a new launcher version...".into() };
        });
        let result = tokio::select! {
            _ = cancel.notified() => Err("Update check cancelled.".to_owned()),
            result = tokio::time::timeout(Duration::from_secs(20), self.fetch_release()) => result.unwrap_or_else(|_| Err("The connection timed out.".into())).map_err(|error| format!("Could not check for updates. {error}")),
        };
        let mut downloaded = None;
        if let Ok((_, Some(release))) = &result {
            let file = self.cache.join(&release.asset.name);
            let sized = tokio::fs::metadata(&file).await.is_ok_and(|meta| meta.len() == release.asset.size);
            if sized && file_hash(&file).await.is_ok_and(|hash| hash == release.sha256) {
                downloaded = Some(file);
            }
        }
        self.change(|inner| {
            inner.operation = None;
            let (phase, message) = match &result {
                Err(message) => ("error", message.clone()),
                Ok((latest, None)) => {
                    let tag = latest["tag_name"].as_str().unwrap_or_default();
                    ("current", if is_newer(&self.version, tag) { format!("Your version is newer than the latest available release ({}). No newer update is available.", tag.trim_start_matches('v')) } else { "Your launcher is up to date.".into() })
                }
                Ok(_) if downloaded.is_some() => ("ready", "Update downloaded. Install and restart when you are ready.".into()),
                Ok((_, Some(release))) => ("available", format!("NOVA DROP {} is available.", release.version)),
            };
            inner.release = result.ok().and_then(|(_, release)| release);
            inner.state.version = inner.release.as_ref().map(|release| release.version.clone());
            inner.state.phase = phase;
            inner.state.message = message;
            inner.downloaded = downloaded;
        });
    }
    pub async fn download(&self) {
        let Some(cancel) = self.begin(|inner| inner.release.is_some() && matches!(inner.state.phase, "available" | "error")) else { return };
        let release = self.inner.lock().unwrap().release.clone().expect("checked above");
        self.change(|inner| {
            inner.state = UpdateState { phase: "downloading", version: Some(release.version.clone()), received: 0, total: release.asset.size, message: "Downloading the launcher update...".into() };
        });
        let file = self.cache.join(&release.asset.name);
        let transfer = async {
            tokio::fs::create_dir_all(&self.cache).await.map_err(|error| error.to_string())?;
            download(&*self.source, &release, &file, |received| self.change(|inner| inner.state.received = received)).await
        };
        let result = tokio::select! {
            _ = cancel.notified() => Err(("available", "Download cancelled. You can update later.".to_owned())),
            result = tokio::time::timeout(Duration::from_secs(15 * 60), transfer) => result.unwrap_or_else(|_| Err("The update download took too long. Try again.".into())).map_err(|error| ("error", error)),
        };
        self.change(|inner| {
            inner.operation = None;
            (inner.state.phase, inner.state.message) = match &result {
                Ok(()) => ("ready", "Update downloaded. Install and restart when you are ready.".into()),
                Err((phase, message)) => (*phase, message.clone()),
            };
            inner.downloaded = result.is_ok().then_some(file);
        });
    }
    pub async fn install(&self) -> Result<(), String> {
        let (release, file) = {
            let inner = self.inner.lock().unwrap();
            match (&inner.release, &inner.downloaded) {
                (Some(release), Some(file)) if inner.state.phase == "ready" && inner.operation.is_none() => (release.clone(), file.clone()),
                _ => return Err("Download and verify the update first.".into()),
            }
        };
        if !(self.hooks.can_install)() {
            return Err("Stop your current session or game installation before updating the launcher.".into());
        }
        self.announce("installing", "Preparing update. The launcher will restart...".into());
        let result = self.verified_install(release, file).await;
        if let Err(message) = &result {
            self.change(|inner| { inner.downloaded = None; inner.state.phase = "error"; inner.state.message = message.clone(); });
        }
        result
    }
    async fn verified_install(&self, release: Release, file: PathBuf) -> Result<(), String> {
        let unchanged = async |file: &Path| file_hash(file).await.is_ok_and(|hash| hash == release.sha256);
        if !unchanged(&file).await {
            return Err("The downloaded update changed. Please download it again.".into());
        }
        // The release may have been withdrawn or replaced since the download.
        let offered = tokio::time::timeout(Duration::from_secs(20), self.fetch_release()).await.unwrap_or_else(|_| Err("The connection timed out.".into()));
        let offered = offered.and_then(|(_, offered)| offered.filter(|new| new.tag == release.tag && new.asset == release.asset).ok_or("The available release changed or was withdrawn. Check for updates again.".into()));
        let offered = offered.map_err(|error| format!("The update could not be revalidated. {error} Your current launcher and cached download were kept."))?;
        if offered.sha256 != release.sha256 {
            return Err("The release package changed after downloading. Check for updates and download it again.".into());
        }
        // A game launch could have been requested in the meantime.
        if !(self.hooks.can_install)() {
            return Err("Stop your current session before updating the launcher.".into());
        }
        (self.hooks.install)(Install { file, sha256: release.sha256, version: release.version, kind: self.kind.expect("a release needs a kind") }).await
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;
    use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering::SeqCst};

    const BYTES: &[u8] = b"MZ verified launcher fixture";
    fn digest() -> String { format!("{:x}", Sha256::digest(BYTES)) }
    fn feed(version: &str) -> Value {
        let tag = format!("v{version}");
        let asset = |name: String, size: usize| json!({"name": name, "size": size, "browser_download_url": format!("https://github.com/{REPOSITORY}/releases/download/{tag}/{name}")});
        json!({"tag_name": tag, "draft": false, "prerelease": false, "assets": [asset(format!("NOVA-DROP-{version}-x64-portable.exe"), BYTES.len()), asset("SHA256SUMS.txt".into(), 100)]})
    }
    struct World { feed: Mutex<Value>, sums: Mutex<Option<String>>, status: AtomicUsize, exe: Mutex<Vec<u8>>, exe_requests: AtomicUsize, hang: AtomicBool, installs: AtomicUsize, allowed: AtomicBool }
    struct Fake(Arc<World>);
    impl Source for Fake {
        fn get<'a>(&'a self, url: &'a str) -> Task<'a, Reply> {
            Box::pin(async move {
                let world = &self.0;
                let status = world.status.load(SeqCst) as u16;
                if status == 0 { return Err("offline".into()); }
                let bytes = if url == latest_url() { world.feed.lock().unwrap().to_string().into_bytes() }
                    else if url.ends_with("SHA256SUMS.txt") { let name = world.feed.lock().unwrap()["assets"][0]["name"].as_str().unwrap().to_owned(); format!("{}  {name}\n", world.sums.lock().unwrap().clone().unwrap_or_else(digest)).into_bytes() }
                    else { world.exe_requests.fetch_add(1, SeqCst); if world.hang.load(SeqCst) { std::future::pending::<()>().await; } world.exe.lock().unwrap().clone() };
                Ok(Reply { status, length: Some(bytes.len() as u64), body: Body::Bytes(bytes.chunks(7).map(<[u8]>::to_vec).collect()) })
            })
        }
    }
    fn setup() -> (tempfile::TempDir, Arc<World>, Arc<Updates>) {
        let cache = tempfile::tempdir().unwrap();
        let world = Arc::new(World { feed: Mutex::new(feed("0.5.1")), sums: Mutex::new(None), status: AtomicUsize::new(200), exe: Mutex::new(BYTES.into()), exe_requests: AtomicUsize::new(0), hang: AtomicBool::new(false), installs: AtomicUsize::new(0), allowed: AtomicBool::new(true) });
        let updates = make(&world, cache.path());
        (cache, world, updates)
    }
    fn make(world: &Arc<World>, cache: &Path) -> Arc<Updates> {
        let (a, b) = (world.clone(), world.clone());
        let hooks = Hooks { changed: Box::new(|_| {}), can_install: Box::new(move || a.allowed.load(SeqCst)), install: Box::new(move |_| { b.installs.fetch_add(1, SeqCst); Box::pin(async { Ok(()) }) }) };
        Arc::new(Updates::new("0.5.0", Some(Kind::Portable), cache.into(), Box::new(Fake(world.clone())), hooks))
    }
    fn phase(updates: &Updates) -> &'static str { updates.snapshot().phase }

    #[test]
    fn versions_compare_numerically_and_reject_other_forms() {
        assert!(is_newer("v0.4.10", "0.4.2") && is_newer("1.0.0", "0.99.99"));
        for value in ["0.4.2", "0.4.1", "0.4.3-beta", "v0.4.3/evil", "0.04.3", "9999999999999999999.1.1", "0.5", "0.5.0.1", "", "vv1.0.0", "+1.0.0"] {
            assert!(!is_newer(value, "0.4.2"), "{value}");
        }
    }
    #[test]
    fn release_selection_rejects_anything_unexpected() {
        let select = |value: &Value| select_release(value, "0.5.0", Kind::Portable);
        assert!(select(&feed("0.5.1")).unwrap().is_some());
        assert_eq!(select(&feed("0.4.9")).unwrap(), None);
        assert!(select_release(&feed("0.5.1"), "0.5.0", Kind::Nsis).is_err());
        for edit in [
            (|v: &mut Value| v["draft"] = json!(true)) as fn(&mut Value), |v| v["prerelease"] = json!(true), |v| v["tag_name"] = json!("latest"),
            |v| v["assets"][0]["browser_download_url"] = json!("https://example.com/evil.exe"), |v| v["assets"][0]["size"] = json!(1u64 << 30),
            |v| { let copy = v["assets"][0].clone(); v["assets"].as_array_mut().unwrap().push(copy); }, |v| { v["assets"].as_array_mut().unwrap().pop(); },
        ] {
            let mut value = feed("0.5.1");
            edit(&mut value);
            assert!(select(&value).is_err(), "{value}");
        }
    }
    #[test]
    fn checksums_must_match_the_exact_name_once() {
        let (hash, name) = (digest(), "NOVA-DROP-0.5.1-x64-portable.exe");
        assert_eq!(checksum_for(&format!("\u{feff}{hash} *{name}\r\n"), name).unwrap(), hash);
        for text in [format!("{hash}  {name}\n{hash}  {name}"), format!("{hash}  ../{name}"), "not a checksum".into(), String::new()] {
            assert!(checksum_for(&text, name).is_err());
        }
    }
    #[tokio::test]
    async fn checking_never_downloads_and_a_restart_reuses_the_verified_file() {
        let (cache, world, updates) = setup();
        updates.check().await;
        assert_eq!((phase(&updates), world.exe_requests.load(SeqCst)), ("available", 0));
        updates.download().await;
        assert_eq!((phase(&updates), world.installs.load(SeqCst)), ("ready", 0));
        let restarted = make(&world, cache.path());
        restarted.check().await;
        assert_eq!((phase(&restarted), world.exe_requests.load(SeqCst)), ("ready", 1));
        world.status.store(0, SeqCst);
        restarted.check().await;
        assert_eq!(phase(&restarted), "error");
        assert!(restarted.install().await.unwrap_err().contains("Download and verify"));
        world.status.store(200, SeqCst);
        restarted.check().await;
        restarted.install().await.unwrap();
        assert_eq!((world.installs.load(SeqCst), world.exe_requests.load(SeqCst)), (1, 1));
    }
    #[tokio::test]
    async fn withdrawn_replaced_or_unreachable_releases_are_not_installed() {
        type Edit = fn(&World);
        let cases: [(Edit, &str); 5] = [
            (|w| *w.feed.lock().unwrap() = feed("0.5.0"), "withdrawn"), (|w| *w.feed.lock().unwrap() = feed("0.5.2"), "withdrawn"),
            (|w| *w.sums.lock().unwrap() = Some("0".repeat(64)), "package changed"), (|w| w.status.store(404, SeqCst), "revalidated"), (|w| w.status.store(0, SeqCst), "offline"),
        ];
        for (edit, expected) in cases {
            let (_cache, world, updates) = setup();
            updates.check().await;
            updates.download().await;
            edit(&world);
            let error = updates.install().await.unwrap_err();
            assert!(error.contains(expected), "{error}");
            assert_eq!((world.installs.load(SeqCst), phase(&updates)), (0, "error"));
        }
    }
    #[tokio::test]
    async fn installation_waits_for_sessions_and_detects_tampering() {
        let (cache, world, updates) = setup();
        updates.check().await;
        updates.download().await;
        world.allowed.store(false, SeqCst);
        assert!(updates.install().await.unwrap_err().contains("Stop your"));
        assert_eq!(phase(&updates), "ready");
        world.allowed.store(true, SeqCst);
        std::fs::write(cache.path().join("NOVA-DROP-0.5.1-x64-portable.exe"), "changed").unwrap();
        assert!(updates.install().await.unwrap_err().contains("changed"));
        assert_eq!(world.installs.load(SeqCst), 0);
    }
    #[tokio::test]
    async fn bad_transfers_keep_existing_files_and_leave_no_partial_download() {
        let (cache, world, updates) = setup();
        let file = cache.path().join("NOVA-DROP-0.5.1-x64-portable.exe");
        std::fs::write(&file, "old").unwrap();
        for body in [vec![0; BYTES.len()], b"short".to_vec(), vec![1; BYTES.len() + 9]] {
            *world.exe.lock().unwrap() = body;
            updates.check().await;
            updates.download().await;
            assert_eq!(phase(&updates), "error");
            assert_eq!(std::fs::read_to_string(&file).unwrap(), "old");
            assert_eq!(std::fs::read_dir(cache.path()).unwrap().count(), 1);
        }
    }
    #[tokio::test]
    async fn a_cancelled_download_can_be_retried() {
        let (cache, world, updates) = setup();
        updates.check().await;
        world.hang.store(true, SeqCst);
        let running = tokio::spawn({ let updates = updates.clone(); async move { updates.download().await } });
        while world.exe_requests.load(SeqCst) == 0 { tokio::task::yield_now().await; }
        updates.cancel();
        running.await.unwrap();
        assert_eq!((phase(&updates), std::fs::read_dir(cache.path()).unwrap().count()), ("available", 0));
        world.hang.store(false, SeqCst);
        updates.download().await;
        assert_eq!(phase(&updates), "ready");
    }
}
