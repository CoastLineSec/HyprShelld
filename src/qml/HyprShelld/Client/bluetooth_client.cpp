#include "bluetooth_client.h"
#include "config/bluetooth_adapter.h"

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusPendingReply>

#include <algorithm>
#include <utility>

namespace HyprShelld {
namespace {
const QString bluez = QStringLiteral("org.bluez");
const QString adapter = QStringLiteral("org.bluez.Adapter1");
const QString manager = QStringLiteral("org.freedesktop.DBus.ObjectManager");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString root = QStringLiteral("/");
const QStringList fields{"Address", "Alias", "Name", "Powered", "PowerState"};
using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;

QVariantMap rowFor(const QVariantMap &values)
{
    const auto address = values.value("Address").toString().toUpper();
    if (!isBluetoothAdapterAddress(address))
        return {};
    QString name = values.value("Alias").toString().trimmed();
    if (name.isEmpty()) name = values.value("Name").toString().trimmed();
    const auto power = values.value("Powered");
    const bool known = power.metaType() == QMetaType::fromType<bool>();
    return {{"address", address}, {"name", name.isEmpty() ? address : name},
            {"powered", known && power.toBool()}, {"powerKnown", known},
            {"blocked", values.value("PowerState").toString() == u"off-blocked"}};
}
}

BluetoothClient::BluetoothClient(QObject *parent) : BluetoothClient(QDBusConnection::systemBus(), parent) {}

BluetoothClient::BluetoothClient(QDBusConnection bus, QObject *parent) : QObject(parent), bus_(std::move(bus))
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    watcher_.setConnection(bus_);
    watcher_.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        if (active_) useOwner(owner);
    });
    retry_.setSingleShot(true);
    retry_.setInterval(3000);
    connect(&retry_, &QTimer::timeout, this, &BluetoothClient::refresh);
}

void BluetoothClient::setActive(bool active)
{
    if (active == active_) return;
    active_ = active;
    const auto watchSignal = [this, active](const QString &path, const QString &interface, const QString &member,
                                            const QStringList &arguments, const QString &signature, const char *slot) {
        if (active) bus_.connect(bluez, path, interface, member, arguments, signature, this, slot);
        else bus_.disconnect(bluez, path, interface, member, arguments, signature, this, slot);
    };
    watchSignal(root, manager, "InterfacesAdded", {}, "oa{sa{sv}}", SLOT(interfacesChanged(QDBusMessage)));
    watchSignal(root, manager, "InterfacesRemoved", {}, "oas", SLOT(interfacesChanged(QDBusMessage)));
    watchSignal({}, properties, "PropertiesChanged", {adapter}, "sa{sv}as",
                SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage)));
    if (active) {
        watcher_.addWatchedService(bluez);
        lookingUp_ = true;
        auto message = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                       "org.freedesktop.DBus", "GetNameOwner");
        message << bluez;
        auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(message, 3000), this);
        connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, generation = generation_] {
            watch->deleteLater();
            if (generation != generation_) return;
            QDBusPendingReply<QString> reply = *watch;
            useOwner(reply.isError() ? QString{} : reply.value());
        });
        emit changed();
    } else {
        watcher_.removeWatchedService(bluez);
        useOwner({});
    }
    emit activeChanged();
}

void BluetoothClient::useOwner(const QString &owner)
{
    ++generation_;
    const bool interrupted = busy();
    inventoryFailed_ = false;
    owner_ = owner;
    lookingUp_ = reading_ = refreshPending_ = false;
    retry_.stop();
    byPath_.clear();
    if (active_ && interrupted)
        finishRequest(tr("Bluetooth restarted before the power change was confirmed."));
    else if (!active_ || owner_.isEmpty())
        finishRequest({});
    if (available()) refresh();
    else emit changed();
}

void BluetoothClient::refresh()
{
    if (!available()) return;
    if (reading_) {
        refreshPending_ = true;
        return;
    }
    retry_.stop();
    reading_ = true;
    auto message = QDBusMessage::createMethodCall(owner_, root, manager, "GetManagedObjects");
    message.setAutoStartService(false);
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(message, 5000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, generation = generation_] {
        watch->deleteLater();
        if (generation != generation_) return;
        reading_ = false;
        // Signals and completed writes may overlap an older ObjectManager reply.
        if (std::exchange(refreshPending_, false)) {
            refresh();
            return;
        }
        const QDBusPendingReply<Objects> reply = *watch;
        byPath_.clear();
        inventoryFailed_ = reply.isError();
        if (inventoryFailed_) {
            if (busy()) finishRequest(tr("Could not confirm the Bluetooth power state."));
            const auto reason = reply.error().type();
            if (reason == QDBusError::UnknownObject || reason == QDBusError::UnknownMethod
                || reason == QDBusError::NoReply || reason == QDBusError::Timeout || reason == QDBusError::TimedOut)
                retry_.start();
        } else {
            const auto objects = reply.value();
            for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
                const auto entry = it->constFind(adapter);
                if (entry == it->cend()) continue;
                const auto row = rowFor(entry.value());
                if (!row.isEmpty()) byPath_.insert(it.key().path(), row);
            }
            if (busy() && pathFor(targetAddress_) != targetPath_) {
                finishRequest(tr("The selected Bluetooth adapter is no longer available."));
            } else if (confirming_) {
                const auto &row = byPath_.value(targetPath_);
                const bool confirmed = row.value("powerKnown").toBool() && row.value("powered").toBool() == requestedPower_;
                finishRequest(confirmed ? QString{} : tr("Bluetooth did not confirm the requested power state."));
            }
        }
        emit changed();
    });
    emit changed();
}

void BluetoothClient::interfacesChanged(const QDBusMessage &message)
{
    if (message.service() != owner_) return;
    const auto args = message.arguments();
    const bool removed = message.member() == u"InterfacesRemoved";
    if (removed) {
        if (message.signature() != u"oas" || !args[1].toStringList().contains(adapter)) return;
    } else if (message.signature() != u"oa{sa{sv}}" || !qdbus_cast<Interfaces>(args[1]).contains(adapter)) {
        return;
    }
    const auto path = args.first().value<QDBusObjectPath>().path();
    if (removed) {
        byPath_.remove(path);
        if (path == targetPath_) finishRequest(tr("The selected Bluetooth adapter was removed."));
    }
    refresh();
}

void BluetoothClient::propertiesChanged(const QString &, const QVariantMap &changed,
                                       const QStringList &invalidated, const QDBusMessage &message)
{
    if (message.service() != owner_) return;
    for (const auto &field : fields) {
        if (changed.contains(field) || invalidated.contains(field)) {
            refresh();
            return;
        }
    }
}

QVariantList BluetoothClient::adapters() const
{
    QVariantList rows;
    for (const auto &row : byPath_) rows.append(row);
    std::sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("address").toString() < b.toMap().value("address").toString();
    });
    return rows;
}

QString BluetoothClient::pathFor(const QString &address) const
{
    QString path;
    for (auto it = byPath_.cbegin(); it != byPath_.cend(); ++it) {
        if (it->value("address") == address) {
            if (!path.isEmpty()) return {};
            path = it.key();
        }
    }
    return path;
}

void BluetoothClient::finishRequest(const QString &error)
{
    ++operation_;
    confirming_ = false;
    targetPath_.clear();
    targetAddress_.clear();
    error_ = error;
}

bool BluetoothClient::setPowered(const QString &address, bool powered)
{
    if (!available() || loading() || busy()) return false;
    const auto path = pathFor(address);
    const auto row = byPath_.value(path);
    if (path.isEmpty() || !row.value("powerKnown").toBool() || row.value("powered").toBool() == powered)
        return false;
    if (powered && row.value("blocked").toBool()) {
        error_ = tr("Bluetooth is blocked. Check the hardware switch or airplane mode.");
        emit changed();
        return false;
    }
    error_.clear();
    targetAddress_ = address;
    targetPath_ = path;
    requestedPower_ = powered;
    auto message = QDBusMessage::createMethodCall(owner_, path, properties, "Set");
    message << adapter << QStringLiteral("Powered") << QVariant::fromValue(QDBusVariant(powered));
    message.setAutoStartService(false);
    message.setInteractiveAuthorizationAllowed(true);
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(message, 120000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, operation = ++operation_] {
        watch->deleteLater();
        if (operation != operation_) return;
        const QDBusPendingReply<> reply = *watch;
        if (reply.isError()) {
            const auto reason = reply.error().name();
            if (reply.error().type() == QDBusError::AccessDenied || reason.endsWith(u".NotAuthorized")
                || reason.endsWith(u".InteractiveAuthorizationRequired"))
                finishRequest(tr("Permission to change Bluetooth power was denied."));
            else if (reason.endsWith(u".Blocked"))
                finishRequest(tr("Bluetooth is blocked. Check the hardware switch or airplane mode."));
            else
                finishRequest(tr("Could not change Bluetooth power. Check the adapter and airplane mode."));
        } else {
            confirming_ = true;
        }
        refresh();
    });
    emit changed();
    return true;
}

} // namespace HyprShelld
