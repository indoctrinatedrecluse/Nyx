#include "nyxarchive.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStringList>
#include <QtEndian>

#include <cstdint>
#include <vector>

namespace nyx::archive {

namespace {

constexpr std::uint32_t kSigLocal = 0x04034b50u;
constexpr std::uint32_t kSigCentral = 0x02014b50u;
constexpr std::uint32_t kSigEocd = 0x06054b50u;

struct EntryInfo {
    QString name;
    std::uint16_t flags = 0;
    std::uint16_t method = 0;
    std::uint32_t compSize = 0;
    std::uint32_t uncompSize = 0;
    std::uint32_t extAttrs = 0;
    std::uint32_t localOffset = 0;
    bool isDir = false;
};

std::uint16_t readU16(const char* p)
{
    return qFromLittleEndian<std::uint16_t>(reinterpret_cast<const uchar*>(p));
}

std::uint32_t readU32(const char* p)
{
    return qFromLittleEndian<std::uint32_t>(reinterpret_cast<const uchar*>(p));
}

bool isSafeRelativePath(const QString& raw)
{
    if (raw.isEmpty()) return false;
    if (raw.contains(QChar(0))) return false;
    QString norm = raw;
    norm.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (norm.startsWith(QLatin1Char('/'))) return false;
    if (norm.size() >= 2 && norm.at(1) == QLatin1Char(':') && norm.at(0).isLetter()) return false;
    const QStringList parts = norm.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    for (const QString& part : parts) {
        if (part == QLatin1String("..")) return false;
    }
    return true;
}

bool parseCentralDirectory(const QByteArray& data, std::vector<EntryInfo>* entries, bool* needsDeflate,
                           QString* error)
{
    if (data.size() < 22) {
        *error = QStringLiteral("archive is too small to be a valid .nyx ZIP");
        return false;
    }

    // Search backwards up to 65535 + 22 bytes for EOCD signature
    const qint64 minPos = qMax<qint64>(0, data.size() - 65557);
    qint64 eocdPos = -1;
    for (qint64 pos = data.size() - 22; pos >= minPos; --pos) {
        if (readU32(data.constData() + pos) == kSigEocd) {
            eocdPos = pos;
            break;
        }
    }
    if (eocdPos < 0) {
        *error = QStringLiteral("not a valid ZIP archive (missing end-of-central-directory record)");
        return false;
    }

    const char* eocd = data.constData() + eocdPos;
    const std::uint16_t diskNo = readU16(eocd + 4);
    const std::uint16_t cdDisk = readU16(eocd + 6);
    const std::uint16_t totalEntries = readU16(eocd + 10);
    const std::uint32_t cdSize = readU32(eocd + 12);
    const std::uint32_t cdOffset = readU32(eocd + 16);

    if (diskNo != 0 || cdDisk != 0) {
        *error = QStringLiteral("multi-disk ZIP archives are not supported");
        return false;
    }
    if (totalEntries > kMaxEntries) {
        *error = QStringLiteral("archive has too many entries (%1 > %2)").arg(totalEntries).arg(kMaxEntries);
        return false;
    }
    if (static_cast<qint64>(cdOffset) + static_cast<qint64>(cdSize) > data.size()) {
        *error = QStringLiteral("corrupt ZIP central directory bounds");
        return false;
    }

    qint64 totalUncomp = 0;
    qint64 pos = cdOffset;
    entries->clear();
    entries->reserve(totalEntries);
    *needsDeflate = false;

    for (std::uint16_t i = 0; i < totalEntries; ++i) {
        if (pos + 46 > data.size()) {
            *error = QStringLiteral("truncated ZIP central directory entry");
            return false;
        }
        const char* cd = data.constData() + pos;
        if (readU32(cd) != kSigCentral) {
            *error = QStringLiteral("invalid ZIP central directory signature");
            return false;
        }
        EntryInfo info;
        info.flags = readU16(cd + 8);
        info.method = readU16(cd + 10);
        info.compSize = readU32(cd + 20);
        info.uncompSize = readU32(cd + 24);
        const std::uint16_t nameLen = readU16(cd + 28);
        const std::uint16_t extraLen = readU16(cd + 30);
        const std::uint16_t commentLen = readU16(cd + 32);
        info.extAttrs = readU32(cd + 38);
        info.localOffset = readU32(cd + 42);

        if (pos + 46 + nameLen + extraLen + commentLen > data.size()) {
            *error = QStringLiteral("truncated ZIP entry metadata");
            return false;
        }
        info.name = QString::fromUtf8(cd + 46, nameLen);
        info.isDir = info.name.endsWith(QLatin1Char('/')) || info.name.endsWith(QLatin1Char('\\'));

        if ((info.flags & 0x1u) != 0) {
            *error = QStringLiteral("encrypted archive entry \"%1\" is not allowed").arg(info.name);
            return false;
        }
        const std::uint32_t unixMode = (info.extAttrs >> 16) & 0xF000u;
        if (unixMode == 0xA000u) {
            *error = QStringLiteral("symlink entry \"%1\" is not allowed").arg(info.name);
            return false;
        }
        if (!isSafeRelativePath(info.name)) {
            *error = QStringLiteral("unsafe path in archive: \"%1\"").arg(info.name);
            return false;
        }
        if (info.method != 0 && info.method != 8) {
            *error = QStringLiteral("unsupported compression method %1 for \"%2\"").arg(info.method).arg(info.name);
            return false;
        }
        if (info.method == 8) *needsDeflate = true;

        if (info.uncompSize > kMaxEntryBytes) {
            *error = QStringLiteral("entry \"%1\" exceeds the 16 MB size limit").arg(info.name);
            return false;
        }
        totalUncomp += info.uncompSize;
        if (totalUncomp > kMaxTotalBytes) {
            *error = QStringLiteral("archive uncompressed size exceeds the 64 MB limit");
            return false;
        }
        if (info.uncompSize > kBombCheckThreshold) {
            if (info.compSize == 0 || (static_cast<double>(info.uncompSize) / info.compSize) > kMaxCompressionRatio) {
                *error = QStringLiteral("entry \"%1\" rejected by compression ratio limit").arg(info.name);
                return false;
            }
        }

        entries->push_back(info);
        pos += 46 + nameLen + extraLen + commentLen;
    }

    return true;
}

bool extractStoredEntries(const QByteArray& data, const std::vector<EntryInfo>& entries,
                          const QString& destDir, QString* error)
{
    QDir root(destDir);
    for (const EntryInfo& e : entries) {
        QString rel = e.name;
        rel.replace(QLatin1Char('\\'), QLatin1Char('/'));
        if (e.isDir) {
            if (!root.mkpath(rel)) {
                *error = QStringLiteral("failed to create directory \"%1\"").arg(rel);
                return false;
            }
            continue;
        }
        if (static_cast<qint64>(e.localOffset) + 30 > data.size()) {
            *error = QStringLiteral("corrupt local header for \"%1\"").arg(rel);
            return false;
        }
        const char* lh = data.constData() + e.localOffset;
        if (readU32(lh) != kSigLocal) {
            *error = QStringLiteral("invalid local header signature for \"%1\"").arg(rel);
            return false;
        }
        const std::uint16_t nameLen = readU16(lh + 26);
        const std::uint16_t extraLen = readU16(lh + 28);
        const qint64 payloadOffset = static_cast<qint64>(e.localOffset) + 30 + nameLen + extraLen;
        if (payloadOffset + e.compSize > data.size()) {
            *error = QStringLiteral("truncated entry payload for \"%1\"").arg(rel);
            return false;
        }
        const QString fullPath = root.absoluteFilePath(rel);
        QDir().mkpath(QFileInfo(fullPath).absolutePath());
        QFile out(fullPath);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            *error = QStringLiteral("failed to write \"%1\"").arg(rel);
            return false;
        }
        if (e.compSize > 0) {
            out.write(data.constData() + payloadOffset, e.compSize);
        }
        out.close();
    }
    return true;
}

}  // namespace

bool validate(const QString& archivePath, QString* error)
{
    QFileInfo fi(archivePath);
    if (!fi.exists() || !fi.isFile()) {
        *error = QStringLiteral("archive does not exist: %1").arg(archivePath);
        return false;
    }
    if (fi.size() > kMaxArchiveBytes) {
        *error = QStringLiteral("archive exceeds the 32 MB limit");
        return false;
    }
    QFile f(archivePath);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open archive: %1").arg(archivePath);
        return false;
    }
    const QByteArray data = f.readAll();
    std::vector<EntryInfo> entries;
    bool needsDeflate = false;
    return parseCentralDirectory(data, &entries, &needsDeflate, error);
}

bool extractToCache(const QString& archivePath, const QString& cacheRoot,
                    QString* extractedDir, QString* error)
{
    QFileInfo fi(archivePath);
    if (!fi.exists() || !fi.isFile()) {
        *error = QStringLiteral("archive does not exist: %1").arg(archivePath);
        return false;
    }
    if (fi.size() > kMaxArchiveBytes) {
        *error = QStringLiteral("archive exceeds the 32 MB limit");
        return false;
    }
    QFile f(archivePath);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open archive: %1").arg(archivePath);
        return false;
    }
    const QByteArray data = f.readAll();
    std::vector<EntryInfo> entries;
    bool needsDeflate = false;
    if (!parseCentralDirectory(data, &entries, &needsDeflate, error)) return false;

    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex().left(16));
    const QString dest = QDir(cacheRoot).absoluteFilePath(QStringLiteral("archives/%1").arg(hash));
    QDir destDir(dest);
    if (destDir.exists() && QFileInfo::exists(destDir.absoluteFilePath(QStringLiteral("manifest.json")))) {
        *extractedDir = dest;
        return true;
    }
    if (destDir.exists()) destDir.removeRecursively();
    if (!QDir().mkpath(dest)) {
        *error = QStringLiteral("cannot create extraction directory %1").arg(dest);
        return false;
    }

    if (!needsDeflate) {
        if (!extractStoredEntries(data, entries, dest, error)) {
            destDir.removeRecursively();
            return false;
        }
    } else {
#ifdef Q_OS_WIN
        // Every entry has already passed the strict C++ central-directory gate above.
        QString srcWin = QDir::toNativeSeparators(fi.absoluteFilePath()).replace(QLatin1Char('\''), QStringLiteral("''"));
        QString dstWin = QDir::toNativeSeparators(dest).replace(QLatin1Char('\''), QStringLiteral("''"));
        const QString script = QStringLiteral(
            "Add-Type -AssemblyName System.IO.Compression.FileSystem; "
            "[System.IO.Compression.ZipFile]::ExtractToDirectory('%1', '%2')")
            .arg(srcWin, dstWin);
        QProcess proc;
        proc.start(QStringLiteral("powershell"),
                   {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-Command"), script});
        if (!proc.waitForFinished(15000) || proc.exitCode() != 0) {
            *error = QStringLiteral("failed to extract deflated .nyx archive: %1")
                         .arg(QString::fromLocal8Bit(proc.readAllStandardError()).trimmed());
            destDir.removeRecursively();
            return false;
        }
#else
        *error = QStringLiteral("deflated .nyx archives require platform extractor");
        destDir.removeRecursively();
        return false;
#endif
    }

    *extractedDir = dest;
    return true;
}

}  // namespace nyx::archive
