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
        bool configured(const QString &provider) const {
            if (!transfer || !authorize)
                return false;
            if (provider == "microsoft")
                return validMicrosoftClientId(clientId);
            if (provider == "google")
                return validGoogleClientId(clientId);
            return provider == "fastmail-jmap" && validFastmailClientId(clientId);
        }
    };
    ContactAccounts(QString registry, std::shared_ptr<CredentialVault> vault, Provider provider,
                    BrowserRoute fastmail = {}, BrowserRoute google = {}, BrowserRoute microsoft = {});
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
    BrowserRoute microsoft_;
    Access access_;
    Discovery discovery_;
};

} // namespace HyprShelld::Accounts
