#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QObject>
#include <QPointer>

class QDBusPendingCallWatcher;
class QDBusServiceWatcher;

namespace HyprShelld {

class DesktopAppearanceObserver final : public QObject {
  Q_OBJECT
public:
  enum class Source { Unknown, Portal };
  explicit DesktopAppearanceObserver(QDBusConnection connection, Source source,
                                     QObject *parent = nullptr);
  ~DesktopAppearanceObserver() override;
  [[nodiscard]] static Source sourceForEnvironment(const QString &theme,
                                                   const QString &desktop);
  [[nodiscard]] QString mode() const { return mode_; }
  void start();

signals:
  void modeChanged();

private slots:
  void settingChanged(const QString &group, const QString &key,
                      const QDBusVariant &value, const QDBusMessage &message);

private:
  void changeOwner(const QString &owner);
  void readPreference();
  void setValue(const QVariant &value);
  void setUnknown();
  QDBusConnection connection_;
  Source source_;
  QDBusServiceWatcher *watcher_ = nullptr;
  QPointer<QDBusPendingCallWatcher> pending_;
  QString owner_;
  QString mode_;
  quint64 generation_ = 0;
  bool started_ = false;
};

} // namespace HyprShelld
