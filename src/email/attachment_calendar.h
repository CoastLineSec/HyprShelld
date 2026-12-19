#pragma once

#include <QByteArray>
#include <QVariantMap>

namespace HyprShelld {

[[nodiscard]] QVariantMap calendarPreview(const QByteArray &bytes);
// A personal copy for the Calendar editor. An empty draft leaves the preview available.
[[nodiscard]] QVariantMap calendarMailDraft(const QByteArray &bytes);
[[nodiscard]] QVariantMap calendarMailChange(const QByteArray &bytes);

// Internal matching only. Do not expose the invited address list to the UI.
[[nodiscard]] QVariantMap calendarReplyOptions(const QByteArray &bytes);
[[nodiscard]] QByteArray calendarReply(const QByteArray &bytes, const QString &verifiedAddress,
                                       const QString &decision);

} // namespace HyprShelld
