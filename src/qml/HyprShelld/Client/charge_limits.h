#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QMap>
#include <QSet>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class ChargeLimits : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(QVariantList batteries READ batteries NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList batteryHealth READ batteryHealth NOTIFY batteryHealthChanged FINAL)

public:
    explicit ChargeLimits(QObject *parent = nullptr);
    ChargeLimits(QDBusConnection system, QObject *parent = nullptr);
    bool active() const { return active_; }
    void setActive(bool active);
    QVariantList batteries() const;
    QVariantList batteryHealth() const;
    Q_INVOKABLE void setEnabled(const QString &path, bool enabled);

signals:
    void activeChanged();
    void changed();
    void batteryHealthChanged();

private slots:
    void deviceAdded(const QDBusObjectPath &path, const QDBusMessage &message);
    void deviceRemoved(const QDBusObjectPath &path, const QDBusMessage &message);
    void propertiesChanged(const QString &interface, const QVariantMap &changed,
                           const QStringList &invalidated, const QDBusMessage &message);

private:
    struct Device {
        QVariantMap row;
        QVariantMap health;
        QString error;
        quint64 read = 0;
        quint64 healthRead = 0;
        quint64 write = 0;
        bool readFailed = false;
        bool requested = false;
        bool confirming = false;
    };

    void useOwner(const QString &owner);
    void enumerate();
    void add(const QString &path);
    enum class ReadScope { All, Health };
    void read(const QString &path, ReadScope scope = ReadScope::All);

    QDBusConnection bus_;
    QDBusServiceWatcher watcher_;
    QMap<QString, Device> devices_;
    QSet<QString> removedWhileEnumerating_;
    QString owner_;
    quint64 sequence_ = 0;
    quint64 enumeration_ = 0;
    bool active_ = false;
};

}
