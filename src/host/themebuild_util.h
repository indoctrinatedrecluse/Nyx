#pragma once

#include <QString>

// Shared text, line-location, api-version range and pack-path safety helpers
// used by the theme builder (split out of themebuilder.cpp).
namespace nyx::theme {

QString qmlString(const QString& text);
QString qmlNumber(double value);
QString pad(int indent);
void emitLine(QString& sink, int indent, const QString& text);

int lineAt(const QString& raw, int index);
int findLine(const QString& raw, const QString& needle, int from = 0);
int findElementLine(const QString& raw, const QString& id);
int findKeyLine(const QString& raw, const QString& key, int from = 0);

bool isColor(const QString& text);
QString sanitizeId(const QString& id);

bool parseVersion(const QString& text, int* major, int* minor, bool* wildcard);
int compareVersion(int aMajor, int aMinor, int bMajor, int bMinor);
bool apiRangeSatisfies(const QString& range, const QString& hostApiVersion, QString* why);

bool readTextFile(const QString& absolutePath, QString* out);
bool resolveInsidePack(const QString& packDir, const QString& relative, QString* absolute,
                       QString* absoluteCanonical);

}  // namespace nyx::theme
