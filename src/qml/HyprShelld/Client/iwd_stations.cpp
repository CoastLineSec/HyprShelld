#include "iwd_stations.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>

namespace HyprShelld {
namespace {
const QString iwd = QStringLiteral("net.connman.iwd");
const QString station = iwd + QStringLiteral(".Station");
const QString objectManager = QStringLiteral("org.freedesktop.DBus.ObjectManager");
const QString root = QStringLiteral("/");

// Skip the property dictionaries. Only station paths are needed from the inventory.
bool hasStation(const QDBusArgument &interfaces)
{
    bool found = false;
    interfaces.beginMap();
    while (!interfaces.atEnd()) {
        interfaces.beginMapEntry();
        QString name;
        interfaces >> name;
        interfaces.asVariant();
        found |= name == station;
        interfaces.endMapEntry();
    }
    interfaces.endMap();
    return found;
}
} // namespace

IwdStations::IwdStations(const QDBusConnection &bus, QObject *parent) : QObject(parent), bus_(bus)
{
    auto *watcher = new QDBusServiceWatcher(iwd, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { setOwner(owner); });
    if (auto *interface = bus_.interface()) setOwner(interface->serviceOwner(iwd).value());
}

void IwdStations::setOwner(const QString &owner)
{
    if (owner == owner_) return;
    if (!owner_.isEmpty()) {
        bus_.disconnect(owner_, root, objectManager, "InterfacesAdded", this, SLOT(added(QDBusMessage)));
        bus_.disconnect(owner_, root, objectManager, "InterfacesRemoved", this, SLOT(removed(QDBusMessage)));
    }
    owner_ = owner;
    ++generation_;
    available_ = false;
    discovering_ = false;
    paths_.clear();
    duringDiscovery_.clear();
    emit changed();
    if (owner_.isEmpty()) return;
    if (!bus_.connect(owner_, root, objectManager, "InterfacesAdded", this, SLOT(added(QDBusMessage)))
        || !bus_.connect(owner_, root, objectManager, "InterfacesRemoved", this, SLOT(removed(QDBusMessage)))) return;
    discovering_ = true;
    auto call = QDBusMessage::createMethodCall(owner_, root, objectManager, "GetManagedObjects");
    call.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation = generation_] {
        const auto reply = watcher->reply();
        watcher->deleteLater();
        if (generation != generation_) return;
        discovering_ = false;
        if (reply.type() == QDBusMessage::ReplyMessage && reply.signature() == u"a{oa{sa{sv}}}") {
            const auto objects = reply.arguments().first().value<QDBusArgument>();
            objects.beginMap();
            while (!objects.atEnd()) {
                objects.beginMapEntry();
                QDBusObjectPath path;
                objects >> path;
                if (hasStation(objects)) paths_.append(path.path());
                objects.endMapEntry();
            }
            objects.endMap();
            for (auto it = duringDiscovery_.cbegin(); it != duringDiscovery_.cend(); ++it) {
                paths_.removeAll(it.key());
                if (it.value()) paths_.append(it.key());
            }
            paths_.sort();
            available_ = true;
        }
        duringDiscovery_.clear();
        emit changed();
    });
}

void IwdStations::added(const QDBusMessage &message)
{
    if (message.service() != owner_ || message.signature() != u"oa{sa{sv}}") return;
    const auto args = message.arguments();
    if (hasStation(args[1].value<QDBusArgument>())) updateStation(args[0].value<QDBusObjectPath>().path(), true);
}

void IwdStations::removed(const QDBusMessage &message)
{
    if (message.service() != owner_ || message.signature() != u"oas") return;
    const auto args = message.arguments();
    if (args[1].toStringList().contains(station)) updateStation(args[0].value<QDBusObjectPath>().path(), false);
}

void IwdStations::updateStation(const QString &path, bool present)
{
    if (discovering_) {
        duringDiscovery_.insert(path, present);
        return;
    }
    if (!available_ || paths_.contains(path) == present) return;
    if (present) {
        paths_.append(path);
        paths_.sort();
    } else {
        paths_.removeAll(path);
    }
    emit changed();
}

} // namespace HyprShelld
