#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QMap>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class BluetoothClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool available READ available NOTIFY changed FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString error READ error NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList adapters READ adapters NOTIFY changed FINAL)

public:
    explicit BluetoothClient(QObject *parent = nullptr);
    BluetoothClient(QDBusConnection bus, QObject *parent = nullptr);
    bool active() const { return active_; }
    void setActive(bool active);
    bool available() const { return !owner_.isEmpty(); }
    bool loading() const { return reading_ || lookingUp_; }
    bool busy() const { return !targetPath_.isEmpty(); }
    QString error() const { return inventoryFailed_ ? tr("Could not read the Bluetooth adapters.") : error_; }
    QVariantList adapters() const;
    Q_INVOKABLE bool setPowered(const QString &address, bool powered);

signals:
    void activeChanged();
    void changed();

private slots:
    void interfacesChanged(const QDBusMessage &message);
    void propertiesChanged(const QString &interface, const QVariantMap &changed,
                           const QStringList &invalidated, const QDBusMessage &message);

private:
    void useOwner(const QString &owner);
    void refresh();
    void finishRequest(const QString &error);
    QString pathFor(const QString &address) const;

    QDBusConnection bus_;
    QDBusServiceWatcher watcher_;
    QTimer retry_;
    QString owner_, error_;
    QMap<QString, QVariantMap> byPath_;
    quint64 generation_ = 0, operation_ = 0;
    QString targetPath_, targetAddress_;
    bool requestedPower_ = false, confirming_ = false;
    bool inventoryFailed_ = false;
    bool active_ = false, lookingUp_ = false, reading_ = false, refreshPending_ = false;
};

} // namespace HyprShelld
