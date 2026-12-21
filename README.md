# Nyx

![CI](https://github.com/indoctrinatedrecluse/Nyx/actions/workflows/ci.yml/badge.svg)
![Qt 6.12 LTS](https://img.shields.io/badge/Qt-6.12%20LTS-41CD52?logo=qt&logoColor=white)
![Qt Quick 3D](https://img.shields.io/badge/Qt%20Quick-3D-41CD52?logo=qt&logoColor=white)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)
![CMake](https://img.shields.io/badge/CMake-3.25%2B-064F8C?logo=cmake&logoColor=white)
![Windows 11](https://img.shields.io/badge/platform-Windows%2011%20first-0078D4)
![WASAPI](https://img.shields.io/badge/audio-WASAPI-6f42c1)
![Contract](https://img.shields.io/badge/contract-0.4-blue)
![Theme API](https://img.shields.io/badge/theme%20API-1.1-blueviolet)

**A Windows-first, theme-driven music player.** Nyx re-envisions the Winamp skin culture as a Rainmeter-style architecture: a stable media core owns audio, library and state, while the entire interface — window silhouette, layout, controls, playlists, visualisers, 3D scenes, animation and interaction — is supplied by installable theme packs.

> **Status: POC — feature-rich local player with a theme manager.** `nyx-core` plays WAV, FLAC, MP3, Ogg Vorbis, Ogg Opus and MP4/AAC files (formats detected by content, not extension) through miniaudio, stb_vorbis, libopus and the Windows Media Foundation AAC/MP4 decoder, reads tags with TagLib and serves state, analysis and commands on `\\.\pipe\nyx-core` (contract 0.4). The listening experience covers a ten-band equalizer with presets, preamp and balance, ReplayGain, gapless preload of the next track, live FFT analysis (16-band spectrum, output level, beat detection and 48-point waveform), repeat off/all/one, shuffle, a 15/30/45/60-minute sleep timer, queue row removal/enqueue/reorder, library search and selection, playlists, and audio output device selection. `nyx-host` connects to it, validates theme packs (theme API 1.1), compiles them to QML and renders them, with hot reload of the active pack; its built-in fallback surface wires the same feature set. Four bundled packs take the mockups at face value as shaped windows — boombox, crystal bloom, aether relic and a sideways rocket — each upgraded with feature controls styled to its own visual language. Core and host state persist in `%APPDATA%/Nyx` (`core.json`, `host.json`); the host registers with Windows SMTC for media keys and taskbar thumbnail buttons, is single-instance and opens files passed on the command line. Shaped windows use native Win32 `WM_NCHITTEST` hit-testing (the window stays paintable around the silhouette, and mouse input outside it passes through), plus window opacity, resize and always-on-top controls. The host CLI exports the theme catalogue (`--catalogue`, committed as `docs/theme-api.json`), the repository ships a Python pipe harness and test suite under `tests/`, and GitHub Actions runs the build and tests on every push. Both executables and the host window carry the Nyx icon (`assets/icon/`).

---

## What it is

A music player where the theme is not a skin. A theme pack replaces the whole interface, down to the shape of the window, and can be written in a text editor, installed by copying a file, and reloaded without rebuilding or restarting the player.

Four properties carry the design:

- **Complete presentation ownership.** Window geometry, silhouette, layout, controls, animation, shaders, 3D content and optional sound effects all come from the pack. The core does not know what a play button looks like, or whether the window is rectangular.
- **Bindings, not scripts.** The core publishes named, observable functional components — `transport`, `queue`, `volume`, `equalizer`, `seek`, `library`, `playlists`, `audio`, `analysis`, `source`, `window`. A theme element declares which component field it reflects and which command it issues. Data and presentation are joined by a declaration, so a theme stays an inspectable document rather than a program.
- **Partial packs work.** A small set of functional slots must be reachable (transport, volume, seek, queue, library, window control). A pack that fills only some of them installs and runs, with the rest drawn by the built-in fallback. That is what makes a single-purpose pack — a visualiser, a cassette deck, a now-playing strip — viable for a first-time author.
- **The interface is replaceable by design.** The core and the theme host are separate OS processes. Theme crashes, buggy shaders and hot-swaps cannot stop playback or reset the queue; the host owns the Windows SMTC integration and re-registers automatically when it restarts. It also makes the UI stack choice reversible behind a stable contract.

## The stack

**Qt 6.12 LTS + Qt Quick + Qt Quick 3D**, C++20, MSVC, CMake presets with Ninja. The Qt line is pinned to the LTS: 6.12.1, MSVC 2022 x64 kit, installed at `C:\Qt\6.12.1\msvc2022_64`.

| Layer | Choice | Why |
| --- | --- | --- |
| UI and theming | Qt Quick (QML), loaded from disk at runtime | A runtime-loaded, declarative, textual UI language is exactly the shape the binding model needs. Themes are validated before anything renders. Pinned to Qt 6.12.1 LTS (MSVC 2022 x64). |
| 3D and shaders | Qt Quick 3D (`RuntimeLoader` for glTF/GLB), `ShaderEffect`/`CustomShader` via Qt Shader Tools | Models arrive as files, not build artefacts; RHI resolves to Direct3D 11 on Windows. |
| Native windowing | Win32 on the `QWindow::winId()` HWND: `QAbstractNativeEventFilter`, `WM_NCHITTEST`, `WM_DPICHANGED`, DWM corner and blur APIs | Per-pixel translucent silhouettes with real hit testing need the message loop, not an engine's window abstraction. |
| Player core | C++20, Qt-free, separate process | Owns WASAPI output, library, queue, playlists, audio device switching and persisted state. No UI toolkit header allowed. |
| Audio and metadata | miniaudio 0.11.26 (vendored single header: WASAPI output plus MP3/FLAC/WAV decoding), stb_vorbis (Ogg Vorbis, fetched and checksum-pinned), libopus 1.5.2 (Ogg Opus, fetched statically), Windows Media Foundation (MP4/AAC), TagLib 2.3.2 (fetched at configure time) | Hand-rolling the audio device and decoders is the one thing not worth doing; the core's own container parsing and decoder seam keep Vorbis/Opus/AAC output on one 48 kHz stereo float timeline. TagLib covers ID3/FLAC/Vorbis/Opus/MP4/RIFF tags and ReplayGain. |
| Theme scripting | Sandboxed Lua, optional (planned, not wired) | Interactions only. Standard-tier themes are declarative and require no code; raw QML is reserved for an explicitly trusted tier. |
| Distribution | `windeployqt` dynamic build | Relocatable DLLs, which is also the form LGPL compliance prefers. |

Rejected alternatives, for the record: **Godot 4** (strong renderer, but runtime loading does not cover scenes, so themes become engine-versioned binary packs that need the editor to author — the opposite of an inspectable text pack) and a **custom Rust/C++ Direct3D/DirectComposition host** (best possible control, but the UI toolkit, authoring toolchain and security boundary become the project before the music player exists).

## First milestone and non-goals

- **In scope:** local files the user already owns — playback, queue, playlists, library, analysis, built-in fallback presentation, hot-swap, shaped windows.
- **Not in scope:** cross-platform parity, a visual theme editor, a plugin marketplace with native code, and account or streaming sources of any kind.
- **Deferred by design:** a YouTube Music source that resolves streams outside the player and decodes them in the core, so themes keep real PCM analysis. Spotify is excluded. None of this is scheduled and none of it blocks the local-file core.

## Mockups

Exploratory concept images, not specifications — they exist to show the range of expression the binding model is meant to carry.

<table>
  <tr>
    <td><img src="docs/mockups/13-1-retro-futurist-deck.png" alt="Retro-futurist hardware deck concept" width="330"></td>
    <td><img src="docs/mockups/13-2-holographic-cyber-organic.png" alt="Holographic, cyber-organic interface concept" width="330"></td>
    <td><img src="docs/mockups/13-3-theme-ecosystem.png" alt="Theme ecosystem and irregular player silhouette concept" width="330"></td>
  </tr>
  <tr>
    <td><b>Retro-futurist hardware deck.</b> A physical-object metaphor: cassette transport, analogue VU meters, tactile dials bound to volume and seek, the counter bound to position.</td>
    <td><b>Holographic / cyber-organic.</b> A translucent floating composition with organic 3D ornament, holographic panels and spectrum displays. The direction most exposed to analysis-capability limits.</td>
    <td><b>Theme ecosystem.</b> A deliberately irregular silhouette beside a visual of installable packs and the split between interface, theme runtime and media services.</td>
  </tr>
</table>

## Repository layout

```
CMakeLists.txt            top-level build; core always, host when Qt 6 is found; fetches TagLib and opus
CMakePresets.json         windows-debug / windows-release (Ninja, MSVC x64)
.github/workflows/ci.yml  GitHub Actions: Windows build + tests
docs/theme-api.json       committed export of `nyx-host --catalogue` (theme API 1.1)
docs/mockups/             the three concept images above
assets/icon/              Nyx app icon (nyx.png master, multi-size nyx.ico, nyx.rc.in resource)
third_party/miniaudio/    vendored miniaudio 0.11.26 (single header, public domain / MIT-0)
themes/                   bundled theme packs (retro-deck, holo-bloom, ecosystem, starship)
tests/                    Python 3 pipe harness, fixtures and committed test suite
  nyx_harness.py          pipe client, core process wrapper, host CLI helpers
  test_contract.py        core protocol, transport, queue, equalizer, analysis checks
  test_formats.py         format decoding, library, persistence and hardening checks
  test_host_cli.py        CLI modes, catalogue drift vs docs/theme-api.json, --validate
  test_pack_validation.py generated valid/invalid packs and located diagnostics
tools/install_qt.py       CI helper: fetches the official Qt 6.12.1 kit archives (py7zr)
src/
  api/nyx_api.h           shared contract 0.4: NDJSON messages, commands, state names
  api/nyx_theme.h         theme contract api 1.1: pack layout, document schema, primitives, arg ranges
  core/                   nyx-core — out-of-process player core (Qt-free)
    main.cpp              CLI, main loop, command handling, JSON events, settings save
    player.h/.cpp         audio device + output selection, DSP (10-band EQ, preamp, balance,
                          ReplayGain, soft clamp), analysis FFT, library scan, queue, playlists,
                          gapless preload, repeat/shuffle/sleep
    decoder.h/.cpp        decoder seam: format sniffing + WAV/FLAC/MP3 (miniaudio),
                          Ogg Vorbis (stb_vorbis) with 48 kHz resampling, MP4/AAC dispatch
    mf_decoder.cpp        MP4/AAC decoder via Windows Media Foundation
    ogg_opus.h/.cpp       Ogg container parser + Opus decoder (libopus), seeking/gain
    vorbis_bridge.c       C bridge to stb_vorbis
    channel.h/.cpp        Windows named-pipe server (newline-delimited JSON)
    store.h/.cpp          core.json persistence (%APPDATA%/Nyx, NYX_SETTINGS_DIR override)
    json.h/.cpp           small JSON reader/writer for settings and hashing
  host/                   nyx-host — Qt Quick theme host (QML module Nyx.Host)
    main.cpp              CLI (--theme, --themes-dir, --validate, --list-themes, --catalogue,
                          --screenshot, --no-watch, --no-shell, --no-single-instance), GUI startup
    playerclient.h/.cpp   QLocalSocket client mirroring the core's state for QML
    hostsettings.h/.cpp   host.json persistence: last theme, window position, opacity
    shellintegration.h/.cpp  SMTC registration/media keys, taskbar thumbnail buttons,
                          single-instance server/hand-off
    windowshape.h/.cpp    native Win32 WM_NCHITTEST hit-testing for shaped windows
    thememanager.h/.cpp   pack discovery, validation, compilation, window swap, hot reload
    themebuilder.h/.cpp   theme documents -> diagnostics, load report and generated QML
    themecatalog.h/.cpp   the component/field/command catalogue themes bind against
    themebridge.h/.cpp    runtime bridge behind the generated QML (models, commands, availability)
    qml/Nyx*.qml          standard-tier primitives (rect, group, text, image, ring,
                          dial, slider, spectrum, list, polygon, glow, particles,
                          aurora, wave, part)
    qml/FallbackSurface.qml, FallbackSlot.qml  built-in surface and slot dock
```

`theme_driven_music_player_project_brief.docx` sits alongside the source tree but is ignored by Git: it is the working architecture document, kept local.

## Building

Requirements: Windows 11, Visual Studio with the MSVC x64 toolchain and bundled CMake/Ninja, and Qt 6.12 LTS with the MSVC kit (installed: `C:\Qt\6.12.1\msvc2022_64`, with Qt Quick, Qt Quick 3D, Qt Shader Tools and Quick Timeline). The user environment variable `QTDIR` points at the kit and the presets feed it to `CMAKE_PREFIX_PATH`. The first configure clones TagLib v2.3.2 and opus v1.5.2 and downloads the pinned stb_vorbis single file into the build tree (network needed once); miniaudio is vendored in `third_party/`.

From an **x64 Native Tools Command Prompt for VS**:

```bat
cmake --preset windows-debug
cmake --build --preset windows-debug
```

- `build/debug/src/core/nyx-core.exe` — Qt-free core; builds even with no Qt installed (configuration prints a notice and skips `nyx-host` when Qt 6.12 is absent).
- `build/debug/nyx-host.exe` — Qt Quick host; needs Qt's `bin` directory on `PATH` to find the DLLs, e.g. `set PATH=%QTDIR%\bin;%PATH%` before launching from a build prompt.

### Tests

The test suite is plain Python 3 with no third-party packages; it drives the built executables over the real named pipe and host CLI:

```bat
python tests\test_contract.py
python tests\test_formats.py
python tests\test_host_cli.py
python tests\test_pack_validation.py
```

By default the scripts use `build/debug/src/core/nyx-core.exe` and `build/debug/nyx-host.exe`; override with `NYX_CORE` and `NYX_HOST`, e.g. to test a preset or CI build. Core tests run in a temporary settings directory (`NYX_SETTINGS_DIR`) and default to the miniaudio null audio backend (`NYX_AUDIO_NULL=1`), so they work on machines and CI runners with no audio endpoint. `tests/fixtures/` holds small generated audio files (valid formats, bad/truncated files, a three-track music folder). GitHub Actions (`.github/workflows/ci.yml`) builds both executables on `windows-latest` and runs all four suites on push to `master` and on pull requests. The runner installs Qt 6.12.1 with `tools/install_qt.py`, which downloads the official archives directly (aqtinstall cannot handle Qt 6.11+'s per-architecture repository layout) and caches the extracted kit between runs.

## Running the POC

```bat
set PATH=%QTDIR%\bin;%PATH%
build\debug\src\core\nyx-core.exe --music D:\path\to\music
build\debug\nyx-host.exe
```

`nyx-core` indexes `.wav`, `.flac`, `.mp3`, `.ogg`/`.oga` (Ogg Vorbis), `.opus` (Ogg Opus) and `.m4a`/`.mp4`/`.aac`/`.m4b` (MP4/AAC via Windows Media Foundation) files under `--music` (default `%USERPROFILE%\Music`, or the saved library folder), sniffing each file's magic bytes before accepting it, opens the audio device and serves `\\.\pipe\nyx-core`. TagLib fills title, artist, album and duration for each format and ReplayGain tags are read for gain matching. `nyx-host` connects and retries every second until the core is up, so either process can be started or restarted independently. The host only displays what the core reports; every control is a command on the pipe (see `src/api/nyx_api.h` for the contract). Set `NYX_AUDIO_NULL=1` to run the core on miniaudio's null backend (real-time clock, no audio hardware) for headless testing or CI.

What the core offers on contract 0.4 beyond transport, seek and volume:

- **Formats and hardening** — WAV/MP3/FLAC via miniaudio, Ogg Vorbis via stb_vorbis, Ogg Opus via libopus, MP4/M4A/AAC via Windows Media Foundation; unknown, empty, foreign-codec or truncated files are skipped or fail to open without taking the core down, corrupt Opus packets are skipped, and every decode path normalises to 48 kHz stereo float.
- **Equalizer** — ten bands (31 Hz to 16 kHz, ±12 dB) with biquad filters, ten stepped presets (`Flat`, `Rock`, … `Loudness`, plus `Custom` when a band is edited), preamp ±12 dB, left/right balance and reset; the equalizer is toggled on and off live while audio plays.
- **Analysis stream** — `analysis` events at about 25 Hz carry a 16-band log-spaced spectrum (30 Hz to 16 kHz), overall level, a beat flag and a 48-point waveform computed from the post-DSP output and decayed smoothly when idle.
- **Queue and listening modes** — repeat off/all/one, shuffle order, sleep timer presets (off, 15, 30, 45, 60 minutes with remaining time; expiry pauses playback) and `queue.remove` that shifts the selection, advances to the successor when the current track is removed, or stops when the queue empties; `queue.enqueue` appends a library track by id, `queue.reorder` moves rows, and `queue.playFile`/`queue.enqueuePath` open files passed from the shell or a second launch.
- **ReplayGain and gapless** — `transport.toggleReplayGain` (on by default) scales the master gain by the track's `REPLAYGAIN_TRACK_GAIN` or `REPLAYGAIN_ALBUM_GAIN` tag; the successor decoder is preloaded while the current track plays and chains in when the stream runs dry, so consecutive tracks play without a gap.
- **Library, playlists and audio output** — the library is indexed recursively with tags, and `outputs`/`playlists` events push the available output devices and saved playlists whenever they change. Commands add `queue.enqueue`/`queue.reorder`, `playlist.create`/`add`/`remove`/`reorder`/`activate`/`play`/`delete`, and `audio.select` to switch the output device live.
- **Persistence** — the core writes `%APPDATA%/Nyx/core.json` (override the directory with `NYX_SETTINGS_DIR`): volume, mute, repeat, shuffle, ReplayGain, output device, library folder, equalizer setup, playlists, queue, queue position and playback state. On restart the queue and selection are restored in the stopped state; nothing auto-plays. The host stores its own choices in `host.json` beside it: last theme, window position and opacity. Missing or malformed files fall back to defaults.
- **Error notices** — rejected commands and unplayable files come back as `notice` events with `level: "error"` and a human-readable message instead of silence.

With no `--theme`, the host loads the last used pack from `host.json`, else the first valid pack in `<exe>/themes` or `%APPDATA%/Nyx/themes`, and falls back to the built-in surface when none is usable.

The host also plugs into Windows: it registers with the System Media Transport Controls for media keys and the now-playing card and adds previous/play-pause/next buttons to the taskbar thumbnail (`--no-shell` disables both). A second launch hands its file arguments to the running host and exits (`--no-single-instance` disables this); the first positional file replaces the queue and plays, the rest are appended. Window opacity, resize and always-on-top are commands in the `window` component, and shaped windows get click-through hit-testing outside their silhouette through a native Win32 `WM_NCHITTEST` filter rather than a Qt window mask.

## Themes

`nyx-host` accepts a pack id or a directory. From the repo root:

```bat
build\debug\nyx-host.exe --list-themes --themes-dir themes
build\debug\nyx-host.exe --catalogue > docs\theme-api.json
build\debug\nyx-host.exe --validate themes\retro-deck
build\debug\nyx-host.exe --validate nyx.retro-deck --themes-dir themes
build\debug\nyx-host.exe --theme themes\retro-deck
build\debug\nyx-host.exe --screenshot shot.png --screenshot-delay 2000 --theme themes\holo-bloom
```

Bundled packs — each one a shaped window that takes its motif at face value:

<table>
  <tr>
    <td><img src="themes/retro-deck/assets/preview.png" alt="Retro-Futurist Deck theme" width="195"></td>
    <td><img src="themes/holo-bloom/assets/preview.png" alt="Holo Bloom theme" width="195"></td>
    <td><img src="themes/ecosystem/assets/preview.png" alt="Theme Ecosystem theme" width="195"></td>
    <td><img src="themes/starship/assets/preview.png" alt="Starfarer theme" width="195"></td>
    <td><img src="themes/samurai/assets/preview.png" alt="Samurai Chrome Axe theme" width="195"></td>
  </tr>
  <tr>
    <td><b>Retro-Futurist Deck</b> (<code>nyx.retro-deck</code>) — the app itself is a boombox: antenna, carry handle, knobs, grips and feet carved by the window mask, with backlit VU meters, a dual-reel cassette, spinning woofers, rising embers, transport keys and an amber master dial. The right bay adds a brass-framed ten-band equalizer with preset, preamp and balance trims, a phosphor scope fed by the analysis stream, brass mode keys for repeat, shuffle and sleep, and removable cassette rows in the queue.</td>
    <td><b>Holo Bloom</b> (<code>nyx.holo-bloom</code>) — a crystal blossom carved from the window: petal lobes, an orbital halo ring and floating shards around a glass shell with aurora ribbons, drifting motes, a spinning eight-petal bloom, wireframe mesh and tri-band EQ. The spectral field now shows the 16-band spectrum, level and waveform with a beat lamp; the wireframe mesh carries a ten-band equalizer with presets, preamp and balance, translucent mode pills drive repeat, shuffle and sleep, and queue rows can be dissolved.</td>
    <td><b>Theme Ecosystem</b> (<code>nyx.ecosystem</code>) — an aether relic: chrome-violet shell with crest, horn and tail shards bridged to a wing of pack cards and a diagram drawn by a <code>part</code> document, over aurora and spores. A compact diagram strip adds an equalizer panel (ten bands, presets, preamp, balance), a signal-analysis panel (spectrum, waveform, level, beat), mode pills for repeat, shuffle and sleep, and removable queue rows.</td>
    <td><b>Starfarer</b> (<code>nyx.starship</code>) — the app is a sideways rocket: steel hull, orange fins, bubble canopy and twin engine bells carved by the window mask. Flickering exhaust plumes and embers fire out of the back (faster with volume); the compartments are a reactor bay (volume core dial, mute, capacitors, repeat/shuffle/sleep switches), bridge (observation deck with drifting stars, beat lamp and live spectrum strip, harmonic array with a ten-band equalizer, presets, preamp and balance, trajectory scrubber, flight keys) and cargo bay (queue manifest with removable rows).</td>
    <td><b>Samurai // Chrome Axe</b> (<code>nyx.samurai</code>) — a Cyberpunk 2077 &amp; Samurai-inspired electric-guitar shaped deck: sharp headstock with chrome tuning pegs and window controls, neon-stringed fretboard carrying a ten-band equalizer with presets and ReplayGain, sculpted double-cutaway obsidian/crimson body with a beat-reactive 3D chrome axe GLB centerpiece, amp spectrum, volume dial, opacity slider, repeat/shuffle/sleep, library refresh and setlist queue.</td>
  </tr>
</table>

A pack is a directory (or extracted `.nyx` ZIP) holding `manifest.json`, `interface/main.theme`, optional `interface/*.theme` parts and `assets/`. The standard-tier document is a declarative JSON element tree bound to the component catalogue; `src/api/nyx_theme.h` carries the schema comment, `src/host/themecatalog.cpp` builds the table behind `nyx-host --catalogue`, and `docs/theme-api.json` is the committed copy of that catalogue (the test suite fails if the two drift). Every command argument is checked against the catalogue: command names, required/extra arguments, literal types and numeric ranges (`volume.setLevel.level` 0..1, equalizer bands 0..9 and ±12 dB, preamp ±12 dB, balance -1..1, window resize 200..8192 × 150..8192, opacity 0.2..1) are compiled into the error report with `file:line`. `--validate <dir|manifest.json|id>` hashes nothing and renders nothing: it prints the load report (counts, filled/absent/substituted slots, notes) on stdout and located errors on stderr, one per line with `file:line`, exiting non-zero on errors.

- **Slots:** `transport`, `volume`, `seek`, `queue`, `library`, `window`. Each is mapped to element ids by the theme, marked `"absent"` on purpose, or filled by the built-in fallback dock (noted in the report).
- **Bindings:** `{"component", "field"}` with optional `lookup`, `scale` or `index` (for list fields such as `analysis.spectrum` and `equalizer.bands`); `{"item", "field"}` inside a list template. `when`/`else` swaps properties when a component or field is unavailable; every catalogue component is currently available, so those branches stay for theme authors and future sources.
- **Controls:** rect, group, text, image, ring, dial, slider, spectrum, list, polygon, glow, particles, aurora, wave, model3d (glTF 2.0 `.glb`/`.gltf` via Qt Quick 3D `RuntimeLoader`) and part, compiled to the `Nyx.Host` QML primitives and wired to `themebridge`. Colours, gradients, `animation` presets (`spin`, `pulse`, `breathe`, `flicker`) and events (`click`, `press`, `release`, `drag` for `window.move`) stay inside the same document. Command arguments are literals or tokens (`@invert`, `@index`, `@item.<field>`) attached to the event (e.g. `{"command": "equalizer.setBand", "args": {"band": 3, "value": 4}}`); `slider` and `dial` take a `command` whose remaining numeric argument receives the dragged value.
- **Listening controls:** the `equalizer` component publishes `enabled`, `preset`, `preamp`, `balance` and the ten `bands` with `toggle`, `setBand`, `setPreamp`, `setBalance`, `nextPreset`, `previousPreset` and `reset`; `analysis` publishes `spectrum`, `level`, `beat` and `waveform`; `queue` adds `repeat` (off/all/one) and `shuffle` with `cycleRepeat`, `toggleShuffle`, `enqueue` and `reorder` beside `remove`; `transport` adds `replayGain`, `sleep`, `sleepRemainingMs`, `toggleReplayGain` and `cycleSleep`; `library` exposes `tracks`, `artists`, `albums`, `count`, `query` and `selection` with `refresh`, `search` and `select`; `playlists` publishes `playlists`, `items` and `activePlaylist` with `create`, `add`, `remove`, `reorder`, `activate`, `play` and `delete`; `audio` publishes `output` and `devices` with `select`; `window` publishes `width`, `height`, `focused`, `alwaysOnTop` and `opacity` with `close`, `minimize`, `toggleAlwaysOnTop`, `move`, `resize` and `setOpacity`. The built-in fallback surface wires the same controls.
- **Window shape:** `window.shape` lists `rect` (optional `radius`), `ellipse` and `polygon` pieces; each is added to the window region unless `"op": "subtract"` removes it. With `"transparent": true` a pack takes a WinAmp-style non-rectangular silhouette; a native Win32 `WM_NCHITTEST` filter answers `HTTRANSPARENT` outside the shape so the transparent aura still renders while clicks pass through to the window underneath, and `--screenshot` applies the same region to the PNG's alpha channel. Window opacity, resizing and always-on-top are available to themes as `window` commands, and the host restores opacity and position across runs.
- **Hot reload:** while running without `--no-watch`, saving any file of the active pack re-validates and rebuilds it; an invalid save is rejected with the located error and the previous theme stays on screen.
- **Generated QML:** each build is written to `%LOCALAPPDATA%/Nyx/Nyx/cache/generated/<id>.<generation>.qml` and fed to the QML engine as data with that file as its base URL, so reports and error locations point at something you can open.

Themes take the mockups at face value as shaped windows. Every component in the catalogue is available and served: playlists, audio output selection, queue `enqueue`/`reorder`, library search and selection, window opacity/resize/always-on-top and shape hit-testing all work, and core and host state survives restarts. Deliberately out of scope (and absent from the catalogue rather than declared-but-dead): `window.setShape`, source switching and source fetch commands.

## Roadmap

The prototype plan is a set of throwaway spikes scored against fixed pass conditions, not a product backlog:

| Spike | Question |
| --- | --- |
| A. Window | Irregular translucent silhouette, custom hit testing, drag/resize regions, per-monitor DPI, no ghosting. |
| B. Theme package | Install, validate and load a theme by copying one file; reject a malformed archive with a located error. |
| C. Hot-swap and restart | Kill the host mid-playback; playback, queue, library and SMTC survive; analysis frames sustain 60 Hz across the boundary. |
| D. Hybrid rendering | 2D interface plus embedded GLB, custom shader and animated visualiser in one themed window. |
| E. Binding model | Declarative bindings drive a bar, a label and a state colour with no scripting; an invalid binding fails at load with a location. |
| F. Degradation | A source reporting `analysis` unavailable triggers the theme's `when` alternative; absence is declared, never timed out. |
| G. Security boundary | Restricted script denials, archive and model limits, host recovered by fallback. |
| H. Authoring loop | Save-to-screen under a second while playing, with no audio artefact. |
| J. Distribution | Clean Windows package that installs and launches without a toolchain. |

Spike I (sign-in surface) stays on hold; the deferred account route needs no embedded browser for playback. The component and binding contract is written before any theme system, and the spikes check the contract rather than vote on the engine. The bundled packs and committed tests exercise A in part (shaped silhouette with native hit testing, opacity/resize, DPI-aware mask), B (validate/reject with located errors), E (declarative bindings without scripting), H (save-to-screen hot reload while playing) and the contract side of C (the core keeps playing and restores state across host restarts); full D (embedded GLB/shaders in themed windows), G (script/archive limits) and J (clean packaging) remain open.

## Licence

MIT — see [LICENSE](LICENSE), which also carries entries for the third-party components (miniaudio, stb_vorbis, Opus, TagLib, Qt 6 and Windows system components). Note that `nyx-host` links Qt Quick 3D, which Qt offers under GPL-3.0-only or a commercial license, so binary packaging must account for that.
