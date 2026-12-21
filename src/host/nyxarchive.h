#pragma once

#include <QString>

// Safe validator and extractor for single-file .nyx theme archives (ZIP).
// Enforces hard security limits before writing anything to disk:
//   - max archive size: 32 MB
//   - max entries: 256
//   - max single entry uncompressed size: 16 MB
//   - max total uncompressed size: 64 MB
//   - zip-bomb ratio guard: 20x (for entries > 64 KB)
//   - rejects path traversal (.., absolute paths, drive letters), symlinks,
//     and encrypted entries.
namespace nyx::archive {

inline constexpr qint64 kMaxArchiveBytes = 32 * 1024 * 1024;
inline constexpr int kMaxEntries = 256;
inline constexpr qint64 kMaxEntryBytes = 16 * 1024 * 1024;
inline constexpr qint64 kMaxTotalBytes = 64 * 1024 * 1024;
inline constexpr qint64 kBombCheckThreshold = 64 * 1024;
inline constexpr double kMaxCompressionRatio = 20.0;

// Inspects the ZIP central directory of archivePath and checks all safety
// limits without extracting anything.
bool validate(const QString& archivePath, QString* error);

// Validates archivePath and extracts it into a fresh deterministic folder
// under cacheRoot. Sets extractedDir to the extracted directory on success.
bool extractToCache(const QString& archivePath, const QString& cacheRoot,
                    QString* extractedDir, QString* error);

}  // namespace nyx::archive
