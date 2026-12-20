#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct ma_engine;
struct ma_sound;

namespace nyx {

struct Track {
    std::uint64_t id = 0;
    std::string path;  // UTF-8, absolute
    std::string title;
    std::string artist;
    std::string album;
    std::int64_t durationMs = 0;
};

enum class PlaybackState { Stopped, Playing, Paused };

// The core's single source of playback truth: audio device, library index and
// queue. Every method runs on the core's main loop thread; miniaudio mixes on
// its own device thread, and its sound API is safe to drive from here.
//
// Audio decoding and output are delegated to miniaudio (WASAPI on Windows,
// MP3/FLAC/WAV decoders built in). Tags come from TagLib.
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
    const std::string& folder() const { return folder_; }
    const std::vector<Track>& library() const { return library_; }
    const std::vector<Track>& queue() const { return queue_; }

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

    // Called regularly from the main loop: notices end of stream and advances.
    // Returns true when the active track changed.
    bool tick();

    // State
    PlaybackState state() const { return state_; }
    std::int64_t positionMs() const;
    std::int64_t durationMs() const;
    float volume() const { return volume_; }
    bool muted() const { return muted_; }
    int queueIndex() const { return queueIndex_; }
    const Track* currentTrack() const;

    // Monotonic counters so the channel can tell what changed since it last sent.
    std::uint64_t queueRevision() const { return queueRevision_; }
    std::uint64_t libraryRevision() const { return libraryRevision_; }

private:
    void openQueueIndex(int index);
    void closeSound();
    void advance(bool wrap);
    void applyVolume();

    ma_engine* engine_ = nullptr;
    ma_sound* sound_ = nullptr;
    PlaybackState state_ = PlaybackState::Stopped;
    int queueIndex_ = -1;
    float volume_ = 0.8f;
    bool muted_ = false;
    std::string folder_;
    std::vector<Track> library_;
    std::vector<Track> queue_;
    std::uint64_t queueRevision_ = 0;
    std::uint64_t libraryRevision_ = 0;
};

}  // namespace nyx
