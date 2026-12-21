// nyx-host: entry point for the Qt Quick theme host.
//
// The host owns the window and the theme runtime; the player core lives in
// nyx-core and is reached over the versioned local channel. A theme pack is
// validated and compiled into QML before it runs; when no pack is usable the
// built-in FallbackSurface takes over (project brief, sections 3.3 and 3.6).

#include "nyx_api.h"
#include "playerclient.h"
#include "themebridge.h"
#include "thememanager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QRegion>
#include <QString>
#include <QStringList>
#include <QTextStream>
#include <QTimer>
#include <QVariant>

#include <cstdlib>

#ifdef Q_OS_WIN
#include <windows.h>
#include <cstdio>
#endif

namespace {

struct Options {
    QString theme;
    QStringList themesDirs;
    QString validateSpec;
    QString screenshot;
    int screenshotDelayMs = 1500;
    bool listThemes = false;
    bool validate = false;
    bool noWatch = false;
    bool help = false;
};

void setIdentity()
{
    QCoreApplication::setApplicationName(QStringLiteral("Nyx"));
    QCoreApplication::setOrganizationName(QStringLiteral("Nyx"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.3.0"));
}

// nyx-host is built as a GUI-subsystem executable. When it is started from a
// console or a script with --list-themes / --validate we borrow the parent
// console so the output is visible; redirected pipes already work as-is.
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
           "Usage: nyx-host [options]\n\n"
           "  --theme <id|dir>     Load this theme pack (default: first valid pack found)\n"
           "  --themes-dir <dir>   Search <dir> for theme packs instead of the default\n"
           "                       locations (repeatable)\n"
           "  --list-themes        List discovered theme packs and exit\n"
           "  --validate <id|dir>  Validate a theme pack and exit (non-zero on errors)\n"
           "  --no-watch           Do not hot-reload when the active pack's files change\n"
           "  --screenshot <file>  Save the rendered window to a PNG file once and exit\n"
           "  --screenshot-delay <ms>  Wait this long before taking the screenshot (default 1500)\n"
           "  --help               Show this text\n\n"
           "Default theme locations: <exe>/themes and %APPDATA%/Nyx/themes\n";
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
        } else if (key == QLatin1String("--no-watch")) {
            opts->noWatch = true;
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
            || arg.startsWith(QLatin1String("--validate=")) || arg == QLatin1String("--help")
            || arg == QLatin1String("-h")) {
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
    QGuiApplication app(argc, argv);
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

    auto reportFailure = [&errStream](const QString& label, const QString& reason) {
        errStream << "nyx-host: theme " << label << " was rejected:\n" << reason << "\n";
        errStream.flush();
    };

    bool themeShown = false;
    if (!opts.theme.isEmpty()) {
        ThemeManager::Entry entry;
        if (!manager.resolve(opts.theme, &entry)) {
            errStream << "nyx-host: theme \"" << opts.theme << "\" was not found\n";
            errStream.flush();
        } else if (manager.load(entry)) {
            themeShown = true;
        } else {
            reportFailure(QStringLiteral("\"%1\"").arg(opts.theme), manager.lastMessage());
        }
    } else {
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

    if (themeShown) {
        out << "[host] theme loaded: " << manager.currentThemeId() << "\n"
            << manager.lastReport().summary() << "\n";
        out.flush();
        manager.setWatching(!opts.noWatch);
        QObject::connect(&manager, &ThemeManager::themeChanged, &app, [&out, &manager](const QString& id) {
            out << "[host] theme reloaded: " << id << "\n"
                << manager.lastReport().summary() << "\n";
            out.flush();
        });
        QObject::connect(&manager, &ThemeManager::themeRejected, &app,
                         [&errStream](const QString& message) {
                             errStream << "[host] reload rejected; keeping the theme on screen:\n"
                                       << message << "\n";
                             errStream.flush();
                         });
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
    }

    // --screenshot renders for a moment, saves the window contents to a PNG and
    // exits; used to preview theme packs and to verify rendering without a
    // desktop session.
    if (!opts.screenshot.isEmpty()) {
        QTimer::singleShot(opts.screenshotDelayMs, &app, [&app, &engine, &manager, &out, &errStream, &opts]() {
            QQuickWindow* window = manager.currentWindow();
            if (!window && !engine.rootObjects().isEmpty())
                window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst());
            if (!window) {
                errStream << "nyx-host: no window to capture\n";
                errStream.flush();
                app.exit(1);
                return;
            }
            QImage image = window->grabWindow();
            // Apply the window mask (if any) to the saved image's alpha so the
            // PNG shows the shaped silhouette rather than the bounding box. The
            // grab is sized in device pixels (display scaling) while the mask is
            // in logical window pixels, so render the region into an alpha layer
            // at the grab's scale and punch the image through it. Both layers are
            // pinned to a pixel ratio of 1 so the composite is a plain
            // pixel-to-pixel blend.
            const QRegion mask = window->mask();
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
