#pragma once

#include "color/color_core.h"

#include <QVariantMap>

namespace HyprShelld {

QString hyprtoolkitTheme(const Colors::Palette &palette, const QString &style,
                         const QString &font, const QString &icons);

// A missing file is initialized automatically. Existing files without an
// intact managed section stay personal until explicitly adopted.
class HyprtoolkitFile {
public:
  explicit HyprtoolkitFile(QString path);
  QVariantMap status(const QString &theme) const;
  QString setEnabled(bool enabled, const QString &theme, const QString &token) const;
  QString synchronize(const QString &theme) const;

private:
  QString path_;
};

} // namespace HyprShelld
