#include "themecatalog.h"

#include "nyx_api.h"
#include "nyx_theme.h"

#include <QJsonArray>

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
    return CommandArg{name, kind, required, false, 0.0, 0.0, {}};
}

CommandArg boundedArg(const QString& name, double min, double max)
{
    return CommandArg{name, ValueKind::Number, true, true, min, max, {}};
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
    transport.name = QStringLiteral("transport");
    transport.fields = {
        field(QStringLiteral("state"), ValueKind::Enum,
              QStringLiteral("player.playbackState")),
        field(QStringLiteral("track.id"), ValueKind::Number,
              QStringLiteral("player.trackId")),
        field(QStringLiteral("track.title"), ValueKind::String,
              QStringLiteral("(player.hasTrack ? player.title : \"\")")),
        field(QStringLiteral("track.artist"), ValueKind::String,
              QStringLiteral("(player.hasTrack ? player.artist : \"\")")),
        field(QStringLiteral("track.album"), ValueKind::String,
              QStringLiteral("(player.hasTrack ? player.album : \"\")")),
        field(QStringLiteral("track.durationMs"), ValueKind::Number,
              QStringLiteral("player.durationMs")),
        field(QStringLiteral("positionMs"), ValueKind::Number,
              QStringLiteral("player.positionMs")),
        field(QStringLiteral("durationMs"), ValueKind::Number,
              QStringLiteral("player.durationMs")),
        field(QStringLiteral("sleep"), ValueKind::Number,
              QStringLiteral("player.sleepMinutes"), true,
              QStringLiteral("sleep timer preset in minutes; 0 when off")),
        field(QStringLiteral("sleepRemainingMs"), ValueKind::Number,
              QStringLiteral("player.sleepRemainingMs"), true,
              QStringLiteral("time left on the sleep timer in ms; 0 when off")),
        field(QStringLiteral("replayGain"), ValueKind::Bool,
              QStringLiteral("player.replayGain"), true,
              QStringLiteral("ReplayGain tag compensation is on")),
    };
    transport.commands = {
        command(QStringLiteral("play")),
        command(QStringLiteral("pause")),
        command(QStringLiteral("toggle")),
        command(QStringLiteral("stop")),
        command(QStringLiteral("next")),
        command(QStringLiteral("previous")),
        command(QStringLiteral("cycleSleep")),
        command(QStringLiteral("toggleReplayGain")),
    };
    list.append(transport);

    ComponentInfo queue;
    queue.name = QStringLiteral("queue");
    queue.fields = {
        field(QStringLiteral("items"), ValueKind::List,
              QStringLiteral("player.queue")),
        field(QStringLiteral("trackIds"), ValueKind::List,
              QStringLiteral("player.queue.map(function(t) { return t.id })")),
        field(QStringLiteral("currentIndex"), ValueKind::Number,
              QStringLiteral("player.queueIndex")),
        field(QStringLiteral("count"), ValueKind::Number,
              QStringLiteral("player.queue.length")),
        field(QStringLiteral("repeat"), ValueKind::Enum,
              QStringLiteral("player.repeatMode"), true,
              QStringLiteral("off, all or one")),
        field(QStringLiteral("shuffle"), ValueKind::Bool,
              QStringLiteral("player.shuffle")),
    };
    queue.commands = {
        command(QStringLiteral("jump"), {arg(QStringLiteral("index"), ValueKind::Number)}),
        command(QStringLiteral("cycleRepeat")),
        command(QStringLiteral("toggleShuffle")),
        command(QStringLiteral("dequeue"), {arg(QStringLiteral("index"), ValueKind::Number)}),
        command(QStringLiteral("enqueue"),
                {arg(QStringLiteral("trackId"), ValueKind::Number)}),
        command(QStringLiteral("reorder"),
                {arg(QStringLiteral("from"), ValueKind::Number),
                 arg(QStringLiteral("to"), ValueKind::Number)}),
    };
    list.append(queue);

    ComponentInfo volume;
    volume.name = QStringLiteral("volume");
    volume.fields = {
        field(QStringLiteral("level"), ValueKind::Number,
              QStringLiteral("player.volume")),
        field(QStringLiteral("muted"), ValueKind::Bool,
              QStringLiteral("player.muted")),
    };
    volume.commands = {
        command(QStringLiteral("setLevel"), {boundedArg(QStringLiteral("level"), 0.0, 1.0)}),
        command(QStringLiteral("setMuted"), {arg(QStringLiteral("muted"), ValueKind::Bool)}),
    };
    list.append(volume);

    ComponentInfo equalizer;
    equalizer.name = QStringLiteral("equalizer");
    equalizer.fields = {
        field(QStringLiteral("enabled"), ValueKind::Bool,
              QStringLiteral("player.eqEnabled")),
        field(QStringLiteral("preset"), ValueKind::Enum,
              QStringLiteral("player.eqPreset"), true,
              QStringLiteral("Flat, Rock, Pop, ..., Custom")),
        field(QStringLiteral("preamp"), ValueKind::Number,
              QStringLiteral("player.eqPreamp"), true,
              QStringLiteral("dB, -12..12")),
        field(QStringLiteral("balance"), ValueKind::Number,
              QStringLiteral("player.eqBalance"), true,
              QStringLiteral("-1 (left) .. 0 (centre) .. 1 (right)")),
        field(QStringLiteral("bands"), ValueKind::List,
              QStringLiteral("player.eqBands"), true,
              QStringLiteral("ten band gains in dB: 31, 62, 125, 250, 500, 1k, 2k, 4k, 8k, 16k Hz; bind an element with \"index\"")),
    };
    equalizer.commands = {
        command(QStringLiteral("toggle")),
        command(QStringLiteral("setBand"),
                {boundedArg(QStringLiteral("band"), 0.0, 9.0),
                 boundedArg(QStringLiteral("value"), -12.0, 12.0)}),
        command(QStringLiteral("setPreamp"),
                {boundedArg(QStringLiteral("value"), -12.0, 12.0)}),
        command(QStringLiteral("setBalance"),
                {boundedArg(QStringLiteral("value"), -1.0, 1.0)}),
        command(QStringLiteral("nextPreset")),
        command(QStringLiteral("previousPreset")),
        command(QStringLiteral("reset")),
    };
    list.append(equalizer);

    ComponentInfo seek;
    seek.name = QStringLiteral("seek");
    seek.fields = {
        field(QStringLiteral("bufferedMs"), ValueKind::Number,
              QStringLiteral("player.durationMs"), true,
              QStringLiteral("local files are fully buffered")),
        field(QStringLiteral("seekableRange"), ValueKind::Number,
              QStringLiteral("player.durationMs"), true,
              QStringLiteral("length in ms of the seekable range, which starts at 0")),
    };
    seek.commands = {
        command(QStringLiteral("seekTo"), {arg(QStringLiteral("positionMs"), ValueKind::Number)}),
        command(QStringLiteral("seekBy"), {arg(QStringLiteral("deltaMs"), ValueKind::Number)}),
    };
    list.append(seek);

    ComponentInfo library;
    library.name = QStringLiteral("library");
    library.fields = {
        field(QStringLiteral("folder"), ValueKind::String,
              QStringLiteral("player.libraryFolder")),
        field(QStringLiteral("tracks"), ValueKind::List,
              QStringLiteral("player.library"), true,
              QStringLiteral("tracks matching \"query\" (the whole library when empty)")),
        field(QStringLiteral("count"), ValueKind::Number,
              QStringLiteral("player.library.length")),
        field(QStringLiteral("artists"), ValueKind::List,
              QStringLiteral("player.library.map(function(t) { return t.artist })"
                              ".filter(function(a, i, all) { return a.length > 0 && all.indexOf(a) === i })")),
        field(QStringLiteral("albums"), ValueKind::List,
              QStringLiteral("player.library.map(function(t) { return t.album })"
                              ".filter(function(a, i, all) { return a.length > 0 && all.indexOf(a) === i })")),
        field(QStringLiteral("query"), ValueKind::String,
              QStringLiteral("player.libraryQuery"), true,
              QStringLiteral("search text filtering tracks, artists, albums and count")),
        field(QStringLiteral("selection"), ValueKind::Number,
              QStringLiteral("player.librarySelection"), true,
              QStringLiteral("row index into the current results; -1 when none")),
    };
    library.commands = {
        command(QStringLiteral("refresh")),
        command(QStringLiteral("search"),
                {arg(QStringLiteral("query"), ValueKind::String)}),
        command(QStringLiteral("select"),
                {arg(QStringLiteral("index"), ValueKind::Number)}),
    };
    list.append(library);

    ComponentInfo playlists;
    playlists.name = QStringLiteral("playlists");
    playlists.fields = {
        field(QStringLiteral("playlists"), ValueKind::List,
              QStringLiteral("player.playlists"), true,
              QStringLiteral("[{name, trackIds, count}]")),
        field(QStringLiteral("items"), ValueKind::List,
              QStringLiteral("player.playlists"), true,
              QStringLiteral("alias of \"playlists\"")),
        field(QStringLiteral("activePlaylist"), ValueKind::Object,
              QStringLiteral("player.activePlaylist"), true,
              QStringLiteral("{index, name, count, trackIds}; index -1 when none is active")),
    };
    playlists.commands = {
        command(QStringLiteral("create"),
                {arg(QStringLiteral("name"), ValueKind::String)}),
        command(QStringLiteral("add"),
                {arg(QStringLiteral("trackId"), ValueKind::Number)}),
        command(QStringLiteral("remove"),
                {arg(QStringLiteral("index"), ValueKind::Number)}),
        command(QStringLiteral("reorder"),
                {arg(QStringLiteral("from"), ValueKind::Number),
                 arg(QStringLiteral("to"), ValueKind::Number)}),
        command(QStringLiteral("activate"),
                {arg(QStringLiteral("index"), ValueKind::Number)}),
        command(QStringLiteral("play"),
                {arg(QStringLiteral("index"), ValueKind::Number)}),
        command(QStringLiteral("delete"),
                {arg(QStringLiteral("index"), ValueKind::Number)}),
    };
    list.append(playlists);

    ComponentInfo audio;
    audio.name = QStringLiteral("audio");
    audio.fields = {
        field(QStringLiteral("output"), ValueKind::String,
              QStringLiteral("player.audioOutput"), true,
              QStringLiteral("current output device name")),
        field(QStringLiteral("devices"), ValueKind::List,
              QStringLiteral("player.audioDevices"), true,
              QStringLiteral("names of the available output devices")),
    };
    audio.commands = {
        command(QStringLiteral("select"),
                {arg(QStringLiteral("name"), ValueKind::String)}),
    };
    list.append(audio);

    ComponentInfo analysis;
    analysis.name = QStringLiteral("analysis");
    analysis.fields = {
        field(QStringLiteral("spectrum"), ValueKind::List,
              QStringLiteral("player.spectrum"), true,
              QStringLiteral("16 log-spaced bands (30 Hz to 16 kHz), each 0..1")),
        field(QStringLiteral("level"), ValueKind::Number,
              QStringLiteral("player.audioLevel"), true,
              QStringLiteral("overall output level, 0..1")),
        field(QStringLiteral("beat"), ValueKind::Bool,
              QStringLiteral("player.beat"), true,
              QStringLiteral("short pulse on detected beats")),
        field(QStringLiteral("waveform"), ValueKind::List,
              QStringLiteral("player.waveform"), true,
              QStringLiteral("48 signed waveform points, -1..1")),
    };
    list.append(analysis);

    ComponentInfo source;
    source.name = QStringLiteral("source");
    source.fields = {
        field(QStringLiteral("provider"), ValueKind::String, quote("local")),
        field(QStringLiteral("kind"), ValueKind::String, quote("local")),
        field(QStringLiteral("capabilities.analysis"), ValueKind::Bool, QStringLiteral("true")),
        field(QStringLiteral("capabilities.seek"), ValueKind::Bool, QStringLiteral("true")),
        field(QStringLiteral("capabilities.metadata"), ValueKind::Bool, QStringLiteral("true")),
        field(QStringLiteral("capabilities.stream"), ValueKind::Bool, QStringLiteral("false")),
        field(QStringLiteral("error"), ValueKind::String, quote("")),
    };
    list.append(source);

    ComponentInfo window;
    window.name = QStringLiteral("window");
    window.fields = {
        field(QStringLiteral("width"), ValueKind::Number, QStringLiteral("nyx.windowWidth")),
        field(QStringLiteral("height"), ValueKind::Number, QStringLiteral("nyx.windowHeight")),
        field(QStringLiteral("focused"), ValueKind::Bool, QStringLiteral("nyx.windowFocused")),
        field(QStringLiteral("alwaysOnTop"), ValueKind::Bool, QStringLiteral("nyx.windowAlwaysOnTop")),
        field(QStringLiteral("opacity"), ValueKind::Number, QStringLiteral("nyx.windowOpacity"), true,
              QStringLiteral("window opacity, 0.2..1.0")),
    };
    window.commands = {
        command(QStringLiteral("close")),
        command(QStringLiteral("minimize")),
        command(QStringLiteral("toggleAlwaysOnTop")),
        command(QStringLiteral("move")),
        command(QStringLiteral("resize"),
                {boundedArg(QStringLiteral("width"), 200.0, 8192.0),
                 boundedArg(QStringLiteral("height"), 150.0, 8192.0)}),
        command(QStringLiteral("setOpacity"),
                {boundedArg(QStringLiteral("value"), 0.2, 1.0)}),
        command(QStringLiteral("openPicker"), {}),
        command(QStringLiteral("switchToWidget"), {}),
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

QJsonObject catalogueJson()
{
    QJsonObject root;
    root.insert(QStringLiteral("themeApi"),
                QStringLiteral("%1.%2").arg(theme_api::kApiMajor).arg(theme_api::kApiMinor));
    root.insert(QStringLiteral("contract"),
                QStringLiteral("%1.%2").arg(api::kContractMajor).arg(api::kContractMinor));
    root.insert(QStringLiteral("tier"), QString::fromLatin1(theme_api::kTierStandard));

    QJsonArray componentList;
    for (const ComponentInfo& component : components()) {
        QJsonObject comp;
        comp.insert(QStringLiteral("name"), component.name);
        comp.insert(QStringLiteral("available"), component.available);
        if (!component.note.isEmpty()) comp.insert(QStringLiteral("note"), component.note);

        QJsonArray fields;
        for (const FieldInfo& entry : component.fields) {
            QJsonObject f;
            f.insert(QStringLiteral("name"), entry.name);
            f.insert(QStringLiteral("kind"), valueKindName(entry.kind));
            f.insert(QStringLiteral("supported"), entry.supported);
            if (!entry.note.isEmpty()) f.insert(QStringLiteral("note"), entry.note);
            fields.append(f);
        }
        comp.insert(QStringLiteral("fields"), fields);

        QJsonArray commands;
        for (const CommandInfo& entry : component.commands) {
            QJsonObject c;
            c.insert(QStringLiteral("name"), component.name + QLatin1Char('.') + entry.name);
            c.insert(QStringLiteral("supported"), entry.supported);
            if (!entry.note.isEmpty()) c.insert(QStringLiteral("note"), entry.note);
            QJsonArray args;
            for (const CommandArg& ca : entry.args) {
                QJsonObject a;
                a.insert(QStringLiteral("name"), ca.name);
                a.insert(QStringLiteral("kind"), valueKindName(ca.kind));
                a.insert(QStringLiteral("required"), ca.required);
                if (ca.bounded) {
                    a.insert(QStringLiteral("min"), ca.min);
                    a.insert(QStringLiteral("max"), ca.max);
                }
                if (!ca.values.isEmpty())
                    a.insert(QStringLiteral("values"), QJsonArray::fromStringList(ca.values));
                args.append(a);
            }
            c.insert(QStringLiteral("args"), args);
            commands.append(c);
        }
        comp.insert(QStringLiteral("commands"), commands);
        componentList.append(comp);
    }
    root.insert(QStringLiteral("components"), componentList);

    QJsonArray slotList;
    for (const SlotInfo& slot : slotTable()) {
        QJsonObject s;
        s.insert(QStringLiteral("name"), slot.name);
        s.insert(QStringLiteral("dockWeight"), slot.dockWeight);
        slotList.append(s);
    }
    root.insert(QStringLiteral("slots"), slotList);
    return root;
}

}  // namespace nyx::theme
