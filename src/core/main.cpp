// nyx-core: entry point for the out-of-process player core.
//
// Scaffolding only. What this process is for (project brief, sections 3.5 and 10.1):
//   - owns the audio device (WASAPI) and is the single writer of authoritative state
//   - owns the library index, playback queue, playlists and persistence
//   - owns SMTC and media-key integration, so closing a theme never unregisters the player
//   - serves snapshots and commands to a UI host over the versioned local channel
//
// Nothing here is allowed to include a UI toolkit header.

#include "nyx_api.h"

#include <cstdio>

int main()
{
    std::printf("nyx-core 0.1.0 (contract %u.%u) - scaffolding, no services wired yet\n",
                nyx::api::kContractMajor, nyx::api::kContractMinor);
    return 0;
}
