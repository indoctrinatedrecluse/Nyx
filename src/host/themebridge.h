#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QUrl>
#include <QVariantList>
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
    Q_PROPERTY(QVariantList themes READ themes NOTIFY themesChanged)
    Q_PROPERTY(QString activeThemeId READ activeThemeId NOTIFY themesChanged)
    Q_PROPERTY(QString themeNotice READ themeNotice NOTIFY themeNoticeChanged)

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
    QVariantList themes() const { return themes_; }
    QString activeThemeId() const { return activeThemeId_; }
    QString themeNotice() const { return themeNotice_; }

    void setThemes(const QVariantList& themes, const QString& activeId);
    void setThemeNotice(const QString& notice);

    Q_INVOKABLE void invoke(const QString& command, const QVariantMap& args);
    Q_INVOKABLE void selectTheme(const QString& idOrPath);
    Q_INVOKABLE void reloadTheme();
    Q_INVOKABLE void refreshThemes();
    Q_INVOKABLE void openDroppedUrl(const QUrl& url);
    Q_INVOKABLE void showMainWindow();
    Q_INVOKABLE void togglePicker();
    Q_INVOKABLE void toggleDrawer();

signals:
    void windowChanged();
    void themesChanged();
    void themeNoticeChanged();
    void themeRequested(const QString& idOrPath);
    void reloadRequested();
    void refreshThemesRequested();
    void showMainWindowRequested();
    void togglePickerRequested();
    void toggleDrawerRequested();
    void switchToWidgetRequested();

private:
    PlayerClient* player_ = nullptr;
    QPointer<QQuickWindow> window_;
    bool alwaysOnTop_ = false;
    QVariantList themes_;
    QString activeThemeId_;
    QString themeNotice_;
};
