#include "networkd_links.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QFileInfo>
#include <QFile>
#include <algorithm>
#include <limits>
#include <linux/rtnetlink.h>
#include <sys/socket.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.freedesktop.network1");
const QString rootPath = QStringLiteral("/org/freedesktop/network1");
const QString manager = service + QStringLiteral(".Manager");
const QString link = service + QStringLiteral(".Link");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString state = QStringLiteral("OperationalState");
const char *updateSlot = SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage));

QDBusMessage query(const QString &owner, const QString &path, const QString &interface, const QString &method)
{
    auto call = QDBusMessage::createMethodCall(owner, path, interface, method);
    call.setAutoStartService(false);
    return call;
}

int linkRank(const QString &operationalState)
{
    if (operationalState == u"routable") return 3;
    if (operationalState == u"degraded") return 2;
    if (operationalState == u"carrier" || operationalState == u"enslaved") return 1;
    if (operationalState == u"off" || operationalState == u"no-carrier" || operationalState == u"dormant"
        || operationalState == u"degraded-carrier" || operationalState == u"missing") return 0;
    return -1;
}

struct LinkScan {
    int pending = 0;
    bool incomplete = false;
    QVariantList wired;
    int bestRank = 0;
    int bestIndex = std::numeric_limits<int>::max();
    QString kind;
    QString name;
};

QByteArray attribute(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.read(32).trimmed() : QByteArray{};
}
}

NetworkdLinks::NetworkdLinks(const QDBusConnection &bus, QObject *parent, QString sysfs, bool collectWired)
    : QObject(parent), bus_(bus), sysfs_(std::move(sysfs)), collectWired_(collectWired)
{
    timer_.setSingleShot(true);
    timer_.setInterval(25);
    connect(&timer_, &QTimer::timeout, this, &NetworkdLinks::refresh);
    auto *watcher = new QDBusServiceWatcher(service, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) { setOwner(owner); });
    if (auto *interface = bus_.interface()) setOwner(interface->serviceOwner(service).value());
}

NetworkdLinks::~NetworkdLinks()
{
    linkEvents_.reset();
    if (linkSocket_ >= 0) close(linkSocket_);
}

void NetworkdLinks::setOwner(const QString &owner)
{
    if (owner == owner_) return;
    ++generation_;
    timer_.stop();
    if (!owner_.isEmpty()) {
        bus_.disconnect(owner_, {}, properties, QStringLiteral("PropertiesChanged"), {link},
                        QStringLiteral("sa{sv}as"), this, updateSlot);
        linkEvents_.reset();
        if (linkSocket_ >= 0) close(linkSocket_);
        linkSocket_ = -1;
    }
    owner_ = owner;
    publish(QStringLiteral("unavailable"));
    if (owner_.isEmpty()) return;
    bus_.connect(owner_, {}, properties, QStringLiteral("PropertiesChanged"), {link},
                 QStringLiteral("sa{sv}as"), this, updateSlot);
    watchLinkEvents();
    schedule();
}

void NetworkdLinks::watchLinkEvents()
{
    // network1 has no link-inventory signal. Observe kernel link changes only,
    // so removing one of two equally routable interfaces also updates the bar.
    linkSocket_ = socket(AF_NETLINK, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_ROUTE);
    if (linkSocket_ < 0) return;
    sockaddr_nl address{};
    address.nl_family = AF_NETLINK;
    address.nl_groups = RTMGRP_LINK;
    if (bind(linkSocket_, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) < 0) {
        close(linkSocket_);
        linkSocket_ = -1;
        return;
    }
    linkEvents_ = std::make_unique<QSocketNotifier>(linkSocket_, QSocketNotifier::Read);
    connect(linkEvents_.get(), &QSocketNotifier::activated, this, [this] {
        char ignored;
        while (recv(linkSocket_, &ignored, 1, MSG_DONTWAIT | MSG_TRUNC) > 0) {}
        schedule();
    });
}

void NetworkdLinks::propertiesChanged(const QString &, const QVariantMap &values,
                                      const QStringList &invalidated, const QDBusMessage &message)
{
    if (message.service() == owner_ && (collectWired_ || values.contains(state) || invalidated.contains(state)))
        schedule();
}

void NetworkdLinks::schedule()
{
    ++generation_;
    if (!timer_.isActive()) timer_.start();
}

QString NetworkdLinks::deviceKind(int index, const QString &name) const
{
    if (index <= 0 || name.isEmpty() || name == u"." || name == u".." || name.contains(u'/')) return {};
    const QString base = sysfs_ + u'/' + name + u'/';
    // Wi-Fi and Ethernet share ARPHRD_ETHER. Virtual bridges, veths and
    // tunnels have no backing device. Verify the index against a rename.
    if (!QFileInfo(base + u"device").isDir() || attribute(base + u"type") != "1"
        || attribute(base + u"ifindex") != QByteArray::number(index)) return {};
    return QFileInfo(base + u"phy80211").exists() || QFileInfo(base + u"wireless").isDir()
        ? QStringLiteral("wifi") : QStringLiteral("ethernet");
}

bool NetworkdLinks::matchesWiredDevice(int index, const QString &name) const
{
    return deviceKind(index, name) == u"ethernet";
}

void NetworkdLinks::refresh()
{
    const auto revision = generation_;
    auto *list = new QDBusPendingCallWatcher(bus_.asyncCall(query(owner_, rootPath, manager, QStringLiteral("ListLinks")), 3000), this);
    connect(list, &QDBusPendingCallWatcher::finished, this, [this, revision, list] {
        const auto reply = list->reply();
        list->deleteLater();
        if (revision != generation_) return;
        if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != u"a(iso)"
            || !QFileInfo(sysfs_).isDir()) {
            publish(QStringLiteral("unavailable"));
            return;
        }
        auto scan = std::make_shared<LinkScan>();
        const auto links = reply.arguments().first().value<QDBusArgument>();
        links.beginArray();
        while (!links.atEnd()) {
            int index = 0;
            QString name;
            QDBusObjectPath path;
            links.beginStructure();
            links >> index >> name >> path;
            links.endStructure();
            const QString kind = deviceKind(index, name);
            if (kind.isEmpty()) continue;
            const bool wiredDetails = collectWired_ && kind == u"ethernet";
            auto get = query(owner_, path.path(), properties, wiredDetails ? QStringLiteral("GetAll") : QStringLiteral("Get"));
            get << link;
            if (!wiredDetails) get << state;
            ++scan->pending;
            auto *read = new QDBusPendingCallWatcher(bus_.asyncCall(get, 3000), this);
            connect(read, &QDBusPendingCallWatcher::finished, this, [this, revision, scan, read, index, kind, name, wiredDetails] {
                const auto reply = read->reply();
                read->deleteLater();
                if (revision != generation_) return;
                QString operational;
                if (wiredDetails && reply.signature() == u"a{sv}") {
                    const auto props = qdbus_cast<QVariantMap>(reply.arguments().front());
                    operational = props.value("OperationalState").toString();
                    const auto admin = props.value("AdministrativeState").toString();
                    const auto flags = attribute(sysfs_ + u'/' + name + "/flags");
                    bool ok = false;
                    const bool up = (flags.toUInt(&ok, 0) & 1U) != 0;
                    if ((admin == u"configured" || admin == u"configuring" || admin == u"failed") && ok) {
                        scan->wired << QVariantMap{{"id", QString::number(index)}, {"name", name},
                            {"connected", up}, {"canConnect", true}, {"state", operational}};
                    }
                } else if (!wiredDetails && reply.signature() == u"v") {
                    operational = reply.arguments().front().value<QDBusVariant>().variant().toString();
                }
                const int rank = linkRank(operational);
                if (rank < 0) scan->incomplete = true;
                if (rank > 0 && (rank > scan->bestRank || (rank == scan->bestRank && index < scan->bestIndex))) {
                    scan->bestRank = rank;
                    scan->bestIndex = index;
                    scan->kind = kind;
                    scan->name = name;
                }
                if (--scan->pending == 0)
                    publish(scan->bestRank ? scan->kind : scan->incomplete ? QStringLiteral("unavailable")
                                                                          : QStringLiteral("disconnected"), scan->name, scan->wired);
            });
        }
        links.endArray();
        if (!scan->pending) publish(QStringLiteral("disconnected"));
    });
}

void NetworkdLinks::publish(const QString &kind, const QString &name, const QVariantList &wired)
{
    auto list = wired;
    std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString() < b.toMap().value("name").toString();
    });
    if (kind == kind_ && name == name_ && wired_ == list) return;
    wired_ = std::move(list);
    kind_ = kind;
    name_ = name;
    emit changed();
}
} // namespace HyprShelld
