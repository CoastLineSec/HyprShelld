#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QMap>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class BluetoothAgent;

class BluetoothClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool available READ available NOTIFY changed FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString adapterAction READ adapterAction NOTIFY changed FINAL)
    Q_PROPERTY(int discoverableSeconds READ discoverableSeconds NOTIFY discoverableSecondsChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList adapters READ adapters NOTIFY changed FINAL)
    Q_PROPERTY(QString readoutAdapter READ readoutAdapter WRITE setReadoutAdapter NOTIFY readoutAdapterChanged FINAL)
    Q_PROPERTY(QVariantList connectedDevices READ connectedDevices NOTIFY changed FINAL)
    Q_PROPERTY(QString deviceAdapter READ deviceAdapter WRITE setDeviceAdapter NOTIFY deviceAdapterChanged FINAL)
    Q_PROPERTY(QVariantList pairedDevices READ pairedDevices NOTIFY changed FINAL)
    Q_PROPERTY(QString deviceBusyAddress READ deviceBusyAddress NOTIFY changed FINAL)
    Q_PROPERTY(QString deviceAction READ deviceAction NOTIFY changed FINAL)
    Q_PROPERTY(bool deviceConnecting READ deviceConnecting NOTIFY changed FINAL)
    Q_PROPERTY(QString deviceError READ deviceError NOTIFY changed FINAL)
    Q_PROPERTY(bool discoveryOpen READ discoveryOpen NOTIFY changed FINAL)
    Q_PROPERTY(bool scanning READ scanning NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList nearbyDevices READ nearbyDevices NOTIFY changed FINAL)
    Q_PROPERTY(QString discoveryError READ discoveryError NOTIFY changed FINAL)
    Q_PROPERTY(QString pairingAddress READ pairingAddress NOTIFY changed FINAL)
    Q_PROPERTY(QString pairingName READ pairingName NOTIFY changed FINAL)
    Q_PROPERTY(QString pairingPrompt READ pairingPrompt NOTIFY changed FINAL)
    Q_PROPERTY(QString pairingCode READ pairingCode NOTIFY changed FINAL)

public:
    explicit BluetoothClient(QObject *parent = nullptr);
    BluetoothClient(QDBusConnection bus, QObject *parent = nullptr);
    ~BluetoothClient() override;
    bool active() const { return active_; }
    void setActive(bool active);
    bool available() const { return !owner_.isEmpty(); }
    bool loading() const { return reading_ || lookingUp_ || startingScan_; }
    bool busy() const { return !targetPath_.isEmpty(); }
    QString adapterAction() const;
    int discoverableSeconds() const { return remainingSeconds_; }
    QString error() const { return inventoryFailed_ ? tr("Could not read the Bluetooth adapters.") : error_; }
    QVariantList adapters() const;
    QString readoutAdapter() const { return readoutAdapter_; }
    void setReadoutAdapter(const QString &address);
    QVariantList connectedDevices() const;
    Q_INVOKABLE bool setPowered(const QString &address, bool powered);
    Q_INVOKABLE bool setDiscoverable(const QString &address, bool discoverable);
    Q_INVOKABLE bool renameAdapter(const QString &address, const QString &name);
    Q_INVOKABLE bool validAdapterName(const QString &name) const;
    QString deviceAdapter() const { return deviceAdapter_; }
    void setDeviceAdapter(const QString &address);
    QVariantList pairedDevices() const;
    QString deviceBusyAddress() const { return pendingDeviceAddress_; }
    QString deviceAction() const;
    bool deviceConnecting() const { return action_ == DeviceAction::Connect; }
    QString deviceError() const { return deviceError_; }
    Q_INVOKABLE bool setDeviceConnected(const QString &adapterAddress, const QString &address, bool connected);
    Q_INVOKABLE bool setDeviceTrusted(const QString &adapterAddress, const QString &address, bool trusted);
    Q_INVOKABLE bool setDeviceBlocked(const QString &adapterAddress, const QString &address, bool blocked);
    Q_INVOKABLE bool validDeviceName(const QString &name) const;
    Q_INVOKABLE bool renameDevice(const QString &adapterAddress, const QString &address, const QString &name);
    Q_INVOKABLE bool forgetDevice(const QString &adapterAddress, const QString &address);
    bool discoveryOpen() const { return !discoveryPath_.isEmpty(); }
    bool scanning() const { return scanTimer_.isActive(); }
    QVariantList nearbyDevices() const;
    QString discoveryError() const { return discoveryError_; }
    QString pairingAddress() const { return pairingAddress_; }
    QString pairingName() const { return pairingName_; }
    QString pairingPrompt() const;
    QString pairingCode() const;
    Q_INVOKABLE bool startDiscovery(const QString &adapterAddress);
    Q_INVOKABLE void stopDiscovery();
    Q_INVOKABLE void closeDiscovery();
    Q_INVOKABLE bool pairDevice(const QString &adapterAddress, const QString &address);
    Q_INVOKABLE bool answerPairing(bool accept, const QString &value);

signals:
    void activeChanged();
    void readoutAdapterChanged();
    void deviceAdapterChanged();
    void discoverableSecondsChanged();
    void changed();

private slots:
    void interfacesChanged(const QDBusMessage &message);
    void propertiesChanged(const QString &interface, const QVariantMap &changed,
                           const QStringList &invalidated, const QDBusMessage &message);

private:
    void useOwner(const QString &owner);
    void refresh();
    enum class AdapterAction { None, Power, Name, Timeout, Show, Hide, HideUnsafe };
    void writeAdapter(const QString &address, AdapterAction action, const QVariant &value);
    void checkAdapterRequest();
    void trackVisibility(const QString &path, const QVariantMap &previous, const QVariantMap &row);
    void updateCountdown();
    void finishRequest(const QString &error);
    void watchDeviceChanges(bool watch);
    void updateBattery(const QString &path, const QVariant &percentage);
    enum class DeviceAction { None, Connect, Disconnect, Trust, Untrust, Block, Unblock, Rename, Forget };
    QString devicePathForAction(const QString &adapterAddress, const QString &address) const;
    bool setDeviceFlag(const QString &adapterAddress, const QString &address, DeviceAction action);
    void startDeviceRequest(DeviceAction action, const QString &path, QDBusMessage message);
    void finishDeviceRequest(const QString &error);
    void checkDeviceRequest();
    QString pathFor(const QString &address) const;
    void initializeDiscovery();
    void releaseScan();
    void resetDiscovery();
    void requestPairing();
    void checkDiscovery();
    void endPairing(const QString &error);

    QDBusConnection bus_;
    QDBusServiceWatcher watcher_;
    QTimer retry_;
    QString owner_, error_;
    QMap<QString, QVariantMap> byPath_;
    QString readoutAdapter_;
    QMap<QString, QVariantMap> connectedByPath_;
    QString deviceAdapter_;
    QMap<QString, QVariantMap> devicesByPath_;
    QString pendingDeviceAddress_, pendingDevicePath_, pendingDeviceName_, pendingAdapterPath_, deviceError_;
    QString requestedAlias_;
    DeviceAction action_ = DeviceAction::None;
    quint64 deviceOperation_ = 0;
    bool confirmingDevice_ = false;
    QTimer deviceConfirmation_;
    QTimer scanTimer_, pairingTimer_;
    BluetoothAgent *agent_ = nullptr;
    QString discoveryPath_, discoveryError_;
    QSet<QString> seenDuringScan_;
    QMap<QString, QVariantMap> nearbyByPath_;
    QString pairingPath_, pairingAddress_, pairingName_;
    enum class Pairing { Idle, Registering, Requested, Confirming };
    Pairing pairing_ = Pairing::Idle;
    bool startingScan_ = false;
    quint64 pairingOperation_ = 0;
    quint64 generation_ = 0, operation_ = 0;
    QString targetPath_, targetAddress_;
    AdapterAction adapterAction_ = AdapterAction::None;
    QVariant adapterValue_;
    bool confirming_ = false;
    QTimer nameConfirmation_;
    QMap<QString, qint64> visibilityDeadlines_;
    QTimer countdown_;
    int remainingSeconds_ = -1;
    bool inventoryFailed_ = false;
    bool active_ = false, lookingUp_ = false, reading_ = false, refreshPending_ = false;
};

} // namespace HyprShelld
