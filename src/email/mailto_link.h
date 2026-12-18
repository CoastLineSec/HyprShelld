#pragma once

#include <QVariantMap>

#include <optional>

namespace HyprShelld::MailtoLink {

// Accept the original URI so malformed escapes and duplicate fields are still visible.
[[nodiscard]] std::optional<QVariantMap> parse(const QString &raw);

} // namespace HyprShelld::MailtoLink
