#pragma once

#include <QMetaType>
#include <QString>
#include <QStringList>

#include <optional>

namespace HyprShelld::Accounts {

// Durable, non-secret facts for an explicitly experimental service adapter.
// The credential/session itself remains in Secret Service and must never be
// copied into the account registry or its public projection.
struct ExperimentalServiceDetails {
    QString adapterVersion;
    QString resourceId;
    QString displayName;
    QString credentialOwner;
    QString accountBinding;
    QString retentionMode;
    QStringList authorizedOperations;
    // Private durable reference component. Together with the owning
    // connection's accountId this identifies the distinct reconnect-password
    // vault item. It is intentionally omitted from every public projection.
    std::optional<QString> retainedPasswordGeneration;
    bool operator==(const ExperimentalServiceDetails &) const = default;
};

inline bool validExperimentalHexIdentifier(const QString &value)
{
    if (value.size() != 64) return false;
    for (const auto character : value) {
        const auto code = character.unicode();
        if (!((code >= '0' && code <= '9') || (code >= 'a' && code <= 'f'))) return false;
    }
    return true;
}

// Public resource identifiers are opaque random 32-byte identifiers. They are
// never Apple identifiers, identity hashes, paths, or provider file IDs.
inline bool validExperimentalResourceId(const QString &value)
{
    return validExperimentalHexIdentifier(value);
}

// Private account bindings are deterministic identity hashes held only in the
// Secret Service envelope. Keeping a distinct validator prevents a public
// resource ID from silently becoming an identity hash again.
inline bool validExperimentalAccountBinding(const QString &value)
{
    return validExperimentalHexIdentifier(value);
}

inline bool validExperimentalRetentionMode(const QString &value)
{
    return value == QStringLiteral("session-only")
        || value == QStringLiteral("primary-password-retained");
}

} // namespace HyprShelld::Accounts

Q_DECLARE_METATYPE(HyprShelld::Accounts::ExperimentalServiceDetails)
