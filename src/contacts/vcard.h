#pragma once

#include <QVariantMap>

namespace HyprShelld::Contacts::VCard {
QVariantMap parse(const QByteArray &data);
QByteArray write(const QVariantMap &filteredCard, int version);
// Only for an authorized provider round trip. The sharing writer above never
// carries over source identifiers, opaque fields or provider extensions.
// One remote resource. Partial views must never be written back.
QVariantMap readProvider(const QByteArray &original);
QVariantMap providerIdentity(const QByteArray &original);
QByteArray writeProvider(const QVariantMap &card, int version,
                         const QByteArray &original, const QString &newUid);
} // namespace HyprShelld::Contacts::VCard
