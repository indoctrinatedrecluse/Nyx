#include "player.h"

#include "decoder.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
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
            std::fprintf(stderr, "nyx-core: cannot play %s (%s)\n", track.path.c_str(),
                         error.empty() ? "unsupported or corrupt audio" : error.c_str());
            return false;
        }

        std::uint64_t length = next->lengthFrames();
        if (length == 0 && track.durationMs > 0)
            length = static_cast<std::uint64_t>(track.durationMs) * 48ull;  // ms -> 48 kHz frames
        {
            std::lock_guard<std::mutex> lock(mutex);
            decoder = std::move(next);
            for (auto& channel : filterStates)
                for (auto& st : channel) st = BiquadState{};
            durationFrames.store(length);
        }
        positionFrames.store(0);
        finished.store(false);
        queueIndex = index;
        state = autoplay ? PlaybackState::Playing : PlaybackState::Paused;
        playing.store(autoplay);
        {
            std::lock_guard<std::mutex> lock(analysisMutex);
            fftFill = 0;
        }
        syncOrderPos();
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
        }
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
        if (got == 0) {
            im->finished.store(true, std::memory_order_release);
            return;
        }

        const float master = im->muted.load(std::memory_order_relaxed)
                                 ? 0.0f
                                 : im->volume.load(std::memory_order_relaxed);
        const bool eqOn = im->eqEnabled.load(std::memory_order_relaxed);
        const float preamp = eqOn ? im->eqPreampGain.load(std::memory_order_relaxed) : 1.0f;
        const float balance = im->eqBalance.load(std::memory_order_relaxed);
        float leftGain = 1.0f;
        float rightGain = 1.0f;
        if (balance > 0.0f) leftGain = 1.0f - balance;
        else if (balance < 0.0f) rightGain = 1.0f + balance;
        leftGain *= master;
        rightGain *= master;

        BiquadCoeffs* coeffs = im->coeffs.data();
        BiquadState* leftStates = im->filterStates[0].data();
        BiquadState* rightStates = im->filterStates[1].data();

        for (std::uint64_t i = 0; i < got; ++i) {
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

        im->positionFrames.fetch_add(got, std::memory_order_relaxed);
        if (got < frames) im->finished.store(true, std::memory_order_release);
        im->analyze(out, got);
    }
};

Player::Player() : impl_(std::make_unique<Impl>()) {}

Player::~Player() { shutdown(); }

bool Player::init(std::string* error)
{
    if (impl_->deviceReady) return true;
    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = kOutputRate;
    config.dataCallback = &Impl::audioCallback;
    config.pUserData = impl_.get();

    const ma_result result = ma_device_init(nullptr, &config, &impl_->device);
    if (result != MA_SUCCESS) {
        if (error) *error = std::string("ma_device_init: ") + ma_result_description(result);
        return false;
    }
    impl_->deviceReady = true;
    const ma_result startResult = ma_device_start(&impl_->device);
    if (startResult != MA_SUCCESS) {
        ma_device_uninit(&impl_->device);
        impl_->deviceReady = false;
        if (error) *error = std::string("ma_device_start: ") + ma_result_description(startResult);
        return false;
    }
    return true;
}

void Player::shutdown()
{
    if (!impl_) return;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->playing.store(false);
        impl_->decoder.reset();
    }
    if (impl_->deviceReady) {
        ma_device_uninit(&impl_->device);
        impl_->deviceReady = false;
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
    for (const fs::path& file : files) {
        Track track;
        track.id = im.library.size() + 1;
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
        im.library.push_back(std::move(track));
    }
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
    } else if (newIndex >= 0) {
        im.queueIndex = newIndex;
    } else {
        // The track that was playing vanished from the library: stop cleanly.
        im.stopInternal();
        im.queueIndex = -1;
    }
    im.rebuildOrder();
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
    ++im.queueRevision;
    return true;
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

    if (im.state == PlaybackState::Playing && im.finished.exchange(false)) {
        if (im.queue.empty()) {
            im.stopInternal();
        } else if (im.repeatMode == RepeatMode::One) {
            seekTo(0);
        } else {
            im.advanceAuto();
        }
        changed = true;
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
