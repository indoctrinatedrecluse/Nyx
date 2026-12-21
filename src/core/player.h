#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace nyx {

struct Track {
    std::uint64_t id = 0;
    std::string path;  // UTF-8, absolute
    std::string title;
    std::string artist;
    std::string album;
    std::int64_t durationMs = 0;
    float replayGainDb = 0.0f;  // REPLAYGAIN_*_GAIN tag in dB, 0 when untagged
    std::string artPath;        // cached extracted cover art path (UTF-8), empty when none
};

// A named, ordered list of library track ids. Rows are addressed by index.
struct Playlist {
    std::string name;
    std::vector<std::uint64_t> trackIds;
};

// A one-shot message for the host (rejected commands, unplayable files).
struct Notice {
    bool error = false;
    std::string message;
};

struct CoreSettings;

enum class PlaybackState { Stopped, Playing, Paused };
enum class RepeatMode { Off, All, One };

inline constexpr int kEqBandCount = 10;
inline constexpr int kAnalysisBandCount = 16;
inline constexpr int kWaveformPoints = 48;

// One visualiser frame published by the audio thread: 16 log-spaced spectrum
// bands, overall level, a beat pulse flag and a 48-point waveform, all 0..1
// except the signed waveform (-1..1).
struct AnalysisFrame {
    std::array<float, kAnalysisBandCount> spectrum{};
    float level = 0.0f;
    bool beat = false;
    std::array<float, kWaveformPoints> waveform{};
};

// The core's single source of playback truth: audio device, library index and
// queue. Every method runs on the core's main loop thread.
//
// Audio runs through a private miniaudio playback device fed by a Decoder
// (WAV/FLAC/MP3 via miniaudio, Ogg Vorbis via stb_vorbis, Ogg Opus via
// libopus, MP4/AAC via Media Foundation). The device thread renders samples,
// applies the 10-band EQ, preamp, balance and ReplayGain, then feeds an FFT
// analyser for the live visualiser. The next queue entry is preloaded and
// chained sample-accurately at the end of the current stream (gapless). Tags
// come from TagLib.
class Player {
public:
    Player();
    ~Player();

    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    bool init(std::string* error);
    void shutdown();

    // Library and queue. The queue is seeded from the library on every scan; a
    // rescan keeps the current track selected when its file is still present.
    void scanFolder(const std::string& folder);
    const std::string& folder() const;
    const std::vector<Track>& library() const;
    const std::vector<Track>& queue() const;

    // Queue editing and open-with. Enqueue appends a library or queue track;
    // reorder moves a queue row; playFile replaces the queue with a single
    // ad-hoc track and starts it; enqueuePath appends a file by path.
    bool enqueue(std::uint64_t trackId);
    bool reorderQueue(int from, int to);
    bool playFile(const std::string& path);
    bool enqueuePath(const std::string& path);

    // Transport
    bool playIndex(int index);
    void toggle();
    void play();
    void pause();
    void stop();
    void next();
    void previous();
    void seekTo(std::int64_t positionMs);
    void seekBy(std::int64_t deltaMs);
    void setVolume(float level);
    void setMuted(bool muted);

    // Queue behaviour
    void cycleRepeat();
    void setRepeatMode(RepeatMode mode);
    RepeatMode repeatMode() const;
    const char* repeatModeName() const;
    void toggleShuffle();
    void setShuffle(bool enabled);
    bool shuffle() const;
    bool removeFromQueue(int index);

    // ReplayGain: applies REPLAYGAIN_TRACK_GAIN (album gain fallback) tags.
    void toggleReplayGain();
    void setReplayGain(bool enabled);
    bool replayGainEnabled() const;

    // Playlists. create makes the new list active; add/remove/reorder act on
    // the active list; play replaces the queue with the active list starting
    // at the given row.
    bool createPlaylist(const std::string& name);
    bool addToPlaylist(std::uint64_t trackId);
    bool removeFromPlaylist(int row);
    bool reorderPlaylist(int from, int to);
    bool activatePlaylist(int index);
    bool playPlaylist(int row);
    bool deletePlaylist(int index);
    const std::vector<Playlist>& playlists() const;
    int activePlaylist() const;
    std::uint64_t playlistRevision() const;

    // Output devices. Names are the enumerated miniaudio device names; an
    // empty name selects the system default.
    std::vector<std::string> outputDevices() const;
    const std::string& outputDevice() const;
    bool selectOutputDevice(const std::string& name, std::string* error);
    std::uint64_t outputRevision() const;

    // One-shot notices for the host (errors and status messages).
    void pushNotice(bool error, const std::string& message);
    bool popNotice(Notice* out);

    // Sleep timer (minutes; 0 = off)
    void cycleSleep();
    void setSleepMinutes(int minutes);
    int sleepMinutes() const;
    std::int64_t sleepRemainingMs() const;

    // Equalizer: 10 bands (dB, +-12), preamp (dB, +-12), balance (-1..1).
    // Preamp and bands are only applied while the EQ is enabled; balance is a
    // plain stereo control and is always applied.
    void toggleEqualizer();
    void setEqualizerEnabled(bool enabled);
    void setEqualizerBand(int band, float gainDb);
    void setEqualizerPreamp(float gainDb);
    void setEqualizerBalance(float balance);
    void nextEqualizerPreset();
    void previousEqualizerPreset();
    void resetEqualizer();
    bool equalizerEnabled() const;
    const char* equalizerPresetName() const;
    float equalizerPreamp() const;
    float equalizerBalance() const;
    const std::array<float, kEqBandCount>& equalizerBands() const;

    // Applies persisted settings once the library has been scanned.
    void applySettings(const CoreSettings& settings);

    // Live audio analysis for visualisers.
    void analysisSnapshot(AnalysisFrame* out) const;

    // Called regularly from the main loop: notices sleep timer expiry and end
    // of stream, advances or stops accordingly. Returns true when the active
    // track changed.
    bool tick();

    // State
    PlaybackState state() const;
    std::int64_t positionMs() const;
    std::int64_t durationMs() const;
    float volume() const;
    bool muted() const;
    int queueIndex() const;
    const Track* currentTrack() const;

    // Monotonic counters so the channel can tell what changed since it last sent.
    std::uint64_t queueRevision() const;
    std::uint64_t libraryRevision() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace nyx
