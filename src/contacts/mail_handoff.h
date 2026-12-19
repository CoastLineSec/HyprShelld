#pragma once

#include <QVariantMap>

namespace HyprShelld::Contacts {
QVariantMap emailReview(const QByteArray &request);
QVariantMap shareAttachment(const QByteArray &bytes);
} // namespace HyprShelld::Contacts
