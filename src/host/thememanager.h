#pragma once

#include "themebuilder.h"

#include <QFileSystemWatcher>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QRegion>
#include <QString>
#include <QStringList>
#include <QTimer>

class PlayerClient;
class QQmlApplicationEngine;
class ThemeBridge;

// Discovers theme packs, validates them through the theme builder and swaps
// the QML window that is on screen. A pack that fails validation never
// replaces the theme currently shown: the previous window stays until a new
// one has been created successfully. While watching is enabled the pack's
// files are monitored so edits are rebuilt and reloaded after a short pause.
class ThemeManager : public QObject
{
    Q_OBJECT

public:
    struct Entry {
        QString id;
        QString name;
        QString version;
        QString dir;
        bool valid = false;
        QString error;
    };

    ThemeManager(QQmlApplicationEngine* engine, PlayerClient* player, ThemeBridge* bridge,
                 QObject* parent = nullptr);

    // Statics so the CLI (--list-themes / --validate) can use the same
    // discovery and resolution rules without an engine or a window.
    static QList<Entry> scanDirs(const QStringList& searchDirs);
    static bool resolveIn(const QStringList& searchDirs, const QString& idOrDir, Entry* out);
    static QString cacheDir();

    void addSearchDir(const QString& dir);
    QList<Entry> scan() const;
    bool resolve(const QString& idOrDir, Entry* out) const;

    // Validates, generates, writes the cache file and instantiates the theme.
    // On failure returns false, fills lastMessage()/lastErrors() and leaves
    // whatever was on screen untouched.
    bool load(const Entry& entry);
    // Rebuilds the current pack (used by the file watcher and after edits).
    bool reload();
    void setWatching(bool on);

    QString currentThemeId() const { return currentId_; }
    QString currentThemeDir() const { return currentDir_; }
    QString currentGeneratedPath() const { return currentGeneratedPath_; }
    QString lastMessage() const { return lastMessage_; }
    const QList<nyx::theme::Diagnostic>& lastErrors() const { return lastErrors_; }
    const nyx::theme::Report& lastReport() const { return lastReport_; }
    bool themeShown() const { return !currentTheme_.isNull(); }
    QQuickWindow* currentWindow() const { return currentTheme_; }
    // Silhouette declared by the active theme (window.shape); empty when the
    // window is rectangular. Used for native hit-testing and screenshots.
    QRegion currentShape() const { return currentShape_; }

signals:
    void themeChanged(const QString& id);
    void themeRejected(const QString& message);

private:
    bool instantiate(const QByteArray& source, const QString& qmlPath, QQuickWindow** window,
                     QString* message);
    void refreshWatchPaths();

    QQmlApplicationEngine* engine_ = nullptr;
    PlayerClient* player_ = nullptr;
    ThemeBridge* bridge_ = nullptr;
    QStringList searchDirs_;
    QFileSystemWatcher watcher_;
    QTimer debounce_;
    QPointer<QQuickWindow> currentTheme_;
    QString currentId_;
    QString currentDir_;
    QString currentGeneratedPath_;
    QRegion currentShape_;
    int generation_ = 0;
    bool watching_ = false;
    QString lastMessage_;
    QList<nyx::theme::Diagnostic> lastErrors_;
    nyx::theme::Report lastReport_;
};
