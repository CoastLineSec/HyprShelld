#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class PowerBattery : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(QVariantMap battery READ battery NOTIFY batteryChanged FINAL)

public:
    explicit PowerBattery(QObject *parent = nullptr);
    PowerBattery(QDBusConnection system, QObject *parent = nullptr);
    bool active() const { return active_; }
    void setActive(bool active);
    QVariantMap battery() const { return battery_; }

signals:
    void activeChanged();
    void batteryChanged();

private slots:
    void propertiesChanged(const QString &interface, const QVariantMap &changed,
                           const QStringList &invalidated, const QDBusMessage &message);

private:
    void reset(const QString &owner);
    void refresh();
    void publish();

    QDBusConnection bus_;
    QDBusServiceWatcher watcher_;
    QTimer retry_;
    QString owner_;
    QVariantMap values_;
    QVariantMap battery_;
    quint64 generation_ = 0;
    bool active_ = false;
    bool reading_ = false;
    bool refreshPending_ = false;
    bool haveSnapshot_ = false;
};

} // namespace HyprShelld
