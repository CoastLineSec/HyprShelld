#pragma once

#include <QByteArray>

namespace HyprShelld::SecretTpm {

// These calls can block and belong on a worker thread. The factor binds a
// separate password to the machine. It is not a standalone unlock key.
bool available();
QByteArray seal(const QByteArray &factor);
QByteArray unseal(const QByteArray &blob);

} // namespace HyprShelld::SecretTpm
