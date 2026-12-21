#include "decoder.h"

#include "ogg_opus.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "miniaudio.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

extern "C" {
struct stb_vorbis;
struct stb_vorbis* nyx_vorbis_open(const unsigned char* data, int len);
int nyx_vorbis_channels(stb_vorbis* f);
int nyx_vorbis_rate(stb_vorbis* f);
unsigned int nyx_vorbis_samples(stb_vorbis* f);
int nyx_vorbis_decode(stb_vorbis* f, int* channels, float*** output);
int nyx_vorbis_seek(stb_vorbis* f, unsigned int sample);
void nyx_vorbis_close(stb_vorbis* f);
}

namespace nyx {

namespace {

namespace fs = std::filesystem;

fs::path pathFromUtf8(const std::string& utf8)
{
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string lowerExtension(const fs::path& path)
{
    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

bool isSupportedExtension(const std::string& ext)
{
    return ext == ".mp3" || ext == ".flac" || ext == ".wav" || ext == ".ogg" || ext == ".oga"
        || ext == ".opus" || ext == ".m4a" || ext == ".mp4" || ext == ".aac" || ext == ".m4b";
}

AudioFormat detectFormat(const std::uint8_t* head, std::size_t size)
{
    if (size >= 12 && std::memcmp(head, "RIFF", 4) == 0 && std::memcmp(head + 8, "WAVE", 4) == 0)
        return AudioFormat::Wav;
    if (size >= 4 && std::memcmp(head, "fLaC", 4) == 0) return AudioFormat::Flac;
    if (size >= 4 && std::memcmp(head, "OggS", 4) == 0) {
        if (size >= 27) {
            const std::size_t payload = 27 + static_cast<std::size_t>(head[26]);
            if (payload + 8 <= size) {
                if (std::memcmp(head + payload, "OpusHead", 8) == 0) return AudioFormat::Opus;
                if (head[payload] == 1 && std::memcmp(head + payload + 1, "vorbis", 6) == 0)
                    return AudioFormat::Vorbis;
            }
        }
        return AudioFormat::Unknown;  // Ogg container, but not a codec we decode
    }
    if (size >= 12 && std::memcmp(head + 4, "ftyp", 4) == 0) return AudioFormat::Mp4;
    if (size >= 2 && head[0] == 0xFF && (head[1] & 0xF6) == 0xF0) return AudioFormat::Aac;
    if (size >= 3 && std::memcmp(head, "ID3", 3) == 0) return AudioFormat::Mp3;
    if (size >= 2 && head[0] == 0xFF && (head[1] & 0xE0) == 0xE0 && ((head[1] >> 1) & 0x03) != 0)
        return AudioFormat::Mp3;
    return AudioFormat::Unknown;
}

bool readFileBytes(const fs::path& path, std::vector<std::uint8_t>* out, std::string* error)
{
    std::error_code ec;
    const std::uintmax_t size = fs::file_size(path, ec);
    if (ec || size == 0) {
        if (error) *error = "file is missing or empty";
        return false;
    }
    if (size > 512ull * 1024 * 1024) {
        if (error) *error = "file is too large to buffer";
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error) *error = "cannot open file";
        return false;
    }
    out->resize(static_cast<std::size_t>(size));
    in.read(reinterpret_cast<char*>(out->data()), static_cast<std::streamsize>(out->size()));
    if (in.gcount() != static_cast<std::streamsize>(out->size())) {
        if (error) *error = "could not read file";
        return false;
    }
    return true;
}

class MiniaudioDecoder final : public Decoder {
public:
    explicit MiniaudioDecoder(bool queryLength) : queryLength_(queryLength) {}

    ~MiniaudioDecoder() override
    {
        if (opened_) ma_decoder_uninit(&decoder_);
    }

    bool open(const std::string& utf8Path, std::string* error)
    {
        const std::wstring wide = pathFromUtf8(utf8Path).wstring();
        const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 2, 48000);
        const ma_result result = ma_decoder_init_file_w(wide.c_str(), &config, &decoder_);
        if (result != MA_SUCCESS) {
            *error = std::string("decoder open failed: ") + ma_result_description(result);
            return false;
        }
        opened_ = true;
        if (queryLength_) {
            ma_uint64 length = 0;
            if (ma_decoder_get_length_in_pcm_frames(&decoder_, &length) == MA_SUCCESS)
                lengthFrames_ = length;
        }
        return true;
    }

    std::uint64_t read(float* out, std::uint64_t frames) override
    {
        ma_uint64 got = 0;
        const ma_result result = ma_decoder_read_pcm_frames(&decoder_, out, frames, &got);
        if (got == 0 && result != MA_SUCCESS) return 0;
        return got;
    }

    bool seek(std::uint64_t frame) override
    {
        return ma_decoder_seek_to_pcm_frame(&decoder_, frame) == MA_SUCCESS;
    }

    std::uint64_t lengthFrames() const override { return lengthFrames_; }

private:
    bool queryLength_ = false;
    ma_decoder decoder_{};
    bool opened_ = false;
    std::uint64_t lengthFrames_ = 0;
};

// Ogg Vorbis through stb_vorbis. The whole (compressed) file is buffered so
// stb_vorbis can seek freely; output goes through a linear resampler to the
// player's fixed 48 kHz timeline.
class VorbisDecoder final : public Decoder {
public:
    ~VorbisDecoder() override
    {
        if (file_) nyx_vorbis_close(file_);
        if (haveResampler_) ma_linear_resampler_uninit(&resampler_, nullptr);
    }

    bool open(const std::string& utf8Path, std::string* error)
    {
        if (!readFileBytes(pathFromUtf8(utf8Path), &memory_, error)) return false;
        if (memory_.size() > static_cast<std::size_t>(INT32_MAX)) {
            *error = "file is too large";
            return false;
        }
        file_ = nyx_vorbis_open(memory_.data(), static_cast<int>(memory_.size()));
        if (!file_) {
            *error = "not a valid Ogg Vorbis stream";
            return false;
        }
        channels_ = nyx_vorbis_channels(file_);
        rate_ = nyx_vorbis_rate(file_);
        if (channels_ < 1 || rate_ <= 0) {
            *error = "unsupported Vorbis stream";
            return false;
        }
        const unsigned int samples = nyx_vorbis_samples(file_);
        if (samples > 0) {
            totalFrames_ = static_cast<std::uint64_t>(samples) * 48000ull / static_cast<std::uint64_t>(rate_);
        }
        if (rate_ != 48000) {
            const ma_linear_resampler_config config =
                ma_linear_resampler_config_init(ma_format_f32, 2, static_cast<ma_uint32>(rate_), 48000);
            if (ma_linear_resampler_init(&config, nullptr, &resampler_) != MA_SUCCESS) {
                *error = "could not initialise Vorbis resampler";
                return false;
            }
            haveResampler_ = true;
        }
        return true;
    }

    std::uint64_t read(float* out, std::uint64_t frames) override
    {
        if (finished_) return 0;
        std::uint64_t produced = 0;
        while (produced < frames) {
            const std::size_t avail = ready_.size() / 2 - readyPos_;
            if (avail > 0) {
                const std::uint64_t take = std::min<std::uint64_t>(frames - produced, avail);
                std::memcpy(out + produced * 2, ready_.data() + readyPos_ * 2,
                            static_cast<std::size_t>(take) * 2 * sizeof(float));
                readyPos_ += static_cast<std::size_t>(take);
                produced += take;
                continue;
            }
            if (!decodeChunk()) {
                finished_ = true;
                break;
            }
        }
        return produced;
    }

    bool seek(std::uint64_t frame) override
    {
        if (!file_) return false;
        if (totalFrames_ > 0) frame = std::min(frame, totalFrames_);
        const unsigned int native = static_cast<unsigned int>(
            frame * static_cast<std::uint64_t>(rate_) / 48000ull);
        if (!nyx_vorbis_seek(file_, native)) return false;
        if (haveResampler_) ma_linear_resampler_reset(&resampler_);
        pending_.clear();
        pendingFrames_ = 0;
        pendingPos_ = 0;
        ready_.clear();
        readyPos_ = 0;
        finished_ = false;
        return true;
    }

    std::uint64_t lengthFrames() const override { return totalFrames_; }

private:
    bool decodeChunk()
    {
        ready_.clear();
        readyPos_ = 0;
        for (;;) {
            if (pendingPos_ >= pendingFrames_) {
                float** planar = nullptr;
                int channels = 0;
                const int samples = nyx_vorbis_decode(file_, &channels, &planar);
                if (samples <= 0 || channels <= 0 || !planar || !planar[0]) return false;
                const float* left = planar[0];
                const float* right = channels > 1 ? planar[1] : planar[0];
                pending_.resize(static_cast<std::size_t>(samples) * 2);
                for (int i = 0; i < samples; ++i) {
                    pending_[static_cast<std::size_t>(i) * 2] = left[i];
                    pending_[static_cast<std::size_t>(i) * 2 + 1] = right[i];
                }
                pendingFrames_ = static_cast<std::uint64_t>(samples);
                pendingPos_ = 0;
            }
            if (!haveResampler_) {
                ready_.assign(pending_.begin() + static_cast<std::ptrdiff_t>(pendingPos_ * 2),
                              pending_.end());
                pendingFrames_ = 0;
                pendingPos_ = 0;
                return !ready_.empty();
            }
            const ma_uint64 inFrames = pendingFrames_ - pendingPos_;
            const float* inPtr = pending_.data() + static_cast<std::size_t>(pendingPos_) * 2;
            const std::uint64_t outCap =
                static_cast<std::uint64_t>(static_cast<double>(inFrames) * 48000.0 / static_cast<double>(rate_))
                + 64;
            ready_.resize(static_cast<std::size_t>(outCap) * 2);
            ma_uint64 inUsed = inFrames;
            ma_uint64 outUsed = outCap;  // input: capacity of the output buffer in frames
            const ma_result result = ma_linear_resampler_process_pcm_frames(
                &resampler_, inPtr, &inUsed, ready_.data(), &outUsed);
            if (result != MA_SUCCESS) return false;
            pendingPos_ += inUsed;
            if (pendingPos_ >= pendingFrames_) {
                pendingFrames_ = 0;
                pendingPos_ = 0;
            }
            ready_.resize(static_cast<std::size_t>(outUsed) * 2);
            if (outUsed > 0) return true;
            // No output yet (short input chunk): decode another Vorbis frame.
        }
    }

    std::vector<std::uint8_t> memory_;
    stb_vorbis* file_ = nullptr;
    int channels_ = 0;
    int rate_ = 48000;
    std::uint64_t totalFrames_ = 0;
    bool haveResampler_ = false;
    ma_linear_resampler resampler_{};
    std::vector<float> pending_;
    std::uint64_t pendingFrames_ = 0;
    std::uint64_t pendingPos_ = 0;
    std::vector<float> ready_;
    std::size_t readyPos_ = 0;
    bool finished_ = false;
};

}  // namespace

AudioFormat sniffAudioFormat(const std::string& utf8Path)
{
    std::ifstream in(pathFromUtf8(utf8Path), std::ios::binary);
    if (!in) return AudioFormat::Unknown;
    std::array<std::uint8_t, 512> head{};
    in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
    const std::streamsize got = in.gcount();
    if (got <= 0) return AudioFormat::Unknown;
    return detectFormat(head.data(), static_cast<std::size_t>(got));
}

bool isPlayableAudioFile(const std::string& utf8Path)
{
    const fs::path path = pathFromUtf8(utf8Path);
    if (!isSupportedExtension(lowerExtension(path))) return false;
    return sniffAudioFormat(utf8Path) != AudioFormat::Unknown;
}

std::unique_ptr<Decoder> openAudioDecoder(const std::string& utf8Path, std::string* error)
{
    const AudioFormat format = sniffAudioFormat(utf8Path);
    switch (format) {
    case AudioFormat::Opus:
        return createOggOpusDecoder(utf8Path, error);
    case AudioFormat::Vorbis: {
        auto decoder = std::make_unique<VorbisDecoder>();
        if (!decoder->open(utf8Path, error)) return nullptr;
        return decoder;
    }
    case AudioFormat::Wav:
    case AudioFormat::Flac:
    case AudioFormat::Mp3: {
        auto decoder = std::make_unique<MiniaudioDecoder>(format != AudioFormat::Mp3);
        if (!decoder->open(utf8Path, error)) return nullptr;
        return decoder;
    }
    case AudioFormat::Mp4:
    case AudioFormat::Aac:
        return openMediaFoundationDecoder(utf8Path, error);
    case AudioFormat::Unknown:
        break;
    }
    if (error) *error = "unsupported or unrecognised audio format";
    return nullptr;
}

#ifndef _WIN32
std::unique_ptr<Decoder> openMediaFoundationDecoder(const std::string&, std::string* error)
{
    if (error) *error = "MP4/AAC decoding requires Windows Media Foundation";
    return nullptr;
}
#endif

}  // namespace nyx
