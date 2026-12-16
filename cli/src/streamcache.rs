//! Streamed files (a server's `stream/` folders, server/src/stream.rs): downloaded by `vimp play` before the game
//! starts, because the game takes new models only as it starts (client/streamfs.h).
//!
//! The server lists them at `/vimp/stream.json` (a revision and, per file, resource, path, SHA-256 and size) and
//! sends each at `/vimp/stream/<sha256>`. Files are kept once by their hash in
//! `%LOCALAPPDATA%\ViMP\cache\stream\blobs\<two hex digits>\<sha256>`, and each server gets a folder of its own,
//! `...\stream\servers\<server key>\<path>`, laid out with the files' real names (the game knows an asset by its
//! file name), with a `.revision` file. `vimp play` hands that folder and the revision to the game
//! (VIMP_STREAM_DIR, VIMP_STREAM_REV); the game says the revision to the server (HELLO_STREAM).
//!
//! A server that streams nothing (or an older one) answers 404: its folder is removed and the game starts without.

use std::net::SocketAddr;
use std::path::{Path, PathBuf};

use vimp_proto::sha256;

use crate::rescache;
use crate::update::Json;

/// The largest file and the most of one server taken (the server's own defaults are 64 MB and 2 GB).
const MAX_FILE: u64 = 512 << 20;
const MAX_TOTAL: u64 = 8 << 30;
const MAX_FILES: usize = 8192;
/// Past this the blob store drops the files used longest ago.
const KEEP_BYTES: u64 = 8 << 30;
const TRIES: u32 = 4;
/// The extensions the game's streaming takes (server/src/stream.rs EXTENSIONS).
const EXTENSIONS: &[&str] = &["zdr", "zft", "ztd", "ztyp", "zmap", "zbn", "zcd", "zdd", "zmt", "zpl"];
const MAX_PATH: usize = 120;

#[derive(Debug, Clone, PartialEq)]
pub struct Listed {
    pub resource: String,
    pub path: String,
    pub sha: [u8; 32],
    pub size: u64,
}

#[derive(Debug, Clone, PartialEq)]
pub struct List {
    pub revision: [u8; 32],
    pub files: Vec<Listed>,
}

/// What `fetch` did.
#[derive(Debug, Default, Clone, PartialEq)]
pub struct Done {
    /// The server's folder and revision; None when it streams nothing.
    pub ready: Option<(PathBuf, [u8; 32])>,
    pub files: usize,
    pub fetched: usize,
    pub bytes: u64,
}

/// `%LOCALAPPDATA%\ViMP\cache\stream` (VIMP_STREAM_CACHE overrides it).
pub fn base() -> PathBuf {
    if let Some(d) = std::env::var_os("VIMP_STREAM_CACHE").filter(|d| !d.is_empty()) {
        return PathBuf::from(d);
    }
    let local = std::env::var_os("LOCALAPPDATA").map(PathBuf::from).unwrap_or_else(std::env::temp_dir);
    local.join("ViMP").join("cache").join("stream")
}

/// A server's folder: a short key of its address (the game's paths are at most 250 bytes).
pub fn dir_for(base: &Path, server: &str) -> PathBuf {
    let h = sha256::sha256(server.trim().to_ascii_lowercase().as_bytes());
    base.join("servers").join(&sha256::hex(&h)[..16])
}

/// Whether a listed path is taken (the server's own rule, checked again: it decides where a file is written).
pub fn path_allowed(path: &str) -> bool {
    if path.is_empty() || path.len() > MAX_PATH || path.starts_with('/') {
        return false;
    }
    let ok = |s: &str| !s.is_empty() && s != "." && s != ".." && s.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-' || b == b'.');
    if !path.split('/').all(ok) {
        return false;
    }
    match path.rsplit_once('.') {
        Some((stem, ext)) => !stem.is_empty() && !stem.ends_with('/') && EXTENSIONS.contains(&ext.to_ascii_lowercase().as_str()),
        None => false,
    }
}

/// `/vimp/stream.json` into its list; None when it is not one.
pub fn parse_list(body: &str) -> Option<List> {
    let j = Json::parse(body.trim())?;
    let revision = j.str("revision").and_then(sha256::from_hex)?;
    let Some(Json::Arr(a)) = j.get("files") else { return None };
    let mut files = Vec::new();
    for f in a.iter().take(MAX_FILES) {
        let (Some(resource), Some(path), Some(sha), Some(size)) =
            (f.str("resource"), f.str("path"), f.str("sha256").and_then(sha256::from_hex), f.num("size"))
        else {
            continue;
        };
        if !(1.0..=MAX_FILE as f64).contains(&size) || !path_allowed(path) {
            continue;
        }
        files.push(Listed { resource: resource.to_string(), path: path.to_string(), sha, size: size as u64 });
    }
    Some(List { revision, files })
}

fn blob_path(base: &Path, sha: &[u8; 32]) -> PathBuf {
    rescache::path_of(&base.join("blobs"), sha)
}

fn have(base: &Path, f: &Listed) -> bool {
    let p = blob_path(base, &f.sha);
    match std::fs::metadata(&p) {
        Ok(m) if m.len() == f.size => {}
        Ok(_) => {
            let _ = std::fs::remove_file(&p);
            return false;
        }
        Err(_) => return false,
    }
    match std::fs::read(&p) {
        Ok(b) if sha256::sha256(&b) == f.sha => true,
        _ => {
            let _ = std::fs::remove_file(&p);
            false
        }
    }
}

/// Lays out the server's folder from the blobs: each file under its path, then `.revision` last (a folder without
/// it is half made and is made again).
fn lay_out(base: &Path, dir: &Path, list: &List) -> std::io::Result<()> {
    if std::fs::read_to_string(dir.join(".revision")).ok().as_deref() == Some(sha256::hex(&list.revision).as_str()) {
        return Ok(());
    }
    if dir.exists() {
        std::fs::remove_dir_all(dir)?;
    }
    std::fs::create_dir_all(dir)?;
    for f in &list.files {
        let to = f.path.split('/').fold(dir.to_path_buf(), |p, part| p.join(part));
        if let Some(parent) = to.parent() {
            std::fs::create_dir_all(parent)?;
        }
        let from = blob_path(base, &f.sha);
        if std::fs::hard_link(&from, &to).is_err() {
            std::fs::copy(&from, &to)?;
        }
    }
    std::fs::write(dir.join(".revision"), sha256::hex(&list.revision))
}

/// Downloads what the server streams and lays out its folder. `progress` gets bytes done, bytes to fetch and the
/// file (resource/path) before each file, and an empty name at the end.
pub fn fetch(a: &SocketAddr, server: &str, password: Option<&str>, base: &Path, mut progress: impl FnMut(u64, u64, &str)) -> Result<Done, String> {
    let dir = dir_for(base, server);
    let (status, body) = rescache::get(a, "/vimp/stream.json", password, 8 << 20)?;
    if status == 404 {
        let _ = std::fs::remove_dir_all(&dir);
        return Ok(Done::default());
    }
    if status == 401 {
        return Err("the server's password is not right".into());
    }
    if status != 200 {
        return Err(format!("{a}: the streamed file list answered {status}"));
    }
    let list = parse_list(&String::from_utf8_lossy(&body)).ok_or_else(|| format!("{a}: the streamed file list is not readable"))?;
    if list.files.is_empty() {
        let _ = std::fs::remove_dir_all(&dir);
        return Ok(Done::default());
    }
    let mut done = Done { files: list.files.len(), ..Default::default() };
    let mut todo: Vec<&Listed> = Vec::new();
    for f in &list.files {
        if !todo.iter().any(|t| t.sha == f.sha) && !have(base, f) {
            todo.push(f);
        }
    }
    let total: u64 = todo.iter().map(|f| f.size).sum();
    if total > MAX_TOTAL {
        return Err(format!("{a}: its streamed files are over {} GB", MAX_TOTAL >> 30));
    }
    for f in todo {
        let name = format!("{}/{}", f.resource, f.path);
        progress(done.bytes, total, &name);
        let path = format!("/vimp/stream/{}", sha256::hex(&f.sha));
        let mut last = String::new();
        let mut got = None;
        for k in 0..TRIES {
            if k > 0 {
                std::thread::sleep(std::time::Duration::from_millis(300 * k as u64));
            }
            match rescache::get(a, &path, password, f.size) {
                Ok((200, b)) if sha256::sha256(&b) == f.sha => {
                    got = Some(b);
                    break;
                }
                Ok((200, _)) => last = format!("{name}: the server sent other bytes than it listed"),
                Ok((s, _)) => last = format!("{name}: the server answered {s}"),
                Err(e) => last = e,
            }
        }
        let Some(b) = got else { return Err(last) };
        rescache::put(&base.join("blobs"), &f.sha, &b).map_err(|e| format!("cannot write the stream cache ({}): {e}", base.display()))?;
        done.fetched += 1;
        done.bytes += b.len() as u64;
    }
    progress(done.bytes, total, "");
    lay_out(base, &dir, &list).map_err(|e| format!("cannot lay out the streamed files ({}): {e}", dir.display()))?;
    rescache::trim(&base.join("blobs"), KEEP_BYTES);
    done.ready = Some((dir, list.revision));
    Ok(done)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{Read, Write};
    use std::net::TcpListener;

    fn tmp(name: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("vimp-streamcache-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        d
    }

    fn serve(n: usize, answer: impl Fn(&str) -> (u16, Vec<u8>) + Send + 'static) -> SocketAddr {
        let l = TcpListener::bind("127.0.0.1:0").unwrap();
        let a = l.local_addr().unwrap();
        std::thread::spawn(move || {
            for s in l.incoming().take(n) {
                let mut s = s.unwrap();
                let mut buf = [0u8; 1024];
                let k = s.read(&mut buf).unwrap();
                let req = String::from_utf8_lossy(&buf[..k]).to_string();
                let path = req.split_whitespace().nth(1).unwrap_or("").to_string();
                let (st, body) = answer(&path);
                let _ = s.write_all(format!("HTTP/1.1 {st} X\r\nContent-Length: {}\r\n\r\n", body.len()).as_bytes());
                let _ = s.write_all(&body);
            }
        });
        a
    }

    #[test]
    fn paths() {
        assert!(path_allowed("props/bench.zdr"));
        assert!(!path_allowed("../bench.zdr"));
        assert!(!path_allowed("C:/x.zdr"));
        assert!(!path_allowed("x.dll"));
        assert!(!path_allowed("a\\b.zdr"));
    }

    #[test]
    fn downloads_lays_out_and_clears() {
        let base = tmp("fetch");
        let (zdr, typ) = (b"RSC8model".to_vec(), b"RSC8types".to_vec());
        let rev = [5u8; 32];
        let list = format!(
            r#"{{"revision":"{}","files":[{{"resource":"plaza","path":"props/bench.zdr","sha256":"{}","size":9}},{{"resource":"plaza","path":"bench.ztyp","sha256":"{}","size":9}},{{"resource":"plaza","path":"../evil.zdr","sha256":"{}","size":9}}]}}"#,
            sha256::hex(&rev),
            sha256::hex(&sha256::sha256(&zdr)),
            sha256::hex(&sha256::sha256(&typ)),
            sha256::hex(&sha256::sha256(&zdr)),
        );
        let (z2, t2) = (zdr.clone(), typ.clone());
        let answer = move |p: &str| {
            if p == "/vimp/stream.json" {
                return (200, list.clone().into_bytes());
            }
            for b in [&z2, &t2] {
                if p == format!("/vimp/stream/{}", sha256::hex(&sha256::sha256(b))) {
                    return (200, b.clone());
                }
            }
            (404, vec![])
        };
        let a = serve(3, answer.clone());
        let d = fetch(&a, "1.2.3.4:7788", None, &base, |_, _, _| {}).unwrap();
        assert_eq!((d.files, d.fetched, d.bytes), (2, 2, 18));
        let (dir, r) = d.ready.clone().unwrap();
        assert_eq!(r, rev);
        assert_eq!(std::fs::read(dir.join("props").join("bench.zdr")).unwrap(), zdr);
        assert_eq!(std::fs::read(dir.join("bench.ztyp")).unwrap(), typ);
        assert!(!base.join("servers").join("evil.zdr").exists());
        assert_eq!(std::fs::read_to_string(dir.join(".revision")).unwrap(), sha256::hex(&rev));
        // Again: only the list.
        let a = serve(1, answer);
        assert_eq!(fetch(&a, "1.2.3.4:7788", None, &base, |_, _, _| {}).unwrap().fetched, 0);
        // The server stops streaming: the folder goes.
        let a = serve(1, |_| (404, vec![]));
        assert!(fetch(&a, "1.2.3.4:7788", None, &base, |_, _, _| {}).unwrap().ready.is_none());
        assert!(!dir.exists());
        let _ = std::fs::remove_dir_all(&base);
    }

    #[test]
    fn a_wrong_file_stops_it() {
        let base = tmp("wrong");
        let list = format!(
            r#"{{"revision":"{}","files":[{{"resource":"r","path":"a.zdr","sha256":"{}","size":4}}]}}"#,
            sha256::hex(&[1; 32]),
            sha256::hex(&sha256::sha256(b"good")),
        );
        let a = serve(1 + TRIES as usize, move |p| if p == "/vimp/stream.json" { (200, list.clone().into_bytes()) } else { (200, b"evil".to_vec()) });
        assert!(fetch(&a, "s", None, &base, |_, _, _| {}).unwrap_err().contains("other bytes"));
        assert!(!dir_for(&base, "s").join(".revision").exists());
        let _ = std::fs::remove_dir_all(&base);
    }
}
