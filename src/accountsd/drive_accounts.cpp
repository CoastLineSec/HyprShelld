#include "drive_accounts.h"

#include "accounts_service.h"
#include "application/session_bus_peer.h"
#include "component/strict_json.h"

#include <QCryptographicHash>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QScopeGuard>
#include <QUuid>
#include <sys/socket.h>
#include <unistd.h>

namespace HyprShelld::Accounts {
namespace {
const QStringList supportedProviders{"nextcloud", "fastmail", "mailbox", "synology", "webdav", "custom", "microsoft", "dropbox", "google"};

QString receipt(const QJsonArray &values)
{
    return QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(values).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}

// A reauthorization may preserve both the account and connection IDs.
// Neither the previous consent nor pending writes may cross this boundary.
QString identity(const AccountSnapshot &snapshot, const ServiceConnection &connection)
{
    if (connection.kind != "files" || connection.grantIds.size() != 1)
        return {};
    const auto *account = findAccount(snapshot, connection.accountId);
    const auto *grant = findGrant(snapshot, connection.grantIds.first());
    if (!account || account->removalPending || !supportedProviders.contains(account->providerId)
        || !grant || grant->accountId != account->id || grant->renewalPending)
        return {};
    if (connection.registered && !connection.registered->resourceId.isEmpty()) {
        return receipt({account->id, account->providerId, account->server, account->identity,
                        connection.id, connection.adapter, grant->id, grant->authType,
                        grant->credential.generation, grant->clientId, connection.registered->resourceId,
                        QJsonArray::fromStringList(grant->grantedScopes)});
    }
    if (!connection.files || connection.adapter != "webdav")
        return {};
    const auto &endpoint = connection.files->endpoint;
    return receipt({account->id, account->providerId, account->server, account->identity,
                    connection.id, connection.adapter, grant->id, grant->authType,
                    grant->credential.generation, endpoint.server, endpoint.loginName});
}

bool privateChannel(const QDBusConnection &bus, const QString &sender, int fd)
{
    if (fd < 0 || !bus.interface())
        return false;
    ucred peer{};
    int type = 0;
    socklen_t len = sizeof(peer), typeSize = sizeof(type);
    return ::getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &typeSize) == 0 && type == SOCK_SEQPACKET
        && ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &len) == 0
        && len == sizeof(peer) && peer.uid == ::geteuid() && peer.pid > 1
        && static_cast<uint>(peer.pid) == bus.interface()->servicePid(sender).value();
}
}

DriveGrants::DriveGrants(const QString &path) : store_(path)
{
    const auto [status, data] = store_.loadDriveGrants();
    if (status != StoreStatus::Ready)
        return;
    if (!data.isEmpty()) {
        const auto result = Components::parseStrictJsonObject(data, {32768, 4});
        if (!result || result.value->size() != 2 || result.value->value("version") != 1
            || !result.value->value("drives").isObject())
            return;
        grants_ = result.value->value("drives").toObject();
        if (grants_.size() > 32)
            return;
        for (auto it = grants_.constBegin(); it != grants_.constEnd(); ++it) {
            const auto row = it.value().toObject();
            const auto binding = row.value("binding").toString();
            if (!validAccountId(it.key()) || row.size() != 3 || binding.size() != 64
                || QByteArray::fromHex(binding.toLatin1()).toHex() != binding.toLatin1()
                || !validAccountId(row.value("generation").toString()) || !row.value("visible").isBool())
                return;
        }
    }
    ready_ = true;
}

QJsonObject DriveGrants::state(const AccountSnapshot &snapshot, const ServiceConnection &connection) const
{
    const auto binding = identity(snapshot, connection);
    if (!ready_ || binding.isEmpty())
        return {};
    const auto row = grants_.value(connection.id).toObject();
    const auto generation = row.value("generation").toString();
    const bool visible = row.value("visible").toBool() && row.value("binding") == binding;
    return {{"revision", receipt({visible ? QString{} : binding, generation, visible})}, {"visible", visible}};
}

QByteArray DriveGrants::status(const AccountSnapshot &snapshot) const
{
    if (!ready_)
        return {};
    QJsonObject drives;
    for (const auto &connection : snapshot.serviceConnections) {
        const auto row = state(snapshot, connection);
        if (!row.isEmpty())
            drives.insert(connection.accountId, row);
    }
    return QJsonDocument(drives).toJson(QJsonDocument::Compact);
}

QByteArray DriveGrants::list(const AccountSnapshot &snapshot) const
{
    if (!ready_)
        return {};
    QJsonArray drives;
    for (const auto &connection : snapshot.serviceConnections) {
        if (!state(snapshot, connection).value("visible").toBool())
            continue;
        const auto &account = *findAccount(snapshot, connection.accountId);
        const auto generation = grants_.value(connection.id).toObject().value("generation");
        drives.append(QJsonObject{{"id", connection.id}, {"accountId", account.id}, {"generation", generation},
                                  {"provider", account.providerId}, {"adapter", connection.adapter},
                                  {"name", account.displayName.isEmpty() ? account.identity : account.displayName}});
    }
    return QJsonDocument(drives).toJson(QJsonDocument::Compact);
}

bool DriveGrants::setVisible(const AccountSnapshot &snapshot, const QString &accountId,
                             const QString &revision, bool enabled)
{
    const auto *connection = findFilesConnection(snapshot, accountId);
    if (!connection || revision.isEmpty() || state(snapshot, *connection).value("revision") != revision)
        return false;
    QJsonObject next;
    for (const auto &item : snapshot.serviceConnections) {
        if (item.kind == "files" && grants_.contains(item.id))
            next.insert(item.id, grants_.value(item.id));
    }
    next.insert(connection->id, QJsonObject{{"binding", identity(snapshot, *connection)},
        {"generation", QUuid::createUuid().toString(QUuid::WithoutBraces)}, {"visible", enabled}});
    return save(next);
}

void DriveGrants::renew(const AccountSnapshot &before, const AccountSnapshot &after, const QString &accountId)
{
    // Only an authenticated refresh of the same grant scope and resource may
    // carry consent across a vault rotation. A fresh sign-in never calls this.
    const auto *old = findFilesConnection(before, accountId);
    const auto *next = findFilesConnection(after, accountId);
    if (!old || !next || old->id != next->id || !old->registered || !next->registered
        || old->registered->resourceId != next->registered->resourceId || old->adapter != next->adapter
        || !state(before, *old).value("visible").toBool() || identity(after, *next).isEmpty())
        return;
    const auto &oldGrant = *findGrant(before, old->grantIds.first());
    const auto &newGrant = *findGrant(after, next->grantIds.first());
    const auto &oldAccount = *findAccount(before, accountId);
    const auto &newAccount = *findAccount(after, accountId);
    if (oldGrant.clientId != newGrant.clientId || oldGrant.grantedScopes != newGrant.grantedScopes
        || oldAccount.providerId != newAccount.providerId || oldAccount.identity != newAccount.identity
        || oldAccount.server != newAccount.server)
        return;
    auto rows = grants_;
    auto row = rows.value(next->id).toObject();
    row.insert("binding", identity(after, *next));
    rows.insert(next->id, row);
    save(rows);
}

bool DriveGrants::save(const QJsonObject &next)
{
    const auto data = QJsonDocument(QJsonObject{{"version", 1}, {"drives", next}}).toJson(QJsonDocument::Compact);
    if (store_.saveDriveGrants(data) != StoreStatus::Ready) {
        // A rename may have succeeded before directory synchronization failed.
        ready_ = false;
        return false;
    }
    grants_ = next;
    return true;
}

bool DriveGrants::permits(const AccountSnapshot &snapshot, const QString &id,
                           const QString &generation, const QString &operation) const
{
    static const QStringList allowed{"list", "download", "upload", "rename", "move", "copy", "delete", "mkdir"};
    const auto *connection = findServiceConnection(snapshot, id);
    return connection && allowed.contains(operation) && validAccountId(generation)
        && grants_.value(id).toObject().value("generation") == generation
        && state(snapshot, *connection).value("visible").toBool();
}

DriveAccountsService::DriveAccountsService(QDBusConnection bus, const QString &path, AccountsService &accounts)
    : bus_(std::move(bus)), accounts_(accounts), grants_(path),
      last_(grants_.status(accounts_.credentialLeaseSnapshot()))
{
    connect(&accounts_, &AccountsService::SnapshotChanged, this, &DriveAccountsService::notify);
    accounts_.setDriveRenewal([self = QPointer<DriveAccountsService>(this)](
            const AccountSnapshot &before, const AccountSnapshot &after, const QString &accountId) {
        if (self) self->grants_.renew(before, after, accountId);
    });
}

void DriveAccountsService::notify()
{
    const auto status = grants_.status(accounts_.credentialLeaseSnapshot());
    if (status != last_) {
        last_ = status;
        emit Changed();
    }
}

bool DriveAccountsService::admitted(const QString &sender, bool worker) const
{
    const auto *client = worker ? "org.hyprshelld.Files1" : "org.hyprshelld.FilesApp1";
    return bus_.interface() && bus_.interface()->serviceOwner(client).value() == sender
        && isSessionBusPeer(bus_, sender, worker ? "hyprshelld-filesd.service" : "hyprshelld-files.service",
                            worker ? HYPRSHELLD_FILESD_PATH : HYPRSHELLD_FILES_PATH);
}

QByteArray DriveAccountsService::Status()
{
    if (!calledFromDBus() || !isSessionBusPeer(bus_, message().service(), nullptr, HYPRSHELLD_SETTINGS_PATH))
        return {};
    return grants_.status(accounts_.credentialLeaseSnapshot());
}

bool DriveAccountsService::SetVisible(const QString &accountId, const QString &revision, bool enabled)
{
    if (!calledFromDBus() || !isSessionBusPeer(bus_, message().service(), nullptr, HYPRSHELLD_SETTINGS_PATH))
        return false;
    const bool saved = grants_.setVisible(accounts_.credentialLeaseSnapshot(), accountId, revision, enabled);
    notify();
    return saved;
}

QByteArray DriveAccountsService::List()
{
    if (!calledFromDBus() || (!admitted(message().service(), false) && !admitted(message().service(), true)))
        return {};
    return grants_.list(accounts_.credentialLeaseSnapshot());
}

bool DriveAccountsService::Acquire(const QString &id, const QString &generation, const QString &operation,
                                   const QDBusUnixFileDescriptor &channel)
{
    if (!calledFromDBus() || !admitted(message().service(), true)
        || !privateChannel(bus_, message().service(), channel.fileDescriptor())
        || !grants_.permits(accounts_.credentialLeaseSnapshot(), id, generation, operation))
        return false;
    const auto request = message();
    const QPointer<DriveAccountsService> self(this);
    const auto deliver = [self, id, generation, operation, channel, request](QByteArray secret) {
        const auto clear = qScopeGuard([&] { secret.fill('\0'); });
        if (!self)
            return;
        const auto snapshot = self->accounts_.credentialLeaseSnapshot();
        bool ok = false;
        if (!secret.isEmpty() && self->grants_.permits(snapshot, id, generation, operation)
            && self->admitted(request.service(), true)) {
            const auto *connection = findServiceConnection(snapshot, id);
            QJsonObject metadata{{"generation", generation}, {"operation", operation}};
            if (connection->registered) {
                const auto &provider = findAccount(snapshot, connection->accountId)->providerId;
                metadata.insert("root", provider == "microsoft" ? "https://graph.microsoft.com/"
                    : provider == "dropbox" ? "https://api.dropboxapi.com/" : "https://www.googleapis.com/");
                metadata.insert("resourceId", connection->registered->resourceId);
            } else {
                metadata.insert("root", connection->files->endpoint.server);
                metadata.insert("login", connection->files->endpoint.loginName);
            }
            QByteArray packet = QJsonDocument(metadata).toJson(QJsonDocument::Compact);
            packet.append('\0').append(secret);
            ok = ::send(channel.fileDescriptor(), packet.constData(), packet.size(), MSG_DONTWAIT | MSG_NOSIGNAL)
                == packet.size();
            packet.fill('\0');
        }
        self->bus_.send(request.createReply(ok));
    };
    if (!accounts_.requestDriveCredential(id, deliver))
        return false;
    setDelayedReply(true);
    return false;
}

} // namespace HyprShelld::Accounts
