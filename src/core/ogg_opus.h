#pragma once

#include "decoder.h"

namespace nyx {

// Ogg Opus decoder: parses the Ogg container directly (CRC checked, packets
// indexed with their sample positions) and decodes through libopus. Supports
// mono and stereo streams; multichannel streams are reported as unsupported.
std::unique_ptr<Decoder> createOggOpusDecoder(const std::string& utf8Path, std::string* error);

}  // namespace nyx
