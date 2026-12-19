#pragma once
#include <QVariantMap>
#include <atomic>

namespace HyprShelld::Drives {
QVariantMap dispatch(const QVariantMap &drive, const QVariantMap &request, const std::atomic_bool &cancelled);
}
