#include "themebuild_util.h"

#include "nyx_theme.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>

namespace nyx::theme {

QString qmlString(const QString& text)
{
    QString out;
    out.reserve(text.size() + 2);
    out += QLatin1Char('"');
    for (const QChar ch : text) {
        switch (ch.unicode()) {
        case '\\': out += QStringLiteral("\\\\"); break;
        case '"': out += QStringLiteral("\\\""); break;
        case '\n': out += QStringLiteral("\\n"); break;
        case '\r': out += QStringLiteral("\\r"); break;
        case '\t': out += QStringLiteral("\\t"); break;
        default:
            if (ch.unicode() < 0x20)
                out += QStringLiteral("\\u")
                           + QString::number(ch.unicode(), 16).rightJustified(4, QLatin1Char('0'));
            else
                out += ch;
        }
    }
    out += QLatin1Char('"');
    return out;
}

QString qmlNumber(double value)
{
    return QString::number(value, 'g', 15);
}

QString pad(int indent)
{
    return QString(indent * 4, QLatin1Char(' '));
}

void emitLine(QString& sink, int indent, const QString& text)
{
    sink += pad(indent);
    sink += text;
    sink += QLatin1Char('\n');
}

int lineAt(const QString& raw, int index)
{
    if (index < 0) return 0;
    return static_cast<int>(raw.left(index).count(QLatin1Char('\n'))) + 1;
}

int findLine(const QString& raw, const QString& needle, int from)
{
    const int at = raw.indexOf(needle, from);
    return at < 0 ? 0 : lineAt(raw, at);
}

int findElementLine(const QString& raw, const QString& id)
{
    const QRegularExpression re(
        QStringLiteral("\"element\"\\s*:\\s*\"%1\"").arg(QRegularExpression::escape(id)));
    const auto match = re.match(raw);
    return match.hasMatch() ? lineAt(raw, static_cast<int>(match.capturedStart())) : findLine(raw, id);
}

int findKeyLine(const QString& raw, const QString& key, int from)
{
    return findLine(raw, QStringLiteral("\"%1\"").arg(key), from);
}

bool isColor(const QString& text)
{
    return QColor::fromString(text).isValid();
}

QString sanitizeId(const QString& id)
{
    QString out = QStringLiteral("e_");
    for (const QChar ch : id) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_')) out += ch;
        else out += QLatin1Char('_');
    }
    return out;
}

bool parseVersion(const QString& text, int* major, int* minor, bool* wildcard)
{
    *wildcard = false;
    QString t = text.trimmed();
    if (t.isEmpty()) return false;
    const QStringList parts = t.split(QLatin1Char('.'));
    if (parts.size() > 2) return false;
    bool ok = false;
    *major = parts.at(0).toInt(&ok);
    if (!ok || *major < 0) return false;
    *minor = 0;
    if (parts.size() == 2) {
        const QString second = parts.at(1);
        if (second == QLatin1String("x") || second == QLatin1String("*")) {
            *wildcard = true;
        } else {
            *minor = second.toInt(&ok);
            if (!ok || *minor < 0) return false;
        }
    } else {
        *wildcard = true;
    }
    return true;
}

int compareVersion(int aMajor, int aMinor, int bMajor, int bMinor)
{
    if (aMajor != bMajor) return aMajor < bMajor ? -1 : 1;
    if (aMinor != bMinor) return aMinor < bMinor ? -1 : 1;
    return 0;
}

bool apiRangeSatisfies(const QString& range, const QString& hostApiVersion, QString* why)
{
    const QStringList tokens = range.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (tokens.isEmpty()) {
        if (why) *why = QStringLiteral("empty api range");
        return false;
    }
    static const QStringList operators = {QStringLiteral(">="), QStringLiteral("<="), QStringLiteral("^"),
                                          QStringLiteral(">"), QStringLiteral("<"), QStringLiteral("=")};
    for (const QString& rawToken : tokens) {
        QString token = rawToken;
        QString op = QStringLiteral("=");
        for (const QString& candidate : operators) {
            if (token.startsWith(candidate)) {
                op = candidate;
                token = token.mid(candidate.size());
                break;
            }
        }
        int major = 0, minor = 0;
        bool wildcard = false;
        if (!parseVersion(token, &major, &minor, &wildcard)) {
            if (why) *why = QStringLiteral("cannot parse \"%1\" in api range \"%2\"").arg(rawToken, range);
            return false;
        }
        const int cmp = compareVersion(theme_api::kApiMajor, theme_api::kApiMinor, major, minor);
        bool ok = false;
        if (wildcard && op == QLatin1String("=")) {
            ok = theme_api::kApiMajor == static_cast<std::uint32_t>(major);
        } else if (op == QLatin1String("=")) {
            ok = theme_api::kApiMajor == static_cast<std::uint32_t>(major)
                && theme_api::kApiMinor >= static_cast<std::uint32_t>(minor);
        } else if (op == QLatin1String(">=")) {
            ok = cmp >= 0;
        } else if (op == QLatin1String(">")) {
            ok = cmp > 0;
        } else if (op == QLatin1String("<=")) {
            ok = cmp <= 0;
        } else if (op == QLatin1String("<")) {
            ok = cmp < 0;
        } else if (op == QLatin1String("^")) {
            ok = cmp >= 0 && theme_api::kApiMajor == static_cast<std::uint32_t>(major);
        }
        if (!ok) {
            if (why)
                *why = QStringLiteral("api range \"%1\" does not include host theme api %2")
                           .arg(range, hostApiVersion);
            return false;
        }
    }
    return true;
}

bool readTextFile(const QString& absolutePath, QString* out)
{
    QFile file(absolutePath);
    if (!file.open(QIODevice::ReadOnly)) return false;
    *out = QString::fromUtf8(file.readAll());
    return true;
}

bool resolveInsidePack(const QString& packDir, const QString& relative, QString* absolute,
                       QString* absoluteCanonical)
{
    const QString root = QDir(packDir).canonicalPath();
    if (root.isEmpty()) return false;
    const QString joined = QDir::cleanPath(QDir(packDir).absoluteFilePath(relative));
    *absolute = joined;
    const QFileInfo info(joined);
    *absoluteCanonical = info.canonicalFilePath();
    if (!info.exists()) {
        return !relative.contains(QStringLiteral("..")) && !QDir::isAbsolutePath(relative);
    }
    const QString canonicalRoot = QDir(root).canonicalPath();
    if (*absoluteCanonical != canonicalRoot
        && !absoluteCanonical->startsWith(canonicalRoot + QLatin1Char('/'))) {
        return false;
    }
    return true;
}

}  // namespace nyx::theme
