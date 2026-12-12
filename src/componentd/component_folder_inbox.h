#pragma once

#include <QFile>
#include <QStringList>

#include <memory>

namespace HyprShelld {

[[nodiscard]] QString componentFolderInboxPath();

[[nodiscard]] QStringList listComponentFolders(const QString &inboxPath, QString &error);

// Returns a read-only descriptor to the exact ZIP submitted for inspection.
// The optional shared budget includes bytes read from rejected candidates.
[[nodiscard]] std::unique_ptr<QFile> snapshotComponentFolder(
    const QString &inboxPath,
    const QString &folderName,
    QString &archiveDigest,
    QString &error,
    qint64 *remainingReadBytes = nullptr
);

} // namespace HyprShelld
