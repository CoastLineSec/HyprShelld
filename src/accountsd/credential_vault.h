#pragma once

#include "account_store.h"

#include <QByteArray>
#include <QStringList>
#include <memory>

typedef struct _GCancellable GCancellable;

namespace HyprShelld::Accounts {

struct Credential {
    QString loginName;
    QByteArray password;
    QString providerId = QStringLiteral("nextcloud");
    QByteArray refreshToken;
    QByteArray dpopKey;
    QString nonce;
    QString oidcNonce;
    QString issuer;
    // Exact, transport-qualified service authorities for a password grant.
    // Empty for every legacy/identity credential and for single-root DAV.
    QStringList authorities;
    bool operator==(const Credential &) const = default;
};

enum class VaultStatus { Ready, Locked, Unavailable, Cancelled, NotFound, Failed, Invalid };
struct VaultResult {
    VaultStatus status = VaultStatus::Failed;
    Credential credential;
};

// The envelope is secret material: only the vault and private tests use it.
QByteArray serializeCredential(const Credential &credential);
VaultResult parseCredential(const QByteArray &bytes);

// Blocking methods belong on a bounded worker, never on the UI/service thread.
// The caller owns the cancellation deadline and must retain its worker slot
// until the call actually returns. false never authorizes an unlock prompt.
class CredentialVault {
public:
    virtual ~CredentialVault() = default;
    virtual VaultStatus ensureReady(bool allowPrompt, GCancellable *cancel) = 0;
    virtual VaultResult read(const CredentialReference &, bool allowPrompt, GCancellable *cancel) = 0;
    virtual VaultStatus write(const CredentialReference &, const Credential &, bool allowPrompt,
                              GCancellable *cancel) = 0;
    virtual VaultStatus remove(const CredentialReference &, bool allowPrompt, GCancellable *cancel) = 0;
    virtual VaultStatus removeAccount(const QString &accountId, bool allowPrompt, GCancellable *cancel) = 0;
};

class SecretServiceVault final : public CredentialVault {
public:
    VaultStatus ensureReady(bool allowPrompt, GCancellable *cancel) override;
    VaultResult read(const CredentialReference &, bool allowPrompt, GCancellable *cancel) override;
    VaultStatus write(const CredentialReference &, const Credential &, bool allowPrompt,
                      GCancellable *cancel) override;
    VaultStatus remove(const CredentialReference &, bool allowPrompt, GCancellable *cancel) override;
    VaultStatus removeAccount(const QString &accountId, bool allowPrompt, GCancellable *cancel) override;
};

std::shared_ptr<GCancellable> makeVaultCancellation();
void cancelVaultOperation(const std::shared_ptr<GCancellable> &cancel);

} // namespace HyprShelld::Accounts
