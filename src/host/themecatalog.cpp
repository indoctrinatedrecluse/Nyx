#include "themecatalog.h"

#include "nyx_theme.h"

namespace nyx::theme {

namespace {

FieldInfo field(const QString& name, ValueKind kind, const QString& expr,
                bool supported = true, const QString& note = QString())
{
    return FieldInfo{name, kind, supported, expr, note};
}

FieldInfo unsupportedField(const QString& name, ValueKind kind, const QString& note)
{
    return FieldInfo{name, kind, false, QString(), note};
}

CommandArg arg(const QString& name, ValueKind kind, bool required = true)
{
    return CommandArg{name, kind, required};
}

CommandInfo command(const QString& name, QList<CommandArg> args = {})
{
    return CommandInfo{name, true, QString(), std::move(args)};
}

CommandInfo unsupportedCommand(const QString& name, const QString& note,
                               QList<CommandArg> args = {})
{
    return CommandInfo{name, false, note, std::move(args)};
}

QString quote(const char* literal)
{
    return QStringLiteral("\"%1\"").arg(QString::fromLatin1(literal));
}

const QString kNotYet = QStringLiteral("not yet implemented by this core");

QList<ComponentInfo> buildComponents()
{
    QList<ComponentInfo> list;

    ComponentInfo transport;
    transport.name = QString::fromLatin1("transport");
    transport.fields = {
        field(QString::fromLatin1("state"), ValueKind::Enum,
              QString::fromLatin1("player.playbackState")),
        field(QString::fromLatin1("track.id"), ValueKind::Number,
              QString::fromLatin1("player.trackId")),
        field(QString::fromLatin1("track.title"), ValueKind::String,
              QString::fromLatin1("(player.hasTrack ? player.title : \"\")")),
        field(QString::fromLatin1("track.artist"), ValueKind::String,
              QString::fromLatin1("(player.hasTrack ? player.artist : \"\")")),
        field(QString::fromLatin1("track.album"), ValueKind::String,
              QString::fromLatin1("(player.hasTrack ? player.album : \"\")")),
        field(QString::fromLatin1("track.durationMs"), ValueKind::Number,
              QString::fromLatin1("player.durationMs")),
        field(QString::fromLatin1("positionMs"), ValueKind::Number,
              QString::fromLatin1("player.positionMs")),
        field(QString::fromLatin1("durationMs"), ValueKind::Number,
              QString::fromLatin1("player.durationMs")),
        field(QString::fromLatin1("sleep"), ValueKind::Number,
              QString::fromLatin1("player.sleepMinutes"), true,
              QStringLiteral("sleep timer preset in minutes; 0 when off")),
        field(QString::fromLatin1("sleepRemainingMs"), ValueKind::Number,
              QString::fromLatin1("player.sleepRemainingMs"), true,
              QStringLiteral("time left on the sleep timer in ms; 0 when off")),
    };
    transport.commands = {
        command(QString::fromLatin1("play")),
        command(QString::fromLatin1("pause")),
        command(QString::fromLatin1("toggle")),
        command(QString::fromLatin1("stop")),
        command(QString::fromLatin1("next")),
        command(QString::fromLatin1("previous")),
        command(QString::fromLatin1("cycleSleep")),
    };
    list.append(transport);

    ComponentInfo queue;
    queue.name = QString::fromLatin1("queue");
    queue.fields = {
        field(QString::fromLatin1("items"), ValueKind::List,
              QString::fromLatin1("player.queue")),
        field(QString::fromLatin1("trackIds"), ValueKind::List,
              QString::fromLatin1("player.queue.map(function(t) { return t.id })")),
        field(QString::fromLatin1("currentIndex"), ValueKind::Number,
              QString::fromLatin1("player.queueIndex")),
        field(QString::fromLatin1("count"), ValueKind::Number,
              QString::fromLatin1("player.queue.length")),
        field(QString::fromLatin1("repeat"), ValueKind::Enum,
              QString::fromLatin1("player.repeatMode"), true,
              QStringLiteral("off, all or one")),
        field(QString::fromLatin1("shuffle"), ValueKind::Bool,
              QString::fromLatin1("player.shuffle")),
    };
    queue.commands = {
        command(QString::fromLatin1("jump"), {arg(QString::fromLatin1("index"), ValueKind::Number)}),
        command(QString::fromLatin1("cycleRepeat")),
        command(QString::fromLatin1("toggleShuffle")),
        command(QString::fromLatin1("dequeue"), {arg(QString::fromLatin1("index"), ValueKind::Number)}),
        unsupportedCommand(QString::fromLatin1("enqueue"), kNotYet,
                           {arg(QString::fromLatin1("trackId"), ValueKind::Number)}),
        unsupportedCommand(QString::fromLatin1("reorder"), kNotYet,
                           {arg(QString::fromLatin1("from"), ValueKind::Number),
                            arg(QString::fromLatin1("to"), ValueKind::Number)}),
    };
    list.append(queue);

    ComponentInfo volume;
    volume.name = QString::fromLatin1("volume");
    volume.fields = {
        field(QString::fromLatin1("level"), ValueKind::Number,
              QString::fromLatin1("player.volume")),
        field(QString::fromLatin1("muted"), ValueKind::Bool,
              QString::fromLatin1("player.muted")),
    };
    volume.commands = {
        command(QString::fromLatin1("setLevel"), {arg(QString::fromLatin1("level"), ValueKind::Number)}),
        command(QString::fromLatin1("setMuted"), {arg(QString::fromLatin1("muted"), ValueKind::Bool)}),
    };
    list.append(volume);

    ComponentInfo equalizer;
    equalizer.name = QString::fromLatin1("equalizer");
    equalizer.fields = {
        field(QString::fromLatin1("enabled"), ValueKind::Bool,
              QString::fromLatin1("player.eqEnabled")),
        field(QString::fromLatin1("preset"), ValueKind::Enum,
              QString::fromLatin1("player.eqPreset"), true,
              QStringLiteral("Flat, Rock, Pop, ..., Custom")),
        field(QString::fromLatin1("preamp"), ValueKind::Number,
              QString::fromLatin1("player.eqPreamp"), true,
              QStringLiteral("dB, -12..12")),
        field(QString::fromLatin1("balance"), ValueKind::Number,
              QString::fromLatin1("player.eqBalance"), true,
              QStringLiteral("-1 (left) .. 0 (centre) .. 1 (right)")),
        field(QString::fromLatin1("bands"), ValueKind::List,
              QString::fromLatin1("player.eqBands"), true,
              QStringLiteral("ten band gains in dB: 31, 62, 125, 250, 500, 1k, 2k, 4k, 8k, 16k Hz; bind an element with \"index\"")),
    };
    equalizer.commands = {
        command(QString::fromLatin1("toggle")),
        command(QString::fromLatin1("setBand"),
                {arg(QString::fromLatin1("band"), ValueKind::Number),
                 arg(QString::fromLatin1("value"), ValueKind::Number)}),
        command(QString::fromLatin1("setPreamp"), {arg(QString::fromLatin1("value"), ValueKind::Number)}),
        command(QString::fromLatin1("setBalance"), {arg(QString::fromLatin1("value"), ValueKind::Number)}),
        command(QString::fromLatin1("nextPreset")),
        command(QString::fromLatin1("previousPreset")),
        command(QString::fromLatin1("reset")),
    };
    list.append(equalizer);

    ComponentInfo seek;
    seek.name = QString::fromLatin1("seek");
    seek.fields = {
        field(QString::fromLatin1("bufferedMs"), ValueKind::Number,
              QString::fromLatin1("player.durationMs"), true,
              QStringLiteral("local files are fully buffered")),
        field(QString::fromLatin1("seekableRange"), ValueKind::Number,
              QString::fromLatin1("player.durationMs"), true,
              QStringLiteral("length in ms of the seekable range, which starts at 0")),
    };
    seek.commands = {
        command(QString::fromLatin1("seekTo"), {arg(QString::fromLatin1("positionMs"), ValueKind::Number)}),
        command(QString::fromLatin1("seekBy"), {arg(QString::fromLatin1("deltaMs"), ValueKind::Number)}),
    };
    list.append(seek);

    ComponentInfo library;
    library.name = QString::fromLatin1("library");
    library.fields = {
        field(QString::fromLatin1("folder"), ValueKind::String,
              QString::fromLatin1("player.libraryFolder")),
        field(QString::fromLatin1("tracks"), ValueKind::List,
              QString::fromLatin1("player.library")),
        field(QString::fromLatin1("count"), ValueKind::Number,
              QString::fromLatin1("player.library.length")),
        field(QString::fromLatin1("artists"), ValueKind::List,
              QString::fromLatin1("player.library.map(function(t) { return t.artist })"
                                  ".filter(function(a, i, all) { return a.length > 0 && all.indexOf(a) === i })")),
        field(QString::fromLatin1("albums"), ValueKind::List,
              QString::fromLatin1("player.library.map(function(t) { return t.album })"
                                  ".filter(function(a, i, all) { return a.length > 0 && all.indexOf(a) === i })")),
        unsupportedField(QString::fromLatin1("query"), ValueKind::String, kNotYet),
        unsupportedField(QString::fromLatin1("selection"), ValueKind::Object, kNotYet),
    };
    library.commands = {
        command(QString::fromLatin1("refresh")),
        unsupportedCommand(QString::fromLatin1("search"), kNotYet,
                           {arg(QString::fromLatin1("query"), ValueKind::String)}),
        unsupportedCommand(QString::fromLatin1("select"), kNotYet,
                           {arg(QString::fromLatin1("index"), ValueKind::Number)}),
    };
    list.append(library);

    ComponentInfo playlists;
    playlists.name = QString::fromLatin1("playlists");
    playlists.available = false;
    playlists.note = kNotYet;
    playlists.fields = {
        field(QString::fromLatin1("playlists"), ValueKind::List, QStringLiteral("[]")),
        field(QString::fromLatin1("items"), ValueKind::List, QStringLiteral("[]")),
        field(QString::fromLatin1("activePlaylist"), ValueKind::Object, QStringLiteral("null")),
    };
    playlists.commands = {
        unsupportedCommand(QString::fromLatin1("create"), kNotYet,
                           {arg(QString::fromLatin1("name"), ValueKind::String)}),
        unsupportedCommand(QString::fromLatin1("add"), kNotYet,
                           {arg(QString::fromLatin1("trackId"), ValueKind::Number)}),
        unsupportedCommand(QString::fromLatin1("remove"), kNotYet,
                           {arg(QString::fromLatin1("index"), ValueKind::Number)}),
        unsupportedCommand(QString::fromLatin1("reorder"), kNotYet,
                           {arg(QString::fromLatin1("from"), ValueKind::Number),
                            arg(QString::fromLatin1("to"), ValueKind::Number)}),
    };
    list.append(playlists);

    ComponentInfo analysis;
    analysis.name = QString::fromLatin1("analysis");
    analysis.fields = {
        field(QString::fromLatin1("spectrum"), ValueKind::List,
              QString::fromLatin1("player.spectrum"), true,
              QStringLiteral("16 log-spaced bands (30 Hz to 16 kHz), each 0..1")),
        field(QString::fromLatin1("level"), ValueKind::Number,
              QString::fromLatin1("player.audioLevel"), true,
              QStringLiteral("overall output level, 0..1")),
        field(QString::fromLatin1("beat"), ValueKind::Bool,
              QString::fromLatin1("player.beat"), true,
              QStringLiteral("short pulse on detected beats")),
        field(QString::fromLatin1("waveform"), ValueKind::List,
              QString::fromLatin1("player.waveform"), true,
              QStringLiteral("48 signed waveform points, -1..1")),
    };
    list.append(analysis);

    ComponentInfo source;
    source.name = QString::fromLatin1("source");
    source.fields = {
        field(QString::fromLatin1("provider"), ValueKind::String, quote("local")),
        field(QString::fromLatin1("kind"), ValueKind::String, quote("local")),
        field(QString::fromLatin1("capabilities.analysis"), ValueKind::Bool, QStringLiteral("true")),
        field(QString::fromLatin1("capabilities.seek"), ValueKind::Bool, QStringLiteral("true")),
        field(QString::fromLatin1("capabilities.metadata"), ValueKind::Bool, QStringLiteral("true")),
        field(QString::fromLatin1("capabilities.stream"), ValueKind::Bool, QStringLiteral("false")),
        field(QString::fromLatin1("error"), ValueKind::String, quote("")),
    };
    source.commands = {
        unsupportedCommand(QString::fromLatin1("switch"), kNotYet,
                           {arg(QString::fromLatin1("provider"), ValueKind::String)}),
        unsupportedCommand(QString::fromLatin1("reauth"), kNotYet),
    };
    list.append(source);

    ComponentInfo window;
    window.name = QString::fromLatin1("window");
    window.fields = {
        field(QString::fromLatin1("width"), ValueKind::Number, QStringLiteral("nyx.windowWidth")),
        field(QString::fromLatin1("height"), ValueKind::Number, QStringLiteral("nyx.windowHeight")),
        field(QString::fromLatin1("focused"), ValueKind::Bool, QStringLiteral("nyx.windowFocused")),
        field(QString::fromLatin1("alwaysOnTop"), ValueKind::Bool, QStringLiteral("nyx.windowAlwaysOnTop")),
        unsupportedField(QString::fromLatin1("opacity"), ValueKind::Number, kNotYet),
    };
    window.commands = {
        command(QString::fromLatin1("close")),
        command(QString::fromLatin1("minimize")),
        command(QString::fromLatin1("toggleAlwaysOnTop")),
        command(QString::fromLatin1("move")),
        unsupportedCommand(QString::fromLatin1("resize"), kNotYet,
                           {arg(QString::fromLatin1("width"), ValueKind::Number),
                            arg(QString::fromLatin1("height"), ValueKind::Number)}),
        unsupportedCommand(QString::fromLatin1("setShape"), kNotYet),
    };
    list.append(window);

    return list;
}

}  // namespace

const QList<ComponentInfo>& components()
{
    static const QList<ComponentInfo> table = buildComponents();
    return table;
}

const QList<SlotInfo>& slotTable()
{
    static const QList<SlotInfo> table = {
        {QString::fromLatin1(theme_api::kSlotTransport), 3},
        {QString::fromLatin1(theme_api::kSlotVolume), 3},
        {QString::fromLatin1(theme_api::kSlotSeek), 4},
        {QString::fromLatin1(theme_api::kSlotQueue), 4},
        {QString::fromLatin1(theme_api::kSlotLibrary), 3},
        {QString::fromLatin1(theme_api::kSlotWindow), 2},
    };
    return table;
}

const ComponentInfo* findComponent(const QString& name)
{
    for (const ComponentInfo& component : components()) {
        if (component.name == name) return &component;
    }
    return nullptr;
}

const FieldInfo* findField(const ComponentInfo& component, const QString& field)
{
    for (const FieldInfo& entry : component.fields) {
        if (entry.name == field) return &entry;
    }
    return nullptr;
}

const CommandInfo* findCommand(const QString& name)
{
    for (const ComponentInfo& component : components()) {
        for (const CommandInfo& entry : component.commands) {
            if (component.name + QLatin1Char('.') + entry.name == name) return &entry;
        }
    }
    return nullptr;
}

QString valueKindName(ValueKind kind)
{
    switch (kind) {
    case ValueKind::Number: return QStringLiteral("number");
    case ValueKind::String: return QStringLiteral("string");
    case ValueKind::Enum: return QStringLiteral("enum");
    case ValueKind::Bool: return QStringLiteral("bool");
    case ValueKind::List: return QStringLiteral("list");
    case ValueKind::Object: return QStringLiteral("object");
    }
    return QStringLiteral("value");
}

QString neutralConstant(ValueKind kind)
{
    switch (kind) {
    case ValueKind::Number: return QStringLiteral("0");
    case ValueKind::String:
    case ValueKind::Enum: return QStringLiteral("\"\"");
    case ValueKind::Bool: return QStringLiteral("false");
    case ValueKind::List: return QStringLiteral("[]");
    case ValueKind::Object: return QStringLiteral("null");
    }
    return QStringLiteral("null");
}

}  // namespace nyx::theme
