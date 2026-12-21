#pragma once

#include <QPoint>
#include <QString>

// Host settings persisted next to the core's state in %APPDATA%/Nyx (or
// NYX_SETTINGS_DIR when set): the last theme, the window position and the
// window opacity. The core owns playback state; this file only covers the
// host's own presentation choices.
struct HostSettings {
    QString themeId;
    bool hasPosition = false;
    QPoint position;
    double opacity = 1.0;
};

QString settingsDir();
HostSettings loadHostSettings();
bool saveHostSettings(const HostSettings& settings);
