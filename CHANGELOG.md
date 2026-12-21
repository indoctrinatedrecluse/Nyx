# Changelog

All notable changes to Nyx are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.0.1] - 2026-12-21

### Added
- **System tray "Switch Theme ▸" submenu:** Lists all valid installed theme packs with a checkmark on the active theme and switches live on click.
- **New `window` catalogue commands:** `window.openPicker` and `window.switchToWidget` (synced with `docs/theme-api.json`).
- **Theme-specific Picker & Widget buttons in all 5 bundled themes:** `SKINS`/`MINI` (`retro-deck`), `THEMES`/`PiP` (`holo-bloom`), `PACKS`/`MINI` (`ecosystem`), `HULL`/`POD` (`starship`), and `THEMES`/`WIDGET` (`samurai`).

## [1.0.0] - 2026-12-21

### Added
- **Out-of-process audio core (`nyx-core`):** Qt-free C++20 media core serving contract 0.4 over `\\.\pipe\nyx-core` (WAV, FLAC, MP3, Ogg Vorbis, Ogg Opus, MP4/AAC via miniaudio, stb_vorbis, libopus, Windows Media Foundation), TagLib 2.3.2 metadata, ReplayGain, gapless preload, 10-band EQ with presets/preamp/balance, 16-band FFT spectrum, beat detection, 48-point waveform, repeat/shuffle/sleep timer, playlists, output device selection, and JSON persistence.
- **Embedded album art extraction (`track.art`):** TagLib `PICTURE` extraction cached under `%APPDATA%/Nyx/art` and exposed on `state.track.art` and `PlayerClient.trackArt`.
- **Qt Quick theme host (`nyx-host`):** Theme API 1.1 validator/compiler with `file:line` diagnostics, hot reload, single-instance file hand-off, Windows SMTC media keys, taskbar thumbnail buttons, and native Win32 `WM_NCHITTEST` shaped-window hit-testing.
- **Real 3D/GLB support (`model3d`):** Qt Quick 3D `RuntimeLoader` primitive with `ProceduralSkyTextureData` IBL lighting, filmic tone mapping, auto-fit bounds, drag-to-orbit, and audio/beat-reactive properties.
- **Curated effect primitive (`shader`):** Animated `scanlines`, `hologram`, `plasma`, and `pulse` overlays with bindable colors, intensity, and speed.
- **Five bundled shaped themes:**
  - `nyx.retro-deck` (Boombox 88) with dual 3D brass cassette reels
  - `nyx.holo-bloom` (Holo Bloom) with 3D crystal lotus
  - `nyx.ecosystem` (Theme Ecosystem) with 3D aether relic
  - `nyx.starship` (Starfarer) with 3D rocket hull
  - `nyx.samurai` (Samurai // Chrome Axe) — Cyberpunk 2077 / Samurai-inspired electric-guitar silhouette with 3D chrome axe GLB and hologram shader overlay
- **Single-file `.nyx` ZIP archive loader:** Central-directory validator enforcing archive/entry size caps, entry-count limits, zip-bomb ratio checks, and path-traversal/symlink/encryption rejection.
- **Theme Pack Picker (`--picker` / `Ctrl+T`):** Visual card browser with thumbnails, reload, refresh, and drag-and-drop for `.nyx` packs or audio files.
- **Media Drawer (`--drawer` / `Ctrl+L`):** Interactive companion drawer for playlists, live audio output switching, library search/enqueue, and album art.
- **Floating PiP Mini Widget (`--widget` / `Ctrl+W`):** Small always-on-top, draggable, translucent dark-glass widget with album art, reactive 8-bar spectrum, seekable progress bar, volume slider, transport/mode controls, opacity cycle, and one-click expand back to the last loaded full foreground theme.
- **System tray icon:** Quick switching between foreground theme and floating mini-widget, Theme Picker, Media Drawer, Play/Pause, and Quit (double-click toggles foreground ↔ widget).
- **Direct drag-and-drop onto player windows:** Drop `.nyx` theme packs, theme folders, or supported audio files directly onto any themed window or `FallbackSurface`.
- **Windows Release packaging & installer:** `tools/package.ps1` (`windeployqt`), Inno Setup script (`installer/Nyx.iss`) with custom install folder, Desktop & Start Menu shortcuts, optional launch after install, `.nyx` association, and Explorer right-click **"Play with Nyx"** context menu for supported audio formats; automated `.github/workflows/release.yml` triggered on `v*` tags producing portable `.zip` and setup `.exe` assets.
- **Refactored modules & tests:** Extracted `src/core/dsp.h/.cpp` and `src/host/themebuild_util.h/.cpp`; added `tests/test_archive.py` and `tests/test_restart.py` alongside `test_contract.py`, `test_formats.py`, `test_host_cli.py`, and `test_pack_validation.py`.
