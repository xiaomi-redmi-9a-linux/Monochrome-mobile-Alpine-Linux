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
    scrobbler: Arc<crate::scrobble::Scrobbler>,
    dsp: Arc<crate::dsp::Dsp>,
}

fn to_c_str(s: String) -> *mut c_char {
    CString::new(s).map(|c| c.into_raw()).unwrap_or(std::ptr::null_mut())
}

fn tracks_to_val(tracks: &[Track]) -> serde_json::Value {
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
    serde_json::Value::Array(items)
}

fn tracks_to_json(tracks: &[Track]) -> String {
    serde_json::to_string(&tracks_to_val(tracks)).unwrap_or_else(|_| "[]".into())
}

fn albums_to_val(albums: &[Album]) -> serde_json::Value {
    let items: Vec<serde_json::Value> = albums.iter().map(|a| {
        let artist = a.artists.iter().map(|x| x.name.as_str()).collect::<Vec<_>>().join(", ");
        serde_json::json!({
            "id": a.id,
            "title": a.title,
            "artist": artist,
            "year": a.year().unwrap_or_default(),
            "kind": a.type_label(),
            "raw": a,
        })
    }).collect();
    serde_json::Value::Array(items)
}

fn artists_to_val(artists: &[Artist]) -> serde_json::Value {
    let items: Vec<serde_json::Value> = artists.iter().map(|a| {
        serde_json::json!({
            "id": a.id,
            "name": a.name,
            "raw": a,
        })
    }).collect();
    serde_json::Value::Array(items)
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
    let ua = "Monochrome-Linux/0.1 (Alpine; aarch64)".to_string();
    let scrobbler = crate::scrobble::Scrobbler::new(dir.clone(), ua.clone(), storage.clone());
    let dsp = crate::dsp::dsp_engine(dir.clone());
    let core = MonoCore::new(
        CoreConfig {
            data_dir: dir,
            user_agent: ua,
            lyrics_user_agent: None,
        },
        storage,
        challenge,
        listener,
    );
    core.home.clone().ensure();
    core.home.clone().ensure_explore(0, false);
    Box::into_raw(Box::new(MonoLinuxHandle { core, scrobbler, dsp }))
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
    if let Some(path) = h.core.downloads().local_path(id.clone()) {
        return to_c_str(serde_json::json!({
            "url": format!("file://{path}"),
            "format": "offline",
            "lossless": true,
            "quality": "offline",
        }).to_string());
    }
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

#[no_mangle]
pub extern "C" fn mono_linux_search_full(handle: *mut MonoLinuxHandle, query: *const c_char) -> *mut c_char {
    if handle.is_null() || query.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let q = unsafe { CStr::from_ptr(query) }.to_string_lossy().into_owned();
    let cat = h.core.catalog();
    let res = crate::rt::rt().block_on(async move { cat.search(q).await });
    match res {
        Ok(sr) => to_c_str(serde_json::json!({
            "tracks": tracks_to_val(&sr.tracks),
            "albums": albums_to_val(&sr.albums),
            "artists": artists_to_val(&sr.artists),
        }).to_string()),
        Err(e) => to_c_str(serde_json::json!({ "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_album_page(handle: *mut MonoLinuxHandle, album_id: *const c_char) -> *mut c_char {
    if handle.is_null() || album_id.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let id = unsafe { CStr::from_ptr(album_id) }.to_string_lossy().into_owned();
    let cat = h.core.catalog();
    let res = crate::rt::rt().block_on(async move { cat.album(id).await });
    match res {
        Ok(ap) => {
            let saved = h.core.library().state().albums.iter().any(|s| s.album.id == ap.album.id);
            let artist = ap.album.artists.iter().map(|x| x.name.as_str()).collect::<Vec<_>>().join(", ");
            to_c_str(serde_json::json!({
                "album": {
                    "id": ap.album.id,
                    "title": ap.album.title,
                    "artist": artist,
                    "year": ap.album.year().unwrap_or_default(),
                    "kind": ap.album.type_label(),
                    "raw": ap.album,
                },
                "tracks": tracks_to_val(&ap.tracks),
                "saved": saved,
            }).to_string())
        }
        Err(e) => to_c_str(serde_json::json!({ "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_artist_page(handle: *mut MonoLinuxHandle, artist_id: *const c_char) -> *mut c_char {
    if handle.is_null() || artist_id.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let id = unsafe { CStr::from_ptr(artist_id) }.to_string_lossy().into_owned();
    let cat = h.core.catalog();
    let res = crate::rt::rt().block_on(async move { cat.artist(id).await });
    match res {
        Ok(ap) => {
            let saved = h.core.library().state().artists.iter().any(|s| s.artist.id == ap.artist.id);
            to_c_str(serde_json::json!({
                "artist": {
                    "id": ap.artist.id,
                    "name": ap.artist.name,
                    "raw": ap.artist,
                },
                "top_tracks": tracks_to_val(&ap.top_tracks),
                "albums": albums_to_val(&ap.albums),
                "singles": albums_to_val(&ap.singles),
                "saved": saved,
            }).to_string())
        }
        Err(e) => to_c_str(serde_json::json!({ "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_library_overview(handle: *mut MonoLinuxHandle) -> *mut c_char {
    if handle.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let st = h.core.library().state();
    let liked: Vec<Track> = st.liked.into_iter().map(|s| s.track).collect();
    let albums: Vec<Album> = st.albums.into_iter().map(|s| s.album).collect();
    let artists: Vec<Artist> = st.artists.into_iter().map(|s| s.artist).collect();
    let history: Vec<Track> = st.history.into_iter().map(|s| s.track).collect();
    to_c_str(serde_json::json!({
        "liked": tracks_to_val(&liked),
        "albums": albums_to_val(&albums),
        "artists": artists_to_val(&artists),
        "history": tracks_to_val(&history),
    }).to_string())
}

#[no_mangle]
pub extern "C" fn mono_linux_toggle_album(handle: *mut MonoLinuxHandle, album_json: *const c_char) -> c_int {
    if handle.is_null() || album_json.is_null() { return 0; }
    let h = unsafe { &*handle };
    let s = unsafe { CStr::from_ptr(album_json) }.to_string_lossy();
    if let Ok(a) = serde_json::from_str::<Album>(&s) {
        let id = a.id.clone();
        h.core.library().toggle_album(a);
        return if h.core.library().state().albums.iter().any(|x| x.album.id == id) { 1 } else { 0 };
    }
    0
}

#[no_mangle]
pub extern "C" fn mono_linux_toggle_artist(handle: *mut MonoLinuxHandle, artist_json: *const c_char) -> c_int {
    if handle.is_null() || artist_json.is_null() { return 0; }
    let h = unsafe { &*handle };
    let s = unsafe { CStr::from_ptr(artist_json) }.to_string_lossy();
    if let Ok(a) = serde_json::from_str::<Artist>(&s) {
        let id = a.id.clone();
        h.core.library().toggle_artist(a);
        return if h.core.library().state().artists.iter().any(|x| x.artist.id == id) { 1 } else { 0 };
    }
    0
}

#[no_mangle]
pub extern "C" fn mono_linux_record_play(handle: *mut MonoLinuxHandle, track_json: *const c_char) {
    if handle.is_null() || track_json.is_null() { return; }
    let h = unsafe { &*handle };
    let s = unsafe { CStr::from_ptr(track_json) }.to_string_lossy();
    if let Ok(t) = serde_json::from_str::<Track>(&s) {
        h.core.library().record_play(t);
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_playlists_list(handle: *mut MonoLinuxHandle) -> *mut c_char {
    if handle.is_null() { return to_c_str("[]".into()); }
    let h = unsafe { &*handle };
    let st = h.core.playlists().state();
    let arr: Vec<serde_json::Value> = st.playlists.into_iter().map(|p| {
        let tracks: Vec<Track> = p.tracks.into_iter().map(|s| s.track).collect();
        serde_json::json!({
            "id": p.id,
            "name": p.name,
            "count": tracks.len(),
            "tracks": tracks_to_val(&tracks),
        })
    }).collect();
    to_c_str(serde_json::Value::Array(arr).to_string())
}

#[no_mangle]
pub extern "C" fn mono_linux_playlist_create(handle: *mut MonoLinuxHandle, name: *const c_char) -> *mut c_char {
    if handle.is_null() || name.is_null() { return to_c_str("".into()); }
    let h = unsafe { &*handle };
    let n = unsafe { CStr::from_ptr(name) }.to_string_lossy().into_owned();
    let pl = h.core.playlists().create(n, vec![], String::new(), None, false);
    to_c_str(pl.id)
}

#[no_mangle]
pub extern "C" fn mono_linux_playlist_delete(handle: *mut MonoLinuxHandle, id: *const c_char) {
    if handle.is_null() || id.is_null() { return; }
    let h = unsafe { &*handle };
    let pid = unsafe { CStr::from_ptr(id) }.to_string_lossy().into_owned();
    h.core.playlists().delete(pid);
}

#[no_mangle]
pub extern "C" fn mono_linux_playlist_add_track(
    handle: *mut MonoLinuxHandle,
    playlist_id: *const c_char,
    track_json: *const c_char,
) -> c_int {
    if handle.is_null() || playlist_id.is_null() || track_json.is_null() { return 0; }
    let h = unsafe { &*handle };
    let pid = unsafe { CStr::from_ptr(playlist_id) }.to_string_lossy().into_owned();
    let s = unsafe { CStr::from_ptr(track_json) }.to_string_lossy();
    if let Ok(t) = serde_json::from_str::<Track>(&s) {
        return h.core.playlists().add_tracks(pid, vec![t]);
    }
    0
}

#[no_mangle]
pub extern "C" fn mono_linux_playlist_remove_track(
    handle: *mut MonoLinuxHandle,
    playlist_id: *const c_char,
    track_id: *const c_char,
    index: c_int,
) {
    if handle.is_null() || playlist_id.is_null() || track_id.is_null() { return; }
    let h = unsafe { &*handle };
    let pid = unsafe { CStr::from_ptr(playlist_id) }.to_string_lossy().into_owned();
    let tid = unsafe { CStr::from_ptr(track_id) }.to_string_lossy().into_owned();
    h.core.playlists().remove_track(pid, tid, index);
}

#[no_mangle]
pub extern "C" fn mono_linux_download_track(handle: *mut MonoLinuxHandle, track_json: *const c_char) -> c_int {
    if handle.is_null() || track_json.is_null() { return 0; }
    let h = unsafe { &*handle };
    let s = unsafe { CStr::from_ptr(track_json) }.to_string_lossy();
    if let Ok(t) = serde_json::from_str::<Track>(&s) {
        h.core.downloads().download(vec![t]);
        return 1;
    }
    0
}

#[no_mangle]
pub extern "C" fn mono_linux_downloads_list(handle: *mut MonoLinuxHandle) -> *mut c_char {
    if handle.is_null() { return to_c_str("[]".into()); }
    let h = unsafe { &*handle };
    let st = h.core.downloads().state();
    let arr: Vec<serde_json::Value> = st.items.into_iter().map(|d| {
        let state = match d.state {
            crate::downloads::DownloadState::Queued => "queued",
            crate::downloads::DownloadState::Downloading => "downloading",
            crate::downloads::DownloadState::Completed => "completed",
            crate::downloads::DownloadState::Failed => "failed",
        };
        let artist = d.track.artists.iter().map(|a| a.name.as_str()).collect::<Vec<_>>().join(", ");
        serde_json::json!({
            "id": d.track.id,
            "title": d.track.title,
            "artist": artist,
            "album": d.track.album_title.as_deref().unwrap_or(""),
            "artwork": d.track.artwork.as_deref().unwrap_or(""),
            "duration_ms": d.track.duration_ms,
            "state": state,
            "bytes": d.bytes,
            "total": d.total,
            "error": d.error.unwrap_or_default(),
            "raw": d.track,
        })
    }).collect();
    to_c_str(serde_json::Value::Array(arr).to_string())
}

#[no_mangle]
pub extern "C" fn mono_linux_download_remove(handle: *mut MonoLinuxHandle, track_id: *const c_char) {
    if handle.is_null() || track_id.is_null() { return; }
    let h = unsafe { &*handle };
    let id = unsafe { CStr::from_ptr(track_id) }.to_string_lossy().into_owned();
    h.core.downloads().remove(vec![id]);
}

#[no_mangle]
pub extern "C" fn mono_linux_download_retry(handle: *mut MonoLinuxHandle) {
    if handle.is_null() { return; }
    let h = unsafe { &*handle };
    h.core.downloads().retry_failed();
}

#[no_mangle]
pub extern "C" fn mono_linux_radio(handle: *mut MonoLinuxHandle, track_json: *const c_char) -> *mut c_char {
    if handle.is_null() || track_json.is_null() { return to_c_str("[]".into()); }
    let h = unsafe { &*handle };
    let s = unsafe { CStr::from_ptr(track_json) }.to_string_lossy();
    let track: Track = match serde_json::from_str(&s) {
        Ok(t) => t,
        Err(_) => return to_c_str("[]".into()),
    };
    let core = h.core.clone();
    let tracks = crate::rt::rt().block_on(async move {
        core.radio_batch(vec![track], vec![], 25).await
    });
    to_c_str(tracks_to_json(&tracks))
}

#[no_mangle]
pub extern "C" fn mono_linux_home_overview(handle: *mut MonoLinuxHandle) -> *mut c_char {
    if handle.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let hs = h.core.home.state();
    let mut songs = hs.songs.items;
    let mut albums = hs.albums.items;
    if songs.is_empty() || albums.is_empty() {
        let explore = hs.explore.get(&0).cloned().map(|ef| crate::recommendations::Explore {
            complete: true,
            new_albums: ef.new_albums.items,
            albums: ef.albums.items,
            tracks: ef.tracks.items,
        }).or_else(|| {
            let recs = h.core.recommendations();
            crate::rt::rt().block_on(async move { recs.explore(0).await })
        });
        if let Some(ex) = explore {
            if songs.is_empty() {
                songs = ex.tracks;
            }
            if albums.is_empty() {
                let mut combined = ex.new_albums;
                combined.extend(ex.albums);
                albums = combined;
            }
        }
    }
    to_c_str(serde_json::json!({
        "songs": tracks_to_val(&songs),
        "albums": albums_to_val(&albums),
        "artists": artists_to_val(&hs.artists.items),
    }).to_string())
}

#[no_mangle]
pub extern "C" fn mono_linux_podcasts_top(handle: *mut MonoLinuxHandle, query: *const c_char) -> *mut c_char {
    if handle.is_null() { return to_c_str("[]".into()); }
    let h = unsafe { &*handle };
    let q = if query.is_null() {
        String::new()
    } else {
        unsafe { CStr::from_ptr(query) }.to_string_lossy().into_owned()
    };
    let pod = h.core.podcasts();
    let shows: Vec<crate::podcasts::PodcastShow> = crate::rt::rt().block_on(async move {
        if q.trim().is_empty() {
            pod.top(None, None, 30).await.unwrap_or_default()
        } else {
            pod.search(q, None, 30).await.map(|s| s.shows).unwrap_or_default()
        }
    });
    let arr: Vec<serde_json::Value> = shows.into_iter().map(|s| {
        serde_json::json!({
            "id": s.id,
            "title": s.title,
            "author": s.author.unwrap_or_default(),
            "episode_count": s.episode_count,
        })
    }).collect();
    to_c_str(serde_json::Value::Array(arr).to_string())
}

#[no_mangle]
pub extern "C" fn mono_linux_podcast_show(handle: *mut MonoLinuxHandle, show_id: *const c_char) -> *mut c_char {
    if handle.is_null() || show_id.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let id = unsafe { CStr::from_ptr(show_id) }.to_string_lossy().into_owned();
    let pod = h.core.podcasts();
    let res = crate::rt::rt().block_on(async move { pod.show(id, 0, 50, false).await });
    match res {
        Ok(page) => {
            let tracks: Vec<Track> = page.episodes.into_iter().map(|e| e.track).collect();
            to_c_str(serde_json::json!({
                "title": page.show.title,
                "author": page.show.author.unwrap_or_default(),
                "tracks": tracks_to_val(&tracks),
            }).to_string())
        }
        Err(e) => to_c_str(serde_json::json!({ "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_unreleased_artists(handle: *mut MonoLinuxHandle) -> *mut c_char {
    if handle.is_null() { return to_c_str("[]".into()); }
    let h = unsafe { &*handle };
    let unr = h.core.unreleased();
    let artists = crate::rt::rt().block_on(async move { unr.artists().await.unwrap_or_default() });
    let arr: Vec<serde_json::Value> = artists.into_iter().map(|a| {
        serde_json::json!({
            "sheet_id": a.sheet_id,
            "name": a.name,
        })
    }).collect();
    to_c_str(serde_json::Value::Array(arr).to_string())
}

#[no_mangle]
pub extern "C" fn mono_linux_unreleased_artist(handle: *mut MonoLinuxHandle, sheet_id: *const c_char) -> *mut c_char {
    if handle.is_null() || sheet_id.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let id = unsafe { CStr::from_ptr(sheet_id) }.to_string_lossy().into_owned();
    let unr = h.core.unreleased();
    let res = crate::rt::rt().block_on(async move { unr.artist(id).await });
    match res {
        Ok(page) => {
            let eras: Vec<serde_json::Value> = page.eras.into_iter().map(|e| {
                serde_json::json!({
                    "name": e.name,
                    "timeline": e.timeline.unwrap_or_default(),
                    "available_count": e.available_count,
                    "track_count": e.track_count,
                })
            }).collect();
            to_c_str(serde_json::json!({
                "sheet_id": page.artist.sheet_id,
                "name": page.artist.name,
                "eras": eras,
            }).to_string())
        }
        Err(e) => to_c_str(serde_json::json!({ "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_unreleased_project(
    handle: *mut MonoLinuxHandle,
    sheet_id: *const c_char,
    era: *const c_char,
) -> *mut c_char {
    if handle.is_null() || sheet_id.is_null() || era.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let sid = unsafe { CStr::from_ptr(sheet_id) }.to_string_lossy().into_owned();
    let er = unsafe { CStr::from_ptr(era) }.to_string_lossy().into_owned();
    let unr = h.core.unreleased();
    let res = crate::rt::rt().block_on(async move { unr.project(sid, er).await });
    match res {
        Ok(proj) => to_c_str(serde_json::json!({
            "title": proj.era.name,
            "artist": proj.artist.name,
            "tracks": tracks_to_val(&proj.tracks),
        }).to_string()),
        Err(e) => to_c_str(serde_json::json!({ "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_account_status(handle: *mut MonoLinuxHandle) -> *mut c_char {
    if handle.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let ast = h.core.account().state();
    let sst = h.core.sync().status();
    let email = ast.user.as_ref().and_then(|u| u.email.clone()).unwrap_or_default();
    let username = ast.profile.as_ref().and_then(|p| p.username.clone()).unwrap_or_default();
    to_c_str(serde_json::json!({
        "signed_in": ast.signed_in,
        "email": email,
        "username": username,
        "syncing": sst.syncing,
        "last_synced": sst.last_synced,
        "sync_error": sst.error.unwrap_or_default(),
    }).to_string())
}

#[no_mangle]
pub extern "C" fn mono_linux_account_sign_in(
    handle: *mut MonoLinuxHandle,
    email: *const c_char,
    password: *const c_char,
) -> *mut c_char {
    if handle.is_null() || email.is_null() || password.is_null() {
        return to_c_str(r#"{"ok":false,"error":"Missing credentials"}"#.into());
    }
    let h = unsafe { &*handle };
    let em = unsafe { CStr::from_ptr(email) }.to_string_lossy().into_owned();
    let pw = unsafe { CStr::from_ptr(password) }.to_string_lossy().into_owned();
    let acc = h.core.account();
    let res = crate::rt::rt().block_on(async move { acc.sign_in(em, pw).await });
    match res {
        Ok(()) => {
            h.core.sync().sync_now();
            to_c_str(r#"{"ok":true}"#.into())
        }
        Err(e) => to_c_str(serde_json::json!({ "ok": false, "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_account_sign_up(
    handle: *mut MonoLinuxHandle,
    email: *const c_char,
    password: *const c_char,
) -> *mut c_char {
    if handle.is_null() || email.is_null() || password.is_null() {
        return to_c_str(r#"{"ok":false,"error":"Missing credentials"}"#.into());
    }
    let h = unsafe { &*handle };
    let em = unsafe { CStr::from_ptr(email) }.to_string_lossy().into_owned();
    let pw = unsafe { CStr::from_ptr(password) }.to_string_lossy().into_owned();
    let acc = h.core.account();
    let res = crate::rt::rt().block_on(async move { acc.sign_up(em, pw).await });
    match res {
        Ok(needs_confirm) => to_c_str(serde_json::json!({ "ok": true, "confirm": needs_confirm }).to_string()),
        Err(e) => to_c_str(serde_json::json!({ "ok": false, "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_account_sign_out(handle: *mut MonoLinuxHandle) {
    if handle.is_null() { return; }
    let h = unsafe { &*handle };
    let acc = h.core.account();
    crate::rt::rt().block_on(async move { acc.sign_out().await });
}

#[no_mangle]
pub extern "C" fn mono_linux_sync_now(handle: *mut MonoLinuxHandle) {
    if handle.is_null() { return; }
    let h = unsafe { &*handle };
    h.core.sync().sync_now();
}

#[no_mangle]
pub extern "C" fn mono_linux_scrobble_state(handle: *mut MonoLinuxHandle) -> *mut c_char {
    if handle.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let st = h.scrobbler.state();
    let accounts: Vec<serde_json::Value> = st.accounts.into_iter().map(|a| {
        let svc = match a.service {
            crate::scrobble::ScrobbleService::LastFm => "lastfm",
            crate::scrobble::ScrobbleService::LibreFm => "librefm",
            crate::scrobble::ScrobbleService::Sonosphere => "sonosphere",
            crate::scrobble::ScrobbleService::ListenBrainz => "listenbrainz",
            crate::scrobble::ScrobbleService::Maloja => "maloja",
        };
        serde_json::json!({
            "service": svc,
            "connected": a.connected,
            "username": a.username.unwrap_or_default(),
            "enabled": a.enabled,
        })
    }).collect();
    to_c_str(serde_json::json!({
        "queued": st.queued,
        "listenbrainz_url": st.listenbrainz_url,
        "accounts": accounts,
    }).to_string())
}

#[no_mangle]
pub extern "C" fn mono_linux_scrobble_login_lastfm(
    handle: *mut MonoLinuxHandle,
    username: *const c_char,
    password: *const c_char,
) -> *mut c_char {
    if handle.is_null() || username.is_null() || password.is_null() {
        return to_c_str(r#"{"ok":false,"error":"Missing credentials"}"#.into());
    }
    let h = unsafe { &*handle };
    let u = unsafe { CStr::from_ptr(username) }.to_string_lossy().into_owned();
    let p = unsafe { CStr::from_ptr(password) }.to_string_lossy().into_owned();
    let sc = h.scrobbler.clone();
    let res = crate::rt::rt().block_on(async move { sc.login_lastfm(u, p).await });
    match res {
        Ok(name) => to_c_str(serde_json::json!({ "ok": true, "username": name }).to_string()),
        Err(e) => to_c_str(serde_json::json!({ "ok": false, "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_scrobble_set_listenbrainz(
    handle: *mut MonoLinuxHandle,
    token: *const c_char,
    url: *const c_char,
) -> *mut c_char {
    if handle.is_null() || token.is_null() {
        return to_c_str(r#"{"ok":false,"error":"Missing token"}"#.into());
    }
    let h = unsafe { &*handle };
    let tok = unsafe { CStr::from_ptr(token) }.to_string_lossy().into_owned();
    let u = if url.is_null() {
        String::new()
    } else {
        unsafe { CStr::from_ptr(url) }.to_string_lossy().into_owned()
    };
    let sc = h.scrobbler.clone();
    let res = crate::rt::rt().block_on(async move { sc.set_listenbrainz(tok, u).await });
    match res {
        Ok(name) => to_c_str(serde_json::json!({ "ok": true, "username": name.unwrap_or_default() }).to_string()),
        Err(e) => to_c_str(serde_json::json!({ "ok": false, "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_scrobble_disconnect(handle: *mut MonoLinuxHandle, service: *const c_char) {
    if handle.is_null() || service.is_null() { return; }
    let h = unsafe { &*handle };
    let s = unsafe { CStr::from_ptr(service) }.to_string_lossy();
    let svc = match s.as_ref() {
        "lastfm" => crate::scrobble::ScrobbleService::LastFm,
        "listenbrainz" => crate::scrobble::ScrobbleService::ListenBrainz,
        _ => return,
    };
    h.scrobbler.clone().disconnect(svc);
}

#[no_mangle]
pub extern "C" fn mono_linux_scrobble_playback(
    handle: *mut MonoLinuxHandle,
    track_json: *const c_char,
    playing: c_int,
) {
    if handle.is_null() { return; }
    let h = unsafe { &*handle };
    let track = if track_json.is_null() {
        None
    } else {
        let s = unsafe { CStr::from_ptr(track_json) }.to_string_lossy();
        serde_json::from_str::<Track>(&s).ok()
    };
    h.scrobbler.clone().playback(track, "linux-main".into(), playing != 0);
}

fn dsp_state_json(dsp: &crate::dsp::Dsp) -> String {
    let st = dsp.settings();
    let presets: Vec<serde_json::Value> = dsp.presets().into_iter().map(|p| {
        serde_json::json!({ "id": p.id, "name": p.name })
    }).collect();
    let bands: Vec<serde_json::Value> = st.bands.into_iter().map(|b| {
        serde_json::json!({ "freq": b.freq, "gain": b.gain })
    }).collect();
    serde_json::json!({
        "eq_enabled": st.eq_enabled,
        "preset": st.preset.unwrap_or_default(),
        "bands": bands,
        "presets": presets,
    }).to_string()
}

#[no_mangle]
pub extern "C" fn mono_linux_dsp_state(handle: *mut MonoLinuxHandle) -> *mut c_char {
    if handle.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    to_c_str(dsp_state_json(&h.dsp))
}

#[no_mangle]
pub extern "C" fn mono_linux_dsp_apply_preset(handle: *mut MonoLinuxHandle, preset_id: *const c_char) -> *mut c_char {
    if handle.is_null() || preset_id.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let id = unsafe { CStr::from_ptr(preset_id) }.to_string_lossy().into_owned();
    h.dsp.apply_preset(id);
    to_c_str(dsp_state_json(&h.dsp))
}

#[no_mangle]
pub extern "C" fn mono_linux_dsp_toggle(handle: *mut MonoLinuxHandle, enabled: c_int) -> *mut c_char {
    if handle.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let mut st = h.dsp.settings();
    st.eq_enabled = enabled != 0;
    h.dsp.update(st);
    to_c_str(dsp_state_json(&h.dsp))
}

#[no_mangle]
pub extern "C" fn mono_linux_dsp_set_band(handle: *mut MonoLinuxHandle, idx: c_int, gain: f64) -> *mut c_char {
    if handle.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    let mut st = h.dsp.settings();
    if idx >= 0 && (idx as usize) < st.bands.len() {
        st.bands[idx as usize].gain = gain;
        st.eq_enabled = true;
        st.preset = None;
        h.dsp.update(st);
    }
    to_c_str(dsp_state_json(&h.dsp))
}

#[no_mangle]
pub extern "C" fn mono_linux_dsp_reset(handle: *mut MonoLinuxHandle) -> *mut c_char {
    if handle.is_null() { return to_c_str("{}".into()); }
    let h = unsafe { &*handle };
    h.dsp.reset();
    to_c_str(dsp_state_json(&h.dsp))
}

#[no_mangle]
pub extern "C" fn mono_linux_playlist_export(
    handle: *mut MonoLinuxHandle,
    playlist_id: *const c_char,
    out_path: *const c_char,
) -> *mut c_char {
    if handle.is_null() || playlist_id.is_null() || out_path.is_null() {
        return to_c_str(r#"{"ok":false,"error":"Missing arguments"}"#.into());
    }
    let h = unsafe { &*handle };
    let pid = unsafe { CStr::from_ptr(playlist_id) }.to_string_lossy().into_owned();
    let path = unsafe { CStr::from_ptr(out_path) }.to_string_lossy().into_owned();
    let Some(pl) = h.core.playlists().state().by_id(&pid).cloned() else {
        return to_c_str(r#"{"ok":false,"error":"Playlist not found"}"#.into());
    };
    let core = h.core.clone();
    let is_csv = path.to_ascii_lowercase().ends_with(".csv");
    let res = crate::rt::rt().block_on(async move {
        if is_csv {
            core.export_playlist_csv(pl).await
        } else {
            core.export_playlist_json(pl).await
        }
    });
    match res {
        Ok(data) => match std::fs::write(&path, data) {
            Ok(()) => to_c_str(serde_json::json!({ "ok": true, "path": path }).to_string()),
            Err(e) => to_c_str(serde_json::json!({ "ok": false, "error": e.to_string() }).to_string()),
        },
        Err(e) => to_c_str(serde_json::json!({ "ok": false, "error": e.to_string() }).to_string()),
    }
}

#[no_mangle]
pub extern "C" fn mono_linux_playlist_import(
    handle: *mut MonoLinuxHandle,
    file_path: *const c_char,
) -> *mut c_char {
    if handle.is_null() || file_path.is_null() {
        return to_c_str(r#"{"ok":false,"error":"Missing file path"}"#.into());
    }
    let h = unsafe { &*handle };
    let path = unsafe { CStr::from_ptr(file_path) }.to_string_lossy().into_owned();
    let Some(fmt) = crate::playlist_io::detect_import_format(path.clone()) else {
        return to_c_str(r#"{"ok":false,"error":"Unsupported playlist format"}"#.into());
    };
    let text = match std::fs::read_to_string(&path) {
        Ok(t) => t,
        Err(e) => return to_c_str(serde_json::json!({ "ok": false, "error": e.to_string() }).to_string()),
    };
    let parsed = match crate::playlist_io::parse_playlist(fmt, text) {
        Ok(p) => p,
        Err(e) => return to_c_str(serde_json::json!({ "ok": false, "error": e.to_string() }).to_string()),
    };
    let fallback_name = if parsed.name.trim().is_empty() {
        std::path::Path::new(&path)
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("Imported Playlist")
            .to_string()
    } else {
        parsed.name.clone()
    };
    let core = h.core.clone();
    let res = crate::rt::rt().block_on(async move {
        core.import_playlist(parsed, false, None).await
    });
    match res {
        Ok(ir) => {
            let mut total = 0usize;
            if !ir.playlists.is_empty() {
                for p in &ir.playlists {
                    total += p.tracks.len();
                    h.core.playlists().create(p.name.clone(), p.tracks.clone(), String::new(), None, false);
                }
            } else {
                total = ir.tracks.len();
                h.core.playlists().create(fallback_name.clone(), ir.tracks, String::new(), None, false);
            }
            to_c_str(serde_json::json!({
                "ok": true,
                "name": fallback_name,
                "count": total,
                "missing": ir.missing.len(),
            }).to_string())
        }
        Err(e) => to_c_str(serde_json::json!({ "ok": false, "error": e.to_string() }).to_string()),
    }
}
