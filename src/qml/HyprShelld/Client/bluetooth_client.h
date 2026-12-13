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
    Q_PROPERTY(QString deviceAdapter READ deviceAdapter WRITE setDeviceAdapter NOTIFY deviceAdapterChanged FINAL)
    Q_PROPERTY(QVariantList pairedDevices READ pairedDevices NOTIFY changed FINAL)
    Q_PROPERTY(QString deviceBusyAddress READ deviceBusyAddress NOTIFY changed FINAL)
    Q_PROPERTY(bool deviceConnecting READ deviceConnecting NOTIFY changed FINAL)
    Q_PROPERTY(QString deviceError READ deviceError NOTIFY changed FINAL)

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
    QString deviceAdapter() const { return deviceAdapter_; }
    void setDeviceAdapter(const QString &address);
    QVariantList pairedDevices() const;
    QString deviceBusyAddress() const { return pendingDeviceAddress_; }
    bool deviceConnecting() const { return !pendingDevicePath_.isEmpty() && requestedConnection_; }
    QString deviceError() const { return deviceError_; }
    Q_INVOKABLE bool setDeviceConnected(const QString &adapterAddress, const QString &address, bool connected);

signals:
    void activeChanged();
    void deviceAdapterChanged();
    void changed();

private slots:
    void interfacesChanged(const QDBusMessage &message);
    void propertiesChanged(const QString &interface, const QVariantMap &changed,
                           const QStringList &invalidated, const QDBusMessage &message);

private:
    void useOwner(const QString &owner);
    void refresh();
    void finishRequest(const QString &error);
    void watchDeviceChanges(bool watch);
    void finishDeviceRequest(const QString &error);
    void checkDeviceRequest();
    QString pathFor(const QString &address) const;

    QDBusConnection bus_;
    QDBusServiceWatcher watcher_;
    QTimer retry_;
    QString owner_, error_;
    QMap<QString, QVariantMap> byPath_;
    QString deviceAdapter_;
    QMap<QString, QVariantMap> devicesByPath_;
    QString pendingDeviceAddress_, pendingDevicePath_, pendingDeviceName_, deviceError_;
    quint64 deviceOperation_ = 0;
    bool requestedConnection_ = false, confirmingConnection_ = false;
    QTimer connectionConfirmation_;
    quint64 generation_ = 0, operation_ = 0;
    QString targetPath_, targetAddress_;
    bool requestedPower_ = false, confirming_ = false;
    bool inventoryFailed_ = false;
    bool active_ = false, lookingUp_ = false, reading_ = false, refreshPending_ = false;
};

} // namespace HyprShelld
