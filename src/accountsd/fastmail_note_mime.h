#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

namespace HyprShelld::Accounts::FastmailNoteMime {

[[nodiscard]] QString identity(const QByteArray &headers);

// The display fields are a projection. Keep the original message separately.
[[nodiscard]] QJsonObject decode(const QByteArray &raw);

// For new notes only. Reconstructing an existing note loses rich content.
[[nodiscard]] QByteArray encode(const QString &uuid, const QString &title, const QString &content);

} // namespace HyprShelld::Accounts::FastmailNoteMime
