#include "ogg_opus.h"

#include <opus.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace nyx {

namespace {

namespace fs = std::filesystem;

std::uint16_t readLe16(const std::uint8_t* p)
{
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

std::uint32_t readLe32(const std::uint8_t* p)
{
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8)
         | (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::int64_t readLe64(const std::uint8_t* p)
{
    std::uint64_t value = 0;
    for (int i = 7; i >= 0; --i) value = (value << 8) | p[i];
    return static_cast<std::int64_t>(value);
}

const std::array<std::uint32_t, 256>& oggCrcTable()
{
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> out{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t r = i << 24;
            for (int bit = 0; bit < 8; ++bit)
                r = (r & 0x80000000u) ? ((r << 1) ^ 0x04c11db7u) : (r << 1);
            out[i] = r;
        }
        return out;
    }();
    return table;
}

struct OggPage {
    const std::uint8_t* header = nullptr;   // points at the "OggS" capture pattern
    const std::uint8_t* payload = nullptr;
    std::size_t payloadSize = 0;
    std::uint32_t serial = 0;
    std::int64_t granule = -1;
    std::uint8_t flags = 0;
};

// Reads the next valid Ogg page starting at pos. Corrupt pages and stray bytes
// are skipped by resynchronising on the next "OggS" capture pattern; every
// page's checksum is verified before it is accepted.
bool nextOggPage(const std::vector<std::uint8_t>& data, std::size_t& pos, OggPage* page)
{
    const auto& table = oggCrcTable();
    while (pos + 27 <= data.size()) {
        if (std::memcmp(data.data() + pos, "OggS", 4) == 0 && data[pos + 4] == 0) {
            const int segments = data[pos + 26];
            const std::size_t headerSize = 27 + static_cast<std::size_t>(segments);
            if (pos + headerSize > data.size()) return false;
            std::size_t bodySize = 0;
            for (int i = 0; i < segments; ++i) bodySize += data[pos + 27 + i];
            const std::size_t pageSize = headerSize + bodySize;
            if (pos + pageSize > data.size()) return false;

            const std::uint32_t stored = readLe32(data.data() + pos + 22);
            std::uint32_t crc = 0;
            for (std::size_t i = 0; i < pageSize; ++i) {
                const std::uint8_t byte = (i >= 22 && i < 26) ? 0 : data[pos + i];
                crc = (crc << 8) ^ table[((crc >> 24) & 0xFFu) ^ byte];
            }
            if (crc == stored) {
                page->header = data.data() + pos;
                page->payload = data.data() + pos + headerSize;
                page->payloadSize = bodySize;
                page->serial = readLe32(data.data() + pos + 14);
                page->granule = readLe64(data.data() + pos + 6);
                page->flags = data[pos + 5];
                pos += pageSize;
                return true;
            }
            pos += 4;  // bad checksum: resync past this capture
            continue;
        }
        ++pos;
    }
    return false;
}

class OggOpusDecoder final : public Decoder {
public:
    ~OggOpusDecoder() override
    {
        if (decoder_) opus_decoder_destroy(decoder_);
    }

    bool open(std::vector<std::uint8_t>&& bytes, std::string* error)
    {
        file_ = std::move(bytes);

        bool haveHead = false;
        bool haveSerial = false;
        std::uint32_t serial = 0;
        int packetIndex = 0;
        std::uint64_t rawTotal = 0;
        std::int64_t maxGranule = -1;
        std::vector<std::uint8_t> current;

        std::size_t pos = 0;
        OggPage page;
        while (nextOggPage(file_, pos, &page)) {
            if (!haveSerial) {
                // Lock onto the first logical stream that starts with OpusHead.
                const bool isOpusHead = page.payloadSize >= 8
                    && std::memcmp(page.payload, "OpusHead", 8) == 0;
                if (!isOpusHead) continue;
                serial = page.serial;
                haveSerial = true;
            }
            if (page.serial != serial) continue;
            if (page.granule >= 0) maxGranule = std::max(maxGranule, page.granule);

            const int segments = page.header[26];
            const std::uint8_t* segmentTable = page.header + 27;
            std::size_t bodyOffset = 0;
            for (int s = 0; s < segments; ++s) {
                const std::size_t segLen = segmentTable[s];
                if (segLen > 0)
                    current.insert(current.end(), page.payload + bodyOffset,
                                   page.payload + bodyOffset + segLen);
                bodyOffset += segLen;
                if (segLen < 255) {
                    if (!handlePacket(current, &packetIndex, &rawTotal, &haveHead, error)) return false;
                    current.clear();
                }
            }
        }
        if (!haveHead) {
            *error = "not an Ogg Opus stream";
            return false;
        }
        if (channels_ < 1 || channels_ > 2) {
            *error = "only mono and stereo Ogg Opus streams are supported";
            return false;
        }

        std::uint64_t endRaw = rawTotal;
        if (maxGranule > static_cast<std::int64_t>(preSkip_)
            && static_cast<std::uint64_t>(maxGranule) <= rawTotal + 4096) {
            endRaw = static_cast<std::uint64_t>(maxGranule);
        }
        endRaw_ = std::max<std::uint64_t>(endRaw, preSkip_);
        if (endRaw_ <= preSkip_) {
            *error = "Ogg Opus stream has no audio";
            return false;
        }

        int opusError = 0;
        decoder_ = opus_decoder_create(48000, channels_, &opusError);
        if (!decoder_ || opusError != OPUS_OK) {
            *error = "opus decoder init failed";
            return false;
        }
        gainFactor_ = static_cast<float>(std::pow(10.0, static_cast<double>(outputGain_) / (256.0 * 20.0)));
        return true;
    }

    std::uint64_t read(float* out, std::uint64_t frames) override
    {
        if (finished_ || !decoder_) return 0;
        std::uint64_t produced = 0;
        while (produced < frames) {
            if (decodedPos_ < decodedFrames_) {
                const std::uint64_t raw = decodedRawStart_ + decodedPos_;
                if (raw < skipUntilRaw_) {
                    decodedPos_ += static_cast<std::size_t>(
                        std::min<std::uint64_t>(decodedFrames_ - decodedPos_, skipUntilRaw_ - raw));
                    continue;
                }
                if (raw < preSkip_) {
                    decodedPos_ += static_cast<std::size_t>(
                        std::min<std::uint64_t>(decodedFrames_ - decodedPos_, preSkip_ - raw));
                    continue;
                }
                if (raw >= endRaw_) {
                    finished_ = true;
                    break;
                }
                std::uint64_t avail = decodedFrames_ - decodedPos_;
                avail = std::min<std::uint64_t>(avail, endRaw_ - raw);
                const std::uint64_t take = std::min<std::uint64_t>(frames - produced, avail);
                std::memcpy(out + produced * 2, decoded_.data() + decodedPos_ * 2,
                            static_cast<std::size_t>(take) * 2 * sizeof(float));
                decodedPos_ += static_cast<std::size_t>(take);
                produced += take;
                continue;
            }
            if (nextPacket_ >= packets_.size()) {
                finished_ = true;
                break;
            }
            const Packet& packet = packets_[nextPacket_++];
            if (packet.samples == 0 || packet.size == 0) continue;
            const int decoded = opus_decode_float(
                decoder_, packetData_.data() + packet.offset, static_cast<opus_int32>(packet.size),
                pcmScratch_.data(), kMaxOpusFrame, 0);
            if (decoded <= 0) continue;  // corrupt packet: skip and keep going
            decodedFrames_ = static_cast<std::size_t>(decoded);
            decodedPos_ = 0;
            decodedRawStart_ = packet.rawStart;
            if (channels_ == 1) {
                for (int i = 0; i < decoded; ++i) {
                    const float v = pcmScratch_[static_cast<std::size_t>(i)] * gainFactor_;
                    decoded_[static_cast<std::size_t>(i) * 2] = v;
                    decoded_[static_cast<std::size_t>(i) * 2 + 1] = v;
                }
            } else {
                for (int i = 0; i < decoded * 2; ++i)
                    decoded_[static_cast<std::size_t>(i)] = pcmScratch_[static_cast<std::size_t>(i)] * gainFactor_;
            }
        }
        return produced;
    }

    bool seek(std::uint64_t frame) override
    {
        if (!decoder_) return false;
        const std::uint64_t duration = lengthFrames();
        if (duration > 0) frame = std::min(frame, duration);
        const std::uint64_t rawTarget = preSkip_ + frame;
        decodedFrames_ = 0;
        decodedPos_ = 0;
        finished_ = false;
        if (rawTarget >= endRaw_) {
            nextPacket_ = packets_.size();
            skipUntilRaw_ = rawTarget;
            return true;
        }
        auto it = std::upper_bound(
            packets_.begin(), packets_.end(), rawTarget,
            [](std::uint64_t value, const Packet& packet) { return value < packet.rawStart; });
        std::size_t index = 0;
        if (it != packets_.begin()) index = static_cast<std::size_t>(it - packets_.begin() - 1);
        nextPacket_ = index;
        skipUntilRaw_ = rawTarget;
        opus_decoder_ctl(decoder_, OPUS_RESET_STATE);
        return true;
    }

    std::uint64_t lengthFrames() const override { return endRaw_ - preSkip_; }

private:
    static constexpr int kMaxOpusFrame = 5760;  // 120 ms at 48 kHz

    struct Packet {
        std::size_t offset = 0;
        std::uint32_t size = 0;
        std::uint64_t rawStart = 0;
        std::uint32_t samples = 0;
    };

    bool handlePacket(const std::vector<std::uint8_t>& packet, int* packetIndex,
                      std::uint64_t* rawTotal, bool* haveHead, std::string* error)
    {
        if (*packetIndex == 0) {
            if (packet.size() < 19 || std::memcmp(packet.data(), "OpusHead", 8) != 0) {
                *error = "Ogg Opus stream is missing OpusHead";
                return false;
            }
            channels_ = packet[9];
            preSkip_ = readLe16(packet.data() + 10);
            outputGain_ = static_cast<std::int16_t>(readLe16(packet.data() + 16));
            *haveHead = true;
            ++(*packetIndex);
            return true;
        }
        if (*packetIndex == 1 && packet.size() >= 8 && std::memcmp(packet.data(), "OpusTags", 8) == 0) {
            ++(*packetIndex);
            return true;
        }
        ++(*packetIndex);
        if (packet.empty()) return true;
        const int samples = opus_packet_get_nb_samples(
            packet.data(), static_cast<opus_int32>(packet.size()), 48000);
        if (samples <= 0) return true;  // ignore a corrupt packet in the index
        Packet entry;
        entry.offset = packetData_.size();
        entry.size = static_cast<std::uint32_t>(packet.size());
        entry.rawStart = *rawTotal;
        entry.samples = static_cast<std::uint32_t>(samples);
        packetData_.insert(packetData_.end(), packet.begin(), packet.end());
        packets_.push_back(entry);
        *rawTotal += entry.samples;
        return true;
    }

    std::vector<std::uint8_t> file_;
    std::vector<std::uint8_t> packetData_;
    std::vector<Packet> packets_;
    int channels_ = 0;
    std::uint16_t preSkip_ = 0;
    std::int16_t outputGain_ = 0;
    std::uint64_t endRaw_ = 0;
    float gainFactor_ = 1.0f;
    OpusDecoder* decoder_ = nullptr;
    std::size_t nextPacket_ = 0;
    std::uint64_t skipUntilRaw_ = 0;
    std::array<float, kMaxOpusFrame * 2> pcmScratch_{};
    std::array<float, kMaxOpusFrame * 2> decoded_{};
    std::size_t decodedFrames_ = 0;
    std::size_t decodedPos_ = 0;
    std::uint64_t decodedRawStart_ = 0;
    bool finished_ = false;
};

}  // namespace

std::unique_ptr<Decoder> createOggOpusDecoder(const std::string& utf8Path, std::string* error)
{
    std::error_code ec;
    const fs::path path{std::u8string(utf8Path.begin(), utf8Path.end())};
    const std::uintmax_t size = fs::file_size(path, ec);
    if (ec || size == 0 || size > 512ull * 1024 * 1024) {
        *error = "file is missing, empty or too large";
        return nullptr;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        *error = "cannot open file";
        return nullptr;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (in.gcount() != static_cast<std::streamsize>(bytes.size())) {
        *error = "could not read file";
        return nullptr;
    }
    auto decoder = std::make_unique<OggOpusDecoder>();
    if (!decoder->open(std::move(bytes), error)) return nullptr;
    return decoder;
}

}  // namespace nyx
