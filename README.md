# Monochrome Mobile

This repository contains the native mobile apps for Monochrome for Android, iOS, and **Alpine Linux (`aarch64`, `musl`, Wayland)**.

## Install

### Android

[<img src="https://github.com/ImranR98/Obtainium/blob/main/assets/graphics/badge_obtainium.png?raw=true" alt="Get it on Obtainium" height="54">](https://apps.obtainium.imranr.dev/redirect?r=obtainium://add/https://github.com/monochrome-music/mobile)

Or download the latest APK from [Releases](https://github.com/monochrome-music/mobile/releases/latest).

### iOS

[<img src="https://img.shields.io/badge/Add_to-AltStore-018084?style=for-the-badge" alt="Add to AltStore" height="40">](https://intradeus.github.io/http-protocol-redirector?r=altstore://source?url=https://github.com/monochrome-music/mobile/releases/latest/download/source.json) [<img src="https://img.shields.io/badge/Add_to-SideStore-7D4BC8?style=for-the-badge" alt="Add to SideStore" height="40">](https://intradeus.github.io/http-protocol-redirector?r=sidestore://source?url=https://github.com/monochrome-music/mobile/releases/latest/download/source.json)

Or add this source manually in AltStore, SideStore or Feather to install and get updates:

```
https://github.com/monochrome-music/mobile/releases/latest/download/source.json
```

Or download the unsigned IPA from [Releases](https://github.com/monochrome-music/mobile/releases/latest) and sideload it manually.

### Alpine Linux (Mobile / Wayland)

Native GTK3 + GStreamer frontend ([linux/monochrome.c](linux/monochrome.c)) linked against `mono_core` ([core/src/linux_ffi.rs](core/src/linux_ffi.rs)), built for `aarch64` `musl` (Sxmo / Sway Wayland):

- **Core Listening:** Full-screen Now Playing, Queue management, Shuffle/Repeat (`Off` / `All` / `One`), Synced & plain Lyrics (tap-to-seek), Audio Quality selector (`Data saver` / `High` / `Lossless`), and visible WebKitGTK Playback Verification (`https://monochrome.st/challenge`).
- **Library & Browsing:** Search (Tracks, Albums, Artists), Album & Artist detail views, Library (Liked, Saved Albums, Followed Artists, History), and Playlists (create/delete, add/remove tracks, CSV/M3U/XSPF/JSPF/XML import & JSON/CSV export).
- **Offline & Discovery:** Offline Downloads (local `file://` playback), Radio Mixes, Discover (Songs, Albums, Artists, Podcasts, Unreleased).
- **Account & Extras:** Monochrome Cloud Account & Sync, Last.fm / ListenBrainz Scrobbling, 10-band GStreamer Equalizer (`equalizer-10bands`), and MPRIS2 D-Bus media controls (`org.mpris.MediaPlayer2.monochrome`).

Runtime packages on Alpine: `gtk+3.0`, `gstreamer`, `gst-plugins-good`, `webkit2gtk-4.1`, `font-noto-cjk` (for Korean/CJK text).

## Build

| Part | Command |
| --- | --- |
| Core tests | `cd core && cargo test` |
| Android | `cd android && ./gradlew assembleRelease` |
| iOS core | `core/build-ios.sh` |
| iOS app | `cd ios && xcodegen generate`, then build the `Monochrome` scheme |
| Linux core | `cd core && cargo build --release --target aarch64-unknown-linux-musl` |
| Linux UI | `gcc -O2 -o monochrome linux/monochrome.c core/target/aarch64-unknown-linux-musl/release/libmono_core.a $(pkg-config --cflags --libs gtk+-3.0 gstreamer-1.0 gdk-pixbuf-2.0 webkit2gtk-4.1) -lpthread -ldl -lm` |

Pushing a `v*` tag builds both apps and publishes to GitHub Releases.
