#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

// Host-side mirror of the core's authoritative state, fed by NDJSON events over
// the local channel (src/api/nyx_api.h, contract 0.4). QML reads the properties
// and calls the Q_INVOKABLE actions; every action is a command sent to
// nyx-core. The host never decides playback state itself - it only displays
// what the core reports. Library search and selection are host-side view state
// layered over the library snapshot from the core.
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
    Q_PROPERTY(QString trackArt READ trackArt NOTIFY stateChanged)
    Q_PROPERTY(double volume READ volume NOTIFY stateChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY stateChanged)
    Q_PROPERTY(bool replayGain READ replayGain NOTIFY stateChanged)
    Q_PROPERTY(int queueIndex READ queueIndex NOTIFY queueChanged)
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(QString libraryFolder READ libraryFolder NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList library READ library NOTIFY libraryChanged)
    Q_PROPERTY(QString libraryQuery READ libraryQuery NOTIFY libraryChanged)
    Q_PROPERTY(int librarySelection READ librarySelection NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList playlists READ playlists NOTIFY playlistsChanged)
    Q_PROPERTY(QVariantMap activePlaylist READ activePlaylist NOTIFY playlistsChanged)
    Q_PROPERTY(QString audioOutput READ audioOutput NOTIFY outputsChanged)
    Q_PROPERTY(QStringList audioDevices READ audioDevices NOTIFY outputsChanged)
    Q_PROPERTY(QString repeatMode READ repeatMode NOTIFY stateChanged)
    Q_PROPERTY(bool shuffle READ shuffle NOTIFY stateChanged)
    Q_PROPERTY(int sleepMinutes READ sleepMinutes NOTIFY stateChanged)
    Q_PROPERTY(qint64 sleepRemainingMs READ sleepRemainingMs NOTIFY stateChanged)
    Q_PROPERTY(bool eqEnabled READ eqEnabled NOTIFY stateChanged)
    Q_PROPERTY(QString eqPreset READ eqPreset NOTIFY stateChanged)
    Q_PROPERTY(double eqPreamp READ eqPreamp NOTIFY stateChanged)
    Q_PROPERTY(double eqBalance READ eqBalance NOTIFY stateChanged)
    Q_PROPERTY(QVariantList eqBands READ eqBands NOTIFY stateChanged)
    Q_PROPERTY(QVariantList spectrum READ spectrum NOTIFY analysisChanged)
    Q_PROPERTY(double audioLevel READ audioLevel NOTIFY analysisChanged)
    Q_PROPERTY(bool beat READ beat NOTIFY analysisChanged)
    Q_PROPERTY(QVariantList waveform READ waveform NOTIFY analysisChanged)
    Q_PROPERTY(QString noticeText READ noticeText NOTIFY noticeChanged)
    Q_PROPERTY(bool noticeError READ noticeError NOTIFY noticeChanged)
    Q_PROPERTY(int noticeSerial READ noticeSerial NOTIFY noticeChanged)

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
    QString trackArt() const { return trackArt_; }
    double volume() const { return volume_; }
    bool muted() const { return muted_; }
    bool replayGain() const { return replayGain_; }
    int queueIndex() const { return queueIndex_; }
    QVariantList queue() const { return queue_; }
    QString libraryFolder() const { return libraryFolder_; }
    QVariantList library() const;
    QString libraryQuery() const { return libraryQuery_; }
    int librarySelection() const { return librarySelection_; }
    QVariantList playlists() const { return playlists_; }
    QVariantMap activePlaylist() const;
    QString audioOutput() const { return audioOutput_; }
    QStringList audioDevices() const { return audioDevices_; }
    QString repeatMode() const { return repeatMode_; }
    bool shuffle() const { return shuffle_; }
    int sleepMinutes() const { return sleepMinutes_; }
    qint64 sleepRemainingMs() const { return sleepRemainingMs_; }
    bool eqEnabled() const { return eqEnabled_; }
    QString eqPreset() const { return eqPreset_; }
    double eqPreamp() const { return eqPreamp_; }
    double eqBalance() const { return eqBalance_; }
    QVariantList eqBands() const { return eqBands_; }
    QVariantList spectrum() const { return spectrum_; }
    double audioLevel() const { return audioLevel_; }
    bool beat() const { return beat_; }
    QVariantList waveform() const { return waveform_; }
    QString noticeText() const { return noticeText_; }
    bool noticeError() const { return noticeError_; }
    int noticeSerial() const { return noticeSerial_; }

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
    Q_INVOKABLE void toggleReplayGain();

    // Opening files (shell hand-off / open with)
    Q_INVOKABLE void playFile(const QString& path);
    Q_INVOKABLE void enqueuePath(const QString& path);

    // Audio level, output device, library view and library actions
    Q_INVOKABLE void setVolume(double level);
    Q_INVOKABLE void setMuted(bool muted);
    Q_INVOKABLE void rescan();
    Q_INVOKABLE void selectAudioDevice(const QString& name);
    Q_INVOKABLE void searchLibrary(const QString& query);
    Q_INVOKABLE void selectLibrary(int index);

    // Queue behaviour, sleep timer, equalizer
    Q_INVOKABLE void cycleRepeat();
    Q_INVOKABLE void toggleShuffle();
    Q_INVOKABLE void enqueue(qint64 trackId);
    Q_INVOKABLE void reorderQueue(int from, int to);
    Q_INVOKABLE void dequeue(int index);
    Q_INVOKABLE void cycleSleep();
    Q_INVOKABLE void toggleEqualizer();
    Q_INVOKABLE void setEqualizerBand(int band, double gainDb);
    Q_INVOKABLE void setEqualizerPreamp(double gainDb);
    Q_INVOKABLE void setEqualizerBalance(double balance);
    Q_INVOKABLE void nextEqualizerPreset();
    Q_INVOKABLE void previousEqualizerPreset();
    Q_INVOKABLE void resetEqualizer();

    // Playlists
    Q_INVOKABLE void createPlaylist(const QString& name);
    Q_INVOKABLE void addToPlaylist(qint64 trackId);
    Q_INVOKABLE void removeFromPlaylist(int row);
    Q_INVOKABLE void reorderPlaylist(int from, int to);
    Q_INVOKABLE void activatePlaylist(int index);
    Q_INVOKABLE void playPlaylist(int row);
    Q_INVOKABLE void deletePlaylist(int index);

    // Core notices (errors and informational messages)
    Q_INVOKABLE void clearNotice();

signals:
    void connectedChanged();
    void stateChanged();
    void queueChanged();
    void libraryChanged();
    void playlistsChanged();
    void outputsChanged();
    void analysisChanged();
    void noticeChanged();

private:
    void tryConnect();
    void handleDisconnect();
    void handleReadyRead();
    void handleLine(const QByteArray& line);
    void sendCommand(const QString& name);
    void sendCommandValue(const QString& name, double value);
    void sendCommandText(const QString& name, const QString& text);
    void sendCommandFromTo(const QString& name, int from, int to);
    void sendJson(const QJsonObject& object);
    QVariantList filteredLibrary() const;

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
    QString trackArt_;
    double volume_ = 0.8;
    bool muted_ = false;
    bool replayGain_ = true;
    int queueIndex_ = -1;
    QVariantList queue_;
    QString libraryFolder_;
    QVariantList library_;
    QString libraryQuery_;
    int librarySelection_ = -1;
    QVariantList playlists_;
    int activePlaylistIndex_ = -1;
    QString audioOutput_;
    QStringList audioDevices_;
    QString repeatMode_ = QStringLiteral("off");
    bool shuffle_ = false;
    int sleepMinutes_ = 0;
    qint64 sleepRemainingMs_ = 0;
    bool eqEnabled_ = false;
    QString eqPreset_ = QStringLiteral("Flat");
    double eqPreamp_ = 0.0;
    double eqBalance_ = 0.0;
    QVariantList eqBands_;
    QVariantList spectrum_;
    double audioLevel_ = 0.0;
    bool beat_ = false;
    QVariantList waveform_;
    QString noticeText_;
    bool noticeError_ = false;
    int noticeSerial_ = 0;
};
