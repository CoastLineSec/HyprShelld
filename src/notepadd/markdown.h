#pragma once

#include <QString>

namespace HyprShelld::Markdown {

// Call on the GUI thread. The result is a self-contained Qt rich text fragment.
[[nodiscard]] QString render(const QString &source, bool dark, QString &error);

} // namespace HyprShelld::Markdown
