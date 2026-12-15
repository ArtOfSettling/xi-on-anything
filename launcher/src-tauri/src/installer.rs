//! Getting the recompiled client (host64) for an install. The game is translated and compiled in
//! xi-on-anything's CI for each game build and platform (tools/prebuilt_game.py), and the launcher
//! downloads the one for this computer and the install's game build. Nothing is built here.
//!
//! The game-latest release carries manifest.json: the client version (runtime.json in
//! xi-on-anything), and each archive in the game-<version> release with its game build, platform
//! and SHA-256. Each game build's client goes in its own folder, <data>/clients/<build>, with
//! its runtime.json stamp (in the macOS app's Resources, else beside host64). A stamp older than
//! the manifest's version, or none, means download it again.
//!
//! The sources and the Windows toolchain below serve the phone builds made on this computer
//! (phone.rs, android.rs).

use serde::Serialize;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::Mutex;
use std::time::{Duration, Instant};

pub const REPO: &str = "https://github.com/ff-on-anything/xi-on-anything.git";
pub const BRANCH: &str = "main";
/// The newest manifest, republished with each release (xi-on-anything's game-libs workflow).
/// XI_GAME_MANIFEST and XI_GAME_RELEASES stand in for both, to try clients before they are published.
const MANIFEST_URL: &str = "https://github.com/ff-on-anything/xi-on-anything/releases/download/game-latest/manifest.json";
/// Where a manifest's tag's archives are: {RELEASES}/{tag}/{name}
const RELEASES: &str = "https://github.com/ff-on-anything/xi-on-anything/releases/download";
/// how long a fetched manifest is trusted before asking GitHub again (Play always asks: Fetch::Fresh)
const MANIFEST_TTL: Duration = Duration::from_secs(60);
const APP_NAME: &str = "Final Fantasy XI";
/// Windows: the sources as a tarball of BRANCH
const TARBALL_URL: &str = "https://codeload.github.com/ff-on-anything/xi-on-anything/tar.gz/refs/heads/main";
/// Windows: what a launcher-owned source folder holds instead of .git
const SOURCE_MARK: &str = ".xi-source";

/// Where the client's sources are, and whether the launcher may update them.
pub struct Source {
    pub dir: PathBuf,
    /// the launcher cloned it: fetching and resetting it is fine
    pub owned: bool,
}

/// The launcher's data folder, shared with the game and its tools: the sources, toolchains, clients
/// and Android tools go in it.
pub(crate) const DATA_DIR: &str = "xi-on-anything";
/// The data folder's old name, renamed to DATA_DIR once (migrate_data_root).
const OLD_DATA_DIR: &str = "FFXIRecompile";

/// Where the data folder goes: ~/Library/Application Support (macOS), $XDG_DATA_HOME or
/// ~/.local/share (Linux), %LOCALAPPDATA% (Windows).
fn data_base() -> Option<PathBuf> {
    if cfg!(target_os = "macos") {
        std::env::var_os("HOME").map(|h| PathBuf::from(h).join("Library/Application Support"))
    } else if cfg!(target_os = "linux") {
        std::env::var_os("XDG_DATA_HOME")
            .filter(|d| !d.is_empty())
            .map(PathBuf::from)
            .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".local/share")))
    } else {
        std::env::var_os("LOCALAPPDATA").map(PathBuf::from)
    }
}

/// The data folder: ~/Library/Application Support/xi-on-anything (macOS),
/// $XDG_DATA_HOME/xi-on-anything (Linux), %LOCALAPPDATA%\xi-on-anything (Windows).
pub(crate) fn data_root() -> Option<PathBuf> {
    data_base().map(|b| b.join(DATA_DIR))
}

/// Linux: the data folder, where the clients and the tools go
pub(crate) fn linux_root() -> Option<PathBuf> {
    data_root()
}

/// Renames the old data folder (FFXIRecompile) to the new one once, when only the old one is there.
/// The game does the same with its own FFXI folder in it, so whichever runs first moves it. When both
/// are there, both are left and the new one is used.
pub fn migrate_data_root() {
    if let Some(base) = data_base() {
        if let Some(said) = migrate_in(&base) {
            eprintln!("{said}");
        }
    }
}

/// migrate_data_root in `base`: what it did, or None when there was nothing to do.
fn migrate_in(base: &Path) -> Option<String> {
    let (old, new) = (base.join(OLD_DATA_DIR), base.join(DATA_DIR));
    if !old.is_dir() {
        return None;
    }
    if new.exists() {
        return Some(format!("data folder: {} and {} are both there; using {}", old.display(), new.display(), new.display()));
    }
    Some(match std::fs::rename(&old, &new) {
        Ok(()) => format!("data folder: renamed {} to {}", old.display(), new.display()),
        Err(e) => format!("data folder: could not rename {} to {}: {e}", old.display(), new.display()),
    })
}

pub(crate) fn owned_dir() -> Option<PathBuf> {
    data_root().map(|r| r.join("source"))
}

pub fn source() -> Source {
    let owned = owned_dir().unwrap_or_else(|| PathBuf::from("xi-on-anything-source"));
    // a clone, a tarball of the kit's commit (Linux), or a tarball of main (Windows)
    if owned.join(".git").is_dir() || owned.join(COMMIT_STAMP).is_file() || owned.join(SOURCE_MARK).is_file() {
        return Source { dir: owned, owned: true };
    }
    // development runs only: a release build on a developer's machine installs as a player's does,
    // rather than building in (and over) their checkout
    let dev = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../../ffxi-pc/xi-on-anything");
    if cfg!(debug_assertions) && dev.join("tools").join("setup.py").is_file() {
        return Source { dir: dev, owned: false };
    }
    Source { dir: owned, owned: true }
}

/// The program of the macOS app in `dir`.
fn app_program(dir: &Path) -> PathBuf {
    dir.join(format!("{APP_NAME}.app/Contents/MacOS/{APP_NAME}"))
}
/// This computer's name in the manifest, or None where no client is built for it.
fn platform() -> Option<&'static str> {
    match (std::env::consts::OS, std::env::consts::ARCH) {
        ("macos", "aarch64") => Some("macos-arm64"),
        ("windows", "x86_64") => Some("windows-x64"),
        ("linux", "x86_64") => Some("linux-x86_64"),
        ("linux", "aarch64") => Some("linux-aarch64"),
        _ => None,
    }
}

/// Where the clients go, one folder per game build.
fn clients_dir() -> PathBuf {
    data_root().unwrap_or_else(|| PathBuf::from(DATA_DIR)).join("clients")
}

/// The program in a client's folder.
fn host_in(dir: &Path) -> PathBuf {
    if cfg!(target_os = "macos") {
        app_program(dir)
    } else if cfg!(windows) {
        dir.join("host64.exe")
    } else {
        dir.join("host64")
    }
}

/// The client for a game build, whether it is there or not.
pub fn host_for(build: &str) -> PathBuf {
    host_in(&clients_dir().join(build))
}

/// The client the launcher runs when it does not know the install's game build: none there is
/// one for, so a path that is never there.
pub fn host_path() -> PathBuf {
    host_in(&clients_dir().join("unknown"))
}

/// The stamp a build leaves beside the client (xi-on-anything's tools/buildinfo.py stamp()): the
/// app's Contents/Resources/runtime.json, else runtime.json beside host64.
fn stamp(host: &Path) -> Option<serde_json::Value> {
    let dir = host.parent()?;
    let in_app = dir.file_name().is_some_and(|n| n == "MacOS").then(|| dir.parent().map(|c| c.join("Resources")));
    let path = in_app.flatten().unwrap_or_else(|| dir.to_path_buf()).join("runtime.json");
    serde_json::from_str(&std::fs::read_to_string(path).ok()?).ok()
}

/// The version stamped on the client at `host`, if it has one.
pub fn host_version(host: &Path) -> Option<String> {
    stamp(host).and_then(|s| s.get("version")?.as_str().map(str::to_string))
}
/// One archive of the manifest: the client for a game build on a platform.
#[derive(Clone)]
struct GameFile {
    name: String,
    build: String,
    platform: String,
    sha256: String,
}

/// manifest.json: the client version, the oldest launcher that can run it, and its archives.
#[derive(Clone)]
struct Manifest {
    version: String,
    min_launcher: Option<String>,
    tag: String,
    files: Vec<GameFile>,
}

fn parse_manifest(text: &str) -> Option<Manifest> {
    let v: serde_json::Value = serde_json::from_str(text).ok()?;
    let s = |v: &serde_json::Value, k: &str| v.get(k)?.as_str().map(str::to_string);
    let files = v.get("files")?.as_array()?.iter().filter_map(|f| {
        Some(GameFile { name: s(f, "name")?, build: s(f, "build")?, platform: s(f, "platform")?, sha256: s(f, "sha256")? })
    });
    Some(Manifest {
        version: s(&v, "runtime")?,
        min_launcher: s(&v, "min_launcher"),
        tag: s(&v, "tag")?,
        files: files.collect(),
    })
}

impl Manifest {
    fn file(&self, build: &str) -> Option<&GameFile> {
        let platform = platform()?;
        self.files.iter().find(|f| f.build == build && f.platform == platform)
    }
}


/// Whether a manifest fetched a moment ago will do (the window's checks) or main's must be asked
/// for now (before Play, which rebuilds the client when it is older).
#[derive(Clone, Copy, PartialEq)]
pub enum Fetch {
    Cached,
    Fresh,
}

fn get_text(agent: &ureq::Agent, url: &str, accept: &str) -> Option<String> {
    let mut r = agent.get(url).header("Accept", accept).call().ok()?;
    r.body_mut().with_config().limit(64 << 10).read_to_string().ok()
}
fn fetch_manifest(fetch: Fetch) -> Option<Manifest> {
    static CACHE: Mutex<Option<(Instant, Manifest)>> = Mutex::new(None);
    if fetch == Fetch::Cached {
        if let Some((at, m)) = CACHE.lock().unwrap().as_ref() {
            if at.elapsed() < MANIFEST_TTL {
                return Some(m.clone());
            }
        }
    }
    let agent: ureq::Agent = ureq::Agent::config_builder().timeout_global(Some(Duration::from_secs(10))).build().into();
    let url = std::env::var("XI_GAME_MANIFEST").unwrap_or_else(|_| MANIFEST_URL.into());
    let m = parse_manifest(&get_text(&agent, &url, "*/*")?)?;
    *CACHE.lock().unwrap() = Some((Instant::now(), m.clone()));
    Some(m)
}

#[derive(Serialize, Clone)]
pub struct Status {
    /// the client the launcher would run, and whether it is there
    pub host: String,
    pub has_host: bool,
    /// the game build it was made for, and the install's (both date labels, as meta/builds.json)
    pub built_for: Option<String>,
    pub install_build: Option<String>,
    /// the client version it is (its stamp), and the newest (None when GitHub cannot be reached)
    pub runtime: Option<String>,
    pub runtime_latest: Option<String>,
    /// a client for the install's game build is published for this computer (true when the
    /// manifest cannot be read, so the window does not say otherwise)
    pub available: bool,
    /// the newest client needs a newer launcher than this one
    pub launcher_too_old: bool,
    /// there, for this install's build, and not older than the newest
    pub ready: bool,
}

pub fn status(game: &Path) -> Status {
    status_with(game, Fetch::Cached)
}

/// status(), asking GitHub for the newest manifest now (Fetch::Fresh) rather than taking a recent one
pub fn status_with(game: &Path, fetch: Fetch) -> Status {
    let install_build = crate::gamever::host64_build(game).ok().flatten();
    let host = install_build.as_deref().map_or_else(host_path, host_for);
    let stamp = stamp(&host);
    let stamped = |key: &str| stamp.as_ref().and_then(|s| s.get(key)?.as_str()).map(str::to_string);
    let built = stamped("build");
    let runtime = stamped("version");
    let latest = fetch_manifest(fetch);
    let has_host = host.exists();
    let current = latest.as_ref().map_or(true, |m| runtime.as_deref() == Some(m.version.as_str()));
    let available = match (&latest, &install_build) {
        (Some(m), Some(b)) => m.file(b).is_some(),
        (None, Some(_)) => true,
        (_, None) => false,
    };
    let launcher_too_old = latest.as_ref().and_then(|m| m.min_launcher.as_deref()).is_some_and(|min| {
        let ours = crate::selfupdate::numbers(env!("CARGO_PKG_VERSION"));
        crate::selfupdate::numbers(min).is_some_and(|min| ours.is_some_and(|ours| ours < min))
    });
    Status {
        host: host.to_string_lossy().into_owned(),
        has_host,
        ready: has_host && install_build.is_some() && built == install_build && current,
        built_for: built,
        install_build,
        runtime,
        runtime_latest: latest.map(|m| m.version),
        available,
        launcher_too_old,
    }
}

/// Where an install is, for the window: step n of steps, and how far that step is (None when it
/// cannot say).
#[derive(Serialize, Clone, Default)]
pub struct Progress {
    pub step: u32,
    pub steps: u32,
    pub label: String,
    pub fraction: Option<f32>,
    pub detail: String,
}

pub(crate) fn run_streamed(mut cmd: Command, on_line: &mut dyn FnMut(&str)) -> Result<(), String> {
    let program = format!("{:?}", cmd.get_program());
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        // CREATE_NO_WINDOW: no console for Python, nor for the compilers it starts (they share its
        // hidden one)
        cmd.creation_flags(0x0800_0000);
    }
    let mut child = cmd
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| format!("cannot run {program}: {e}"))?;
    let mut err = child.stderr.take().unwrap();
    let errs = std::thread::spawn(move || {
        let mut s = String::new();
        let _ = err.read_to_string(&mut s);
        s
    });
    // lines end in \n, and progress bars redraw with \r: both end a line here
    let mut out = child.stdout.take().unwrap();
    let mut buf = [0u8; 4096];
    let mut line = Vec::new();
    let mut tail: Vec<String> = Vec::new();
    loop {
        let n = out.read(&mut buf).unwrap_or(0);
        if n == 0 {
            break;
        }
        for &b in &buf[..n] {
            if b == b'\n' || b == b'\r' {
                if !line.is_empty() {
                    let s = String::from_utf8_lossy(&line).into_owned();
                    on_line(&s);
                    tail.push(s);
                    if tail.len() > 12 {
                        tail.remove(0);
                    }
                    line.clear();
                }
            } else {
                line.push(b);
            }
        }
    }
    let status = child.wait().map_err(|e| e.to_string())?;
    let errs = errs.join().unwrap_or_default();
    if status.success() {
        return Ok(());
    }
    let mut lines: Vec<&str> = tail.iter().map(String::as_str).collect();
    lines.extend(errs.lines().rev().take(8).collect::<Vec<_>>().into_iter().rev());
    Err(lines.join("\n").trim().to_string())
}

/// Brings the sources up to date the way this platform got them: a clone is fetched, Windows' tarball
/// of main is downloaded again, and Linux's tarball of the kit's commit is kept (it matches the kit the
/// launcher once built from). Cloning over a tarball's folder fails
/// ("already exists and is not an empty directory"), so only a missing or empty folder is cloned.
pub(crate) fn git(src: &Source, report: &mut dyn FnMut(Progress), step: u32, steps: u32) -> Result<(), String> {
    if !src.owned {
        report(Progress { step, steps, label: "Using the development sources".into(), detail: src.dir.display().to_string(), ..Default::default() });
        return Ok(());
    }
    let has_git = src.dir.join(".git").is_dir();
    if !has_git && (cfg!(windows) || src.dir.join(SOURCE_MARK).is_file()) {
        return fetch_sources(src, report, step, steps);
    }
    if !has_git && src.dir.join(COMMIT_STAMP).is_file() {
        report(Progress { step, steps, label: "Using the installed sources".into(), detail: src.dir.display().to_string(), ..Default::default() });
        return Ok(());
    }
    let mut cmd = Command::new("git");
    if has_git {
        report(Progress { step, steps, label: "Updating the sources".into(), ..Default::default() });
        cmd.arg("-C").arg(&src.dir).args(["fetch", "--depth", "1", "origin", BRANCH]);
        run_streamed(cmd, &mut |_| {})?;
        let mut co = Command::new("git");
        co.arg("-C").arg(&src.dir).args(["checkout", "-q", "-B", BRANCH, "FETCH_HEAD"]);
        run_streamed(co, &mut |_| {})
    } else {
        report(Progress { step, steps, label: "Getting the sources".into(), detail: REPO.into(), ..Default::default() });
        if let Some(parent) = src.dir.parent() {
            std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
        }
        cmd.args(["clone", "--depth", "1", "--branch", BRANCH, REPO]).arg(&src.dir);
        run_streamed(cmd, &mut |_| {})
    }
}

/// Downloads the client for the install at `game`, reporting as it goes. Returns where host64 is.
pub fn install(game: &Path, report: &mut dyn FnMut(Progress)) -> Result<PathBuf, String> {
    const STEPS: u32 = 3;
    let build = crate::gamever::host64_build(game)?.ok_or("This version of the game can't be played with the launcher yet.")?;
    if platform().is_none() {
        return Err("There is no client for this computer: it needs Windows (x64), a Mac with Apple silicon, or Linux on x86_64 or aarch64.".into());
    }
    report(Progress { step: 1, steps: STEPS, label: "Finding the client for this game version".into(), detail: build.clone(), ..Default::default() });
    let m = fetch_manifest(Fetch::Fresh).ok_or("Could not get the list of clients from GitHub. Check the connection and try again.")?;
    let file = m.file(&build).ok_or(format!("There is no client for game version {build} on this computer yet."))?;

    let label = "Downloading the client";
    let dir = clients_dir().join(&build);
    std::fs::create_dir_all(clients_dir()).map_err(|e| e.to_string())?;
    let archive = clients_dir().join(&file.name);
    let releases = std::env::var("XI_GAME_RELEASES").unwrap_or_else(|_| RELEASES.into());
    download(&format!("{releases}/{}/{}", m.tag, file.name), &archive, Some(&file.sha256), &mut |fraction, detail| {
        report(Progress { step: 2, steps: STEPS, label: label.into(), fraction, detail })
    })?;

    report(Progress { step: 3, steps: STEPS, label: "Unpacking the client".into(), ..Default::default() });
    let new = clients_dir().join(format!("{build}.new"));
    let _ = std::fs::remove_dir_all(&new);
    let unpacked = unpack_tar_gz(&archive, &new, 0);
    let _ = std::fs::remove_file(&archive);
    unpacked?;
    replace_dir(&new, &dir)?;
    let host = host_in(&dir);
    if !host.exists() {
        return Err(format!("The client's archive has no {}.", host.display()));
    }
    Ok(host)
}

/// Windows: where the toolchain goes, beside the sources.
pub(crate) fn toolchain_dir() -> Option<PathBuf> {
    owned_dir()?.parent().map(|p| p.join("toolchain"))
}

/// Unpacks a .tar.gz into `into` in-process, leaving out the first `strip` folders of each path (not
/// a system tar: on Windows' PATH there may be Git's GNU tar, which takes C:\ for a host).
pub(crate) fn unpack_tar_gz(archive: &Path, into: &Path, strip: usize) -> Result<(), String> {
    let f = std::fs::File::open(archive).map_err(|e| e.to_string())?;
    let mut t = tar::Archive::new(flate2::read::GzDecoder::new(std::io::BufReader::new(f)));
    for entry in t.entries().map_err(|e| e.to_string())? {
        let mut entry = entry.map_err(|e| e.to_string())?;
        let path = entry.path().map_err(|e| e.to_string())?.into_owned();
        let rel: PathBuf = path.components().skip(strip).collect();
        if rel.as_os_str().is_empty() {
            continue;
        }
        let dst = into.join(&rel);
        if let Some(parent) = dst.parent() {
            std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
        }
        // unpack checks the path stays inside `into`
        entry.unpack(&dst).map_err(|e| format!("{}: {e}", rel.display()))?;
    }
    Ok(())
}

/// Puts `new` in `dir`'s place, the old one removed once the new one is there.
pub(crate) fn replace_dir(new: &Path, dir: &Path) -> Result<(), String> {
    let old = dir.with_extension("old");
    let _ = std::fs::remove_dir_all(&old);
    if dir.exists() {
        std::fs::rename(dir, &old).map_err(|e| format!("{}: {e}", dir.display()))?;
    }
    std::fs::rename(new, dir).map_err(|e| format!("{}: {e}", dir.display()))?;
    let _ = std::fs::remove_dir_all(&old);
    Ok(())
}

/// Windows: the newest sources as a tarball (no git). What earlier builds left in generated\ and
/// build\ moves into the new tree, so only what changed is translated and compiled again.
fn fetch_sources(src: &Source, report: &mut dyn FnMut(Progress), step: u32, steps: u32) -> Result<(), String> {
    if !src.owned {
        report(Progress { step, steps, label: "Using the development sources".into(), detail: src.dir.display().to_string(), ..Default::default() });
        return Ok(());
    }
    let label = "Getting the sources";
    // XI_SOURCE_TARBALL: another branch's tarball, for trying it before it is on main
    let url = std::env::var("XI_SOURCE_TARBALL").unwrap_or_else(|_| TARBALL_URL.to_string());
    report(Progress { step, steps, label: label.into(), detail: url.clone(), ..Default::default() });
    let parent = src.dir.parent().ok_or("no source parent")?;
    std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
    let archive = parent.join("source.tar.gz");
    download(&url, &archive, None, &mut |_, detail| report(Progress { step, steps, label: label.into(), detail, ..Default::default() }))?;
    let new = parent.join("source.new");
    let _ = std::fs::remove_dir_all(&new);
    unpack_tar_gz(&archive, &new, 1)?; // codeload's archive has one top folder, <repo>-<branch>
    let _ = std::fs::remove_file(&archive);
    for keep in ["generated", "build"] {
        let from = src.dir.join(keep);
        if from.is_dir() {
            let to = new.join(keep);
            let _ = std::fs::remove_dir_all(&to);
            std::fs::rename(&from, &to).map_err(|e| format!("{}: {e}", from.display()))?;
        }
    }
    std::fs::write(new.join(SOURCE_MARK), &url).map_err(|e| e.to_string())?;
    replace_dir(&new, &src.dir)
}

/// the file in a tarball's sources that names the commit they are
const COMMIT_STAMP: &str = ".xi-commit";

/// url into dest, reporting how much has come; checked against sha256 when given
pub(crate) fn download(url: &str, dest: &Path, sha256: Option<&str>, on: &mut dyn FnMut(Option<f32>, String)) -> Result<(), String> {
    use sha2::{Digest, Sha256};
    use std::io::Write;
    let agent: ureq::Agent = ureq::Agent::config_builder().timeout_connect(Some(Duration::from_secs(20))).build().into();
    let mut r = agent.get(url).call().map_err(|e| format!("{url}: {e}"))?;
    let total: Option<u64> = r.headers().get("content-length").and_then(|v| v.to_str().ok()?.parse().ok());
    let tmp = dest.with_extension("part");
    if let Some(parent) = dest.parent() {
        std::fs::create_dir_all(parent).map_err(|e| e.to_string())?;
    }
    let mut f = std::fs::File::create(&tmp).map_err(|e| e.to_string())?;
    let mut body = r.body_mut().as_reader();
    let mut hash = Sha256::new();
    let mut buf = vec![0u8; 1 << 16];
    let (mut got, mut last) = (0u64, Instant::now());
    loop {
        let n = body.read(&mut buf).map_err(|e| format!("{url}: {e}"))?;
        if n == 0 {
            break;
        }
        f.write_all(&buf[..n]).map_err(|e| e.to_string())?;
        hash.update(&buf[..n]);
        got += n as u64;
        if last.elapsed() > Duration::from_millis(200) {
            last = Instant::now();
            on(total.map(|t| got as f32 / t as f32), format!("{:.0} of {} MB", got as f64 / 1e6, total.map_or("?".into(), |t| format!("{:.0}", t as f64 / 1e6))));
        }
    }
    drop(f);
    if let Some(want) = sha256 {
        let have = hash.finalize().iter().map(|b| format!("{b:02x}")).collect::<String>();
        if have != want {
            let _ = std::fs::remove_file(&tmp);
            return Err(format!("{url}: the download is not what it should be (SHA-256 {have})"));
        }
    }
    std::fs::rename(&tmp, dest).map_err(|e| e.to_string())
}

/// A program of the system's (python3, the game, steam), without what the AppImage's AppRun set
/// for the launcher alone: PYTHONHOME and PYTHONPATH inside the AppImage (the system's python3 cannot
/// start with them), and the AppImage's folders in LD_LIBRARY_PATH and PATH (its own libraries: the
/// system's xz, say, cannot load the AppImage's older liblzma). What else is there, Steam's Game Mode
/// runtime and overlay among it, stays.
pub fn system(program: impl AsRef<std::ffi::OsStr>) -> Command {
    let mut cmd = Command::new(program);
    let roots = appimage_roots();
    if roots.is_empty() {
        return cmd;
    }
    for var in ["PYTHONHOME", "PYTHONPATH", "PYTHONDONTWRITEBYTECODE"] {
        cmd.env_remove(var);
    }
    for var in ["LD_LIBRARY_PATH", "PATH"] {
        if let Some(value) = std::env::var_os(var) {
            let kept: Vec<PathBuf> = std::env::split_paths(&value)
                .filter(|p| !p.as_os_str().is_empty() && !roots.iter().any(|r| p.starts_with(r)))
                .collect();
            match std::env::join_paths(kept) {
                Ok(v) if !v.is_empty() => cmd.env(var, v),
                _ => cmd.env_remove(var),
            };
        }
    }
    cmd
}

/// Where the running AppImage is mounted (or unpacked): none when the launcher is not one. APPDIR
/// alone is not enough: a launcher restarted after updating itself inherits the old one's APPDIR
/// (AppRun keeps one that is set), while its AppRun adds the new mount to LD_LIBRARY_PATH; the
/// folder this program runs from (<mount>/usr/bin) says which mount it is.
fn appimage_roots() -> Vec<PathBuf> {
    if std::env::var_os("APPIMAGE").is_none() && std::env::var_os("APPDIR").is_none() {
        return Vec::new();
    }
    let mut roots: Vec<PathBuf> = std::env::var_os("APPDIR").filter(|d| !d.is_empty()).map(PathBuf::from).into_iter().collect();
    let mount = std::env::current_exe().ok().and_then(|exe| Some(exe.parent()?.parent()?.parent()?.to_path_buf()));
    if let Some(mount) = mount.filter(|m| m.parent().is_some()) {
        roots.push(mount);
    }
    roots.retain(|r| r.parent().is_some()); // never "/": that would be every folder
    roots
}

/// a python3 that can run the translation (3.9 or later); when there is none, what each one said
pub(crate) fn python3() -> Result<PathBuf, String> {
    let mut tried = Vec::new();
    for p in ["/usr/bin/python3", "/usr/local/bin/python3", "python3"] {
        match system(p).args(["-c", "import sys; print(sys.version.split()[0]); sys.exit(0 if sys.version_info >= (3, 9) else 1)"]).output() {
            Ok(o) if o.status.success() => return Ok(PathBuf::from(p)),
            Ok(o) => {
                let said = [o.stdout, o.stderr].concat();
                let said = String::from_utf8_lossy(&said);
                tried.push(format!("{p}: {}", said.trim().lines().last().unwrap_or("exited with an error")));
            }
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => {}
            Err(e) => tried.push(format!("{p}: {e}")),
        }
    }
    let why = if tried.is_empty() { "none found".to_string() } else { tried.join("; ") };
    Err(format!("No Python 3.9 or later on this system ({why}). SteamOS has one; elsewhere install python3."))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn source_is_found() {
        // a development machine has the checkout beside this repository; anywhere else, the
        // launcher's own folder
        let s = source();
        assert!(!s.dir.as_os_str().is_empty());
    }

    #[test]
    fn stamp_is_in_the_apps_resources_or_beside_host64() {
        let dir = std::env::temp_dir().join(format!("xi-stamp-{}", std::process::id()));
        let app = dir.join("Final Fantasy XI.app/Contents");
        std::fs::create_dir_all(app.join("MacOS")).unwrap();
        std::fs::create_dir_all(app.join("Resources")).unwrap();
        std::fs::write(app.join("Resources/runtime.json"), r#"{"version":"0.2.0","build":"2026-09-03"}"#).unwrap();
        std::fs::write(dir.join("runtime.json"), r#"{"version":"0.1.0"}"#).unwrap();
        let v = |s: Option<serde_json::Value>| s.and_then(|s| s["version"].as_str().map(str::to_string));
        assert_eq!(v(stamp(&app.join("MacOS/Final Fantasy XI"))).as_deref(), Some("0.2.0"));
        assert_eq!(v(stamp(&dir.join("host64"))).as_deref(), Some("0.1.0"));
        assert!(stamp(&dir.join("nowhere/host64")).is_none());
        std::fs::remove_dir_all(dir).unwrap();
    }

    /// A phone build over Linux's tarball sources keeps them, rather than cloning into the folder
    /// (git refuses: "already exists and is not an empty directory").
    #[test]
    #[cfg(not(windows))]
    fn git_keeps_kit_tarball_sources() {
        let dir = std::env::temp_dir().join(format!("xi-kit-src-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join(COMMIT_STAMP), "abc").unwrap();
        std::fs::write(dir.join("README.md"), "").unwrap();
        let src = Source { dir: dir.clone(), owned: true };
        let mut labels = vec![];
        git(&src, &mut |p| labels.push(p.label), 1, 1).unwrap();
        assert_eq!(labels, ["Using the installed sources"]);
        assert!(!dir.join(".git").exists());
        std::fs::remove_dir_all(&dir).unwrap();
    }


    #[test]
    fn migrates_old_data_folder() {
        let base = std::env::temp_dir().join(format!("xi-migrate-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&base);
        assert_eq!(migrate_in(&base), None);
        std::fs::create_dir_all(base.join(OLD_DATA_DIR).join("FFXI")).unwrap();
        assert!(migrate_in(&base).unwrap().contains("renamed"));
        assert!(base.join(DATA_DIR).join("FFXI").is_dir() && !base.join(OLD_DATA_DIR).exists());
        // both there: neither is touched
        std::fs::create_dir_all(base.join(OLD_DATA_DIR)).unwrap();
        assert!(migrate_in(&base).unwrap().contains("both"));
        assert!(base.join(OLD_DATA_DIR).is_dir() && base.join(DATA_DIR).join("FFXI").is_dir());
        std::fs::remove_dir_all(&base).unwrap();
    }

    #[test]
    fn manifest_finds_this_computers_file() {
        let p = platform().unwrap_or("none");
        let text = format!(
            r#"{{"format":"xi-game-manifest/1","runtime":"0.3.1","min_launcher":"0.2.11","tag":"game-0.3.1",
               "files":[{{"name":"a.tar.gz","build":"2026-12-03","platform":"{p}","sha256":"ab"}},
                        {{"name":"b.tar.gz","build":"2026-12-03","platform":"elsewhere","sha256":"cd"}}]}}"#
        );
        let m = parse_manifest(&text).unwrap();
        assert_eq!((m.version.as_str(), m.min_launcher.as_deref(), m.tag.as_str()), ("0.3.1", Some("0.2.11"), "game-0.3.1"));
        if platform().is_some() {
            assert_eq!(m.file("2026-12-03").map(|f| f.name.as_str()), Some("a.tar.gz"));
        }
        assert!(m.file("2009-07-09").is_none());
        assert!(parse_manifest(r#"{"runtime":"0.3.1"}"#).is_none());
    }

    /// The whole download, as a player's first one, into a fresh data folder (XI_TEST_DATA) for the
    /// game at XI_TEST_GAME. With XI_GAME_MANIFEST and XI_GAME_RELEASES it takes unpublished clients:
    ///   cargo test install_downloads_the_client -- --ignored --nocapture
    #[test]
    #[ignore = "downloads the client"]
    fn install_downloads_the_client() {
        let data = PathBuf::from(std::env::var("XI_TEST_DATA").expect("XI_TEST_DATA"));
        let game = PathBuf::from(std::env::var("XI_TEST_GAME").expect("XI_TEST_GAME"));
        for var in ["HOME", "XDG_DATA_HOME", "LOCALAPPDATA"] {
            std::env::set_var(var, &data);
        }
        let host = install(&game, &mut |p| println!("[{}/{}] {} {}", p.step, p.steps, p.label, p.detail)).unwrap();
        println!("{}", host.display());
        let st = status(&game);
        assert!(st.ready, "built for {:?}, install {:?}, runtime {:?}", st.built_for, st.install_build, st.runtime);
    }

    /// the published manifest, as Play asks for it
    #[test]
    #[ignore = "asks GitHub"]
    fn manifest_is_published() {
        assert!(fetch_manifest(Fetch::Fresh).is_some());
    }
}
