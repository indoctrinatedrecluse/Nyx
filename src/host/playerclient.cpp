#include "playerclient.h"

#include "nyx_api.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>

namespace api = nyx::api;

PlayerClient::PlayerClient(QObject* parent)
    : QObject(parent)
{
    connect(&socket_, &QLocalSocket::connected, this, [this]() {
        connected_ = true;
        reconnectTimer_.stop();
        emit connectedChanged();
    });
    connect(&socket_, &QLocalSocket::disconnected, this, &PlayerClient::handleDisconnect);
    connect(&socket_, &QLocalSocket::errorOccurred, this,
            [this](QLocalSocket::LocalSocketError) { handleDisconnect(); });
    connect(&socket_, &QLocalSocket::readyRead, this, &PlayerClient::handleReadyRead);

    reconnectTimer_.setInterval(1000);
    connect(&reconnectTimer_, &QTimer::timeout, this, &PlayerClient::tryConnect);
    reconnectTimer_.start();
    tryConnect();
}

PlayerClient::~PlayerClient()
{
    // Tear the channel down while the object is still alive. If the socket is
    // left connected, its member destructor can crash while the core is still
    // attached on Windows.
    reconnectTimer_.stop();
    socket_.disconnect(this);
    if (socket_.state() != QLocalSocket::UnconnectedState) socket_.abort();
}

void PlayerClient::tryConnect()
{
    if (socket_.state() != QLocalSocket::UnconnectedState) return;
    socket_.connectToServer(QString::fromLatin1(api::kPipeName));
}

void PlayerClient::handleDisconnect()
{
    buffer_.clear();
    if (socket_.state() != QLocalSocket::UnconnectedState) socket_.abort();
    if (connected_) {
        connected_ = false;
        emit connectedChanged();
    }
    if (!reconnectTimer_.isActive()) reconnectTimer_.start();
}

void PlayerClient::handleReadyRead()
{
    buffer_.append(socket_.readAll());
    int newline = 0;
    while ((newline = buffer_.indexOf('\n')) >= 0) {
        const QByteArray line = buffer_.left(newline).trimmed();
        buffer_.remove(0, newline + 1);
        if (!line.isEmpty()) handleLine(line);
    }
}

void PlayerClient::handleLine(const QByteArray& line)
{
    const QJsonDocument document = QJsonDocument::fromJson(line);
    if (!document.isObject()) return;
    const QJsonObject object = document.object();
    const QString type = object.value(QStringLiteral("t")).toString();

    if (type == QLatin1String(api::kMsgHello)) {
        coreVersion_ = object.value(QStringLiteral("core")).toString();
        emit connectedChanged();
        return;
    }

    if (type == QLatin1String(api::kMsgState)) {
        playbackState_ = object.value(QStringLiteral("state")).toString();
        positionMs_ = static_cast<qint64>(object.value(QStringLiteral("positionMs")).toDouble());
        durationMs_ = static_cast<qint64>(object.value(QStringLiteral("durationMs")).toDouble());
        volume_ = object.value(QStringLiteral("volume")).toDouble();
        muted_ = object.value(QStringLiteral("muted")).toBool();
        replayGain_ = object.value(QStringLiteral("replayGain")).toBool(true);
        repeatMode_ = object.value(QStringLiteral("repeat")).toString(QStringLiteral("off"));
        shuffle_ = object.value(QStringLiteral("shuffle")).toBool();
        sleepMinutes_ = object.value(QStringLiteral("sleep")).toInt();
        sleepRemainingMs_ =
            static_cast<qint64>(object.value(QStringLiteral("sleepRemainingMs")).toDouble());
        eqEnabled_ = object.value(QStringLiteral("eqEnabled")).toBool();
        eqPreset_ = object.value(QStringLiteral("eqPreset")).toString(QStringLiteral("Flat"));
        eqPreamp_ = object.value(QStringLiteral("eqPreamp")).toDouble();
        eqBalance_ = object.value(QStringLiteral("eqBalance")).toDouble();
        eqBands_ = object.value(QStringLiteral("eqBands")).toArray().toVariantList();

        const QJsonValue track = object.value(QStringLiteral("track"));
        hasTrack_ = track.isObject();
        if (hasTrack_) {
            const QJsonObject t = track.toObject();
            trackId_ = static_cast<qint64>(t.value(QStringLiteral("id")).toDouble());
            title_ = t.value(QStringLiteral("title")).toString();
            artist_ = t.value(QStringLiteral("artist")).toString();
            album_ = t.value(QStringLiteral("album")).toString();
            trackArt_ = t.value(QStringLiteral("art")).toString();
        } else {
            trackId_ = 0;
            title_.clear();
            artist_.clear();
            album_.clear();
            trackArt_.clear();
        }
        emit stateChanged();
        return;
    }

    if (type == QLatin1String(api::kMsgQueue)) {
        queueIndex_ = object.value(QStringLiteral("index")).toInt(-1);
        queue_ = object.value(QStringLiteral("items")).toArray().toVariantList();
        emit queueChanged();
        return;
    }

    if (type == QLatin1String(api::kMsgLibrary)) {
        libraryFolder_ = object.value(QStringLiteral("folder")).toString();
        library_ = object.value(QStringLiteral("items")).toArray().toVariantList();
        if (librarySelection_ >= library_.size()) librarySelection_ = -1;
        emit libraryChanged();
        return;
    }

    if (type == QLatin1String(api::kMsgPlaylists)) {
        QVariantList lists;
        const QJsonArray items = object.value(QStringLiteral("items")).toArray();
        for (const QJsonValue& value : items) {
            const QJsonObject entry = value.toObject();
            const QVariantList ids = entry.value(QStringLiteral("trackIds")).toArray().toVariantList();
            QVariantMap map;
            map.insert(QStringLiteral("name"), entry.value(QStringLiteral("name")).toString());
            map.insert(QStringLiteral("trackIds"), ids);
            map.insert(QStringLiteral("count"), ids.size());
            lists.append(map);
        }
        const int active = object.value(QStringLiteral("active")).toInt(-1);
        playlists_ = lists;
        activePlaylistIndex_ = (active >= 0 && active < playlists_.size()) ? active : -1;
        emit playlistsChanged();
        return;
    }

    if (type == QLatin1String(api::kMsgOutputs)) {
        audioOutput_ = object.value(QStringLiteral("current")).toString();
        QStringList devices;
        const QJsonArray items = object.value(QStringLiteral("items")).toArray();
        for (const QJsonValue& value : items) devices << value.toString();
        audioDevices_ = devices;
        emit outputsChanged();
        return;
    }

    if (type == QLatin1String(api::kMsgNotice)) {
        noticeText_ = object.value(QStringLiteral("message")).toString();
        noticeError_ = object.value(QStringLiteral("level")).toString() == QLatin1String(api::kLevelError);
        ++noticeSerial_;
        emit noticeChanged();
        return;
    }

    if (type == QLatin1String(api::kMsgAnalysis)) {
        spectrum_ = object.value(QStringLiteral("spectrum")).toArray().toVariantList();
        audioLevel_ = object.value(QStringLiteral("level")).toDouble();
        beat_ = object.value(QStringLiteral("beat")).toBool();
        waveform_ = object.value(QStringLiteral("waveform")).toArray().toVariantList();
        emit analysisChanged();
    }
}

void PlayerClient::sendJson(const QJsonObject& object)
{
    if (socket_.state() != QLocalSocket::ConnectedState) return;
    QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Compact);
    data.append('\n');
    socket_.write(data);
    socket_.flush();
}

void PlayerClient::sendCommand(const QString& name)
{
    QJsonObject object;
    object.insert(QStringLiteral("t"), QString::fromLatin1(api::kMsgCommand));
    object.insert(QStringLiteral("name"), name);
    sendJson(object);
}

void PlayerClient::sendCommandValue(const QString& name, double value)
{
    QJsonObject object;
    object.insert(QStringLiteral("t"), QString::fromLatin1(api::kMsgCommand));
    object.insert(QStringLiteral("name"), name);
    object.insert(QStringLiteral("value"), value);
    sendJson(object);
}

void PlayerClient::sendCommandText(const QString& name, const QString& text)
{
    QJsonObject object;
    object.insert(QStringLiteral("t"), QString::fromLatin1(api::kMsgCommand));
    object.insert(QStringLiteral("name"), name);
    object.insert(QStringLiteral("text"), text);
    sendJson(object);
}

void PlayerClient::sendCommandFromTo(const QString& name, int from, int to)
{
    QJsonObject object;
    object.insert(QStringLiteral("t"), QString::fromLatin1(api::kMsgCommand));
    object.insert(QStringLiteral("name"), name);
    object.insert(QStringLiteral("from"), from);
    object.insert(QStringLiteral("to"), to);
    sendJson(object);
}

void PlayerClient::toggle() { sendCommand(QString::fromLatin1(api::cmd::kTransportToggle)); }
void PlayerClient::play() { sendCommand(QString::fromLatin1(api::cmd::kTransportPlay)); }
void PlayerClient::pause() { sendCommand(QString::fromLatin1(api::cmd::kTransportPause)); }
void PlayerClient::stop() { sendCommand(QString::fromLatin1(api::cmd::kTransportStop)); }
void PlayerClient::next() { sendCommand(QString::fromLatin1(api::cmd::kTransportNext)); }
void PlayerClient::previous() { sendCommand(QString::fromLatin1(api::cmd::kTransportPrev)); }

void PlayerClient::seekTo(qint64 positionMs)
{
    if (positionMs < 0) positionMs = 0;
    sendCommandValue(QString::fromLatin1(api::cmd::kSeekTo), static_cast<double>(positionMs));
}

void PlayerClient::seekBy(qint64 deltaMs)
{
    sendCommandValue(QString::fromLatin1(api::cmd::kSeekBy), static_cast<double>(deltaMs));
}

void PlayerClient::playIndex(int index)
{
    if (index < 0) return;
    sendCommandValue(QString::fromLatin1(api::cmd::kQueuePlayIndex), index);
}

void PlayerClient::setVolume(double level)
{
    sendCommandValue(QString::fromLatin1(api::cmd::kVolumeSet), qBound(0.0, level, 1.0));
}

void PlayerClient::setMuted(bool muted)
{
    sendCommandValue(QString::fromLatin1(api::cmd::kVolumeMute), muted ? 1.0 : 0.0);
}

void PlayerClient::rescan()
{
    sendCommand(QString::fromLatin1(api::cmd::kLibraryRefresh));
}

void PlayerClient::cycleRepeat()
{
    sendCommand(QString::fromLatin1(api::cmd::kQueueCycleRepeat));
}

void PlayerClient::toggleShuffle()
{
    sendCommand(QString::fromLatin1(api::cmd::kQueueToggleShuffle));
}

void PlayerClient::dequeue(int index)
{
    if (index < 0) return;
    sendCommandValue(QString::fromLatin1(api::cmd::kQueueRemove), index);
}

void PlayerClient::cycleSleep()
{
    sendCommand(QString::fromLatin1(api::cmd::kTransportSleep));
}

void PlayerClient::toggleEqualizer()
{
    sendCommand(QString::fromLatin1(api::cmd::kEqualizerToggle));
}

void PlayerClient::setEqualizerBand(int band, double gainDb)
{
    if (band < 0 || band > 9) return;
    QJsonObject object;
    object.insert(QStringLiteral("t"), QString::fromLatin1(api::kMsgCommand));
    object.insert(QStringLiteral("name"), QString::fromLatin1(api::cmd::kEqualizerSetBand));
    object.insert(QStringLiteral("band"), band);
    object.insert(QStringLiteral("value"), qBound(-12.0, gainDb, 12.0));
    sendJson(object);
}

void PlayerClient::setEqualizerPreamp(double gainDb)
{
    sendCommandValue(QString::fromLatin1(api::cmd::kEqualizerSetPreamp), qBound(-12.0, gainDb, 12.0));
}

void PlayerClient::setEqualizerBalance(double balance)
{
    sendCommandValue(QString::fromLatin1(api::cmd::kEqualizerSetBalance), qBound(-1.0, balance, 1.0));
}

void PlayerClient::nextEqualizerPreset()
{
    sendCommand(QString::fromLatin1(api::cmd::kEqualizerNextPreset));
}

void PlayerClient::previousEqualizerPreset()
{
    sendCommand(QString::fromLatin1(api::cmd::kEqualizerPrevPreset));
}

void PlayerClient::resetEqualizer()
{
    sendCommand(QString::fromLatin1(api::cmd::kEqualizerReset));
}

void PlayerClient::toggleReplayGain()
{
    sendCommand(QString::fromLatin1(api::cmd::kTransportReplayGain));
}

void PlayerClient::playFile(const QString& path)
{
    if (path.trimmed().isEmpty()) return;
    sendCommandText(QString::fromLatin1(api::cmd::kQueuePlayFile), path);
}

void PlayerClient::enqueuePath(const QString& path)
{
    if (path.trimmed().isEmpty()) return;
    sendCommandText(QString::fromLatin1(api::cmd::kQueueEnqueuePath), path);
}

void PlayerClient::enqueue(qint64 trackId)
{
    if (trackId <= 0) return;
    sendCommandValue(QString::fromLatin1(api::cmd::kQueueEnqueue), static_cast<double>(trackId));
}

void PlayerClient::reorderQueue(int from, int to)
{
    if (from < 0 || to < 0 || from == to) return;
    sendCommandFromTo(QString::fromLatin1(api::cmd::kQueueReorder), from, to);
}

void PlayerClient::selectAudioDevice(const QString& name)
{
    if (name.isEmpty()) return;
    sendCommandText(QString::fromLatin1(api::cmd::kAudioSelect), name);
}

QVariantList PlayerClient::library() const
{
    return filteredLibrary();
}

QVariantList PlayerClient::filteredLibrary() const
{
    const QString needle = libraryQuery_.trimmed();
    if (needle.isEmpty()) return library_;
    QVariantList out;
    for (const QVariant& entry : library_) {
        const QVariantMap track = entry.toMap();
        const QString hay = track.value(QStringLiteral("title")).toString() + QLatin1Char('\n')
            + track.value(QStringLiteral("artist")).toString() + QLatin1Char('\n')
            + track.value(QStringLiteral("album")).toString() + QLatin1Char('\n')
            + track.value(QStringLiteral("path")).toString();
        if (hay.contains(needle, Qt::CaseInsensitive)) out.append(entry);
    }
    return out;
}

void PlayerClient::searchLibrary(const QString& query)
{
    if (libraryQuery_ == query) return;
    libraryQuery_ = query;
    librarySelection_ = -1;
    emit libraryChanged();
}

void PlayerClient::selectLibrary(int index)
{
    const int count = filteredLibrary().size();
    const int next = (index >= 0 && index < count) ? index : -1;
    if (next == librarySelection_) return;
    librarySelection_ = next;
    emit libraryChanged();
}

QVariantMap PlayerClient::activePlaylist() const
{
    QVariantMap map;
    if (activePlaylistIndex_ < 0 || activePlaylistIndex_ >= playlists_.size()) {
        map.insert(QStringLiteral("index"), -1);
        map.insert(QStringLiteral("name"), QString());
        map.insert(QStringLiteral("count"), 0);
        map.insert(QStringLiteral("trackIds"), QVariantList());
        return map;
    }
    const QVariantMap source = playlists_.at(activePlaylistIndex_).toMap();
    map.insert(QStringLiteral("index"), activePlaylistIndex_);
    map.insert(QStringLiteral("name"), source.value(QStringLiteral("name")));
    map.insert(QStringLiteral("count"), source.value(QStringLiteral("count")));
    map.insert(QStringLiteral("trackIds"), source.value(QStringLiteral("trackIds")));
    return map;
}

void PlayerClient::createPlaylist(const QString& name)
{
    sendCommandText(QString::fromLatin1(api::cmd::kPlaylistCreate), name);
}

void PlayerClient::addToPlaylist(qint64 trackId)
{
    if (trackId <= 0) return;
    sendCommandValue(QString::fromLatin1(api::cmd::kPlaylistAdd), static_cast<double>(trackId));
}

void PlayerClient::removeFromPlaylist(int row)
{
    if (row < 0) return;
    sendCommandValue(QString::fromLatin1(api::cmd::kPlaylistRemove), row);
}

void PlayerClient::reorderPlaylist(int from, int to)
{
    if (from < 0 || to < 0 || from == to) return;
    sendCommandFromTo(QString::fromLatin1(api::cmd::kPlaylistReorder), from, to);
}

void PlayerClient::activatePlaylist(int index)
{
    if (index < 0) return;
    sendCommandValue(QString::fromLatin1(api::cmd::kPlaylistActivate), index);
}

void PlayerClient::playPlaylist(int row)
{
    if (row < 0) return;
    sendCommandValue(QString::fromLatin1(api::cmd::kPlaylistPlay), row);
}

void PlayerClient::deletePlaylist(int index)
{
    if (index < 0) return;
    sendCommandValue(QString::fromLatin1(api::cmd::kPlaylistDelete), index);
}

void PlayerClient::clearNotice()
{
    if (noticeText_.isEmpty() && !noticeError_) return;
    noticeText_.clear();
    noticeError_ = false;
    emit noticeChanged();
}
