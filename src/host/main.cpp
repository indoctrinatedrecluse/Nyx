// nyx-host: entry point for the Qt Quick theme host.
//
// This process is where themes will run; the core lives in nyx-core and is
// reached over the versioned local channel. Nothing in this process may own
// playback state, the audio device or SMTC.
//
// For the POC the built-in surface is a functional player: PlayerClient mirrors
// the core's state and forwards input as commands. The theme loader, manifest
// validation and binding resolver replace the built-in surface next (project
// brief, sections 3.4 and 12).

#include "nyx_api.h"
#include "playerclient.h"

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
    QGuiApplication::setApplicationVersion(QStringLiteral("0.1.0"));

    PlayerClient playerClient;

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        []() { QCoreApplication::exit(EXIT_FAILURE); }, Qt::QueuedConnection);

    // The built-in surface, used until a theme is loaded (brief section 3.3).
    engine.setInitialProperties({
        {QStringLiteral("contractVersion"),
         QStringLiteral("%1.%2").arg(nyx::api::kContractMajor).arg(nyx::api::kContractMinor)},
        {QStringLiteral("player"), QVariant::fromValue(static_cast<QObject*>(&playerClient))},
    });
    engine.loadFromModule("Nyx.Host", "FallbackSurface");
    if (engine.rootObjects().isEmpty()) return EXIT_FAILURE;

    return app.exec();
}
