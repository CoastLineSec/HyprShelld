#include "drive_authorization.h"

#include "application/session_bus_peer.h"

#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QScopeGuard>
#include <QUuid>

#include <sys/socket.h>
#include <unistd.h>

#ifndef HYPRSHELLD_ACCOUNTSD_PATH
#define HYPRSHELLD_ACCOUNTSD_PATH "/usr/bin/hyprshelld-accountsd"
#endif

namespace HyprShelld::Drives {
namespace {
constexpr auto service = "org.hyprshelld.Accounts1";
constexpr auto path = "/org/hyprshelld/Accounts1/Files";
constexpr auto interface = "org.hyprshelld.Accounts.Files1";

QString peer(const QDBusConnection &bus)
{
    if (!bus.interface())
        return {};
    auto owner = bus.interface()->serviceOwner(service).value();
    if (owner.isEmpty()) {
        if (!bus.interface()->startService(service).isValid())
            return {};
        owner = bus.interface()->serviceOwner(service).value();
    }
    return isSessionBusPeer(bus, owner, "hyprshelld-accountsd.service", HYPRSHELLD_ACCOUNTSD_PATH)
        ? owner : QString{};
}

bool sameDrive(const QVariantMap &first, const QVariantMap &second)
{
    for (const auto *key : {"id", "accountId", "generation", "adapter", "provider"})
        if (first.value(key).toString().isEmpty() || first.value(key) != second.value(key))
            return false;
    return true;
}
}

QVariantList authorized(QString *error)
{
    if (error)
        *error = QObject::tr("Could not confirm drive access. Check Online Accounts.");
    const auto bus = QDBusConnection::sessionBus();
    const auto owner = peer(bus);
    if (owner.isEmpty())
        return {};
    const auto call = QDBusMessage::createMethodCall(owner, path, interface, "List");
    const QDBusReply<QByteArray> reply = bus.call(call, QDBus::Block, 5000);
    if (!reply.isValid() || reply.value().size() > 256 * 1024)
        return {};
    const auto data = QJsonDocument::fromJson(reply.value());
    if (!data.isArray() || data.array().size() > 32)
        return {};
    QVariantList result;
    for (auto row : data.array()) {
        const auto map = row.toObject().toVariantMap();
        if (map.size() != 6 || !sameDrive(map, map) || map.value("name").toString().isEmpty())
            return {};
        for (const auto *key : {"id", "accountId", "generation"})
            if (QUuid(map.value(key).toString()).isNull())
                return {};
        result.append(map);
    }
    if (error)
        error->clear();
    return result;
}

bool current(const QVariantMap &drive)
{
    for (const auto &item : authorized())
        if (sameDrive(item.toMap(), drive))
            return true;
    return false;
}

std::optional<Access> acquire(const QVariantMap &drive, const QString &operation, QString *error)
{
    if (error)
        *error = QObject::tr("Drive access changed or is unavailable. Check Online Accounts and unlock the keyring.");
    const auto bus = QDBusConnection::sessionBus();
    const auto owner = peer(bus);
    if (owner.isEmpty() || !current(drive))
        return {};

    // Pass only the writing endpoint to Accountsd. The bus never carries
    // a credential or a descriptor capable of reading this reply.
    int pair[2];
    if (::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) != 0)
        return {};
    const auto close = qScopeGuard([&] { ::close(pair[0]); ::close(pair[1]); });
    if (::shutdown(pair[1], SHUT_RD) != 0 || ::shutdown(pair[0], SHUT_WR) != 0)
        return {};
    auto call = QDBusMessage::createMethodCall(owner, path, interface, "Acquire");
    call << drive.value("id").toString() << drive.value("generation").toString()
         << operation << QVariant::fromValue(QDBusUnixFileDescriptor(pair[1]));
    const QDBusReply<bool> reply = bus.call(call, QDBus::Block, 60000);
    if (!reply.isValid() || !reply.value())
        return {};
    QByteArray packet(65536, Qt::Uninitialized);
    const auto clear = qScopeGuard([&] { packet.fill('\0'); });
    const auto size = ::recv(pair[0], packet.data(), packet.size(), MSG_DONTWAIT | MSG_TRUNC);
    if (size <= 0 || size > packet.size())
        return {};
    // Metadata ends at the first NUL. The remaining bytes are the credential.
    const auto body = QByteArrayView(packet).first(size);
    const auto split = body.indexOf('\0');
    if (split <= 0 || split == size - 1)
        return {};
    const auto metadata = QJsonDocument::fromJson(body.first(split).toByteArray()).object();
    if (metadata.value("generation").toString() != drive.value("generation").toString()
        || metadata.value("operation").toString() != operation)
        return {};
    Access result;
    result.root = QUrl(metadata.value("root").toString(), QUrl::StrictMode);
    result.login = metadata.value("login").toString();
    result.resourceId = metadata.value("resourceId").toString();
    if (!result.root.isValid() || result.root.scheme() != "https" || result.root.host().isEmpty()
        || !result.root.userInfo().isEmpty() || result.root.hasFragment() || result.root.hasQuery()
        || !current(drive))
        return {};
    result.secret = body.sliced(split + 1).toByteArray();
    if (error)
        error->clear();
    return result;
}

} // namespace HyprShelld::Drives
