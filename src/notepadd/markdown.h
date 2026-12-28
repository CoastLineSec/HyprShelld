#pragma once

#include <QString>
#include <QVariantList>

namespace HyprShelld::Markdown {

// Call on the GUI thread. The result is a self-contained Qt rich text fragment.
[[nodiscard]] QString render(const QString &source, bool dark, QString &error, QVariantList *readingBlocks = nullptr);

} // namespace HyprShelld::Markdown
