#pragma once

#include <QDBusConnection>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class HyprtoolkitClient : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed FINAL)
  Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
  Q_PROPERTY(QVariantMap status READ status NOTIFY changed FINAL)
  Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)

public:
  explicit HyprtoolkitClient(QObject *parent = nullptr);
  explicit HyprtoolkitClient(QDBusConnection bus, QObject *parent);
  bool active() const { return active_; }
  void setActive(bool active);
  bool busy() const { return busy_; }
  QVariantMap status() const { return status_; }
  QString errorText() const { return error_; }

  Q_INVOKABLE void refresh();
  Q_INVOKABLE void setEnabled(bool enabled);

signals:
  void changed();

private slots:
  void invalidate();

private:
  void reset();
  void read();
  QDBusConnection bus_;
  quint64 serial_ = 0;
  bool active_ = false;
  bool busy_ = false;
  bool invalidated_ = false;
  QVariantMap status_;
  QString error_;
};

} // namespace HyprShelld
