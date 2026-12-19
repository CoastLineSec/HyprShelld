#pragma once

#include <QVariantMap>

namespace HyprShelld::Contacts::VCard {
QVariantMap parse(const QByteArray &data);
QByteArray write(const QVariantMap &filteredCard, int version);
} // namespace HyprShelld::Contacts::VCard
