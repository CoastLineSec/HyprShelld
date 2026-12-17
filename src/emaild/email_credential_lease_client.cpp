#include "email_credential_lease_client.h"

#include <QDateTime>
#include <QDeadlineTimer>
#include <QDBusArgument>
#include <QDBusConnection>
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
#include <QStandardPaths>

#include <systemd/sd-id128.h>
#include <systemd/sd-login.h>

#include <cstdlib>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Emaild {
namespace {

#ifndef HYPRSHELLD_ACCOUNTSD_INSTALL_PATH
#define HYPRSHELLD_ACCOUNTSD_INSTALL_PATH "/usr/bin/hyprshelld-accountsd"
#endif

constexpr auto accountsBusName = "org.hyprshelld.Accounts1";
constexpr auto accountsdUnit = "hyprshelld-accountsd.service";

bool trustedSocket(const QString &path)
{
    struct stat status {};
    const auto encoded = QFile::encodeName(path);
    return ::lstat(encoded.constData(), &status) == 0 && S_ISSOCK(status.st_mode)
        && status.st_uid == ::geteuid() && (status.st_mode & 0777) == 0600;
}

bool readFrame(QLocalSocket &socket, QByteArray &buffer, QByteArray &payload,
               const int timeoutMilliseconds)
{
    const QDeadlineTimer deadline(timeoutMilliseconds);
    while (true) {
        const auto state = EmailCredentialLease::takeFrame(buffer, payload);
        if (state == EmailCredentialLease::FrameState::Ready)
            return buffer.isEmpty();
        if (state == EmailCredentialLease::FrameState::Invalid
            || buffer.size() > EmailCredentialLease::maximumFrameBytes + 4)
            return false;
        if (deadline.hasExpired() || !socket.waitForReadyRead(int(deadline.remainingTime())))
            return false;
        buffer.append(socket.readAll());
    }
}

QByteArray currentInvocationId()
{
    sd_id128_t value = SD_ID128_NULL;
    if (sd_id128_get_invocation(&value) < 0)
        return {};
    return QByteArray(reinterpret_cast<const char *>(value.bytes),
                      EmailCredentialLease::invocationIdSize);
}

EmailCredentialLeaseResult failed(const QString &code)
{
    EmailCredentialLeaseResult result;
    result.errorCode = code;
    return result;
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

} // namespace

bool validAccountsCredentialPeerEvidence(
    const AccountsCredentialPeerEvidence &evidence, QString *errorCode)
{
    const auto fail = [errorCode](const QString &code) {
        if (errorCode) *errorCode = code;
        return false;
    };
    if (evidence.socketUid == static_cast<uid_t>(-1)
        || evidence.socketUid != evidence.sessionUid)
        return fail(QStringLiteral("server-uid-mismatch"));
    if (evidence.socketPid <= 1
        || evidence.socketPid != evidence.accountsBusOwnerPid)
        return fail(QStringLiteral("server-owner-mismatch"));
    if (evidence.executablePath.isEmpty()
        || evidence.executablePath != evidence.expectedExecutablePath
        || !evidence.expectedExecutableOwnedByRoot
        || !evidence.expectedExecutableImmutable
        || !evidence.executableIdentityMatches)
        return fail(QStringLiteral("server-executable-mismatch"));
    if (evidence.userUnit != QString::fromLatin1(accountsdUnit))
        return fail(QStringLiteral("server-unit-mismatch"));
    if (evidence.processCgroup.isEmpty()
        || evidence.processCgroup != evidence.unitControlGroup)
        return fail(QStringLiteral("server-cgroup-mismatch"));
    if (evidence.invocationId.size() != EmailCredentialLease::invocationIdSize
        || evidence.invocationId == QByteArray(EmailCredentialLease::invocationIdSize, '\0'))
        return fail(QStringLiteral("server-generation-mismatch"));
    if (errorCode) errorCode->clear();
    return true;
}

std::optional<QString> emailCredentialLeaseDenialError(
    const QByteArray &payload, const QString &expectedRequestId)
{
    EmailCredentialLease::Denied denied;
    if (!EmailCredentialLease::decodeDenied(payload, denied))
        return std::nullopt;
    if (denied.requestId != expectedRequestId)
        return QStringLiteral("response-binding-mismatch");
    return denied.errorCode;
}

EmailCredentialLeaseClient::EmailCredentialLeaseClient(QString socketPath)
    : socketPath_(socketPath.isEmpty() ? defaultSocketPath() : std::move(socketPath))
{
}

QString EmailCredentialLeaseClient::defaultSocketPath()
{
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty())
        return {};
    return QDir(runtime).filePath(
        QStringLiteral("hyprshelld/%1").arg(
            QString::fromLatin1(EmailCredentialLease::defaultSocketName)));
}

EmailCredentialLeaseResult EmailCredentialLeaseClient::acquire(
    EmailCredentialLease::Request request, const int timeoutMilliseconds) const
{
    const bool api = request.role == QStringLiteral("api");
    if (socketPath_.isEmpty() || timeoutMilliseconds < 1 || timeoutMilliseconds > (api ? 45000 : 10000)
        || !trustedSocket(socketPath_))
        return failed(QStringLiteral("channel-unavailable"));

    QLocalSocket socket;
    socket.connectToServer(socketPath_, QIODevice::ReadWrite);
    if (!socket.waitForConnected(timeoutMilliseconds))
        return failed(QStringLiteral("channel-unavailable"));
    if (!authenticateServer(socket.socketDescriptor()))
        return failed(QStringLiteral("channel-peer-untrusted"));

    QByteArray input;
    QByteArray payload;
    if (!readFrame(socket, input, payload, timeoutMilliseconds))
        return failed(QStringLiteral("invalid-hello"));
    if (!EmailCredentialLease::decodeHello(payload, request.challenge)) {
        payload.fill('\0');
        return failed(QStringLiteral("invalid-hello"));
    }
    payload.fill('\0');
    request.serviceInvocationId = currentInvocationId();
    auto encoded = EmailCredentialLease::encodeRequest(request);
    request.challenge.fill('\0');
    request.serviceInvocationId.fill('\0');
    auto frame = EmailCredentialLease::framed(encoded);
    encoded.fill('\0');
    if (frame.isEmpty() || socket.write(frame) != frame.size()
        || !socket.waitForBytesWritten(timeoutMilliseconds)) {
        frame.fill('\0');
        return failed(QStringLiteral("channel-write-failed"));
    }
    frame.fill('\0');

    if (!readFrame(socket, input, payload, timeoutMilliseconds)) {
        input.fill('\0');
        return failed(QStringLiteral("invalid-response"));
    }
    input.fill('\0');
    // Re-resolve the Accounts1 owner and systemd generation immediately
    // before consuming a response. A socket authenticated at connect time
    // cannot outlive accountsd owner loss or replacement.
    if (!authenticateServer(socket.socketDescriptor())) {
        payload.fill('\0');
        return failed(QStringLiteral("channel-peer-changed"));
    }
    if (const auto denialError = emailCredentialLeaseDenialError(
            payload, request.requestId)) {
        payload.fill('\0');
        return failed(*denialError);
    }
    EmailCredentialLease::Granted granted;
    if (!EmailCredentialLease::decodeGranted(payload, granted)) {
        payload.fill('\0');
        return failed(QStringLiteral("invalid-response"));
    }
    payload.fill('\0');
    const auto now = QDateTime::currentMSecsSinceEpoch();
    if (granted.requestId != request.requestId
        || granted.profileId != request.profileId
        || granted.role != request.role
        || granted.bindingReceipt != request.bindingReceipt
        || granted.bindingGeneration != request.bindingGeneration
        || !EmailCredentialLease::validEndpointDescriptor(granted.endpoint,
                                                           granted.role)
        || EmailCredentialLease::canonicalEndpointAuthority(granted.endpoint,
                                                             granted.role)
            != granted.audience
        || granted.expiresAtUnixMs <= now
        || (api && granted.expiresAtUnixMs > now + EmailCredentialLease::maximumApiLifetimeMs)) {
        granted.secret.fill('\0');
        granted.endpoint.certificateSha256.fill('\0');
        return failed(QStringLiteral("response-binding-mismatch"));
    }

    EmailCredentialLeaseResult result;
    result.granted = true;
    result.requestId = std::move(granted.requestId);
    result.profileId = std::move(granted.profileId);
    result.role = std::move(granted.role);
    result.bindingReceipt = std::move(granted.bindingReceipt);
    result.bindingGeneration = granted.bindingGeneration;
    result.credentialGeneration = std::move(granted.credentialGeneration);
    result.audience = std::move(granted.audience);
    result.loginName = std::move(granted.loginName);
    result.endpoint = std::move(granted.endpoint);
    result.expiresAtUnixMs = granted.expiresAtUnixMs;
    result.secret = SecureLeaseBytes(std::move(granted.secret));
    return result;
}

bool EmailCredentialLeaseClient::authenticateServer(qintptr socketDescriptor) const
{
    struct ucred credentials {};
    socklen_t size = sizeof(credentials);
    if (::getsockopt(static_cast<int>(socketDescriptor), SOL_SOCKET, SO_PEERCRED,
                     &credentials, &size) != 0
        || size != sizeof(credentials))
        return false;

    AccountsCredentialPeerEvidence evidence;
    evidence.socketUid = credentials.uid;
    evidence.socketPid = credentials.pid;
    evidence.sessionUid = ::geteuid();
    const auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface()) {
        const auto owner = bus.interface()->serviceOwner(
            QString::fromLatin1(accountsBusName));
        if (owner.isValid() && !owner.value().isEmpty()) {
            const auto ownerPid = bus.interface()->servicePid(owner.value());
            if (ownerPid.isValid())
                evidence.accountsBusOwnerPid = static_cast<pid_t>(ownerPid.value());
        }
    }

    evidence.expectedExecutablePath = QFileInfo(
        QStringLiteral(HYPRSHELLD_ACCOUNTSD_INSTALL_PATH)).canonicalFilePath();
    const auto procExecutable = QStringLiteral("/proc/%1/exe").arg(credentials.pid);
    evidence.executablePath = QFileInfo(procExecutable).canonicalFilePath();
    struct stat expectedStatus {};
    struct stat peerStatus {};
    const auto expected = QFile::encodeName(evidence.expectedExecutablePath);
    const auto peer = QFile::encodeName(procExecutable);
    if (!evidence.expectedExecutablePath.isEmpty()
        && ::stat(expected.constData(), &expectedStatus) == 0
        && ::stat(peer.constData(), &peerStatus) == 0) {
        evidence.expectedExecutableOwnedByRoot = expectedStatus.st_uid == 0;
        evidence.expectedExecutableImmutable = S_ISREG(expectedStatus.st_mode)
            && (expectedStatus.st_mode & (S_IWGRP | S_IWOTH)) == 0;
        evidence.executableIdentityMatches = expectedStatus.st_dev == peerStatus.st_dev
            && expectedStatus.st_ino == peerStatus.st_ino;
    }

    char *unit = nullptr;
    if (sd_pid_get_user_unit(credentials.pid, &unit) >= 0 && unit) {
        evidence.userUnit = QString::fromUtf8(unit);
        std::free(unit);
    }
    char *cgroup = nullptr;
    if (sd_pid_get_cgroup(credentials.pid, &cgroup) >= 0 && cgroup) {
        evidence.processCgroup = QString::fromUtf8(cgroup);
        std::free(cgroup);
    }
    QDBusInterface manager(QStringLiteral("org.freedesktop.systemd1"),
                           QStringLiteral("/org/freedesktop/systemd1"),
                           QStringLiteral("org.freedesktop.systemd1.Manager"), bus);
    const QDBusReply<QDBusObjectPath> unitPath = manager.call(
        QStringLiteral("GetUnit"), QString::fromLatin1(accountsdUnit));
    if (unitPath.isValid()) {
        evidence.unitControlGroup = systemdProperty(
            bus, unitPath.value(), QStringLiteral("ControlGroup")).toString();
        evidence.invocationId = byteArrayProperty(systemdProperty(
            bus, unitPath.value(), QStringLiteral("InvocationID")));
    }
    return validAccountsCredentialPeerEvidence(evidence);
}

} // namespace HyprShelld::Emaild
