#pragma once

#include <QByteArray>
#include <QUrl>
#include <QVariantList>
#include <optional>

namespace HyprShelld::Drives {

// Synchronous calls for native background tasks. No credentials are returned
// by authorized(). Only the Filesd service may acquire a credential.
struct Access {
    QUrl root;
    QString login;
    QString resourceId;
    QByteArray secret;
    ~Access() { secret.fill('\0'); }
};

QVariantList authorized(QString *error = nullptr);
std::optional<Access> acquire(const QVariantMap &drive, const QString &operation, QString *error = nullptr);
bool current(const QVariantMap &drive);

} // namespace HyprShelld::Drives
