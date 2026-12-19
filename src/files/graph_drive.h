#pragma once

#include "drive_authorization.h"

#include <functional>

class QNetworkAccessManager;

namespace HyprShelld::Drives {

// Run on a worker thread. The authorization callback must remain valid for
// the whole operation, including delivery of a locally staged download.
QVariantMap graph(const Access &access, const QVariantMap &request, const std::function<bool()> &current);
QVariantMap graph(QNetworkAccessManager &network, const Access &access, const QVariantMap &request,
                const std::function<bool()> &current);

} // namespace HyprShelld::Drives
