#pragma once

#include <QVariantMap>

namespace HyprShelld {

// Inspect only the visible, decoded plain text. The result is an editable
// personal event, never an invitation or an instruction to reply.
[[nodiscard]] QVariantMap confirmationEvent(const QString &sender, const QString &subject, const QString &body);
[[nodiscard]] QVariantMap confirmationChange(const QString &sender, const QString &subject, const QString &body);

} // namespace HyprShelld
