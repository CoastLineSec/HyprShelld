#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QVariantMap>

#include <array>

namespace HyprShelld {

struct SyncConditions final {
  bool online = false;
  bool metered = false;
  bool meteringKnown = false;
  bool onBattery = false;
  bool lowBattery = false;
  bool powerSaver = false;
  bool sleeping = false;
  bool powerKnown = false;

  bool operator==(const SyncConditions &) const = default;
};

class SyncConditionsMonitor final : public QObject {
  Q_OBJECT

public:
  explicit SyncConditionsMonitor(QDBusConnection bus, QObject *parent = nullptr);
  void start();
  [[nodiscard]] SyncConditions conditions() const { return conditions_; }

signals:
  void changed();

private slots:
  void propertiesChanged(const QString &interface, const QVariantMap &values,
                         const QStringList &invalidated, const QDBusMessage &message);
  void prepareForSleep(bool sleeping, const QDBusMessage &message);

private:
  enum Source { NetworkManager, Networkd, Power, Display, Profiles, LegacyProfiles, Login, Count };
  struct Endpoint {
    QString service;
    QString path;
    QString interface;
    QStringList fields;
    QString owner;
    QVariantMap values;
    quint64 generation = 0;
    bool settled = false;
    bool pending = false;
    bool dirty = false;
    int retrySeconds = 5;
  };

  void lookup(Endpoint &source);
  void setOwner(Endpoint &source, const QString &owner);
  void read(Endpoint &source);
  void publish();

  QDBusConnection bus_;
  QDBusServiceWatcher watcher_;
  std::array<Endpoint, Count> sources_;
  SyncConditions conditions_;
  bool started_ = false;
};

} // namespace HyprShelld
