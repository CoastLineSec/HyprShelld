#pragma once

#include "email_mime.h"

#include <QByteArray>
#include <QVariantMap>

#include <optional>

namespace HyprShelld::DraftMessage {

// The maximum draft and attachment set after UTF-8 and MIME transfer encoding.
inline constexpr qsizetype maxBytes = EmailMime::maxBytes;

// Export only visible content and validated thread headers. This format
// carries X-Unsent and never contains a sender or Bcc field.
[[nodiscard]] std::optional<QByteArray> encode(const QVariantMap &fields, const QVariantList &files);

} // namespace HyprShelld::DraftMessage
