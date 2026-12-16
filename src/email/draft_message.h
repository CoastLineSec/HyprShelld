#pragma once

#include <QByteArray>
#include <QVariantMap>

#include <optional>

namespace HyprShelld::DraftMessage {

// The maximum draft and attachment set after UTF-8 and MIME transfer encoding.
inline constexpr qsizetype maxBytes = 40 * 1024 * 1024;

// Only To, Cc, subject and plainBody may enter the message. Recipient fields
// contain the composer's checked, comma-separated mailbox lists.
[[nodiscard]] std::optional<QByteArray> encode(const QVariantMap &fields, const QVariantList &files);

} // namespace HyprShelld::DraftMessage
