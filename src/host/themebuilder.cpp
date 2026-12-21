#include "themebuilder.h"

#include "themecatalog.h"
#include "nyx_theme.h"

#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include <algorithm>

namespace nyx::theme {

QString Diagnostic::toString() const
{
    QString out = file.isEmpty() ? QStringLiteral("<theme>") : file;
    if (line > 0) out += QLatin1Char(':') + QString::number(line);
    out += QStringLiteral(": ");
    if (!where.isEmpty()) out += where + QStringLiteral(": ");
    out += message;
    return out;
}

QString Report::summary() const
{
    QStringList lines;
    lines << QStringLiteral("theme %1 %2 \"%3\"").arg(themeId, version, themeName);
    if (!documents.isEmpty())
        lines << QStringLiteral("  documents: %1").arg(documents.join(QStringLiteral(", ")));
    lines << QStringLiteral("  elements: %1, bindings: %2, commands: %3, parts: %4")
                 .arg(elements).arg(bindings).arg(commands).arg(parts);
    if (shapePieces > 0)
        lines << QStringLiteral("  window shape: %1 region pieces").arg(shapePieces);
    lines << QStringLiteral("  slots filled: %1 | absent: %2 | substituted: %3")
                 .arg(filledSlots.isEmpty() ? QStringLiteral("none") : filledSlots.join(QStringLiteral(", ")),
                      absentSlots.isEmpty() ? QStringLiteral("none") : absentSlots.join(QStringLiteral(", ")),
                      substitutedSlots.isEmpty() ? QStringLiteral("none") : substitutedSlots.join(QStringLiteral(", ")));
    for (const QString& note : notes) lines << QStringLiteral("  note: %1").arg(note);
    if (!generatedPath.isEmpty())
        lines << QStringLiteral("  generated: %1").arg(generatedPath);
    lines << QStringLiteral("  build: %1 ms").arg(buildMs);
    return lines.join(QLatin1Char('\n'));
}

namespace {

const QString kApiVersion = QStringLiteral("%1.%2").arg(theme_api::kApiMajor).arg(theme_api::kApiMinor);

// --- text helpers -----------------------------------------------------------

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

int findLine(const QString& raw, const QString& needle, int from = 0)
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

int findKeyLine(const QString& raw, const QString& key, int from = 0)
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

// --- api range ---------------------------------------------------------------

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

// Accepts "1.0", "1", "1.x", ">=1.0 <2.0", "^1.0" and combinations. Evaluated
// against the host's theme api version. A bare version ("1.0") means "built
// for 1.0 or newer within the same major line": minor api bumps are additive,
// so a 1.0 pack stays valid on a 1.1 host while a pack asking for 1.2 is
// rejected by a 1.1 host.
bool apiRangeSatisfies(const QString& range, QString* why)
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
            // "1" or "1.x" means the whole major line.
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
                           .arg(range, kApiVersion);
            return false;
        }
    }
    return true;
}

// --- files -------------------------------------------------------------------

bool readTextFile(const QString& absolutePath, QString* out)
{
    QFile file(absolutePath);
    if (!file.open(QIODevice::ReadOnly)) return false;
    *out = QString::fromUtf8(file.readAll());
    return true;
}

// Resolves a pack-relative path and refuses anything that escapes the pack.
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
        // Still refuse obvious traversal even when the target is missing.
        return !relative.contains(QStringLiteral("..")) && !QDir::isAbsolutePath(relative);
    }
    const QString canonicalRoot = QDir(root).canonicalPath();
    if (*absoluteCanonical != canonicalRoot
        && !absoluteCanonical->startsWith(canonicalRoot + QLatin1Char('/'))) {
        return false;
    }
    return true;
}

}  // namespace

// --- manifest ----------------------------------------------------------------

bool readManifest(const QString& packDir, Manifest* manifest, QList<Diagnostic>* errors)
{
    QList<Diagnostic> local;
    auto fail = [&local](const QString& where, int line, const QString& message) {
        local.append(Diagnostic{QString::fromLatin1(theme_api::kManifestFile), line, where, message});
    };

    const QFileInfo dirInfo(packDir);
    if (!dirInfo.exists() || !dirInfo.isDir()) {
        fail(QString(), 0, QStringLiteral("pack directory does not exist: %1").arg(packDir));
        if (errors) *errors = local;
        return false;
    }

    QString raw;
    const QString manifestPath = QDir(packDir).absoluteFilePath(QString::fromLatin1(theme_api::kManifestFile));
    if (!readTextFile(manifestPath, &raw)) {
        fail(QString(), 0, QStringLiteral("manifest.json not found"));
        if (errors) *errors = local;
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(raw.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        fail(QString(), lineAt(raw, parseError.offset),
             QStringLiteral("manifest.json is not a JSON object: %1").arg(parseError.errorString()));
        if (errors) *errors = local;
        return false;
    }
    const QJsonObject obj = document.object();

    Manifest m;
    m.dir = QDir(packDir).absolutePath();

    auto stringField = [&](const QString& key, bool required, QString* out) -> bool {
        const QJsonValue value = obj.value(key);
        if (value.isUndefined() || value.isNull()) {
            if (required) fail(key, findKeyLine(raw, key), QStringLiteral("required string is missing"));
            return !required;
        }
        if (!value.isString()) {
            fail(key, findKeyLine(raw, key), QStringLiteral("must be a string"));
            return false;
        }
        *out = value.toString();
        if (required && out->trimmed().isEmpty()) {
            fail(key, findKeyLine(raw, key), QStringLiteral("must not be empty"));
            return false;
        }
        return true;
    };

    if (!stringField(QStringLiteral("id"), true, &m.id)) { /* recorded */ }
    else if (!QRegularExpression(QStringLiteral("^[a-z0-9][a-z0-9._-]*$")).match(m.id).hasMatch()) {
        fail(QStringLiteral("id"), findKeyLine(raw, QStringLiteral("id")),
             QStringLiteral("must be lowercase letters, digits, dot, dash or underscore"));
    }
    stringField(QStringLiteral("name"), true, &m.name);
    stringField(QStringLiteral("version"), true, &m.version);
    if (!m.version.isEmpty()
        && !QRegularExpression(QStringLiteral("^\\d+\\.\\d+\\.\\d+([.-][A-Za-z0-9.]+)?$")).match(m.version).hasMatch()) {
        fail(QStringLiteral("version"), findKeyLine(raw, QStringLiteral("version")),
             QStringLiteral("must look like 1.2.3"));
    }
    if (stringField(QStringLiteral("api"), true, &m.api)) {
        QString why;
        if (!apiRangeSatisfies(m.api, &why))
            fail(QStringLiteral("api"), findKeyLine(raw, QStringLiteral("api")), why);
    }
    if (!stringField(QStringLiteral("tier"), false, &m.tier)) { /* recorded */ }
    if (m.tier.isEmpty()) m.tier = QString::fromLatin1(theme_api::kTierStandard);
    if (m.tier != QLatin1String(theme_api::kTierStandard)) {
        fail(QStringLiteral("tier"), findKeyLine(raw, QStringLiteral("tier")),
             QStringLiteral("tier \"%1\" is not loaded by this host; only the standard tier is supported").arg(m.tier));
    }
    if (!stringField(QStringLiteral("entry"), false, &m.entry)) { /* recorded */ }
    if (m.entry.isEmpty()) m.entry = QString::fromLatin1(theme_api::kDefaultEntry);
    if (!m.entry.endsWith(QStringLiteral(".theme")) || QDir::isAbsolutePath(m.entry)
        || m.entry.contains(QStringLiteral(".."))) {
        fail(QStringLiteral("entry"), findKeyLine(raw, QStringLiteral("entry")),
             QStringLiteral("must be a relative path to a .theme document inside the pack"));
    }
    stringField(QStringLiteral("author"), false, &m.author);
    stringField(QStringLiteral("description"), false, &m.description);
    if (stringField(QStringLiteral("preview"), false, &m.preview) && !m.preview.isEmpty()) {
        QString absolute, canonical;
        if (!resolveInsidePack(m.dir, m.preview, &absolute, &canonical) || !QFileInfo::exists(absolute)) {
            fail(QStringLiteral("preview"), findKeyLine(raw, QStringLiteral("preview")),
                 QStringLiteral("preview asset \"%1\" was not found inside the pack").arg(m.preview));
        }
    }

    if (obj.contains(QStringLiteral("permissions"))) {
        const QJsonValue value = obj.value(QStringLiteral("permissions"));
        const int line = findKeyLine(raw, QStringLiteral("permissions"));
        if (!value.isArray()) {
            fail(QStringLiteral("permissions"), line, QStringLiteral("must be an array"));
        } else {
            const QJsonArray array = value.toArray();
            if (!array.isEmpty()) {
                QStringList names;
                for (const QJsonValue& entry : array) names << entry.toVariant().toString();
                fail(QStringLiteral("permissions"), line,
                     QStringLiteral("standard-tier themes cannot request permissions (%1)")
                         .arg(names.join(QStringLiteral(", "))));
            }
        }
    }

    if (obj.contains(QStringLiteral("slots"))) {
        const QJsonValue value = obj.value(QStringLiteral("slots"));
        if (!value.isObject()) {
            fail(QStringLiteral("slots"), findKeyLine(raw, QStringLiteral("slots")),
                 QStringLiteral("must be an object"));
        } else {
            const QJsonObject slotsObj = value.toObject();
            for (auto it = slotsObj.begin(); it != slotsObj.end(); ++it) {
                const QString slotName = it.key();
                bool known = false;
                for (const SlotInfo& slot : slotTable()) known = known || slot.name == slotName;
                if (!known) {
                    fail(QStringLiteral("slots.%1").arg(slotName), findKeyLine(raw, slotName),
                         QStringLiteral("unknown slot \"%1\"").arg(slotName));
                    continue;
                }
                if (!it.value().isString() || it.value().toString() != QLatin1String("absent")) {
                    fail(QStringLiteral("slots.%1").arg(slotName), findKeyLine(raw, slotName),
                         QStringLiteral("the manifest may only mark a slot \"absent\"; "
                                        "element mappings belong in the interface document"));
                    continue;
                }
                m.absentSlots.append(slotName);
            }
        }
    }

    if (!local.isEmpty()) {
        if (errors) *errors = local;
        return false;
    }
    *manifest = m;
    return true;
}

namespace {

struct ElemCtx {
    bool inTemplate = false;
    bool localScope = false;
};

enum class TargetKind { Number, Text, Color, Bool, List };

struct TargetSpec {
    QString qmlProp;
    TargetKind kind = TargetKind::Number;
};

bool findTarget(const QString& type, const QString& target, TargetSpec* spec)
{
    struct Row { const char* type; const char* target; const char* qmlProp; TargetKind kind; };
    static const Row rows[] = {
        {"rect", "fill", "color", TargetKind::Color},
        {"rect", "stroke", "border.color", TargetKind::Color},
        {"rect", "radius", "radius", TargetKind::Number},
        {"text", "text", "text", TargetKind::Text},
        {"text", "color", "color", TargetKind::Color},
        {"group", "fill", "fill", TargetKind::Color},
        {"ring", "value", "value", TargetKind::Number},
        {"ring", "color", "color", TargetKind::Color},
        {"dial", "value", "value", TargetKind::Number},
        {"dial", "color", "color", TargetKind::Color},
        {"slider", "value", "boundValue", TargetKind::Number},
        {"slider", "max", "max", TargetKind::Number},
        {"slider", "min", "min", TargetKind::Number},
        {"spectrum", "values", "values", TargetKind::List},
        {"list", "items", "items", TargetKind::List},
        {"polygon", "fill", "fill", TargetKind::Color},
        {"polygon", "stroke", "strokeColor", TargetKind::Color},
        {"glow", "color", "tint", TargetKind::Color},
        {"glow", "intensity", "intensity", TargetKind::Number},
        {"particles", "speed", "speed", TargetKind::Number},
        {"aurora", "speed", "speed", TargetKind::Number},
        {"aurora", "amplitude", "amplitude", TargetKind::Number},
        {"wave", "color", "waveColor", TargetKind::Color},
        {"wave", "speed", "speed", TargetKind::Number},
        {"wave", "amplitude", "amplitude", TargetKind::Number},
        {"model3d", "spinSpeed", "spinSpeed", TargetKind::Number},
        {"model3d", "tiltX", "tiltX", TargetKind::Number},
        {"model3d", "spinY", "spinY", TargetKind::Number},
        {"model3d", "tiltZ", "tiltZ", TargetKind::Number},
        {"model3d", "lightColor", "lightColor", TargetKind::Color},
        {"model3d", "rimColor", "rimColor", TargetKind::Color},
        {"model3d", "ambient", "ambient", TargetKind::Number},
        {"model3d", "modelScale", "modelScale", TargetKind::Number},
        {"shader", "color", "tint", TargetKind::Color},
        {"shader", "secondaryColor", "secondaryColor", TargetKind::Color},
        {"shader", "intensity", "intensity", TargetKind::Number},
        {"shader", "speed", "speed", TargetKind::Number},
    };
    for (const Row& row : rows) {
        if (type == QLatin1String(row.type) && target == QLatin1String(row.target)) {
            spec->qmlProp = QString::fromLatin1(row.qmlProp);
            spec->kind = row.kind;
            return true;
        }
    }
    const bool box = type == QLatin1String("rect") || type == QLatin1String("text")
        || type == QLatin1String("image") || type == QLatin1String("group") || type == QLatin1String("ring")
        || type == QLatin1String("polygon") || type == QLatin1String("glow")
        || type == QLatin1String("particles") || type == QLatin1String("aurora")
        || type == QLatin1String("wave") || type == QLatin1String("model3d")
        || type == QLatin1String("shader");
    const bool plain = box || type == QLatin1String("dial") || type == QLatin1String("slider")
        || type == QLatin1String("spectrum") || type == QLatin1String("list");
    if (plain && target == QLatin1String("opacity")) { spec->qmlProp = QStringLiteral("opacity"); spec->kind = TargetKind::Number; return true; }
    if (plain && target == QLatin1String("visible")) { spec->qmlProp = QStringLiteral("visible"); spec->kind = TargetKind::Bool; return true; }
    if (box && (target == QLatin1String("rotation") || target == QLatin1String("scale"))) {
        spec->qmlProp = target; spec->kind = TargetKind::Number; return true;
    }
    if (box && target == QLatin1String("x")) { spec->qmlProp = QStringLiteral("x"); spec->kind = TargetKind::Number; return true; }
    if (box && target == QLatin1String("y")) { spec->qmlProp = QStringLiteral("y"); spec->kind = TargetKind::Number; return true; }
    if (box && target == QLatin1String("w")) { spec->qmlProp = QStringLiteral("width"); spec->kind = TargetKind::Number; return true; }
    if (box && target == QLatin1String("h")) { spec->qmlProp = QStringLiteral("height"); spec->kind = TargetKind::Number; return true; }
    return false;
}

struct ItemField { const char* name; ValueKind kind; const char* expr; };
const ItemField kItemFields[] = {
    {"title", ValueKind::String, "item.title"},
    {"artist", ValueKind::String, "item.artist"},
    {"album", ValueKind::String, "item.album"},
    {"path", ValueKind::String, "item.path"},
    {"durationMs", ValueKind::Number, "item.durationMs"},
    {"id", ValueKind::Number, "item.id"},
    {"index", ValueKind::Number, "index"},
    {"active", ValueKind::Bool, "active"},
    {"playing", ValueKind::Bool, "playing"},
};

const ItemField* findItemField(const QString& name)
{
    for (const ItemField& f : kItemFields) {
        if (name == QLatin1String(f.name)) return &f;
    }
    return nullptr;
}

QString targetNeutral(TargetKind kind)
{
    switch (kind) {
    case TargetKind::Number: return QStringLiteral("0");
    case TargetKind::Text: return QStringLiteral("\"\"");
    case TargetKind::Color: return QStringLiteral("\"transparent\"");
    case TargetKind::Bool: return QStringLiteral("false");
    case TargetKind::List: return QStringLiteral("[]");
    }
    return QStringLiteral("0");
}

bool isKnownType(const QString& type)
{
    return type == QLatin1String(theme_api::kTypeGroup) || type == QLatin1String(theme_api::kTypeRect)
        || type == QLatin1String(theme_api::kTypeText) || type == QLatin1String(theme_api::kTypeImage)
        || type == QLatin1String(theme_api::kTypeSlider) || type == QLatin1String(theme_api::kTypeRing)
        || type == QLatin1String(theme_api::kTypeDial) || type == QLatin1String(theme_api::kTypeSpectrum)
        || type == QLatin1String(theme_api::kTypeList) || type == QLatin1String(theme_api::kTypePart)
        || type == QLatin1String(theme_api::kTypePolygon) || type == QLatin1String(theme_api::kTypeGlow)
        || type == QLatin1String(theme_api::kTypeParticles) || type == QLatin1String(theme_api::kTypeAurora)
        || type == QLatin1String(theme_api::kTypeWave) || type == QLatin1String(theme_api::kTypeModel3D)
        || type == QLatin1String(theme_api::kTypeShader);
}

const char* kOriginMap[][2] = {
    {"center", "Item.Center"}, {"top-left", "Item.TopLeft"}, {"top", "Item.Top"},
    {"top-right", "Item.TopRight"}, {"right", "Item.Right"}, {"bottom-right", "Item.BottomRight"},
    {"bottom", "Item.Bottom"}, {"bottom-left", "Item.BottomLeft"}, {"left", "Item.Left"},
};

bool mapOrigin(const QString& name, QString* out)
{
    for (const auto& row : kOriginMap) {
        if (name == QLatin1String(row[0])) { *out = QString::fromLatin1(row[1]); return true; }
    }
    return false;
}

class Builder {
public:
    Builder(const QString& packDir, const Manifest& manifest);

    BuildResult run();
    void error(const QString& file, int line, const QString& where, const QString& message);

private:
    struct BoundProp { QString target; QString qmlProp; QString expr; };
    struct SlotRef { QString slot; QString id; QString file; int line; };

    bool num(const QJsonObject& o, const QString& key, double def, double* out, const QString& file, const QString& raw, const QString& where);
    bool integer(const QJsonObject& o, const QString& key, int def, int* out, const QString& file, const QString& raw, const QString& where);
    bool flag(const QJsonObject& o, const QString& key, bool def, bool* out, const QString& file, const QString& raw, const QString& where);
    bool str(const QJsonObject& o, const QString& key, const QString& def, QString* out, const QString& file, const QString& raw, const QString& where);
    bool colour(const QJsonObject& o, const QString& key, const QString& def, QString* out, const QString& file, const QString& raw, const QString& where);
    bool gradient(const QJsonValue& value, QString* stopsOut, bool* horizontalOut, const QString& file, const QString& raw, const QString& where);

    bool readDoc(const QString& rel, QJsonObject* obj, QString* raw, QString* relOut, const QString& prefix);
    bool parseDocument(const QString& rel, bool isPart, const QString& prefix, QString* body, int indent, int depth);
    bool parseWindow(const QJsonObject& w, const QString& file, const QString& raw);
    bool parseSlots(const QJsonValue& value, const QString& file, const QString& raw);
    bool parseElement(const QJsonObject& rawEl, const QString& file, const QString& raw, const ElemCtx& ctx, const QString& where, int indent, QString& sink);

    bool resolveBindings(const QJsonObject& el, const QString& type, bool timeFormat, const QString& file, const QString& raw, const ElemCtx& ctx, const QString& where, QList<BoundProp>* out);
    bool buildBindingExpr(const QJsonObject& b, const TargetSpec& spec, bool timeFormat, const ElemCtx& ctx, const QString& where, QString* expr, QString* err);
    bool buildLookup(const QJsonObject& map, ValueKind sourceKind, const QString& sourceExpr, const TargetSpec& spec, QString* expr, QString* err);
    bool buildScale(const QJsonObject& scale, ValueKind sourceKind, const QString& sourceExpr, const TargetSpec& spec, QString* expr, QString* err);
    bool coerce(ValueKind sourceKind, const QString& sourceExpr, TargetKind target, bool timeFormat, QString* expr, QString* err);
    bool literalFor(const QJsonValue& value, TargetKind target, QString* out, QString* err);
    bool resolveAction(const QJsonObject& action, const ElemCtx& ctx, QString* call, QString* err);
    bool emitEvents(const QJsonObject& el, const QString& type, const ElemCtx& ctx, const QString& file, const QString& raw, const QString& where, QStringList* lines, bool* interactive);
    bool emitAnimations(const QJsonObject& el, const QString& type, const QString& file, const QString& raw, const QString& where, QStringList* lines);

    bool emitElement(const QJsonObject& el, const QString& type, const QString& id, const QString& file, const QString& raw, const ElemCtx& ctx, const QString& where, int indent, QString& sink, const QList<BoundProp>& bounds, const QStringList& eventLines, const QStringList& animationLines);
    void conflict(const QJsonObject& el, const QList<BoundProp>& bounds, const QString& target, const QString& staticKey, const QString& file, const QString& raw, const QString& where);
    QString value(const QString& target, const QString& staticValue, const QList<BoundProp>& bounds) const;

    QString packDir_;
    Manifest manifest_;
    QList<Diagnostic> errors_;
    QSet<QString> ids_;
    QMap<QString, QStringList> filled_;
    QSet<QString> absent_;
    QList<SlotRef> slotRefs_;
    QStringList docStack_;
    Report report_;
    int windowW_ = 1100;
    int windowH_ = 700;
    QString windowTitle_;
    bool windowFrameless_ = true;
    bool windowTransparent_ = false;
    QString windowBackground_ = QStringLiteral("#0d1116");
    QString windowShapeQml_;
};

Builder::Builder(const QString& packDir, const Manifest& manifest)
    : packDir_(QDir(packDir).absolutePath()), manifest_(manifest)
{
    for (const QString& slot : manifest.absentSlots) absent_.insert(slot);
    report_.themeId = manifest.id;
    report_.themeName = manifest.name;
    report_.version = manifest.version;
    report_.packDir = packDir_;
}

void Builder::error(const QString& file, int line, const QString& where, const QString& message)
{
    errors_.append(Diagnostic{file, line, where, message});
}

// --- typed property readers ----------------------------------------------------

bool Builder::num(const QJsonObject& o, const QString& key, double def, double* out, const QString& file, const QString& raw, const QString& where)
{
    *out = def;
    if (!o.contains(key)) return true;
    const QJsonValue v = o.value(key);
    if (!v.isDouble()) {
        error(file, findKeyLine(raw, key), where + QLatin1Char('.') + key, QStringLiteral("must be a number"));
        return false;
    }
    *out = v.toDouble();
    return true;
}

bool Builder::integer(const QJsonObject& o, const QString& key, int def, int* out, const QString& file, const QString& raw, const QString& where)
{
    *out = def;
    if (!o.contains(key)) return true;
    const QJsonValue v = o.value(key);
    if (!v.isDouble() || static_cast<double>(static_cast<int>(v.toDouble())) != v.toDouble()) {
        error(file, findKeyLine(raw, key), where + QLatin1Char('.') + key, QStringLiteral("must be an integer"));
        return false;
    }
    *out = static_cast<int>(v.toDouble());
    return true;
}

bool Builder::flag(const QJsonObject& o, const QString& key, bool def, bool* out, const QString& file, const QString& raw, const QString& where)
{
    *out = def;
    if (!o.contains(key)) return true;
    const QJsonValue v = o.value(key);
    if (!v.isBool()) {
        error(file, findKeyLine(raw, key), where + QLatin1Char('.') + key, QStringLiteral("must be true or false"));
        return false;
    }
    *out = v.toBool();
    return true;
}

bool Builder::str(const QJsonObject& o, const QString& key, const QString& def, QString* out, const QString& file, const QString& raw, const QString& where)
{
    *out = def;
    if (!o.contains(key)) return true;
    const QJsonValue v = o.value(key);
    if (!v.isString()) {
        error(file, findKeyLine(raw, key), where + QLatin1Char('.') + key, QStringLiteral("must be a string"));
        return false;
    }
    *out = v.toString();
    return true;
}

bool Builder::colour(const QJsonObject& o, const QString& key, const QString& def, QString* out, const QString& file, const QString& raw, const QString& where)
{
    if (!str(o, key, def, out, file, raw, where)) return false;
    if (!isColor(*out)) {
        error(file, findKeyLine(raw, key), where + QLatin1Char('.') + key,
              QStringLiteral("\"%1\" is not a colour (use #rrggbb, #aarrggbb or a named colour)").arg(*out));
        *out = def;
        return false;
    }
    return true;
}

bool Builder::gradient(const QJsonValue& value, QString* stopsOut, bool* horizontalOut, const QString& file, const QString& raw, const QString& where)
{
    *horizontalOut = false;
    if (!value.isObject()) {
        error(file, findKeyLine(raw, QStringLiteral("gradient")), where + QStringLiteral(".gradient"), QStringLiteral("must be an object with \"stops\""));
        return false;
    }
    const QJsonObject g = value.toObject();
    double angle = 0;
    bool ok = num(g, QStringLiteral("angle"), 0, &angle, file, raw, where + QStringLiteral(".gradient"));
    if (angle != 0 && angle != 90) {
        error(file, findKeyLine(raw, QStringLiteral("angle")), where + QStringLiteral(".gradient.angle"), QStringLiteral("must be 0 (top to bottom) or 90 (left to right)"));
        ok = false;
    }
    *horizontalOut = angle == 90;
    const QJsonValue stopsValue = g.value(QStringLiteral("stops"));
    if (!stopsValue.isArray() || stopsValue.toArray().size() < 2 || stopsValue.toArray().size() > 4) {
        error(file, findKeyLine(raw, QStringLiteral("stops")), where + QStringLiteral(".gradient.stops"), QStringLiteral("needs two to four [position, colour] entries"));
        return false;
    }
    QStringList stops;
    for (const QJsonValue& entry : stopsValue.toArray()) {
        const QJsonArray pair = entry.toArray();
        if (!entry.isArray() || pair.size() != 2 || !pair.at(0).isDouble() || !pair.at(1).isString()
            || pair.at(0).toDouble() < 0 || pair.at(0).toDouble() > 1 || !isColor(pair.at(1).toString())) {
            error(file, findKeyLine(raw, QStringLiteral("stops")), where + QStringLiteral(".gradient.stops"), QStringLiteral("each stop must be [position 0..1, colour]"));
            return false;
        }
        stops << QStringLiteral("[%1, %2]").arg(qmlNumber(pair.at(0).toDouble()), qmlString(pair.at(1).toString()));
    }
    *stopsOut = QStringLiteral("[%1]").arg(stops.join(QStringLiteral(", ")));
    return ok;
}

}  // namespace

namespace {

// --- bindings -----------------------------------------------------------------

bool Builder::resolveBindings(const QJsonObject& el, const QString& type, bool timeFormat, const QString& file, const QString& raw, const ElemCtx& ctx, const QString& where, QList<BoundProp>* out)
{
    if (!el.contains(QStringLiteral("bind"))) return true;
    const int line = findKeyLine(raw, QStringLiteral("bind"));
    const QJsonValue bindValue = el.value(QStringLiteral("bind"));
    if (!bindValue.isObject()) {
        error(file, line, where + QStringLiteral(".bind"), QStringLiteral("must be an object mapping properties to bindings"));
        return false;
    }
    bool ok = true;
    const QJsonObject bind = bindValue.toObject();
    for (auto it = bind.begin(); it != bind.end(); ++it) {
        const QString target = it.key();
        const QString whereBind = where + QStringLiteral(".bind.") + target;
        TargetSpec spec;
        if (!findTarget(type, target, &spec)) {
            error(file, line, whereBind, QStringLiteral("type \"%1\" has no bindable property \"%2\"").arg(type, target));
            ok = false;
            continue;
        }
        if (!it.value().isObject()) {
            error(file, line, whereBind, QStringLiteral("binding must be an object with \"component\" and \"field\", or \"item\" inside a list template"));
            ok = false;
            continue;
        }
        QString expr, err;
        if (!buildBindingExpr(it.value().toObject(), spec, timeFormat, ctx, whereBind, &expr, &err)) {
            error(file, line, whereBind, err);
            ok = false;
            continue;
        }
        out->append(BoundProp{target, spec.qmlProp, expr});
        ++report_.bindings;
    }
    return ok;
}

bool Builder::buildBindingExpr(const QJsonObject& b, const TargetSpec& spec, bool timeFormat, const ElemCtx& ctx, const QString& where, QString* expr, QString* err)
{
    ValueKind sourceKind = ValueKind::String;
    QString sourceExpr;
    if (b.contains(QStringLiteral("item"))) {
        if (!ctx.inTemplate) { *err = QStringLiteral("\"item\" bindings are only valid inside a list template"); return false; }
        if (!b.value(QStringLiteral("item")).isString()) { *err = QStringLiteral("\"item\" must name a field such as title or active"); return false; }
        const QString name = b.value(QStringLiteral("item")).toString();
        const ItemField* f = findItemField(name);
        if (!f) {
            *err = QStringLiteral("a list item has no field \"%1\" (title, artist, album, path, durationMs, id, index, active, playing)").arg(name);
            return false;
        }
        sourceKind = f->kind;
        sourceExpr = QString::fromLatin1(f->expr);
    } else {
        if (!b.value(QStringLiteral("component")).isString() || !b.value(QStringLiteral("field")).isString()) {
            *err = QStringLiteral("binding needs \"component\" and \"field\" (or \"item\" inside a list template)");
            return false;
        }
        const QString cname = b.value(QStringLiteral("component")).toString();
        const QString fname = b.value(QStringLiteral("field")).toString();
        const ComponentInfo* comp = findComponent(cname);
        if (!comp) {
            *err = QStringLiteral("unknown component \"%1\" (catalogue: transport, queue, volume, equalizer, seek, library, playlists, audio, analysis, source, window)").arg(cname);
            return false;
        }
        const FieldInfo* f = findField(*comp, fname);
        if (!f) {
            QStringList known;
            for (const FieldInfo& entry : comp->fields) known << entry.name;
            *err = QStringLiteral("component \"%1\" has no field \"%2\" (fields: %3)").arg(cname, fname, known.join(QStringLiteral(", ")));
            return false;
        }
        if (!f->supported) {
            *err = QStringLiteral("field \"%1.%2\" is %3").arg(cname, fname, f->note.isEmpty() ? QStringLiteral("not available") : f->note);
            return false;
        }
        sourceKind = f->kind;
        sourceExpr = f->expr;
        if (!comp->available) {
            sourceExpr = neutralConstant(f->kind);
            report_.notes.append(QStringLiteral("%1: component \"%2\" is unavailable (%3); constant %4 substituted")
                                     .arg(where, cname, comp->note.isEmpty() ? QStringLiteral("unavailable") : comp->note, sourceExpr));
        }
    }
    // A list field can be indexed into a single numeric value: e.g.
    // { "component": "equalizer", "field": "bands", "index": 3 }.
    if (b.contains(QStringLiteral("index"))) {
        if (sourceKind != ValueKind::List) {
            *err = QStringLiteral("\"index\" needs a list field");
            return false;
        }
        const QJsonValue indexValue = b.value(QStringLiteral("index"));
        const double indexNumber = indexValue.toDouble(-1);
        if (!indexValue.isDouble() || indexNumber < 0 || indexNumber > 65535
            || indexNumber != static_cast<double>(static_cast<int>(indexNumber))) {
            *err = QStringLiteral("\"index\" must be a whole number (the element position in the list)");
            return false;
        }
        sourceExpr = QStringLiteral("((%1)[%2] || 0)").arg(sourceExpr, qmlNumber(indexNumber));
        sourceKind = ValueKind::Number;
    }
    if (b.contains(QStringLiteral("lookup")) && b.contains(QStringLiteral("scale"))) {
        *err = QStringLiteral("a binding cannot use both \"lookup\" and \"scale\"");
        return false;
    }
    if (b.contains(QStringLiteral("lookup"))) {
        if (!b.value(QStringLiteral("lookup")).isObject()) { *err = QStringLiteral("\"lookup\" must be an object"); return false; }
        return buildLookup(b.value(QStringLiteral("lookup")).toObject(), sourceKind, sourceExpr, spec, expr, err);
    }
    if (b.contains(QStringLiteral("scale"))) {
        if (!b.value(QStringLiteral("scale")).isObject()) { *err = QStringLiteral("\"scale\" must be an object"); return false; }
        return buildScale(b.value(QStringLiteral("scale")).toObject(), sourceKind, sourceExpr, spec, expr, err);
    }
    return coerce(sourceKind, sourceExpr, spec.kind, timeFormat, expr, err);
}

bool Builder::literalFor(const QJsonValue& value, TargetKind target, QString* out, QString* err)
{
    switch (target) {
    case TargetKind::Number:
        if (value.isDouble()) { *out = qmlNumber(value.toDouble()); return true; }
        if (value.isBool()) { *out = value.toBool() ? QStringLiteral("1") : QStringLiteral("0"); return true; }
        *err = QStringLiteral("needs a number or boolean value");
        return false;
    case TargetKind::Bool:
        if (value.isBool()) { *out = value.toBool() ? QStringLiteral("true") : QStringLiteral("false"); return true; }
        if (value.isDouble()) { *out = value.toDouble() != 0 ? QStringLiteral("true") : QStringLiteral("false"); return true; }
        *err = QStringLiteral("needs a true/false value");
        return false;
    case TargetKind::Color:
        if (value.isString() && isColor(value.toString())) { *out = qmlString(value.toString()); return true; }
        *err = QStringLiteral("needs a colour string like #ffb347");
        return false;
    case TargetKind::Text:
        if (value.isString()) { *out = qmlString(value.toString()); return true; }
        if (value.isDouble()) { *out = qmlString(qmlNumber(value.toDouble())); return true; }
        if (value.isBool()) { *out = qmlString(value.toBool() ? QStringLiteral("true") : QStringLiteral("false")); return true; }
        *err = QStringLiteral("needs a string value");
        return false;
    case TargetKind::List:
        *err = QStringLiteral("a lookup cannot produce a list");
        return false;
    }
    return false;
}

bool Builder::buildLookup(const QJsonObject& map, ValueKind sourceKind, const QString& sourceExpr, const TargetSpec& spec, QString* expr, QString* err)
{
    if (sourceKind == ValueKind::List || sourceKind == ValueKind::Object) { *err = QStringLiteral("\"lookup\" needs a scalar field"); return false; }
    QStringList entries;
    QString fallback;
    bool haveDefault = false;
    for (auto it = map.begin(); it != map.end(); ++it) {
        QString literal;
        if (!literalFor(it.value(), spec.kind, &literal, err)) {
            *err = QStringLiteral("lookup entry \"%1\": %2").arg(it.key(), *err);
            return false;
        }
        if (it.key() == QLatin1String("default")) { fallback = literal; haveDefault = true; continue; }
        entries << QStringLiteral("%1: %2").arg(qmlString(it.key()), literal);
    }
    if (entries.isEmpty()) { *err = QStringLiteral("\"lookup\" needs at least one entry besides \"default\""); return false; }
    if (!haveDefault) {
        if (spec.kind == TargetKind::Color) { *err = QStringLiteral("a lookup that produces a colour needs a \"default\" entry"); return false; }
        fallback = targetNeutral(spec.kind);
    }
    *expr = QStringLiteral("(function(v) { var m = { %1 }; var k = String(v); return (k in m) ? m[k] : %2; })(%3)")
                .arg(entries.join(QStringLiteral(", ")), fallback, sourceExpr);
    return true;
}

bool Builder::buildScale(const QJsonObject& scale, ValueKind sourceKind, const QString& sourceExpr, const TargetSpec& spec, QString* expr, QString* err)
{
    if (spec.kind != TargetKind::Number) { *err = QStringLiteral("\"scale\" can only target a numeric property"); return false; }
    if (sourceKind != ValueKind::Number) { *err = QStringLiteral("\"scale\" needs a numeric field (use \"lookup\" for strings and booleans)"); return false; }
    const QJsonValue fromValue = scale.value(QStringLiteral("from"));
    const QJsonValue toValue = scale.value(QStringLiteral("to"));
    if (!fromValue.isArray() || fromValue.toArray().size() != 2 || !toValue.isArray() || toValue.toArray().size() != 2
        || !fromValue.toArray().at(0).isDouble() || !fromValue.toArray().at(1).isDouble()
        || !toValue.toArray().at(0).isDouble() || !toValue.toArray().at(1).isDouble()) {
        *err = QStringLiteral("\"scale\" needs \"from\": [a, b] and \"to\": [c, d] numbers");
        return false;
    }
    const double a = fromValue.toArray().at(0).toDouble();
    const double b = fromValue.toArray().at(1).toDouble();
    const double c = toValue.toArray().at(0).toDouble();
    const double d = toValue.toArray().at(1).toDouble();
    if (a == b) { *err = QStringLiteral("\"scale.from\" endpoints must differ"); return false; }
    bool clamp = false;
    if (scale.contains(QStringLiteral("clamp"))) {
        if (!scale.value(QStringLiteral("clamp")).isBool()) { *err = QStringLiteral("\"scale.clamp\" must be true or false"); return false; }
        clamp = scale.value(QStringLiteral("clamp")).toBool();
    }
    QString out = QStringLiteral("(((%1) - %2) / (%3 - %2) * (%4 - %5) + %5)")
                      .arg(sourceExpr, qmlNumber(a), qmlNumber(b), qmlNumber(d), qmlNumber(c));
    if (clamp) out = QStringLiteral("Math.max(%1, Math.min(%2, %3))").arg(qmlNumber(std::min(c, d)), qmlNumber(std::max(c, d)), out);
    *expr = out;
    return true;
}

bool Builder::coerce(ValueKind sourceKind, const QString& sourceExpr, TargetKind target, bool timeFormat, QString* expr, QString* err)
{
    switch (target) {
    case TargetKind::Number:
        if (sourceKind == ValueKind::Number) { *expr = sourceExpr; return true; }
        if (sourceKind == ValueKind::Bool) { *expr = QStringLiteral("((%1) ? 1 : 0)").arg(sourceExpr); return true; }
        *err = QStringLiteral("cannot bind a %1 field to a numeric property without \"lookup\" or \"scale\"").arg(valueKindName(sourceKind));
        return false;
    case TargetKind::Color:
        if (sourceKind == ValueKind::String || sourceKind == ValueKind::Enum) { *expr = sourceExpr; return true; }
        *err = QStringLiteral("cannot bind a %1 field to a colour property (use \"lookup\")").arg(valueKindName(sourceKind));
        return false;
    case TargetKind::Bool:
        if (sourceKind == ValueKind::Bool) { *expr = QStringLiteral("!!(%1)").arg(sourceExpr); return true; }
        *err = QStringLiteral("cannot bind a %1 field to a boolean property (use \"lookup\")").arg(valueKindName(sourceKind));
        return false;
    case TargetKind::Text:
        if (sourceKind == ValueKind::String || sourceKind == ValueKind::Enum) {
            if (timeFormat) { *err = QStringLiteral("\"format\": \"time\" needs a numeric field"); return false; }
            *expr = sourceExpr;
            return true;
        }
        if (sourceKind == ValueKind::Number) {
            *expr = timeFormat ? QStringLiteral("themeWindow.__time(%1)").arg(sourceExpr) : QStringLiteral("String(%1)").arg(sourceExpr);
            return true;
        }
        if (sourceKind == ValueKind::Bool) {
            if (timeFormat) { *err = QStringLiteral("\"format\": \"time\" needs a numeric field"); return false; }
            *expr = QStringLiteral("((%1) ? \"true\" : \"false\")").arg(sourceExpr);
            return true;
        }
        *err = QStringLiteral("cannot bind a %1 field to text").arg(valueKindName(sourceKind));
        return false;
    case TargetKind::List:
        if (sourceKind == ValueKind::List) { *expr = sourceExpr; return true; }
        *err = QStringLiteral("cannot bind a %1 field to a list property").arg(valueKindName(sourceKind));
        return false;
    }
    return false;
}

}  // namespace

namespace {

// --- actions, events, animations ------------------------------------------------

TargetKind argTargetKind(ValueKind kind)
{
    switch (kind) {
    case ValueKind::Number: return TargetKind::Number;
    case ValueKind::Bool: return TargetKind::Bool;
    default: return TargetKind::Text;
    }
}

// Checks a literal command argument against the range or value list declared in
// the catalogue. Tokens ("@index", "@item.x", "@invert") are dynamic and are
// not checked here; the bridge and the core clamp or reject them at runtime.
bool checkArgLiteral(const CommandArg& ca, const QJsonValue& value, QString* err)
{
    if (ca.bounded && value.isDouble()) {
        const double v = value.toDouble();
        if (v < ca.min || v > ca.max) {
            *err = QStringLiteral("must be between %1 and %2 (got %3)")
                       .arg(qmlNumber(ca.min), qmlNumber(ca.max), qmlNumber(v));
            return false;
        }
    }
    if (!ca.values.isEmpty()
        && (!value.isString() || !ca.values.contains(value.toString()))) {
        *err = QStringLiteral("must be one of: %1").arg(ca.values.join(QStringLiteral(", ")));
        return false;
    }
    return true;
}

bool Builder::resolveAction(const QJsonObject& action, const ElemCtx& ctx, QString* call, QString* err)
{
    if (!action.value(QStringLiteral("command")).isString()) { *err = QStringLiteral("action needs a \"command\" string"); return false; }
    const QString name = action.value(QStringLiteral("command")).toString();
    const CommandInfo* command = findCommand(name);
    if (!command) { *err = QStringLiteral("unknown command \"%1\"").arg(name); return false; }
    if (!command->supported) {
        *err = QStringLiteral("command \"%1\" is %2").arg(name, command->note.isEmpty() ? QStringLiteral("not available") : command->note);
        return false;
    }
    if (action.contains(QStringLiteral("args")) && !action.value(QStringLiteral("args")).isObject()) {
        *err = QStringLiteral("\"args\" must be an object");
        return false;
    }
    const QJsonObject args = action.value(QStringLiteral("args")).toObject();
    for (auto it = args.begin(); it != args.end(); ++it) {
        bool known = false;
        for (const CommandArg& ca : command->args) known = known || ca.name == it.key();
        if (!known) { *err = QStringLiteral("command \"%1\" has no argument \"%2\"").arg(name, it.key()); return false; }
    }
    QStringList parts;
    for (const CommandArg& ca : command->args) {
        if (!args.contains(ca.name)) {
            if (ca.required) { *err = QStringLiteral("command \"%1\" requires argument \"%2\"").arg(name, ca.name); return false; }
            continue;
        }
        const QJsonValue av = args.value(ca.name);
        QString expr;
        if (av.isString() && av.toString().startsWith(QLatin1Char('@'))) {
            const QString token = av.toString();
            const QString ownerName = name.left(name.indexOf(QLatin1Char('.')));
            if (token == QLatin1String("@invert")) {
                if (ca.kind != ValueKind::Bool) { *err = QStringLiteral("\"@invert\" can only be used for a boolean argument"); return false; }
                const ComponentInfo* owner = findComponent(ownerName);
                const FieldInfo* f = owner ? findField(*owner, ca.name) : nullptr;
                if (!f || f->kind != ValueKind::Bool || !f->supported) {
                    *err = QStringLiteral("\"@invert\" needs a boolean field \"%1\" on component \"%2\"").arg(ca.name, ownerName);
                    return false;
                }
                expr = QStringLiteral("!(%1)").arg(f->expr);
            } else if (token == QLatin1String("@index")) {
                if (!ctx.inTemplate) { *err = QStringLiteral("\"@index\" is only valid inside a list template"); return false; }
                if (ca.kind != ValueKind::Number) { *err = QStringLiteral("\"@index\" can only be used for a numeric argument"); return false; }
                expr = QStringLiteral("index");
            } else if (token.startsWith(QLatin1String("@item."))) {
                if (!ctx.inTemplate) { *err = QStringLiteral("\"@item\" tokens are only valid inside a list template"); return false; }
                const QString fname = token.mid(6);
                const ItemField* f = findItemField(fname);
                if (!f) { *err = QStringLiteral("a list item has no field \"%1\"").arg(fname); return false; }
                if (!coerce(f->kind, QString::fromLatin1(f->expr), argTargetKind(ca.kind), false, &expr, err)) return false;
            } else if (token == QLatin1String("@value")) {
                *err = QStringLiteral("\"@value\" is only available to slider and dial commands, which receive the dragged value themselves");
                return false;
            } else {
                *err = QStringLiteral("unknown token \"%1\" (available: @invert, @index, @item.<field>)").arg(token);
                return false;
            }
        } else {
            if (!literalFor(av, argTargetKind(ca.kind), &expr, err)) {
                *err = QStringLiteral("argument \"%1\": %2").arg(ca.name, *err);
                return false;
            }
            if (!checkArgLiteral(ca, av, err)) {
                *err = QStringLiteral("argument \"%1\": %2").arg(ca.name, *err);
                return false;
            }
        }
        parts << QStringLiteral("%1: %2").arg(qmlString(ca.name), expr);
    }
    *call = QStringLiteral("nyx.invoke(%1, { %2 })").arg(qmlString(name), parts.join(QStringLiteral(", ")));
    ++report_.commands;
    return true;
}

bool Builder::emitEvents(const QJsonObject& el, const QString& type, const ElemCtx& ctx, const QString& file, const QString& raw, const QString& where, QStringList* lines, bool* interactive)
{
    *interactive = false;
    if (!el.contains(QStringLiteral("on"))) return true;
    const int line = findKeyLine(raw, QStringLiteral("on"));
    const bool canInteract = type == QLatin1String("rect") || type == QLatin1String("text")
        || type == QLatin1String("image") || type == QLatin1String("group")
        || type == QLatin1String("polygon");
    if (!canInteract) {
        error(file, line, where + QStringLiteral(".on"),
              QStringLiteral("type \"%1\" has no click events; slider and dial take a \"command\" property instead").arg(type));
        return false;
    }
    if (!el.value(QStringLiteral("on")).isObject()) {
        error(file, line, where + QStringLiteral(".on"), QStringLiteral("\"on\" must be an object mapping events to actions"));
        return false;
    }
    const QJsonObject on = el.value(QStringLiteral("on")).toObject();
    QString pressCall, dragCall;
    bool hasPress = false, hasDrag = false;
    for (auto it = on.begin(); it != on.end(); ++it) {
        const QString event = it.key();
        const QString whereEvent = where + QStringLiteral(".on.") + event;
        if (!it.value().isObject()) {
            error(file, line, whereEvent, QStringLiteral("action must be an object with a \"command\""));
            continue;
        }
        QString call, err;
        if (!resolveAction(it.value().toObject(), ctx, &call, &err)) {
            error(file, line, whereEvent, err);
            continue;
        }
        if (event == QLatin1String("click")) {
            *lines << QStringLiteral("onClicked: ") + call;
            *interactive = true;
        } else if (event == QLatin1String("press")) {
            pressCall = call;
            hasPress = true;
            *interactive = true;
        } else if (event == QLatin1String("release")) {
            *lines << QStringLiteral("onReleased: ") + call;
            *interactive = true;
        } else if (event == QLatin1String("drag")) {
            if (it.value().toObject().value(QStringLiteral("command")).toString() != QLatin1String("window.move")) {
                error(file, line, whereEvent, QStringLiteral("\"drag\" only supports the window.move command"));
                continue;
            }
            dragCall = call;
            hasDrag = true;
            *interactive = true;
        } else {
            error(file, line, whereEvent, QStringLiteral("unknown event \"%1\" (click, press, release, drag)").arg(event));
        }
    }
    if (hasPress && hasDrag)
        error(file, line, where + QStringLiteral(".on"), QStringLiteral("\"press\" and \"drag\" both map to the press handler; keep one"));
    else if (hasPress) *lines << QStringLiteral("onPressed: ") + pressCall;
    else if (hasDrag) *lines << QStringLiteral("onPressed: ") + dragCall;
    return true;
}

bool Builder::emitAnimations(const QJsonObject& el, const QString& type, const QString& file, const QString& raw, const QString& where, QStringList* lines)
{
    if (!el.contains(QStringLiteral("animation"))) return true;
    const bool allowed = type == QLatin1String("rect") || type == QLatin1String("text") || type == QLatin1String("image")
        || type == QLatin1String("group") || type == QLatin1String("ring") || type == QLatin1String("dial")
        || type == QLatin1String("polygon") || type == QLatin1String("glow") || type == QLatin1String("particles")
        || type == QLatin1String("aurora") || type == QLatin1String("wave");
    if (!allowed) {
        error(file, findKeyLine(raw, QStringLiteral("animation")), where + QStringLiteral(".animation"),
              QStringLiteral("animations are not supported on type \"%1\"").arg(type));
        return false;
    }
    QStringList names;
    const QJsonValue v = el.value(QStringLiteral("animation"));
    if (v.isString()) {
        names << v.toString();
    } else if (v.isArray()) {
        for (const QJsonValue& entry : v.toArray()) {
            if (!entry.isString()) {
                error(file, findKeyLine(raw, QStringLiteral("animation")), where + QStringLiteral(".animation"), QStringLiteral("entries must be preset names"));
                return false;
            }
            names << entry.toString();
        }
    } else {
        error(file, findKeyLine(raw, QStringLiteral("animation")), where + QStringLiteral(".animation"), QStringLiteral("must be a preset name or an array of names"));
        return false;
    }
    double animationMs = 0;
    const bool custom = el.contains(QStringLiteral("animationMs"));
    if (custom) {
        const bool okNum = num(el, QStringLiteral("animationMs"), 0, &animationMs, file, raw, where);
        if (!okNum || animationMs <= 0) {
            error(file, findKeyLine(raw, QStringLiteral("animationMs")), where + QStringLiteral(".animationMs"), QStringLiteral("must be a positive number of milliseconds"));
            return false;
        }
    }
    QSet<QString> driven;
    for (const QString& name : names) {
        const int line = findKeyLine(raw, QStringLiteral("animation"));
        if (name == QLatin1String("spin")) {
            if (driven.contains(QStringLiteral("rotation"))) { error(file, line, where + QStringLiteral(".animation"), QStringLiteral("only one animation may drive rotation")); continue; }
            driven.insert(QStringLiteral("rotation"));
            *lines << QStringLiteral("NumberAnimation on rotation { from: 0; to: 360; duration: %1; loops: Animation.Infinite }")
                          .arg(custom ? static_cast<int>(animationMs) : 6000);
        } else if (name == QLatin1String("pulse") || name == QLatin1String("flicker")) {
            if (driven.contains(QStringLiteral("opacity"))) { error(file, line, where + QStringLiteral(".animation"), QStringLiteral("only one animation may drive opacity")); continue; }
            driven.insert(QStringLiteral("opacity"));
            const int duration = custom ? static_cast<int>(animationMs) : (name == QLatin1String("pulse") ? 800 : 90);
            const QString low = qmlNumber(name == QLatin1String("pulse") ? 0.45 : 0.65);
            *lines << QStringLiteral("SequentialAnimation on opacity { loops: Animation.Infinite; NumberAnimation { from: 1; to: %1; duration: %2; easing.type: Easing.InOutSine } NumberAnimation { from: %1; to: 1; duration: %2; easing.type: Easing.InOutSine } }")
                          .arg(low, QString::number(duration));
        } else if (name == QLatin1String("breathe")) {
            if (driven.contains(QStringLiteral("scale"))) { error(file, line, where + QStringLiteral(".animation"), QStringLiteral("only one animation may drive scale")); continue; }
            driven.insert(QStringLiteral("scale"));
            const int duration = custom ? static_cast<int>(animationMs) : 1400;
            *lines << QStringLiteral("SequentialAnimation on scale { loops: Animation.Infinite; NumberAnimation { from: 1; to: 1.06; duration: %1; easing.type: Easing.InOutSine } NumberAnimation { from: 1.06; to: 1; duration: %1; easing.type: Easing.InOutSine } }")
                          .arg(duration);
        } else {
            error(file, line, where + QStringLiteral(".animation"), QStringLiteral("unknown animation preset \"%1\" (spin, pulse, breathe, flicker)").arg(name));
        }
    }
    return true;
}

}  // namespace

namespace {

// --- element emission ------------------------------------------------------------

void Builder::conflict(const QJsonObject& el, const QList<BoundProp>& bounds, const QString& target, const QString& staticKey, const QString& file, const QString& raw, const QString& where)
{
    if (!el.contains(staticKey)) return;
    for (const BoundProp& b : bounds) {
        if (b.target == target) {
            error(file, findKeyLine(raw, staticKey), where + QLatin1Char('.') + target,
                  QStringLiteral("property \"%1\" is set both statically and in \"bind\"").arg(staticKey));
            return;
        }
    }
}

QString Builder::value(const QString& target, const QString& staticValue, const QList<BoundProp>& bounds) const
{
    for (const BoundProp& b : bounds) {
        if (b.target == target) return b.expr;
    }
    return staticValue;
}

bool Builder::emitElement(const QJsonObject& el, const QString& type, const QString& id, const QString& file, const QString& raw,
                          const ElemCtx& ctx, const QString& where, int indent, QString& sink, const QList<BoundProp>& bounds,
                          const QStringList& eventLines, const QStringList& animationLines)
{
    bool ok = true;
    const bool templ = ctx.inTemplate;
    const bool box = type == QLatin1String("rect") || type == QLatin1String("text") || type == QLatin1String("image")
        || type == QLatin1String("group") || type == QLatin1String("ring") || type == QLatin1String("polygon")
        || type == QLatin1String("glow") || type == QLatin1String("particles")
        || type == QLatin1String("aurora") || type == QLatin1String("wave");
    const bool smoothable = box || type == QLatin1String("dial");
    const int typeLine = findKeyLine(raw, QStringLiteral("type"));

    auto bound = [&bounds](const QString& target) -> const QString* {
        for (const BoundProp& b : bounds) {
            if (b.target == target) return &b.expr;
        }
        return nullptr;
    };

    // geometry
    double x = 0, y = 0;
    ok &= num(el, QStringLiteral("x"), 0, &x, file, raw, where);
    ok &= num(el, QStringLiteral("y"), 0, &y, file, raw, where);
    QString wStatic = QStringLiteral("parent.width");
    QString hStatic = QStringLiteral("parent.height");
    if (!(templ && !el.contains(QStringLiteral("w")))) {
        if (!el.contains(QStringLiteral("w"))) {
            error(file, typeLine, where, QStringLiteral("missing \"w\" (width in pixels)"));
            ok = false;
        } else {
            double v = 0;
            ok &= num(el, QStringLiteral("w"), 0, &v, file, raw, where);
            wStatic = qmlNumber(v);
        }
    }
    if (!(templ && !el.contains(QStringLiteral("h")))) {
        if (!el.contains(QStringLiteral("h"))) {
            error(file, typeLine, where, QStringLiteral("missing \"h\" (height in pixels)"));
            ok = false;
        } else {
            double v = 0;
            ok &= num(el, QStringLiteral("h"), 0, &v, file, raw, where);
            hStatic = qmlNumber(v);
        }
    }
    for (const QString& key : {QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("w"), QStringLiteral("h"), QStringLiteral("opacity"), QStringLiteral("visible")})
        conflict(el, bounds, key, key, file, raw, where);
    if (box) {
        conflict(el, bounds, QStringLiteral("rotation"), QStringLiteral("rotation"), file, raw, where);
        conflict(el, bounds, QStringLiteral("scale"), QStringLiteral("scale"), file, raw, where);
    } else if (el.contains(QStringLiteral("rotation")) || el.contains(QStringLiteral("scale"))) {
        error(file, typeLine, where, QStringLiteral("\"rotation\" and \"scale\" are not supported on type \"%1\"").arg(type));
        ok = false;
    }

    double opacity = 1, rotation = 0, scale = 1, smooth = 0;
    bool visible = true;
    ok &= num(el, QStringLiteral("opacity"), 1, &opacity, file, raw, where);
    ok &= flag(el, QStringLiteral("visible"), true, &visible, file, raw, where);
    if (box) {
        ok &= num(el, QStringLiteral("rotation"), 0, &rotation, file, raw, where);
        ok &= num(el, QStringLiteral("scale"), 1, &scale, file, raw, where);
    }
    const bool hasSmooth = el.contains(QStringLiteral("smooth"));
    if (hasSmooth) {
        ok &= num(el, QStringLiteral("smooth"), 0, &smooth, file, raw, where);
        if (!smoothable) {
            error(file, findKeyLine(raw, QStringLiteral("smooth")), where + QStringLiteral(".smooth"),
                  QStringLiteral("\"smooth\" is not supported on type \"%1\"").arg(type));
            ok = false;
        }
        if (smooth < 0) { error(file, findKeyLine(raw, QStringLiteral("smooth")), where + QStringLiteral(".smooth"), QStringLiteral("must not be negative")); ok = false; }
    }
    QString origin = QStringLiteral("center");
    const bool hasOrigin = el.contains(QStringLiteral("origin"));
    QString originQml;
    if (hasOrigin) {
        ok &= str(el, QStringLiteral("origin"), QStringLiteral("center"), &origin, file, raw, where);
        if (!mapOrigin(origin, &originQml)) {
            error(file, findKeyLine(raw, QStringLiteral("origin")), where + QStringLiteral(".origin"),
                  QStringLiteral("must be center, top, bottom, left, right or a corner"));
            ok = false;
        }
    }

    // A value command (slider/dial) is either a name ("volume.setLevel") or an
    // object with fixed extra arguments: {"command": "equalizer.setBand",
    // "args": {"band": 3}}. The dragged value fills the single numeric argument
    // not supplied in "args". The result is a nyx.invoke(...) call using `v`.
    QString valueCommandCall;
    auto resolveValueCommand = [&]() -> bool {
        const int cmdLine = findKeyLine(raw, QStringLiteral("command"));
        const QJsonValue value = el.value(QStringLiteral("command"));
        QString cmd;
        QJsonObject extra;
        if (value.isString()) {
            cmd = value.toString();
        } else if (value.isObject()) {
            const QJsonObject obj = value.toObject();
            if (!obj.value(QStringLiteral("command")).isString()) {
                error(file, cmdLine, where + QStringLiteral(".command"),
                      QStringLiteral("command object needs a \"command\" string"));
                return false;
            }
            cmd = obj.value(QStringLiteral("command")).toString();
            const QJsonValue argsValue = obj.value(QStringLiteral("args"));
            if (!argsValue.isUndefined() && !argsValue.isNull() && !argsValue.isObject()) {
                error(file, cmdLine, where + QStringLiteral(".command.args"), QStringLiteral("\"args\" must be an object"));
                return false;
            }
            extra = argsValue.toObject();
        } else {
            error(file, cmdLine, where + QStringLiteral(".command"),
                  QStringLiteral("must be a command name or {\"command\": ..., \"args\": {...}}"));
            return false;
        }
        const CommandInfo* info = findCommand(cmd);
        if (!info) {
            error(file, cmdLine, where + QStringLiteral(".command"), QStringLiteral("unknown command \"%1\"").arg(cmd));
            return false;
        }
        if (!info->supported) {
            error(file, cmdLine, where + QStringLiteral(".command"),
                  QStringLiteral("command \"%1\" is %2").arg(cmd, info->note.isEmpty() ? QStringLiteral("not available") : info->note));
            return false;
        }
        for (auto it = extra.begin(); it != extra.end(); ++it) {
            bool known = false;
            for (const CommandArg& ca : info->args) known = known || ca.name == it.key();
            if (!known) {
                error(file, cmdLine, where + QStringLiteral(".command.args"),
                      QStringLiteral("command \"%1\" has no argument \"%2\"").arg(cmd, it.key()));
                return false;
            }
        }
        QStringList parts;
        const CommandArg* valueArg = nullptr;
        for (const CommandArg& ca : info->args) {
            if (extra.contains(ca.name)) {
                QString literal, err;
                if (!literalFor(extra.value(ca.name), argTargetKind(ca.kind), &literal, &err)) {
                    error(file, cmdLine, where + QStringLiteral(".command.args.") + ca.name,
                          QStringLiteral("argument \"%1\": %2").arg(ca.name, err));
                    return false;
                }
                if (!checkArgLiteral(ca, extra.value(ca.name), &err)) {
                    error(file, cmdLine, where + QStringLiteral(".command.args.") + ca.name,
                          QStringLiteral("argument \"%1\": %2").arg(ca.name, err));
                    return false;
                }
                parts << QStringLiteral("%1: %2").arg(qmlString(ca.name), literal);
            } else if (ca.required) {
                if (valueArg || ca.kind != ValueKind::Number) {
                    error(file, cmdLine, where + QStringLiteral(".command"),
                          QStringLiteral("command \"%1\" cannot be driven by a slider or dial (needs one numeric argument left for the dragged value; supply the others in \"args\")").arg(cmd));
                    return false;
                }
                valueArg = &ca;
            }
        }
        if (!valueArg) {
            error(file, cmdLine, where + QStringLiteral(".command"),
                  QStringLiteral("command \"%1\" cannot be driven by a slider or dial (needs one numeric argument left for the dragged value)").arg(cmd));
            return false;
        }
        parts << QStringLiteral("%1: v").arg(qmlString(valueArg->name));
        valueCommandCall = QStringLiteral("nyx.invoke(%1, { %2 })").arg(qmlString(cmd), parts.join(QStringLiteral(", ")));
        ++report_.commands;
        return true;
    };

    const QString qmlType = type == QLatin1String("rect") ? QStringLiteral("NyxRect")
        : type == QLatin1String("text") ? QStringLiteral("NyxText")
        : type == QLatin1String("image") ? QStringLiteral("NyxImage")
        : type == QLatin1String("group") ? QStringLiteral("NyxGroup")
        : type == QLatin1String("ring") ? QStringLiteral("NyxRing")
        : type == QLatin1String("dial") ? QStringLiteral("NyxDial")
        : type == QLatin1String("slider") ? QStringLiteral("NyxSlider")
        : type == QLatin1String("spectrum") ? QStringLiteral("NyxSpectrum")
        : type == QLatin1String("polygon") ? QStringLiteral("NyxPolygon")
        : type == QLatin1String("glow") ? QStringLiteral("NyxGlow")
        : type == QLatin1String("particles") ? QStringLiteral("NyxParticles")
        : type == QLatin1String("aurora") ? QStringLiteral("NyxAurora")
        : type == QLatin1String("wave") ? QStringLiteral("NyxWave")
        : type == QLatin1String("model3d") ? QStringLiteral("NyxModel3D")
        : type == QLatin1String("shader") ? QStringLiteral("NyxShader")
        : QStringLiteral("NyxList");

    emitLine(sink, indent, qmlType + QStringLiteral(" {"));
    if (!id.isEmpty() && !ctx.localScope) emitLine(sink, indent + 1, QStringLiteral("id: ") + sanitizeId(id));
    auto line = [&sink, indent](const QString& text) { emitLine(sink, indent + 1, text); };
    line(QStringLiteral("x: ") + value(QStringLiteral("x"), qmlNumber(x), bounds));
    line(QStringLiteral("y: ") + value(QStringLiteral("y"), qmlNumber(y), bounds));
    line(QStringLiteral("width: ") + value(QStringLiteral("w"), wStatic, bounds));
    line(QStringLiteral("height: ") + value(QStringLiteral("h"), hStatic, bounds));
    line(QStringLiteral("opacity: ") + value(QStringLiteral("opacity"), qmlNumber(opacity), bounds));
    line(QStringLiteral("visible: ") + value(QStringLiteral("visible"), visible ? QStringLiteral("true") : QStringLiteral("false"), bounds));
    if (box) {
        line(QStringLiteral("rotation: ") + value(QStringLiteral("rotation"), qmlNumber(rotation), bounds));
        line(QStringLiteral("scale: ") + value(QStringLiteral("scale"), qmlNumber(scale), bounds));
        if (hasOrigin && !originQml.isEmpty()) line(QStringLiteral("transformOrigin: ") + originQml);
    }
    if (smoothable) line(QStringLiteral("smoothMs: ") + QString::number(qRound(smooth)));

    QString childSink;

    // Reads an optional array of 1..6 colour strings (particle, ribbon lists).
    auto colourList = [&](const QString& key, int minCount, int maxCount, QStringList* out, bool* given) -> bool {
        *out = QStringList();
        *given = el.contains(key);
        if (!*given) return true;
        const QJsonValue v = el.value(key);
        const QJsonArray arr = v.toArray();
        if (!v.isArray() || arr.size() < minCount || arr.size() > maxCount) {
            error(file, findKeyLine(raw, key), where + QLatin1Char('.') + key,
                  QStringLiteral("needs %1 to %2 colour strings").arg(minCount).arg(maxCount));
            return false;
        }
        for (const QJsonValue& entry : arr) {
            if (!entry.isString() || !isColor(entry.toString())) {
                error(file, findKeyLine(raw, key), where + QLatin1Char('.') + key,
                      QStringLiteral("entries must be colour strings like #8ff7ff"));
                return false;
            }
            out->append(entry.toString());
        }
        return true;
    };

    if (type == QLatin1String("rect")) {
        conflict(el, bounds, QStringLiteral("fill"), QStringLiteral("fill"), file, raw, where);
        conflict(el, bounds, QStringLiteral("fill"), QStringLiteral("gradient"), file, raw, where);
        conflict(el, bounds, QStringLiteral("stroke"), QStringLiteral("stroke"), file, raw, where);
        double radius = 0, borderWidth = 0;
        ok &= num(el, QStringLiteral("radius"), 0, &radius, file, raw, where);
        QString fill = QStringLiteral("#ffffff");
        if (!bound(QStringLiteral("fill"))) ok &= colour(el, QStringLiteral("fill"), QStringLiteral("#ffffff"), &fill, file, raw, where);
        const bool hasGradient = el.contains(QStringLiteral("gradient")) && !bound(QStringLiteral("fill"));
        QString stops;
        bool horizontal = false;
        if (hasGradient) ok &= gradient(el.value(QStringLiteral("gradient")), &stops, &horizontal, file, raw, where);
        const bool strokeGiven = el.contains(QStringLiteral("stroke")) || bound(QStringLiteral("stroke")) != nullptr;
        ok &= num(el, QStringLiteral("borderWidth"), strokeGiven ? 1 : 0, &borderWidth, file, raw, where);
        QString stroke = QStringLiteral("transparent");
        if (!bound(QStringLiteral("stroke"))) ok &= colour(el, QStringLiteral("stroke"), QStringLiteral("transparent"), &stroke, file, raw, where);
        line(QStringLiteral("fill: ") + value(QStringLiteral("fill"), qmlString(fill), bounds));
        if (hasGradient && !stops.isEmpty()) {
            line(QStringLiteral("gradientStops: ") + stops);
            line(QStringLiteral("gradientHorizontal: ") + (horizontal ? QStringLiteral("true") : QStringLiteral("false")));
        }
        line(QStringLiteral("radius: ") + value(QStringLiteral("radius"), qmlNumber(radius), bounds));
        line(QStringLiteral("strokeColor: ") + value(QStringLiteral("stroke"), qmlString(stroke), bounds));
        line(QStringLiteral("strokeWidth: ") + qmlNumber(borderWidth));
    } else if (type == QLatin1String("text")) {
        conflict(el, bounds, QStringLiteral("text"), QStringLiteral("text"), file, raw, where);
        conflict(el, bounds, QStringLiteral("color"), QStringLiteral("color"), file, raw, where);
        QString textStatic, color = QStringLiteral("#ffffff"), family, align = QStringLiteral("left"), valign = QStringLiteral("center");
        double size = 14, weight = 400, letterSpacing = 0;
        bool elide = false, italic = false;
        if (!bound(QStringLiteral("text"))) ok &= str(el, QStringLiteral("text"), QString(), &textStatic, file, raw, where);
        if (!bound(QStringLiteral("color"))) ok &= colour(el, QStringLiteral("color"), QStringLiteral("#ffffff"), &color, file, raw, where);
        ok &= num(el, QStringLiteral("size"), 14, &size, file, raw, where);
        ok &= num(el, QStringLiteral("weight"), 400, &weight, file, raw, where);
        ok &= num(el, QStringLiteral("letterSpacing"), 0, &letterSpacing, file, raw, where);
        ok &= str(el, QStringLiteral("family"), QString(), &family, file, raw, where);
        ok &= str(el, QStringLiteral("align"), QStringLiteral("left"), &align, file, raw, where);
        ok &= str(el, QStringLiteral("valign"), QStringLiteral("center"), &valign, file, raw, where);
        ok &= flag(el, QStringLiteral("elide"), false, &elide, file, raw, where);
        ok &= flag(el, QStringLiteral("italic"), false, &italic, file, raw, where);
        const QString halign = align == QLatin1String("left") ? QStringLiteral("Text.AlignLeft")
            : align == QLatin1String("center") ? QStringLiteral("Text.AlignHCenter")
            : align == QLatin1String("right") ? QStringLiteral("Text.AlignRight") : QString();
        if (halign.isEmpty()) { error(file, findKeyLine(raw, QStringLiteral("align")), where + QStringLiteral(".align"), QStringLiteral("must be left, center or right")); ok = false; }
        const QString vqml = valign == QLatin1String("top") ? QStringLiteral("Text.AlignTop")
            : valign == QLatin1String("center") ? QStringLiteral("Text.AlignVCenter")
            : valign == QLatin1String("bottom") ? QStringLiteral("Text.AlignBottom") : QString();
        if (vqml.isEmpty()) { error(file, findKeyLine(raw, QStringLiteral("valign")), where + QStringLiteral(".valign"), QStringLiteral("must be top, center or bottom")); ok = false; }
        line(QStringLiteral("text: ") + value(QStringLiteral("text"), qmlString(textStatic), bounds));
        line(QStringLiteral("textColor: ") + value(QStringLiteral("color"), qmlString(color), bounds));
        line(QStringLiteral("size: ") + qmlNumber(size));
        line(QStringLiteral("weight: ") + qmlNumber(weight));
        if (!family.isEmpty()) line(QStringLiteral("family: ") + qmlString(family));
        if (letterSpacing != 0) line(QStringLiteral("letterSpacing: ") + qmlNumber(letterSpacing));
        line(QStringLiteral("align: ") + (halign.isEmpty() ? QStringLiteral("Text.AlignLeft") : halign));
        line(QStringLiteral("valign: ") + (vqml.isEmpty() ? QStringLiteral("Text.AlignVCenter") : vqml));
        line(QStringLiteral("elide: ") + (elide ? QStringLiteral("true") : QStringLiteral("false")));
        line(QStringLiteral("italic: ") + (italic ? QStringLiteral("true") : QStringLiteral("false")));
    } else if (type == QLatin1String("image")) {
        QString src, fit = QStringLiteral("contain");
        ok &= str(el, QStringLiteral("src"), QString(), &src, file, raw, where);
        ok &= str(el, QStringLiteral("fit"), QStringLiteral("contain"), &fit, file, raw, where);
        if (src.isEmpty()) {
            error(file, typeLine, where + QStringLiteral(".src"), QStringLiteral("image needs a \"src\" path to an asset inside the pack"));
            ok = false;
        } else {
            QString absolute, canonical;
            if (!resolveInsidePack(packDir_, src, &absolute, &canonical) || !QFileInfo::exists(absolute)) {
                error(file, findKeyLine(raw, QStringLiteral("src")), where + QStringLiteral(".src"),
                      QStringLiteral("asset \"%1\" was not found inside the pack").arg(src));
                ok = false;
            } else {
                line(QStringLiteral("source: ") + qmlString(QUrl::fromLocalFile(absolute).toString()));
            }
        }
        const QString mode = fit == QLatin1String("fill") ? QStringLiteral("Image.Stretch")
            : fit == QLatin1String("contain") ? QStringLiteral("Image.PreserveAspectFit")
            : fit == QLatin1String("cover") ? QStringLiteral("Image.PreserveAspectCrop") : QString();
        if (mode.isEmpty()) { error(file, findKeyLine(raw, QStringLiteral("fit")), where + QStringLiteral(".fit"), QStringLiteral("must be fill, contain or cover")); ok = false; }
        line(QStringLiteral("fillMode: ") + (mode.isEmpty() ? QStringLiteral("Image.PreserveAspectFit") : mode));
    } else if (type == QLatin1String("polygon")) {
        conflict(el, bounds, QStringLiteral("fill"), QStringLiteral("fill"), file, raw, where);
        conflict(el, bounds, QStringLiteral("fill"), QStringLiteral("gradient"), file, raw, where);
        conflict(el, bounds, QStringLiteral("stroke"), QStringLiteral("stroke"), file, raw, where);
        const QJsonValue ptsValue = el.value(QStringLiteral("points"));
        QStringList pointPairs;
        if (!ptsValue.isArray() || ptsValue.toArray().size() < 3) {
            error(file, findKeyLine(raw, QStringLiteral("points")), where + QStringLiteral(".points"),
                  QStringLiteral("polygon needs \"points\": [[x, y], ...] with at least three points"));
            ok = false;
        } else {
            for (const QJsonValue& p : ptsValue.toArray()) {
                const QJsonArray pair = p.toArray();
                if (!p.isArray() || pair.size() != 2 || !pair.at(0).isDouble() || !pair.at(1).isDouble()) {
                    error(file, findKeyLine(raw, QStringLiteral("points")), where + QStringLiteral(".points"),
                          QStringLiteral("each point must be [x, y] in element pixels"));
                    ok = false;
                    pointPairs.clear();
                    break;
                }
                pointPairs << QStringLiteral("[%1, %2]").arg(qmlNumber(pair.at(0).toDouble()), qmlNumber(pair.at(1).toDouble()));
            }
        }
        QString fill = QStringLiteral("#ffffff"), stops;
        bool horizontal = false;
        if (!bound(QStringLiteral("fill"))) ok &= colour(el, QStringLiteral("fill"), QStringLiteral("#ffffff"), &fill, file, raw, where);
        const bool hasGradient = el.contains(QStringLiteral("gradient")) && !bound(QStringLiteral("fill"));
        if (hasGradient) ok &= gradient(el.value(QStringLiteral("gradient")), &stops, &horizontal, file, raw, where);
        const bool strokeGiven = el.contains(QStringLiteral("stroke")) || bound(QStringLiteral("stroke")) != nullptr;
        double borderWidth = 0;
        ok &= num(el, QStringLiteral("borderWidth"), strokeGiven ? 1 : 0, &borderWidth, file, raw, where);
        QString stroke = QStringLiteral("transparent");
        if (!bound(QStringLiteral("stroke"))) ok &= colour(el, QStringLiteral("stroke"), QStringLiteral("transparent"), &stroke, file, raw, where);
        if (borderWidth < 0) { error(file, findKeyLine(raw, QStringLiteral("borderWidth")), where + QStringLiteral(".borderWidth"), QStringLiteral("must not be negative")); ok = false; }
        line(QStringLiteral("points: [%1]").arg(pointPairs.join(QStringLiteral(", "))));
        line(QStringLiteral("fillColor: ") + value(QStringLiteral("fill"), qmlString(fill), bounds));
        if (hasGradient && !stops.isEmpty()) {
            line(QStringLiteral("gradientStops: ") + stops);
            line(QStringLiteral("gradientHorizontal: ") + (horizontal ? QStringLiteral("true") : QStringLiteral("false")));
        }
        line(QStringLiteral("strokeColor: ") + value(QStringLiteral("stroke"), qmlString(stroke), bounds));
        line(QStringLiteral("strokeWidth: ") + qmlNumber(borderWidth));
    } else if (type == QLatin1String("group")) {
        conflict(el, bounds, QStringLiteral("fill"), QStringLiteral("fill"), file, raw, where);
        conflict(el, bounds, QStringLiteral("fill"), QStringLiteral("gradient"), file, raw, where);
        double radius = 0, borderWidth = 0;
        QString fill = QStringLiteral("transparent"), stroke = QStringLiteral("transparent"), stops;
        bool clip = false, horizontal = false;
        if (!bound(QStringLiteral("fill"))) ok &= colour(el, QStringLiteral("fill"), QStringLiteral("transparent"), &fill, file, raw, where);
        const bool hasGradient = el.contains(QStringLiteral("gradient")) && !bound(QStringLiteral("fill"));
        if (hasGradient) ok &= gradient(el.value(QStringLiteral("gradient")), &stops, &horizontal, file, raw, where);
        ok &= num(el, QStringLiteral("radius"), 0, &radius, file, raw, where);
        ok &= colour(el, QStringLiteral("stroke"), QStringLiteral("transparent"), &stroke, file, raw, where);
        ok &= num(el, QStringLiteral("borderWidth"), el.contains(QStringLiteral("stroke")) ? 1 : 0, &borderWidth, file, raw, where);
        ok &= flag(el, QStringLiteral("clip"), false, &clip, file, raw, where);
        line(QStringLiteral("fill: ") + value(QStringLiteral("fill"), qmlString(fill), bounds));
        if (hasGradient && !stops.isEmpty()) {
            line(QStringLiteral("gradientStops: ") + stops);
            line(QStringLiteral("gradientHorizontal: ") + (horizontal ? QStringLiteral("true") : QStringLiteral("false")));
        }
        line(QStringLiteral("radius: ") + qmlNumber(radius));
        line(QStringLiteral("stroke: ") + qmlString(stroke));
        line(QStringLiteral("borderWidth: ") + qmlNumber(borderWidth));
        line(QStringLiteral("clipChildren: ") + (clip ? QStringLiteral("true") : QStringLiteral("false")));
        if (el.contains(QStringLiteral("children"))) {
            const QJsonValue children = el.value(QStringLiteral("children"));
            if (!children.isArray()) {
                error(file, findKeyLine(raw, QStringLiteral("children")), where + QStringLiteral(".children"), QStringLiteral("must be an array of elements"));
                ok = false;
            } else {
                const QJsonArray arr = children.toArray();
                for (int i = 0; i < arr.size(); ++i) {
                    if (!arr.at(i).isObject()) {
                        error(file, findKeyLine(raw, QStringLiteral("children")), where + QStringLiteral(".children[%1]").arg(i), QStringLiteral("must be an element object"));
                        ok = false;
                        continue;
                    }
                    const QString subId = arr.at(i).toObject().value(QStringLiteral("element")).toString();
                    QString subWhere = where + QStringLiteral("/children[%1]").arg(i);
                    if (!subId.isEmpty()) subWhere += QStringLiteral(" \"%1\"").arg(subId);
                    ok &= parseElement(arr.at(i).toObject(), file, raw, ctx, subWhere, indent + 1, childSink);
                }
            }
        }
    } else if (type == QLatin1String("ring")) {
        conflict(el, bounds, QStringLiteral("value"), QStringLiteral("value"), file, raw, where);
        conflict(el, bounds, QStringLiteral("color"), QStringLiteral("color"), file, raw, where);
        double thickness = 8, minV = 0, maxV = 1, startAngle = 0, sweep = 360;
        QString color = QStringLiteral("#4fd1c5"), track = QStringLiteral("transparent"), cap = QStringLiteral("round");
        ok &= num(el, QStringLiteral("thickness"), 8, &thickness, file, raw, where);
        ok &= num(el, QStringLiteral("min"), 0, &minV, file, raw, where);
        ok &= num(el, QStringLiteral("max"), 1, &maxV, file, raw, where);
        ok &= num(el, QStringLiteral("startAngle"), 0, &startAngle, file, raw, where);
        ok &= num(el, QStringLiteral("sweep"), 360, &sweep, file, raw, where);
        if (!bound(QStringLiteral("color"))) ok &= colour(el, QStringLiteral("color"), QStringLiteral("#4fd1c5"), &color, file, raw, where);
        ok &= colour(el, QStringLiteral("track"), QStringLiteral("transparent"), &track, file, raw, where);
        ok &= str(el, QStringLiteral("cap"), QStringLiteral("round"), &cap, file, raw, where);
        if (thickness <= 0) { error(file, findKeyLine(raw, QStringLiteral("thickness")), where + QStringLiteral(".thickness"), QStringLiteral("must be positive")); ok = false; }
        if (maxV <= minV) { error(file, findKeyLine(raw, QStringLiteral("max")), where + QStringLiteral(".max"), QStringLiteral("must be greater than \"min\"")); ok = false; }
        if (cap != QLatin1String("round") && cap != QLatin1String("flat")) { error(file, findKeyLine(raw, QStringLiteral("cap")), where + QStringLiteral(".cap"), QStringLiteral("must be round or flat")); ok = false; cap = QStringLiteral("round"); }
        line(QStringLiteral("value: ") + value(QStringLiteral("value"), QStringLiteral("0"), bounds));
        line(QStringLiteral("min: ") + qmlNumber(minV));
        line(QStringLiteral("max: ") + qmlNumber(maxV));
        line(QStringLiteral("startAngle: ") + qmlNumber(startAngle));
        line(QStringLiteral("sweep: ") + qmlNumber(sweep));
        line(QStringLiteral("thickness: ") + qmlNumber(thickness));
        line(QStringLiteral("color: ") + value(QStringLiteral("color"), qmlString(color), bounds));
        line(QStringLiteral("track: ") + qmlString(track));
        line(QStringLiteral("roundCap: ") + (cap == QLatin1String("round") ? QStringLiteral("true") : QStringLiteral("false")));
    } else if (type == QLatin1String("dial")) {
        conflict(el, bounds, QStringLiteral("value"), QStringLiteral("value"), file, raw, where);
        conflict(el, bounds, QStringLiteral("color"), QStringLiteral("color"), file, raw, where);
        double thickness = 10, minV = 0, maxV = 1, startAngle = -135, sweep = 270, sensitivity = 160;
        QString color = QStringLiteral("#ffb347"), track = QStringLiteral("transparent"), cap = QStringLiteral("round");
        bool live = true;
        ok &= num(el, QStringLiteral("thickness"), 10, &thickness, file, raw, where);
        ok &= num(el, QStringLiteral("min"), 0, &minV, file, raw, where);
        ok &= num(el, QStringLiteral("max"), 1, &maxV, file, raw, where);
        ok &= num(el, QStringLiteral("startAngle"), -135, &startAngle, file, raw, where);
        ok &= num(el, QStringLiteral("sweep"), 270, &sweep, file, raw, where);
        ok &= num(el, QStringLiteral("sensitivity"), 160, &sensitivity, file, raw, where);
        if (!bound(QStringLiteral("color"))) ok &= colour(el, QStringLiteral("color"), QStringLiteral("#ffb347"), &color, file, raw, where);
        ok &= colour(el, QStringLiteral("track"), QStringLiteral("transparent"), &track, file, raw, where);
        ok &= str(el, QStringLiteral("cap"), QStringLiteral("round"), &cap, file, raw, where);
        ok &= flag(el, QStringLiteral("live"), true, &live, file, raw, where);
        if (!el.contains(QStringLiteral("command"))) {
            error(file, typeLine, where + QStringLiteral(".command"), QStringLiteral("dial needs a \"command\" such as volume.setLevel"));
            ok = false;
        } else {
            ok = resolveValueCommand() && ok;
        }
        if (thickness <= 0) { error(file, findKeyLine(raw, QStringLiteral("thickness")), where + QStringLiteral(".thickness"), QStringLiteral("must be positive")); ok = false; }
        if (maxV <= minV) { error(file, findKeyLine(raw, QStringLiteral("max")), where + QStringLiteral(".max"), QStringLiteral("must be greater than \"min\"")); ok = false; }
        if (sensitivity <= 0) { error(file, findKeyLine(raw, QStringLiteral("sensitivity")), where + QStringLiteral(".sensitivity"), QStringLiteral("must be positive")); ok = false; }
        if (cap != QLatin1String("round") && cap != QLatin1String("flat")) { error(file, findKeyLine(raw, QStringLiteral("cap")), where + QStringLiteral(".cap"), QStringLiteral("must be round or flat")); ok = false; cap = QStringLiteral("round"); }
        line(QStringLiteral("value: ") + value(QStringLiteral("value"), QStringLiteral("0"), bounds));
        line(QStringLiteral("min: ") + qmlNumber(minV));
        line(QStringLiteral("max: ") + qmlNumber(maxV));
        line(QStringLiteral("startAngle: ") + qmlNumber(startAngle));
        line(QStringLiteral("sweep: ") + qmlNumber(sweep));
        line(QStringLiteral("thickness: ") + qmlNumber(thickness));
        line(QStringLiteral("color: ") + value(QStringLiteral("color"), qmlString(color), bounds));
        line(QStringLiteral("track: ") + qmlString(track));
        line(QStringLiteral("roundCap: ") + (cap == QLatin1String("round") ? QStringLiteral("true") : QStringLiteral("false")));
        line(QStringLiteral("sensitivity: ") + qmlNumber(sensitivity));
        line(QStringLiteral("live: ") + (live ? QStringLiteral("true") : QStringLiteral("false")));
        if (!valueCommandCall.isEmpty())
            line(QStringLiteral("onCommitted: function(v) { %1 }").arg(valueCommandCall));
    } else if (type == QLatin1String("slider")) {
        conflict(el, bounds, QStringLiteral("value"), QStringLiteral("value"), file, raw, where);
        conflict(el, bounds, QStringLiteral("max"), QStringLiteral("max"), file, raw, where);
        conflict(el, bounds, QStringLiteral("min"), QStringLiteral("min"), file, raw, where);
        conflict(el, bounds, QStringLiteral("fill"), QStringLiteral("fill"), file, raw, where);
        conflict(el, bounds, QStringLiteral("fill"), QStringLiteral("gradient"), file, raw, where);
        double minV = 0, trackThickness = 6, radius = -1, thumbSize = 8, maxStatic = 1;
        QString track = QStringLiteral("#26ffffff"), fill = QStringLiteral("#ffffff"), thumbColor = QStringLiteral("#ffffff"), orientation = QStringLiteral("horizontal"), stops;
        bool thumbVisible = true, live = false, horizontal = false;
        const bool maxBound = bound(QStringLiteral("max")) != nullptr;
        ok &= num(el, QStringLiteral("min"), 0, &minV, file, raw, where);
        if (!maxBound) ok &= num(el, QStringLiteral("max"), 1, &maxStatic, file, raw, where);
        ok &= num(el, QStringLiteral("trackThickness"), 6, &trackThickness, file, raw, where);
        ok &= num(el, QStringLiteral("radius"), trackThickness / 2.0, &radius, file, raw, where);
        ok &= num(el, QStringLiteral("thumbSize"), 8, &thumbSize, file, raw, where);
        if (!bound(QStringLiteral("fill"))) ok &= colour(el, QStringLiteral("fill"), QStringLiteral("#ffffff"), &fill, file, raw, where);
        const bool hasGradient = el.contains(QStringLiteral("gradient")) && !bound(QStringLiteral("fill"));
        if (hasGradient) ok &= gradient(el.value(QStringLiteral("gradient")), &stops, &horizontal, file, raw, where);
        ok &= colour(el, QStringLiteral("track"), QStringLiteral("#26ffffff"), &track, file, raw, where);
        ok &= colour(el, QStringLiteral("thumbColor"), QStringLiteral("#ffffff"), &thumbColor, file, raw, where);
        ok &= flag(el, QStringLiteral("thumb"), true, &thumbVisible, file, raw, where);
        ok &= flag(el, QStringLiteral("live"), false, &live, file, raw, where);
        ok &= str(el, QStringLiteral("orientation"), QStringLiteral("horizontal"), &orientation, file, raw, where);
        if (orientation != QLatin1String("horizontal") && orientation != QLatin1String("vertical")) { error(file, findKeyLine(raw, QStringLiteral("orientation")), where + QStringLiteral(".orientation"), QStringLiteral("must be horizontal or vertical")); ok = false; }
        if (trackThickness <= 0) { error(file, findKeyLine(raw, QStringLiteral("trackThickness")), where + QStringLiteral(".trackThickness"), QStringLiteral("must be positive")); ok = false; }
        if (thumbSize < 0) { error(file, findKeyLine(raw, QStringLiteral("thumbSize")), where + QStringLiteral(".thumbSize"), QStringLiteral("must not be negative")); ok = false; }
        if (!el.contains(QStringLiteral("command"))) {
            error(file, typeLine, where + QStringLiteral(".command"), QStringLiteral("slider needs a \"command\" such as seek.seekTo or volume.setLevel"));
            ok = false;
        } else {
            ok = resolveValueCommand() && ok;
        }
        line(QStringLiteral("boundValue: ") + value(QStringLiteral("value"), QStringLiteral("0"), bounds));
        line(QStringLiteral("min: ") + value(QStringLiteral("min"), qmlNumber(minV), bounds));
        line(QStringLiteral("max: ") + value(QStringLiteral("max"), qmlNumber(maxStatic), bounds));
        line(QStringLiteral("vertical: ") + (orientation == QLatin1String("vertical") ? QStringLiteral("true") : QStringLiteral("false")));
        line(QStringLiteral("trackThickness: ") + qmlNumber(trackThickness));
        line(QStringLiteral("barRadius: ") + qmlNumber(radius));
        line(QStringLiteral("trackColor: ") + qmlString(track));
        line(QStringLiteral("fillColor: ") + value(QStringLiteral("fill"), qmlString(fill), bounds));
        if (hasGradient && !stops.isEmpty()) {
            line(QStringLiteral("gradientStops: ") + stops);
            line(QStringLiteral("gradientHorizontal: ") + (horizontal ? QStringLiteral("true") : QStringLiteral("false")));
        }
        line(QStringLiteral("thumbVisible: ") + (thumbVisible ? QStringLiteral("true") : QStringLiteral("false")));
        line(QStringLiteral("thumbColor: ") + qmlString(thumbColor));
        line(QStringLiteral("thumbSize: ") + qmlNumber(thumbSize));
        line(QStringLiteral("live: ") + (live ? QStringLiteral("true") : QStringLiteral("false")));
        if (!valueCommandCall.isEmpty())
            line(QStringLiteral("onCommitted: function(v) { %1 }").arg(valueCommandCall));
    } else if (type == QLatin1String("spectrum")) {
        conflict(el, bounds, QStringLiteral("values"), QStringLiteral("values"), file, raw, where);
        int bars = 24;
        double gap = 3, barRadius = 1;
        QString color = QStringLiteral("#4fd1c5");
        bool idle = true;
        ok &= integer(el, QStringLiteral("bars"), 24, &bars, file, raw, where);
        ok &= num(el, QStringLiteral("gap"), 3, &gap, file, raw, where);
        ok &= colour(el, QStringLiteral("color"), QStringLiteral("#4fd1c5"), &color, file, raw, where);
        ok &= num(el, QStringLiteral("barRadius"), 1, &barRadius, file, raw, where);
        ok &= flag(el, QStringLiteral("idle"), true, &idle, file, raw, where);
        if (bars < 2 || bars > 128) { error(file, findKeyLine(raw, QStringLiteral("bars")), where + QStringLiteral(".bars"), QStringLiteral("must be between 2 and 128")); ok = false; bars = 24; }
        if (gap < 0) { error(file, findKeyLine(raw, QStringLiteral("gap")), where + QStringLiteral(".gap"), QStringLiteral("must not be negative")); ok = false; }
        line(QStringLiteral("values: ") + value(QStringLiteral("values"), QStringLiteral("null"), bounds));
        line(QStringLiteral("bars: ") + QString::number(bars));
        line(QStringLiteral("gap: ") + qmlNumber(gap));
        line(QStringLiteral("color: ") + qmlString(color));
        line(QStringLiteral("barRadius: ") + qmlNumber(barRadius));
        line(QStringLiteral("idle: ") + (idle ? QStringLiteral("true") : QStringLiteral("false")));
    } else if (type == QLatin1String("glow")) {
        conflict(el, bounds, QStringLiteral("color"), QStringLiteral("color"), file, raw, where);
        conflict(el, bounds, QStringLiteral("intensity"), QStringLiteral("intensity"), file, raw, where);
        QString tint = QStringLiteral("#ffffff");
        if (!bound(QStringLiteral("color"))) ok &= colour(el, QStringLiteral("color"), QStringLiteral("#ffffff"), &tint, file, raw, where);
        double intensity = 0.8;
        ok &= num(el, QStringLiteral("intensity"), 0.8, &intensity, file, raw, where);
        if (intensity < 0 || intensity > 1) {
            error(file, findKeyLine(raw, QStringLiteral("intensity")), where + QStringLiteral(".intensity"), QStringLiteral("must be between 0 and 1"));
            ok = false;
        }
        line(QStringLiteral("tint: ") + value(QStringLiteral("color"), qmlString(tint), bounds));
        line(QStringLiteral("intensity: ") + value(QStringLiteral("intensity"), qmlNumber(intensity), bounds));
    } else if (type == QLatin1String("particles")) {
        conflict(el, bounds, QStringLiteral("speed"), QStringLiteral("speed"), file, raw, where);
        int count = 36, seed = 1;
        double sizeMin = 1.4, sizeMax = 3.6, speed = 24;
        bool twinkle = true, halo = true, colorsGiven = false;
        QString direction = QStringLiteral("up");
        QStringList colors;
        ok &= integer(el, QStringLiteral("count"), 36, &count, file, raw, where);
        if (count < 1 || count > 400) { error(file, findKeyLine(raw, QStringLiteral("count")), where + QStringLiteral(".count"), QStringLiteral("must be between 1 and 400")); ok = false; }
        ok &= colourList(QStringLiteral("colors"), 1, 4, &colors, &colorsGiven);
        if (!colorsGiven || colors.isEmpty()) colors << QStringLiteral("#ffffff");
        ok &= num(el, QStringLiteral("sizeMin"), 1.4, &sizeMin, file, raw, where);
        ok &= num(el, QStringLiteral("sizeMax"), 3.6, &sizeMax, file, raw, where);
        if (sizeMin < 0.3 || sizeMax < sizeMin || sizeMax > 48) { error(file, findKeyLine(raw, QStringLiteral("sizeMax")), where + QStringLiteral(".sizeMax"), QStringLiteral("needs 0.3 <= sizeMin <= sizeMax <= 48")); ok = false; }
        ok &= num(el, QStringLiteral("speed"), 24, &speed, file, raw, where);
        if (speed < 0) { error(file, findKeyLine(raw, QStringLiteral("speed")), where + QStringLiteral(".speed"), QStringLiteral("must not be negative")); ok = false; }
        ok &= str(el, QStringLiteral("direction"), QStringLiteral("up"), &direction, file, raw, where);
        if (direction != QLatin1String("up") && direction != QLatin1String("down") && direction != QLatin1String("left") && direction != QLatin1String("right")) {
            error(file, findKeyLine(raw, QStringLiteral("direction")), where + QStringLiteral(".direction"), QStringLiteral("must be up, down, left or right"));
            ok = false;
        }
        ok &= flag(el, QStringLiteral("twinkle"), true, &twinkle, file, raw, where);
        ok &= flag(el, QStringLiteral("glow"), true, &halo, file, raw, where);
        ok &= integer(el, QStringLiteral("seed"), 1, &seed, file, raw, where);
        if (seed < 0) { error(file, findKeyLine(raw, QStringLiteral("seed")), where + QStringLiteral(".seed"), QStringLiteral("must not be negative")); ok = false; }
        QStringList quoted;
        for (const QString& c : colors) quoted << qmlString(c);
        line(QStringLiteral("count: ") + QString::number(count));
        line(QStringLiteral("particleColors: [%1]").arg(quoted.join(QStringLiteral(", "))));
        line(QStringLiteral("sizeMin: ") + qmlNumber(sizeMin));
        line(QStringLiteral("sizeMax: ") + qmlNumber(sizeMax));
        line(QStringLiteral("speed: ") + value(QStringLiteral("speed"), qmlNumber(speed), bounds));
        line(QStringLiteral("direction: ") + qmlString(direction));
        line(QStringLiteral("twinkle: ") + (twinkle ? QStringLiteral("true") : QStringLiteral("false")));
        line(QStringLiteral("halo: ") + (halo ? QStringLiteral("true") : QStringLiteral("false")));
        line(QStringLiteral("seed: ") + QString::number(seed));
    } else if (type == QLatin1String("aurora")) {
        conflict(el, bounds, QStringLiteral("speed"), QStringLiteral("speed"), file, raw, where);
        conflict(el, bounds, QStringLiteral("amplitude"), QStringLiteral("amplitude"), file, raw, where);
        bool colorsGiven = false;
        QStringList colors;
        ok &= colourList(QStringLiteral("colors"), 2, 4, &colors, &colorsGiven);
        if (!colorsGiven || colors.size() < 2) colors = QStringList{QStringLiteral("#5ce1e6"), QStringLiteral("#b18cff")};
        int bands = 3;
        double speed = 0.35, amplitude = 0.28;
        ok &= integer(el, QStringLiteral("bands"), 3, &bands, file, raw, where);
        if (bands < 1 || bands > 8) { error(file, findKeyLine(raw, QStringLiteral("bands")), where + QStringLiteral(".bands"), QStringLiteral("must be between 1 and 8")); ok = false; }
        ok &= num(el, QStringLiteral("speed"), 0.35, &speed, file, raw, where);
        ok &= num(el, QStringLiteral("amplitude"), 0.28, &amplitude, file, raw, where);
        if (speed < 0 || speed > 8) { error(file, findKeyLine(raw, QStringLiteral("speed")), where + QStringLiteral(".speed"), QStringLiteral("must be between 0 and 8")); ok = false; }
        if (amplitude < 0 || amplitude > 1) { error(file, findKeyLine(raw, QStringLiteral("amplitude")), where + QStringLiteral(".amplitude"), QStringLiteral("must be between 0 and 1")); ok = false; }
        QStringList quoted;
        for (const QString& c : colors) quoted << qmlString(c);
        line(QStringLiteral("ribbonColors: [%1]").arg(quoted.join(QStringLiteral(", "))));
        line(QStringLiteral("bands: ") + QString::number(bands));
        line(QStringLiteral("speed: ") + value(QStringLiteral("speed"), qmlNumber(speed), bounds));
        line(QStringLiteral("amplitude: ") + value(QStringLiteral("amplitude"), qmlNumber(amplitude), bounds));
    } else if (type == QLatin1String("wave")) {
        conflict(el, bounds, QStringLiteral("color"), QStringLiteral("color"), file, raw, where);
        conflict(el, bounds, QStringLiteral("speed"), QStringLiteral("speed"), file, raw, where);
        conflict(el, bounds, QStringLiteral("amplitude"), QStringLiteral("amplitude"), file, raw, where);
        int rows = 7;
        double amplitude = 0.32, speed = 0.55, frequency = 3.0;
        bool wire = true;
        QString color = QStringLiteral("#8ff7ff"), colorTop = QStringLiteral("#8ff7ff");
        ok &= integer(el, QStringLiteral("rows"), 7, &rows, file, raw, where);
        if (rows < 2 || rows > 16) { error(file, findKeyLine(raw, QStringLiteral("rows")), where + QStringLiteral(".rows"), QStringLiteral("must be between 2 and 16")); ok = false; }
        ok &= num(el, QStringLiteral("amplitude"), 0.32, &amplitude, file, raw, where);
        if (amplitude < 0 || amplitude > 1) { error(file, findKeyLine(raw, QStringLiteral("amplitude")), where + QStringLiteral(".amplitude"), QStringLiteral("must be between 0 and 1")); ok = false; }
        ok &= num(el, QStringLiteral("speed"), 0.55, &speed, file, raw, where);
        if (speed < 0 || speed > 8) { error(file, findKeyLine(raw, QStringLiteral("speed")), where + QStringLiteral(".speed"), QStringLiteral("must be between 0 and 8")); ok = false; }
        ok &= num(el, QStringLiteral("frequency"), 3.0, &frequency, file, raw, where);
        if (frequency < 0.25 || frequency > 16) { error(file, findKeyLine(raw, QStringLiteral("frequency")), where + QStringLiteral(".frequency"), QStringLiteral("must be between 0.25 and 16")); ok = false; }
        ok &= flag(el, QStringLiteral("wire"), true, &wire, file, raw, where);
        if (!bound(QStringLiteral("color"))) {
            ok &= colour(el, QStringLiteral("color"), QStringLiteral("#8ff7ff"), &color, file, raw, where);
            colorTop = color;
        }
        ok &= colour(el, QStringLiteral("colorTop"), colorTop, &colorTop, file, raw, where);
        line(QStringLiteral("rows: ") + QString::number(rows));
        line(QStringLiteral("amplitude: ") + value(QStringLiteral("amplitude"), qmlNumber(amplitude), bounds));
        line(QStringLiteral("speed: ") + value(QStringLiteral("speed"), qmlNumber(speed), bounds));
        line(QStringLiteral("frequency: ") + qmlNumber(frequency));
        line(QStringLiteral("wire: ") + (wire ? QStringLiteral("true") : QStringLiteral("false")));
        line(QStringLiteral("waveColor: ") + value(QStringLiteral("color"), qmlString(color), bounds));
        line(QStringLiteral("topColor: ") + qmlString(colorTop));
    } else if (type == QLatin1String("model3d")) {
        conflict(el, bounds, QStringLiteral("spinSpeed"), QStringLiteral("spinSpeed"), file, raw, where);
        conflict(el, bounds, QStringLiteral("tiltX"), QStringLiteral("tiltX"), file, raw, where);
        conflict(el, bounds, QStringLiteral("spinY"), QStringLiteral("spinY"), file, raw, where);
        conflict(el, bounds, QStringLiteral("tiltZ"), QStringLiteral("tiltZ"), file, raw, where);
        conflict(el, bounds, QStringLiteral("lightColor"), QStringLiteral("lightColor"), file, raw, where);
        conflict(el, bounds, QStringLiteral("rimColor"), QStringLiteral("rimColor"), file, raw, where);
        conflict(el, bounds, QStringLiteral("ambient"), QStringLiteral("ambient"), file, raw, where);
        conflict(el, bounds, QStringLiteral("modelScale"), QStringLiteral("modelScale"), file, raw, where);
        QString src;
        ok &= str(el, QStringLiteral("src"), QString(), &src, file, raw, where);
        if (src.isEmpty()) {
            error(file, typeLine, where + QStringLiteral(".src"),
                  QStringLiteral("model3d needs a \"src\" path to a .glb/.gltf asset inside the pack"));
            ok = false;
        } else {
            const QString lower = src.toLower();
            if (!lower.endsWith(QLatin1String(".glb")) && !lower.endsWith(QLatin1String(".gltf"))) {
                error(file, findKeyLine(raw, QStringLiteral("src")), where + QStringLiteral(".src"),
                      QStringLiteral("model3d asset \"%1\" must be a .glb or .gltf file").arg(src));
                ok = false;
            } else {
                QString absolute, canonical;
                if (!resolveInsidePack(packDir_, src, &absolute, &canonical) || !QFileInfo::exists(absolute)) {
                    error(file, findKeyLine(raw, QStringLiteral("src")), where + QStringLiteral(".src"),
                          QStringLiteral("3D asset \"%1\" was not found inside the pack").arg(src));
                    ok = false;
                } else {
                    line(QStringLiteral("source: ") + qmlString(QUrl::fromLocalFile(absolute).toString()));
                }
            }
        }
        double fov = 40.0, distance = 3.6, modelScale = 1.0;
        double tiltX = 14.0, spinY = 0.0, tiltZ = 0.0, spinSpeed = 24.0;
        double bobAmp = 0.06, bobSpeed = 1.2, ambient = 0.45;
        bool autoFit = true, interactive = false;
        QString lightColor = QStringLiteral("#ffffff"), rimColor = QStringLiteral("#66ccff");
        ok &= num(el, QStringLiteral("fov"), 40.0, &fov, file, raw, where);
        if (fov < 15 || fov > 90) { error(file, findKeyLine(raw, QStringLiteral("fov")), where + QStringLiteral(".fov"), QStringLiteral("must be between 15 and 90")); ok = false; }
        ok &= num(el, QStringLiteral("distance"), 3.6, &distance, file, raw, where);
        if (distance < 0.5 || distance > 30) { error(file, findKeyLine(raw, QStringLiteral("distance")), where + QStringLiteral(".distance"), QStringLiteral("must be between 0.5 and 30")); ok = false; }
        ok &= num(el, QStringLiteral("modelScale"), 1.0, &modelScale, file, raw, where);
        if (modelScale < 0.05 || modelScale > 20) { error(file, findKeyLine(raw, QStringLiteral("modelScale")), where + QStringLiteral(".modelScale"), QStringLiteral("must be between 0.05 and 20")); ok = false; }
        ok &= num(el, QStringLiteral("tiltX"), 14.0, &tiltX, file, raw, where);
        ok &= num(el, QStringLiteral("spinY"), 0.0, &spinY, file, raw, where);
        ok &= num(el, QStringLiteral("tiltZ"), 0.0, &tiltZ, file, raw, where);
        ok &= num(el, QStringLiteral("spinSpeed"), 24.0, &spinSpeed, file, raw, where);
        if (spinSpeed < -360 || spinSpeed > 360) { error(file, findKeyLine(raw, QStringLiteral("spinSpeed")), where + QStringLiteral(".spinSpeed"), QStringLiteral("must be between -360 and 360")); ok = false; }
        ok &= num(el, QStringLiteral("bobAmplitude"), 0.06, &bobAmp, file, raw, where);
        if (bobAmp < 0 || bobAmp > 1) { error(file, findKeyLine(raw, QStringLiteral("bobAmplitude")), where + QStringLiteral(".bobAmplitude"), QStringLiteral("must be between 0 and 1")); ok = false; }
        ok &= num(el, QStringLiteral("bobSpeed"), 1.2, &bobSpeed, file, raw, where);
        if (bobSpeed < 0 || bobSpeed > 8) { error(file, findKeyLine(raw, QStringLiteral("bobSpeed")), where + QStringLiteral(".bobSpeed"), QStringLiteral("must be between 0 and 8")); ok = false; }
        ok &= num(el, QStringLiteral("ambient"), 0.45, &ambient, file, raw, where);
        if (ambient < 0 || ambient > 2) { error(file, findKeyLine(raw, QStringLiteral("ambient")), where + QStringLiteral(".ambient"), QStringLiteral("must be between 0 and 2")); ok = false; }
        ok &= flag(el, QStringLiteral("autoFit"), true, &autoFit, file, raw, where);
        ok &= flag(el, QStringLiteral("interactive"), false, &interactive, file, raw, where);
        if (!bound(QStringLiteral("lightColor"))) ok &= colour(el, QStringLiteral("lightColor"), QStringLiteral("#ffffff"), &lightColor, file, raw, where);
        if (!bound(QStringLiteral("rimColor"))) ok &= colour(el, QStringLiteral("rimColor"), QStringLiteral("#66ccff"), &rimColor, file, raw, where);
        line(QStringLiteral("fov: ") + qmlNumber(fov));
        line(QStringLiteral("distance: ") + qmlNumber(distance));
        line(QStringLiteral("modelScale: ") + value(QStringLiteral("modelScale"), qmlNumber(modelScale), bounds));
        line(QStringLiteral("tiltX: ") + value(QStringLiteral("tiltX"), qmlNumber(tiltX), bounds));
        line(QStringLiteral("spinY: ") + value(QStringLiteral("spinY"), qmlNumber(spinY), bounds));
        line(QStringLiteral("tiltZ: ") + value(QStringLiteral("tiltZ"), qmlNumber(tiltZ), bounds));
        line(QStringLiteral("spinSpeed: ") + value(QStringLiteral("spinSpeed"), qmlNumber(spinSpeed), bounds));
        line(QStringLiteral("bobAmplitude: ") + qmlNumber(bobAmp));
        line(QStringLiteral("bobSpeed: ") + qmlNumber(bobSpeed));
        line(QStringLiteral("ambient: ") + value(QStringLiteral("ambient"), qmlNumber(ambient), bounds));
        line(QStringLiteral("autoFit: ") + (autoFit ? QStringLiteral("true") : QStringLiteral("false")));
        line(QStringLiteral("interactive: ") + (interactive ? QStringLiteral("true") : QStringLiteral("false")));
        line(QStringLiteral("lightColor: ") + value(QStringLiteral("lightColor"), qmlString(lightColor), bounds));
        line(QStringLiteral("rimColor: ") + value(QStringLiteral("rimColor"), qmlString(rimColor), bounds));
    } else if (type == QLatin1String("shader")) {
        conflict(el, bounds, QStringLiteral("color"), QStringLiteral("color"), file, raw, where);
        conflict(el, bounds, QStringLiteral("secondaryColor"), QStringLiteral("secondaryColor"), file, raw, where);
        conflict(el, bounds, QStringLiteral("intensity"), QStringLiteral("intensity"), file, raw, where);
        conflict(el, bounds, QStringLiteral("speed"), QStringLiteral("speed"), file, raw, where);
        QString preset = QStringLiteral("scanlines");
        ok &= str(el, QStringLiteral("preset"), QStringLiteral("scanlines"), &preset, file, raw, where);
        if (preset != QLatin1String("scanlines") && preset != QLatin1String("hologram")
            && preset != QLatin1String("plasma") && preset != QLatin1String("pulse")) {
            error(file, findKeyLine(raw, QStringLiteral("preset")), where + QStringLiteral(".preset"),
                  QStringLiteral("must be scanlines, hologram, plasma or pulse"));
            ok = false;
        }
        double intensity = 0.45, speed = 1.0;
        QString color = QStringLiteral("#ff2442"), secondaryColor = QStringLiteral("#00f0ff");
        ok &= num(el, QStringLiteral("intensity"), 0.45, &intensity, file, raw, where);
        if (intensity < 0 || intensity > 1) { error(file, findKeyLine(raw, QStringLiteral("intensity")), where + QStringLiteral(".intensity"), QStringLiteral("must be between 0 and 1")); ok = false; }
        ok &= num(el, QStringLiteral("speed"), 1.0, &speed, file, raw, where);
        if (speed < 0 || speed > 8) { error(file, findKeyLine(raw, QStringLiteral("speed")), where + QStringLiteral(".speed"), QStringLiteral("must be between 0 and 8")); ok = false; }
        if (!bound(QStringLiteral("color"))) ok &= colour(el, QStringLiteral("color"), QStringLiteral("#ff2442"), &color, file, raw, where);
        if (!bound(QStringLiteral("secondaryColor"))) ok &= colour(el, QStringLiteral("secondaryColor"), QStringLiteral("#00f0ff"), &secondaryColor, file, raw, where);
        line(QStringLiteral("preset: ") + qmlString(preset));
        line(QStringLiteral("tint: ") + value(QStringLiteral("color"), qmlString(color), bounds));
        line(QStringLiteral("secondaryColor: ") + value(QStringLiteral("secondaryColor"), qmlString(secondaryColor), bounds));
        line(QStringLiteral("intensity: ") + value(QStringLiteral("intensity"), qmlNumber(intensity), bounds));
        line(QStringLiteral("speed: ") + value(QStringLiteral("speed"), qmlNumber(speed), bounds));
    } else if (type == QLatin1String("list")) {
        conflict(el, bounds, QStringLiteral("items"), QStringLiteral("items"), file, raw, where);
        if (ctx.inTemplate) {
            error(file, typeLine, where, QStringLiteral("a list cannot be nested inside a list template"));
            ok = false;
        }
        const QString* items = bound(QStringLiteral("items"));
        if (!items) { error(file, typeLine, where + QStringLiteral(".bind.items"), QStringLiteral("list needs bind.items (queue.items or library.tracks)")); ok = false; }
        double rowHeight = 44, gap = 4;
        bool scroll = true;
        if (!el.contains(QStringLiteral("rowHeight"))) { error(file, typeLine, where, QStringLiteral("missing \"rowHeight\" (row height in pixels)")); ok = false; }
        else ok &= num(el, QStringLiteral("rowHeight"), 44, &rowHeight, file, raw, where);
        ok &= num(el, QStringLiteral("gap"), 4, &gap, file, raw, where);
        ok &= flag(el, QStringLiteral("scroll"), true, &scroll, file, raw, where);
        if (rowHeight <= 0) { error(file, findKeyLine(raw, QStringLiteral("rowHeight")), where + QStringLiteral(".rowHeight"), QStringLiteral("must be positive")); ok = false; }
        if (items) line(QStringLiteral("items: ") + *items);
        line(QStringLiteral("rowHeight: ") + qmlNumber(rowHeight));
        line(QStringLiteral("gap: ") + qmlNumber(gap));
        line(QStringLiteral("showScrollbar: ") + (scroll ? QStringLiteral("true") : QStringLiteral("false")));
        const QJsonValue tmpl = el.value(QStringLiteral("template"));
        if (!tmpl.isObject()) {
            error(file, typeLine, where + QStringLiteral(".template"), QStringLiteral("list needs a \"template\" element rendered for each row"));
            ok = false;
        } else {
            emitLine(sink, indent + 1, QStringLiteral("delegate: Component {"));
            emitLine(sink, indent + 2, QStringLiteral("Item {"));
            emitLine(sink, indent + 3, QStringLiteral("width: ListView.view ? ListView.view.width : 0"));
            emitLine(sink, indent + 3, QStringLiteral("height: ") + qmlNumber(rowHeight));
            emitLine(sink, indent + 3, QStringLiteral("property var item: modelData"));
            emitLine(sink, indent + 3, QStringLiteral("property bool active: index === player.queueIndex"));
            emitLine(sink, indent + 3, QStringLiteral("property bool playing: active && player.playbackState === \"playing\""));
            ElemCtx tctx = ctx;
            tctx.inTemplate = true;
            tctx.localScope = true;
            QString tplSink;
            ok &= parseElement(tmpl.toObject(), file, raw, tctx, where + QStringLiteral(".template"), indent + 4, tplSink);
            sink += tplSink;
            emitLine(sink, indent + 2, QStringLiteral("}"));
            emitLine(sink, indent + 1, QStringLiteral("}"));
        }
    }

    if (!eventLines.isEmpty()) {
        line(QStringLiteral("interactive: true"));
        for (const QString& entry : eventLines) line(entry);
    }
    for (const QString& animation : animationLines) line(animation);
    if (!childSink.isEmpty()) sink += childSink;
    emitLine(sink, indent, QStringLiteral("}"));
    return ok;
}

}  // namespace

namespace {

// --- documents -------------------------------------------------------------------

bool Builder::parseElement(const QJsonObject& rawEl, const QString& file, const QString& raw, const ElemCtx& ctx, const QString& where, int indent, QString& sink)
{
    const int typeLine = findKeyLine(raw, QStringLiteral("type"));
    QJsonObject el = rawEl;

    // Element-scoped conditional degradation: when the availability condition
    // fails, the loader swaps the whole element for the "else" overrides.
    if (el.contains(QStringLiteral("when"))) {
        const QString whereWhen = where + QStringLiteral(".when");
        const int whenLine = findKeyLine(raw, QStringLiteral("when"));
        const QJsonValue wv = el.value(QStringLiteral("when"));
        if (!wv.isObject()) { error(file, whenLine, whereWhen, QStringLiteral("must be an object")); return false; }
        const QJsonObject w = wv.toObject();
        if (!w.value(QStringLiteral("component")).isString()) { error(file, whenLine, whereWhen, QStringLiteral("needs a \"component\"")); return false; }
        const QString cname = w.value(QStringLiteral("component")).toString();
        const ComponentInfo* comp = findComponent(cname);
        if (!comp) { error(file, whenLine, whereWhen, QStringLiteral("unknown component \"%1\"").arg(cname)); return false; }
        if (!w.value(QStringLiteral("available")).isBool()) { error(file, whenLine, whereWhen, QStringLiteral("\"available\" must be true or false")); return false; }
        if (!w.value(QStringLiteral("else")).isObject()) { error(file, whenLine, whereWhen, QStringLiteral("\"when\" needs an \"else\" object describing the degraded element")); return false; }
        if (comp->available != w.value(QStringLiteral("available")).toBool()) {
            QJsonObject merged;
            for (auto it = el.begin(); it != el.end(); ++it) {
                if (it.key() != QLatin1String("when")) merged.insert(it.key(), it.value());
            }
            const QJsonObject alt = w.value(QStringLiteral("else")).toObject();
            for (auto it = alt.begin(); it != alt.end(); ++it) merged.insert(it.key(), it.value());
            merged.remove(QStringLiteral("when"));
            el = merged;
        } else {
            el.remove(QStringLiteral("when"));
        }
    }

    // id
    QString id;
    if (el.contains(QStringLiteral("element"))) {
        if (!el.value(QStringLiteral("element")).isString()) { error(file, findKeyLine(raw, QStringLiteral("element")), where, QStringLiteral("\"element\" id must be a string")); return false; }
        id = el.value(QStringLiteral("element")).toString();
    }
    if (id.isEmpty()) {
        if (!ctx.localScope) { error(file, typeLine, where, QStringLiteral("element needs an \"element\" id")); return false; }
    } else {
        if (!QRegularExpression(QStringLiteral("^[A-Za-z_][A-Za-z0-9_.-]*$")).match(id).hasMatch()) {
            error(file, findElementLine(raw, id), where, QStringLiteral("ids use letters, digits, dot, dash and underscore, starting with a letter or underscore"));
            return false;
        }
        if (!ctx.localScope) {
            if (ids_.contains(id)) { error(file, findElementLine(raw, id), where, QStringLiteral("duplicate element id \"%1\"").arg(id)); return false; }
            ids_.insert(id);
        }
    }

    // type
    if (!el.value(QStringLiteral("type")).isString()) { error(file, typeLine, where, QStringLiteral("element needs a \"type\"")); return false; }
    const QString type = el.value(QStringLiteral("type")).toString();
    if (!isKnownType(type)) {
        error(file, typeLine, where + QStringLiteral(".type"),
              QStringLiteral("unknown element type \"%1\" (group, rect, text, image, slider, ring, dial, spectrum, list, polygon, glow, particles, aurora, wave, model3d, shader, part)").arg(type));
        return false;
    }

    if (type == QLatin1String(theme_api::kTypePart)) {
        if (ctx.inTemplate) { error(file, typeLine, where, QStringLiteral("a part cannot be placed inside a list template")); return false; }
        if (QDir::isAbsolutePath(file) || !file.endsWith(QStringLiteral(".theme"))) { /* entry docs are pack-relative */ }
        QString source;
        bool ok = str(el, QStringLiteral("source"), QString(), &source, file, raw, where);
        if (source.isEmpty()) { error(file, typeLine, where + QStringLiteral(".source"), QStringLiteral("part needs a \"source\" path such as interface/deck.theme")); return false; }
        if (QDir::isAbsolutePath(source) || source.contains(QStringLiteral("..")) || !source.endsWith(QStringLiteral(".theme"))) {
            error(file, findKeyLine(raw, QStringLiteral("source")), where + QStringLiteral(".source"), QStringLiteral("must be a relative .theme path inside the pack"));
            return false;
        }
        double x = 0, y = 0, w = 0, h = 0;
        ok &= num(el, QStringLiteral("x"), 0, &x, file, raw, where);
        ok &= num(el, QStringLiteral("y"), 0, &y, file, raw, where);
        if (!el.contains(QStringLiteral("w"))) { error(file, typeLine, where, QStringLiteral("missing \"w\" (part width in pixels)")); return false; }
        if (!el.contains(QStringLiteral("h"))) { error(file, typeLine, where, QStringLiteral("missing \"h\" (part height in pixels)")); return false; }
        ok &= num(el, QStringLiteral("w"), 0, &w, file, raw, where);
        ok &= num(el, QStringLiteral("h"), 0, &h, file, raw, where);
        bool clip = false;
        ok &= flag(el, QStringLiteral("clip"), false, &clip, file, raw, where);
        QString body;
        const bool docOk = parseDocument(source, true, where, &body, indent + 1, static_cast<int>(docStack_.size()));
        if (docOk) ++report_.parts;
        emitLine(sink, indent, QStringLiteral("NyxGroup {"));
        if (!id.isEmpty()) emitLine(sink, indent + 1, QStringLiteral("id: ") + sanitizeId(id));
        emitLine(sink, indent + 1, QStringLiteral("x: ") + qmlNumber(x));
        emitLine(sink, indent + 1, QStringLiteral("y: ") + qmlNumber(y));
        emitLine(sink, indent + 1, QStringLiteral("width: ") + qmlNumber(w));
        emitLine(sink, indent + 1, QStringLiteral("height: ") + qmlNumber(h));
        emitLine(sink, indent + 1, QStringLiteral("fill: \"transparent\""));
        emitLine(sink, indent + 1, QStringLiteral("clipChildren: ") + (clip ? QStringLiteral("true") : QStringLiteral("false")));
        sink += body;
        emitLine(sink, indent, QStringLiteral("}"));
        return ok && docOk;
    }

    ++report_.elements;

    QString format = QStringLiteral("none");
    bool ok = str(el, QStringLiteral("format"), QStringLiteral("none"), &format, file, raw, where);
    if (el.contains(QStringLiteral("format"))) {
        if (type != QLatin1String("text")) {
            error(file, findKeyLine(raw, QStringLiteral("format")), where + QStringLiteral(".format"), QStringLiteral("\"format\" is only supported on text elements"));
            ok = false;
        } else if (format != QLatin1String("none") && format != QLatin1String("time")) {
            error(file, findKeyLine(raw, QStringLiteral("format")), where + QStringLiteral(".format"), QStringLiteral("must be \"none\" or \"time\""));
            ok = false;
        }
    }
    const bool timeFormat = type == QLatin1String("text") && format == QLatin1String("time");

    QList<BoundProp> bounds;
    ok &= resolveBindings(el, type, timeFormat, file, raw, ctx, where, &bounds);
    QStringList eventLines, animationLines;
    bool interactive = false;
    ok &= emitEvents(el, type, ctx, file, raw, where, &eventLines, &interactive);
    ok &= emitAnimations(el, type, file, raw, where, &animationLines);
    ok &= emitElement(el, type, id, file, raw, ctx, where, indent, sink, bounds, eventLines, animationLines);
    return ok;
}

bool Builder::parseWindow(const QJsonObject& w, const QString& file, const QString& raw)
{
    bool ok = true;
    const int windowLine = findKeyLine(raw, QStringLiteral("window"));
    const QJsonValue size = w.value(QStringLiteral("size"));
    const QJsonArray arr = size.toArray();
    if (!size.isArray() || arr.size() != 2 || !arr.at(0).isDouble() || !arr.at(1).isDouble()) {
        error(file, windowLine, QStringLiteral("window.size"), QStringLiteral("needs [width, height] in pixels"));
        ok = false;
    } else {
        windowW_ = qRound(arr.at(0).toDouble());
        windowH_ = qRound(arr.at(1).toDouble());
        if (windowW_ < 200 || windowH_ < 150 || windowW_ > 7680 || windowH_ > 4320) {
            error(file, windowLine, QStringLiteral("window.size"), QStringLiteral("must be between 200x150 and 7680x4320"));
            ok = false;
        }
    }
    if (w.contains(QStringLiteral("title"))) {
        if (!w.value(QStringLiteral("title")).isString()) { error(file, findKeyLine(raw, QStringLiteral("title")), QStringLiteral("window.title"), QStringLiteral("must be a string")); ok = false; }
        else windowTitle_ = w.value(QStringLiteral("title")).toString();
    } else {
        windowTitle_ = manifest_.name;
    }
    const bool hasFrameless = w.contains(QStringLiteral("frameless"));
    ok &= flag(w, QStringLiteral("frameless"), true, &windowFrameless_, file, raw, QStringLiteral("window"));
    if (!hasFrameless) windowFrameless_ = true;
    const bool hasTransparent = w.contains(QStringLiteral("transparent"));
    ok &= flag(w, QStringLiteral("transparent"), false, &windowTransparent_, file, raw, QStringLiteral("window"));
    if (!hasTransparent) windowTransparent_ = false;
    const bool hasBackground = w.contains(QStringLiteral("background"));
    ok &= colour(w, QStringLiteral("background"), QStringLiteral("#0d1116"), &windowBackground_, file, raw, QStringLiteral("window"));
    if (!hasBackground) windowBackground_ = QStringLiteral("#0d1116");

    // Optional OS window mask: an ordered list of region pieces, each added to
    // or subtracted from the silhouette. The host turns this into a QRegion so
    // the window itself can take any shape.
    if (w.contains(QStringLiteral("shape"))) {
        const int shapeLine = findKeyLine(raw, QStringLiteral("shape"));
        const QJsonValue shapeValue = w.value(QStringLiteral("shape"));
        if (!shapeValue.isArray()) {
            error(file, shapeLine, QStringLiteral("window.shape"), QStringLiteral("must be an array of region pieces"));
            ok = false;
        } else {
            const QJsonArray pieces = shapeValue.toArray();
            if (pieces.isEmpty()) {
                error(file, shapeLine, QStringLiteral("window.shape"), QStringLiteral("must contain at least one piece"));
                ok = false;
            }
            QStringList serialized;
            for (int i = 0; i < pieces.size(); ++i) {
                const QString where = QStringLiteral("window.shape[%1]").arg(i);
                if (!pieces.at(i).isObject()) {
                    error(file, shapeLine, where, QStringLiteral("must be a region piece object"));
                    ok = false;
                    continue;
                }
                const QJsonObject p = pieces.at(i).toObject();
                QString op = QStringLiteral("add");
                ok &= str(p, QStringLiteral("op"), QStringLiteral("add"), &op, file, raw, where);
                if (op != QLatin1String("add") && op != QLatin1String("subtract")) {
                    error(file, findKeyLine(raw, QStringLiteral("op")), where + QStringLiteral(".op"), QStringLiteral("must be add or subtract"));
                    ok = false;
                    op = QStringLiteral("add");
                }
                const QString opLit = op == QLatin1String("subtract") ? QStringLiteral("\"subtract\"") : QStringLiteral("\"add\"");
                QString type = QStringLiteral("rect");
                ok &= str(p, QStringLiteral("type"), QStringLiteral("rect"), &type, file, raw, where);
                if (type == QLatin1String("rect") || type == QLatin1String("ellipse")) {
                    double x = 0, y = 0, sw = 0, sh = 0, radius = 0;
                    ok &= num(p, QStringLiteral("x"), 0, &x, file, raw, where);
                    ok &= num(p, QStringLiteral("y"), 0, &y, file, raw, where);
                    ok &= num(p, QStringLiteral("w"), 0, &sw, file, raw, where);
                    ok &= num(p, QStringLiteral("h"), 0, &sh, file, raw, where);
                    if (sw <= 0 || sh <= 0) {
                        error(file, findKeyLine(raw, QStringLiteral("w")), where, QStringLiteral("needs positive \"w\" and \"h\""));
                        ok = false;
                        continue;
                    }
                    if (type == QLatin1String("rect")) {
                        ok &= num(p, QStringLiteral("radius"), 0, &radius, file, raw, where);
                        if (radius < 0) {
                            error(file, findKeyLine(raw, QStringLiteral("radius")), where + QStringLiteral(".radius"), QStringLiteral("must not be negative"));
                            ok = false;
                            radius = 0;
                        }
                        serialized << QStringLiteral("{\"op\": %1, \"type\": \"rect\", \"x\": %2, \"y\": %3, \"w\": %4, \"h\": %5, \"radius\": %6}")
                                          .arg(opLit, qmlNumber(x), qmlNumber(y), qmlNumber(sw), qmlNumber(sh), qmlNumber(radius));
                    } else {
                        serialized << QStringLiteral("{\"op\": %1, \"type\": \"ellipse\", \"x\": %2, \"y\": %3, \"w\": %4, \"h\": %5}")
                                          .arg(opLit, qmlNumber(x), qmlNumber(y), qmlNumber(sw), qmlNumber(sh));
                    }
                } else if (type == QLatin1String("polygon")) {
                    const QJsonValue ptsValue = p.value(QStringLiteral("points"));
                    QStringList pairs;
                    if (!ptsValue.isArray() || ptsValue.toArray().size() < 3) {
                        error(file, findKeyLine(raw, QStringLiteral("points")), where + QStringLiteral(".points"),
                              QStringLiteral("polygon needs \"points\": [[x, y], ...] with at least three points"));
                        ok = false;
                        continue;
                    }
                    bool ptsOk = true;
                    for (const QJsonValue& pt : ptsValue.toArray()) {
                        const QJsonArray pair = pt.toArray();
                        if (!pt.isArray() || pair.size() != 2 || !pair.at(0).isDouble() || !pair.at(1).isDouble()) {
                            error(file, findKeyLine(raw, QStringLiteral("points")), where + QStringLiteral(".points"),
                                  QStringLiteral("each point must be [x, y] in window pixels"));
                            ok = false;
                            ptsOk = false;
                            break;
                        }
                        pairs << QStringLiteral("[%1, %2]").arg(qmlNumber(pair.at(0).toDouble()), qmlNumber(pair.at(1).toDouble()));
                    }
                    if (!ptsOk) continue;
                    serialized << QStringLiteral("{\"op\": %1, \"type\": \"polygon\", \"points\": [%2]}").arg(opLit, pairs.join(QStringLiteral(", ")));
                } else {
                    error(file, findKeyLine(raw, QStringLiteral("type")), where + QStringLiteral(".type"), QStringLiteral("must be rect, ellipse or polygon"));
                    ok = false;
                    continue;
                }
                ++report_.shapePieces;
            }
            if (!serialized.isEmpty())
                windowShapeQml_ = QStringLiteral("[\n        %1\n    ]").arg(serialized.join(QStringLiteral(",\n        ")));
        }
    }
    return ok;
}

bool Builder::parseSlots(const QJsonValue& value, const QString& file, const QString& raw)
{
    if (!value.isObject()) { error(file, findKeyLine(raw, QStringLiteral("slots")), QStringLiteral("slots"), QStringLiteral("must be an object")); return false; }
    bool ok = true;
    const QJsonObject obj = value.toObject();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        const QString slot = it.key();
        const QString where = QStringLiteral("slots.") + slot;
        const int line = findKeyLine(raw, slot);
        bool known = false;
        for (const SlotInfo& s : slotTable()) known = known || s.name == slot;
        if (!known) {
            error(file, line, where, QStringLiteral("unknown slot \"%1\" (transport, volume, seek, queue, library, window)").arg(slot));
            ok = false;
            continue;
        }
        if (it.value().isString()) {
            if (it.value().toString() != QLatin1String("absent")) {
                error(file, line, where, QStringLiteral("a slot value must be \"absent\" or an array of element ids"));
                ok = false;
                continue;
            }
            if (filled_.value(slot).isEmpty()) absent_.insert(slot);
            else { error(file, line, where, QStringLiteral("slot \"%1\" is mapped to elements and cannot also be absent").arg(slot)); ok = false; }
        } else if (it.value().isArray()) {
            const QJsonArray arr = it.value().toArray();
            if (arr.isEmpty()) {
                error(file, line, where, QStringLiteral("an empty map fills nothing; use \"absent\" to leave the slot out on purpose"));
                ok = false;
                continue;
            }
            if (absent_.contains(slot)) {
                error(file, line, where, QStringLiteral("slot \"%1\" is marked absent but mapped to elements").arg(slot));
                ok = false;
                continue;
            }
            for (const QJsonValue& entry : arr) {
                if (!entry.isString() || entry.toString().isEmpty()) {
                    error(file, line, where, QStringLiteral("slot mappings are element ids"));
                    ok = false;
                    continue;
                }
                const QString refId = entry.toString();
                filled_[slot].append(refId);
                slotRefs_.append(SlotRef{slot, refId, file, findElementLine(raw, refId)});
            }
        } else {
            error(file, line, where, QStringLiteral("a slot value must be \"absent\" or an array of element ids"));
            ok = false;
        }
    }
    return ok;
}

bool Builder::readDoc(const QString& rel, QJsonObject* obj, QString* raw, QString* relOut, const QString& prefix)
{
    const QString clean = QDir::cleanPath(rel);
    if (QDir::isAbsolutePath(rel) || rel.contains(QStringLiteral(".."))) {
        error(rel, 0, prefix, QStringLiteral("document path must stay inside the pack"));
        return false;
    }
    const QString absolute = QDir(packDir_).absoluteFilePath(clean);
    if (!QFileInfo::exists(absolute)) { error(clean, 0, prefix, QStringLiteral("document not found")); return false; }
    QString text;
    if (!readTextFile(absolute, &text)) { error(clean, 0, prefix, QStringLiteral("cannot read the document")); return false; }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(text.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error(clean, lineAt(text, parseError.offset), QString(), QStringLiteral("not a JSON object: %1").arg(parseError.errorString()));
        return false;
    }
    *obj = document.object();
    *raw = text;
    *relOut = clean;
    return true;
}

bool Builder::parseDocument(const QString& rel, bool isPart, const QString& prefix, QString* body, int indent, int depth)
{
    if (depth > 8) { error(rel, 0, prefix, QStringLiteral("part nesting is too deep")); return false; }
    if (docStack_.contains(QDir::cleanPath(rel))) { error(rel, 0, prefix, QStringLiteral("part cycle: this document includes itself")); return false; }
    QJsonObject obj;
    QString raw, relNorm;
    if (!readDoc(rel, &obj, &raw, &relNorm, prefix)) return false;
    docStack_.append(relNorm);
    report_.documents.append(relNorm);
    bool ok = true;
    if (obj.contains(QStringLiteral("api"))) {
        if (!obj.value(QStringLiteral("api")).isString()) {
            error(relNorm, findKeyLine(raw, QStringLiteral("api")), QStringLiteral("api"), QStringLiteral("\"api\" must be a string like \"1.0\""));
            ok = false;
        } else {
            QString why;
            if (!apiRangeSatisfies(obj.value(QStringLiteral("api")).toString(), &why)) {
                error(relNorm, findKeyLine(raw, QStringLiteral("api")), QStringLiteral("api"), why);
                ok = false;
            }
        }
    }
    if (!isPart) {
        if (!obj.value(QStringLiteral("window")).isObject()) {
            error(relNorm, 0, QStringLiteral("window"), QStringLiteral("the entry document needs a \"window\" object with \"size\""));
            ok = false;
        } else {
            ok &= parseWindow(obj.value(QStringLiteral("window")).toObject(), relNorm, raw);
        }
    } else if (obj.contains(QStringLiteral("window"))) {
        error(relNorm, findKeyLine(raw, QStringLiteral("window")), QStringLiteral("window"), QStringLiteral("\"window\" is only allowed in the entry document"));
        ok = false;
    }
    if (obj.contains(QStringLiteral("slots"))) ok &= parseSlots(obj.value(QStringLiteral("slots")), relNorm, raw);
    const QJsonValue els = obj.value(QStringLiteral("elements"));
    if (!els.isArray()) {
        error(relNorm, findKeyLine(raw, QStringLiteral("elements")), QStringLiteral("elements"), QStringLiteral("\"elements\" must be an array of element objects"));
        ok = false;
    } else {
        const QJsonArray arr = els.toArray();
        for (int i = 0; i < arr.size(); ++i) {
            if (!arr.at(i).isObject()) {
                error(relNorm, findKeyLine(raw, QStringLiteral("elements")), QStringLiteral("elements[%1]").arg(i), QStringLiteral("must be an element object"));
                ok = false;
                continue;
            }
            const QJsonObject element = arr.at(i).toObject();
            const QString id = element.value(QStringLiteral("element")).toString();
            QString where = QStringLiteral("elements[%1]").arg(i);
            if (!id.isEmpty()) where += QStringLiteral(" \"%1\"").arg(id);
            ElemCtx ctx;
            ok &= parseElement(element, relNorm, raw, ctx, where, indent, *body);
        }
    }
    docStack_.removeLast();
    return ok;
}

BuildResult Builder::run()
{
    QElapsedTimer timer;
    timer.start();
    BuildResult result;

    QString body;
    parseDocument(manifest_.entry, false, QString(), &body, 2, 0);

    for (const SlotRef& ref : slotRefs_) {
        if (!ids_.contains(ref.id)) {
            error(ref.file, ref.line, QStringLiteral("slots.") + ref.slot,
                  QStringLiteral("slot \"%1\" references unknown element id \"%2\"").arg(ref.slot, ref.id));
        }
    }

    // Slot coverage: filled by the theme, intentionally absent, or substituted
    // by the built-in fallback dock (brief section 3.3).
    struct Missing { QString slot; int weight; };
    QList<Missing> missing;
    for (const SlotInfo& slot : slotTable()) {
        const bool isFilled = !filled_.value(slot.name).isEmpty();
        const bool isAbsent = absent_.contains(slot.name);
        if (isFilled && !isAbsent) {
            report_.filledSlots << slot.name;
        } else if (isAbsent) {
            report_.absentSlots << slot.name;
        } else {
            report_.substitutedSlots << slot.name;
            missing.append(Missing{slot.name, slot.dockWeight});
        }
    }

    QString dock;
    if (!missing.isEmpty()) {
        const int margin = 12, spacing = 8, dockHeight = 44, bottom = 10;
        int totalWeight = 0;
        for (const Missing& m : missing) totalWeight += m.weight;
        const int available = std::max(0, windowW_ - 2 * margin - spacing * (static_cast<int>(missing.size()) - 1));
        int x = margin;
        for (const Missing& m : missing) {
            const int w = std::max(80, qRound(static_cast<double>(available) * m.weight / totalWeight));
            emitLine(dock, 2, QStringLiteral("FallbackSlot {"));
            emitLine(dock, 3, QStringLiteral("x: %1").arg(x));
            emitLine(dock, 3, QStringLiteral("y: %1").arg(windowH_ - bottom - dockHeight));
            emitLine(dock, 3, QStringLiteral("width: %1").arg(w));
            emitLine(dock, 3, QStringLiteral("height: %1").arg(dockHeight));
            emitLine(dock, 3, QStringLiteral("slot: %1").arg(qmlString(m.slot)));
            emitLine(dock, 2, QStringLiteral("}"));
            x += w + spacing;
        }
    }

    QString qml;
    emitLine(qml, 0, QStringLiteral("import QtQuick"));
    emitLine(qml, 0, QStringLiteral("import Nyx.Host"));
    emitLine(qml, 0, QString());
    emitLine(qml, 0, QStringLiteral("Window {"));
    emitLine(qml, 1, QStringLiteral("id: themeWindow"));
    emitLine(qml, 1, QStringLiteral("visible: true"));
    emitLine(qml, 1, QStringLiteral("width: %1").arg(windowW_));
    emitLine(qml, 1, QStringLiteral("height: %1").arg(windowH_));
    emitLine(qml, 1, QStringLiteral("title: %1").arg(qmlString(windowTitle_)));
    emitLine(qml, 1, windowFrameless_ ? QStringLiteral("flags: Qt.Window | Qt.FramelessWindowHint") : QStringLiteral("flags: Qt.Window"));
    emitLine(qml, 1, QStringLiteral("color: %1").arg(qmlString(windowTransparent_ ? QStringLiteral("#00000000") : windowBackground_)));
    if (!windowShapeQml_.isEmpty())
        emitLine(qml, 1, QStringLiteral("property var __shape: %1").arg(windowShapeQml_));
    emitLine(qml, 1, QStringLiteral("function __time(ms) {"));
    emitLine(qml, 2, QStringLiteral("ms = Number(ms);"));
    emitLine(qml, 2, QStringLiteral("if (!(ms > 0)) ms = 0;"));
    emitLine(qml, 2, QStringLiteral("var total = Math.floor(ms / 1000);"));
    emitLine(qml, 2, QStringLiteral("var s = total % 60;"));
    emitLine(qml, 2, QStringLiteral("var m = Math.floor(total / 60) % 60;"));
    emitLine(qml, 2, QStringLiteral("var h = Math.floor(total / 3600);"));
    emitLine(qml, 2, QStringLiteral("var pad2 = function(n) { return (n < 10 ? \"0\" : \"\") + n; };"));
    emitLine(qml, 2, QStringLiteral("return h > 0 ? h + \":\" + pad2(m) + \":\" + pad2(s) : m + \":\" + pad2(s);"));
    emitLine(qml, 1, QStringLiteral("}"));
    emitLine(qml, 1, QStringLiteral("Item {"));
    emitLine(qml, 2, QStringLiteral("id: __stage"));
    emitLine(qml, 2, QStringLiteral("anchors.fill: parent"));
    qml += body;
    qml += dock;
    emitLine(qml, 1, QStringLiteral("}"));
    emitLine(qml, 0, QStringLiteral("}"));

    report_.buildMs = timer.elapsed();
    result.report = report_;
    result.errors = errors_;
    result.ok = errors_.isEmpty();
    if (result.ok) result.qml = qml.toUtf8();
    return result;
}

}  // namespace

BuildResult buildTheme(const QString& packDir, const Manifest& manifest)
{
    Builder builder(packDir, manifest);
    return builder.run();
}

}  // namespace nyx::theme
