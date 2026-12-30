#include "email_credential_lease_server.h"
#include "shared_runtime_directory.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocalSocket>
#include <QMetaObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QRunnable>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QStandardPaths>

#include <systemd/sd-login.h>

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/un.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Accounts {
namespace {

constexpr auto emailBusName = "org.hyprshelld.Email1";
constexpr auto emaildUnit = "hyprshelld-emaild.service";
constexpr qsizetype maximumRecentRequests = 256;

void setError(QString *target, const QString &value)
{
    if (target)
        *target = value;
}

QVariant systemdProperty(const QDBusConnection &bus, const QDBusObjectPath &path,
                         const QString &name)
{
    auto message = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.systemd1"), path.path(),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    message << QStringLiteral("org.freedesktop.systemd1.Unit") << name;
    const auto reply = bus.call(message, QDBus::Block, 2000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1)
        return {};
    auto value = reply.arguments().constFirst();
    if (value.canConvert<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    return value;
}

QByteArray byteArrayProperty(QVariant value)
{
    if (value.metaType() == QMetaType::fromType<QByteArray>())
        return value.toByteArray();
    if (!value.canConvert<QDBusArgument>())
        return {};
    const auto argument = value.value<QDBusArgument>();
    QByteArray result;
    argument.beginArray();
    while (!argument.atEnd()) {
        uchar byte = 0;
        argument >> byte;
        result.append(static_cast<char>(byte));
    }
    argument.endArray();
    return result;
}

bool privateDirectory(const QString &path)
{
    struct stat status {};
    const auto encoded = QFile::encodeName(path);
    return ::lstat(encoded.constData(), &status) == 0 && S_ISDIR(status.st_mode)
        && status.st_uid == ::geteuid() && (status.st_mode & 0077) == 0;
}

bool ensurePrivateParent(const QString &path)
{
    const auto parent = QFileInfo(path).absolutePath();
    if (ensureSharedRuntimeDirectory(parent) || privateDirectory(parent))
        return true;
    struct stat status {};
    const auto encoded = QFile::encodeName(parent);
    if (::lstat(encoded.constData(), &status) == 0)
        return false;
    if (errno != ENOENT || !privateDirectory(QFileInfo(parent).absolutePath()))
        return false;
    if (::mkdir(encoded.constData(), 0700) != 0 && errno != EEXIST)
        return false;
    return privateDirectory(parent);
}

QByteArray randomChallenge()
{
    QByteArray result(EmailCredentialLease::challengeSize, Qt::Uninitialized);
    auto *random = QRandomGenerator::system();
    for (qsizetype offset = 0; offset < result.size(); offset += 8) {
        const auto value = random->generate64();
        const auto count = std::min<qsizetype>(8, result.size() - offset);
        std::memcpy(result.data() + offset, &value, static_cast<size_t>(count));
    }
    return result;
}

QString vaultErrorCode(const VaultStatus status)
{
    switch (status) {
    case VaultStatus::Locked: return QStringLiteral("vault-locked");
    case VaultStatus::Unavailable: return QStringLiteral("vault-unavailable");
    case VaultStatus::NotFound: return QStringLiteral("credential-missing");
    case VaultStatus::Cancelled: return QStringLiteral("cancelled");
    default: return QStringLiteral("credential-unavailable");
    }
}

void clearCredential(Credential &credential)
{
    credential.password.fill('\0');
    credential.refreshToken.fill('\0');
    credential.dpopKey.fill('\0');
    credential.sessionState.fill('\0');
    credential.loginName.fill(QChar{});
    credential.nonce.fill(QChar{});
    credential.oidcNonce.fill(QChar{});
}

std::optional<EmailCredentialLease::EndpointDescriptor> leaseEndpoint(
    const StoredMailEndpoint &endpoint, const QString &role,
    const QString &adapter)
{
    QByteArray certificateSha256;
    if (!endpoint.certificateSha256.isEmpty()) {
        const auto encoded = endpoint.certificateSha256.toLatin1();
        certificateSha256 = QByteArray::fromHex(encoded);
        if (certificateSha256.size() != 32
            || certificateSha256.toHex() != encoded)
            return std::nullopt;
    }
    if ((adapter == QStringLiteral("proton-mail-bridge"))
        != !certificateSha256.isEmpty())
        return std::nullopt;

    EmailCredentialLease::EndpointDescriptor descriptor{
        endpoint.protocol, endpoint.host, endpoint.port, endpoint.transport,
        certificateSha256};
    if (!EmailCredentialLease::validEndpointDescriptor(descriptor, role)
        || EmailCredentialLease::canonicalEndpointAuthority(descriptor, role)
            != canonicalMailAuthority(endpoint))
        return std::nullopt;
    return descriptor;
}

} // namespace

bool validEmailCredentialPeerEvidence(const EmailCredentialPeerEvidence &evidence,
                                      const QByteArray &claimedInvocationId,
                                      QString *errorCode)
{
    if (evidence.socketUid == static_cast<uid_t>(-1)
        || evidence.socketUid != evidence.sessionUid) {
        setError(errorCode, QStringLiteral("peer-uid-mismatch"));
        return false;
    }
    if (evidence.socketPid <= 1 || evidence.socketPid != evidence.emailBusOwnerPid) {
        setError(errorCode, QStringLiteral("peer-owner-mismatch"));
        return false;
    }
    if (evidence.expectedExecutablePath.isEmpty()
        || evidence.executablePath != evidence.expectedExecutablePath
        || !evidence.expectedExecutableOwnedByRoot
        || !evidence.expectedExecutableImmutable
        || !evidence.executableIdentityMatches) {
        setError(errorCode, QStringLiteral("peer-executable-mismatch"));
        return false;
    }
    if (evidence.userUnit != QString::fromLatin1(emaildUnit)) {
        setError(errorCode, QStringLiteral("peer-unit-mismatch"));
        return false;
    }
    if (evidence.processCgroup.isEmpty()
        || evidence.processCgroup != evidence.unitControlGroup) {
        setError(errorCode, QStringLiteral("peer-cgroup-mismatch"));
        return false;
    }
    if (evidence.invocationId.size() != EmailCredentialLease::invocationIdSize
        || claimedInvocationId.size() != EmailCredentialLease::invocationIdSize
        || evidence.invocationId != claimedInvocationId) {
        setError(errorCode, QStringLiteral("peer-generation-mismatch"));
        return false;
    }
    setError(errorCode, {});
    return true;
}

SystemEmailCredentialPeerEvidenceProvider::SystemEmailCredentialPeerEvidenceProvider(
    QDBusConnection bus, QString expectedExecutablePath)
    : bus_(std::move(bus)), expectedExecutablePath_(std::move(expectedExecutablePath))
{
}

EmailCredentialPeerEvidence SystemEmailCredentialPeerEvidenceProvider::evidence(
    const pid_t pid, const uid_t uid)
{
    EmailCredentialPeerEvidence result;
    result.socketUid = uid;
    result.socketPid = pid;
    result.sessionUid = ::geteuid();
    result.expectedExecutablePath = QFileInfo(expectedExecutablePath_).canonicalFilePath();

    if (auto *interface = bus_.interface()) {
        const auto owner = interface->serviceOwner(QString::fromLatin1(emailBusName));
        if (owner.isValid() && !owner.value().isEmpty()) {
            const auto ownerPid = interface->servicePid(owner.value());
            if (ownerPid.isValid())
                result.emailBusOwnerPid = static_cast<pid_t>(ownerPid.value());
        }
    }

    const auto procExecutable = QStringLiteral("/proc/%1/exe").arg(pid);
    result.executablePath = QFileInfo(procExecutable).canonicalFilePath();
    struct stat expectedStatus {};
    struct stat peerStatus {};
    const auto expected = QFile::encodeName(result.expectedExecutablePath);
    const auto peer = QFile::encodeName(procExecutable);
    if (!result.expectedExecutablePath.isEmpty()
        && ::stat(expected.constData(), &expectedStatus) == 0
        && ::stat(peer.constData(), &peerStatus) == 0) {
        result.expectedExecutableOwnedByRoot = expectedStatus.st_uid == 0;
        result.expectedExecutableImmutable = S_ISREG(expectedStatus.st_mode)
            && (expectedStatus.st_mode & (S_IWGRP | S_IWOTH)) == 0;
        result.executableIdentityMatches = expectedStatus.st_dev == peerStatus.st_dev
            && expectedStatus.st_ino == peerStatus.st_ino;
    }

    char *unit = nullptr;
    if (sd_pid_get_user_unit(pid, &unit) >= 0 && unit) {
        result.userUnit = QString::fromUtf8(unit);
        std::free(unit);
    }
    char *cgroup = nullptr;
    if (sd_pid_get_cgroup(pid, &cgroup) >= 0 && cgroup) {
        result.processCgroup = QString::fromUtf8(cgroup);
        std::free(cgroup);
    }

    QDBusInterface manager(QStringLiteral("org.freedesktop.systemd1"),
                           QStringLiteral("/org/freedesktop/systemd1"),
                           QStringLiteral("org.freedesktop.systemd1.Manager"), bus_);
    const QDBusReply<QDBusObjectPath> unitPath =
        manager.call(QStringLiteral("GetUnit"), QString::fromLatin1(emaildUnit));
    if (unitPath.isValid()) {
        result.unitControlGroup = systemdProperty(
            bus_, unitPath.value(), QStringLiteral("ControlGroup")).toString();
        result.invocationId = byteArrayProperty(systemdProperty(
            bus_, unitPath.value(), QStringLiteral("InvocationID")));
    }
    return result;
}

std::optional<EmailCredentialLease::Granted> prepareEmailApiLease(
    const AccountSnapshot &snapshot, const EmailCredentialLease::Request &request,
    QString *accountId)
{
    if (request.role != QStringLiteral("api") || !validAccountId(request.requestId)
        || !validAccountSnapshot(snapshot))
        return std::nullopt;
    for (const auto &binding : snapshot.emailConsumerBindings) {
        if (binding.profileId != request.profileId)
            continue;
        if (binding.activationState != QStringLiteral("active")
            || binding.bindingReceipt != request.bindingReceipt
            || binding.generation != request.bindingGeneration)
            return std::nullopt;

        // Snapshot validation binds each registered adapter to its exact
        // provider, OAuth client, service scopes and resource audience.
        const auto *account = findAccount(snapshot, binding.accountId);
        const auto *connection = findServiceConnection(snapshot, binding.serviceConnectionId);
        const auto endpoint = EmailCredentialLease::mailApiEndpoint(binding.adapterKind);
        if (!account || account->removalPending || !connection || !connection->registered
            || connection->kind != QStringLiteral("email") || connection->grantIds.size() != 1
            || !connection->registered->authorizedOperations.contains(QStringLiteral("read"))
            || endpoint.protocol.isEmpty())
            return std::nullopt;
        const auto *grant = findGrant(snapshot, connection->grantIds.first());
        if (!grant || grant->renewalPending || grant->roles != QStringList{QStringLiteral("email")}
            || binding.credentialGenerations != QStringList{grant->credential.generation})
            return std::nullopt;
        if (binding.adapterKind == QStringLiteral("fastmail-jmap-mail")
            && connection->registered->resourceId != account->identity)
            return std::nullopt;
        if (accountId)
            *accountId = account->id;
        return EmailCredentialLease::Granted{
            request.requestId, request.profileId, request.role, request.bindingReceipt,
            request.bindingGeneration, grant->credential.generation,
            EmailCredentialLease::canonicalEndpointAuthority(endpoint, request.role),
            account->identity, endpoint, 0, {}};
    }
    return std::nullopt;
}

EmailCredentialLeaseResolution resolveEmailCredentialLease(
    const AccountSnapshot &snapshot, CredentialVault &vault,
    const EmailCredentialLease::Request &request)
{
    EmailCredentialLeaseResolution result;
    result.errorCode = QStringLiteral("binding-unavailable");
    if (validAccountId(request.requestId))
        result.lease.requestId = request.requestId;
    if (!validAccountSnapshot(snapshot) || !validAccountId(request.requestId)
        || !validAccountId(request.profileId)
        || !validAccountId(request.bindingReceipt)
        || !EmailCredentialLease::validRole(request.role))
        return result;

    const EmailConsumerBinding *binding = nullptr;
    for (const auto &candidate : snapshot.emailConsumerBindings) {
        if (candidate.profileId == request.profileId) {
            binding = &candidate;
            break;
        }
    }
    if (!binding || binding->activationState != QStringLiteral("active")
        || binding->bindingReceipt != request.bindingReceipt
        || binding->generation != request.bindingGeneration)
        return result;

    const auto *connection = findServiceConnection(snapshot, binding->serviceConnectionId);
    if (!connection || connection->accountId != binding->accountId
        || connection->kind != QStringLiteral("email")
        || connection->adapter != binding->adapterKind) {
        result.errorCode = QStringLiteral("connection-changed");
        return result;
    }
    if (request.role == QStringLiteral("api")) {
        // The synchronous password resolver must never return a refresh token.
        result.errorCode = QStringLiteral("api-lease-unavailable");
        return result;
    }
    if (!connection->email
        || (connection->adapter != QStringLiteral("imap-smtp")
            && connection->adapter != QStringLiteral("proton-mail-bridge"))) {
        result.errorCode = QStringLiteral("role-unavailable");
        return result;
    }

    const bool incoming = request.role == QStringLiteral("incoming");
    const auto &endpoint = incoming ? connection->email->incoming
                                    : connection->email->outgoing;
    const auto audience = canonicalMailAuthority(endpoint);
    const auto descriptor = leaseEndpoint(endpoint, request.role,
                                          connection->adapter);
    if (!descriptor || audience.isEmpty()) {
        result.errorCode = QStringLiteral("role-unavailable");
        return result;
    }
    const AuthorizationGrant *grant = nullptr;
    for (const auto &grantId : connection->grantIds) {
        const auto *candidate = findGrant(snapshot, grantId);
        if (candidate && candidate->roles.contains(request.role)) {
            grant = candidate;
            break;
        }
    }
    if (!grant || grant->authType != QStringLiteral("mail-password")
        || !grant->audiences.contains(audience)
        || !binding->credentialGenerations.contains(grant->credential.generation)) {
        result.errorCode = QStringLiteral("role-unavailable");
        return result;
    }

    const auto cancel = makeVaultCancellation();
    auto vaultResult = vault.read(grant->credential, false, cancel.get());
    if (vaultResult.status != VaultStatus::Ready) {
        result.errorCode = vaultErrorCode(vaultResult.status);
        clearCredential(vaultResult.credential);
        return result;
    }
    auto &credential = vaultResult.credential;
    const bool valid = credential.providerId == QStringLiteral("mail-password")
        && credential.loginName == endpoint.loginName
        && credential.authorities.contains(audience)
        && !credential.password.isEmpty()
        && credential.password.size() <= EmailCredentialLease::maximumSecretBytes
        && credential.refreshToken.isEmpty() && credential.dpopKey.isEmpty()
        && credential.sessionState.isEmpty();
    if (!valid) {
        result.errorCode = QStringLiteral("credential-invalid");
        clearCredential(credential);
        return result;
    }

    result.granted = true;
    result.errorCode.clear();
    result.lease = {
        request.requestId,
        request.profileId,
        request.role,
        request.bindingReceipt,
        request.bindingGeneration,
        grant->credential.generation,
        audience,
        credential.loginName,
        *descriptor,
        QDateTime::currentMSecsSinceEpoch() + 5 * 60 * 1000,
        credential.password,
    };
    clearCredential(credential);
    return result;
}

bool emailCredentialLeaseStillAuthorized(
    const AccountSnapshot &snapshot,
    const EmailCredentialLease::Granted &lease)
{
    if (lease.role == QStringLiteral("api")) {
        const auto expected = prepareEmailApiLease(snapshot, {
            lease.requestId, lease.profileId, lease.role, lease.bindingReceipt,
            lease.bindingGeneration, {}, {}});
        const auto now = QDateTime::currentMSecsSinceEpoch();
        return expected && lease.endpoint == expected->endpoint
            && lease.loginName == expected->loginName && lease.audience == expected->audience
            && lease.credentialGeneration == expected->credentialGeneration
            && lease.expiresAtUnixMs > now
            && lease.expiresAtUnixMs <= now + EmailCredentialLease::maximumApiLifetimeMs
            && EmailCredentialLease::validApiAccessToken(lease.secret);
    }
    if (!validAccountSnapshot(snapshot))
        return false;
    const EmailConsumerBinding *binding = nullptr;
    for (const auto &candidate : snapshot.emailConsumerBindings) {
        if (candidate.profileId == lease.profileId) {
            binding = &candidate;
            break;
        }
    }
    if (!binding || binding->activationState != QStringLiteral("active")
        || binding->bindingReceipt != lease.bindingReceipt
        || binding->generation != lease.bindingGeneration)
        return false;
    const auto *connection = findServiceConnection(snapshot,
                                                    binding->serviceConnectionId);
    if (!connection || connection->accountId != binding->accountId
        || connection->kind != QStringLiteral("email")
        || connection->adapter != binding->adapterKind || !connection->email
        || (connection->adapter != QStringLiteral("imap-smtp")
            && connection->adapter != QStringLiteral("proton-mail-bridge")))
        return false;
    const StoredMailEndpoint *endpoint = nullptr;
    if (lease.role == QStringLiteral("incoming"))
        endpoint = &connection->email->incoming;
    else if (lease.role == QStringLiteral("outgoing"))
        endpoint = &connection->email->outgoing;
    else
        return false;
    const auto descriptor = leaseEndpoint(*endpoint, lease.role,
                                          connection->adapter);
    if (!descriptor || *descriptor != lease.endpoint
        || endpoint->loginName != lease.loginName
        || canonicalMailAuthority(*endpoint) != lease.audience)
        return false;
    for (const auto &grantId : connection->grantIds) {
        const auto *grant = findGrant(snapshot, grantId);
        if (grant && grant->authType == QStringLiteral("mail-password")
            && grant->roles.contains(lease.role)
            && grant->credential.generation == lease.credentialGeneration
            && grant->audiences.contains(lease.audience)
            && binding->credentialGenerations.contains(lease.credentialGeneration))
            return true;
    }
    return false;
}

EmailCredentialLeaseServer::EmailCredentialLeaseServer(
    QString socketPath,
    std::unique_ptr<EmailCredentialPeerEvidenceProvider> evidenceProvider,
    SnapshotProvider snapshotProvider, std::shared_ptr<CredentialVault> vault,
    QObject *parent)
    : QObject(parent), socketPath_(std::move(socketPath)),
      evidenceProvider_(std::move(evidenceProvider)),
      snapshotProvider_(std::move(snapshotProvider)), vault_(std::move(vault))
{
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, [this] { start(); });
    workers_.setMaxThreadCount(1);
    connect(&server_, &QLocalServer::newConnection, this,
            [this] { acceptConnections(); });
}

EmailCredentialLeaseServer::~EmailCredentialLeaseServer()
{
    retry_.stop();
    // Accepted peers are children of the local server. Retire them while
    // their disconnect handlers can still access the connection table.
    for (auto *peer : connections_.keys())
        peer->abort();
    server_.close();
    if (publishedSocket_ >= 0) {
        struct stat original {}, current {};
        const auto path = QFile::encodeName(socketPath_);
        if (::fstat(publishedSocket_, &original) == 0 && ::lstat(path, &current) == 0
            && original.st_dev == current.st_dev && original.st_ino == current.st_ino)
            ::unlink(path);
        ::close(publishedSocket_);
    }
    workers_.waitForDone();
}

QString EmailCredentialLeaseServer::defaultSocketPath()
{
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty())
        return {};
    return QDir(runtime).filePath(
        QStringLiteral("hyprshelld/%1").arg(
            QString::fromLatin1(EmailCredentialLease::defaultSocketName)));
}

bool EmailCredentialLeaseServer::start()
{
    if (publishedSocket_ >= 0)
        return true;
    retry_.stop();
    const auto failure = openChannel();
    if (!failure.isEmpty()) {
        if (lastFailure_ != failure)
            qWarning() << "Private Emaild channel unavailable at" << socketPath_ << failure;
        lastFailure_ = failure;
        retry_.start(retryMs_);
        retryMs_ = std::min(60000, retryMs_ * 2);
        return false;
    }
    if (!lastFailure_.isEmpty())
        qInfo() << "Private Emaild channel restored at" << socketPath_;
    lastFailure_.clear();
    return true;
}

QString EmailCredentialLeaseServer::openChannel()
{
    const auto path = QFile::encodeName(socketPath_);
    if (path.isEmpty() || path.contains('\0') || size_t(path.size()) >= sizeof(sockaddr_un::sun_path)
        || !evidenceProvider_ || !snapshotProvider_ || !vault_)
        return QStringLiteral("Invalid channel configuration");
    if (!ensurePrivateParent(socketPath_))
        return QStringLiteral("Private directory unavailable");

    struct stat existing {};
    if (::lstat(path, &existing) == 0) {
        if (!S_ISSOCK(existing.st_mode) || existing.st_uid != ::geteuid())
            return QStringLiteral("Path occupied by another item");
        if (::unlink(path) != 0)
            return QStringLiteral("Cannot retire stale socket");
    } else if (errno != ENOENT) {
        return QStringLiteral("Cannot inspect socket path");
    }

    // QLocalServer removes its listening pathname on close. Give it a
    // private staging pathname, never the published one. Clients cannot
    // reach the public name until the socket is verified and the rename
    // refuses to overwrite anything created during setup.
    QTemporaryDir stage(QFileInfo(socketPath_).absolutePath() + "/.XXXXXX");
    if (!stage.isValid())
        return QStringLiteral("Cannot create private socket staging directory");
    const auto staged = stage.filePath("s");
    auto reset = qScopeGuard([this] { server_.close(); });
    if (!server_.listen(staged))
        return QStringLiteral("Cannot listen on local socket");
    const auto encoded = QFile::encodeName(staged);
    const int fd = ::open(encoded, O_PATH | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return QStringLiteral("Cannot pin local socket");
    auto closeFd = qScopeGuard([fd] { ::close(fd); });
    struct stat created {};
    if (::fchmodat(fd, "", 0600, AT_EMPTY_PATH) != 0
        || ::fstat(fd, &created) != 0 || !S_ISSOCK(created.st_mode)
        || created.st_uid != ::geteuid() || (created.st_mode & 07777) != 0600)
        return QStringLiteral("Cannot verify private socket permissions");
    if (::renameat2(AT_FDCWD, encoded, AT_FDCWD, path, RENAME_NOREPLACE) != 0)
        return QStringLiteral("Cannot publish private socket");
    publishedSocket_ = fd;
    closeFd.dismiss();
    reset.dismiss();
    return {};
}

void EmailCredentialLeaseServer::acceptConnections()
{
    while (auto *socket = server_.nextPendingConnection()) {
        struct ucred credentials {};
        socklen_t size = sizeof(credentials);
        if (::getsockopt(static_cast<int>(socket->socketDescriptor()), SOL_SOCKET,
                         SO_PEERCRED, &credentials, &size) != 0
            || size != sizeof(credentials)) {
            socket->disconnectFromServer();
            continue;
        }
        auto evidence = evidenceProvider_->evidence(credentials.pid, credentials.uid);
        if (!validEmailCredentialPeerEvidence(evidence, evidence.invocationId)) {
            socket->disconnectFromServer();
            continue;
        }
        ConnectionState state;
        state.challenge = randomChallenge();
        state.evidence = std::move(evidence);
        connections_.insert(socket, state);
        connect(socket, &QLocalSocket::readyRead, this,
                [this, socket] { readRequest(socket); });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
            auto state = connections_.take(socket);
            state.challenge.fill('\0');
            state.input.fill('\0');
            socket->deleteLater();
        });
        auto hello = EmailCredentialLease::framed(
            EmailCredentialLease::encodeHello(state.challenge));
        socket->write(hello);
        hello.fill('\0');
        socket->flush();
    }
}

void EmailCredentialLeaseServer::readRequest(QLocalSocket *socket)
{
    auto iterator = connections_.find(socket);
    if (iterator == connections_.end())
        return;
    iterator->input.append(socket->readAll());
    if (iterator->input.size() > EmailCredentialLease::maximumFrameBytes + 4) {
        deny(socket, iterator->requestId, QStringLiteral("message-too-large"));
        return;
    }
    if (iterator->requestAccepted) {
        deny(socket, iterator->requestId, QStringLiteral("replay-denied"));
        return;
    }
    QByteArray payload;
    const auto frameState = EmailCredentialLease::takeFrame(iterator->input, payload);
    if (frameState == EmailCredentialLease::FrameState::NeedMore)
        return;
    if (frameState == EmailCredentialLease::FrameState::Invalid
        || !iterator->input.isEmpty()) {
        payload.fill('\0');
        deny(socket, {}, QStringLiteral("invalid-envelope"));
        return;
    }
    EmailCredentialLease::Request request;
    if (!EmailCredentialLease::decodeRequest(payload, request)) {
        payload.fill('\0');
        deny(socket, {}, QStringLiteral("invalid-request"));
        return;
    }
    payload.fill('\0');
    QString peerError;
    if (request.challenge != iterator->challenge
        || !validEmailCredentialPeerEvidence(iterator->evidence,
                                             request.serviceInvocationId, &peerError)) {
        request.challenge.fill('\0');
        request.serviceInvocationId.fill('\0');
        deny(socket, request.requestId,
             peerError.isEmpty() ? QStringLiteral("challenge-mismatch") : peerError);
        return;
    }
    if (recentRequests_.contains(request.requestId)) {
        request.challenge.fill('\0');
        request.serviceInvocationId.fill('\0');
        deny(socket, request.requestId, QStringLiteral("replay-denied"));
        return;
    }
    iterator->requestAccepted = true;
    iterator->requestId = request.requestId;
    iterator->claimedInvocationId = request.serviceInvocationId;
    iterator->challenge.fill('\0');
    rememberRequest(request.requestId);
    if (request.role == QStringLiteral("api")) {
        request.challenge.fill('\0');
        request.serviceInvocationId.fill('\0');
        QPointer<EmailCredentialLeaseServer> guard(this);
        QPointer<QLocalSocket> peer(socket);
        auto complete = [guard, peer, request](EmailCredentialLeaseResolution result) {
            if (!guard || !peer) {
                EmailCredentialLease::clearGranted(result.lease);
                return;
            }
            const auto &lease = result.lease;
            if (result.granted && (lease.requestId != request.requestId
                || lease.role != request.role || lease.profileId != request.profileId
                || lease.bindingReceipt != request.bindingReceipt
                || lease.bindingGeneration != request.bindingGeneration)) {
                EmailCredentialLease::clearGranted(result.lease);
                result.granted = false;
                result.errorCode = QStringLiteral("binding-changed");
            }
            result.lease.requestId = request.requestId;
            guard->finish(peer, std::move(result));
        };
        if (!apiLeaseHandler_ || !apiLeaseHandler_(request, std::move(complete)))
            deny(socket, request.requestId, QStringLiteral("api-lease-unavailable"));
        return;
    }
    const auto snapshot = snapshotProvider_();
    const auto vault = vault_;
    QPointer<QLocalSocket> guarded(socket);
    workers_.start(QRunnable::create(
        [this, guarded, snapshot, vault, request = std::move(request)]() mutable {
            auto result = resolveEmailCredentialLease(snapshot, *vault, request);
            request.challenge.fill('\0');
            request.serviceInvocationId.fill('\0');
            QMetaObject::invokeMethod(this,
                [this, guarded, result = std::move(result)]() mutable {
                    if (guarded)
                        finish(guarded, std::move(result));
                    else
                        result.lease.secret.fill('\0');
                }, Qt::QueuedConnection);
        }));
}

void EmailCredentialLeaseServer::deny(QLocalSocket *socket, const QString &requestId,
                                      const QString &errorCode)
{
    if (!socket)
        return;
    auto payload = EmailCredentialLease::encodeDenied({requestId, errorCode});
    auto frame = EmailCredentialLease::framed(payload);
    socket->write(frame);
    socket->flush();
    payload.fill('\0');
    frame.fill('\0');
    socket->disconnectFromServer();
}

void EmailCredentialLeaseServer::finish(QLocalSocket *socket,
                                        EmailCredentialLeaseResolution result)
{
    const auto iterator = connections_.find(socket);
    if (iterator == connections_.end() || !iterator->requestAccepted) {
        result.lease.secret.fill('\0');
        return;
    }
    if (result.granted) {
        const auto currentEvidence = evidenceProvider_->evidence(
            iterator->evidence.socketPid, iterator->evidence.socketUid);
        QString peerError;
        if (!validEmailCredentialPeerEvidence(currentEvidence,
                                              iterator->claimedInvocationId,
                                              &peerError)) {
            result.lease.secret.fill('\0');
            result.granted = false;
            result.errorCode = QStringLiteral("peer-changed");
        } else if (!emailCredentialLeaseStillAuthorized(snapshotProvider_(),
                                                        result.lease)) {
            result.lease.secret.fill('\0');
            result.granted = false;
            result.errorCode = QStringLiteral("binding-changed");
        }
    }
    QByteArray payload = result.granted
        ? EmailCredentialLease::encodeGranted(result.lease)
        : EmailCredentialLease::encodeDenied(
              {result.lease.requestId, result.errorCode.isEmpty()
                   ? QStringLiteral("credential-unavailable") : result.errorCode});
    auto frame = EmailCredentialLease::framed(payload);
    if (frame.isEmpty()) {
        payload = EmailCredentialLease::encodeDenied(
            {result.lease.requestId, QStringLiteral("invalid-response")});
        frame = EmailCredentialLease::framed(payload);
    }
    socket->write(frame);
    socket->flush();
    result.lease.secret.fill('\0');
    payload.fill('\0');
    frame.fill('\0');
    socket->disconnectFromServer();
}

void EmailCredentialLeaseServer::rememberRequest(const QString &requestId)
{
    recentRequests_.insert(requestId);
    requestOrder_.enqueue(requestId);
    while (requestOrder_.size() > maximumRecentRequests)
        recentRequests_.remove(requestOrder_.dequeue());
}

} // namespace HyprShelld::Accounts
