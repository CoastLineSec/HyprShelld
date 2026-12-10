#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

namespace HyprShelld {

class GeoClueClient;

class AutomaticTimeZone final : public QObject {
  Q_OBJECT

public:
  AutomaticTimeZone(GeoClueClient &location, QDBusConnection systemBus,
                    QObject *parent = nullptr);
  void setEnabled(bool enabled);
  void retry();
  [[nodiscard]] bool applying() const { return applying_; }
  [[nodiscard]] QVariantMap snapshot();

signals:
  void changed();

private slots:
  void systemZoneChanged(const QString &interface, const QVariantMap &properties,
                         const QStringList &invalidated);

private:
  void evaluate();
  void clearFix(const QString &status);
  void checkSystemZone(bool mayApply);
  void apply();
  void publish(const QString &status, bool hasLocation);
  [[nodiscard]] bool fresh() const;

  GeoClueClient &location_;
  QDBusConnection bus_;
  QTimer expiry_;
  bool enabled_ = false;
  bool applying_ = false;
  quint64 check_ = 0;
  QString candidate_;
  QString lastConsidered_;
  QVariantMap snapshot_;
};

} // namespace HyprShelld
