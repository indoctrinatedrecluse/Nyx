#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

// Host-side mirror of the core's authoritative state, fed by NDJSON events over
// the local channel (src/api/nyx_api.h). QML reads the properties and calls the
// Q_INVOKABLE actions; every action is a command sent to nyx-core. The host
// never decides playback state itself - it only displays what the core reports.
class PlayerClient : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString coreVersion READ coreVersion NOTIFY connectedChanged)
    Q_PROPERTY(QString playbackState READ playbackState NOTIFY stateChanged)
    Q_PROPERTY(qint64 positionMs READ positionMs NOTIFY stateChanged)
    Q_PROPERTY(qint64 durationMs READ durationMs NOTIFY stateChanged)
    Q_PROPERTY(bool hasTrack READ hasTrack NOTIFY stateChanged)
    Q_PROPERTY(qint64 trackId READ trackId NOTIFY stateChanged)
    Q_PROPERTY(QString title READ title NOTIFY stateChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY stateChanged)
    Q_PROPERTY(QString album READ album NOTIFY stateChanged)
    Q_PROPERTY(double volume READ volume NOTIFY stateChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY stateChanged)
    Q_PROPERTY(int queueIndex READ queueIndex NOTIFY queueChanged)
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(QString libraryFolder READ libraryFolder NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList library READ library NOTIFY libraryChanged)

public:
    explicit PlayerClient(QObject* parent = nullptr);
    ~PlayerClient() override;

    bool connected() const { return connected_; }
    QString coreVersion() const { return coreVersion_; }
    QString playbackState() const { return playbackState_; }
    qint64 positionMs() const { return positionMs_; }
    qint64 durationMs() const { return durationMs_; }
    bool hasTrack() const { return hasTrack_; }
    qint64 trackId() const { return trackId_; }
    QString title() const { return title_; }
    QString artist() const { return artist_; }
    QString album() const { return album_; }
    double volume() const { return volume_; }
    bool muted() const { return muted_; }
    int queueIndex() const { return queueIndex_; }
    QVariantList queue() const { return queue_; }
    QString libraryFolder() const { return libraryFolder_; }
    QVariantList library() const { return library_; }

    // Transport and navigation
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void seekTo(qint64 positionMs);
    Q_INVOKABLE void seekBy(qint64 deltaMs);
    Q_INVOKABLE void playIndex(int index);

    // Audio level and library
    Q_INVOKABLE void setVolume(double level);
    Q_INVOKABLE void setMuted(bool muted);
    Q_INVOKABLE void rescan();

signals:
    void connectedChanged();
    void stateChanged();
    void queueChanged();
    void libraryChanged();

private:
    void tryConnect();
    void handleDisconnect();
    void handleReadyRead();
    void handleLine(const QByteArray& line);
    void sendCommand(const QString& name);
    void sendCommandValue(const QString& name, double value);
    void sendJson(const QJsonObject& object);

    QLocalSocket socket_;
    QTimer reconnectTimer_;
    QByteArray buffer_;

    bool connected_ = false;
    QString coreVersion_;
    QString playbackState_ = QStringLiteral("stopped");
    qint64 positionMs_ = 0;
    qint64 durationMs_ = 0;
    bool hasTrack_ = false;
    qint64 trackId_ = 0;
    QString title_;
    QString artist_;
    QString album_;
    double volume_ = 0.8;
    bool muted_ = false;
    int queueIndex_ = -1;
    QVariantList queue_;
    QString libraryFolder_;
    QVariantList library_;
};
