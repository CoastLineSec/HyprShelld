#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QDBusPendingCallWatcher;

namespace HyprShelld {

class AudioDeviceClient : public QObject {
    Q_OBJECT
    QML_ANONYMOUS

    Q_PROPERTY(bool available READ available NOTIFY stateChanged FINAL)
    Q_PROPERTY(uint volume READ volume NOTIFY stateChanged FINAL)
    Q_PROPERTY(uint maximumVolume READ maximumVolume NOTIFY maximumVolumeChanged FINAL)
    Q_PROPERTY(double decibels READ decibels NOTIFY decibelsChanged FINAL)
    Q_PROPERTY(bool muted READ muted NOTIFY stateChanged FINAL)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged FINAL)
    Q_PROPERTY(QString selectedDevice READ selectedDevice NOTIFY selectedDeviceChanged FINAL)
    Q_PROPERTY(bool devicePending READ devicePending NOTIFY deviceStatusChanged FINAL)
    Q_PROPERTY(QString deviceError READ deviceError NOTIFY deviceStatusChanged FINAL)

public:
    bool available() const { return available_; }
    uint volume() const { return volume_; }
    uint maximumVolume() const { return maximumVolume_; }
    double decibels() const { return decibels_; }
    bool muted() const { return muted_; }
    QVariantList devices() const { return devices_; }
    QString selectedDevice() const { return selectedDevice_; }
    bool devicePending() const { return !requestedDevice_.isEmpty(); }
    QString deviceError() const;

    Q_INVOKABLE bool setVolume(int percent);
    Q_INVOKABLE bool adjustVolume(int delta);
    Q_INVOKABLE bool setMuted(bool muted);
    Q_INVOKABLE bool toggleMute();
    Q_INVOKABLE bool selectDevice(const QString &token);
    Q_INVOKABLE void refreshDevices();

signals:
    void stateChanged();
    void maximumVolumeChanged();
    void decibelsChanged();
    void devicesChanged();
    void selectedDeviceChanged();
    void deviceStatusChanged();
    void feedbackRequested();
    void feedbackCancelled();

protected:
    enum class Direction { Output, Input };
    explicit AudioDeviceClient(Direction direction, QObject *parent);

private slots:
    void receiveDecibels(const QDBusMessage &message);
    void receiveState(const QDBusMessage &message);
    void receiveDevicesChanged(const QDBusMessage &message);

private:
    enum class DeviceFailure { None, Refresh, Selection };

    QDBusMessage request(const QString &method, const QVariantList &arguments = {}) const;
    void changeOwner(const QString &owner);
    void fetchState();
    void fetchDecibels();
    void publishDecibels(bool supported, double gain);
    void publish(bool available, uint volume, bool muted, bool feedback);
    bool send(const QString &method, const QVariantList &arguments);
    void fetchDevices();
    void fetchMaximum();
    void publishMaximum(uint maximum);
    void publishDevices(QVariantList devices, const QString &selected);
    void finishSelection(DeviceFailure failure);

    const bool input_;
    const QString interface_;
    const QString path_;
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusServiceWatcher watcher_;
    QTimer retry_;
    QString owner_;
    quint64 observation_ = 0;
    bool available_ = false;
    uint volume_ = 0;
    uint maximumVolume_ = 100;
    quint64 maximumObservation_ = 0;
    double decibels_ = qQNaN();
    quint64 decibelObservation_ = 0;
    bool muted_ = false;

    QVariantList devices_;
    QString selectedDevice_;
    QString requestedDevice_;
    DeviceFailure deviceFailure_ = DeviceFailure::None;
    QTimer selectionTimeout_;
    QDBusPendingCallWatcher *deviceRead_ = nullptr;
    QDBusPendingCallWatcher *deviceWrite_ = nullptr;
    bool deviceDirty_ = false;
};

class AudioClient final : public AudioDeviceClient {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY outputsChanged FINAL)
    Q_PROPERTY(QString selectedOutput READ selectedOutput NOTIFY selectedOutputChanged FINAL)
    Q_PROPERTY(bool outputPending READ outputPending NOTIFY outputStatusChanged FINAL)
    Q_PROPERTY(QString outputError READ outputError NOTIFY outputStatusChanged FINAL)

public:
    explicit AudioClient(QObject *parent = nullptr);
    QVariantList outputs() const { return devices(); }
    QString selectedOutput() const { return selectedDevice(); }
    bool outputPending() const { return devicePending(); }
    QString outputError() const { return deviceError(); }
    Q_INVOKABLE bool selectOutput(const QString &token) { return selectDevice(token); }
    Q_INVOKABLE void refreshOutputs() { refreshDevices(); }

signals:
    void outputsChanged();
    void selectedOutputChanged();
    void outputStatusChanged();
};

class MicrophoneClient final : public AudioDeviceClient {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit MicrophoneClient(QObject *parent = nullptr)
        : AudioDeviceClient(Direction::Input, parent) {}
};

} // namespace HyprShelld
