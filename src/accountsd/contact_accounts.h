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
    struct BrowserRoute {
        QString clientId;
        Provider transfer;
        std::function<RegisteredServiceAuthorization(const QString &requestId, const ResolvedAccount &,
            const Credential &, const ContactCancellation &)> authorize;
        bool configured(bool google = false) const {
            return (google ? validGoogleClientId(clientId) : validFastmailClientId(clientId))
                && transfer && authorize;
        }
    };
    ContactAccounts(QString registry, std::shared_ptr<CredentialVault> vault, Provider provider,
                    BrowserRoute fastmail = {}, BrowserRoute google = {});
    bool dependsOn(const QString &account) const;
    QVariantMap status() const;
    QVariantMap request(const QString &owner, bool settings, const QVariantMap &input,
                        const ContactCancellation &cancel);
    void forgetDiscovery();

private:
    struct Access {
        QString secretId;
        QByteArray token;
        qint64 expiresMs = 0;
    };

    struct Discovery {
        QString owner;
        QString token;
        QDeadlineTimer expires;
        QVariantMap account;
        Credential credential;
        QString previous;
        Access access;
    };
    AccountStore store_;
    std::shared_ptr<CredentialVault> vault_;
    Provider provider_;
    BrowserRoute fastmail_;
    BrowserRoute google_;
    Access access_;
    Discovery discovery_;
};

} // namespace HyprShelld::Accounts
