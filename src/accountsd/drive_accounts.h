#pragma once

#include "account_store.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusUnixFileDescriptor>
#include <QJsonObject>

namespace HyprShelld {
class AccountsService;
}

namespace HyprShelld::Accounts {

// The version 6 public service model is intentionally unchanged. This
// registry grants a separate, revocable permission to one Files consumer.
class DriveGrants final {
public:
    explicit DriveGrants(const QString &path);
    QByteArray status(const AccountSnapshot &snapshot) const;
    QByteArray list(const AccountSnapshot &snapshot) const;
    bool setVisible(const AccountSnapshot &snapshot, const QString &accountId,
                    const QString &revision, bool enabled);
    void renew(const AccountSnapshot &before, const AccountSnapshot &after, const QString &accountId);
    bool permits(const AccountSnapshot &snapshot, const QString &id,
                 const QString &generation, const QString &operation) const;

private:
    bool save(const QJsonObject &next);
    AccountStore store_;
    QJsonObject grants_;
    bool ready_ = false;
    QJsonObject state(const AccountSnapshot &snapshot, const ServiceConnection &connection) const;
};

class DriveAccountsService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Accounts.Files1")

public:
    DriveAccountsService(QDBusConnection bus, const QString &path, AccountsService &accounts);

public slots:
    QByteArray Status();
    bool SetVisible(const QString &accountId, const QString &revision, bool enabled);
    QByteArray List();
    bool Acquire(const QString &id, const QString &generation, const QString &operation,
                 const QDBusUnixFileDescriptor &channel);

signals:
    void Changed();

private:
    QDBusConnection bus_;
    AccountsService &accounts_;
    DriveGrants grants_;
    QByteArray last_;
    bool admitted(const QString &sender, bool worker) const;
    void notify();
};

} // namespace HyprShelld::Accounts
