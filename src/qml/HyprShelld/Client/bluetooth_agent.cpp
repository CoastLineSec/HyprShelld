#include "bluetooth_agent.h"

#include <QDBusPendingReply>
#include <QRegularExpression>
#include <QUuid>

#include <utility>

namespace HyprShelld {
namespace {
const QString rejected = QStringLiteral("org.bluez.Error.Rejected");
const QRegularExpression validPin(QStringLiteral(R"(\A[A-Za-z0-9]{1,16}\z)"));
const QRegularExpression validPasskey(QStringLiteral(R"(\A[0-9]{1,6}\z)"));

QDBusMessage managerCall(const QString &owner, const QString &method, const QString &agentPath)
{
    auto call = QDBusMessage::createMethodCall(owner, "/org/bluez", "org.bluez.AgentManager1", method);
    call.setAutoStartService(false);
    call << QDBusObjectPath(agentPath);
    return call;
}

QString displayCode(uint passkey)
{
    return passkey <= 999999 ? QString::number(passkey).rightJustified(6, u'0') : QString{};
}
}

BluetoothAgent::BluetoothAgent(QDBusConnection bus, QObject *parent) : QObject(parent), bus_(std::move(bus)) {}

BluetoothAgent::~BluetoothAgent()
{
    blockSignals(true);
    stop();
}

void BluetoothAgent::start(const QString &owner, const QString &devicePath)
{
    stop();
    const auto path = "/org/hyprshelld/BluetoothAgent/a" + QUuid::createUuid().toString(QUuid::Id128);
    if (!owner.startsWith(u':') || devicePath.isEmpty()
        || !bus_.registerObject(path, this, QDBusConnection::ExportScriptableSlots)) {
        emit failed(tr("Could not prepare Bluetooth pairing."));
        return;
    }
    owner_ = owner;
    devicePath_ = devicePath;
    agentPath_ = path;
    auto call = managerCall(owner, "RegisterAgent", path);
    call << QStringLiteral("KeyboardDisplay");
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(call, 5000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, path] {
        watch->deleteLater();
        if (path != agentPath_) return;
        const QDBusPendingReply<> reply = *watch;
        if (reply.isError()) {
            const auto error = reply.error().type();
            closeAgent(error == QDBusError::NoReply || error == QDBusError::Timeout || error == QDBusError::TimedOut);
            emit failed(tr("Bluetooth could not start pairing. Try again."));
            return;
        }
        registered_ = true;
        emit ready();
    });
}

void BluetoothAgent::stop()
{
    closeAgent(true);
}

void BluetoothAgent::closeAgent(bool unregister)
{
    if (agentPath_.isEmpty()) return;
    registered_ = false;
    bus_.unregisterObject(agentPath_);
    // The same connection orders cleanup after a still-pending registration.
    // Each attempt has its own path, so a late cleanup cannot remove a retry.
    if (unregister) bus_.asyncCall(managerCall(owner_, "UnregisterAgent", agentPath_), 5000);
    agentPath_.clear();
    owner_.clear();
    devicePath_.clear();
    clearPrompt();
}

bool BluetoothAgent::fromBluez() const
{
    if (!calledFromDBus()) return false;
    if (registered_ && message().service() == owner_ && message().path() == agentPath_) return true;
    sendErrorReply(rejected, "Unexpected pairing request");
    return false;
}

void BluetoothAgent::clearPrompt()
{
    if (prompt_.isEmpty()) return;
    if (pending_.type() == QDBusMessage::MethodCallMessage)
        bus_.send(pending_.createErrorReply("org.bluez.Error.Canceled", "Pairing canceled"));
    pending_ = {};
    prompt_.clear();
    code_.clear();
    emit changed();
}

void BluetoothAgent::Release()
{
    if (!fromBluez()) return;
    closeAgent(false);
    emit failed(tr("Bluetooth ended the pairing request."));
}

void BluetoothAgent::Cancel()
{
    // BlueZ also calls Cancel when a keyboard no longer needs to show its code.
    if (fromBluez()) clearPrompt();
}

void BluetoothAgent::request(const QDBusObjectPath &device, const QString &kind, const QString &code)
{
    if (!fromBluez()) return;
    const bool display = kind == u"displayPin" || kind == u"displayPasskey";
    if (device.path() != devicePath_ || pending_.type() == QDBusMessage::MethodCallMessage
        || ((display || kind == u"confirm") && code.isEmpty()) || (!display && !message().isReplyRequired())) {
        sendErrorReply(rejected, "Unexpected pairing request");
        return;
    }
    if (!display) {
        setDelayedReply(true);
        pending_ = message();
    }
    prompt_ = kind;
    code_ = code;
    emit changed();
}

QString BluetoothAgent::RequestPinCode(const QDBusObjectPath &device)
{
    request(device, "pin");
    return {};
}

uint BluetoothAgent::RequestPasskey(const QDBusObjectPath &device)
{
    request(device, "passkey");
    return 0;
}

void BluetoothAgent::RequestConfirmation(const QDBusObjectPath &device, uint passkey)
{
    request(device, "confirm", displayCode(passkey));
}

void BluetoothAgent::RequestAuthorization(const QDBusObjectPath &device)
{
    request(device, "authorize");
}

void BluetoothAgent::DisplayPinCode(const QDBusObjectPath &device, const QString &pin)
{
    request(device, "displayPin", validPin.match(pin).hasMatch() ? pin : QString{});
}

void BluetoothAgent::DisplayPasskey(const QDBusObjectPath &device, uint passkey, ushort)
{
    request(device, "displayPasskey", displayCode(passkey));
}

void BluetoothAgent::AuthorizeService(const QDBusObjectPath &, const QString &)
{
    if (fromBluez()) sendErrorReply(rejected, "Service authorization is outside this pairing request");
}

bool BluetoothAgent::respond(bool accept, const QString &value)
{
    if (pending_.type() != QDBusMessage::MethodCallMessage) return false;
    QVariantList args;
    if (accept && prompt_ == u"pin") {
        if (!validPin.match(value).hasMatch()) return false;
        args << value;
    } else if (accept && prompt_ == u"passkey") {
        if (!validPasskey.match(value).hasMatch()) return false;
        args << value.toUInt();
    }
    const auto reply = accept ? pending_.createReply(args) : pending_.createErrorReply(rejected, "Pairing rejected");
    pending_ = {};
    const bool sent = bus_.send(reply);
    clearPrompt();
    if (!sent) emit failed(tr("Could not send the pairing response."));
    return sent;
}

} // namespace HyprShelld
