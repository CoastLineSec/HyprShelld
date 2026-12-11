#include "audio_client.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <utility>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.hyprshelld.Audio1");

bool decodeDevices(const QStringList &tokens, const QStringList &labels, const QString &selected,
                   QVariantList &devices)
{
    if (tokens.size() > 128 || labels.size() != tokens.size() || selected.size() > 128)
        return false;
    static const QRegularExpression unsafe(QStringLiteral(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>])"));
    QSet<QString> seen;
    for (qsizetype index = 0; index < tokens.size(); ++index) {
        const auto &token = tokens.at(index);
        const auto &label = labels.at(index);
        if (token.size() > 128 || token.trimmed().isEmpty() || token.contains(unsafe) || seen.contains(token)
            || label.size() > 96 || label.trimmed().isEmpty() || label.contains(unsafe))
            return false;
        seen.insert(token);
        devices.append(QVariantMap{{"token", token}, {"label", label}});
    }
    // A hidden default remains the active target of master controls.
    return selected.isEmpty() || (!selected.trimmed().isEmpty() && !selected.contains(unsafe));
}

bool hasToken(const QVariantList &devices, const QString &token)
{
    return std::any_of(devices.cbegin(), devices.cend(), [&token](const QVariant &device) {
        return device.toMap().value("token").toString() == token;
    });
}
} // namespace

AudioClient::AudioClient(QObject *parent) : AudioDeviceClient(Direction::Output, parent)
{
    connect(this, &AudioDeviceClient::devicesChanged, this, &AudioClient::outputsChanged);
    connect(this, &AudioDeviceClient::selectedDeviceChanged, this, &AudioClient::selectedOutputChanged);
    connect(this, &AudioDeviceClient::deviceStatusChanged, this, &AudioClient::outputStatusChanged);
}

AudioDeviceClient::AudioDeviceClient(Direction direction, QObject *parent)
    : QObject(parent), input_(direction == Direction::Input),
      interface_(input_ ? QStringLiteral("org.hyprshelld.Microphone1") : service),
      path_(input_ ? QStringLiteral("/org/hyprshelld/Microphone1") : QStringLiteral("/org/hyprshelld/Audio1")),
      watcher_(service, bus_, QDBusServiceWatcher::WatchForOwnerChange)
{
    retry_.setSingleShot(true);
    retry_.setInterval(1500);
    connect(&retry_, &QTimer::timeout, this, &AudioDeviceClient::fetchState);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { changeOwner(owner); });
    if (!bus_.connect({}, path_, interface_, QStringLiteral("StateChanged"),
                      this, SLOT(receiveState(QDBusMessage))))
        return;

    bus_.connect({}, path_, interface_, QStringLiteral("DecibelsChanged"),
                 this, SLOT(receiveDecibels(QDBusMessage)));
    bus_.connect({}, path_, interface_, input_ ? QStringLiteral("InputsChanged") : QStringLiteral("OutputsChanged"),
                 this, SLOT(receiveDevicesChanged(QDBusMessage)));
    selectionTimeout_.setSingleShot(true);
    selectionTimeout_.setInterval(3000);
    connect(&selectionTimeout_, &QTimer::timeout, this,
            [this] { finishSelection(DeviceFailure::Selection); });

    auto query = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("GetNameOwner"));
    query << service;
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(query, 2000), this);
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read] {
        read->deleteLater();
        const QDBusPendingReply<QString> reply = *read;
        if (observation_ == 0 && !reply.isError())
            changeOwner(reply.value());
    });
}

QDBusMessage AudioDeviceClient::request(const QString &method, const QVariantList &arguments) const
{
    auto call = QDBusMessage::createMethodCall(owner_, path_, interface_, method);
    call.setAutoStartService(false);
    call.setArguments(arguments);
    return call;
}

void AudioDeviceClient::changeOwner(const QString &owner)
{
    ++observation_;
    retry_.stop();
    owner_ = owner;
    ++maximumObservation_;
    publishMaximum(100);
    ++decibelObservation_;
    publishDecibels(false, 0.0);
    deviceRead_ = nullptr;
    deviceDirty_ = false;
    publishDevices({}, {});
    finishSelection(devicePending() ? DeviceFailure::Selection : DeviceFailure::None);
    publish(false, 0, false, false);
    if (!owner.isEmpty()) {
        fetchState();
        fetchDecibels();
        fetchDevices();
    }
}

void AudioDeviceClient::fetchState()
{
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(request("GetState"), 2000), this);
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read, serial = ++observation_] {
        read->deleteLater();
        // A complete event or a replacement owner supersedes an in-flight snapshot.
        if (serial != observation_)
            return;
        const QDBusPendingReply<bool, uint, bool> reply = *read;
        if (reply.isError() || read->reply().signature() != "bub") {
            publish(false, 0, false, false);
            retry_.start();
            return;
        }
        publish(reply.argumentAt<0>(), reply.argumentAt<1>(), reply.argumentAt<2>(), false);
    });
}

void AudioDeviceClient::fetchDecibels()
{
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(request("GetDecibels"), 2000), this);
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read, serial = decibelObservation_] {
        read->deleteLater();
        if (serial != decibelObservation_)
            return;
        const QDBusPendingReply<bool, double> reply = *read;
        if (!reply.isError() && read->reply().signature() == "bd")
            publishDecibels(reply.argumentAt<0>(), reply.argumentAt<1>());
    });
}

void AudioDeviceClient::receiveDecibels(const QDBusMessage &message)
{
    if (owner_.isEmpty() || message.service() != owner_ || message.signature() != "bd")
        return;
    ++decibelObservation_;
    const auto fields = message.arguments();
    publishDecibels(fields.at(0).toBool(), fields.at(1).toDouble());
}

void AudioDeviceClient::publishDecibels(bool supported, double gain)
{
    // Negative infinity represents true zero. An unsupported scale remains unknown.
    if (!supported || gain == qInf())
        gain = qQNaN();
    if (decibels_ == gain || (qIsNaN(decibels_) && qIsNaN(gain)))
        return;
    decibels_ = gain;
    emit decibelsChanged();
}

void AudioDeviceClient::receiveState(const QDBusMessage &message)
{
    if (owner_.isEmpty() || message.service() != owner_ || message.signature() != "bubb")
        return;
    ++observation_;
    retry_.stop();
    const auto fields = message.arguments();
    publish(fields.at(0).toBool(), fields.at(1).toUInt(), fields.at(2).toBool(), fields.at(3).toBool());
}

void AudioDeviceClient::publish(bool available, uint volume, bool muted, bool feedback)
{
    const bool wasAvailable = available_;
    volume = available ? volume : 0;
    muted = available && muted;
    const bool changed = available_ != available || volume_ != volume || muted_ != muted;
    available_ = available;
    volume_ = volume;
    muted_ = muted;
    if (changed)
        emit stateChanged();

    if (input_)
        return;

    // A silent update can mean the default output changed to another device
    // with identical settings. Never transfer the old indicator to it.
    if (!feedback || !available || !wasAvailable)
        emit feedbackCancelled();
    else if (changed)
        emit feedbackRequested();
}

bool AudioDeviceClient::send(const QString &method, const QVariantList &arguments)
{
    if (!available_ || owner_.isEmpty())
        return false;
    // Only the service's observed state drives the meter. A rejected operation
    // cannot move it or cause a retry against a different device.
    auto *write = new QDBusPendingCallWatcher(bus_.asyncCall(request(method, arguments), 2000), this);
    connect(write, &QDBusPendingCallWatcher::finished, this, [this, write, serial = observation_] {
        write->deleteLater();
        if (serial == observation_ && write->isError())
            fetchState();
    });
    return true;
}

bool AudioDeviceClient::setVolume(int percent)
{
    return percent >= 0 && uint(percent) <= maximumVolume_ && send(input_ ? "SetGain" : "SetVolume", {uint(percent)});
}

bool AudioDeviceClient::adjustVolume(int delta)
{
    return delta != 0 && delta >= -100 && delta <= 100 && send(input_ ? "AdjustGain" : "AdjustVolume", {delta});
}

bool AudioDeviceClient::setMuted(bool muted)
{
    return send("SetMuted", {muted});
}

bool AudioDeviceClient::toggleMute()
{
    return send("ToggleMute", {});
}

QString AudioDeviceClient::deviceError() const
{
    if (deviceFailure_ == DeviceFailure::Refresh)
        return input_ ? tr("Could not load microphones.") : tr("Could not load audio outputs.");
    if (deviceFailure_ == DeviceFailure::Selection)
        return input_ ? tr("Could not switch the microphone.") : tr("Could not switch the audio output.");
    return {};
}

void AudioDeviceClient::receiveDevicesChanged(const QDBusMessage &message)
{
    if (!owner_.isEmpty() && message.service() == owner_ && message.signature().isEmpty())
        fetchDevices();
}

void AudioDeviceClient::refreshDevices()
{
    if (owner_.isEmpty()) {
        finishSelection(DeviceFailure::Refresh);
        return;
    }
    if (!devicePending())
        finishSelection(DeviceFailure::None);
    fetchDevices();
}

void AudioDeviceClient::fetchDevices()
{
    // Keep one read in flight. An invalidated snapshot must never revive
    // a device that was unplugged while the request was outstanding.
    if (deviceRead_) {
        deviceDirty_ = true;
        return;
    }
    if (!input_)
        fetchMaximum();
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(request(input_ ? "GetInputs" : "GetOutputs"), 2000), this);
    deviceRead_ = read;
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read] {
        read->deleteLater();
        if (read != deviceRead_)
            return;
        deviceRead_ = nullptr;
        if (deviceDirty_) {
            deviceDirty_ = false;
            fetchDevices();
            return;
        }
        const QDBusPendingReply<QStringList, QStringList, QString> reply = *read;
        QVariantList devices;
        if (reply.isError() || read->reply().signature() != "asass"
            || !decodeDevices(reply.argumentAt<0>(), reply.argumentAt<1>(), reply.argumentAt<2>(), devices)) {
            publishDevices({}, {});
            finishSelection(DeviceFailure::Refresh);
            return;
        }
        publishDevices(std::move(devices), reply.argumentAt<2>());
        if (devicePending() && !hasToken(devices_, requestedDevice_))
            finishSelection(DeviceFailure::Selection);
        else if (deviceFailure_ == DeviceFailure::Refresh
                 || (devicePending() && selectedDevice_ == requestedDevice_))
            finishSelection(DeviceFailure::None);
    });
}

void AudioDeviceClient::fetchMaximum()
{
    auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(request("GetOutputMaximum"), 2000), this);
    connect(read, &QDBusPendingCallWatcher::finished, this, [this, read, serial = ++maximumObservation_] {
        read->deleteLater();
        if (serial != maximumObservation_)
            return;
        const QDBusPendingReply<uint> reply = *read;
        const uint maximum = reply.isError() ? 100U : reply.value();
        publishMaximum(maximum >= 100 && maximum <= 200 && maximum % 5 == 0 ? maximum : 100);
    });
}

void AudioDeviceClient::publishMaximum(uint maximum)
{
    if (maximumVolume_ == maximum)
        return;
    maximumVolume_ = maximum;
    emit maximumVolumeChanged();
}

void AudioDeviceClient::publishDevices(QVariantList devices, const QString &selected)
{
    const bool listChanged = devices_ != devices;
    const bool selectionChanged = selectedDevice_ != selected;
    devices_ = std::move(devices);
    selectedDevice_ = selected;
    if (listChanged)
        emit devicesChanged();
    if (selectionChanged)
        emit selectedDeviceChanged();
}

bool AudioDeviceClient::selectDevice(const QString &token)
{
    if (devicePending())
        return false;
    if (owner_.isEmpty() || deviceRead_ || !hasToken(devices_, token)) {
        finishSelection(DeviceFailure::Selection);
        return false;
    }
    if (selectedDevice_ == token) {
        finishSelection(DeviceFailure::None);
        return true;
    }
    requestedDevice_ = token;
    deviceFailure_ = DeviceFailure::None;
    auto *write = new QDBusPendingCallWatcher(
        bus_.asyncCall(request(input_ ? "SetDefaultInput" : "SetDefaultOutput", {token}), 3000), this);
    deviceWrite_ = write;
    connect(write, &QDBusPendingCallWatcher::finished, this, [this, write] {
        write->deleteLater();
        if (write != deviceWrite_)
            return;
        deviceWrite_ = nullptr;
        if (write->isError() || !write->reply().signature().isEmpty()) {
            finishSelection(DeviceFailure::Selection);
            return;
        }
        // Only a snapshot confirms the route. Its signal may arrive before the reply.
        selectionTimeout_.start();
        fetchDevices();
    });
    emit deviceStatusChanged();
    return true;
}

void AudioDeviceClient::finishSelection(DeviceFailure failure)
{
    selectionTimeout_.stop();
    deviceWrite_ = nullptr;
    if (!devicePending() && failure == deviceFailure_)
        return;
    requestedDevice_.clear();
    deviceFailure_ = failure;
    emit deviceStatusChanged();
}

} // namespace HyprShelld
