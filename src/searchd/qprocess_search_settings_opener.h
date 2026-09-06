#pragma once

#include "search_settings_opener.h"

#include <QString>

namespace HyprShelld::Searchd {

class QProcessSearchSettingsOpener final : public SearchSettingsOpener {
public:
  explicit QProcessSearchSettingsOpener(QString executablePath);

  [[nodiscard]] SearchSettingsOpenStatus open(const QString &routeId,
                                              const QString &anchorId) override;

private:
  QString executablePath_;
};

} // namespace HyprShelld::Searchd
