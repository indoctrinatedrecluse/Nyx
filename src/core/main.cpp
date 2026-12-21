// nyx-core: entry point for the out-of-process player core.
//
// This process owns the audio device (WASAPI via miniaudio) and is the single
// writer of authoritative state; it owns the library index and playback queue
// and serves them to a UI host over the versioned local channel (project brief,
// sections 3.5 and 10.1). Nothing here is allowed to include a UI toolkit header.
//
// Usage: nyx-core [--music <folder>] [--pipe <path>]
//   --music   folder to index at startup (default: %USERPROFILE%\Music)
//   --pipe    named pipe path (default: \\.\pipe\nyx-core)

#include "channel.h"
#include "nyx_api.h"
#include "player.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

using namespace nyx;
namespace api = nyx::api;
using Clock = std::chrono::steady_clock;

std::atomic<bool> g_quit{false};

void onSignal(int) { g_quit = true; }

std::string defaultMusicFolder()
{
    const char* profile = std::getenv("USERPROFILE");
    if (!profile) return ".";
    return std::string(profile) + "\\Music";
}

std::string jsonEscape(const std::string& in)
{
    std::string out;
    out.reserve(in.size() + 8);
    for (const char c : in) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                out += buf;
            } else {
                out += c;
            }
        }
    }
    return out;
}

std::string trackJson(const Track& track)
{
    char head[128];
    std::snprintf(head, sizeof(head), "{\"id\":%llu,\"durationMs\":%lld,",
                  static_cast<unsigned long long>(track.id), static_cast<long long>(track.durationMs));
    return std::string(head) + "\"title\":\"" + jsonEscape(track.title) + "\",\"artist\":\"" +
           jsonEscape(track.artist) + "\",\"album\":\"" + jsonEscape(track.album) + "\",\"path\":\"" +
           jsonEscape(track.path) + "\"}";
}

std::string tracksJson(const std::vector<Track>& tracks)
{
    std::string out = "[";
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (i) out += ',';
        out += trackJson(tracks[i]);
    }
    out += ']';
    return out;
}

const char* stateName(PlaybackState state)
{
    switch (state) {
    case PlaybackState::Playing: return api::kStatePlaying;
    case PlaybackState::Paused: return api::kStatePaused;
    default: return api::kStateStopped;
    }
}

// The smallest JSON field readers that can carry the flat command objects in
// nyx_api.h. Not a general parser, and not meant to become one: commands are
// always flat objects written by a host that shares this header.

bool findKey(const std::string& line, const char* key, std::size_t* valuePos)
{
    const std::string needle = std::string("\"") + key + "\"";
    std::size_t pos = line.find(needle);
    if (pos == std::string::npos) return false;
    pos = line.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) ++pos;
    *valuePos = pos;
    return true;
}

bool readString(const std::string& line, const char* key, std::string* out)
{
    std::size_t pos = 0;
    if (!findKey(line, key, &pos) || pos >= line.size() || line[pos] != '"') return false;
    ++pos;
    std::string value;
    while (pos < line.size() && line[pos] != '"') {
        char c = line[pos++];
        if (c != '\\' || pos >= line.size()) {
            value += c;
            continue;
        }
        const char esc = line[pos++];
        switch (esc) {
        case 'n': value += '\n'; break;
        case 'r': value += '\r'; break;
        case 't': value += '\t'; break;
        case 'b': value += '\b'; break;
        case 'f': value += '\f'; break;
        case 'u': {
            if (pos + 4 <= line.size()) {
                unsigned code = 0;
                for (int i = 0; i < 4; ++i) {
                    const char h = line[pos + i];
                    code <<= 4;
                    if (h >= '0' && h <= '9') code |= static_cast<unsigned>(h - '0');
                    else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned>(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned>(h - 'A' + 10);
                }
                pos += 4;
                if (code < 0x80) {
                    value += static_cast<char>(code);
                } else if (code < 0x800) {
                    value += static_cast<char>(0xC0 | (code >> 6));
                    value += static_cast<char>(0x80 | (code & 0x3F));
                } else {
                    value += static_cast<char>(0xE0 | (code >> 12));
                    value += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                    value += static_cast<char>(0x80 | (code & 0x3F));
                }
            }
            break;
        }
        default: value += esc; break;  // covers the quote and backslash escapes
        }
    }
    *out = std::move(value);
    return true;
}

bool readNumber(const std::string& line, const char* key, double* out)
{
    std::size_t pos = 0;
    if (!findKey(line, key, &pos)) return false;
    if (pos >= line.size() || (line[pos] != '-' && (line[pos] < '0' || line[pos] > '9'))) return false;
    const char* begin = line.c_str() + pos;
    char* end = nullptr;
    const double value = std::strtod(begin, &end);
    if (end == begin) return false;
    *out = value;
    return true;
}

}  // namespace

int main(int argc, char** argv)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    std::string musicFolder = defaultMusicFolder();
    std::string pipePath = std::string("\\\\.\\pipe\\") + api::kPipeName;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--music" && i + 1 < argc) {
            musicFolder = argv[++i];
        } else if (arg == "--pipe" && i + 1 < argc) {
            pipePath = argv[++i];
        } else if (arg == "--help" || arg == "-h") {
            std::printf("usage: nyx-core [--music <folder>] [--pipe <path>]\n");
            return 0;
        }
    }

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    Player player;
    std::string error;
    if (!player.init(&error)) {
        std::fprintf(stderr, "nyx-core: audio device unavailable: %s\n", error.c_str());
        return 1;
    }
    player.scanFolder(musicFolder);

    std::printf("nyx-core 0.3.0 (contract %u.%u) - %zu tracks from %s\n", api::kContractMajor,
                api::kContractMinor, player.library().size(), musicFolder.c_str());
    std::fflush(stdout);

    std::mutex commandMutex;
    std::deque<std::string> commandQueue;
    std::atomic<bool> attached{false};

    PipeServer pipe;
    pipe.start(
        pipePath,
        [&](std::string line) {
            std::lock_guard<std::mutex> lock(commandMutex);
            commandQueue.push_back(std::move(line));
        },
        [&]() { attached = true; });

    const auto sendState = [&]() {
        const Track* track = player.currentTrack();
        char head[768];
        std::snprintf(head, sizeof(head),
                      "{\"t\":\"%s\",\"state\":\"%s\",\"positionMs\":%lld,\"durationMs\":%lld,"
                      "\"volume\":%.3f,\"muted\":%s,\"queueIndex\":%d,\"queueCount\":%zu,"
                      "\"repeat\":\"%s\",\"shuffle\":%s,\"sleep\":%d,\"sleepRemainingMs\":%lld,"
                      "\"eqEnabled\":%s,\"eqPreset\":\"%s\",\"eqPreamp\":%.2f,\"eqBalance\":%.3f,"
                      "\"eqBands\":[",
                      api::kMsgState, stateName(player.state()),
                      static_cast<long long>(player.positionMs()),
                      static_cast<long long>(player.durationMs()), player.volume(),
                      player.muted() ? "true" : "false", player.queueIndex(), player.queue().size(),
                      player.repeatModeName(), player.shuffle() ? "true" : "false",
                      player.sleepMinutes(), static_cast<long long>(player.sleepRemainingMs()),
                      player.equalizerEnabled() ? "true" : "false", player.equalizerPresetName(),
                      player.equalizerPreamp(), player.equalizerBalance());
        std::string line = head;
        const auto& bands = player.equalizerBands();
        char buf[32];
        for (int i = 0; i < kEqBandCount; ++i) {
            if (i) line += ',';
            std::snprintf(buf, sizeof(buf), "%.2f", bands[i]);
            line += buf;
        }
        line += "],\"track\":";
        line += track ? trackJson(*track) : "null";
        line += "}";
        pipe.send(line);
    };
    const auto sendQueue = [&]() {
        char head[96];
        std::snprintf(head, sizeof(head), "{\"t\":\"%s\",\"index\":%d,\"items\":", api::kMsgQueue,
                      player.queueIndex());
        pipe.send(std::string(head) + tracksJson(player.queue()) + "}");
    };
    const auto sendLibrary = [&]() {
        pipe.send("{\"t\":\"" + std::string(api::kMsgLibrary) + "\",\"folder\":\"" +
                  jsonEscape(player.folder()) + "\",\"items\":" + tracksJson(player.library()) + "}");
    };
    const auto sendAnalysis = [&]() {
        AnalysisFrame frame;
        player.analysisSnapshot(&frame);
        std::string line = "{\"t\":\"" + std::string(api::kMsgAnalysis) + "\",\"spectrum\":[";
        char buf[32];
        for (int i = 0; i < kAnalysisBandCount; ++i) {
            if (i) line += ',';
            std::snprintf(buf, sizeof(buf), "%.3f", frame.spectrum[static_cast<std::size_t>(i)]);
            line += buf;
        }
        line += "],\"level\":";
        std::snprintf(buf, sizeof(buf), "%.3f", frame.level);
        line += buf;
        line += frame.beat ? ",\"beat\":true,\"waveform\":[" : ",\"beat\":false,\"waveform\":[";
        for (int i = 0; i < kWaveformPoints; ++i) {
            if (i) line += ',';
            std::snprintf(buf, sizeof(buf), "%.3f", frame.waveform[static_cast<std::size_t>(i)]);
            line += buf;
        }
        line += "]}";
        pipe.send(line);
    };

    std::uint64_t lastQueueRevision = 0;
    std::uint64_t lastLibraryRevision = 0;
    auto lastStateSent = Clock::now() - std::chrono::seconds(1);
    auto lastAnalysisSent = Clock::now() - std::chrono::seconds(1);
    PlaybackState lastLoggedState = player.state();
    bool logPending = true;

    const auto handleCommand = [&](const std::string& line) {
        std::string name;
        if (!readString(line, "name", &name)) return;
        double value = 0.0;
        const bool hasValue = readNumber(line, "value", &value);

        if (name == api::cmd::kTransportPlay) {
            player.play();
        } else if (name == api::cmd::kTransportPause) {
            player.pause();
        } else if (name == api::cmd::kTransportToggle) {
            player.toggle();
        } else if (name == api::cmd::kTransportStop) {
            player.stop();
        } else if (name == api::cmd::kTransportNext) {
            player.next();
        } else if (name == api::cmd::kTransportPrev) {
            player.previous();
        } else if (name == api::cmd::kSeekTo && hasValue) {
            player.seekTo(static_cast<std::int64_t>(std::llround(value)));
        } else if (name == api::cmd::kSeekBy && hasValue) {
            player.seekBy(static_cast<std::int64_t>(std::llround(value)));
        } else if (name == api::cmd::kVolumeSet && hasValue) {
            player.setVolume(static_cast<float>(value));
        } else if (name == api::cmd::kVolumeMute && hasValue) {
            player.setMuted(value != 0.0);
        } else if (name == api::cmd::kQueuePlayIndex && hasValue) {
            player.playIndex(static_cast<int>(value));
        } else if (name == api::cmd::kQueueCycleRepeat) {
            player.cycleRepeat();
        } else if (name == api::cmd::kQueueToggleShuffle) {
            player.toggleShuffle();
        } else if (name == api::cmd::kQueueRemove && hasValue) {
            player.removeFromQueue(static_cast<int>(std::llround(value)));
        } else if (name == api::cmd::kTransportSleep) {
            player.cycleSleep();
        } else if (name == api::cmd::kEqualizerToggle) {
            player.toggleEqualizer();
        } else if (name == api::cmd::kEqualizerSetBand && hasValue) {
            double band = 0.0;
            if (readNumber(line, "band", &band))
                player.setEqualizerBand(static_cast<int>(std::llround(band)),
                                        static_cast<float>(value));
        } else if (name == api::cmd::kEqualizerSetPreamp && hasValue) {
            player.setEqualizerPreamp(static_cast<float>(value));
        } else if (name == api::cmd::kEqualizerSetBalance && hasValue) {
            player.setEqualizerBalance(static_cast<float>(value));
        } else if (name == api::cmd::kEqualizerNextPreset) {
            player.nextEqualizerPreset();
        } else if (name == api::cmd::kEqualizerPrevPreset) {
            player.previousEqualizerPreset();
        } else if (name == api::cmd::kEqualizerReset) {
            player.resetEqualizer();
        } else if (name == api::cmd::kLibraryScan) {
            std::string folder;
            if (readString(line, "path", &folder) || readString(line, "text", &folder)) {
                player.scanFolder(folder);
            }
        } else if (name == api::cmd::kLibraryRefresh) {
            player.scanFolder(player.folder());
        } else {
            std::fprintf(stderr, "nyx-core: unknown command %s\n", name.c_str());
        }
    };

    while (!g_quit) {
        if (attached.exchange(false)) {
            std::printf("[core] host attached\n");
            std::fflush(stdout);
            char hello[160];
            std::snprintf(hello, sizeof(hello), "{\"t\":\"%s\",\"contract\":\"%u.%u\",\"core\":\"0.3.0\"}",
                          api::kMsgHello, api::kContractMajor, api::kContractMinor);
            pipe.send(hello);
            // Force a full snapshot for the newly attached host.
            lastLibraryRevision = 0;
            lastQueueRevision = 0;
            lastStateSent = Clock::now() - std::chrono::seconds(1);
            lastAnalysisSent = Clock::now() - std::chrono::seconds(1);
        }

        std::deque<std::string> batch;
        {
            std::lock_guard<std::mutex> lock(commandMutex);
            batch.swap(commandQueue);
        }
        for (const std::string& line : batch) handleCommand(line);

        player.tick();

        if (player.state() != lastLoggedState || logPending) {
            const Track* track = player.currentTrack();
            std::printf("[core] %s%s%s\n", stateName(player.state()), track ? " - " : "",
                        track ? track->title.c_str() : "");
            std::fflush(stdout);
            lastLoggedState = player.state();
            logPending = false;
        }

        const auto now = Clock::now();
        if (!batch.empty() || now - lastStateSent >= std::chrono::milliseconds(100)) {
            sendState();
            lastStateSent = now;
        }
        if (now - lastAnalysisSent >= std::chrono::milliseconds(40)) {
            sendAnalysis();
            lastAnalysisSent = now;
        }
        if (player.libraryRevision() != lastLibraryRevision) {
            sendLibrary();
            lastLibraryRevision = player.libraryRevision();
        }
        if (player.queueRevision() != lastQueueRevision) {
            sendQueue();
            lastQueueRevision = player.queueRevision();
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    pipe.stop();
    player.shutdown();
    return 0;
}
