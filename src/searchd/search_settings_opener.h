#pragma once

#include <QString>

namespace HyprShelld::Searchd {

enum class SearchSettingsOpenStatus {
  Accepted,
  HandlerUnavailable,
  Rejected,
};

class SearchSettingsOpener {
public:
  virtual ~SearchSettingsOpener() = default;

  // routeId and anchorId have already been resolved from Searchd's authored
  // catalog capability. Implementations must never invoke a shell.
  [[nodiscard]] virtual SearchSettingsOpenStatus
  open(const QString &routeId, const QString &anchorId) = 0;
};

} // namespace HyprShelld::Searchd
