#include "thememanager.h"

#include "nyxarchive.h"
#include "themebridge.h"
#include "windowshape.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlError>
#include <QQuickWindow>
#include <QSet>
#include <QPainterPath>
#include <QPolygon>
#include <QRegion>
#include <QStandardPaths>
#include <QUrl>
#include <QVariant>

namespace {

QString formatDiagnostics(const QList<nyx::theme::Diagnostic>& errors)
{
    QStringList lines;
    for (const nyx::theme::Diagnostic& d : errors) lines << d.toString();
    return lines.join(QLatin1Char('\n'));
}

ThemeManager::Entry entryForDir(const QString& rawDir, bool reportMissingManifest)
{
    ThemeManager::Entry entry;
    const QFileInfo dirInfo(rawDir);
    entry.dir = dirInfo.absoluteFilePath();
    if (!dirInfo.exists() || !dirInfo.isDir()) {
        if (reportMissingManifest)
            entry.error = QStringLiteral("not a directory: %1").arg(QDir::toNativeSeparators(entry.dir));
        return entry;
    }
    nyx::theme::Manifest manifest;
    QList<nyx::theme::Diagnostic> errors;
    if (nyx::theme::readManifest(entry.dir, &manifest, &errors)) {
        entry.id = manifest.id;
        entry.name = manifest.name;
        entry.version = manifest.version;
        entry.valid = true;
    } else {
        entry.id = dirInfo.fileName();
        const QString text = formatDiagnostics(errors);
        entry.error = text.isEmpty() ? QStringLiteral("invalid manifest.json") : text;
    }
    return entry;
}

ThemeManager::Entry entryForArchive(const QString& archivePath)
{
    ThemeManager::Entry entry;
    const QFileInfo fi(archivePath);
    entry.dir = fi.absoluteFilePath();
    entry.id = fi.completeBaseName();
    QString extracted;
    QString err;
    if (!nyx::archive::extractToCache(fi.absoluteFilePath(), ThemeManager::cacheDir(), &extracted, &err)) {
        entry.error = err;
        return entry;
    }
    return entryForDir(extracted, true);
}

}  // namespace

ThemeManager::ThemeManager(QQmlApplicationEngine* engine, PlayerClient* player, ThemeBridge* bridge,
                           QObject* parent)
    : QObject(parent), engine_(engine), player_(player), bridge_(bridge)
{
    Q_UNUSED(player_);
    debounce_.setSingleShot(true);
    debounce_.setInterval(300);
    connect(&watcher_, &QFileSystemWatcher::fileChanged, this, [this]() { debounce_.start(); });
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this]() { debounce_.start(); });
    connect(&debounce_, &QTimer::timeout, this, [this]() {
        if (watching_) reload();
    });
}

QList<ThemeManager::Entry> ThemeManager::scanDirs(const QStringList& searchDirs)
{
    QList<Entry> entries;
    QSet<QString> seen;
    for (const QString& raw : searchDirs) {
        QDir dir(raw);
        if (!dir.exists()) continue;
        const QString self = dir.absolutePath();
        if (QFileInfo::exists(dir.absoluteFilePath(QStringLiteral("manifest.json")))) {
            if (!seen.contains(self)) {
                seen.insert(self);
                entries.append(entryForDir(self, true));
            }
            continue;
        }
        const QFileInfoList subs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo& sub : subs) {
            const QString abs = sub.absoluteFilePath();
            if (!QFileInfo::exists(abs + QStringLiteral("/manifest.json"))) continue;
            if (seen.contains(abs)) continue;
            seen.insert(abs);
            entries.append(entryForDir(abs, true));
        }
        const QFileInfoList archives = dir.entryInfoList(QStringList{QStringLiteral("*.nyx")}, QDir::Files, QDir::Name);
        for (const QFileInfo& arch : archives) {
            const QString abs = arch.absoluteFilePath();
            if (seen.contains(abs)) continue;
            seen.insert(abs);
            entries.append(entryForArchive(abs));
        }
    }
    return entries;
}

bool ThemeManager::resolveIn(const QStringList& searchDirs, const QString& idOrDir, Entry* out)
{
    if (idOrDir.isEmpty()) return false;
    const QFileInfo info(idOrDir);
    if (info.isDir()) {
        *out = entryForDir(info.absoluteFilePath(), true);
        return true;
    }
    if (info.isFile() && info.fileName() == QLatin1String("manifest.json")) {
        *out = entryForDir(info.absolutePath(), true);
        return true;
    }
    if (info.isFile() && info.suffix().compare(QLatin1String("nyx"), Qt::CaseInsensitive) == 0) {
        *out = entryForArchive(info.absoluteFilePath());
        return true;
    }
    const QList<Entry> entries = scanDirs(searchDirs);
    for (const Entry& entry : entries) {
        if (entry.valid && entry.id == idOrDir) {
            *out = entry;
            return true;
        }
    }
    for (const Entry& entry : entries) {
        if (entry.valid && QFileInfo(entry.dir).fileName() == idOrDir) {
            *out = entry;
            return true;
        }
    }
    return false;
}

QString ThemeManager::cacheDir()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (base.isEmpty()) base = QDir::temp().absoluteFilePath(QStringLiteral("nyx-host"));
    return QDir(base).absoluteFilePath(QStringLiteral("generated"));
}

void ThemeManager::addSearchDir(const QString& dir)
{
    const QString absolute = QDir(dir).absolutePath();
    if (!searchDirs_.contains(absolute)) searchDirs_.append(absolute);
}

QList<ThemeManager::Entry> ThemeManager::scan() const
{
    return scanDirs(searchDirs_);
}

bool ThemeManager::resolve(const QString& idOrDir, Entry* out) const
{
    return resolveIn(searchDirs_, idOrDir, out);
}

bool ThemeManager::instantiate(const QByteArray& source, const QString& qmlPath, QQuickWindow** window,
                               QString* message)
{
    // Feed the generated source to the engine directly, with the cache file as
    // its base URL. Loading it through that URL instead would make Qt 6.12
    // check the name against a cached listing of the cache directory, where a
    // freshly written generation is not listed yet, and reject it as a
    // "File name case mismatch" during hot reload.
    QQmlComponent component(engine_);
    component.setData(source, QUrl::fromLocalFile(qmlPath));
    if (component.isError()) {
        QStringList lines;
        for (const QQmlError& error : component.errors()) lines << error.toString();
        *message = QStringLiteral("generated QML failed to compile:\n") + lines.join(QLatin1Char('\n'));
        return false;
    }
    QObject* object = component.create();
    if (!object) {
        QStringList lines;
        for (const QQmlError& error : component.errors()) lines << error.toString();
        *message = QStringLiteral("generated QML failed to instantiate:\n") + lines.join(QLatin1Char('\n'));
        return false;
    }
    QQuickWindow* quickWindow = qobject_cast<QQuickWindow*>(object);
    if (!quickWindow) {
        delete object;
        *message = QStringLiteral("generated QML root is not a Window");
        return false;
    }
    *window = quickWindow;
    return true;
}

bool ThemeManager::load(const Entry& entry)
{
    lastErrors_.clear();
    lastMessage_.clear();
    if (!engine_) {
        lastMessage_ = QStringLiteral("no QML engine");
        emit themeRejected(lastMessage_);
        return false;
    }

    nyx::theme::Manifest manifest;
    if (!nyx::theme::readManifest(entry.dir, &manifest, &lastErrors_)) {
        lastMessage_ = formatDiagnostics(lastErrors_);
        emit themeRejected(lastMessage_);
        return false;
    }

    nyx::theme::BuildResult result = nyx::theme::buildTheme(entry.dir, manifest);
    lastReport_ = result.report;
    if (!result.ok) {
        lastErrors_ = result.errors;
        lastMessage_ = formatDiagnostics(lastErrors_);
        emit themeRejected(lastMessage_);
        return false;
    }

    const QString cacheRoot = cacheDir();
    if (!QDir().mkpath(cacheRoot)) {
        lastMessage_ = QStringLiteral("cannot create the theme cache directory %1")
                           .arg(QDir::toNativeSeparators(cacheRoot));
        emit themeRejected(lastMessage_);
        return false;
    }
    // Each successful build gets a fresh file name so the QML engine never
    // serves a stale compilation of an earlier revision of the same pack.
    ++generation_;
    QString safe = manifest.id;
    for (QChar& ch : safe) {
        if (!(ch.isLetterOrNumber() || ch == QLatin1Char('.') || ch == QLatin1Char('-')))
            ch = QLatin1Char('_');
    }
    if (safe.isEmpty()) safe = QStringLiteral("theme");
    const QString qmlPath = QDir(cacheRoot).absoluteFilePath(QStringLiteral("%1.%2.qml").arg(safe).arg(generation_));
    {
        QFile file(qmlPath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            lastMessage_ = QStringLiteral("cannot write generated QML to %1")
                               .arg(QDir::toNativeSeparators(qmlPath));
            emit themeRejected(lastMessage_);
            return false;
        }
        file.write(result.qml);
    }

    QQuickWindow* window = nullptr;
    if (!instantiate(result.qml, qmlPath, &window, &lastMessage_)) {
        QFile::remove(qmlPath);
        emit themeRejected(lastMessage_);
        return false;
    }
    window->hide();

    // Optional window shape: when the pack declares window.shape, build a
    // QRegion from its pieces. The region is not applied as a window mask (the
    // transparent aura around the artwork must stay renderable); instead the
    // native shape filter answers WM_NCHITTEST inside/outside it so the window
    // is click-through outside the silhouette, and screenshots use the region
    // for their alpha silhouette.
    currentShape_ = QRegion();
    if (const QVariant shapeVar = window->property("__shape"); shapeVar.isValid() && !shapeVar.isNull()) {
        const QVariantList pieces = shapeVar.toList();
        QRegion region;
        for (const QVariant& entry : pieces) {
            const QVariantMap piece = entry.toMap();
            const QString op = piece.value(QStringLiteral("op"), QStringLiteral("add")).toString();
            const QString type = piece.value(QStringLiteral("type"), QStringLiteral("rect")).toString();
            QRegion part;
            if (type == QLatin1String("rect")) {
                const QRectF rect(piece.value(QStringLiteral("x")).toDouble(), piece.value(QStringLiteral("y")).toDouble(),
                                  piece.value(QStringLiteral("w")).toDouble(), piece.value(QStringLiteral("h")).toDouble());
                const double radius = piece.value(QStringLiteral("radius"), 0.0).toDouble();
                if (radius > 0) {
                    QPainterPath path;
                    path.addRoundedRect(rect, radius, radius);
                    part = QRegion(path.toFillPolygon().toPolygon(), Qt::WindingFill);
                } else {
                    part = QRegion(rect.toAlignedRect());
                }
            } else if (type == QLatin1String("ellipse")) {
                QPainterPath path;
                path.addEllipse(QRectF(piece.value(QStringLiteral("x")).toDouble(), piece.value(QStringLiteral("y")).toDouble(),
                                       piece.value(QStringLiteral("w")).toDouble(), piece.value(QStringLiteral("h")).toDouble()));
                part = QRegion(path.toFillPolygon().toPolygon(), Qt::WindingFill);
            } else if (type == QLatin1String("polygon")) {
                QPolygon polygon;
                const QVariantList points = piece.value(QStringLiteral("points")).toList();
                for (const QVariant& pt : points) {
                    const QVariantList pair = pt.toList();
                    if (pair.size() == 2)
                        polygon << QPoint(qRound(pair.at(0).toDouble()), qRound(pair.at(1).toDouble()));
                }
                if (polygon.size() >= 3) part = QRegion(polygon, Qt::WindingFill);
            }
            if (part.isEmpty()) continue;
            if (op == QLatin1String("subtract")) region -= part;
            else region += part;
        }
        currentShape_ = region;
    }
    windowShapeFilter().setShape(window, currentShape_);

    lastReport_.generatedPath = QDir::toNativeSeparators(qmlPath);
    const QPointer<QQuickWindow> previous = currentTheme_;
    const QString previousPath = currentGeneratedPath_;

    currentTheme_ = window;
    currentId_ = manifest.id;
    currentDir_ = entry.dir;
    currentGeneratedPath_ = qmlPath;
    if (bridge_) bridge_->setWindow(window);
    window->show();
    window->raise();
    window->requestActivate();

    if (previous) {
        previous->hide();
        previous->deleteLater();
    }
    if (!previousPath.isEmpty() && previousPath != qmlPath) QFile::remove(previousPath);

    refreshWatchPaths();
    emit themeChanged(manifest.id);
    return true;
}

bool ThemeManager::reload()
{
    if (currentDir_.isEmpty() || !engine_) return false;
    Entry entry;
    entry.dir = currentDir_;
    const bool ok = load(entry);
    // Re-arm the watch paths in either case: a failed reload keeps the old
    // theme on screen, and the developer will likely fix the pack next.
    refreshWatchPaths();
    return ok;
}

void ThemeManager::setWatching(bool on)
{
    watching_ = on;
    if (!on) {
        debounce_.stop();
        const QStringList files = watcher_.files();
        if (!files.isEmpty()) watcher_.removePaths(files);
        const QStringList dirs = watcher_.directories();
        if (!dirs.isEmpty()) watcher_.removePaths(dirs);
        return;
    }
    refreshWatchPaths();
}

void ThemeManager::refreshWatchPaths()
{
    const QStringList files = watcher_.files();
    if (!files.isEmpty()) watcher_.removePaths(files);
    const QStringList dirs = watcher_.directories();
    if (!dirs.isEmpty()) watcher_.removePaths(dirs);
    if (!watching_ || currentDir_.isEmpty()) return;

    const auto addTree = [this](auto&& self, const QString& path) -> void {
        watcher_.addPath(path);
        const QDir dir(path);
        const QFileInfoList entries =
            dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
        for (const QFileInfo& info : entries) {
            if (info.isDir()) self(self, info.absoluteFilePath());
            else watcher_.addPath(info.absoluteFilePath());
        }
    };
    addTree(addTree, currentDir_);
}
