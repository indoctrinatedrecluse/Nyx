#include "player.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define MA_NO_ENCODING
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#include <audioproperties.h>
#include <fileref.h>
#include <tag.h>

namespace nyx {

namespace {

namespace fs = std::filesystem;

std::string toUtf8(const fs::path& path)
{
    const auto u8 = path.u8string();
    return std::string(u8.begin(), u8.end());
}

bool isPlayableExtension(const fs::path& path)
{
    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    // What miniaudio's decoders cover in this build. Ogg/Vorbis and MP4 would
    // need extra decoding backends; they are filtered out rather than half-played.
    return ext == ".mp3" || ext == ".flac" || ext == ".wav";
}

std::string tagString(const TagLib::String& value)
{
    return value.isEmpty() ? std::string() : value.to8Bit(true);
}

}  // namespace

Player::Player() = default;

Player::~Player() { shutdown(); }

bool Player::init(std::string* error)
{
    if (engine_) return true;
    engine_ = new ma_engine();
    const ma_result result = ma_engine_init(nullptr, engine_);
    if (result != MA_SUCCESS) {
        delete engine_;
        engine_ = nullptr;
        if (error) *error = std::string("ma_engine_init: ") + ma_result_description(result);
        return false;
    }
    applyVolume();
    return true;
}

void Player::shutdown()
{
    closeSound();
    if (engine_) {
        ma_engine_uninit(engine_);
        delete engine_;
        engine_ = nullptr;
    }
}

void Player::closeSound()
{
    if (!sound_) return;
    ma_sound_stop(sound_);
    ma_sound_uninit(sound_);
    delete sound_;
    sound_ = nullptr;
}

void Player::applyVolume()
{
    if (engine_) ma_engine_set_volume(engine_, muted_ ? 0.0f : volume_);
}

void Player::scanFolder(const std::string& folder)
{
    folder_ = folder;
    const std::string previousPath = currentTrack() ? currentTrack()->path : std::string();

    std::vector<fs::path> files;
    std::error_code ec;
    const fs::path root{std::u8string(folder.begin(), folder.end())};
    if (fs::exists(root, ec)) {
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
        const fs::recursive_directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code entryEc;
            if (it->is_regular_file(entryEc) && isPlayableExtension(it->path())) files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());

    library_.clear();
    library_.reserve(files.size());
    for (const fs::path& file : files) {
        Track track;
        track.id = library_.size() + 1;
        track.path = toUtf8(file);
        track.title = toUtf8(file.stem());

        const std::wstring widePath = file.wstring();
        TagLib::FileRef ref(TagLib::FileName(widePath.c_str()));
        if (!ref.isNull()) {
            if (TagLib::Tag* tag = ref.tag()) {
                if (!tag->title().isEmpty()) track.title = tagString(tag->title());
                track.artist = tagString(tag->artist());
                track.album = tagString(tag->album());
            }
            if (const TagLib::AudioProperties* props = ref.audioProperties()) {
                track.durationMs = props->lengthInMilliseconds();
            }
        }
        library_.push_back(std::move(track));
    }
    ++libraryRevision_;

    // Reseed the queue from the new library, keeping the active track selected.
    queue_ = library_;
    int newIndex = -1;
    if (!previousPath.empty()) {
        for (int i = 0; i < static_cast<int>(queue_.size()); ++i) {
            if (queue_[i].path == previousPath) {
                newIndex = i;
                break;
            }
        }
    }
    if (state_ == PlaybackState::Stopped) {
        queueIndex_ = -1;
    } else if (newIndex >= 0) {
        queueIndex_ = newIndex;
    } else {
        // The track that was playing vanished from the library: stop cleanly.
        closeSound();
        state_ = PlaybackState::Stopped;
        queueIndex_ = -1;
    }
    ++queueRevision_;
}

void Player::openQueueIndex(int index)
{
    if (!engine_ || index < 0 || index >= static_cast<int>(queue_.size())) return;
    closeSound();

    const Track& track = queue_[index];
    auto* sound = new ma_sound();
    const ma_result result = ma_sound_init_from_file(
        engine_, track.path.c_str(), MA_SOUND_FLAG_STREAM, nullptr, nullptr, sound);
    if (result != MA_SUCCESS) {
        delete sound;
        std::fprintf(stderr, "nyx-core: cannot play %s (%s)\n", track.path.c_str(),
                     ma_result_description(result));
        state_ = PlaybackState::Stopped;
        ++queueRevision_;
        return;
    }

    sound_ = sound;
    queueIndex_ = index;
    state_ = PlaybackState::Playing;
    ma_sound_start(sound_);
    ++queueRevision_;
}

bool Player::playIndex(int index)
{
    if (index < 0 || index >= static_cast<int>(queue_.size())) return false;
    openQueueIndex(index);
    return state_ == PlaybackState::Playing;
}

void Player::play()
{
    if (state_ == PlaybackState::Playing) return;
    if (state_ == PlaybackState::Paused && sound_) {
        ma_sound_start(sound_);
        state_ = PlaybackState::Playing;
        return;
    }
    if (queue_.empty()) return;
    const int index = (queueIndex_ >= 0 && queueIndex_ < static_cast<int>(queue_.size())) ? queueIndex_ : 0;
    openQueueIndex(index);
}

void Player::pause()
{
    if (state_ != PlaybackState::Playing || !sound_) return;
    ma_sound_stop(sound_);
    state_ = PlaybackState::Paused;
}

void Player::toggle()
{
    if (state_ == PlaybackState::Playing) pause();
    else play();
}

void Player::stop()
{
    closeSound();
    state_ = PlaybackState::Stopped;
    ++queueRevision_;
}

void Player::next()
{
    if (queue_.empty()) return;
    const int count = static_cast<int>(queue_.size());
    const int index = (queueIndex_ < 0) ? 0 : (queueIndex_ + 1) % count;
    openQueueIndex(index);
}

void Player::previous()
{
    if (queue_.empty()) return;
    const int count = static_cast<int>(queue_.size());
    if (sound_ && positionMs() > 3000) {
        seekTo(0);
        return;
    }
    const int index = (queueIndex_ <= 0) ? (queueIndex_ < 0 ? 0 : count - 1) : queueIndex_ - 1;
    openQueueIndex(index);
}

void Player::advance(bool wrap)
{
    if (queue_.empty()) return;
    int index = queueIndex_ + 1;
    if (index >= static_cast<int>(queue_.size())) {
        if (!wrap) {
            closeSound();
            state_ = PlaybackState::Stopped;
            ++queueRevision_;
            return;
        }
        index = 0;
    }
    openQueueIndex(index);
}

bool Player::tick()
{
    if (state_ == PlaybackState::Playing && sound_ && ma_sound_at_end(sound_)) {
        advance(false);
        return true;
    }
    return false;
}

void Player::seekTo(std::int64_t positionMsValue)
{
    if (!sound_) return;
    const std::int64_t total = durationMs();
    if (total > 0) positionMsValue = std::clamp<std::int64_t>(positionMsValue, 0, total);
    else positionMsValue = std::max<std::int64_t>(positionMsValue, 0);
    ma_sound_seek_to_second(sound_, static_cast<float>(positionMsValue) / 1000.0f);
    // A stream that had already hit its end while still flagged playing resumes cleanly.
    if (state_ == PlaybackState::Playing && ma_sound_at_end(sound_)) ma_sound_start(sound_);
}

void Player::seekBy(std::int64_t deltaMs)
{
    seekTo(positionMs() + deltaMs);
}

void Player::setVolume(float level)
{
    volume_ = std::clamp(level, 0.0f, 1.0f);
    applyVolume();
}

void Player::setMuted(bool muted)
{
    muted_ = muted;
    applyVolume();
}

std::int64_t Player::positionMs() const
{
    if (!sound_) return 0;
    float seconds = 0.0f;
    if (ma_sound_get_cursor_in_seconds(sound_, &seconds) != MA_SUCCESS) return 0;
    return static_cast<std::int64_t>(std::llround(seconds * 1000.0f));
}

std::int64_t Player::durationMs() const
{
    if (sound_) {
        float seconds = 0.0f;
        if (ma_sound_get_length_in_seconds(sound_, &seconds) == MA_SUCCESS && seconds > 0.0f) {
            return static_cast<std::int64_t>(std::llround(seconds * 1000.0f));
        }
    }
    const Track* track = currentTrack();
    return track ? track->durationMs : 0;
}

const Track* Player::currentTrack() const
{
    if (queueIndex_ < 0 || queueIndex_ >= static_cast<int>(queue_.size())) return nullptr;
    return &queue_[queueIndex_];
}

}  // namespace nyx
