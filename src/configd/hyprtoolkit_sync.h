#pragma once

#include "hyprtoolkit_file.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>

namespace HyprShelld {
class ConfigService;

class HyprtoolkitSync final : public QObject {
  Q_OBJECT
public:
  HyprtoolkitSync(ConfigService &config, QDBusConnection bus, const QString &path);
  QVariantMap status() const;
  QString setEnabled(bool enabled, const QString &token);

signals:
  void changed();

private slots:
  void paletteChanged(const QString &json, const QDBusMessage &message);

private:
  void observe();
  void accept(const QString &json);
  void invalidate();

  ConfigService &config_;
  QDBusConnection bus_;
  HyprtoolkitFile file_;
  quint64 observation_ = 0;
  QString owner_;
  QString preview_;
  QString writeError_;
};
} // namespace HyprShelld
