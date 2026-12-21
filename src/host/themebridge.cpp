#include "themebridge.h"

#include "playerclient.h"

#include <QFileInfo>
#include <QQuickWindow>
#include <QUrl>
#include <QVariant>
#include <QtDebug>

ThemeBridge::ThemeBridge(PlayerClient* player, QObject* parent)
    : QObject(parent), player_(player)
{
}

ThemeBridge::~ThemeBridge()
{
    if (window_) window_->disconnect(this);
}

void ThemeBridge::setWindow(QQuickWindow* window)
{
    if (window_ == window) {
        alwaysOnTop_ = window && window->flags().testFlag(Qt::WindowStaysOnTopHint);
        emit windowChanged();
        return;
    }
    if (window_) window_->disconnect(this);
    window_ = window;
    alwaysOnTop_ = window && window->flags().testFlag(Qt::WindowStaysOnTopHint);
    if (window) {
        connect(window, &QWindow::widthChanged, this, [this](int) { emit windowChanged(); });
        connect(window, &QWindow::heightChanged, this, [this](int) { emit windowChanged(); });
        connect(window, &QWindow::activeChanged, this, &ThemeBridge::windowChanged);
        connect(window, &QQuickWindow::opacityChanged, this, &ThemeBridge::windowChanged);
    }
    emit windowChanged();
}

int ThemeBridge::windowWidth() const
{
    return window_ ? window_->width() : 0;
}

int ThemeBridge::windowHeight() const
{
    return window_ ? window_->height() : 0;
}

bool ThemeBridge::windowFocused() const
{
    return window_ && window_->isActive();
}

double ThemeBridge::windowOpacity() const
{
    return window_ ? window_->opacity() : 1.0;
}

void ThemeBridge::setThemes(const QVariantList& themes, const QString& activeId)
{
    themes_ = themes;
    activeThemeId_ = activeId;
    emit themesChanged();
}

void ThemeBridge::setThemeNotice(const QString& notice)
{
    if (themeNotice_ == notice) return;
    themeNotice_ = notice;
    emit themeNoticeChanged();
}

void ThemeBridge::selectTheme(const QString& idOrPath)
{
    if (!idOrPath.isEmpty()) emit themeRequested(idOrPath);
}

void ThemeBridge::reloadTheme()
{
    emit reloadRequested();
}

void ThemeBridge::refreshThemes()
{
    emit refreshThemesRequested();
}

void ThemeBridge::openDroppedUrl(const QUrl& url)
{
    const QString path = url.isLocalFile() ? url.toLocalFile() : url.toString();
    if (path.isEmpty()) return;
    const QFileInfo fi(path);
    if (fi.suffix().compare(QLatin1String("nyx"), Qt::CaseInsensitive) == 0 || fi.isDir()) {
        emit themeRequested(fi.absoluteFilePath());
        return;
    }
    if (player_) player_->playFile(fi.absoluteFilePath());
}

void ThemeBridge::showMainWindow()
{
    emit showMainWindowRequested();
}

void ThemeBridge::togglePicker()
{
    emit togglePickerRequested();
}

void ThemeBridge::toggleDrawer()
{
    emit toggleDrawerRequested();
}

void ThemeBridge::invoke(const QString& command, const QVariantMap& args)
{
    if (command == QLatin1String("transport.play")) {
        if (player_) player_->play();
    } else if (command == QLatin1String("transport.pause")) {
        if (player_) player_->pause();
    } else if (command == QLatin1String("transport.toggle")) {
        if (player_) player_->toggle();
    } else if (command == QLatin1String("transport.stop")) {
        if (player_) player_->stop();
    } else if (command == QLatin1String("transport.next")) {
        if (player_) player_->next();
    } else if (command == QLatin1String("transport.previous")) {
        if (player_) player_->previous();
    } else if (command == QLatin1String("transport.toggleReplayGain")) {
        if (player_) player_->toggleReplayGain();
    } else if (command == QLatin1String("queue.jump")) {
        if (player_) player_->playIndex(args.value(QStringLiteral("index")).toInt());
    } else if (command == QLatin1String("queue.cycleRepeat")) {
        if (player_) player_->cycleRepeat();
    } else if (command == QLatin1String("queue.toggleShuffle")) {
        if (player_) player_->toggleShuffle();
    } else if (command == QLatin1String("queue.dequeue")) {
        if (player_) player_->dequeue(args.value(QStringLiteral("index")).toInt());
    } else if (command == QLatin1String("queue.enqueue")) {
        if (player_) player_->enqueue(args.value(QStringLiteral("trackId")).toLongLong());
    } else if (command == QLatin1String("queue.reorder")) {
        if (player_)
            player_->reorderQueue(args.value(QStringLiteral("from")).toInt(),
                                  args.value(QStringLiteral("to")).toInt());
    } else if (command == QLatin1String("transport.cycleSleep")) {
        if (player_) player_->cycleSleep();
    } else if (command == QLatin1String("equalizer.toggle")) {
        if (player_) player_->toggleEqualizer();
    } else if (command == QLatin1String("equalizer.setBand")) {
        if (player_)
            player_->setEqualizerBand(args.value(QStringLiteral("band")).toInt(),
                                      args.value(QStringLiteral("value")).toDouble());
    } else if (command == QLatin1String("equalizer.setPreamp")) {
        if (player_) player_->setEqualizerPreamp(args.value(QStringLiteral("value")).toDouble());
    } else if (command == QLatin1String("equalizer.setBalance")) {
        if (player_) player_->setEqualizerBalance(args.value(QStringLiteral("value")).toDouble());
    } else if (command == QLatin1String("equalizer.nextPreset")) {
        if (player_) player_->nextEqualizerPreset();
    } else if (command == QLatin1String("equalizer.previousPreset")) {
        if (player_) player_->previousEqualizerPreset();
    } else if (command == QLatin1String("equalizer.reset")) {
        if (player_) player_->resetEqualizer();
    } else if (command == QLatin1String("volume.setLevel")) {
        if (player_) player_->setVolume(args.value(QStringLiteral("level")).toDouble());
    } else if (command == QLatin1String("volume.setMuted")) {
        if (player_) player_->setMuted(args.value(QStringLiteral("muted")).toBool());
    } else if (command == QLatin1String("seek.seekTo")) {
        if (player_) player_->seekTo(static_cast<qint64>(args.value(QStringLiteral("positionMs")).toDouble()));
    } else if (command == QLatin1String("seek.seekBy")) {
        if (player_) player_->seekBy(static_cast<qint64>(args.value(QStringLiteral("deltaMs")).toDouble()));
    } else if (command == QLatin1String("library.refresh")) {
        if (player_) player_->rescan();
    } else if (command == QLatin1String("library.search")) {
        if (player_) player_->searchLibrary(args.value(QStringLiteral("query")).toString());
    } else if (command == QLatin1String("library.select")) {
        if (player_) player_->selectLibrary(args.value(QStringLiteral("index")).toInt());
    } else if (command == QLatin1String("playlists.create")) {
        if (player_) player_->createPlaylist(args.value(QStringLiteral("name")).toString());
    } else if (command == QLatin1String("playlists.add")) {
        if (player_) player_->addToPlaylist(args.value(QStringLiteral("trackId")).toLongLong());
    } else if (command == QLatin1String("playlists.remove")) {
        if (player_) player_->removeFromPlaylist(args.value(QStringLiteral("index")).toInt());
    } else if (command == QLatin1String("playlists.reorder")) {
        if (player_)
            player_->reorderPlaylist(args.value(QStringLiteral("from")).toInt(),
                                     args.value(QStringLiteral("to")).toInt());
    } else if (command == QLatin1String("playlists.activate")) {
        if (player_) player_->activatePlaylist(args.value(QStringLiteral("index")).toInt());
    } else if (command == QLatin1String("playlists.play")) {
        if (player_) player_->playPlaylist(args.value(QStringLiteral("index")).toInt());
    } else if (command == QLatin1String("playlists.delete")) {
        if (player_) player_->deletePlaylist(args.value(QStringLiteral("index")).toInt());
    } else if (command == QLatin1String("audio.select")) {
        if (player_) player_->selectAudioDevice(args.value(QStringLiteral("name")).toString());
    } else if (command == QLatin1String("window.close")) {
        if (window_) window_->close();
    } else if (command == QLatin1String("window.minimize")) {
        if (window_) window_->showMinimized();
    } else if (command == QLatin1String("window.toggleAlwaysOnTop")) {
        if (!window_) return;
        alwaysOnTop_ = !alwaysOnTop_;
        window_->setFlag(Qt::WindowStaysOnTopHint, alwaysOnTop_);
        // Changing flags of a visible window can hide it; show it again.
        window_->show();
        emit windowChanged();
    } else if (command == QLatin1String("window.move")) {
        if (window_ && !window_->startSystemMove()) {
            // Nothing to do if the platform declines the move.
        }
    } else if (command == QLatin1String("window.resize")) {
        if (!window_) return;
        const int width = qBound(200, args.value(QStringLiteral("width")).toInt(), 8192);
        const int height = qBound(150, args.value(QStringLiteral("height")).toInt(), 8192);
        window_->resize(width, height);
        emit windowChanged();
    } else if (command == QLatin1String("window.setOpacity")) {
        if (!window_) return;
        window_->setOpacity(qBound(0.2, args.value(QStringLiteral("value")).toDouble(), 1.0));
        emit windowChanged();
    } else if (command == QLatin1String("window.openPicker")) {
        emit togglePickerRequested();
    } else if (command == QLatin1String("window.switchToWidget")) {
        emit switchToWidgetRequested();
    } else {
        qWarning("nyx: unknown theme command \"%s\"", qPrintable(command));
    }
}
