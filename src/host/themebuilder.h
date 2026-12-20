#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// Turns a validated theme pack into QML for the curated Nyx.Host primitive
// registry. Everything in a standard-tier pack is inspected before it runs:
// readManifest checks the package metadata, buildTheme resolves every binding
// and command against the component catalogue (themecatalog.h) and assembles
// the interface tree. A pack with errors yields no QML at all, so a rejected
// theme can never replace the one already on screen.

namespace nyx::theme {

struct Diagnostic {
    QString file;    // relative to the pack, e.g. "interface/main.theme"
    int line = 0;
    QString where;   // e.g. "elements[2] \"deck.vu\": bind.value"
    QString message;

    QString toString() const;
};

struct Manifest {
    QString dir;         // absolute pack directory
    QString id;
    QString name;
    QString version;
    QString api;
    QString tier;
    QString entry;
    QString author;
    QString description;
    QString preview;
    QStringList permissions;
    QStringList absentSlots;
};

struct Report {
    QString themeId;
    QString themeName;
    QString version;
    QString packDir;
    QString generatedPath;
    QStringList documents;
    QStringList filledSlots;
    QStringList absentSlots;
    QStringList substitutedSlots;
    QStringList notes;
    int elements = 0;
    int bindings = 0;
    int commands = 0;
    int parts = 0;
    int shapePieces = 0;
    qint64 buildMs = 0;

    QString summary() const;
};

struct BuildResult {
    bool ok = false;
    QByteArray qml;
    QList<Diagnostic> errors;
    Report report;
};

// Validates manifest.json of the pack at packDir. On failure returns false and
// fills errors with located diagnostics.
bool readManifest(const QString& packDir, Manifest* manifest, QList<Diagnostic>* errors);

// Validates the whole pack and generates QML. The returned QML is only usable
// when ok is true.
BuildResult buildTheme(const QString& packDir, const Manifest& manifest);

}  // namespace nyx::theme
