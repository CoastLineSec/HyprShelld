#pragma once

#include "desktop_preference.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QTimer>

namespace HyprShelld {
class ThemeService final : public QObject {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Theme1")
public:
  explicit ThemeService(QDBusConnection bus);
  void start();

public slots:
  QVariantMap GetStatus() const { return status_; }
  void Retry();
  void Restore();

signals:
  void StatusChanged();

private slots:
  void configChanged(const QString &, const QVariantMap &, const QStringList &);
  void portalChanged(const QString &, const QString &, const QDBusVariant &,
                     const QDBusMessage &);

private:
  enum class Action { Observe, Retry, Restore };
  void refresh(Action action = Action::Observe);
  void queue();
  QString owner(const QString &name) const;
  QVariantMap saved(const QString &owner) const;
  QString read(const QString &owner, bool implementation) const;
  void report(const QString &state, const QString &message, bool retry = false,
              bool restore = false);

  QDBusConnection bus_;
  DesktopPreference preference_;
  QTimer settle_;
  QTimer deadline_;
  QVariantMap status_;
  QString desktop_ = "unknown";
  QString portalOwner_;
  QString awaiting_;
  QString observed_;
  bool enabled_ = false;
  bool restoring_ = false;
  bool writeFailed_ = false;
};
} // namespace HyprShelld
