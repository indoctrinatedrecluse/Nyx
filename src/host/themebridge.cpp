#include "themebridge.h"

#include "playerclient.h"

#include <QQuickWindow>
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
    } else if (command == QLatin1String("queue.jump")) {
        if (player_) player_->playIndex(args.value(QStringLiteral("index")).toInt());
    } else if (command == QLatin1String("queue.cycleRepeat")) {
        if (player_) player_->cycleRepeat();
    } else if (command == QLatin1String("queue.toggleShuffle")) {
        if (player_) player_->toggleShuffle();
    } else if (command == QLatin1String("queue.dequeue")) {
        if (player_) player_->dequeue(args.value(QStringLiteral("index")).toInt());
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
    } else {
        qWarning("nyx: unknown theme command \"%s\"", qPrintable(command));
    }
}
