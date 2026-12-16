#pragma once

#include "color/color_core.h"

#include <QVariantMap>

namespace HyprShelld {

QString hyprtoolkitTheme(const Colors::Palette &palette, const QString &style,
                         const QString &font, const QString &icons);

// The intact managed block is the opt-in. Removing it ends synchronization,
// including after a restart. No independent flag can resurrect a deleted file.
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
