#pragma once

#include <QString>

namespace HyprShelld::Accounts {

// Durable, non-secret identity for an external companion application. This
// record never contains a session token, password, keyring item, or cache
// path. credentialOwner describes who owns the companion session; HSD may
// still own a separate, explicitly granted local-service password.
struct CompanionServiceDetails {
    QString companionId;
    QString version;
    QString sessionOwnerUid;
    QString sessionSlot;
    QString credentialOwner;
    QString resourceId;
    QString displayName;
    bool operator==(const CompanionServiceDetails &) const = default;
};

} // namespace HyprShelld::Accounts
