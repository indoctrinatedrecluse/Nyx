#pragma once

#include <QAbstractNativeEventFilter>
#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QStringList>

class PlayerClient;
class QLocalServer;
class QQuickWindow;

// Windows shell integration for the active host window: System Media Transport
// Controls (hardware media keys, the media flyout and the media OSD), taskbar
// thumbnail buttons and the single-instance hand-off. Everything degrades to a
// no-op when the platform or the shell components are unavailable.
class ShellIntegration : public QObject, public QAbstractNativeEventFilter
{
    Q_OBJECT

public:
    explicit ShellIntegration(PlayerClient* player, QObject* parent = nullptr);
    ~ShellIntegration() override;

    // Binds SMTC and the taskbar thumbnail buttons to `window`. Safe to call
    // again when the theme window is replaced.
    void attach(QQuickWindow* window);
    void detach();

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;

private:
    void updateMedia();

    PlayerClient* player_ = nullptr;
    QPointer<QQuickWindow> window_;
    struct Private;
    Private* d_ = nullptr;
};

// Single-instance guard: the first host listens on a local socket and later
// launches forward their file arguments (or just ask the running host to come
// forward) before exiting.
class SingleInstance : public QObject
{
    Q_OBJECT

public:
    explicit SingleInstance(QObject* parent = nullptr);
    ~SingleInstance() override;

    // Returns true when an existing instance accepted the hand-off (the caller
    // should exit); returns false when no other instance is running.
    static bool forwardIfRunning(const QString& name, const QStringList& files);
    bool listen(const QString& name);

signals:
    void activated(const QStringList& files);

private:
    QLocalServer* server_ = nullptr;
    QByteArray buffer_;
};
