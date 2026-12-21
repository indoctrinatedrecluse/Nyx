//
// The host owns the window and the theme runtime; the player core lives in
// nyx-core and is reached over the versioned local channel. A theme pack is
// validated and compiled into QML before it runs; when no pack is usable the
// built-in FallbackSurface takes over (project brief, sections 3.3 and 3.6).

#include "nyx_api.h"
#include "hostsettings.h"
#include "playerclient.h"
#include "shellintegration.h"
#include "themebridge.h"
#include "themecatalog.h"
#include "thememanager.h"
#include "windowshape.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QRegion>
#include <QString>
#include <QStringList>
#include <QSystemTrayIcon>
#include <QTextStream>
#include <QTimer>
#include <QVariant>

#include <cstdlib>
#include <functional>

#ifdef Q_OS_WIN
#include <windows.h>
#include <cstdio>
#endif

namespace {

struct Options {
    QString theme;
    QStringList themesDirs;
    QStringList files;
    QString validateSpec;
    QString screenshot;
    int screenshotDelayMs = 1500;
    bool listThemes = false;
    bool validate = false;
    bool catalogue = false;
    bool noWatch = false;
    bool noShell = false;
    bool noSingleInstance = false;
    bool picker = false;
    bool drawer = false;
    bool widget = false;
    bool help = false;
};

void setIdentity()
{
    QCoreApplication::setApplicationName(QStringLiteral("Nyx"));
    QCoreApplication::setOrganizationName(QStringLiteral("Nyx"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.4.0"));
}

// nyx-host is built as a GUI-subsystem executable. When it is started from a
// console or a script with --list-themes / --validate / --catalogue we borrow
// the parent console so the output is visible; redirected pipes already work
// as-is.
void ensureConsole()
{
#ifdef Q_OS_WIN
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out == nullptr || out == INVALID_HANDLE_VALUE) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            FILE* stream = nullptr;
            freopen_s(&stream, "CONOUT$", "w", stdout);
            freopen_s(&stream, "CONOUT$", "w", stderr);
        }
    }
#endif
}

void printUsage(QTextStream& out)
{
    out << "nyx-host - theme-driven music player host\n\n"
           "Usage: nyx-host [options] [files...]\n\n"
           "  --theme <id|dir>     Load this theme pack (default: last used, else first valid pack)\n"
           "  --themes-dir <dir>   Search <dir> for theme packs instead of the default\n"
           "                       locations (repeatable)\n"
           "  --list-themes        List discovered theme packs and exit\n"
           "  --validate <id|dir>  Validate a theme pack and exit (non-zero on errors)\n"
           "  --catalogue          Print the theme component catalogue as JSON and exit\n"
           "  --no-watch           Do not hot-reload when the active pack's files change\n"
           "  --no-shell           Do not bind SMTC media keys or taskbar thumbnail buttons\n"
           "  --no-single-instance Do not hand off to (or listen for) a running host instance\n"
           "  --picker             Open the visual theme pack picker window (Ctrl+T)\n"
           "  --drawer             Open the media drawer (playlists, audio output, library, art) (Ctrl+L)\n"
           "  --widget             Open the floating always-on-top Picture-in-Picture mini-widget (Ctrl+W)\n"
           "  --screenshot <file>  Save the rendered window to a PNG file once and exit\n"
           "  --screenshot-delay <ms>  Wait this long before taking the screenshot (default 1500)\n"
           "  --help               Show this text\n\n"
           "Positional file arguments open in the running host (single instance): the\n"
           "first file replaces the queue and plays, the rest are appended.\n\n"
           "Default theme locations: <exe>/themes and %APPDATA%/Nyx/themes\n"
           "State and settings live under %APPDATA%/Nyx (override: NYX_SETTINGS_DIR).\n";
    out.flush();
}

QStringList defaultSearchDirs()
{
    QStringList dirs;
    dirs << QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("themes"));
    const QString appData = qEnvironmentVariable("APPDATA");
    if (!appData.isEmpty()) dirs << QDir(appData).absoluteFilePath(QStringLiteral("Nyx/themes"));
    return dirs;
}

bool parseArgs(int argc, char* argv[], Options* opts, QString* error)
{
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (!arg.startsWith(QLatin1Char('-'))) {
            opts->files << arg;
            continue;
        }
        QString key = arg;
        QString inlineValue;
        if (arg.startsWith(QLatin1String("--"))) {
            const int eq = arg.indexOf(QLatin1Char('='));
            if (eq > 0) {
                key = arg.left(eq);
                inlineValue = arg.mid(eq + 1);
            }
        }
        auto takeValue = [&](QString* out) -> bool {
            if (!inlineValue.isEmpty()) {
                *out = inlineValue;
                return true;
            }
            if (i + 1 >= argc) return false;
            *out = QString::fromLocal8Bit(argv[++i]);
            return true;
        };
        if (key == QLatin1String("--theme")) {
            if (!takeValue(&opts->theme)) {
                *error = QStringLiteral("--theme needs a pack id or directory");
                return false;
            }
        } else if (key == QLatin1String("--themes-dir")) {
            QString dir;
            if (!takeValue(&dir)) {
                *error = QStringLiteral("--themes-dir needs a directory");
                return false;
            }
            opts->themesDirs << dir;
        } else if (key == QLatin1String("--validate")) {
            if (!takeValue(&opts->validateSpec)) {
                *error = QStringLiteral("--validate needs a pack id or directory");
                return false;
            }
            opts->validate = true;
        } else if (key == QLatin1String("--list-themes")) {
            opts->listThemes = true;
        } else if (key == QLatin1String("--catalogue")) {
            opts->catalogue = true;
        } else if (key == QLatin1String("--no-watch")) {
            opts->noWatch = true;
        } else if (key == QLatin1String("--no-shell")) {
            opts->noShell = true;
        } else if (key == QLatin1String("--no-single-instance")) {
            opts->noSingleInstance = true;
        } else if (key == QLatin1String("--picker")) {
            opts->picker = true;
        } else if (key == QLatin1String("--drawer")) {
            opts->drawer = true;
        } else if (key == QLatin1String("--widget")) {
            opts->widget = true;
        } else if (key == QLatin1String("--screenshot")) {
            if (!takeValue(&opts->screenshot)) {
                *error = QStringLiteral("--screenshot needs an output PNG path");
                return false;
            }
        } else if (key == QLatin1String("--screenshot-delay")) {
            QString delayText;
            if (!takeValue(&delayText)) {
                *error = QStringLiteral("--screenshot-delay needs a number of milliseconds");
                return false;
            }
            bool okDelay = false;
            const int delay = delayText.toInt(&okDelay);
            if (!okDelay || delay < 0) {
                *error = QStringLiteral("--screenshot-delay needs a non-negative integer");
                return false;
            }
            opts->screenshotDelayMs = delay;
        } else if (key == QLatin1String("--help") || key == QLatin1String("-h")) {
            opts->help = true;
        } else {
            *error = QStringLiteral("unknown argument \"%1\"").arg(arg);
            return false;
        }
    }
    return true;
}

bool isCliMode(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QLatin1String("--list-themes") || arg == QLatin1String("--validate")
            || arg.startsWith(QLatin1String("--validate=")) || arg == QLatin1String("--catalogue")
            || arg == QLatin1String("--help") || arg == QLatin1String("-h")) {
            return true;
        }
    }
    return false;
}

int runCli(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    setIdentity();
    QTextStream out(stdout);
    QTextStream errStream(stderr);

    Options opts;
    QString error;
    if (!parseArgs(argc, argv, &opts, &error)) {
        errStream << "nyx-host: " << error << "\n\n";
        printUsage(errStream);
        return 2;
    }
    if (opts.help) {
        printUsage(out);
        return 0;
    }
    if (opts.catalogue) {
        const QByteArray json = QJsonDocument(nyx::theme::catalogueJson()).toJson(QJsonDocument::Indented);
        QFile stdoutFile;
        if (!stdoutFile.open(stdout, QIODevice::WriteOnly)) {
            errStream << "nyx-host: cannot write the catalogue to stdout\n";
            return 1;
        }
        stdoutFile.write(json);
        stdoutFile.flush();
        return 0;
    }
    const QStringList dirs = opts.themesDirs.isEmpty() ? defaultSearchDirs() : opts.themesDirs;

    if (opts.validate) {
        ThemeManager::Entry entry;
        if (!ThemeManager::resolveIn(dirs, opts.validateSpec, &entry)) {
            errStream << "nyx-host: theme \"" << opts.validateSpec << "\" was not found\n";
            return 1;
        }
        if (!entry.valid) {
            errStream << entry.error << "\n";
            return 1;
        }
        nyx::theme::Manifest manifest;
        QList<nyx::theme::Diagnostic> errors;
        if (!nyx::theme::readManifest(entry.dir, &manifest, &errors)) {
            for (const nyx::theme::Diagnostic& d : errors) errStream << d.toString() << "\n";
            return 1;
        }
        const nyx::theme::BuildResult result = nyx::theme::buildTheme(entry.dir, manifest);
        if (!result.ok) {
            for (const nyx::theme::Diagnostic& d : result.errors) errStream << d.toString() << "\n";
            return 1;
        }
        out << result.report.summary() << "\n";
        return 0;
    }

    // --list-themes
    const QList<ThemeManager::Entry> entries = ThemeManager::scanDirs(dirs);
    if (entries.isEmpty()) {
        out << "no themes found in: ";
        for (int i = 0; i < dirs.size(); ++i) out << (i ? ", " : "") << QDir::toNativeSeparators(dirs.at(i));
        out << "\n";
        return 0;
    }
    for (const ThemeManager::Entry& entry : entries) {
        if (entry.valid) {
            out << entry.id << "  " << entry.version << "  " << entry.name << "  "
                << QDir::toNativeSeparators(entry.dir) << "\n";
        } else {
            out << "(invalid)  " << QDir::toNativeSeparators(entry.dir) << "\n  " << entry.error << "\n";
        }
    }
    return 0;
}

int runGui(int argc, char* argv[])
{
    QApplication app(argc, argv);
    setIdentity();
    // Themes own the window chrome, but the taskbar/alt-tab entry keeps the
    // app's own Nyx icon.
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/nyx.png")));
    QTextStream out(stdout);
    QTextStream errStream(stderr);

    Options opts;
    QString error;
    if (!parseArgs(argc, argv, &opts, &error)) {
        errStream << "nyx-host: " << error << "\n\n";
        printUsage(errStream);
        return 2;
    }
    if (opts.help) {
        printUsage(out);
        return 0;
    }
    const QStringList dirs = opts.themesDirs.isEmpty() ? defaultSearchDirs() : opts.themesDirs;
    const HostSettings saved = loadHostSettings();

    // Single-instance hand-off: a second launch forwards its files to the
    // running host (or asks it to come forward) and exits. Capture runs and
    // --no-single-instance stay independent.
    const QString instanceName = QStringLiteral("nyx-host-instance");
    const bool useSingleInstance = opts.screenshot.isEmpty() && !opts.noSingleInstance;
    if (useSingleInstance && SingleInstance::forwardIfRunning(instanceName, opts.files)) return 0;
    SingleInstance instance;
    if (useSingleInstance) instance.listen(instanceName);

    PlayerClient playerClient;
    ThemeBridge bridge(&playerClient);
    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        []() { QCoreApplication::exit(EXIT_FAILURE); }, Qt::QueuedConnection);
    engine.rootContext()->setContextProperty(QStringLiteral("player"), &playerClient);
    engine.rootContext()->setContextProperty(QStringLiteral("nyx"), &bridge);

    ThemeManager manager(&engine, &playerClient, &bridge);
    for (const QString& dir : dirs) manager.addSearchDir(dir);

    // Process-wide native filter: click-through hit-testing for the theme
    // silhouette (WM_NCHITTEST).
    qApp->installNativeEventFilter(&windowShapeFilter());

    auto reportFailure = [&errStream](const QString& label, const QString& reason) {
        errStream << "nyx-host: theme " << label << " was rejected:\n" << reason << "\n";
        errStream.flush();
    };

    auto tryLoad = [&](const QString& idOrDir, bool reportMissing) -> bool {
        ThemeManager::Entry entry;
        if (!manager.resolve(idOrDir, &entry)) {
            if (reportMissing) {
                errStream << "nyx-host: theme \"" << idOrDir << "\" was not found\n";
                errStream.flush();
            }
            return false;
        }
        if (manager.load(entry)) return true;
        reportFailure(QStringLiteral("\"%1\"").arg(idOrDir), manager.lastMessage());
        return false;
    };

    bool themeShown = false;
    if (!opts.theme.isEmpty()) {
        themeShown = tryLoad(opts.theme, true);
    } else {
        if (!saved.themeId.isEmpty()) themeShown = tryLoad(saved.themeId, false);
        if (!themeShown) {
            const QList<ThemeManager::Entry> entries = manager.scan();
            for (const ThemeManager::Entry& entry : entries) {
                if (!entry.valid) continue;
                if (manager.load(entry)) {
                    themeShown = true;
                    break;
                }
                reportFailure(QStringLiteral("\"%1\"").arg(entry.id), manager.lastMessage());
            }
        }
    }

    QPointer<QQuickWindow> activeWindow;
    double currentOpacity = saved.opacity;
    const bool useShell = !opts.noShell && opts.screenshot.isEmpty();
    ShellIntegration shell(&playerClient);

    // File arguments: the first opens (replaces the queue and plays), the rest
    // are appended. They may arrive from the command line before the core is
    // connected or later from a second launch over the single-instance channel.
    QStringList pendingFiles = opts.files;
    bool pendingActivate = false;
    auto flushPendingFiles = [&]() {
        if (!playerClient.connected()) return;
        if (!pendingFiles.isEmpty()) {
            const QStringList files = pendingFiles;
            pendingFiles.clear();
            playerClient.playFile(files.constFirst());
            for (int i = 1; i < files.size(); ++i) playerClient.enqueuePath(files.at(i));
        }
        if (pendingActivate) {
            pendingActivate = false;
            if (activeWindow) {
                activeWindow->show();
                activeWindow->raise();
                activeWindow->requestActivate();
            }
        }
    };
    QObject::connect(&playerClient, &PlayerClient::connectedChanged, &app, flushPendingFiles);
    QObject::connect(&instance, &SingleInstance::activated, &app, [&](const QStringList& files) {
        pendingFiles += files;
        pendingActivate = true;
        flushPendingFiles();
    });

    auto bindWindow = [&](QQuickWindow* window, bool restorePosition) {
        if (!window) return;
        window->setOpacity(qBound(0.2, currentOpacity, 1.0));
        if (restorePosition && saved.hasPosition) window->setPosition(saved.position);
        QObject::connect(window, &QWindow::opacityChanged, &app,
                         [&currentOpacity](qreal opacity) { currentOpacity = opacity; });
        activeWindow = window;
        bridge.setWindow(window);
        if (useShell) shell.attach(window);
        flushPendingFiles();
    };

    if (themeShown) {
        out << "[host] theme loaded: " << manager.currentThemeId() << "\n"
            << manager.lastReport().summary() << "\n";
        out.flush();
        manager.setWatching(!opts.noWatch);
        QObject::connect(&manager, &ThemeManager::themeChanged, &app,
                         [&out, &manager, &bindWindow](const QString& id) {
                             out << "[host] theme reloaded: " << id << "\n"
                                 << manager.lastReport().summary() << "\n";
                             out.flush();
                             bindWindow(manager.currentWindow(), false);
                         });
        QObject::connect(&manager, &ThemeManager::themeRejected, &app,
                         [&errStream](const QString& message) {
                             errStream << "[host] reload rejected; keeping the theme on screen:\n"
                                       << message << "\n";
                             errStream.flush();
                         });
        bindWindow(manager.currentWindow(), true);
    } else {
        out << "[host] no usable theme; using the built-in surface\n";
        out.flush();
        engine.setInitialProperties({
            {QStringLiteral("contractVersion"),
             QStringLiteral("%1.%2").arg(nyx::api::kContractMajor).arg(nyx::api::kContractMinor)},
            {QStringLiteral("player"), QVariant::fromValue(static_cast<QObject*>(&playerClient))},
        });
        engine.loadFromModule("Nyx.Host", "FallbackSurface");
        if (engine.rootObjects().isEmpty()) return EXIT_FAILURE;
        QQuickWindow* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
        bindWindow(window, true);
    }

    auto publishThemes = [&]() {
        QVariantList items;
        const QList<ThemeManager::Entry> entries = manager.scan();
        for (const ThemeManager::Entry& entry : entries) {
            QVariantMap m;
            m.insert(QStringLiteral("id"), entry.id);
            m.insert(QStringLiteral("name"), entry.name);
            m.insert(QStringLiteral("version"), entry.version);
            m.insert(QStringLiteral("dir"), entry.dir);
            m.insert(QStringLiteral("valid"), entry.valid);
            m.insert(QStringLiteral("error"), entry.error);
            const QString prev = QDir(entry.dir).absoluteFilePath(QStringLiteral("assets/preview.png"));
            if (QFileInfo::exists(prev)) m.insert(QStringLiteral("previewUrl"), QUrl::fromLocalFile(prev).toString());
            items.append(m);
        }
        bridge.setThemes(items, manager.currentThemeId());
    };
    publishThemes();

    QObject::connect(&bridge, &ThemeBridge::refreshThemesRequested, &app, publishThemes);
    QObject::connect(&bridge, &ThemeBridge::reloadRequested, &app, [&]() {
        if (manager.reload()) {
            bridge.setThemeNotice(QString());
            publishThemes();
        } else {
            bridge.setThemeNotice(manager.lastMessage());
        }
    });
    QObject::connect(&bridge, &ThemeBridge::themeRequested, &app, [&](const QString& idOrPath) {
        if (tryLoad(idOrPath, true)) {
            bridge.setThemeNotice(QString());
            manager.setWatching(!opts.noWatch);
            publishThemes();
        } else {
            bridge.setThemeNotice(manager.lastMessage());
        }
    });

    QPointer<QQuickWindow> pickerWindow;
    QPointer<QQuickWindow> drawerWindow;
    QPointer<QQuickWindow> widgetWindow;

    auto togglePicker = [&]() {
        if (!pickerWindow) {
            engine.setInitialProperties({
                {QStringLiteral("nyxBridge"), QVariant::fromValue(static_cast<QObject*>(&bridge))},
            });
            engine.loadFromModule("Nyx.Host", "ThemePicker");
            if (!engine.rootObjects().isEmpty())
                pickerWindow = qobject_cast<QQuickWindow*>(engine.rootObjects().constLast());
        }
        if (!pickerWindow) return;
        if (pickerWindow->isVisible()) pickerWindow->hide();
        else { pickerWindow->show(); pickerWindow->raise(); pickerWindow->requestActivate(); }
    };

    auto toggleDrawer = [&]() {
        if (!drawerWindow) {
            engine.setInitialProperties({
                {QStringLiteral("player"), QVariant::fromValue(static_cast<QObject*>(&playerClient))},
                {QStringLiteral("nyxBridge"), QVariant::fromValue(static_cast<QObject*>(&bridge))},
            });
            engine.loadFromModule("Nyx.Host", "MediaDrawer");
            if (!engine.rootObjects().isEmpty())
                drawerWindow = qobject_cast<QQuickWindow*>(engine.rootObjects().constLast());
        }
        if (!drawerWindow) return;
        if (drawerWindow->isVisible()) drawerWindow->hide();
        else { drawerWindow->show(); drawerWindow->raise(); drawerWindow->requestActivate(); }
    };

    auto toggleWidget = [&]() {
        if (!widgetWindow) {
            engine.setInitialProperties({
                {QStringLiteral("player"), QVariant::fromValue(static_cast<QObject*>(&playerClient))},
                {QStringLiteral("nyxBridge"), QVariant::fromValue(static_cast<QObject*>(&bridge))},
            });
            engine.loadFromModule("Nyx.Host", "MiniWidget");
            if (!engine.rootObjects().isEmpty())
                widgetWindow = qobject_cast<QQuickWindow*>(engine.rootObjects().constLast());
        }
        if (!widgetWindow) return;
        if (widgetWindow->isVisible()) widgetWindow->hide();
        else { widgetWindow->show(); widgetWindow->raise(); }
    };

    QObject::connect(&bridge, &ThemeBridge::togglePickerRequested, &app, togglePicker);
    QObject::connect(&bridge, &ThemeBridge::toggleDrawerRequested, &app, toggleDrawer);
    QObject::connect(&bridge, &ThemeBridge::switchToWidgetRequested, &app, [&]() {
        if (!widgetWindow || !widgetWindow->isVisible()) toggleWidget();
        if (activeWindow) activeWindow->hide();
    });
    QObject::connect(&bridge, &ThemeBridge::showMainWindowRequested, &app, [&]() {
        if (activeWindow) {
            activeWindow->show();
            activeWindow->raise();
            activeWindow->requestActivate();
        }
    });

    // Global in-app shortcuts (Ctrl+T picker, Ctrl+L drawer, Ctrl+W PiP widget)
    class ShortcutFilter : public QObject {
    public:
        std::function<void()> onPicker, onDrawer, onWidget;
    protected:
        bool eventFilter(QObject* obj, QEvent* event) override {
            Q_UNUSED(obj);
            if (event->type() == QEvent::KeyPress) {
                auto* ke = static_cast<QKeyEvent*>(event);
                if (ke->modifiers() == Qt::ControlModifier) {
                    if (ke->key() == Qt::Key_T && onPicker) { onPicker(); return true; }
                    if (ke->key() == Qt::Key_L && onDrawer) { onDrawer(); return true; }
                    if (ke->key() == Qt::Key_W && onWidget) { onWidget(); return true; }
                }
            }
            return false;
        }
    };
    ShortcutFilter shortcutFilter;
    shortcutFilter.onPicker = togglePicker;
    shortcutFilter.onDrawer = toggleDrawer;
    shortcutFilter.onWidget = toggleWidget;
    if (opts.screenshot.isEmpty()) app.installEventFilter(&shortcutFilter);

    if (opts.picker && opts.screenshot.isEmpty()) togglePicker();
    if (opts.drawer && opts.screenshot.isEmpty()) toggleDrawer();
    if (opts.widget) toggleWidget();

    // Drag-and-drop filter for .nyx themes, theme folders, and audio files
    class DropFilter : public QObject {
    public:
        std::function<void(const QList<QUrl>&)> onDrop;
    protected:
        bool eventFilter(QObject* obj, QEvent* event) override {
            Q_UNUSED(obj);
            if (event->type() == QEvent::DragEnter) {
                auto* de = static_cast<QDragEnterEvent*>(event);
                if (de->mimeData() && de->mimeData()->hasUrls()) {
                    de->acceptProposedAction();
                    return true;
                }
            } else if (event->type() == QEvent::Drop) {
                auto* de = static_cast<QDropEvent*>(event);
                if (de->mimeData() && de->mimeData()->hasUrls() && onDrop) {
                    onDrop(de->mimeData()->urls());
                    de->acceptProposedAction();
                    return true;
                }
            }
            return false;
        }
    };
    DropFilter dropFilter;
    dropFilter.onDrop = [&](const QList<QUrl>& urls) {
        QStringList audioFiles;
        for (const QUrl& u : urls) {
            if (!u.isLocalFile()) continue;
            const QFileInfo fi(u.toLocalFile());
            if (fi.isDir() || fi.suffix().compare(QLatin1String("nyx"), Qt::CaseInsensitive) == 0) {
                bridge.selectTheme(fi.absoluteFilePath());
            } else {
                audioFiles << fi.absoluteFilePath();
            }
        }
        if (!audioFiles.isEmpty()) {
            pendingFiles += audioFiles;
            flushPendingFiles();
        }
    };
    if (activeWindow) activeWindow->installEventFilter(&dropFilter);
    QObject::connect(&manager, &ThemeManager::themeChanged, &app, [&](const QString&) {
        if (activeWindow) activeWindow->installEventFilter(&dropFilter);
    });

    // System tray icon: switch between foreground theme and floating PiP widget
    QSystemTrayIcon tray;
    QMenu trayMenu;
    if (opts.screenshot.isEmpty() && useShell && QSystemTrayIcon::isSystemTrayAvailable()) {
        app.setQuitOnLastWindowClosed(false);
        tray.setIcon(QIcon(QStringLiteral(":/nyx.png")));
        tray.setToolTip(QStringLiteral("Nyx"));

        QAction* actShowFull = trayMenu.addAction(QStringLiteral("Show Full Theme"));
        QAction* actToWidget = trayMenu.addAction(QStringLiteral("Switch to Mini Widget"));
        QAction* actToggleWidget = trayMenu.addAction(QStringLiteral("Toggle Mini Widget (Ctrl+W)"));
        trayMenu.addSeparator();
        QMenu* themesSubmenu = trayMenu.addMenu(QStringLiteral("Switch Theme"));
        auto rebuildTrayThemes = [&, themesSubmenu]() {
            themesSubmenu->clear();
            const QString currentId = manager.currentThemeId();
            const QList<ThemeManager::Entry> entries = manager.scan();
            for (const ThemeManager::Entry& entry : entries) {
                if (!entry.valid) continue;
                QAction* a = themesSubmenu->addAction(entry.name.isEmpty() ? entry.id : entry.name);
                a->setCheckable(true);
                a->setChecked(entry.id == currentId);
                const QString id = entry.id;
                QObject::connect(a, &QAction::triggered, &app, [&bridge, id]() {
                    bridge.selectTheme(id);
                });
            }
        };
        rebuildTrayThemes();
        QObject::connect(&manager, &ThemeManager::themeChanged, &app, rebuildTrayThemes);
        QObject::connect(&bridge, &ThemeBridge::themesChanged, &app, rebuildTrayThemes);
        QAction* actPicker = trayMenu.addAction(QStringLiteral("Theme Picker… (Ctrl+T)"));
        QAction* actDrawer = trayMenu.addAction(QStringLiteral("Media Drawer… (Ctrl+L)"));
        trayMenu.addSeparator();
        QAction* actPlayPause = trayMenu.addAction(QStringLiteral("Play / Pause"));
        trayMenu.addSeparator();
        QAction* actQuit = trayMenu.addAction(QStringLiteral("Quit"));

        QObject::connect(actShowFull, &QAction::triggered, &app, [&]() {
            if (activeWindow) {
                activeWindow->show();
                activeWindow->raise();
                activeWindow->requestActivate();
            }
        });
        QObject::connect(actToWidget, &QAction::triggered, &app, [&]() {
            if (!widgetWindow || !widgetWindow->isVisible()) toggleWidget();
            if (activeWindow) activeWindow->hide();
        });
        QObject::connect(actToggleWidget, &QAction::triggered, &app, toggleWidget);
        QObject::connect(actPicker, &QAction::triggered, &app, togglePicker);
        QObject::connect(actDrawer, &QAction::triggered, &app, toggleDrawer);
        QObject::connect(actPlayPause, &QAction::triggered, &app, [&]() { playerClient.toggle(); });
        QObject::connect(actQuit, &QAction::triggered, &app, &QCoreApplication::quit);
        QObject::connect(&tray, &QSystemTrayIcon::activated, &app, [&](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::DoubleClick) {
                if (activeWindow && activeWindow->isVisible()) {
                    if (!widgetWindow || !widgetWindow->isVisible()) toggleWidget();
                    activeWindow->hide();
                } else if (activeWindow) {
                    activeWindow->show();
                    activeWindow->raise();
                    activeWindow->requestActivate();
                }
            }
        });
        tray.setContextMenu(&trayMenu);
        tray.show();
    }

    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [&]() {
        HostSettings snapshot;
        snapshot.themeId = manager.currentThemeId();
        if (activeWindow) {
            snapshot.hasPosition = true;
            snapshot.position = activeWindow->position();
            snapshot.opacity = activeWindow->opacity();
        } else {
            snapshot.opacity = currentOpacity;
        }
        saveHostSettings(snapshot);
    });

    // --screenshot renders for a moment, saves the window contents to a PNG and
    // exits; used to preview theme packs and to verify rendering without a
    // desktop session.
    if (!opts.screenshot.isEmpty()) {
        QTimer::singleShot(opts.screenshotDelayMs, &app, [&app, &engine, &manager, &widgetWindow, &out, &errStream, &opts]() {
            QQuickWindow* window = (opts.widget && widgetWindow) ? widgetWindow.data() : manager.currentWindow();
            if (!window && !engine.rootObjects().isEmpty())
                window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
            if (!window) {
                errStream << "nyx-host: no window to capture\n";
                errStream.flush();
                app.exit(1);
                return;
            }
            QImage image = window->grabWindow();
            // Apply the theme silhouette (if any) to the saved image's alpha so
            // the PNG shows the shaped silhouette rather than the bounding box.
            // The grab is sized in device pixels (display scaling) while the
            // shape is in logical window pixels, so render the region into an
            // alpha layer at the grab's scale and punch the image through it.
            // Both layers are pinned to a pixel ratio of 1 so the composite is
            // a plain pixel-to-pixel blend.
            QRegion mask = opts.widget ? QRegion() : manager.currentShape();
            if (mask.isEmpty()) mask = window->mask();
            if (!mask.isEmpty() && !image.isNull()) {
                const qreal scaleX = window->width() > 0 ? qreal(image.width()) / window->width() : 1.0;
                const qreal scaleY = window->height() > 0 ? qreal(image.height()) / window->height() : 1.0;
                image.setDevicePixelRatio(1.0);
                image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
                QImage alpha(image.size(), QImage::Format_ARGB32_Premultiplied);
                alpha.setDevicePixelRatio(1.0);
                alpha.fill(Qt::transparent);
                QPainter maskPainter(&alpha);
                maskPainter.setPen(Qt::NoPen);
                maskPainter.setBrush(Qt::white);
                maskPainter.scale(scaleX, scaleY);
                for (const QRect& rect : mask)
                    maskPainter.drawRect(rect);
                maskPainter.end();
                QPainter painter(&image);
                painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                painter.drawImage(0, 0, alpha);
                painter.end();
                image.setDevicePixelRatio(1.0);
            }
            if (image.isNull() || !image.save(opts.screenshot)) {
                errStream << "nyx-host: could not write screenshot to " << opts.screenshot << "\n";
                errStream.flush();
                app.exit(1);
                return;
            }
            out << "[host] screenshot: " << QDir::toNativeSeparators(opts.screenshot) << " ("
                << image.width() << "x" << image.height() << ")\n";
            out.flush();
            if (window) window->hide();
            QTimer::singleShot(0, &app, []() { QCoreApplication::exit(0); });
        });
    }

    return app.exec();
}

}  // namespace

int main(int argc, char* argv[])
{
    ensureConsole();
    if (isCliMode(argc, argv)) return runCli(argc, argv);
    return runGui(argc, argv);
}
