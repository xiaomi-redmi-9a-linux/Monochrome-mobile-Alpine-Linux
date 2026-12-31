use crate::*;
use std::collections::HashMap;
use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_int};
use std::path::PathBuf;
use std::sync::{Arc, Mutex};

struct FileSecureStorage {
    path: PathBuf,
    map: Mutex<HashMap<String, String>>,
}

impl FileSecureStorage {
    fn new(path: PathBuf) -> Self {
        let map = std::fs::read_to_string(&path)
            .ok()
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_default();
        Self { path, map: Mutex::new(map) }
    }
}

impl SecureStorage for FileSecureStorage {
    fn read(&self, key: String) -> Option<String> {
        self.map.lock().ok()?.get(&key).cloned()
    }
    fn write(&self, key: String, value: Option<String>) {
        if let Ok(mut m) = self.map.lock() {
            match value {
                Some(v) => { m.insert(key, v); }
                None => { m.remove(&key); }
            }
            if let Ok(json) = serde_json::to_string_pretty(&*m) {
                let _ = std::fs::write(&self.path, json);
            }
        }
    }
}

type ChallengeCb = extern "C" fn(c_int);
static CHALLENGE_CB: Mutex<Option<ChallengeCb>> = Mutex::new(None);

struct LinuxChallenge;
impl ChallengeHandler for LinuxChallenge {
    fn on_challenge(&self, state: ChallengeState) {
        let code = match state {
            ChallengeState::Idle => 0,
            ChallengeState::Running => 1,
            ChallengeState::Interactive => 2,
            ChallengeState::Failed => 3,
        };
        if let Ok(guard) = CHALLENGE_CB.lock() {
            if let Some(cb) = *guard {
                cb(code);
            }
        }
    }
}

struct LinuxListener;
impl CoreListener for LinuxListener {
    fn on_library(&self, _state: LibraryState, _revision: u64) {}
    fn on_playlists(&self, _state: PlaylistsState, _revision: u64) {}
    fn on_account(&self, _state: AccountState) {}
    fn on_account_message(&self, _message: String) {}
    fn on_sync_status(&self, _status: SyncStatus) {}
    fn on_api_root(&self, _root: String) {}
    fn on_home(&self, _state: HomeState) {}
    fn on_auth_event(&self, _event: AuthEvent) {}
    fn on_downloads(&self, _state: DownloadsState, _revision: u64) {}
    fn on_download_progress(&self, _progress: DownloadProgress) {}
    fn on_custom_covers(&self, _state: CustomCoversState) {}
    fn on_source_unavailable(&self, _title: String, _source: SourceChoice) {}
}

pub struct MonoLinuxHandle {
    core: Arc<MonoCore>,
}

fn to_c_str(s: String) -> *mut c_char {
    CString::new(s).map(|c| c.into_raw()).unwrap_or(std::ptr::null_mut())
}

fn tracks_to_json(tracks: &[Track]) -> String {
    let items: Vec<serde_json::Value> = tracks.iter().map(|t| {
        let artist = t.artists.iter().map(|a| a.name.as_str()).collect::<Vec<_>>().join(", ");
        serde_json::json!({
            "id": t.id,
            "title": t.title,
            "artist": artist,
            "album": t.album_title.as_deref().unwrap_or(""),
            "artwork": t.artwork.as_deref().unwrap_or(""),
            "duration_ms": t.duration_ms,
            "raw": t,
        })
    }).collect();
    serde_json::to_string(&items).unwrap_or_else(|_| "[]".into())
}

#[no_mangle]
pub extern "C" fn mono_linux_init(data_dir: *const c_char) -> *mut MonoLinuxHandle {
    let dir = if data_dir.is_null() {
        "/home/user/.local/share/monochrome".to_string()
    } else {
        unsafe { CStr::from_ptr(data_dir) }.to_string_lossy().into_owned()
    };
    let _ = std::fs::create_dir_all(&dir);
    let storage = Arc::new(FileSecureStorage::new(PathBuf::from(&dir).join("secure.json")));
    let challenge = Arc::new(LinuxChallenge);
    let listener = Arc::new(LinuxListener);
    let core = MonoCore::new(
        CoreConfig {
            data_dir: dir,
            user_agent: "Monochrome-Linux/0.1 (Alpine; aarch64)".into(),
            lyrics_user_agent: None,
        },
        storage,
        challenge,
        listener,
    );
    core.home.clone().ensure();
    Box::into_raw(Box::new(MonoLinuxHandle { core }))
}

#[no_mangle]
pub extern "C" fn mono_linux_free(handle: *mut MonoLinuxHandle) {
    if !handle.is_null() {
        unsafe { drop(Box::from_raw(handle)); }
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_free_str(s: *mut c_char) {
    if !s.is_null() {
        unsafe { drop(CString::from_raw(s)); }
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_search(handle: *mut MonoLinuxHandle, query: *const c_char) -> *mut c_char {
    if handle.is_null() || query.is_null() { return to_c_str("[]".into()); }
    let h = unsafe { &*handle };
    let q = unsafe { CStr::from_ptr(query) }.to_string_lossy().into_owned();
    let cat = h.core.catalog();
    let res = crate::rt::rt().block_on(async move { cat.search(q).await });
    match res {
        Ok(sr) => to_c_str(tracks_to_json(&sr.tracks)),
        Err(e) => {
            let err = serde_json::json!({ "error": e.to_string() });
            to_c_str(err.to_string())
        }
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_home_songs(handle: *mut MonoLinuxHandle) -> *mut c_char {
    if handle.is_null() { return to_c_str("[]".into()); }
    let h = unsafe { &*handle };
    let hs = h.core.home.state();
    to_c_str(tracks_to_json(&hs.songs.items))
}

#[no_mangle]
pub extern "C" fn mono_linux_liked_tracks(handle: *mut MonoLinuxHandle) -> *mut c_char {
    if handle.is_null() { return to_c_str("[]".into()); }
    let h = unsafe { &*handle };
    let lib = h.core.library().state();
    let tracks: Vec<Track> = lib.liked.into_iter().map(|s| s.track).collect();
    to_c_str(tracks_to_json(&tracks))
}

#[no_mangle]
pub extern "C" fn mono_linux_toggle_like(handle: *mut MonoLinuxHandle, track_json: *const c_char) -> c_int {
    if handle.is_null() || track_json.is_null() { return 0; }
    let h = unsafe { &*handle };
    let s = unsafe { CStr::from_ptr(track_json) }.to_string_lossy();
    if let Ok(t) = serde_json::from_str::<Track>(&s) {
        h.core.library().toggle_like(t);
        return 1;
    }
    0
}

#[no_mangle]
pub extern "C" fn mono_linux_resolve_stream(
    handle: *mut MonoLinuxHandle,
    track_id: *const c_char,
    quality: *const c_char,
) -> *mut c_char {
    if handle.is_null() || track_id.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let id = unsafe { CStr::from_ptr(track_id) }.to_string_lossy().into_owned();
    let q = if quality.is_null() {
        "HIGH".to_string()
    } else {
        unsafe { CStr::from_ptr(quality) }.to_string_lossy().into_owned()
    };
    let streams = h.core.streams();
    let res = crate::rt::rt().block_on(async move { streams.resolve(id, q).await });
    match res {
        Ok(info) => to_c_str(serde_json::json!({
            "url": info.url,
            "format": info.format,
            "lossless": info.lossless,
            "quality": info.quality,
        }).to_string()),
        Err(e) => to_c_str(serde_json::json!({ "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_fetch_url(url: *const c_char, out_len: *mut usize) -> *mut u8 {
    if url.is_null() || out_len.is_null() { return std::ptr::null_mut(); }
    let u = unsafe { CStr::from_ptr(url) }.to_string_lossy().into_owned();
    let res: Option<Vec<u8>> = crate::rt::rt().block_on(async move {
        let client = reqwest::Client::new();
        let resp = client.get(&u).send().await.ok()?;
        resp.bytes().await.ok().map(|b| b.to_vec())
    });
    match res {
        Some(mut v) => {
            let len = v.len();
            let ptr = v.as_mut_ptr();
            std::mem::forget(v);
            unsafe { *out_len = len; }
            ptr
        }
        None => {
            unsafe { *out_len = 0; }
            std::ptr::null_mut()
        }
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_free_bytes(ptr: *mut u8, len: usize) {
    if !ptr.is_null() && len > 0 {
        unsafe { drop(Vec::from_raw_parts(ptr, len, len)); }
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_set_challenge_cb(cb: Option<ChallengeCb>) {
    if let Ok(mut guard) = CHALLENGE_CB.lock() {
        *guard = cb;
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_submit_token(handle: *mut MonoLinuxHandle, token: *const c_char) {
    if handle.is_null() || token.is_null() { return; }
    let h = unsafe { &*handle };
    let t = unsafe { CStr::from_ptr(token) }.to_string_lossy().into_owned();
    h.core.session().on_token(t);
}

#[no_mangle]
pub extern "C" fn mono_linux_challenge_error(handle: *mut MonoLinuxHandle) {
    if handle.is_null() { return; }
    let h = unsafe { &*handle };
    h.core.session().on_challenge_error();
}

#[no_mangle]
pub extern "C" fn mono_linux_is_liked(handle: *mut MonoLinuxHandle, track_id: *const c_char) -> c_int {
    if handle.is_null() || track_id.is_null() { return 0; }
    let h = unsafe { &*handle };
    let id = unsafe { CStr::from_ptr(track_id) }.to_string_lossy();
    let lib = h.core.library().state();
    if lib.liked.iter().any(|s| s.track.id == id.as_ref()) { 1 } else { 0 }
}

#[no_mangle]
pub extern "C" fn mono_linux_fetch_lyrics(handle: *mut MonoLinuxHandle, track_json: *const c_char) -> *mut c_char {
    if handle.is_null() || track_json.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let s = unsafe { CStr::from_ptr(track_json) }.to_string_lossy();
    let track: Track = match serde_json::from_str(&s) {
        Ok(t) => t,
        Err(_) => return to_c_str("{}".into()),
    };
    let api = h.core.lyrics();
    let l = crate::rt::rt().block_on(async move { api.get(track).await });
    let synced: Vec<serde_json::Value> = l.synced.unwrap_or_default().into_iter().map(|line| {
        serde_json::json!({
            "time_ms": line.time_ms,
            "text": line.text,
        })
    }).collect();
    to_c_str(serde_json::json!({
        "instrumental": l.instrumental,
        "source": l.source.unwrap_or_default(),
        "synced": synced,
        "plain": l.plain.unwrap_or_default(),
    }).to_string())
}
