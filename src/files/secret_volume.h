#pragma once

#include <QByteArray>
#include <QString>

namespace HyprShelld::SecretVolume {
// These operations only access the header of a private regular file.
// Activation, mounting and filesystem initialization belong to SecretDisk.
struct Result {
    QString error;
    QByteArray key;
    bool hardware = false;
    bool ok() const { return error.isEmpty(); }
};

QString recoveryKey();
bool validPassword(const QString &text);
Result create(const QString &path, int sizeMiB, const QByteArray &password, const QByteArray &recovery, bool hardware);
Result inspect(const QString &path);
Result unlock(const QString &path, const QByteArray &password, bool recovery);
Result changePassword(const QString &path, const QByteArray &current, const QByteArray &replacement, bool recovery);
} // namespace HyprShelld::SecretVolume
