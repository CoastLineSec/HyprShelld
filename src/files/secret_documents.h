#pragma once

#include <QUrl>
#include <QVariantList>
#include <functional>

namespace HyprShelld::SecretDocuments {

struct Result {
    QVariantList items;
    QString error;
};

// Blocking operations. The caller verifies the active mapping and confirms
// plaintext exports. A destination URL always names a new file.
Result list(const QString &mount);
QString importFile(const QString &mount, const QUrl &source,
                   const std::function<QString(qint64)> &ensureSpace = {});
QString exportFile(const QString &mount, const QString &name, const QUrl &destination);
QString remove(const QString &mount, const QString &name, const QString &version);
bool canOpen(const QString &mount, const QString &name);
QString backup(const QString &image, const QUrl &destination);
QString stageBackup(const QUrl &source, const QString &newImage);

} // namespace HyprShelld::SecretDocuments
