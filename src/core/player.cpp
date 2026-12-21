#include "player.h"

#include "decoder.h"
#include "store.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#include <audioproperties.h>
#include <fileref.h>
#include <tag.h>
#include <tfile.h>
#include <tpropertymap.h>
#include <tvariant.h>

namespace nyx {

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr float kPi = 3.14159265358979323846f;
constexpr int kOutputRate = 48000;
constexpr int kFftSize = 1024;
constexpr float kEqMaxGainDb = 12.0f;

std::string toUtf8(const fs::path& path)
{
    const auto u8 = path.u8string();
    return std::string(u8.begin(), u8.end());
}

std::string tagString(const TagLib::String& value)
{
    return value.isEmpty() ? std::string() : value.to8Bit(true);
}

fs::path pathFromUtf8(const std::string& utf8)
{
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

bool parseGainDb(const std::string& raw, float* out)
{
    const char* begin = raw.c_str();
    while (*begin == ' ' || *begin == '\t') ++begin;
    char* end = nullptr;
    const double value = std::strtod(begin, &end);
    if (end == begin || !std::isfinite(value)) return false;
    *out = std::clamp(static_cast<float>(value), -51.0f, 51.0f);
    return true;
}

bool findReplayGainKey(const TagLib::PropertyMap& properties, const char* key, float* outDb)
{
    for (auto it = properties.begin(); it != properties.end(); ++it) {
        std::string name = tagString(it->first);
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        if (name != key || it->second.isEmpty()) continue;
        if (parseGainDb(tagString(it->second.front()), outDb)) return true;
    }
    return false;
}

float replayGainFromProperties(const TagLib::PropertyMap& properties)
{
    float db = 0.0f;
    if (findReplayGainKey(properties, "REPLAYGAIN_TRACK_GAIN", &db)) return db;
    if (findReplayGainKey(properties, "REPLAYGAIN_ALBUM_GAIN", &db)) return db;
    return 0.0f;
}

float replayGainLinear(float db)
{
    return db == 0.0f ? 1.0f : std::pow(10.0f, db / 20.0f);
}

std::string extractAlbumArt(TagLib::File* tagFile, const fs::path& audioFile)
{
    if (!tagFile) return {};
    const auto props = tagFile->complexProperties("PICTURE");
    if (props.isEmpty()) return {};
    const auto& pic = props.front();
    const auto dataIt = pic.find("data");
    if (dataIt == pic.end()) return {};
    const TagLib::ByteVector bytes = dataIt->second.toByteVector();
    if (bytes.isEmpty() || bytes.size() > 4 * 1024 * 1024) return {};

    std::string ext = ".jpg";
    if (const auto mimeIt = pic.find("mimeType"); mimeIt != pic.end()) {
        const std::string mime = mimeIt->second.toString().to8Bit(true);
        if (mime.find("png") != std::string::npos) ext = ".png";
        else if (mime.find("webp") != std::string::npos) ext = ".webp";
    } else if (bytes.size() >= 4 && static_cast<unsigned char>(bytes[0]) == 0x89 &&
               bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G') {
        ext = ".png";
    }

    // FNV-1a 64-bit hash of the audio path for a stable cache filename
    const std::string key = toUtf8(audioFile);
    std::uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : key) { h ^= c; h *= 1099511628211ULL; }
    char name[32];
    std::snprintf(name, sizeof(name), "%016llx%s", static_cast<unsigned long long>(h), ext.c_str());

    std::error_code ec;
    const fs::path artDir = fs::path(settingsDir()) / "art";
    fs::create_directories(artDir, ec);
    if (ec) return {};
    const fs::path outPath = artDir / name;
    if (!fs::exists(outPath, ec)) {
        std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
        if (!out) return {};
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    return toUtf8(outPath);
}

Track makeTrackFromFile(std::uint64_t id, const fs::path& file)
{
    Track track;
    track.id = id;
    track.path = toUtf8(file);
    track.title = toUtf8(file.stem());

    const std::wstring widePath = file.wstring();
    TagLib::FileRef ref(TagLib::FileName(widePath.c_str()));
    if (ref.isNull()) return track;
    if (TagLib::Tag* tag = ref.tag()) {
        if (!tag->title().isEmpty()) track.title = tagString(tag->title());
        track.artist = tagString(tag->artist());
        track.album = tagString(tag->album());
    }
    if (const TagLib::AudioProperties* props = ref.audioProperties())
        track.durationMs = props->lengthInMilliseconds();
    if (TagLib::File* tagFile = ref.file()) {
        track.replayGainDb = replayGainFromProperties(tagFile->properties());
        track.artPath = extractAlbumArt(tagFile, file);
    }
    return track;
}

constexpr std::array<float, kEqBandCount> kBandFrequencies = {
    31.0f, 62.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f};

struct EqPreset {
    const char* name;
    std::array<float, kEqBandCount> gains;
};

constexpr std::array<EqPreset, 10> kEqPresets = {{
    {"Flat", {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {"Rock", {5, 4, 3, 1, -1, -2, -1, 1, 3, 4}},
    {"Pop", {-1, 1, 3, 4, 3, 1, -1, -1, 1, 2}},
    {"Jazz", {3, 2, 1, 2, -1, -1, 0, 1, 2, 3}},
    {"Classical", {4, 3, 2, 0, 0, 0, -1, -1, 1, 2}},
    {"Electronic", {5, 4, 1, 0, -2, 1, 0, 2, 4, 5}},
    {"Bass Boost", {7, 6, 5, 3, 1, 0, 0, 0, 0, 0}},
    {"Treble Boost", {0, 0, 0, 0, 0, 1, 2, 4, 6, 7}},
    {"Vocal", {-2, -1, 0, 2, 4, 4, 3, 1, 0, -1}},
    {"Loudness", {6, 4, 1, 0, -1, 0, 1, 3, 5, 6}},
}};
constexpr int kEqPresetCount = static_cast<int>(kEqPresets.size());

// Transposed direct-form-II biquad coefficients (a0 normalised to 1).
struct BiquadCoeffs {
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
};

struct BiquadState {
    float z1 = 0.0f, z2 = 0.0f;
};

bool bandsMatch(const std::array<float, kEqBandCount>& a, const std::array<float, kEqBandCount>& b)
{
    for (int i = 0; i < kEqBandCount; ++i)
        if (std::fabs(a[i] - b[i]) > 0.05f) return false;
    return true;
}

// In-place iterative radix-2 FFT.
void fftRadix2(std::array<float, kFftSize>& re, std::array<float, kFftSize>& im)
{
    constexpr int n = kFftSize;
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const float angle = -2.0f * kPi / static_cast<float>(len);
        const float wRe = std::cos(angle);
        const float wIm = std::sin(angle);
        const int half = len >> 1;
        for (int i = 0; i < n; i += len) {
            float curRe = 1.0f;
            float curIm = 0.0f;
            for (int j = 0; j < half; ++j) {
                const int a = i + j;
                const int b = a + half;
                const float tRe = re[b] * curRe - im[b] * curIm;
                const float tIm = re[b] * curIm + im[b] * curRe;
                re[b] = re[a] - tRe;
                im[b] = im[a] - tIm;
                re[a] += tRe;
                im[a] += tIm;
                const float nextRe = curRe * wRe - curIm * wIm;
                curIm = curRe * wIm + curIm * wRe;
                curRe = nextRe;
            }
        }
    }
}

}  // namespace

struct Player::Impl {
    ma_device device{};
    bool deviceReady = false;

    // Guards the decoder pointer, the EQ coefficients and the filter states.
    // The device callback uses try_lock so it never blocks the realtime thread.
    std::mutex mutex;
    std::unique_ptr<Decoder> decoder;

    std::atomic<bool> playing{false};
    std::atomic<bool> finished{false};
    std::atomic<std::uint64_t> positionFrames{0};
    std::atomic<std::uint64_t> durationFrames{0};
    std::atomic<float> volume{0.8f};
    std::atomic<bool> muted{false};

    std::atomic<bool> eqEnabled{false};
    std::atomic<float> eqPreampGain{1.0f};
    std::atomic<float> eqBalance{0.0f};
    std::array<float, kEqBandCount> eqBands{};
    std::array<BiquadCoeffs, kEqBandCount> coeffs{};
    std::array<std::array<BiquadState, kEqBandCount>, 2> filterStates{};
    float eqPreampDb = 0.0f;
    int eqPreset = 0;

    PlaybackState state = PlaybackState::Stopped;
    int queueIndex = -1;
    std::string folder;
    std::vector<Track> library;
    std::vector<Track> queue;
    std::uint64_t queueRevision = 0;
    std::uint64_t libraryRevision = 0;

    RepeatMode repeatMode = RepeatMode::Off;
    bool shuffle = false;
    std::vector<int> order;
    int orderPos = -1;

    int sleepMinutes = 0;
    Clock::time_point sleepDeadline{};

    // ReplayGain: a master multiplier applied while enabled.
    std::atomic<bool> replayGainEnabled{true};
    std::atomic<float> replayGainGain{1.0f};

    // Gapless preload: the successor decoder is opened on the main thread and
    // consumed by the device thread when the current stream runs dry.
    std::unique_ptr<Decoder> nextDecoder;
    int nextIndex = -1;
    std::uint64_t nextLength = 0;
    float nextReplayGainGain = 1.0f;
    std::atomic<int> chainedTo{-1};

    // Playlists
    std::vector<Playlist> playlists;
    int activePlaylist = -1;
    std::uint64_t playlistRevision = 0;

    // Notices waiting for the main loop to forward to the host.
    std::mutex noticeMutex;
    std::deque<Notice> notices;

    // Audio output device
    ma_context context{};
    bool contextReady = false;
    std::string outputDevice;
    std::uint64_t outputRevision = 0;
    std::atomic<std::uint64_t> adhocCounter{1000000000ull};

    mutable std::mutex analysisMutex;
    AnalysisFrame analysis;
    std::array<float, kFftSize> fftInput{};
    std::array<float, kFftSize> hann{};
    std::size_t fftFill = 0;
    float lowAvg = 0.0f;
    int beatHold = 0;

    Impl()
    {
        for (int i = 0; i < kFftSize; ++i)
            hann[i] = 0.5f - 0.5f * std::cos(2.0f * kPi * static_cast<float>(i) / (kFftSize - 1));
        for (int b = 0; b < kEqBandCount; ++b) updateBandCoeffs(b);
    }

    // ---- equalizer -------------------------------------------------------

    // Caller holds mutex (or is constructing Impl).
    void updateBandCoeffs(int band)
    {
        const float gain = eqBands[band];
        BiquadCoeffs& c = coeffs[band];
        if (std::fabs(gain) < 0.001f) {
            c = BiquadCoeffs{};
            return;
        }
        const float w0 = 2.0f * kPi * kBandFrequencies[band] / static_cast<float>(kOutputRate);
        const float cosW = std::cos(w0);
        const float alpha = std::sin(w0) / (2.0f * 1.41f);
        const float A = std::pow(10.0f, gain / 40.0f);
        const float a0 = 1.0f + alpha / A;
        c.b0 = (1.0f + alpha * A) / a0;
        c.b1 = (-2.0f * cosW) / a0;
        c.b2 = (1.0f - alpha * A) / a0;
        c.a1 = (-2.0f * cosW) / a0;
        c.a2 = (1.0f - alpha / A) / a0;
    }

    void applyPreset(int index)
    {
        if (index < 0 || index >= kEqPresetCount) index = 0;
        {
            std::lock_guard<std::mutex> lock(mutex);
            eqBands = kEqPresets[index].gains;
            for (int b = 0; b < kEqBandCount; ++b) updateBandCoeffs(b);
        }
        eqPreset = index;
    }

    int matchingPreset() const
    {
        for (int i = 0; i < kEqPresetCount; ++i)
            if (bandsMatch(eqBands, kEqPresets[i].gains)) return i;
        return -1;
    }

    void setPreampDb(float db)
    {
        eqPreampDb = std::clamp(db, -kEqMaxGainDb, kEqMaxGainDb);
        eqPreampGain.store(std::pow(10.0f, eqPreampDb / 20.0f));
    }

    // ---- notices ---------------------------------------------------------

    void pushNotice(bool error, std::string message)
    {
        std::lock_guard<std::mutex> lock(noticeMutex);
        if (notices.size() >= 64) notices.pop_front();
        notices.push_back(Notice{error, std::move(message)});
    }

    bool popNotice(Notice* out)
    {
        std::lock_guard<std::mutex> lock(noticeMutex);
        if (notices.empty()) return false;
        if (out) *out = std::move(notices.front());
        notices.pop_front();
        return true;
    }

    // ---- replaygain ------------------------------------------------------

    void refreshReplayGain()
    {
        const bool enabled = replayGainEnabled.load();
        float current = 1.0f;
        if (queueIndex >= 0 && queueIndex < static_cast<int>(queue.size()))
            current = enabled ? replayGainLinear(queue[queueIndex].replayGainDb) : 1.0f;
        replayGainGain.store(current);
        std::lock_guard<std::mutex> lock(mutex);
        if (nextIndex >= 0 && nextIndex < static_cast<int>(queue.size()))
            nextReplayGainGain = enabled ? replayGainLinear(queue[nextIndex].replayGainDb) : 1.0f;
        else
            nextReplayGainGain = 1.0f;
    }

    // ---- gapless preload -------------------------------------------------

    int successorIndex(int fromIndex, bool wrap) const
    {
        const int count = static_cast<int>(queue.size());
        if (count == 0 || fromIndex < 0 || fromIndex >= count) return -1;
        if (repeatMode == RepeatMode::One) return fromIndex;
        if (static_cast<int>(order.size()) != count) return -1;
        int pos = -1;
        for (int i = 0; i < count; ++i) {
            if (order[i] == fromIndex) {
                pos = i;
                break;
            }
        }
        if (pos < 0) return -1;
        int nextPos = pos + 1;
        if (nextPos >= count) {
            if (!wrap) return -1;
            nextPos = 0;
        }
        return order[nextPos];
    }

    void clearPreloadLocked()
    {
        nextDecoder.reset();
        nextIndex = -1;
        nextLength = 0;
    }

    // Opens the successor of the current queue entry so the device thread can
    // chain into it without a gap. Runs on the main thread only.
    void preloadNext()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            clearPreloadLocked();
        }
        const int count = static_cast<int>(queue.size());
        if (count == 0 || queueIndex < 0 || queueIndex >= count) return;
        if (shuffle && static_cast<int>(order.size()) != count) rebuildOrder();
        const int candidate = successorIndex(queueIndex, repeatMode == RepeatMode::All);
        if (candidate < 0 || candidate >= count) return;

        std::unique_ptr<Decoder> dec;
        std::string error;
        try {
            dec = openAudioDecoder(queue[candidate].path, &error);
        } catch (...) {
            dec = nullptr;
        }
        if (!dec) return;
        std::uint64_t length = dec->lengthFrames();
        if (length == 0 && queue[candidate].durationMs > 0)
            length = static_cast<std::uint64_t>(queue[candidate].durationMs) * 48ull;
        const float gain =
            replayGainEnabled.load() ? replayGainLinear(queue[candidate].replayGainDb) : 1.0f;
        {
            std::lock_guard<std::mutex> lock(mutex);
            nextDecoder = std::move(dec);
            nextIndex = candidate;
            nextLength = length;
            nextReplayGainGain = gain;
        }
    }

    void resetPreloadForQueueChange()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            clearPreloadLocked();
        }
        if (state == PlaybackState::Playing && decoder) preloadNext();
    }

    // ---- output devices --------------------------------------------------

    bool findDeviceId(const std::string& name, ma_device_id* out)
    {
        if (!contextReady) return false;
        ma_device_info* playback = nullptr;
        ma_uint32 playbackCount = 0;
        if (ma_context_get_devices(&context, &playback, &playbackCount, nullptr, nullptr) != MA_SUCCESS)
            return false;
        for (ma_uint32 i = 0; i < playbackCount; ++i) {
            if (name == playback[i].name) {
                *out = playback[i].id;
                return true;
            }
        }
        return false;
    }

    bool startDevice(const ma_device_id* deviceId, std::string* error)
    {
        ma_device_config config = ma_device_config_init(ma_device_type_playback);
        config.playback.format = ma_format_f32;
        config.playback.channels = 2;
        config.sampleRate = kOutputRate;
        config.playback.pDeviceID = deviceId;
        config.dataCallback = &Impl::audioCallback;
        config.pUserData = this;
        const ma_result result = ma_device_init(&context, &config, &device);
        if (result != MA_SUCCESS) {
            if (error) *error = std::string("ma_device_init: ") + ma_result_description(result);
            return false;
        }
        deviceReady = true;
        const ma_result startResult = ma_device_start(&device);
        if (startResult != MA_SUCCESS) {
            ma_device_uninit(&device);
            deviceReady = false;
            if (error) *error = std::string("ma_device_start: ") + ma_result_description(startResult);
            return false;
        }
        char actual[MA_MAX_DEVICE_NAME_LENGTH + 1] = {};
        if (ma_device_get_name(&device, ma_device_type_playback, actual, sizeof(actual), nullptr)
            == MA_SUCCESS)
            outputDevice = actual;
        return true;
    }

    bool applyOutputDevice(const std::string& name, std::string* error)
    {
        if (!deviceReady) {
            if (error) *error = "audio device not initialised";
            return false;
        }
        ma_device_id id{};
        const ma_device_id* target = nullptr;
        if (!name.empty()) {
            if (!findDeviceId(name, &id)) {
                if (error) *error = "unknown output device: " + name;
                return false;
            }
            target = &id;
        }
        ma_device fresh{};
        ma_device_config config = ma_device_config_init(ma_device_type_playback);
        config.playback.format = ma_format_f32;
        config.playback.channels = 2;
        config.sampleRate = kOutputRate;
        config.playback.pDeviceID = target;
        config.dataCallback = &Impl::audioCallback;
        config.pUserData = this;
        if (ma_device_init(&context, &config, &fresh) != MA_SUCCESS) {
            if (error)
                *error = "could not open output device: " + (name.empty() ? std::string("system default") : name);
            return false;
        }
        ma_device_uninit(&device);  // joins the old device thread
        device = fresh;
        const ma_result startResult = ma_device_start(&device);
        if (startResult != MA_SUCCESS) {
            ma_device_uninit(&device);
            deviceReady = false;
            std::string ignored;
            if (contextReady) startDevice(nullptr, &ignored);
            if (error) *error = std::string("ma_device_start: ") + ma_result_description(startResult);
            return false;
        }
        char actual[MA_MAX_DEVICE_NAME_LENGTH + 1] = {};
        if (ma_device_get_name(&device, ma_device_type_playback, actual, sizeof(actual), nullptr)
            == MA_SUCCESS)
            outputDevice = actual;
        else
            outputDevice = name;
        ++outputRevision;
        return true;
    }

    // ---- queue order / shuffle ------------------------------------------

    void syncOrderPos()
    {
        orderPos = -1;
        if (static_cast<int>(order.size()) != static_cast<int>(queue.size())) return;
        if (queueIndex < 0 || queueIndex >= static_cast<int>(queue.size())) return;
        for (int i = 0; i < static_cast<int>(order.size()); ++i) {
            if (order[i] == queueIndex) {
                orderPos = i;
                return;
            }
        }
    }

    void rebuildOrder()
    {
        const int count = static_cast<int>(queue.size());
        order.resize(count);
        for (int i = 0; i < count; ++i) order[i] = i;
        if (shuffle && count > 1) {
            static thread_local std::mt19937 rng(std::random_device{}());
            std::shuffle(order.begin(), order.end(), rng);
            if (queueIndex >= 0 && queueIndex < count) {
                auto it = std::find(order.begin(), order.end(), queueIndex);
                if (it != order.end()) std::rotate(order.begin(), it, it + 1);
            }
        }
        syncOrderPos();
    }

    // ---- opening / stopping ---------------------------------------------

    bool openIndex(int index, bool autoplay)
    {
        if (index < 0 || index >= static_cast<int>(queue.size())) return false;
        const Track& track = queue[index];
        std::unique_ptr<Decoder> next;
        std::string error;
        try {
            next = openAudioDecoder(track.path, &error);
        } catch (const std::exception& ex) {
            error = ex.what();
        } catch (...) {
            error = "decoder failure";
        }
        if (!next) {
            const std::string reason = error.empty() ? "unsupported or corrupt audio" : error;
            std::fprintf(stderr, "nyx-core: cannot play %s (%s)\n", track.path.c_str(), reason.c_str());
            pushNotice(true, "cannot play " + track.title + ": " + reason);
            return false;
        }

        std::uint64_t length = next->lengthFrames();
        if (length == 0 && track.durationMs > 0)
            length = static_cast<std::uint64_t>(track.durationMs) * 48ull;  // ms -> 48 kHz frames
        const float trackGain =
            replayGainEnabled.load() ? replayGainLinear(track.replayGainDb) : 1.0f;
        {
            std::lock_guard<std::mutex> lock(mutex);
            decoder = std::move(next);
            clearPreloadLocked();
            for (auto& channel : filterStates)
                for (auto& st : channel) st = BiquadState{};
            durationFrames.store(length);
            replayGainGain.store(trackGain);
        }
        positionFrames.store(0);
        finished.store(false);
        chainedTo.store(-1);
        queueIndex = index;
        state = autoplay ? PlaybackState::Playing : PlaybackState::Paused;
        playing.store(autoplay);
        {
            std::lock_guard<std::mutex> lock(analysisMutex);
            fftFill = 0;
        }
        syncOrderPos();
        preloadNext();
        ++queueRevision;
        return true;
    }

    void stopInternal()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            playing.store(false);
            finished.store(false);
            decoder.reset();
            clearPreloadLocked();
        }
        chainedTo.store(-1);
        positionFrames.store(0);
        state = PlaybackState::Stopped;
        ++queueRevision;
    }

    bool openSuccessor(int startIndex, bool autoplay, bool wrap)
    {
        const int count = static_cast<int>(queue.size());
        if (count == 0) return false;
        for (int offset = 0; offset < count; ++offset) {
            int idx = startIndex + offset;
            if (idx >= count) {
                if (!wrap) break;
                idx %= count;
            }
            if (openIndex(idx, autoplay)) return true;
        }
        return false;
    }

    // Natural end of stream: honour repeat mode and skip unplayable files.
    void advanceAuto()
    {
        const int count = static_cast<int>(queue.size());
        if (count == 0) {
            stopInternal();
            return;
        }
        if (static_cast<int>(order.size()) != count) rebuildOrder();
        int pos = orderPos;
        for (int attempt = 0; attempt < count; ++attempt) {
            if (pos < 0) {
                pos = 0;
            } else if (pos + 1 >= count) {
                if (repeatMode != RepeatMode::All) {
                    stopInternal();
                    return;
                }
                pos = 0;
            } else {
                ++pos;
            }
            if (openIndex(order[pos], true)) return;
        }
        stopInternal();
    }

    // ---- analysis --------------------------------------------------------

    void analyze(const float* samples, std::uint64_t frames)
    {
        for (std::uint64_t i = 0; i < frames; ++i) {
            const float mono = (samples[i * 2] + samples[i * 2 + 1]) * 0.5f;
            fftInput[fftFill++] = mono;
            if (fftFill == kFftSize) {
                processFftFrame();
                fftFill = 0;
            }
        }
    }

    void processFftFrame()
    {
        std::array<float, kFftSize> re{};
        std::array<float, kFftSize> im{};
        float sumSq = 0.0f;
        for (int i = 0; i < kFftSize; ++i) {
            const float s = fftInput[i];
            sumSq += s * s;
            re[i] = s * hann[i];
        }
        fftRadix2(re, im);
        const float rms = std::sqrt(sumSq / static_cast<float>(kFftSize));
        const float levelDb = 20.0f * std::log10(rms + 1e-6f);
        const float targetLevel = std::clamp((levelDb + 50.0f) / 50.0f, 0.0f, 1.0f);

        constexpr float binHz = static_cast<float>(kOutputRate) / static_cast<float>(kFftSize);
        std::array<float, kAnalysisBandCount> target{};
        for (int b = 0; b < kAnalysisBandCount; ++b) {
            const float fLow = 30.0f * std::pow(16000.0f / 30.0f,
                                                static_cast<float>(b) / kAnalysisBandCount);
            const float fHigh = 30.0f * std::pow(16000.0f / 30.0f,
                                                 static_cast<float>(b + 1) / kAnalysisBandCount);
            int kLow = static_cast<int>(std::lround(fLow / binHz));
            int kHigh = static_cast<int>(std::lround(fHigh / binHz));
            kLow = std::clamp(kLow, 1, kFftSize / 2 - 1);
            kHigh = std::clamp(kHigh, kLow, kFftSize / 2 - 1);
            float peak = 0.0f;
            for (int k = kLow; k <= kHigh; ++k) {
                const float mag = std::sqrt(re[k] * re[k] + im[k] * im[k]);
                if (mag > peak) peak = mag;
            }
            const float norm = peak * 4.0f / static_cast<float>(kFftSize);  // Hann coherent gain
            const float db = 20.0f * std::log10(norm + 1e-7f);
            target[b] = std::clamp((db + 54.0f) / 54.0f, 0.0f, 1.0f);
        }

        // Beat detection: low-band energy against a running average.
        float lowEnergy = 0.0f;
        const int lowMaxBin = std::min(kFftSize / 2 - 1, static_cast<int>(180.0f / binHz));
        for (int k = 1; k <= lowMaxBin; ++k)
            lowEnergy += std::sqrt(re[k] * re[k] + im[k] * im[k]);
        lowEnergy *= 4.0f / static_cast<float>(kFftSize);

        bool beat = false;
        if (lowAvg <= 0.0f) lowAvg = lowEnergy;
        if (beatHold > 0) {
            --beatHold;
            beat = true;
        }
        if (lowEnergy > lowAvg * 1.35f + 0.015f && lowEnergy > 0.03f && beatHold <= 0) {
            beat = true;
            beatHold = 3;
        }
        lowAvg = lowAvg * 0.92f + lowEnergy * 0.08f;

        std::array<float, kWaveformPoints> wave{};
        for (int w = 0; w < kWaveformPoints; ++w) {
            const int start = w * kFftSize / kWaveformPoints;
            const int end = (w + 1) * kFftSize / kWaveformPoints;
            float acc = 0.0f;
            for (int i = start; i < end; ++i) acc += fftInput[i];
            const float avg = acc / static_cast<float>(std::max(1, end - start));
            wave[w] = std::clamp(avg * 2.0f, -1.0f, 1.0f);
        }

        std::lock_guard<std::mutex> lock(analysisMutex);
        for (int b = 0; b < kAnalysisBandCount; ++b) {
            const float prev = analysis.spectrum[b];
            const float diff = target[b] - prev;
            analysis.spectrum[b] = prev + diff * (diff > 0.0f ? 0.65f : 0.22f);
        }
        const float levelDiff = targetLevel - analysis.level;
        analysis.level += levelDiff * (levelDiff > 0.0f ? 0.6f : 0.22f);
        analysis.beat = beat;
        analysis.waveform = wave;
    }

    void decayAnalysis()
    {
        std::lock_guard<std::mutex> lock(analysisMutex);
        for (float& v : analysis.spectrum) {
            v *= 0.80f;
            if (v < 0.002f) v = 0.0f;
        }
        analysis.level *= 0.78f;
        if (analysis.level < 0.002f) analysis.level = 0.0f;
        for (float& v : analysis.waveform) {
            v *= 0.72f;
            if (std::fabs(v) < 0.002f) v = 0.0f;
        }
        analysis.beat = false;
        fftFill = 0;
        beatHold = 0;
        lowAvg *= 0.9f;
    }

    // ---- audio callback --------------------------------------------------

    static void audioCallback(ma_device* device, void* output, const void* /*input*/,
                              ma_uint32 frameCount)
    {
        auto* out = static_cast<float*>(output);
        const std::uint64_t frames = frameCount;
        std::memset(out, 0, static_cast<std::size_t>(frames) * 2 * sizeof(float));

        auto* im = static_cast<Player::Impl*>(device->pUserData);
        if (!im) return;

        std::unique_lock<std::mutex> lock(im->mutex, std::try_to_lock);
        if (!lock.owns_lock()) return;
        if (!im->playing.load(std::memory_order_acquire) || !im->decoder) return;
        if (im->finished.load(std::memory_order_acquire)) return;

        std::uint64_t got = 0;
        try {
            got = im->decoder->read(out, frames);
        } catch (...) {
            got = 0;
        }

        // Applies master gain, ReplayGain, EQ, preamp, balance and the clamp
        // to a slice of the output buffer.
        auto processGains = [&](std::uint64_t start, std::uint64_t count) {
            if (count == 0) return;
            const float master = im->muted.load(std::memory_order_relaxed)
                                     ? 0.0f
                                     : im->volume.load(std::memory_order_relaxed);
            const float rg = im->replayGainGain.load(std::memory_order_relaxed);
            const bool eqOn = im->eqEnabled.load(std::memory_order_relaxed);
            const float preamp = eqOn ? im->eqPreampGain.load(std::memory_order_relaxed) : 1.0f;
            const float balance = im->eqBalance.load(std::memory_order_relaxed);
            float leftGain = 1.0f;
            float rightGain = 1.0f;
            if (balance > 0.0f) leftGain = 1.0f - balance;
            else if (balance < 0.0f) rightGain = 1.0f + balance;
            leftGain *= master * rg;
            rightGain *= master * rg;

            BiquadCoeffs* coeffs = im->coeffs.data();
            BiquadState* leftStates = im->filterStates[0].data();
            BiquadState* rightStates = im->filterStates[1].data();
            for (std::uint64_t i = start; i < start + count; ++i) {
                float* f = out + i * 2;
                float l = f[0];
                float r = f[1];
                if (eqOn) {
                    for (int b = 0; b < kEqBandCount; ++b) {
                        const BiquadCoeffs& c = coeffs[b];
                        BiquadState& sl = leftStates[b];
                        float y = c.b0 * l + sl.z1;
                        sl.z1 = c.b1 * l - c.a1 * y + sl.z2;
                        sl.z2 = c.b2 * l - c.a2 * y;
                        l = y;
                        BiquadState& sr = rightStates[b];
                        y = c.b0 * r + sr.z1;
                        sr.z1 = c.b1 * r - c.a1 * y + sr.z2;
                        sr.z2 = c.b2 * r - c.a2 * y;
                        r = y;
                    }
                    l *= preamp;
                    r *= preamp;
                }
                // Master gain / balance / soft clamp.
                l = std::clamp(l * leftGain, -1.0f, 1.0f);
                r = std::clamp(r * rightGain, -1.0f, 1.0f);
                f[0] = l;
                f[1] = r;
            }
        };

        processGains(0, got);
        std::uint64_t produced = got;

        if (got < frames) {
            // The current stream ran dry. Chain into the preloaded successor,
            // if any, so consecutive tracks play without a gap.
            if (im->nextDecoder) {
                im->decoder = std::move(im->nextDecoder);
                im->nextDecoder.reset();
                const int chainedIndex = im->nextIndex;
                const std::uint64_t chainedLength = im->nextLength;
                im->nextIndex = -1;
                im->nextLength = 0;
                for (auto& channel : im->filterStates)
                    for (auto& st : channel) st = BiquadState{};
                im->durationFrames.store(chainedLength, std::memory_order_relaxed);
                im->replayGainGain.store(im->nextReplayGainGain, std::memory_order_relaxed);
                std::uint64_t extra = 0;
                try {
                    extra = im->decoder->read(out + got * 2, frames - got);
                } catch (...) {
                    extra = 0;
                }
                processGains(got, extra);
                produced = got + extra;
                im->positionFrames.store(extra, std::memory_order_relaxed);
                im->chainedTo.store(chainedIndex, std::memory_order_release);
                if (extra < frames - got) im->finished.store(true, std::memory_order_release);
            } else {
                im->positionFrames.fetch_add(got, std::memory_order_relaxed);
                im->finished.store(true, std::memory_order_release);
            }
        } else {
            im->positionFrames.fetch_add(got, std::memory_order_relaxed);
        }
        im->analyze(out, produced);
    }
};

Player::Player() : impl_(std::make_unique<Impl>()) {}

Player::~Player() { shutdown(); }

bool Player::init(std::string* error)
{
    auto& im = *impl_;
    if (im.deviceReady) return true;
    if (!im.contextReady) {
        // Headless mode for CI and machines without an audio endpoint: the
        // miniaudio null backend clocks the data callback like a real device.
        const char* nullBackend = std::getenv("NYX_AUDIO_NULL");
        const bool useNull = nullBackend != nullptr && *nullBackend != '\0'
            && std::string(nullBackend) != "0";
        ma_result contextResult = MA_SUCCESS;
        if (useNull) {
            ma_backend backends[] = {ma_backend_null};
            contextResult = ma_context_init(backends, 1, nullptr, &im.context);
        } else {
            contextResult = ma_context_init(nullptr, 0, nullptr, &im.context);
        }
        if (contextResult != MA_SUCCESS) {
            if (error) *error = std::string("ma_context_init: ") + ma_result_description(contextResult);
            return false;
        }
        im.contextReady = true;
    }
    return im.startDevice(nullptr, error);
}

void Player::shutdown()
{
    if (!impl_) return;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->playing.store(false);
        impl_->decoder.reset();
        impl_->clearPreloadLocked();
    }
    if (impl_->deviceReady) {
        ma_device_uninit(&impl_->device);
        impl_->deviceReady = false;
    }
    if (impl_->contextReady) {
        ma_context_uninit(&impl_->context);
        impl_->contextReady = false;
    }
    impl_->state = PlaybackState::Stopped;
}

void Player::scanFolder(const std::string& folder)
{
    auto& im = *impl_;
    im.folder = folder;
    const std::string previousPath = currentTrack() ? currentTrack()->path : std::string();

    std::vector<fs::path> files;
    std::error_code ec;
    const fs::path root{std::u8string(folder.begin(), folder.end())};
    if (fs::exists(root, ec)) {
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
        const fs::recursive_directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code entryEc;
            if (it->is_regular_file(entryEc) && isPlayableAudioFile(toUtf8(it->path())))
                files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());

    im.library.clear();
    im.library.reserve(files.size());
    for (const fs::path& file : files)
        im.library.push_back(makeTrackFromFile(im.library.size() + 1, file));
    ++im.libraryRevision;

    // Reseed the queue from the new library, keeping the active track selected.
    im.queue = im.library;
    int newIndex = -1;
    if (!previousPath.empty()) {
        for (int i = 0; i < static_cast<int>(im.queue.size()); ++i) {
            if (im.queue[i].path == previousPath) {
                newIndex = i;
                break;
            }
        }
    }
    if (im.state == PlaybackState::Stopped) {
        im.queueIndex = -1;
        {
            std::lock_guard<std::mutex> lock(im.mutex);
            im.clearPreloadLocked();
        }
    } else if (newIndex >= 0) {
        im.queueIndex = newIndex;
    } else {
        // The track that was playing vanished from the library: stop cleanly.
        im.stopInternal();
        im.queueIndex = -1;
    }
    im.rebuildOrder();
    if (im.state == PlaybackState::Playing && im.decoder) im.preloadNext();
    ++im.queueRevision;
}

const std::string& Player::folder() const { return impl_->folder; }
const std::vector<Track>& Player::library() const { return impl_->library; }
const std::vector<Track>& Player::queue() const { return impl_->queue; }

bool Player::playIndex(int index)
{
    auto& im = *impl_;
    if (index < 0 || index >= static_cast<int>(im.queue.size())) return false;
    if (im.openIndex(index, true)) return true;
    im.stopInternal();
    return false;
}

void Player::play()
{
    auto& im = *impl_;
    if (im.state == PlaybackState::Playing) return;
    if (im.state == PlaybackState::Paused && im.decoder) {
        im.state = PlaybackState::Playing;
        im.playing.store(true);
        return;
    }
    if (im.queue.empty()) return;
    if (static_cast<int>(im.order.size()) != static_cast<int>(im.queue.size())) im.rebuildOrder();
    int index = im.queueIndex;
    if (index < 0 || index >= static_cast<int>(im.queue.size())) index = im.order.empty() ? 0 : im.order[0];
    if (!im.openIndex(index, true)) im.stopInternal();
}

void Player::pause()
{
    auto& im = *impl_;
    if (im.state != PlaybackState::Playing) return;
    im.playing.store(false);
    im.state = PlaybackState::Paused;
}

void Player::toggle()
{
    if (impl_->state == PlaybackState::Playing) pause();
    else play();
}

void Player::stop()
{
    impl_->stopInternal();
}

void Player::next()
{
    auto& im = *impl_;
    const int count = static_cast<int>(im.queue.size());
    if (count == 0) return;
    if (static_cast<int>(im.order.size()) != count) im.rebuildOrder();
    int pos = im.orderPos;
    for (int attempt = 0; attempt < count; ++attempt) {
        pos = (pos < 0) ? 0 : (pos + 1) % count;
        if (im.openIndex(im.order[pos], true)) return;
    }
    im.stopInternal();
}

void Player::previous()
{
    auto& im = *impl_;
    if (im.state != PlaybackState::Stopped && im.decoder && positionMs() > 3000) {
        seekTo(0);
        return;
    }
    const int count = static_cast<int>(im.queue.size());
    if (count == 0) return;
    if (static_cast<int>(im.order.size()) != count) im.rebuildOrder();
    int pos = im.orderPos;
    for (int attempt = 0; attempt < count; ++attempt) {
        pos = (pos < 0) ? 0 : (pos - 1 + count) % count;
        if (im.openIndex(im.order[pos], true)) return;
    }
    im.stopInternal();
}

void Player::seekTo(std::int64_t positionMsValue)
{
    auto& im = *impl_;
    const std::int64_t total = durationMs();
    if (total > 0) positionMsValue = std::clamp<std::int64_t>(positionMsValue, 0, total);
    else positionMsValue = std::max<std::int64_t>(positionMsValue, 0);
    const std::uint64_t frame = static_cast<std::uint64_t>(positionMsValue) * 48ull;
    {
        std::lock_guard<std::mutex> lock(im.mutex);
        if (!im.decoder) return;
        if (!im.decoder->seek(frame)) return;
        for (auto& channel : im.filterStates)
            for (auto& st : channel) st = BiquadState{};
        im.finished.store(false);
    }
    im.positionFrames.store(frame);
    {
        std::lock_guard<std::mutex> lock(im.analysisMutex);
        im.fftFill = 0;
    }
}

void Player::seekBy(std::int64_t deltaMs)
{
    seekTo(positionMs() + deltaMs);
}

void Player::setVolume(float level)
{
    impl_->volume.store(std::clamp(level, 0.0f, 1.0f));
}

void Player::setMuted(bool muted)
{
    impl_->muted.store(muted);
}

void Player::cycleRepeat()
{
    auto& im = *impl_;
    switch (im.repeatMode) {
    case RepeatMode::Off: im.repeatMode = RepeatMode::All; break;
    case RepeatMode::All: im.repeatMode = RepeatMode::One; break;
    default: im.repeatMode = RepeatMode::Off; break;
    }
}

void Player::setRepeatMode(RepeatMode mode)
{
    impl_->repeatMode = mode;
}

RepeatMode Player::repeatMode() const { return impl_->repeatMode; }

const char* Player::repeatModeName() const
{
    switch (impl_->repeatMode) {
    case RepeatMode::All: return "all";
    case RepeatMode::One: return "one";
    default: return "off";
    }
}

void Player::toggleShuffle()
{
    auto& im = *impl_;
    im.shuffle = !im.shuffle;
    im.rebuildOrder();
}

void Player::setShuffle(bool enabled)
{
    if (impl_->shuffle != enabled) toggleShuffle();
}

bool Player::shuffle() const { return impl_->shuffle; }

bool Player::removeFromQueue(int index)
{
    auto& im = *impl_;
    const int count = static_cast<int>(im.queue.size());
    if (index < 0 || index >= count) return false;

    const bool wasCurrent = (index == im.queueIndex);
    const bool active = (im.state != PlaybackState::Stopped);
    const bool wasPlaying = (im.state == PlaybackState::Playing);

    im.queue.erase(im.queue.begin() + index);
    if (index < im.queueIndex) --im.queueIndex;

    if (im.shuffle && static_cast<int>(im.order.size()) == count) {
        auto it = std::find(im.order.begin(), im.order.end(), index);
        if (it != im.order.end()) im.order.erase(it);
        for (int& v : im.order) {
            if (v > index) --v;
        }
    }

    if (wasCurrent) {
        if (!active) {
            im.queueIndex = -1;
        } else if (im.queue.empty()) {
            im.stopInternal();
            im.queueIndex = -1;
        } else {
            const int successor = std::min(index, static_cast<int>(im.queue.size()) - 1);
            if (!im.openSuccessor(successor, wasPlaying, im.repeatMode == RepeatMode::All)) {
                im.stopInternal();
                im.queueIndex = -1;
            }
        }
    }

    if (!im.shuffle || static_cast<int>(im.order.size()) != static_cast<int>(im.queue.size()))
        im.rebuildOrder();
    else
        im.syncOrderPos();
    if (!(wasCurrent && active)) im.resetPreloadForQueueChange();
    ++im.queueRevision;
    return true;
}

void Player::toggleReplayGain()
{
    auto& im = *impl_;
    im.replayGainEnabled.store(!im.replayGainEnabled.load());
    im.refreshReplayGain();
}

void Player::setReplayGain(bool enabled)
{
    auto& im = *impl_;
    im.replayGainEnabled.store(enabled);
    im.refreshReplayGain();
}

bool Player::replayGainEnabled() const { return impl_->replayGainEnabled.load(); }

// ---- queue editing / open-with --------------------------------------------

bool Player::enqueue(std::uint64_t trackId)
{
    auto& im = *impl_;
    const Track* source = nullptr;
    for (const Track& t : im.library) {
        if (t.id == trackId) {
            source = &t;
            break;
        }
    }
    if (!source) {
        for (const Track& t : im.queue) {
            if (t.id == trackId) {
                source = &t;
                break;
            }
        }
    }
    if (!source) {
        im.pushNotice(true, "unknown track id");
        return false;
    }
    const Track track = *source;
    im.queue.push_back(track);
    if (im.shuffle && static_cast<int>(im.order.size()) == static_cast<int>(im.queue.size()) - 1)
        im.order.push_back(static_cast<int>(im.queue.size()) - 1);
    else
        im.rebuildOrder();
    ++im.queueRevision;
    im.resetPreloadForQueueChange();
    return true;
}

bool Player::reorderQueue(int from, int to)
{
    auto& im = *impl_;
    const int count = static_cast<int>(im.queue.size());
    if (from < 0 || from >= count) {
        im.pushNotice(true, "queue.reorder: row out of range");
        return false;
    }
    to = std::clamp(to, 0, count - 1);
    if (from == to) return true;
    const int current = im.queueIndex;
    Track moved = std::move(im.queue[from]);
    im.queue.erase(im.queue.begin() + from);
    im.queue.insert(im.queue.begin() + to, std::move(moved));
    if (current == from) {
        im.queueIndex = to;
    } else if (from < current && to >= current) {
        --im.queueIndex;
    } else if (from > current && to <= current) {
        ++im.queueIndex;
    }
    // Keep an existing shuffle order stable while remapping the moved row.
    if (static_cast<int>(im.order.size()) == count) {
        auto mapIndex = [&](int v) {
            if (v == from) return to;
            if (from < to) {
                if (v > from && v <= to) return v - 1;
            } else {
                if (v >= to && v < from) return v + 1;
            }
            return v;
        };
        for (int& v : im.order) v = mapIndex(v);
        im.syncOrderPos();
    } else {
        im.rebuildOrder();
    }
    ++im.queueRevision;
    im.resetPreloadForQueueChange();
    return true;
}

bool Player::playFile(const std::string& path)
{
    auto& im = *impl_;
    std::error_code ec;
    fs::path file = pathFromUtf8(path);
    const fs::path absolute = fs::absolute(file, ec);
    if (!ec) file = absolute;
    ec.clear();
    if (!fs::exists(file, ec) || !fs::is_regular_file(file, ec)) {
        im.pushNotice(true, "file not found: " + path);
        return false;
    }
    Track track = makeTrackFromFile(im.adhocCounter.fetch_add(1), file);
    for (const Track& t : im.library) {
        if (t.path == track.path) {
            track.id = t.id;
            break;
        }
    }
    im.queue.clear();
    im.queue.push_back(std::move(track));
    im.queueIndex = -1;
    im.rebuildOrder();
    ++im.queueRevision;
    if (!im.openIndex(0, true)) {
        im.stopInternal();
        return false;
    }
    return true;
}

bool Player::enqueuePath(const std::string& path)
{
    auto& im = *impl_;
    std::error_code ec;
    fs::path file = pathFromUtf8(path);
    const fs::path absolute = fs::absolute(file, ec);
    if (!ec) file = absolute;
    ec.clear();
    if (!fs::exists(file, ec) || !fs::is_regular_file(file, ec)) {
        im.pushNotice(true, "file not found: " + path);
        return false;
    }
    const std::string canonical = toUtf8(file);
    for (const Track& t : im.library)
        if (t.path == canonical) return enqueue(t.id);
    for (const Track& t : im.queue)
        if (t.path == canonical) return enqueue(t.id);
    const Track track = makeTrackFromFile(im.adhocCounter.fetch_add(1), file);
    im.queue.push_back(track);
    if (im.shuffle && static_cast<int>(im.order.size()) == static_cast<int>(im.queue.size()) - 1)
        im.order.push_back(static_cast<int>(im.queue.size()) - 1);
    else
        im.rebuildOrder();
    ++im.queueRevision;
    im.resetPreloadForQueueChange();
    return true;
}

// ---- playlists -------------------------------------------------------------

bool Player::createPlaylist(const std::string& name)
{
    auto& im = *impl_;
    std::string clean = name;
    const auto first = clean.find_first_not_of(" \t");
    const auto last = clean.find_last_not_of(" \t");
    clean = first == std::string::npos ? std::string() : clean.substr(first, last - first + 1);
    if (clean.empty()) clean = "Playlist " + std::to_string(im.playlists.size() + 1);
    Playlist playlist;
    playlist.name = clean;
    im.playlists.push_back(std::move(playlist));
    im.activePlaylist = static_cast<int>(im.playlists.size()) - 1;
    ++im.playlistRevision;
    return true;
}

bool Player::addToPlaylist(std::uint64_t trackId)
{
    auto& im = *impl_;
    if (im.activePlaylist < 0 || im.activePlaylist >= static_cast<int>(im.playlists.size())) {
        im.pushNotice(true, "no active playlist");
        return false;
    }
    const Track* source = nullptr;
    for (const Track& t : im.library) {
        if (t.id == trackId) {
            source = &t;
            break;
        }
    }
    if (!source) {
        for (const Track& t : im.queue) {
            if (t.id == trackId) {
                source = &t;
                break;
            }
        }
    }
    if (!source) {
        im.pushNotice(true, "unknown track id");
        return false;
    }
    im.playlists[static_cast<std::size_t>(im.activePlaylist)].trackIds.push_back(trackId);
    ++im.playlistRevision;
    return true;
}

bool Player::removeFromPlaylist(int row)
{
    auto& im = *impl_;
    if (im.activePlaylist < 0 || im.activePlaylist >= static_cast<int>(im.playlists.size())) {
        im.pushNotice(true, "no active playlist");
        return false;
    }
    auto& ids = im.playlists[static_cast<std::size_t>(im.activePlaylist)].trackIds;
    if (row < 0 || row >= static_cast<int>(ids.size())) {
        im.pushNotice(true, "playlist.remove: row out of range");
        return false;
    }
    ids.erase(ids.begin() + row);
    ++im.playlistRevision;
    return true;
}

bool Player::reorderPlaylist(int from, int to)
{
    auto& im = *impl_;
    if (im.activePlaylist < 0 || im.activePlaylist >= static_cast<int>(im.playlists.size())) {
        im.pushNotice(true, "no active playlist");
        return false;
    }
    auto& ids = im.playlists[static_cast<std::size_t>(im.activePlaylist)].trackIds;
    const int count = static_cast<int>(ids.size());
    if (from < 0 || from >= count) {
        im.pushNotice(true, "playlist.reorder: row out of range");
        return false;
    }
    to = std::clamp(to, 0, count - 1);
    if (from == to) return true;
    const std::uint64_t moved = ids[static_cast<std::size_t>(from)];
    ids.erase(ids.begin() + from);
    ids.insert(ids.begin() + to, moved);
    ++im.playlistRevision;
    return true;
}

bool Player::activatePlaylist(int index)
{
    auto& im = *impl_;
    if (index < 0 || index >= static_cast<int>(im.playlists.size())) {
        im.pushNotice(true, "playlist.activate: unknown playlist");
        return false;
    }
    im.activePlaylist = index;
    ++im.playlistRevision;
    return true;
}

bool Player::playPlaylist(int row)
{
    auto& im = *impl_;
    if (im.activePlaylist < 0 || im.activePlaylist >= static_cast<int>(im.playlists.size())) {
        im.pushNotice(true, "no active playlist");
        return false;
    }
    const auto& ids = im.playlists[static_cast<std::size_t>(im.activePlaylist)].trackIds;
    if (ids.empty()) {
        im.pushNotice(true, "playlist is empty");
        return false;
    }
    if (row < 0 || row >= static_cast<int>(ids.size())) {
        im.pushNotice(true, "playlist.play: row out of range");
        return false;
    }
    std::vector<Track> tracks;
    tracks.reserve(ids.size());
    for (const std::uint64_t id : ids) {
        const Track* found = nullptr;
        for (const Track& t : im.library) {
            if (t.id == id) {
                found = &t;
                break;
            }
        }
        if (!found) {
            for (const Track& t : im.queue) {
                if (t.id == id) {
                    found = &t;
                    break;
                }
            }
        }
        if (found) tracks.push_back(*found);
    }
    if (tracks.empty()) {
        im.pushNotice(true, "playlist tracks are no longer in the library");
        return false;
    }
    const int start = std::min(row, static_cast<int>(tracks.size()) - 1);
    im.queue = std::move(tracks);
    im.queueIndex = -1;
    im.rebuildOrder();
    ++im.queueRevision;
    if (!im.openIndex(start, true)) {
        im.stopInternal();
        return false;
    }
    return true;
}

bool Player::deletePlaylist(int index)
{
    auto& im = *impl_;
    if (index < 0 || index >= static_cast<int>(im.playlists.size())) {
        im.pushNotice(true, "playlist.delete: unknown playlist");
        return false;
    }
    im.playlists.erase(im.playlists.begin() + index);
    if (im.activePlaylist == index) im.activePlaylist = std::min(index - 1, static_cast<int>(im.playlists.size()) - 1);
    else if (im.activePlaylist > index) --im.activePlaylist;
    if (im.activePlaylist >= static_cast<int>(im.playlists.size())) im.activePlaylist = static_cast<int>(im.playlists.size()) - 1;
    ++im.playlistRevision;
    return true;
}

const std::vector<Playlist>& Player::playlists() const { return impl_->playlists; }
int Player::activePlaylist() const { return impl_->activePlaylist; }
std::uint64_t Player::playlistRevision() const { return impl_->playlistRevision; }

// ---- output devices / notices ---------------------------------------------

std::vector<std::string> Player::outputDevices() const
{
    std::vector<std::string> names;
    if (!impl_->contextReady) return names;
    ma_device_info* playback = nullptr;
    ma_uint32 playbackCount = 0;
    if (ma_context_get_devices(&impl_->context, &playback, &playbackCount, nullptr, nullptr) != MA_SUCCESS)
        return names;
    for (ma_uint32 i = 0; i < playbackCount; ++i) names.push_back(playback[i].name);
    return names;
}

const std::string& Player::outputDevice() const { return impl_->outputDevice; }

bool Player::selectOutputDevice(const std::string& name, std::string* error)
{
    return impl_->applyOutputDevice(name, error);
}

std::uint64_t Player::outputRevision() const { return impl_->outputRevision; }

void Player::pushNotice(bool error, const std::string& message)
{
    impl_->pushNotice(error, message);
}

bool Player::popNotice(Notice* out)
{
    return impl_->popNotice(out);
}

void Player::applySettings(const CoreSettings& settings)
{
    auto& im = *impl_;
    im.volume.store(std::clamp(static_cast<float>(settings.volume), 0.0f, 1.0f));
    im.muted.store(settings.muted);
    if (settings.repeat == "all") im.repeatMode = RepeatMode::All;
    else if (settings.repeat == "one") im.repeatMode = RepeatMode::One;
    else im.repeatMode = RepeatMode::Off;
    im.shuffle = settings.shuffle;
    im.replayGainEnabled.store(settings.replayGain);
    im.eqEnabled.store(settings.eqEnabled);
    {
        std::lock_guard<std::mutex> lock(im.mutex);
        im.eqBands = settings.eqBands;
        for (int b = 0; b < kEqBandCount; ++b) im.updateBandCoeffs(b);
    }
    im.eqPreset = im.matchingPreset();
    im.setPreampDb(settings.eqPreamp);
    im.eqBalance.store(std::clamp(settings.eqBalance, -1.0f, 1.0f));

    if (!settings.outputDevice.empty() && settings.outputDevice != im.outputDevice) {
        std::string ignored;
        im.applyOutputDevice(settings.outputDevice, &ignored);
    }

    // Playlists are resolved by path against the freshly scanned library.
    im.playlists.clear();
    for (const StoredPlaylist& stored : settings.playlists) {
        Playlist playlist;
        playlist.name = stored.name;
        for (const std::string& storedPath : stored.paths) {
            for (const Track& t : im.library) {
                if (t.path == storedPath) {
                    playlist.trackIds.push_back(t.id);
                    break;
                }
            }
        }
        im.playlists.push_back(std::move(playlist));
    }
    im.activePlaylist = settings.activePlaylist;
    if (im.activePlaylist < -1 || im.activePlaylist >= static_cast<int>(im.playlists.size()))
        im.activePlaylist = im.playlists.empty() ? -1 : 0;

    // Restore the queue contents and order by path; fall back to the library.
    std::vector<Track> restored;
    for (const std::string& storedPath : settings.queuePaths) {
        for (const Track& t : im.library) {
            if (t.path == storedPath) {
                restored.push_back(t);
                break;
            }
        }
    }
    if (!restored.empty()) im.queue = std::move(restored);
    else im.queue = im.library;
    im.queueIndex = -1;
    if (settings.queueIndex >= 0 && settings.queueIndex < static_cast<int>(im.queue.size()))
        im.queueIndex = settings.queueIndex;
    im.rebuildOrder();
    im.refreshReplayGain();
    ++im.queueRevision;
    ++im.playlistRevision;
    ++im.outputRevision;
}

void Player::cycleSleep()
{
    static constexpr int presets[] = {0, 15, 30, 45, 60};
    int next = 0;
    for (int i = 1; i < 5; ++i) {
        if (presets[i] > impl_->sleepMinutes) {
            next = presets[i];
            break;
        }
    }
    setSleepMinutes(next);
}

void Player::setSleepMinutes(int minutes)
{
    auto& im = *impl_;
    im.sleepMinutes = std::clamp(minutes, 0, 600);
    if (im.sleepMinutes > 0) im.sleepDeadline = Clock::now() + std::chrono::minutes(im.sleepMinutes);
    else im.sleepDeadline = Clock::time_point{};
}

int Player::sleepMinutes() const { return impl_->sleepMinutes; }

std::int64_t Player::sleepRemainingMs() const
{
    const auto& im = *impl_;
    if (im.sleepMinutes <= 0) return 0;
    const auto remaining =
        std::chrono::duration_cast<std::chrono::milliseconds>(im.sleepDeadline - Clock::now()).count();
    return remaining > 0 ? static_cast<std::int64_t>(remaining) : 0;
}

void Player::toggleEqualizer()
{
    auto& im = *impl_;
    im.eqEnabled.store(!im.eqEnabled.load());
}

void Player::setEqualizerEnabled(bool enabled)
{
    impl_->eqEnabled.store(enabled);
}

void Player::setEqualizerBand(int band, float gainDb)
{
    auto& im = *impl_;
    if (band < 0 || band >= kEqBandCount) return;
    {
        std::lock_guard<std::mutex> lock(im.mutex);
        im.eqBands[band] = std::clamp(gainDb, -kEqMaxGainDb, kEqMaxGainDb);
        im.updateBandCoeffs(band);
    }
    im.eqPreset = im.matchingPreset();
}

void Player::setEqualizerPreamp(float gainDb)
{
    impl_->setPreampDb(gainDb);
}

void Player::setEqualizerBalance(float balance)
{
    impl_->eqBalance.store(std::clamp(balance, -1.0f, 1.0f));
}

void Player::nextEqualizerPreset()
{
    auto& im = *impl_;
    if (im.eqPreset < 0) im.applyPreset(0);
    else im.applyPreset((im.eqPreset + 1) % kEqPresetCount);
}

void Player::previousEqualizerPreset()
{
    auto& im = *impl_;
    if (im.eqPreset < 0) im.applyPreset(kEqPresetCount - 1);
    else im.applyPreset((im.eqPreset + kEqPresetCount - 1) % kEqPresetCount);
}

void Player::resetEqualizer()
{
    auto& im = *impl_;
    im.applyPreset(0);
    im.setPreampDb(0.0f);
    im.eqBalance.store(0.0f);
}

bool Player::equalizerEnabled() const { return impl_->eqEnabled.load(); }

const char* Player::equalizerPresetName() const
{
    const int preset = impl_->eqPreset;
    return preset >= 0 && preset < kEqPresetCount ? kEqPresets[preset].name : "Custom";
}

float Player::equalizerPreamp() const { return impl_->eqPreampDb; }

float Player::equalizerBalance() const { return impl_->eqBalance.load(); }

const std::array<float, kEqBandCount>& Player::equalizerBands() const { return impl_->eqBands; }

void Player::analysisSnapshot(AnalysisFrame* out) const
{
    if (!out) return;
    std::lock_guard<std::mutex> lock(impl_->analysisMutex);
    *out = impl_->analysis;
}

bool Player::tick()
{
    auto& im = *impl_;
    bool changed = false;

    if (im.sleepMinutes > 0 && Clock::now() >= im.sleepDeadline) {
        im.sleepMinutes = 0;
        im.sleepDeadline = Clock::time_point{};
        if (im.state == PlaybackState::Playing) pause();
    }

    if (im.state == PlaybackState::Playing) {
        // The device thread may have chained into the preloaded successor at
        // the exact end of the previous stream (gapless).
        const int chained = im.chainedTo.exchange(-1);
        const bool ended = im.finished.exchange(false);
        if (chained >= 0 && chained < static_cast<int>(im.queue.size())) {
            im.queueIndex = chained;
            im.syncOrderPos();
            ++im.queueRevision;
            changed = true;
            im.preloadNext();
        }
        if (ended) {
            if (im.queue.empty()) {
                im.stopInternal();
            } else if (im.repeatMode == RepeatMode::One) {
                seekTo(0);
            } else {
                im.advanceAuto();
            }
            changed = true;
        }
    }

    if (im.state != PlaybackState::Playing) im.decayAnalysis();
    return changed;
}

PlaybackState Player::state() const { return impl_->state; }

std::int64_t Player::positionMs() const
{
    return static_cast<std::int64_t>(impl_->positionFrames.load() * 1000ull / 48000ull);
}

std::int64_t Player::durationMs() const
{
    const std::uint64_t frames = impl_->durationFrames.load();
    if (frames > 0) return static_cast<std::int64_t>(frames * 1000ull / 48000ull);
    const Track* track = currentTrack();
    return track ? track->durationMs : 0;
}

float Player::volume() const { return impl_->volume.load(); }
bool Player::muted() const { return impl_->muted.load(); }
int Player::queueIndex() const { return impl_->queueIndex; }

const Track* Player::currentTrack() const
{
    const auto& im = *impl_;
    if (im.queueIndex < 0 || im.queueIndex >= static_cast<int>(im.queue.size())) return nullptr;
    return &im.queue[im.queueIndex];
}

std::uint64_t Player::queueRevision() const { return impl_->queueRevision; }
std::uint64_t Player::libraryRevision() const { return impl_->libraryRevision; }

}  // namespace nyx
