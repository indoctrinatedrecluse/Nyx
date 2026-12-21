// MP4/M4A (AAC, ALAC) and raw ADTS AAC decoding through Windows Media
// Foundation. The source reader does container parsing, decoding and the
// stereo/48 kHz resample; this file only pulls float frames and hands them to
// the player's Decoder seam.

#include "decoder.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <vector>

#include <windows.h>
#include <objbase.h>
#include <propidl.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

namespace nyx {

namespace {

namespace fs = std::filesystem;

class MediaFoundationDecoder final : public Decoder {
public:
    ~MediaFoundationDecoder() override
    {
        if (reader_) {
            reader_->Release();
            reader_ = nullptr;
        }
        if (mfStarted_) {
            MFShutdown();
            mfStarted_ = false;
        }
        if (comInitialised_) {
            CoUninitialize();
            comInitialised_ = false;
        }
    }

    bool open(const std::string& utf8Path, std::string* error)
    {
        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(comResult)) comInitialised_ = true;

        if (FAILED(MFStartup(MF_VERSION))) {
            if (error) *error = "Media Foundation is unavailable";
            return false;
        }
        mfStarted_ = true;

        const fs::path path{std::u8string(utf8Path.begin(), utf8Path.end())};
        const std::wstring wide = path.wstring();
        HRESULT hr = MFCreateSourceReaderFromURL(wide.c_str(), nullptr, &reader_);
        if (FAILED(hr) || !reader_) {
            if (error) *error = "not a readable MP4/AAC stream";
            return false;
        }

        reader_->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
        reader_->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);

        IMFMediaType* outputType = nullptr;
        if (FAILED(MFCreateMediaType(&outputType)) || !outputType) {
            if (error) *error = "could not create Media Foundation media type";
            return false;
        }
        outputType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        outputType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        outputType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        outputType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
        hr = reader_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, outputType);
        outputType->Release();
        if (FAILED(hr)) {
            if (error) *error = "no decodable AAC/MP4 audio stream";
            return false;
        }

        IMFMediaType* actual = nullptr;
        if (SUCCEEDED(reader_->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, &actual))
            && actual) {
            UINT32 channels = 0;
            UINT32 rate = 0;
            actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
            actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
            actual->Release();
            if (channels != 2 || rate != 48000) {
                if (error) *error = "unsupported MP4/AAC output format";
                return false;
            }
        }

        PROPVARIANT duration;
        PropVariantInit(&duration);
        if (SUCCEEDED(reader_->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION,
                                                        &duration))) {
            if (duration.vt == VT_UI8)
                lengthFrames_ = static_cast<std::uint64_t>(duration.uhVal.QuadPart) * 48ull / 10000ull;
            else if (duration.vt == VT_I8)
                lengthFrames_ = static_cast<std::uint64_t>(duration.hVal.QuadPart) * 48ull / 10000ull;
            PropVariantClear(&duration);
        }
        return true;
    }

    std::uint64_t read(float* out, std::uint64_t frames) override
    {
        std::uint64_t produced = 0;
        while (produced < frames) {
            const std::size_t totalReady = pending_.size() / 2;
            if (pendingPos_ < totalReady) {
                const std::uint64_t take =
                    std::min<std::uint64_t>(frames - produced, totalReady - pendingPos_);
                std::memcpy(out + produced * 2, pending_.data() + pendingPos_ * 2,
                            static_cast<std::size_t>(take) * 2 * sizeof(float));
                pendingPos_ += static_cast<std::size_t>(take);
                produced += take;
                continue;
            }
            if (eof_) break;
            if (!readSample()) {
                eof_ = true;
                break;
            }
        }
        return produced;
    }

    bool seek(std::uint64_t frame) override
    {
        if (!reader_) return false;
        PROPVARIANT position;
        PropVariantInit(&position);
        position.vt = VT_I8;
        position.hVal.QuadPart = static_cast<LONGLONG>(frame * 10000000ull / 48000ull);
        const HRESULT hr = reader_->SetCurrentPosition(GUID_NULL, position);
        PropVariantClear(&position);
        if (FAILED(hr)) return false;
        reader_->Flush(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
        pending_.clear();
        pendingPos_ = 0;
        eof_ = false;
        return true;
    }

    std::uint64_t lengthFrames() const override { return lengthFrames_; }

private:
    bool readSample()
    {
        if (eof_) return false;
        pending_.clear();
        pendingPos_ = 0;
        for (;;) {
            DWORD streamIndex = 0;
            DWORD flags = 0;
            LONGLONG timestamp = 0;
            IMFSample* sample = nullptr;
            const HRESULT hr = reader_->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0,
                                                   &streamIndex, &flags, &timestamp, &sample);
            if (FAILED(hr)) {
                if (sample) sample->Release();
                return false;
            }
            if (!sample) {
                if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
                    eof_ = true;
                    return false;
                }
                continue;  // stream tick or gap: keep pulling
            }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) eof_ = true;

            IMFMediaBuffer* buffer = nullptr;
            if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer)) && buffer) {
                BYTE* data = nullptr;
                DWORD length = 0;
                if (SUCCEEDED(buffer->Lock(&data, nullptr, &length)) && data && length >= 8) {
                    const std::size_t sampleCount = static_cast<std::size_t>(length) / sizeof(float);
                    pending_.assign(reinterpret_cast<const float*>(data),
                                    reinterpret_cast<const float*>(data) + sampleCount);
                    buffer->Unlock();
                }
                buffer->Release();
            }
            sample->Release();
            if (pending_.size() >= 2) return true;
            if (eof_) return false;
        }
    }

    IMFSourceReader* reader_ = nullptr;
    bool mfStarted_ = false;
    bool comInitialised_ = false;
    std::uint64_t lengthFrames_ = 0;
    std::vector<float> pending_;
    std::size_t pendingPos_ = 0;
    bool eof_ = false;
};

}  // namespace

std::unique_ptr<Decoder> openMediaFoundationDecoder(const std::string& utf8Path, std::string* error)
{
    auto decoder = std::make_unique<MediaFoundationDecoder>();
    if (!decoder->open(utf8Path, error)) return nullptr;
    return decoder;
}

}  // namespace nyx
