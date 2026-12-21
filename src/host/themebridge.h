#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QVariantMap>

class PlayerClient;

// The `nyx` object themes talk to. Generated QML calls nyx.invoke(command, args)
// with a catalogue command (themecatalog.h) and the bridge forwards it to
// PlayerClient, to the library view state or to the theme window. It also
// exposes the window fields a theme may bind to (window.width, window.height,
// window.focused, window.alwaysOnTop and window.opacity).
class ThemeBridge : public QObject
{
    Q_OBJECT

    Q_PROPERTY(int windowWidth READ windowWidth NOTIFY windowChanged)
    Q_PROPERTY(int windowHeight READ windowHeight NOTIFY windowChanged)
    Q_PROPERTY(bool windowFocused READ windowFocused NOTIFY windowChanged)
    Q_PROPERTY(bool windowAlwaysOnTop READ windowAlwaysOnTop NOTIFY windowChanged)
    Q_PROPERTY(double windowOpacity READ windowOpacity NOTIFY windowChanged)

public:
    explicit ThemeBridge(PlayerClient* player, QObject* parent = nullptr);
    ~ThemeBridge() override;

    // Called by the theme manager whenever a different theme window becomes
    // the active one.
    void setWindow(QQuickWindow* window);

    int windowWidth() const;
    int windowHeight() const;
    bool windowFocused() const;
    bool windowAlwaysOnTop() const { return alwaysOnTop_; }
    double windowOpacity() const;

    Q_INVOKABLE void invoke(const QString& command, const QVariantMap& args);

signals:
    void windowChanged();

private:
    PlayerClient* player_ = nullptr;
    QPointer<QQuickWindow> window_;
    bool alwaysOnTop_ = false;
};
