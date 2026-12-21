#include "hostsettings.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace {

const QString kHostFile = QStringLiteral("host.json");

}  // namespace

QString settingsDir()
{
    const QString overrideDir = qEnvironmentVariable("NYX_SETTINGS_DIR");
    if (!overrideDir.trimmed().isEmpty()) return QDir(overrideDir).absolutePath();
    const QString appData = qEnvironmentVariable("APPDATA");
    if (!appData.isEmpty()) return QDir(appData).absoluteFilePath(QStringLiteral("Nyx"));
    QString fallback = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (fallback.isEmpty()) fallback = QDir::home().absoluteFilePath(QStringLiteral(".nyx"));
    return fallback;
}

HostSettings loadHostSettings()
{
    HostSettings settings;
    QFile file(QDir(settingsDir()).absoluteFilePath(kHostFile));
    if (!file.open(QIODevice::ReadOnly)) return settings;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) return settings;
    const QJsonObject root = document.object();
    settings.themeId = root.value(QStringLiteral("theme")).toString();
    const QJsonValue position = root.value(QStringLiteral("position"));
    if (position.isObject()) {
        const QJsonObject p = position.toObject();
        if (p.contains(QStringLiteral("x")) && p.contains(QStringLiteral("y"))) {
            settings.hasPosition = true;
            settings.position = QPoint(p.value(QStringLiteral("x")).toInt(), p.value(QStringLiteral("y")).toInt());
        }
    }
    settings.opacity = qBound(0.2, root.value(QStringLiteral("opacity")).toDouble(1.0), 1.0);
    return settings;
}

bool saveHostSettings(const HostSettings& settings)
{
    const QString dir = settingsDir();
    if (!QDir().mkpath(dir)) return false;
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("theme"), settings.themeId);
    if (settings.hasPosition) {
        QJsonObject position;
        position.insert(QStringLiteral("x"), settings.position.x());
        position.insert(QStringLiteral("y"), settings.position.y());
        root.insert(QStringLiteral("position"), position);
    }
    root.insert(QStringLiteral("opacity"), qBound(0.2, settings.opacity, 1.0));
    QFile file(QDir(dir).absoluteFilePath(kHostFile));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}
