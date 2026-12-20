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

        const QJsonValue track = object.value(QStringLiteral("track"));
        hasTrack_ = track.isObject();
        if (hasTrack_) {
            const QJsonObject t = track.toObject();
            trackId_ = static_cast<qint64>(t.value(QStringLiteral("id")).toDouble());
            title_ = t.value(QStringLiteral("title")).toString();
            artist_ = t.value(QStringLiteral("artist")).toString();
            album_ = t.value(QStringLiteral("album")).toString();
        } else {
            trackId_ = 0;
            title_.clear();
            artist_.clear();
            album_.clear();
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
        emit libraryChanged();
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
