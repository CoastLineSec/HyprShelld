#pragma once

#include "account_store.h"
#include "credential_vault.h"

#include <QDeadlineTimer>
#include <QVariantMap>
#include <atomic>
#include <functional>

namespace HyprShelld::Accounts {

struct ContactCancellation {
    std::atomic_bool stopped = false;
    std::shared_ptr<GCancellable> vault = makeVaultCancellation();
    void cancel() {
        stopped = true;
        cancelVaultOperation(vault);
    }
};

// One worker owns discovery and grant mutations. Status and dependency checks
// only read atomic snapshots and never interact with the keyring.
class ContactAccounts final {
public:
    using Provider = std::function<QVariantMap(const QVariantMap &, const QString &,
                                                const QByteArray &, const std::atomic_bool &)>;
    ContactAccounts(QString registry, std::shared_ptr<CredentialVault> vault, Provider provider);
    bool dependsOn(const QString &account) const;
    QVariantMap status() const;
    QVariantMap request(const QString &owner, bool settings, const QVariantMap &input,
                        const ContactCancellation &cancel);
    void forgetDiscovery();

private:
    struct Discovery {
        QString owner;
        QString token;
        QDeadlineTimer expires;
        QVariantMap account;
        Credential credential;
        QString previous;
    };
    AccountStore store_;
    std::shared_ptr<CredentialVault> vault_;
    Provider provider_;
    Discovery discovery_;
};

} // namespace HyprShelld::Accounts
