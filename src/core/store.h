#pragma once

#include "player.h"

#include <array>
#include <string>
#include <vector>

// The core's persisted settings. Everything is stored as UTF-8 JSON under
// %APPDATA%\Nyx\core.json (or NYX_SETTINGS_DIR when set, which keeps tests and
// portable runs from touching the user's profile). Tracks are persisted by
// path so a rescan or library reshuffle never breaks playlists or the queue.

namespace nyx {

struct StoredPlaylist {
    std::string name;
    std::vector<std::string> paths;
};

struct CoreSettings {
    double volume = 0.8;
    bool muted = false;
    std::string repeat = "off";
    bool shuffle = false;
    bool replayGain = true;
    std::string outputDevice;
    std::string folder;
    bool eqEnabled = false;
    float eqPreamp = 0.0f;
    float eqBalance = 0.0f;
    std::array<float, kEqBandCount> eqBands{};
    std::vector<StoredPlaylist> playlists;
    int activePlaylist = -1;
    std::vector<std::string> queuePaths;
    int queueIndex = -1;
    std::string playbackState;
};

// Directory holding the core and host settings files.
std::string settingsDir();
std::string coreSettingsPath();

// Returns false when the file does not exist or cannot be parsed; out is left
// untouched in that case.
bool loadCoreSettings(CoreSettings* out);
bool saveCoreSettings(const CoreSettings& settings, std::string* error = nullptr);

}  // namespace nyx
