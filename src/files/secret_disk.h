#pragma once

#include <QByteArray>
#include <QString>

namespace HyprShelld::SecretDisk {

struct Result {
    QString state;
    QString mount;
    QString error;
};

// Blocking operations. Only an unpublished setup image may be initialized.
// Pending means the backing device could not be confirmed closed.
bool available();
Result inspect(const QString &image);
Result open(const QString &image, const QByteArray &passphrase, bool initialize);
Result close(const QString &image);
QString ensureSpace(const QString &image, const QString &mount, qint64 bytes);

} // namespace HyprShelld::SecretDisk
