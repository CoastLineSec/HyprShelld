#pragma once

#include <QDBusConnection>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class ThemeClient : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed FINAL)
  Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
  Q_PROPERTY(QVariantMap status READ status NOTIFY changed FINAL)
  Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)

public:
  explicit ThemeClient(QObject *parent = nullptr);
  bool active() const { return active_; }
  void setActive(bool active);
  bool busy() const { return busy_; }
  QVariantMap status() const { return status_; }
  QString errorText() const { return error_; }

  Q_INVOKABLE void refresh();
  Q_INVOKABLE void retry();
  Q_INVOKABLE void restore();

signals:
  void changed();

private slots:
  void invalidate();

private:
  void reset();
  void read();
  void requestChange(const QString &method);

  QDBusConnection bus_;
  quint64 generation_ = 0;
  bool active_ = false;
  bool busy_ = false;
  bool invalidated_ = false;
  QVariantMap status_;
  QString owner_;
  QString error_;
};

} // namespace HyprShelld
