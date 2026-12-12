#pragma once

#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {
class IncomingFirewallClient : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(QVariantList otherListeners READ otherListeners NOTIFY changed)
  Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
  Q_PROPERTY(bool passive READ passive WRITE setPassive NOTIFY changed)
  Q_PROPERTY(bool available READ available NOTIFY changed)
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
  Q_PROPERTY(bool inhibited READ inhibited NOTIFY changed)
  Q_PROPERTY(QVariantMap snapshot READ snapshot NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
public:
  explicit IncomingFirewallClient(QObject *parent = nullptr);
  bool active() const { return active_; }
  bool passive() const { return passive_; }
  bool available() const { return available_; }
  bool inhibited() const { return inhibited_; }
  bool busy() const { return writing_; }
  QVariantMap snapshot() const { return snapshot_; }
  QString error() const { return error_; }
  void setActive(bool value);
  void setPassive(bool value);
  Q_INVOKABLE void setPreference(const QString &setting, bool value);
  QVariantList otherListeners() const { return otherListeners_; }
  Q_INVOKABLE void inspectListeners();
  Q_INVOKABLE void decide(const QString &key, const QString &decision);
public slots:
  void refresh();
private slots:
  void notificationProperties(const QString &interface,
                              const QVariantMap &changedProperties,
                              const QStringList &invalidated);
signals:
  void changed();

private:
  void write(const QString &method, const QString &key, const QString &value);
  void refreshInhibition();
  bool inhibited_ = false;
  unsigned notificationRevision_ = 0;
  QVariantList otherListeners_;
  bool active_ = false;
  bool passive_ = true;
  bool available_ = false;
  bool writing_ = false;
  unsigned serial_ = 0;
  QString error_;
  QVariantMap snapshot_;
};
} // namespace HyprShelld
