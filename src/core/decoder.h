#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace nyx {

// Every decoder hands the player interleaved stereo float samples at 48 kHz.
// Container parsing, channel mapping and resampling stay behind this seam so
// the audio path in Player only deals with one format.
class Decoder {
public:
    virtual ~Decoder() = default;

    // Reads up to "frames" stereo frames into out (size >= frames * 2 floats).
    // Returns 0 once the stream has ended.
    virtual std::uint64_t read(float* out, std::uint64_t frames) = 0;

    // Seeks to an absolute frame position on the 48 kHz timeline.
    virtual bool seek(std::uint64_t frame) = 0;

    // Length on the 48 kHz timeline, or 0 when the container does not say.
    virtual std::uint64_t lengthFrames() const = 0;
};

enum class AudioFormat { Unknown, Wav, Flac, Mp3, Vorbis, Opus, Mp4, Aac };

// Looks at the file contents (magic bytes), not just its extension.
AudioFormat sniffAudioFormat(const std::string& utf8Path);

// True when the file has a supported extension and its content looks like
// one of the formats this core can decode.
bool isPlayableAudioFile(const std::string& utf8Path);

// Opens the right decoder for the file's detected format. On failure returns
// null and fills error with a short reason.
std::unique_ptr<Decoder> openAudioDecoder(const std::string& utf8Path, std::string* error);

// MP4/M4A and raw ADTS AAC through Windows Media Foundation (mf_decoder.cpp).
std::unique_ptr<Decoder> openMediaFoundationDecoder(const std::string& utf8Path, std::string* error);

}  // namespace nyx
