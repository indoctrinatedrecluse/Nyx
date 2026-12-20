// nyx-host: entry point for the Qt Quick theme host.
//
// Scaffolding only. This process is where themes will run; the core lives in
// nyx-core and is reached over the versioned local channel. Nothing in this
// process may own playback state, the audio device or SMTC.
//
// Next steps here (project brief, sections 3.4 and 12): the theme loader,
// manifest validation and the binding resolver, each replaced by a real
// implementation when its spike runs.

#include "nyx_api.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QObject>
#include <QString>
#include <QVariant>

#include <cstdlib>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("Nyx"));
    QGuiApplication::setOrganizationName(QStringLiteral("Nyx"));

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        []() { QCoreApplication::exit(EXIT_FAILURE); }, Qt::QueuedConnection);

    // The built-in fallback surface, used until a theme is loaded (brief section 3.3).
    engine.setInitialProperties({
        {QStringLiteral("contractVersion"),
         QStringLiteral("%1.%2").arg(nyx::api::kContractMajor).arg(nyx::api::kContractMinor)},
    });
    engine.loadFromModule("Nyx.Host", "FallbackSurface");

    return app.exec();
}
