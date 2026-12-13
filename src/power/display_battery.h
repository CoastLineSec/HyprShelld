#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QTimer>
#include <QVariantMap>

namespace HyprShelld {

class DisplayBattery : public QObject {
    Q_OBJECT

public:
    explicit DisplayBattery(QObject *parent = nullptr);
    DisplayBattery(QDBusConnection system, QObject *parent = nullptr);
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
