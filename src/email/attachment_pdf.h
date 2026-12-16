#pragma once

#include <QByteArray>
#include <QVariantMap>

namespace HyprShelld {

[[nodiscard]] QVariantMap attachmentPdfPreview(const QByteArray &data, int page);

} // namespace HyprShelld
