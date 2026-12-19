#pragma once

#include <QVariantMap>

namespace HyprShelld {

// Inspect only the visible, decoded plain text. The result is an editable
// personal event, never an invitation or an instruction to reply.
// Automatic eligibility describes the text only. Account, permission and
// destination checks are still required before any write.
[[nodiscard]] QVariantMap confirmationEvent(const QString &sender, const QString &subject, const QString &body,
                                            bool *eligibleForAutomatic = nullptr);
[[nodiscard]] QVariantMap confirmationChange(const QString &sender, const QString &subject, const QString &body);

} // namespace HyprShelld
