#pragma once

#include <QMetaType>
#include <QString>
#include <QStringList>
#include <optional>

namespace HyprShelld::Accounts {

// Non-secret metadata returned by a bounded provider service probe. The
// provider adapter fixes the network origin; resourceId is an opaque provider
// identifier and must never be treated as a URL or credential.
struct RegisteredServiceDetails {
    QString resourceId;
    QString displayName;
    QStringList authorizedOperations;
    std::optional<quint64> quotaAvailable;
    std::optional<quint64> quotaUsed;
    bool operator==(const RegisteredServiceDetails &) const = default;
};

} // namespace HyprShelld::Accounts

Q_DECLARE_METATYPE(HyprShelld::Accounts::RegisteredServiceDetails)
