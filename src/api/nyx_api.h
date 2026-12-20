#pragma once

// The shared contract between the player core and any UI host.
//
// Nyx runs the core and the UI host as separate OS processes. The core owns
// the audio device and is the single writer of authoritative state; the host
// attaches, reads a snapshot, subscribes to events and issues commands over a
// versioned local channel (a named pipe on Windows).
//
// This header is the only thing both sides include. Core internals must never
// leak into the host, and the host must never be a dependency of the core.
//
// Still to define here: the message envelope, the component catalogue and the
// binding vocabulary. See the project brief, sections 3.1 to 3.5.

#include <cstdint>

namespace nyx::api {

// Contract version, not the theme schema version. A major bump is a breaking
// change for any host; the theme API range is versioned with the schema.
inline constexpr std::uint32_t kContractMajor = 0;
inline constexpr std::uint32_t kContractMinor = 1;

}  // namespace nyx::api
