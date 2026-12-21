#pragma once

// The shared contract between the player core and any UI host.
//
// Nyx runs the core and the UI host as separate OS processes. The core owns
// the audio device and is the single writer of authoritative state; the host
// attaches, reads a snapshot, subscribes to events and issues commands over a
// versioned local channel (a named pipe on Windows).
//
// This header is the only thing both sides include. Core internals must never
// leak into the host, and the host must never be a dependency of the core.
//
// Wire format (contract 0.x): newline-delimited UTF-8 JSON objects, one per
// line, in both directions.
//
//   core -> host   {"t":"hello","contract":"0.4","core":"0.3.0"}
//                  {"t":"state","state":"playing", "positionMs", "durationMs",
//                   "volume", "muted", "queueIndex", "queueCount",
//                   "repeat", "shuffle", "sleep", "sleepRemainingMs",
//                   "replayGain",
//                   "eqEnabled", "eqPreset", "eqPreamp", "eqBalance", "eqBands",
//                   "track": {id,title,artist,album,durationMs,path} | null}
//                  {"t":"queue","index":N,"items":[track...]}
//                  {"t":"library","folder":"...","items":[track...]}
//                  {"t":"playlists","active":N,"items":[{name,trackIds:[...]}]}
//                  {"t":"outputs","current":"...","items":["..."]}
//                  {"t":"analysis","spectrum":[16],"level":0..1,"beat":bool,
//                   "waveform":[48]}
//                  {"t":"notice","level":"info"|"error","message":"..."}
//   host -> core   {"t":"cmd","name":"transport.toggle"}
//                  {"t":"cmd","name":"seek.to","value":12500}
//                  {"t":"cmd","name":"equalizer.setBand","band":3,"value":4.5}
//                  {"t":"cmd","name":"queue.reorder","from":2,"to":0}
//                  {"t":"cmd","name":"library.scan","path":"D:\\Music"}
//
// A command is a flat object: "name" plus at most one payload field per
// argument the command takes ("value" for a single number or flag, "text" or
// "path" for a string, "band"/"from"/"to" for the extra positional numbers
// documented next to each command below).
//
// State events are pushed while attached (about 10 Hz); queue, library,
// playlists and outputs are pushed whenever they change; the analysis stream
// carries the core's FFT bands, level, beat flag and waveform at about 25 Hz;
// notices report rejected commands and files the core could not play.
//
// Compatibility policy (0.x): a minor bump only adds messages, commands or
// state fields; existing names keep their meaning. A major bump may remove or
// change them. Hosts must ignore fields and messages they do not know, and the
// core must answer unknown commands with an error notice rather than silence.
// See the project brief, sections 3.1 to 3.5. The theme-facing component
// catalogue and binding vocabulary live in nyx_theme.h and are published as
// JSON by `nyx-host --catalogue`.

#include <cstdint>

namespace nyx::api {

// Contract version, not the theme schema version. A major bump is a breaking
// change for any host; the theme API range is versioned with the schema.
inline constexpr std::uint32_t kContractMajor = 0;
inline constexpr std::uint32_t kContractMinor = 4;

// Local channel endpoint. The named pipe is \\.\pipe\<kPipeName> on Windows.
inline constexpr const char* kPipeName = "nyx-core";

// Message types ("t" field).
inline constexpr const char* kMsgHello = "hello";
inline constexpr const char* kMsgState = "state";
inline constexpr const char* kMsgQueue = "queue";
inline constexpr const char* kMsgLibrary = "library";
inline constexpr const char* kMsgPlaylists = "playlists";
inline constexpr const char* kMsgOutputs = "outputs";
inline constexpr const char* kMsgAnalysis = "analysis";
inline constexpr const char* kMsgNotice = "notice";
inline constexpr const char* kMsgCommand = "cmd";

// Playback states ("state" field of a state message).
inline constexpr const char* kStateStopped = "stopped";
inline constexpr const char* kStatePlaying = "playing";
inline constexpr const char* kStatePaused = "paused";

// Notice levels ("level" field of a notice message).
inline constexpr const char* kLevelInfo = "info";
inline constexpr const char* kLevelError = "error";

// Commands ("name" field of a cmd message).
namespace cmd {

inline constexpr const char* kTransportPlay = "transport.play";
inline constexpr const char* kTransportPause = "transport.pause";
inline constexpr const char* kTransportToggle = "transport.toggle";
inline constexpr const char* kTransportStop = "transport.stop";
inline constexpr const char* kTransportNext = "transport.next";
inline constexpr const char* kTransportPrev = "transport.prev";
inline constexpr const char* kTransportSleep = "transport.cycleSleep"; // off/15/30/45/60 minutes
inline constexpr const char* kTransportReplayGain = "transport.toggleReplayGain"; // replay-gain tags

inline constexpr const char* kSeekTo = "seek.to";    // value = position in ms
inline constexpr const char* kSeekBy = "seek.by";    // value = delta in ms

inline constexpr const char* kVolumeSet = "volume.set";   // value = 0.0 .. 1.0
inline constexpr const char* kVolumeMute = "volume.mute"; // value = 0 | 1

inline constexpr const char* kQueuePlayIndex = "queue.playIndex"; // value = index in queue
inline constexpr const char* kQueueCycleRepeat = "queue.cycleRepeat";     // off -> all -> one
inline constexpr const char* kQueueToggleShuffle = "queue.toggleShuffle";
inline constexpr const char* kQueueRemove = "queue.remove";   // value = index in queue
inline constexpr const char* kQueueEnqueue = "queue.enqueue"; // value = library track id
inline constexpr const char* kQueueReorder = "queue.reorder"; // from, to = queue indexes
inline constexpr const char* kQueuePlayFile = "queue.playFile";       // text = file path (open with)
inline constexpr const char* kQueueEnqueuePath = "queue.enqueuePath"; // text = file path (open with)

inline constexpr const char* kEqualizerToggle = "equalizer.toggle";
inline constexpr const char* kEqualizerSetBand = "equalizer.setBand"; // band = 0..9, value = dB
inline constexpr const char* kEqualizerSetPreamp = "equalizer.setPreamp"; // value = dB
inline constexpr const char* kEqualizerSetBalance = "equalizer.setBalance"; // value = -1..1
inline constexpr const char* kEqualizerNextPreset = "equalizer.nextPreset";
inline constexpr const char* kEqualizerPrevPreset = "equalizer.previousPreset";
inline constexpr const char* kEqualizerReset = "equalizer.reset";

inline constexpr const char* kPlaylistCreate = "playlist.create";   // text = playlist name
inline constexpr const char* kPlaylistAdd = "playlist.add";         // value = library track id
inline constexpr const char* kPlaylistRemove = "playlist.remove";   // value = row in the active playlist
inline constexpr const char* kPlaylistReorder = "playlist.reorder"; // from, to = rows in the active playlist
inline constexpr const char* kPlaylistActivate = "playlist.activate"; // value = playlist index
inline constexpr const char* kPlaylistPlay = "playlist.play";       // value = row in the active playlist
inline constexpr const char* kPlaylistDelete = "playlist.delete";   // value = playlist index

inline constexpr const char* kAudioSelect = "audio.select"; // text = output device name

inline constexpr const char* kLibraryScan = "library.scan";   // path = folder to index
inline constexpr const char* kLibraryRefresh = "library.refresh";

}  // namespace cmd

}  // namespace nyx::api
