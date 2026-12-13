#include "bluetooth_client.h"
#include "bluetooth_agent.h"

#include <QCoreApplication>
#include <QDBusPendingReply>
#include <QPointer>
#include <QSignalBlocker>

namespace HyprShelld {
namespace {
QDBusMessage bluezCall(const QString &owner, const QString &path, const QString &interface, const QString &method)
{
    auto message = QDBusMessage::createMethodCall(owner, path, interface, method);
    message.setAutoStartService(false);
    return message;
}

bool denied(const QDBusError &error)
{
    return error.type() == QDBusError::AccessDenied || error.name().endsWith(u".NotAuthorized")
        || error.name().endsWith(u".InteractiveAuthorizationRequired");
}
}

void BluetoothClient::initializeDiscovery()
{
    scanTimer_.setInterval(30000);
    scanTimer_.setTimerType(Qt::PreciseTimer);
    connect(&scanTimer_, &QTimer::timeout, this, &BluetoothClient::stopDiscovery);
    pairingTimer_.setSingleShot(true);
    connect(&pairingTimer_, &QTimer::timeout, this, [this] {
        endPairing(pairing_ == Pairing::Confirming ? tr("Bluetooth did not confirm the pairing.")
                                                   : tr("Pairing timed out. Try again."));
        refresh();
    });
    agent_ = new BluetoothAgent(bus_, this);
    connect(agent_, &BluetoothAgent::ready, this, &BluetoothClient::requestPairing);
    connect(agent_, &BluetoothAgent::changed, this, &BluetoothClient::changed);
    connect(agent_, &BluetoothAgent::failed, this, [this](const QString &message) {
        endPairing(message);
        emit changed();
    });
}

QString BluetoothClient::pairingPrompt() const { return agent_->prompt(); }
QString BluetoothClient::pairingCode() const { return agent_->code(); }

bool BluetoothClient::startDiscovery(const QString &adapterAddress)
{
    if (!available() || loading() || busy() || !pendingDevicePath_.isEmpty() || scanning()
        || pairing_ != Pairing::Idle || adapterAddress.isEmpty() || adapterAddress != deviceAdapter_) return false;
    const auto path = pathFor(adapterAddress);
    const auto radio = byPath_.value(path);
    if (path.isEmpty() || !radio.value("powered").toBool() || radio.value("blocked").toBool()) return false;

    discoveryPath_ = path;
    discoveryError_.clear();
    seenDuringScan_.clear();
    nearbyByPath_.clear();
    scanTimer_.start();
    auto call = bluezCall(owner_, path, "org.bluez.Adapter1", "StartDiscovery");
    call.setInteractiveAuthorizationAllowed(true);
    // BlueZ rejects StopDiscovery while StartDiscovery is pending. Keep the
    // reply alive past page destruction so even a late acquisition is released.
    startingScan_ = true;
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 10000), QCoreApplication::instance());
    connect(watch, &QDBusPendingCallWatcher::finished, watch,
            [client = QPointer(this), bus = bus_, owner = owner_, path, watch] {
        watch->deleteLater();
        const QDBusPendingReply<> reply = *watch;
        const auto error = reply.error();
        const bool timedOut = error.type() == QDBusError::NoReply || error.type() == QDBusError::Timeout
            || error.type() == QDBusError::TimedOut;
        if (timedOut || (!reply.isError() && (!client || !client->scanning())))
            bus.asyncCall(bluezCall(owner, path, "org.bluez.Adapter1", "StopDiscovery"), 5000);
        if (!client) return;
        client->startingScan_ = false;
        if (client->scanning() && !reply.isError()) {
            client->refresh();
            return;
        }
        if (client->scanning()) {
            client->scanTimer_.stop();
            client->seenDuringScan_.clear();
            client->nearbyByPath_.clear();
            client->discoveryError_ = denied(error) ? tr("Permission to search for devices was denied.")
                                                    : tr("Could not start the Bluetooth scan. Try again.");
        }
        emit client->changed();
    });
    emit changed();
    return true;
}

void BluetoothClient::releaseScan()
{
    if (!scanning()) return;
    scanTimer_.stop();
    seenDuringScan_.clear();
    if (startingScan_) return;
    // BlueZ tracks discovery sessions by sender. Release only our own request,
    // even if another application keeps the adapter's Discovering flag set.
    bus_.asyncCall(bluezCall(owner_, discoveryPath_, "org.bluez.Adapter1", "StopDiscovery"), 5000);
}

void BluetoothClient::stopDiscovery()
{
    if (!scanning()) return;
    releaseScan();
    emit changed();
}

void BluetoothClient::closeDiscovery()
{
    if (!discoveryOpen()) return;
    resetDiscovery();
    emit changed();
}

void BluetoothClient::resetDiscovery()
{
    releaseScan();
    if (pairing_ != Pairing::Idle) endPairing({});
    nearbyByPath_.clear();
    discoveryPath_.clear();
    discoveryError_.clear();
}

void BluetoothClient::requestPairing()
{
    if (pairing_ != Pairing::Registering) return;
    pairing_ = Pairing::Requested;
    auto call = bluezCall(owner_, pairingPath_, "org.bluez.Device1", "Pair");
    call.setInteractiveAuthorizationAllowed(true);
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 125000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, operation = ++pairingOperation_] {
        watch->deleteLater();
        if (operation != pairingOperation_) return;
        const QDBusPendingReply<> reply = *watch;
        const auto error = reply.error();
        pairing_ = Pairing::Confirming;
        if (!reply.isError() || error.name() == u"org.bluez.Error.AlreadyExists") {
            // Pair can return before the ObjectManager publishes Paired.
            const QSignalBlocker blocker(agent_);
            agent_->stop();
            pairingTimer_.start(5000);
        } else if (denied(error)) {
            endPairing(tr("Permission to pair this device was denied."));
        } else if (error.name().endsWith(u".AuthenticationRejected")) {
            endPairing(tr("Pairing was declined."));
        } else if (error.name().endsWith(u".AuthenticationTimeout")) {
            endPairing(tr("Pairing timed out. Try again."));
        } else if (error.name().endsWith(u".AuthenticationCanceled")) {
            endPairing(tr("Pairing was canceled."));
        } else {
            endPairing(tr("Could not pair. Check that the device is in pairing mode and try again."));
        }
        refresh();
    });
}

bool BluetoothClient::answerPairing(bool accept, const QString &value)
{
    if (pairing_ != Pairing::Requested || !agent_->respond(accept, value)) return false;
    if (!accept) {
        endPairing(tr("Pairing was declined."));
        emit changed();
    }
    return true;
}

void BluetoothClient::endPairing(const QString &error)
{
    ++pairingOperation_;
    pairingTimer_.stop();
    if (pairing_ == Pairing::Requested)
        bus_.asyncCall(bluezCall(owner_, pairingPath_, "org.bluez.Device1", "CancelPairing"), 5000);
    const QSignalBlocker blocker(agent_);
    agent_->stop();
    pairing_ = Pairing::Idle;
    pairingPath_.clear();
    pairingAddress_.clear();
    pairingName_.clear();
    discoveryError_ = error;
}

void BluetoothClient::checkDiscovery()
{
    const auto radio = byPath_.value(discoveryPath_);
    if (pathFor(deviceAdapter_) != discoveryPath_ || !radio.value("powered").toBool() || radio.value("blocked").toBool()) {
        resetDiscovery();
        return;
    }
    if (pairing_ == Pairing::Idle) return;
    // A privacy-enabled peripheral can switch to its identity address on bonding.
    // The BlueZ object on the selected adapter identifies the operation.
    if (devicesByPath_.contains(pairingPath_)) {
        if (pairing_ == Pairing::Confirming || pairing_ == Pairing::Registering) resetDiscovery();
    } else if (nearbyByPath_.value(pairingPath_).value("address") != pairingAddress_) {
        endPairing(tr("The device is no longer available."));
    }
}

} // namespace HyprShelld
