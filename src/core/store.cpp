#include "store.h"

#include "json.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace nyx {

namespace {

namespace fs = std::filesystem;

fs::path fromUtf8(const std::string& text)
{
    return fs::path(std::u8string(text.begin(), text.end()));
}

std::string toUtf8(const fs::path& path)
{
    const auto u8 = path.u8string();
    return std::string(u8.begin(), u8.end());
}

std::string envString(const char* name)
{
    const char* value = std::getenv(name);
    return value ? std::string(value) : std::string();
}

}  // namespace

std::string settingsDir()
{
    const std::string overrideDir = envString("NYX_SETTINGS_DIR");
    if (!overrideDir.empty()) return overrideDir;
    const std::string appData = envString("APPDATA");
    if (!appData.empty()) return appData + "\\Nyx";
    const std::string profile = envString("USERPROFILE");
    if (!profile.empty()) return profile + "\\.nyx";
    return ".nyx";
}

std::string coreSettingsPath()
{
    return settingsDir() + "\\core.json";
}

bool loadCoreSettings(CoreSettings* out)
{
    std::ifstream in(fromUtf8(coreSettingsPath()), std::ios::binary);
    if (!in) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    json::Value root;
    std::string error;
    if (!json::parse(buffer.str(), &root, &error) || !root.isObject()) return false;

    CoreSettings loaded;
    loaded.volume = std::clamp(root.numberOr("volume", loaded.volume), 0.0, 1.0);
    loaded.muted = root.boolOr("muted", loaded.muted);
    const std::string repeat = root.stringOr("repeat", loaded.repeat);
    if (repeat == "all" || repeat == "one" || repeat == "off") loaded.repeat = repeat;
    loaded.shuffle = root.boolOr("shuffle", loaded.shuffle);
    loaded.replayGain = root.boolOr("replayGain", loaded.replayGain);
    loaded.outputDevice = root.stringOr("outputDevice", loaded.outputDevice);
    loaded.folder = root.stringOr("folder", loaded.folder);
    loaded.activePlaylist = static_cast<int>(root.numberOr("activePlaylist", -1));

    if (const json::Value* eq = root.find("eq"); eq && eq->isObject()) {
        loaded.eqEnabled = eq->boolOr("enabled", loaded.eqEnabled);
        loaded.eqPreamp = static_cast<float>(std::clamp(eq->numberOr("preamp", 0.0), -12.0, 12.0));
        loaded.eqBalance = static_cast<float>(std::clamp(eq->numberOr("balance", 0.0), -1.0, 1.0));
        if (const json::Value* bands = eq->find("bands");
            bands && bands->isArray() && bands->array.size() == kEqBandCount) {
            for (int i = 0; i < kEqBandCount; ++i) {
                const json::Value& band = bands->array[static_cast<std::size_t>(i)];
                loaded.eqBands[static_cast<std::size_t>(i)] =
                    band.isNumber() ? static_cast<float>(std::clamp(band.number, -12.0, 12.0)) : 0.0f;
            }
        }
    }

    if (const json::Value* playlists = root.find("playlists"); playlists && playlists->isArray()) {
        for (const json::Value& entry : playlists->array) {
            if (!entry.isObject()) continue;
            StoredPlaylist playlist;
            playlist.name = entry.stringOr("name", "Playlist");
            if (const json::Value* items = entry.find("items"); items && items->isArray()) {
                for (const json::Value& item : items->array) {
                    if (item.isString()) playlist.paths.push_back(item.string);
                }
            }
            loaded.playlists.push_back(std::move(playlist));
        }
    }
    if (loaded.activePlaylist < -1
        || loaded.activePlaylist >= static_cast<int>(loaded.playlists.size()))
        loaded.activePlaylist = -1;

    if (const json::Value* queue = root.find("queue"); queue && queue->isObject()) {
        loaded.queueIndex = static_cast<int>(queue->numberOr("index", -1));
        if (const json::Value* items = queue->find("paths"); items && items->isArray()) {
            for (const json::Value& item : items->array) {
                if (item.isString()) loaded.queuePaths.push_back(item.string);
            }
        }
    }
    if (loaded.queueIndex < -1 || loaded.queueIndex >= static_cast<int>(loaded.queuePaths.size()))
        loaded.queueIndex = -1;
    loaded.playbackState = root.stringOr("playbackState", "stopped");

    *out = std::move(loaded);
    return true;
}

bool saveCoreSettings(const CoreSettings& settings, std::string* error)
{
    const fs::path dir = fromUtf8(settingsDir());
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
        if (error) *error = "cannot create settings directory";
        return false;
    }

    std::string out = "{\n";
    char buf[128];
    std::snprintf(buf, sizeof(buf), "  \"version\": 1,\n  \"volume\": %.4f,\n", settings.volume);
    out += buf;
    out += std::string("  \"muted\": ") + (settings.muted ? "true" : "false") + ",\n";
    out += "  \"repeat\": " + json::quote(settings.repeat) + ",\n";
    out += std::string("  \"shuffle\": ") + (settings.shuffle ? "true" : "false") + ",\n";
    out += std::string("  \"replayGain\": ") + (settings.replayGain ? "true" : "false") + ",\n";
    out += "  \"outputDevice\": " + json::quote(settings.outputDevice) + ",\n";
    out += "  \"folder\": " + json::quote(settings.folder) + ",\n";
    std::snprintf(buf, sizeof(buf), "  \"activePlaylist\": %d,\n  \"eq\": {\n", settings.activePlaylist);
    out += buf;
    out += std::string("    \"enabled\": ") + (settings.eqEnabled ? "true" : "false") + ",\n";
    std::snprintf(buf, sizeof(buf), "    \"preamp\": %.3f,\n    \"balance\": %.3f,\n    \"bands\": [",
                  settings.eqPreamp, settings.eqBalance);
    out += buf;
    for (int i = 0; i < kEqBandCount; ++i) {
        if (i) out += ", ";
        std::snprintf(buf, sizeof(buf), "%.2f", settings.eqBands[static_cast<std::size_t>(i)]);
        out += buf;
    }
    out += "]\n  },\n";

    out += "  \"playlists\": [";
    for (std::size_t p = 0; p < settings.playlists.size(); ++p) {
        const StoredPlaylist& playlist = settings.playlists[p];
        if (p) out += ", ";
        out += "\n    {\"name\": " + json::quote(playlist.name) + ", \"items\": [";
        for (std::size_t i = 0; i < playlist.paths.size(); ++i) {
            if (i) out += ", ";
            out += json::quote(playlist.paths[i]);
        }
        out += "]}";
    }
    out += settings.playlists.empty() ? "],\n" : "\n  ],\n";

    out += "  \"queue\": {\n";
    std::snprintf(buf, sizeof(buf), "    \"index\": %d,\n    \"paths\": [", settings.queueIndex);
    out += buf;
    for (std::size_t i = 0; i < settings.queuePaths.size(); ++i) {
        if (i) out += ", ";
        out += json::quote(settings.queuePaths[i]);
    }
    out += "]\n  },\n";
    out += "  \"playbackState\": " + json::quote(settings.playbackState) + "\n}\n";

    const fs::path target = fromUtf8(coreSettingsPath());
    const fs::path temporary = target.string() + ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file) {
            if (error) *error = "cannot open settings file for writing";
            return false;
        }
        file.write(out.data(), static_cast<std::streamsize>(out.size()));
        if (!file) {
            if (error) *error = "could not write settings file";
            return false;
        }
    }
    fs::rename(temporary, target, ec);
    if (ec) {
        std::error_code ignored;
        fs::remove(target, ignored);
        fs::rename(temporary, target, ec);
        if (ec) {
            fs::remove(temporary, ignored);
            if (error) *error = "could not replace settings file";
            return false;
        }
    }
    return true;
}

}  // namespace nyx
