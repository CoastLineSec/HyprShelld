#pragma once
#include "profile.h"
#include <sys/types.h>

namespace HyprShelld::Login {
struct PublicSnapshot {
    Profile profile;
    QList<QByteArray> assets;
};
// Only the fixed published symlink is followed; its basename and every opened
// directory/file remain anchored to the trusted publication root.
std::optional<PublicSnapshot> readPublicSnapshot(const QString &stateDirectory, uid_t owner = 0);
}
