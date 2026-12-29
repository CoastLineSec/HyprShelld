#include "accounts_service.h"
#include "nextcloud_provider.h"
#include "google_provider.h"
#include "microsoft_provider.h"
#include "fastmail_provider.h"
#include "caldav_provider.h"
#include "calendar_bridge.h"
#include "email_consumer_bridge.h"
#include "mail_probe.h"
#include "mail_types.h"
#include "webdav_provider.h"
#include "webdav_types.h"
#include "dropbox_provider.h"
#include "proton_bridge_companion.h"
#include "proton_drive_companion.h"
#include <QDBusMessage>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRunnable>
#include <QUuid>
#include <QRegularExpression>
#include <QRandomGenerator>
#include <unistd.h>
#include <algorithm>
#include <limits>
#include <utility>

namespace HyprShelld {
using namespace Accounts;
namespace {
const QString interface = QStringLiteral("org.hyprshelld.Accounts1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Accounts1");
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
quint64 nextEmailGeneration(quint64 generation) {
    return generation == std::numeric_limits<quint32>::max() ? 1 : generation + 1;
}
VaultResult result(VaultStatus status) { return {status, {}}; }
bool calendarAccount(const QString &provider) {
    return provider == "icloud" || provider == "yahoo" || provider == "caldav";
}
bool calendarProvider(const QString &provider) {
    return calendarAccount(provider) || provider == "nextcloud" || provider == "fastmail";
}
bool calendarAccount(const ResolvedAccount &account) {
    return account.calendar && account.credentialGeneration == account.calendar->credentialGeneration;
}
QString calendarVaultFailure(VaultStatus status) {
    if (status == VaultStatus::NotFound || status == VaultStatus::Invalid) return QStringLiteral("reconnect-required");
    if (status == VaultStatus::Locked) return QStringLiteral("vault-locked");
    return QStringLiteral("storage-error");
}
bool credentialInput(const QString &login, const QString &password) {
    if (login.isEmpty() || login.size() > 1024 || password.isEmpty() || password.size() > 4096
        || !login.isValidUtf16() || !password.isValidUtf16() || login.contains(u':')) return false;
    for (const auto &text : {login, password}) for (const auto character : text)
        if (character.isNull() || character.category() == QChar::Other_Control
            || character.category() == QChar::Other_Format || character == QChar::LineSeparator
            || character == QChar::ParagraphSeparator) return false;
    return true;
}

bool appleAccountIdentity(const QString &appleAccount) {
    if (appleAccount.isEmpty() || appleAccount != appleAccount.trimmed()
        || appleAccount.size() > 254 || !appleAccount.isValidUtf16()
        || appleAccount.count(u'@') != 1 || appleAccount.startsWith(u'@')
        || appleAccount.endsWith(u'@') || appleAccount.contains(u'[')
        || appleAccount.contains(u']') || appleAccount.contains(u'=')) return false;
    for (const auto character : appleAccount)
        if (character.isNull() || character.category() == QChar::Other_Control
            || character.category() == QChar::Other_Format || character == QChar::LineSeparator
            || character == QChar::ParagraphSeparator) return false;
    return true;
}

bool applePrimaryPassword(const QString &primaryPassword) {
    return credentialInput(QStringLiteral("apple-account"), primaryPassword)
        && primaryPassword.toUtf8().size() <= 1024;
}

QString icloudRootBinding(const QString &appleAccount) {
    return QString::fromLatin1(QCryptographicHash::hash(
        appleAccount.trimmed().toCaseFolded().toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString opaqueExperimentalResourceId() {
    QByteArray bytes(32, Qt::Uninitialized);
    auto *random = QRandomGenerator::system();
    for (qsizetype index = 0; index < bytes.size(); ++index)
        bytes[index] = char(random->generate() & 0xffU);
    return QString::fromLatin1(bytes.toHex());
}

bool passwordlessICloudSession(const QByteArray &state) {
    if (state.isEmpty() || state.size() > 16384 || state.contains('\0')
        || QString::fromUtf8(state).toUtf8() != state) return false;
    const auto lines = QString::fromUtf8(state).split(u'\n');
    for (const auto &line : lines) {
        const auto separator = line.indexOf(u'=');
        if (separator < 0) continue;
        const auto key = line.first(separator).trimmed();
        if (key == QStringLiteral("password") || key == QStringLiteral("_auth_session"))
            return false;
    }
    return true;
}
bool calendarInput(const QString &login, const QString &password) {
    return credentialInput(login, password);
}

bool mailProvider(const QString &provider) {
    return QStringList{QStringLiteral("icloud"), QStringLiteral("yahoo"),
        QStringLiteral("fastmail"), QStringLiteral("mailbox"), QStringLiteral("nextcloud"),
        QStringLiteral("synology"), QStringLiteral("custom")}.contains(provider);
}

bool filesProvider(const QString &provider) {
    return QStringList{QStringLiteral("fastmail"), QStringLiteral("mailbox"),
        QStringLiteral("nextcloud"), QStringLiteral("synology"), QStringLiteral("custom"),
        QStringLiteral("webdav")}.contains(provider);
}

bool registeredKind(const QString &provider, const QString &kind) {
    if (provider == QStringLiteral("google") || provider == QStringLiteral("microsoft"))
        return kind == QStringLiteral("calendar") || kind == QStringLiteral("email")
            || kind == QStringLiteral("files");
    return (provider == QStringLiteral("fastmail") && kind == QStringLiteral("email"))
        || (provider == QStringLiteral("dropbox") && kind == QStringLiteral("files"));
}

QString registeredAuthType(const QString &provider) {
    return provider == QStringLiteral("dropbox") ? QStringLiteral("dropbox-oauth")
        : provider + QStringLiteral("-service-oauth");
}

QString registeredAudience(const QString &provider) {
    if (provider == QStringLiteral("google")) return QStringLiteral("https://www.googleapis.com");
    if (provider == QStringLiteral("microsoft")) return QStringLiteral("https://graph.microsoft.com");
    if (provider == QStringLiteral("fastmail")) return QStringLiteral("https://api.fastmail.com");
    return QStringLiteral("https://api.dropboxapi.com");
}

QJsonObject registeredProjection(const ServiceConnection &connection) {
    const auto &details = *connection.registered;
    QJsonObject result{{"connectionMethod", QStringLiteral("provider-api")},
        {"adapter", connection.adapter}, {"resourceId", details.resourceId},
        {"displayName", details.displayName},
        {"authorizedOperations", QJsonArray::fromStringList(details.authorizedOperations)},
        {"lastChecked", connection.lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)}};
    if (connection.kind == QStringLiteral("files")) {
        result.insert(QStringLiteral("quotaAvailableBytes"), details.quotaAvailable
            ? QJsonValue(QString::number(*details.quotaAvailable)) : QJsonValue::Null);
        result.insert(QStringLiteral("quotaUsedBytes"), details.quotaUsed
            ? QJsonValue(QString::number(*details.quotaUsed)) : QJsonValue::Null);
    }
    return result;
}

QString webDavPreset(const QString &provider) {
    return provider == QStringLiteral("custom") ? QStringLiteral("webdav") : provider;
}

std::optional<MailTransportSecurity> mailSecurity(const QString &security) {
    if (security == QStringLiteral("implicit-tls")) return MailTransportSecurity::ImplicitTls;
    if (security == QStringLiteral("starttls-required")) return MailTransportSecurity::StartTlsRequired;
    return std::nullopt;
}

QString externalMailSecurity(MailTransportSecurity security) {
    return security == MailTransportSecurity::ImplicitTls
        ? QStringLiteral("implicit-tls") : QStringLiteral("starttls-required");
}

QString storedMailTransport(MailTransportSecurity security) {
    return security == MailTransportSecurity::ImplicitTls
        ? QStringLiteral("tls") : QStringLiteral("starttls");
}

bool canBecomePrimaryGrant(const AuthorizationGrant &grant,
                           const ServiceConnection &connection) {
    if (!connection.grantIds.contains(grant.id)) return false;
    return (grant.authType == QStringLiteral("caldav-password") && connection.calendar)
        || (grant.authType == QStringLiteral("mail-password") && connection.email)
        || (grant.authType == QStringLiteral("webdav-password") && connection.files);
}

MailConnection mailConnection(const StoredMailEndpoint &endpoint) {
    MailConnection result;
    result.protocol = endpoint.protocol == QStringLiteral("imap") ? MailProtocol::Imap : MailProtocol::Smtp;
    result.security = endpoint.transport == QStringLiteral("tls")
        ? MailTransportSecurity::ImplicitTls : MailTransportSecurity::StartTlsRequired;
    result.host = endpoint.host;
    result.port = endpoint.port;
    result.loginName = endpoint.loginName;
    result.certificateSha256 = QByteArray::fromHex(endpoint.certificateSha256.toLatin1());
    result.allowPinnedSelfSignedLoopback = !endpoint.certificateSha256.isEmpty();
    return result;
}

StoredMailEndpoint storedMailEndpoint(const MailConnection &connection, const QString &authentication) {
    return {connection.protocol == MailProtocol::Imap ? QStringLiteral("imap") : QStringLiteral("smtp"),
        connection.host, connection.port, storedMailTransport(connection.security), authentication,
        connection.loginName, QString::fromLatin1(connection.certificateSha256.toHex())};
}

QJsonObject companionProjection(const ServiceConnection &connection) {
    const auto &details = *connection.companion;
    const QString binding = connection.kind == QStringLiteral("email")
        ? QStringLiteral("verified-mailbox") : QStringLiteral("identity-unavailable");
    return {{"connectionMethod", QStringLiteral("official-companion")},
        {"adapter", connection.adapter}, {"companionId", details.companionId},
        {"version", details.version}, {"sessionOwnerUid", details.sessionOwnerUid},
        {"sessionSlot", details.sessionSlot}, {"credentialOwner", details.credentialOwner},
        {"resourceId", details.resourceId}, {"displayName", details.displayName},
        {"accountBinding", binding},
        {"lastChecked", connection.lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)}};
}

QJsonObject experimentalProjection(const ServiceConnection &connection) {
    const auto &details = *connection.experimental;
    return {{"connectionMethod", QStringLiteral("experimental-adapter")},
        {"adapter", connection.adapter}, {"version", details.adapterVersion},
        {"credentialOwner", details.credentialOwner}, {"resourceId", details.resourceId},
        {"displayName", details.displayName}, {"accountBinding", details.accountBinding},
        {"retentionMode", details.retentionMode},
        {"authorizedOperations", QJsonArray::fromStringList(details.authorizedOperations)},
        {"lastChecked", connection.lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)}};
}

QString icloudDriveFailure(ICloudDriveError error) {
    switch (error) {
    case ICloudDriveError::None: return {};
    case ICloudDriveError::CompanionUnavailable: return QStringLiteral("icloud-drive-unavailable");
    case ICloudDriveError::UnsafeExecutable:
    case ICloudDriveError::ExecutableChanged:
        return QStringLiteral("icloud-drive-unsafe-executable");
    case ICloudDriveError::UnsupportedVersion:
        return QStringLiteral("icloud-drive-unsupported-version");
    case ICloudDriveError::TimedOut: return QStringLiteral("timed-out");
    case ICloudDriveError::AuthenticationFailed: return QStringLiteral("authentication-rejected");
    case ICloudDriveError::ReconnectRequired:
    case ICloudDriveError::InvalidState:
        return QStringLiteral("reconnect-required");
    case ICloudDriveError::AdpWebApprovalRequired:
        return QStringLiteral("advanced-data-protection-approval-required");
    case ICloudDriveError::TermsRequired: return QStringLiteral("terms-required");
    case ICloudDriveError::SecurityKeyUnsupported: return QStringLiteral("security-key-unsupported");
    case ICloudDriveError::RateLimited: return QStringLiteral("rate-limited");
    case ICloudDriveError::InvalidInput:
    case ICloudDriveError::InvalidResponse:
    case ICloudDriveError::UnsupportedChallenge:
    case ICloudDriveError::ProtocolError:
        return QStringLiteral("adapter-protocol-changed");
    }
    return QStringLiteral("adapter-protocol-changed");
}

bool exactICloudDriveSessionCredential(const Credential &credential,
                                       const ExperimentalFilesConnection &connection) {
    return credential.providerId == QStringLiteral("icloud-drive-session")
        && credential.loginName == credential.loginName.trimmed()
        && credential.loginName.size() <= 254 && credential.loginName.count(u'@') == 1
        && credential.password.isEmpty()
        && credential.clientId.isEmpty() && credential.identity.isEmpty()
        && credential.refreshToken.isEmpty() && credential.dpopKey.isEmpty()
        && credential.nonce.isEmpty() && credential.oidcNonce.isEmpty()
        && credential.issuer.isEmpty() && credential.authorities.isEmpty()
        && !credential.sessionState.isEmpty() && credential.sessionState.size() <= 16384
        && passwordlessICloudSession(credential.sessionState)
        && validExperimentalAccountBinding(credential.rootBinding)
        && credential.rootBinding == icloudRootBinding(credential.loginName)
        && validExperimentalRetentionMode(connection.details.retentionMode);
}

bool exactICloudDriveReconnectCredential(const Credential &credential,
                                         const QString &appleAccount) {
    const auto password = QString::fromUtf8(credential.password);
    return credential.providerId == QStringLiteral("icloud-drive-reconnect-password")
        && credential.loginName.toCaseFolded() == appleAccount.toCaseFolded()
        && credential.loginName == credential.loginName.trimmed()
        && credential.clientId.isEmpty() && credential.identity.isEmpty()
        && credential.refreshToken.isEmpty() && credential.dpopKey.isEmpty()
        && credential.nonce.isEmpty() && credential.oidcNonce.isEmpty()
        && credential.issuer.isEmpty() && credential.authorities.isEmpty()
        && credential.sessionState.isEmpty()
        && credential.rootBinding == icloudRootBinding(credential.loginName)
        && validExperimentalAccountBinding(credential.rootBinding)
        && !credential.password.isEmpty() && credential.password.size() <= 1024
        && password.toUtf8() == credential.password
        && applePrimaryPassword(password);
}

QString bridgeFailure(ProtonBridgeCompanionError error) {
    switch (error) {
    case ProtonBridgeCompanionError::None: return {};
    case ProtonBridgeCompanionError::Cancelled: return QStringLiteral("cancelled");
    case ProtonBridgeCompanionError::NotInstalled: return QStringLiteral("companion-unavailable");
    case ProtonBridgeCompanionError::UnsafeExecutable: return QStringLiteral("unsafe-executable");
    case ProtonBridgeCompanionError::SessionOwnerMismatch: return QStringLiteral("session-owner-mismatch");
    case ProtonBridgeCompanionError::TimedOut: return QStringLiteral("timed-out");
    case ProtonBridgeCompanionError::UnsupportedVersion: return QStringLiteral("unsupported-version");
    case ProtonBridgeCompanionError::Busy: return QStringLiteral("companion-busy");
    case ProtonBridgeCompanionError::FailedToStart:
    case ProtonBridgeCompanionError::MalformedVersion:
        return QStringLiteral("invalid-response");
    }
    return QStringLiteral("invalid-response");
}

bool exactMailCredential(const Credential &credential, const MailConnection &connection,
                         const QStringList &authorities) {
    const auto password = QString::fromUtf8(credential.password);
    return credential.providerId == QStringLiteral("mail-password")
        && credential.loginName == connection.loginName && !credential.password.isEmpty()
        && credential.password.size() <= 4096 && password.toUtf8() == credential.password
        && credential.refreshToken.isEmpty() && credential.dpopKey.isEmpty()
        && credential.nonce.isEmpty() && credential.oidcNonce.isEmpty()
        && credential.issuer.isEmpty() && credential.authorities == authorities
        && credentialInput(credential.loginName, password);
}

bool exactWebDavCredential(const Credential &credential, const QString &loginName,
                           const QString &root) {
    const auto password = QString::fromUtf8(credential.password);
    return credential.providerId == QStringLiteral("webdav-password")
        && credential.loginName == loginName && credential.issuer == root
        && credential.authorities.isEmpty() && !credential.password.isEmpty()
        && credential.password.size() <= 4096 && password.toUtf8() == credential.password
        && credential.refreshToken.isEmpty() && credential.dpopKey.isEmpty()
        && credential.nonce.isEmpty() && credential.oidcNonce.isEmpty()
        && credentialInput(credential.loginName, password);
}

bool exactNextcloudCredential(const Credential &credential) {
    const auto password = QString::fromUtf8(credential.password);
    return credential.providerId == QStringLiteral("nextcloud")
        && credential.authorities.isEmpty() && credential.issuer.isEmpty()
        && credential.refreshToken.isEmpty() && credential.dpopKey.isEmpty()
        && credential.nonce.isEmpty() && credential.oidcNonce.isEmpty()
        && !credential.password.isEmpty() && credential.password.size() <= 16384
        && password.toUtf8() == credential.password
        && credentialInput(credential.loginName, password);
}

bool credentialReferenced(const AccountSnapshot &snapshot, const CredentialReference &reference) {
    for (const auto &grant : snapshot.grants) if (grant.credential == reference) return true;
    for (const auto &connection : snapshot.serviceConnections) {
        if (!connection.experimental || !connection.experimental->retainedPasswordGeneration)
            continue;
        if (CredentialReference{connection.accountId,
                *connection.experimental->retainedPasswordGeneration} == reference)
            return true;
    }
    return false;
}

QStringList emailCredentialGenerations(const AccountSnapshot &snapshot,
                                       const ServiceConnection &connection) {
    QStringList result;
    for (const auto &grantId : connection.grantIds) {
        const auto *grant = findGrant(snapshot, grantId);
        if (!grant) return {};
        result.append(grant->credential.generation);
    }
    return result;
}

void reconcileEmailConsumerBindings(AccountSnapshot &snapshot) {
    snapshot.emailConsumerBindings.removeIf([&](const EmailConsumerBinding &binding) {
        const auto *account = findAccount(snapshot, binding.accountId);
        const auto *connection = findEmailConnection(snapshot, binding.accountId);
        return !account || account->removalPending || !connection;
    });
    for (auto &binding : snapshot.emailConsumerBindings) {
        const auto *connection = findEmailConnection(snapshot, binding.accountId);
        if (!connection) continue;
        const auto generations = emailCredentialGenerations(snapshot, *connection);
        if (binding.serviceConnectionId == connection->id
            && binding.adapterKind == connection->adapter
            && binding.credentialGenerations == generations) continue;
        binding.serviceConnectionId = connection->id;
        binding.adapterKind = connection->adapter;
        binding.credentialGenerations = generations;
        binding.bindingReceipt = uuid();
        binding.generation = binding.generation == std::numeric_limits<quint32>::max()
            ? 1 : binding.generation + 1;
        // A replaced connection invalidates future leases immediately, but it
        // cannot prove that Emaild checkpointed work admitted under the old
        // receipt. Keep the binding retryable and fail closed.
        binding.activationState = QStringLiteral("pause-unconfirmed");
        binding.backgroundEnabled = false;
        binding.allowedResourceIds.clear();
        binding.sendingIdentityIds.clear();
    }
}

bool registeredRenewalPending(const AccountSnapshot &snapshot, const ServiceConnection *connection) {
    if (!connection || !connection->registered || connection->grantIds.size() != 1) return false;
    const auto *grant = findGrant(snapshot, connection->grantIds.constFirst());
    return grant && grant->renewalPending;
}

void appendCleanup(AccountSnapshot &snapshot, const CredentialReference &reference) {
    if (!validCredentialReference(reference) || credentialReferenced(snapshot, reference)) return;
    for (const auto &cleanup : snapshot.cleanupRecords)
        if (cleanup.credential == reference) return;
    snapshot.cleanupRecords.append({QStringLiteral("vault-credential"), reference});
}

bool reconnectFailure(const QString &code) {
    return code == QStringLiteral("reconnect-required")
        || code == QStringLiteral("authentication-rejected")
        || code == QStringLiteral("credentials-rejected")
        || code == QStringLiteral("invalid-credentials")
        || code == QStringLiteral("identity-mismatch")
        || code == QStringLiteral("certificate-changed")
        || code == QStringLiteral("insufficient-scope")
        || code == QStringLiteral("credentials-missing");
}

QList<CalendarSourceBinding> calendarSources(const AccountSnapshot &snapshot) {
    QList<CalendarSourceBinding> result;
    for (const auto &binding : snapshot.consumerBindings)
        if (binding.consumer == "eds-calendar") result.append(binding.sources);
    return result;
}

qsizetype calendarSourceCount(const AccountSnapshot &snapshot) {
    qsizetype result = 0;
    for (const auto &binding : snapshot.consumerBindings)
        if (binding.consumer == "eds-calendar") result += binding.sources.size();
    return result;
}

QString authTypeFor(const QString &provider, bool calendarCredential) {
    if (calendarCredential) return QStringLiteral("caldav-password");
    if (provider == "nextcloud") return QStringLiteral("nextcloud-login");
    if (provider == "google") return QStringLiteral("google-oauth");
    if (provider == "microsoft") return QStringLiteral("microsoft-oauth");
    if (provider == "fastmail") return QStringLiteral("fastmail-oauth");
    return QStringLiteral("caldav-password");
}

void eraseAccountGraph(AccountSnapshot &snapshot, const QString &accountId) {
    snapshot.accounts.removeIf([&](const AccountRecord &value) { return value.id == accountId; });
    snapshot.grants.removeIf([&](const AuthorizationGrant &value) { return value.accountId == accountId; });
    snapshot.serviceConnections.removeIf([&](const ServiceConnection &value) { return value.accountId == accountId; });
    snapshot.consumerBindings.removeIf([&](const ConsumerBinding &value) { return value.accountId == accountId; });
    snapshot.emailConsumerBindings.removeIf([&](const EmailConsumerBinding &value) {
        return value.accountId == accountId;
    });
    snapshot.cleanupRecords.removeIf([&](const CleanupRecord &value) { return value.credential.accountId == accountId; });
}

void detachAccountGraph(AccountSnapshot &snapshot, const QString &accountId) {
    snapshot.accounts.removeIf([&](const AccountRecord &value) { return value.id == accountId; });
    snapshot.grants.removeIf([&](const AuthorizationGrant &value) { return value.accountId == accountId; });
    snapshot.serviceConnections.removeIf([&](const ServiceConnection &value) { return value.accountId == accountId; });
    snapshot.cleanupRecords.removeIf([&](const CleanupRecord &value) { return value.credential.accountId == accountId; });
    snapshot.emailConsumerBindings.removeIf([&](const EmailConsumerBinding &value) {
        return value.accountId == accountId;
    });
    for (auto &binding : snapshot.consumerBindings) if (binding.accountId == accountId) {
        binding.enabled = false;
        binding.serviceConnectionId.clear();
        for (auto &source : binding.sources) source.retained = true;
    }
    snapshot.consumerBindings.removeIf([&](const ConsumerBinding &binding) {
        return binding.accountId == accountId && binding.sources.isEmpty();
    });
}

struct ServiceState {
    QString providerCapability = QStringLiteral("unknown");
    QString implementation = QStringLiteral("not-implemented");
    QString readiness = QStringLiteral("not-applicable");
    QString authorization = QStringLiteral("not-applicable");
    QString validation = QStringLiteral("not-checked");
    QString lastValidated;
    QString connectionErrorCode;
    bool consumerEnabled = false;
    QString consumerState = QStringLiteral("unavailable");
    QString syncHealth = QStringLiteral("not-running");
    QString consumerErrorCode;

    QJsonObject json() const {
        return {{"providerCapability", providerCapability}, {"implementation", implementation},
            {"readiness", readiness}, {"authorization", authorization}, {"validation", validation},
            {"lastValidated", lastValidated}, {"connectionErrorCode", connectionErrorCode},
            {"consumerEnabled", consumerEnabled}, {"consumerState", consumerState},
            {"syncHealth", syncHealth}, {"consumerErrorCode", consumerErrorCode}};
    }
};

QString offeredService(const QString &provider, const QString &kind) {
    if (kind == "calendar") {
        if (provider == "webdav" || provider == "dropbox") return QStringLiteral("not-offered");
        if (provider == "synology" || provider == "custom" || provider == "proton")
            return QStringLiteral("conditional");
        return QStringLiteral("available");
    }
    if (kind == "email") {
        if (provider == "caldav" || provider == "webdav" || provider == "dropbox")
            return QStringLiteral("not-offered");
        if (provider == "nextcloud" || provider == "synology" || provider == "custom")
            return QStringLiteral("conditional");
        return QStringLiteral("available");
    }
    if (provider == "yahoo" || provider == "caldav") return QStringLiteral("not-offered");
    if (provider == "icloud" || provider == "synology" || provider == "custom")
        return QStringLiteral("conditional");
    return QStringLiteral("available");
}

QJsonObject serviceStates(const ResolvedAccount &account, const QString &calendarState,
                          const QString &emailState, const QString &filesState,
                          const QString &sharingState, const QString &sharingError,
                          bool storeReady, bool caldavReady, bool mailReady,
                          bool webDavReady, bool sharingReady, bool registrationReady,
                          bool protonMailReady, bool protonDriveReady, bool icloudDriveReady,
                          const QDateTime &registeredCalendarChecked,
                          const QDateTime &registeredEmailChecked,
                          const QDateTime &registeredFilesChecked) {
    ServiceState calendar;
    calendar.providerCapability = offeredService(account.providerId, QStringLiteral("calendar"));
    const bool calendarImplemented = calendarProvider(account.providerId)
        || registeredKind(account.providerId, QStringLiteral("calendar"));
    calendar.implementation = calendarImplemented ? QStringLiteral("implemented") : QStringLiteral("not-implemented");
    calendar.readiness = calendarImplemented ? (storeReady && caldavReady ? QStringLiteral("ready")
                                                                            : QStringLiteral("dependency-unavailable"))
                                               : QStringLiteral("not-applicable");
    if (!storeReady) calendar.authorization = QStringLiteral("unknown");
    else if (account.removalPending) calendar.authorization = QStringLiteral("removal-pending");
    else if (account.calendar || account.registeredCalendar) calendar.authorization = reconnectFailure(calendarState)
        ? QStringLiteral("reconnect-required") : QStringLiteral("authorized");
    else calendar.authorization = calendar.providerCapability == "not-offered"
        ? QStringLiteral("not-applicable") : QStringLiteral("not-authorized");
    if (account.calendar || account.registeredCalendar) {
        const auto checked = account.calendar ? account.calendar->lastCheckedUtc : registeredCalendarChecked;
        calendar.lastValidated = checked.toUTC().toString(Qt::ISODateWithMs);
        calendar.validation = !storeReady ? QStringLiteral("failed")
            : calendarState == "connected" ? QStringLiteral("valid")
            : calendarState == "offline" ? QStringLiteral("offline")
            : calendarState == "vault-locked" || calendarState == "reconnect-required" ? QStringLiteral("blocked")
            : calendarState == "storage-error" ? QStringLiteral("failed") : QStringLiteral("not-checked");
        if (!storeReady) calendar.connectionErrorCode = QStringLiteral("storage-error");
        else if (calendarState == "offline" || calendarState == "vault-locked"
            || calendarState == "reconnect-required" || calendarState == "storage-error")
            calendar.connectionErrorCode = calendarState;
    }
    if (account.calendar) {
        calendar.consumerEnabled = account.calendarSharing;
        calendar.consumerState = storeReady && sharingReady ? sharingState : QStringLiteral("unavailable");
        calendar.consumerErrorCode = storeReady && sharingReady ? sharingError
            : account.calendarSharing ? QStringLiteral("storage-error") : QString();
        calendar.syncHealth = !storeReady || !sharingReady
            ? (account.calendarSharing ? QStringLiteral("blocked") : QStringLiteral("not-running"))
            : sharingState == "active" ? QStringLiteral("unknown")
            : sharingState == "offline" ? QStringLiteral("offline")
            : sharingState == "pause-unconfirmed" ? QStringLiteral("degraded")
            : sharingState == "backend-unavailable" || sharingState == "vault-locked"
                || sharingState == "binding-changed" || sharingState == "reconnect-required"
                ? QStringLiteral("blocked")
            : sharingState == "starting" || sharingState == "pausing" ? QStringLiteral("unknown")
            : QStringLiteral("not-running");
    } else {
        calendar.consumerState = storeReady && sharingReady && calendarImplemented
            ? QStringLiteral("off") : QStringLiteral("unavailable");
    }

    if (registeredKind(account.providerId, QStringLiteral("calendar"))) {
        // A registered API connection never implies an EDS source or sync.
        calendar.readiness = !registrationReady ? QStringLiteral("registration-unavailable")
            : storeReady ? QStringLiteral("ready") : QStringLiteral("dependency-unavailable");
        calendar.consumerEnabled = false;
        calendar.consumerState = QStringLiteral("off");
        calendar.syncHealth = QStringLiteral("not-running");
    }

    auto service = [&](const QString &kind, bool implemented, bool dependencyReady,
                       bool connected, const QDateTime &lastChecked, const QString &state) {
        ServiceState value;
        value.providerCapability = offeredService(account.providerId, kind);
        value.implementation = implemented ? QStringLiteral("implemented") : QStringLiteral("not-implemented");
        value.readiness = !implemented ? QStringLiteral("not-applicable")
            : storeReady && dependencyReady ? QStringLiteral("ready") : QStringLiteral("dependency-unavailable");
        value.authorization = !storeReady && value.providerCapability != "not-offered" ? QStringLiteral("unknown")
            : account.removalPending ? QStringLiteral("removal-pending")
            : value.providerCapability == "not-offered" ? QStringLiteral("not-applicable")
            : connected ? (reconnectFailure(state) ? QStringLiteral("reconnect-required")
                                                   : QStringLiteral("authorized"))
            : QStringLiteral("not-authorized");
        if (connected) {
            value.lastValidated = lastChecked.toUTC().toString(Qt::ISODateWithMs);
            if (!storeReady) value.validation = QStringLiteral("failed");
            else if (state == QStringLiteral("connected")) value.validation = QStringLiteral("valid");
            else if (state == QStringLiteral("saved")) value.validation = QStringLiteral("not-checked");
            else if (state == QStringLiteral("offline") || state == QStringLiteral("network")
                || state == QStringLiteral("tls") || state == QStringLiteral("tls-error")
                || state == QStringLiteral("server-unavailable") || state == QStringLiteral("timed-out"))
                value.validation = QStringLiteral("offline");
            else if (state == QStringLiteral("vault-locked") || reconnectFailure(state)
                || state == QStringLiteral("authentication-method-unavailable")
                || state == QStringLiteral("starttls-unavailable"))
                value.validation = QStringLiteral("blocked");
            else value.validation = QStringLiteral("failed");
            if (!storeReady) value.connectionErrorCode = QStringLiteral("storage-error");
            else if (state != QStringLiteral("saved") && state != QStringLiteral("connected")
                     && state != QStringLiteral("not-connected")) value.connectionErrorCode = state;
        }
        // No Email or Files consumer is enabled, so report the deliberate
        // off state without implying mail sync or a mounted filesystem exists.
        value.consumerEnabled = false;
        value.consumerState = QStringLiteral("off");
        value.syncHealth = QStringLiteral("not-running");
        return value;
    };
    // Fastmail's CalDAV and password-based accounts have no JMAP registration.
    // A saved IMAP connection keeps its method even on a browser identity.
    const bool emailRegistered = registeredKind(account.providerId, QStringLiteral("email"))
        && (account.providerId != QStringLiteral("fastmail")
            || (!account.email && account.server == QStringLiteral("https://api.fastmail.com")));
    const bool filesRegistered = registeredKind(account.providerId, QStringLiteral("files"));
    const bool proton = account.providerId == QStringLiteral("proton");
    auto email = service(QStringLiteral("email"), mailProvider(account.providerId) || emailRegistered || proton,
        emailRegistered ? registrationReady : account.providerId == QStringLiteral("proton") ? protonMailReady : mailReady,
        account.email.has_value() || account.registeredEmail.has_value() || account.companionEmail.has_value(),
        account.email ? account.email->lastCheckedUtc : registeredEmailChecked, emailState);
    if (account.emailConsumer) {
        const bool retained = account.emailConsumer->activationState
            == QStringLiteral("off-retained");
        email.consumerEnabled = !retained;
        email.consumerState = retained ? QStringLiteral("off")
            : account.emailConsumer->activationState == QStringLiteral("active")
                ? QStringLiteral("starting") : account.emailConsumer->activationState;
        email.syncHealth = account.emailConsumer->activationState == QStringLiteral("active")
            ? QStringLiteral("unknown") : QStringLiteral("not-running");
    }
    const bool icloud = account.providerId == QStringLiteral("icloud");
    auto files = service(QStringLiteral("files"), filesProvider(account.providerId) || filesRegistered || proton || icloud,
        filesRegistered ? registrationReady : proton ? protonDriveReady : icloud ? icloudDriveReady : webDavReady,
        account.files.has_value() || account.registeredFiles.has_value() || account.companionFiles.has_value()
            || account.experimentalFiles.has_value(),
        account.files ? account.files->lastCheckedUtc
            : account.experimentalFiles ? account.experimentalFiles->lastCheckedUtc : registeredFilesChecked,
        filesState);
    if (icloud) files.implementation = QStringLiteral("experimental");
    if (storeReady && account.providerId == QStringLiteral("microsoft")) {
        // Older registries could retain consent without a drive. Keep the grant
        // usable for a fresh check, but never advertise a validated drive.
        const bool missingDrive = account.registeredFiles && account.registeredFiles->resourceId.isEmpty()
            && filesState == QStringLiteral("saved");
        if (missingDrive || filesState == QStringLiteral("drive-unavailable")
            || filesState == QStringLiteral("drive-changed")) {
            files.validation = QStringLiteral("failed");
            files.connectionErrorCode = filesState == QStringLiteral("drive-changed")
                ? QStringLiteral("identity-mismatch") : QStringLiteral("discovery-unavailable");
        }
    }
    if (emailRegistered && !registrationReady) email.readiness = QStringLiteral("registration-unavailable");
    if (filesRegistered && !registrationReady) files.readiness = QStringLiteral("registration-unavailable");
    auto emailJson = email.json();
    emailJson.insert(QStringLiteral("consumerProfileId"),
        account.emailConsumer ? account.emailConsumer->profileId : QString());
    emailJson.insert(QStringLiteral("consumerAdapter"),
        account.emailConsumer ? account.emailConsumer->adapterKind : QString());
    emailJson.insert(QStringLiteral("consumerBindingReceipt"),
        account.emailConsumer ? account.emailConsumer->bindingReceipt : QString());
    emailJson.insert(QStringLiteral("consumerGeneration"),
        account.emailConsumer ? QString::number(account.emailConsumer->generation)
                              : QStringLiteral("0"));
    emailJson.insert(QStringLiteral("activationState"),
        account.emailConsumer ? account.emailConsumer->activationState
                              : QStringLiteral("off"));
    emailJson.insert(QStringLiteral("backgroundEnabled"),
        account.emailConsumer && account.emailConsumer->backgroundEnabled);
    emailJson.insert(QStringLiteral("retainedProfile"), account.emailConsumer
        && account.emailConsumer->activationState == QStringLiteral("off-retained"));
    // Account authorization currently validates the mailbox endpoint/resource
    // only. Emaild has not requested mailbox listings or message metadata yet.
    emailJson.insert(QStringLiteral("mailboxMetadataState"), QStringLiteral("not-requested"));
    return {{"calendar", calendar.json()}, {"email", emailJson}, {"files", files.json()}};
}
}

struct AccountsService::Operation {
    quint64 generation = 0;
    QString id, owner, kind, accountId, server, providerId, endpointInput, serviceKind;
    ResolvedAccount candidate;
    AccountSnapshot candidateSnapshot;
    Credential calendarCredential;
    CredentialReference stagedReference;
    CredentialReference icloudRetainedReference;
    QString replacedGeneration;
    MailConnection incomingMail;
    MailConnection outgoingMail;
    MailProbeResult incomingProbe;
    MailProbeResult outgoingProbe;
    QString filesPreset;
    Credential filesCredential;
    Credential icloudCredential;
    Credential icloudReconnectCredential;
    QByteArray icloudAuthenticationPassword;
    QString icloudAppleAccount;
    std::optional<ICloudDriveChallengeKind> icloudChallenge;
    bool icloudSmsAlternative = false;
    CompanionServiceDetails companion;
    QList<CredentialReference> stagedReferences;
    QList<CredentialReference> replacedReferences;
    QList<CredentialReference> readReferences;
    QList<Credential> serviceCredentials;
    EmailCredentialLease::Granted apiLease;
    EmailApiLeaseCompletion apiLeaseCompleted;
    std::function<void(QByteArray)> driveCompleted;
    qint64 driveTokenExpiry = 0;
    bool staged = false;
    bool committed = false;
    bool cancelled = false;
    bool timedOut = false;
    bool sharingWait = false;
    bool createdAccount = false;
    bool reusePrimary = false;
    bool incomingReady = false;
    bool mailShared = false;
    bool icloudRetainPrimaryPassword = false;
    ~Operation() {
        EmailCredentialLease::clearGranted(apiLease);
        calendarCredential.password.fill('\0');
        filesCredential.password.fill('\0');
        filesCredential.sessionState.fill('\0');
        icloudCredential.password.fill('\0');
        icloudCredential.sessionState.fill('\0');
        icloudReconnectCredential.password.fill('\0');
        icloudReconnectCredential.sessionState.fill('\0');
        icloudAuthenticationPassword.fill('\0');
        icloudCredential.loginName.fill(QChar{});
        icloudReconnectCredential.loginName.fill(QChar{});
        icloudAppleAccount.fill(QChar{});
        for (auto &credential : serviceCredentials) {
            credential.password.fill('\0');
            credential.refreshToken.fill('\0');
            credential.dpopKey.fill('\0');
            credential.sessionState.fill('\0');
            credential.loginName.fill(QChar{});
            credential.nonce.fill(QChar{});
            credential.oidcNonce.fill(QChar{});
        }
    }
};

AccountsService::AccountsService(QDBusConnection bus, QString registry,
        std::shared_ptr<CredentialVault> vault, NextcloudProvider *provider, QObject *parent, GoogleProvider *google,
        MicrosoftProvider *microsoft, FastmailProvider *fastmail, CalDavProvider *caldav,
        std::shared_ptr<MailProbe> mailProbe, WebDavProvider *webdav, DropboxProvider *dropbox,
        ProtonBridgeCompanion *protonBridge, ProtonDriveCompanion *protonDrive,
        ICloudDriveAdapter *icloudDrive, EmailConsumerBridge *emailConsumerBridge)
    : QObject(parent), bus_(std::move(bus)), store_(std::move(registry)),
      vault_(vault ? std::move(vault) : std::make_shared<SecretServiceVault>()),
      provider_(provider ? provider : new NextcloudProvider(this)),
      google_(google ? google : new GoogleProvider(this)),
      microsoft_(microsoft ? microsoft : new MicrosoftProvider(this)),
      fastmail_(fastmail ? fastmail : new FastmailProvider(this)),
      caldav_(caldav ? caldav : new CalDavProvider(this)),
      mailProbe_(mailProbe ? std::move(mailProbe) : std::make_shared<MailProbe>()),
      webdav_(webdav ? webdav : new WebDavProvider(this)),
      dropbox_(dropbox ? dropbox : new DropboxProvider(this)),
      protonBridge_(protonBridge ? protonBridge : new ProtonBridgeCompanion({}, this)),
      protonDrive_(protonDrive ? protonDrive : new ProtonDriveCompanion(this)),
      icloudDrive_(icloudDrive ? icloudDrive : new ICloudDriveAdapter(this)),
      emailConsumerBridge_(emailConsumerBridge ? emailConsumerBridge
          : new DbusEmailConsumerBridge(bus_, this)) {
    const auto loaded = store_.load();
    storeReady_ = loaded.status == StoreStatus::Ready;
    if (storeReady_) saved_ = loaded.snapshot;
    connect(emailConsumerBridge_, &EmailConsumerBridge::ownerAvailable,
            this, &AccountsService::replayEmailConsumerBindings);
    if (storeReady_) {
        auto recovered = saved_;
        bool interruptedPause = false;
        for (auto &binding : recovered.emailConsumerBindings) {
            if (binding.activationState != QStringLiteral("pausing")) continue;
            binding.activationState = QStringLiteral("pause-unconfirmed");
            binding.backgroundEnabled = false;
            interruptedPause = true;
        }
        if (interruptedPause && !save(recovered)) storeReady_ = false;
    }
    calendarBridge_ = std::make_unique<CalendarBridge>(vault_, this);
    connect(calendarBridge_.get(), &CalendarBridge::sourceChanged, this, &AccountsService::calendarSourceChanged);
    sharingDeadline_.setSingleShot(true);
    sharingDeadline_.setInterval(50000);
    connect(&sharingDeadline_, &QTimer::timeout, this, [this] {
        if (operation_ && operation_->sharingWait) {
            const auto account = resolveAccount(saved_, operation_->accountId);
            finish(account && account->calendarSharing ? "backend-unavailable" : "pause-unconfirmed");
        }
    });
    if (storeReady_) {
        sharingReady_ = calendarSourceCount(saved_) == 0;
        if (!sharingReady_) {
            auto resumed = saved_;
            for (auto &binding : resumed.consumerBindings) for (auto &source : binding.sources)
                source.syncState = (calendarBindingAuthorized(resumed, source) ? "active:" : "paused:") + uuid();
            if (save(resumed)) {
                sharingReady_ = true;
                calendarBridge_->update(saved_);
            } else {
                // The cross-restart request tokens were not durably rotated.
                // Keep accounts readable after ordinary I/O failures, but never
                // seed the bridge with the stale persisted authorization tuple.
                sharingReady_ = false;
                calendarBridge_->deny();
            }
        }
    }
    workers_.setMaxThreadCount(1);
    vaultDeadline_.setSingleShot(true);
    vaultDeadline_.setInterval(60000);
    connect(&vaultDeadline_, &QTimer::timeout, this, [this] {
        if (operation_) operation_->timedOut = true;
        cancelVaultOperation(cancellation_);
    });
    connect(provider_, &NextcloudProvider::authorizationRequired, this, [this](const QUrl &url) {
        if (operation_ && !operation_->cancelled)
            emit authorizationRequested(operation_->owner, operation_->id, url.toString(QUrl::FullyEncoded));
    });
    connect(provider_, &NextcloudProvider::authenticated, this, &AccountsService::loginAuthenticated);
    connect(provider_, &NextcloudProvider::checked, this, &AccountsService::checked);
    connect(provider_, &NextcloudProvider::failed, this, &AccountsService::providerFailed);
    connect(google_, &GoogleProvider::authorizationRequired, this, [this](const QUrl &url) {
        if (operation_ && operation_->providerId == "google" && !operation_->cancelled)
            emit authorizationRequested(operation_->owner, operation_->id, url.toString(QUrl::FullyEncoded));
    });
    connect(google_, &GoogleProvider::authenticated, this,
        [this](const QString &identity, const QString &name, bool verified, const QStringList &scopes, const Credential &credential) {
            oauthAuthenticated("google", identity, name, verified, scopes, credential);
        });
    connect(google_, &GoogleProvider::failed, this, &AccountsService::providerFailed);
    connect(google_, &GoogleProvider::serviceAuthorized, this, &AccountsService::registeredServiceAuthorized);
    connect(microsoft_, &MicrosoftProvider::authorizationRequired, this, [this](const QUrl &url) {
        if (operation_ && operation_->providerId == "microsoft" && !operation_->cancelled)
            emit authorizationRequested(operation_->owner, operation_->id, url.toString(QUrl::FullyEncoded));
    });
    connect(microsoft_, &MicrosoftProvider::authenticated, this,
        [this](const QString &identity, const QString &name, bool verified, const QStringList &scopes, const Credential &credential) {
            oauthAuthenticated("microsoft", identity, name, verified, scopes, credential);
        });
    connect(microsoft_, &MicrosoftProvider::failed, this, &AccountsService::providerFailed);
    connect(microsoft_, &MicrosoftProvider::serviceAuthorized, this, &AccountsService::registeredServiceAuthorized);
    connect(fastmail_, &FastmailProvider::authorizationRequired, this, [this](const QUrl &url) {
        if (operation_ && operation_->providerId == "fastmail" && !operation_->cancelled)
            emit authorizationRequested(operation_->owner, operation_->id, url.toString(QUrl::FullyEncoded));
    });
    connect(fastmail_, &FastmailProvider::authenticated, this,
        [this](const QString &identity, const QString &name, bool verified, const QStringList &scopes, const Credential &credential) {
            oauthAuthenticated("fastmail", identity, name, verified, scopes, credential);
        });
    connect(fastmail_, &FastmailProvider::failed, this, &AccountsService::providerFailed);
    connect(fastmail_, &FastmailProvider::serviceAuthorized, this, &AccountsService::registeredServiceAuthorized);
    connect(dropbox_, &DropboxProvider::authorizationRequired, this, [this](const QUrl &url) {
        if (operation_ && operation_->providerId == QStringLiteral("dropbox") && !operation_->cancelled)
            emit authorizationRequested(operation_->owner, operation_->id, url.toString(QUrl::FullyEncoded));
    });
    connect(dropbox_, &DropboxProvider::serviceAuthorized, this, &AccountsService::registeredServiceAuthorized);
    connect(dropbox_, &DropboxProvider::failed, this, &AccountsService::providerFailed);
    connect(protonBridge_, &ProtonBridgeCompanion::qualificationFinished,
        this, &AccountsService::protonBridgeQualified);
    connect(protonDrive_, &ProtonDriveCompanion::checked, this, &AccountsService::protonDriveChecked);
    connect(protonDrive_, &ProtonDriveCompanion::failed, this, &AccountsService::protonDriveFailed);
    connect(icloudDrive_, &ICloudDriveAdapter::challengeRequested,
        this, &AccountsService::icloudDriveChallenge);
    connect(icloudDrive_, &ICloudDriveAdapter::completed,
        this, &AccountsService::icloudDriveCompleted);
    connect(icloudDrive_, &ICloudDriveAdapter::failed,
        this, &AccountsService::icloudDriveFailed);
    connect(caldav_, &CalDavProvider::discovered, this, &AccountsService::calendarDiscovered);
    connect(caldav_, &CalDavProvider::failed, this, &AccountsService::providerFailed);
    connect(webdav_, &WebDavProvider::discovered, this, &AccountsService::webDavDiscovered);
    connect(webdav_, &WebDavProvider::failed, this, &AccountsService::webDavFailed);
    connect(this, &AccountsService::authorizationRequested, this,
        [this](const QString &owner, const QString &id, const QString &url) {
            if (owner == "local") return;
            auto signal = QDBusMessage::createTargetedSignal(owner, objectPath, interface, "AuthorizationRequired");
            signal.setArguments({id, url});
            bus_.send(signal);
        });
    connect(this, &AccountsService::operationCompleted, this,
        [this](const QString &owner, const QString &id, const QString &code, const QString &accountId) {
            if (owner == "local") return;
            auto signal = QDBusMessage::createTargetedSignal(owner, objectPath, interface, "OperationFinished");
            signal.setArguments({id, code, accountId});
            bus_.send(signal);
        });
    connect(this, &AccountsService::icloudDriveChallengeRequested, this,
        [this](const QString &owner, const QString &id, const QString &challenge,
               const QString &hint) {
            if (owner == QStringLiteral("local")) return;
            auto signal = QDBusMessage::createTargetedSignal(
                owner, objectPath, interface, QStringLiteral("ICloudDriveChallenge"));
            signal.setArguments({id, challenge, hint});
            bus_.send(signal);
        });
    bus_.connect("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "NameOwnerChanged", this, SLOT(ownerChanged(QString,QString,QString)));
}

AccountsService::~AccountsService() {
    calendarBridge_.reset();
    provider_->cancel();
    google_->cancel();
    microsoft_->cancel();
    fastmail_->cancel();
    caldav_->cancel();
    webdav_->cancel();
    dropbox_->cancel();
    protonBridge_->cancel();
    protonDrive_->cancel();
    icloudDrive_->cancel();
    cancelVaultOperation(cancellation_);
    workers_.waitForDone();
}

AccountSnapshot AccountsService::credentialLeaseSnapshot() const
{
    return storeReady_ ? saved_ : AccountSnapshot{};
}

bool AccountsService::requestDriveCredential(const QString &connectionId,
                                             std::function<void(QByteArray)> completed)
{
    if (!completed || !storeReady_ || operation_ || queuedRemoval_)
        return false;
    const auto *connection = findServiceConnection(saved_, connectionId);
    if (!connection || connection->kind != "files" || connection->grantIds.size() != 1)
        return false;
    const auto *record = findAccount(saved_, connection->accountId);
    const auto *grant = findGrant(saved_, connection->grantIds.first());
    if (!record || record->removalPending || !grant || grant->renewalPending
        || grant->accountId != record->id)
        return false;
    if (connection->registered) {
        if (connection->registered->resourceId.isEmpty()
            || !checkRegisteredService(uuid(), record->id, "files"))
            return false;
        operation_->driveCompleted = std::move(completed);
        return true;
    }
    if (!connection->files || !admit(uuid(), "check-files", record->id))
        return false;
    operation_->driveCompleted = std::move(completed);
    const auto &endpoint = connection->files->endpoint;
    operation_->server = endpoint.server;
    operation_->reusePrimary = grant->authType == "nextcloud-login";
    operation_->readReferences = {grant->credential};
    readFilesCredential();
    return true;
}

bool AccountsService::requestEmailApiLease(const EmailCredentialLease::Request &request,
                                            EmailApiLeaseCompletion completed)
{
    if (!completed || !storeReady_ || operation_ || queuedRemoval_)
        return false;
    QString accountId;
    auto lease = prepareEmailApiLease(saved_, request, &accountId);
    if (!lease || !checkRegisteredService(request.requestId, accountId, QStringLiteral("email")))
        return false;
    // checkRegisteredService schedules the first vault operation on the next
    // event turn. Keep the same serialized renewal and crash recovery path as
    // Settings, with a private completion and no interactive keyring prompts.
    operation_->apiLease = std::move(*lease);
    operation_->apiLeaseCompleted = std::move(completed);
    return true;
}

QString AccountsService::caller() const { return calledFromDBus() ? message().service() : QStringLiteral("local"); }
bool AccountsService::reject(const QString &name, const QString &text) {
    if (calledFromDBus()) sendErrorReply(interface + ".Error." + name, text);
    return false;
}
int AccountsService::indexOf(const QString &id) const {
    for (int i = 0; i < saved_.accounts.size(); ++i) if (saved_.accounts[i].id == id) return i;
    return -1;
}
bool AccountsService::save(AccountSnapshot candidate) {
    lastSaveMayHaveCommitted_ = false;
    if (!storeReady_) return false;
    reconcileEmailConsumerBindings(candidate);
    const auto result = store_.save(candidate);
    if (result == StoreStatus::DurabilityUnknown) {
        // Rename succeeded, but directory synchronization did not. Preserve all
        // possibly active credentials and stop mutations until a fresh load.
        saved_ = candidate;
        lastSaveMayHaveCommitted_ = true;
        storeReady_ = false;
        sharingReady_ = false;
        if (calendarBridge_) calendarBridge_->deny();
        return false;
    }
    if (result != StoreStatus::Ready) return false;
    saved_ = candidate;
    // A failed startup rotation remains fail closed for this process. An
    // unrelated later save must not revive the bridge with stale tokens.
    if (calendarBridge_ && sharingReady_) calendarBridge_->update(saved_);
    // An API renewal only rotates the private vault reference. Emaild is
    // already waiting for that lease and its consumer binding is unchanged.
    if (emailConsumerBridge_
        && (!operation_ || (!operation_->apiLeaseCompleted && !operation_->driveCompleted
            && operation_->kind != QStringLiteral("email-consumer-state"))))
        QTimer::singleShot(0, this, &AccountsService::replayEmailConsumerBindings);
    return true;
}

void AccountsService::replayEmailConsumerBindings()
{
    ++emailReplaySerial_;
    emailReplayAccounts_.clear();
    emailReplayIndex_ = 0;
    if (!storeReady_ || !emailConsumerBridge_) return;
    for (const auto &binding : saved_.emailConsumerBindings) {
        if (binding.activationState == QStringLiteral("pausing")) continue;
        emailReplayAccounts_.append(binding.accountId);
    }
    replayNextEmailConsumerBinding(emailReplaySerial_);
}

void AccountsService::replayNextEmailConsumerBinding(quint64 serial)
{
    if (serial != emailReplaySerial_ || !emailConsumerBridge_) return;
    // Only the order is queued. The grant can change while an earlier
    // account is still waiting for Emaild to acknowledge its binding.
    while (emailReplayIndex_ < emailReplayAccounts_.size()) {
        const auto *binding = findEmailConsumerBinding(saved_, emailReplayAccounts_.at(emailReplayIndex_++));
        if (!binding || binding->activationState == QStringLiteral("pausing")) continue;
        reconcileEmailBinding(uuid(), *binding,
            [this, serial](EmailReconcileResult) { replayNextEmailConsumerBinding(serial); });
        return;
    }
}

void AccountsService::reconcileEmailBinding(
    const QString &requestId, const EmailConsumerBinding &binding,
    std::function<void(EmailReconcileResult)> completed)
{
    const auto *account = findAccount(saved_, binding.accountId);
    if (!account) {
        QTimer::singleShot(0, this,
            [completed = std::move(completed)]() mutable {
                completed({false, QStringLiteral("binding-changed")});
            });
        return;
    }
    emailConsumerBridge_->reconcile(requestId, binding, account->providerId, account->displayName,
        [service = QPointer<AccountsService>(this)](const EmailConsumerBinding &queued) {
            if (!service) return false;
            const auto *current = findEmailConsumerBinding(service->saved_, queued.accountId);
            return current && *current == queued;
        }, std::move(completed));
}

QString AccountsService::GetSnapshot() const {
    QJsonArray rows;
    for (const auto &storedAccount : saved_.accounts) {
        const auto resolved = resolveAccount(saved_, storedAccount.id);
        if (!resolved) continue; // A valid normalized snapshot always resolves.
        const auto &account = *resolved;
        // A new account is not published as saved before its vault write commits.
        if (operation_ && (operation_->kind == "add" || operation_->createdAccount) && operation_->staged &&
            !operation_->committed && account.id == operation_->accountId) continue;
        QString state = status_.value(account.id, "saved");
        if (account.removalPending) state = "removal-pending";
        else if (account.renewalPending) state = "reconnect-required";
        else for (const auto &cleanup : saved_.cleanupRecords)
            if (cleanup.credential.accountId == account.id) { state = "cleanup-required"; break; }
        if (!storeReady_) state = "storage-error";
        QJsonValue calendar = QJsonValue::Null;
        if (account.calendar) {
            QJsonArray calendars;
            for (const auto &collection : account.calendar->calendars)
                calendars.append(QJsonObject{{"url", collection.url}, {"displayName", collection.displayName}});
            calendar = QJsonObject{{"server", account.calendar->server}, {"principal", account.calendar->principalUrl},
                {"home", account.calendar->calendarHomeUrl}, {"calendars", calendars},
                {"lastChecked", account.calendar->lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)}};
        }
        if (const auto *connection = findCalendarConnection(saved_, account.id);
            connection && connection->registered) calendar = registeredProjection(*connection);
        QJsonValue email = QJsonValue::Null;
        if (account.email) {
            const auto endpoint = [](const StoredMailEndpoint &value) {
                return QJsonObject{{"protocol", value.protocol}, {"host", value.host},
                    {"port", value.port}, {"security", value.transport == QStringLiteral("tls")
                        ? QStringLiteral("implicit-tls") : QStringLiteral("starttls-required")},
                    {"loginName", value.loginName}, {"authentication", QStringLiteral("password")}};
            };
            email = QJsonObject{{"incoming", endpoint(account.email->incoming.endpoint)},
                {"outgoing", endpoint(account.email->outgoing.endpoint)},
                {"lastChecked", account.email->lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)}};
        }
        if (const auto *connection = findEmailConnection(saved_, account.id);
            connection && connection->registered) email = registeredProjection(*connection);
        if (const auto *connection = findEmailConnection(saved_, account.id);
            connection && connection->companion && connection->email) {
            auto projected = companionProjection(*connection);
            const auto endpoint = [](const StoredMailEndpoint &value) {
                return QJsonObject{{"protocol", value.protocol}, {"host", value.host},
                    {"port", value.port}, {"security", value.transport == QStringLiteral("tls")
                        ? QStringLiteral("implicit-tls") : QStringLiteral("starttls-required")},
                    {"loginName", value.loginName}, {"authentication", QStringLiteral("password")}};
            };
            projected.insert(QStringLiteral("incoming"), endpoint(connection->email->incoming));
            projected.insert(QStringLiteral("outgoing"), endpoint(connection->email->outgoing));
            email = projected;
        }
        QJsonValue files = QJsonValue::Null;
        if (account.files) {
            const auto quota = [](const std::optional<quint64> &value) {
                return QJsonValue(value ? QString::number(*value) : QString());
            };
            files = QJsonObject{{"root", account.files->details.endpoint.server},
                {"loginName", account.files->details.endpoint.loginName},
                {"displayName", account.files->details.displayName},
                {"davCompliance", QJsonArray::fromStringList(account.files->details.davCompliance)},
                {"methods", QJsonArray::fromStringList(account.files->details.methods)},
                {"quotaAvailableBytes", quota(account.files->details.quotaAvailable)},
                {"quotaUsedBytes", quota(account.files->details.quotaUsed)},
                {"lastChecked", account.files->lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)}};
        }
        if (const auto *connection = findFilesConnection(saved_, account.id);
            connection && connection->registered) files = registeredProjection(*connection);
        if (const auto *connection = findFilesConnection(saved_, account.id);
            connection && connection->companion) files = companionProjection(*connection);
        if (const auto *connection = findFilesConnection(saved_, account.id);
            connection && connection->experimental) files = experimentalProjection(*connection);
        rows.append(QJsonObject{{"id", account.id}, {"provider", account.providerId},
            {"server", account.server}, {"identity", account.identity}, {"displayName", account.displayName},
            {"emailVerified", account.emailVerified},
            {"status", state}, {"lastChecked", account.lastCheckedUtc.isValid()
                ? account.lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs) : QString()},
            {"busy", operation_ && operation_->accountId == account.id},
            {"removalPending", account.removalPending}, {"calendar", calendar}, {"email", email},
            {"files", files},
            {"calendarStatus", account.calendar || account.registeredCalendar
                ? calendarStatus_.value(account.id, "saved") : "not-connected"},
            {"calendarOnly", calendarAccount(account)}});
        QString sharingStatus = account.calendarSharing ? "starting" : "off";
        QString sharingError;
        bool anySource = false;
        int sharingPriority = -1;
        for (const auto &source : calendarSources(saved_)) {
            if (source.accountId != account.id) continue;
            anySource = true;
            const auto state = sourceReceipts_.value(source.sourceUid) == source.syncState
                ? sourceStatus_.value(source.sourceUid) : source.syncState.startsWith("active:") ? "starting" : "pausing";
            const auto error = sourceReceipts_.value(source.sourceUid) == source.syncState
                ? sourceErrors_.value(source.sourceUid) : QString();
            const int priority = !error.isEmpty() ? 4 : state == "starting" || state == "pausing" ? 3 : state == "active" ? 2 : 1;
            if (priority > sharingPriority) {
                sharingStatus = state;
                sharingError = error;
                sharingPriority = priority;
            }
        }
        if (!anySource) sharingStatus = "off";
        if (account.calendarSharing && (!storeReady_ || !sharingReady_)) {
            sharingStatus = "unavailable";
            sharingError = "storage-error";
        }
        auto row = rows.takeAt(rows.size() - 1).toObject();
        row.insert("calendarSharing", QJsonObject{{"enabled", account.calendarSharing}, {"status", sharingStatus}, {"errorCode", sharingError}});
        row.insert("services", serviceStates(account,
            registeredRenewalPending(saved_, findCalendarConnection(saved_, account.id))
                ? QStringLiteral("reconnect-required")
                : calendarStatus_.value(account.id, account.calendar || account.registeredCalendar ? "saved" : "not-connected"),
            registeredRenewalPending(saved_, findEmailConnection(saved_, account.id))
                ? QStringLiteral("reconnect-required")
                : emailStatus_.value(account.id, account.email || account.registeredEmail || account.companionEmail ? "saved" : "not-connected"),
            registeredRenewalPending(saved_, findFilesConnection(saved_, account.id))
                ? QStringLiteral("reconnect-required")
                : filesStatus_.value(account.id, account.files || account.registeredFiles
                    || account.companionFiles || account.experimentalFiles ? "saved" : "not-connected"),
            sharingStatus, sharingError, storeReady_, true, bool(mailProbe_), bool(webdav_), sharingReady_,
            account.providerId == QStringLiteral("google") ? google_->configured() && account.clientId == google_->clientId()
                : account.providerId == QStringLiteral("microsoft") ? microsoft_->configured() && account.clientId == microsoft_->clientId()
                : account.providerId == QStringLiteral("fastmail") ? fastmail_->configured() && account.clientId == fastmail_->clientId()
                : account.providerId == QStringLiteral("dropbox") ? dropbox_->configured()
                    && validDropboxClientId(dropbox_->clientId()) && account.clientId == dropbox_->clientId()
                : true,
            protonBridge_->available(), protonDrive_->available(),
            icloudDrive_->availability().available,
            account.registeredCalendar && findCalendarConnection(saved_, account.id)
                ? findCalendarConnection(saved_, account.id)->lastCheckedUtc : QDateTime{},
            (account.registeredEmail || account.companionEmail) && findEmailConnection(saved_, account.id)
                ? findEmailConnection(saved_, account.id)->lastCheckedUtc : QDateTime{},
            (account.registeredFiles || account.companionFiles || account.experimentalFiles)
                    && findFilesConnection(saved_, account.id)
                ? findFilesConnection(saved_, account.id)->lastCheckedUtc : QDateTime{}));
        rows.append(row);
    }
    QJsonArray sources;
    for (const auto &source : calendarSources(saved_)) {
        const bool current = sourceReceipts_.value(source.sourceUid) == source.syncState;
        const bool bridgeReady = storeReady_ && sharingReady_;
        sources.append(QJsonObject{{"sourceUid", source.sourceUid}, {"accountId", source.accountId},
            {"accountName", source.accountName}, {"displayName", source.displayName}, {"provider", source.providerId},
            {"url", source.url}, {"loginName", source.loginName}, {"syncState", source.syncState}, {"retained", source.retained},
            {"status", !bridgeReady ? (source.syncState.startsWith("active:") ? "backend-unavailable" : "pause-unconfirmed")
                                     : current ? sourceStatus_.value(source.sourceUid)
                                               : source.syncState.startsWith("active:") ? "starting" : "pausing"},
            {"errorCode", !bridgeReady ? QStringLiteral("storage-error")
                                        : current ? sourceErrors_.value(source.sourceUid) : QString()}});
    }
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"version", 1}, {"serviceModelVersion", 6},
        {"storeState", storeReady_ ? "ready" : "unavailable"},
        {"errorCode", storeReady_ ? "" : "store-unavailable"},
        {"accounts", rows}, {"busy", bool(operation_)}, {"googleAvailable", google_->configured()},
        {"microsoftAvailable", microsoft_->configured()}, {"fastmailAvailable", fastmail_->configured()},
        {"dropboxAvailable", dropbox_->configured() && validDropboxClientId(dropbox_->clientId())},
        {"protonMailAvailable", protonBridge_->available()},
        {"protonDriveAvailable", protonDrive_->available()},
        {"icloudDriveAvailable", icloudDrive_->availability().available},
        {"caldavAvailable", true}, {"calendarSharingAvailable", storeReady_ && sharingReady_},
        {"calendarSources", sources}}).toJson(QJsonDocument::Compact));
}
void AccountsService::publish() { emit SnapshotChanged(GetSnapshot()); }

bool AccountsService::admit(const QString &id, const QString &kind, const QString &accountId) {
    if (!validAccountId(id)) return reject("InvalidRequest", "A valid request identifier is required.");
    if (!storeReady_) return reject("Unavailable", "The local account records could not be read safely.");
    if (operation_ || queuedRemoval_) return reject("Busy", "An account operation is already running.");
    operation_ = std::make_unique<Operation>();
    operation_->generation = ++generation_;
    operation_->id = id;
    operation_->owner = caller();
    operation_->kind = kind;
    operation_->accountId = accountId;
    publish();
    return true;
}

QString AccountsService::vaultError(VaultStatus status) {
    switch (status) {
    case VaultStatus::Ready: return {};
    case VaultStatus::Locked: return "vault-locked";
    case VaultStatus::Unavailable: return "vault-unavailable";
    case VaultStatus::Cancelled: return "cancelled";
    case VaultStatus::NotFound: return "credentials-missing";
    default: return "vault-error";
    }
}

void AccountsService::vaultWork(std::function<VaultResult(CredentialVault &, GCancellable *)> work,
                               std::function<void(VaultResult)> completed) {
    Q_ASSERT(!vaultBusy_ && operation_);
    vaultBusy_ = true;
    cancellation_ = makeVaultCancellation();
    const auto cancellation = cancellation_;
    const auto vault = vault_;
    vaultDeadline_.start();
    workers_.start(QRunnable::create([this, vault, cancellation, work = std::move(work), completed = std::move(completed)]() mutable {
        auto value = work(*vault, cancellation.get());
        QMetaObject::invokeMethod(this, [this, completed = std::move(completed), value = std::move(value)]() mutable {
            vaultDeadline_.stop();
            vaultBusy_ = false;
            cancellation_.reset();
            if (operation_) completed(std::move(value));
        }, Qt::QueuedConnection);
    }));
}

void AccountsService::mailWork(const MailConnection &connection, QByteArray password,
                               std::function<void(MailProbeResult)> completed) {
    Q_ASSERT(!vaultBusy_ && operation_ && mailProbe_);
    vaultBusy_ = true;
    cancellation_ = makeVaultCancellation();
    const auto cancellation = cancellation_;
    const auto probe = mailProbe_;
    vaultDeadline_.start();
    workers_.start(QRunnable::create([this, probe, cancellation, connection, password = std::move(password),
                                      completed = std::move(completed)]() mutable {
        auto value = probe->probe(connection, std::move(password), cancellation.get());
        QMetaObject::invokeMethod(this, [this, completed = std::move(completed), value = std::move(value)]() mutable {
            vaultDeadline_.stop();
            vaultBusy_ = false;
            cancellation_.reset();
            if (operation_) completed(std::move(value));
        }, Qt::QueuedConnection);
    }));
}

bool AccountsService::BeginMailPassword(const QString &id, const QString &accountId,
        const QString &providerId, const QString &incomingHost, int incomingPort,
        const QString &incomingSecurity, const QString &incomingLogin, const QString &incomingPassword,
        const QString &outgoingHost, int outgoingPort, const QString &outgoingSecurity,
        const QString &outgoingLogin, const QString &outgoingPassword) {
    if (!mailProvider(providerId) || !credentialInput(incomingLogin, incomingPassword)
        || !credentialInput(outgoingLogin, outgoingPassword) || incomingPort < 1 || incomingPort > 65535
        || outgoingPort < 1 || outgoingPort > 65535)
        return reject("InvalidRequest", "Choose a supported mail provider and enter dedicated mail credentials.");
    const auto incomingTls = mailSecurity(incomingSecurity);
    const auto outgoingTls = mailSecurity(outgoingSecurity);
    MailConnection incoming{MailProtocol::Imap, incomingTls.value_or(MailTransportSecurity::ImplicitTls),
        canonicalMailHost(incomingHost), quint16(incomingPort), incomingLogin};
    MailConnection outgoing{MailProtocol::Smtp, outgoingTls.value_or(MailTransportSecurity::ImplicitTls),
        canonicalMailHost(outgoingHost), quint16(outgoingPort), outgoingLogin};
    if (!incomingTls || !outgoingTls || !validMailConnection(incoming) || !validMailConnection(outgoing))
        return reject("InvalidRequest", "Use valid TLS-protected IMAP and SMTP endpoints.");
    if (const auto preset = mailProviderPreset(providerId)) {
        const MailConnection fixedIncoming{MailProtocol::Imap, preset->incoming.security, preset->incoming.host,
            preset->incoming.port, incomingLogin};
        const MailConnection fixedOutgoing{MailProtocol::Smtp, preset->outgoing.security, preset->outgoing.host,
            preset->outgoing.port, outgoingLogin};
        if (incoming != fixedIncoming || outgoing != fixedOutgoing)
            return reject("InvalidRequest", "The selected provider uses fixed mail endpoints.");
    }

    const int accountIndex = indexOf(accountId);
    const auto account = accountIndex >= 0 ? resolveAccount(saved_, accountId) : std::optional<ResolvedAccount>{};
    if ((!accountId.isEmpty() && (!account || account->providerId != providerId || account->removalPending))
        || (accountId.isEmpty() && providerId == QStringLiteral("nextcloud")))
        return reject("InvalidRequest", "Choose a compatible saved account for this mail connection.");
    if (account && account->providerId == QStringLiteral("icloud") && account->experimentalFiles) {
        const auto *record = findAccount(saved_, accountId);
        const auto *primary = record ? findGrant(saved_, record->primaryGrantId) : nullptr;
        if (primary && primary->authType == QStringLiteral("mail-password")
            && incomingLogin.toCaseFolded() != record->identity.toCaseFolded())
            return reject("DependentService",
                "Disconnect iCloud Drive before changing the iCloud Email identity.");
    }
    if (accountId.isEmpty()) {
        if (saved_.accounts.size() >= 32)
            return reject("InvalidRequest", "The account limit has been reached.");
        for (const auto &stored : saved_.accounts)
            if (stored.providerId == providerId && stored.server.isEmpty() && stored.identity == incomingLogin)
                return reject("DuplicateAccount", "That mail identity is already saved.");
    }
    if (!admit(id, QStringLiteral("connect-email"), accountId)) return false;
    operation_->providerId = providerId;
    operation_->createdAccount = accountId.isEmpty();
    operation_->incomingMail = incoming;
    operation_->outgoingMail = outgoing;
    operation_->mailShared = incomingLogin == outgoingLogin && incomingPassword == outgoingPassword;
    Credential incomingCredential;
    incomingCredential.providerId = QStringLiteral("mail-password");
    incomingCredential.loginName = incomingLogin;
    incomingCredential.password = incomingPassword.toUtf8();
    incomingCredential.authorities = {canonicalMailAuthority(incoming)};
    Credential outgoingCredential;
    outgoingCredential.providerId = QStringLiteral("mail-password");
    outgoingCredential.loginName = outgoingLogin;
    outgoingCredential.password = outgoingPassword.toUtf8();
    outgoingCredential.authorities = {canonicalMailAuthority(outgoing)};
    operation_->serviceCredentials = {std::move(incomingCredential), std::move(outgoingCredential)};
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        vaultWork([](CredentialVault &vault, GCancellable *cancel) {
            return result(vault.ensureReady(true, cancel));
        }, [this](VaultResult value) {
            if (operation_->cancelled || operation_->timedOut) {
                finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
            }
            const auto error = vaultError(value.status);
            if (!error.isEmpty()) { finish(error); return; }
            beginMailProbes();
        });
    });
    return true;
}

bool AccountsService::BeginProtonBridgeEmail(const QString &id, const QString &reconnect,
        const QString &mailboxIdentity, const QString &bridgePassword,
        int imapPort, const QString &imapSecurity, int smtpPort, const QString &smtpSecurity,
        const QString &certificateSha256) {
    static const QRegularExpression fingerprint(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    if (!protonBridge_->available())
        return reject("ProviderUnavailable", "The supported Proton Mail Bridge executable is unavailable.");
    if (!credentialInput(mailboxIdentity, bridgePassword) || imapPort < 1 || imapPort > 65535
        || smtpPort < 1 || smtpPort > 65535 || !fingerprint.match(certificateSha256).hasMatch())
        return reject("InvalidRequest", "Enter Bridge's generated local credential, ports and exact certificate fingerprint.");
    const auto incomingTls = mailSecurity(imapSecurity);
    const auto outgoingTls = mailSecurity(smtpSecurity);
    const QByteArray pin = QByteArray::fromHex(certificateSha256.toLatin1());
    MailConnection incoming{MailProtocol::Imap, incomingTls.value_or(MailTransportSecurity::ImplicitTls),
        QStringLiteral("127.0.0.1"), quint16(imapPort), mailboxIdentity, pin, true};
    MailConnection outgoing{MailProtocol::Smtp, outgoingTls.value_or(MailTransportSecurity::ImplicitTls),
        QStringLiteral("127.0.0.1"), quint16(smtpPort), mailboxIdentity, pin, true};
    if (!incomingTls || !outgoingTls || !validMailConnection(incoming) || !validMailConnection(outgoing))
        return reject("InvalidRequest", "Use Bridge's TLS-protected numeric loopback endpoints.");

    const auto existing = reconnect.isEmpty() ? std::optional<ResolvedAccount>{}
        : resolveAccount(saved_, reconnect);
    if (!reconnect.isEmpty() && (!existing || existing->providerId != QStringLiteral("proton")
        || !existing->email || !existing->companionEmail || existing->removalPending))
        return reject("InvalidRequest", "Choose the original Proton Mail Bridge connection to relink.");
    if (existing && existing->identity != mailboxIdentity)
        return reject("InvalidRequest", "Relink with the original Bridge mailbox identity.");
    if (reconnect.isEmpty()) {
        if (saved_.accounts.size() >= 32)
            return reject("InvalidRequest", "The account limit has been reached.");
        for (const auto &stored : saved_.accounts) {
            const auto account = resolveAccount(saved_, stored.id);
            if (account && account->providerId == QStringLiteral("proton")
                && account->companionEmail && account->identity == mailboxIdentity)
                return reject("DuplicateAccount", "That Proton Mail Bridge mailbox is already linked.");
        }
    }
    if (!admit(id, QStringLiteral("connect-email"), reconnect)) return false;
    operation_->providerId = QStringLiteral("proton");
    operation_->createdAccount = reconnect.isEmpty();
    operation_->incomingMail = incoming;
    operation_->outgoingMail = outgoing;
    operation_->mailShared = true;
    Credential credential;
    credential.providerId = QStringLiteral("mail-password");
    credential.loginName = mailboxIdentity;
    credential.password = bridgePassword.toUtf8();
    credential.authorities = {canonicalMailAuthority(incoming), canonicalMailAuthority(outgoing)};
    // Keep the two-input shape until both endpoint probes succeed; the mail
    // candidate path then reduces it to one shared vault credential.
    operation_->serviceCredentials = {credential, credential};
    protonBridge_->qualify(static_cast<uint>(::geteuid()));
    return true;
}

void AccountsService::protonBridgeQualified(const ProtonBridgeCompanionResult &bridgeResult) {
    if (!operation_ || operation_->providerId != QStringLiteral("proton")
        || (operation_->kind != QStringLiteral("connect-email")
            && operation_->kind != QStringLiteral("check-email"))) return;
    if (operation_->cancelled || operation_->timedOut) {
        finish(operation_->timedOut ? QStringLiteral("timed-out") : QStringLiteral("cancelled"));
        return;
    }
    const QString failure = bridgeFailure(bridgeResult.error);
    if (!failure.isEmpty()) {
        if (!operation_->accountId.isEmpty()) emailStatus_[operation_->accountId] = failure;
        finish(failure);
        return;
    }
    operation_->companion = {QStringLiteral("proton-mail-bridge"), bridgeResult.version,
        QString::number(bridgeResult.sessionOwnerUid), bridgeResult.sessionSlot,
        QStringLiteral("external-companion"), operation_->incomingMail.loginName, bridgeResult.displayName};
    if (operation_->kind == QStringLiteral("check-email")) {
        cleanReferences(operation_->accountId, true, [this](QString error) {
            if (operation_->cancelled || operation_->timedOut) {
                finish(operation_->timedOut ? QStringLiteral("timed-out") : QStringLiteral("cancelled")); return;
            }
            if (!error.isEmpty()) { emailStatus_[operation_->accountId] = error; finish(error); return; }
            readEmailCredential(0);
        });
        return;
    }
    vaultWork([](CredentialVault &vault, GCancellable *cancel) {
        return result(vault.ensureReady(true, cancel));
    }, [this](VaultResult value) {
        if (operation_->cancelled || operation_->timedOut) {
            finish(operation_->timedOut ? QStringLiteral("timed-out") : QStringLiteral("cancelled")); return;
        }
        const auto error = vaultError(value.status);
        if (!error.isEmpty()) { finish(error); return; }
        beginMailProbes();
    });
}

bool AccountsService::CheckEmail(const QString &id, const QString &accountId) {
    const auto account = resolveAccount(saved_, accountId);
    const auto *connection = account ? findEmailConnection(saved_, accountId) : nullptr;
    if (connection && connection->registered) return checkRegisteredService(id, accountId, QStringLiteral("email"));
    if (!account || account->removalPending || !account->email || !connection)
        return reject("InvalidRequest", "Choose an account with connected mail.");
    if (!admit(id, QStringLiteral("check-email"), accountId)) return false;
    operation_->providerId = account->providerId;
    operation_->incomingMail = mailConnection(account->email->incoming.endpoint);
    operation_->outgoingMail = mailConnection(account->email->outgoing.endpoint);
    operation_->mailShared = connection->grantIds.size() == 1;
    for (const auto &grantId : connection->grantIds) {
        const auto *grant = findGrant(saved_, grantId);
        if (!grant) { finish("storage-error"); return true; }
        operation_->readReferences.append(grant->credential);
    }
    if (connection->companion) {
        if (account->providerId != QStringLiteral("proton")
            || connection->adapter != QStringLiteral("proton-mail-bridge")) {
            finish(QStringLiteral("storage-error")); return true;
        }
        protonBridge_->qualify(static_cast<uint>(::geteuid()));
        return true;
    }
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        cleanReferences(operation_->accountId, true, [this](QString error) {
            if (operation_->cancelled || operation_->timedOut) {
                finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
            }
            if (!error.isEmpty()) { emailStatus_[operation_->accountId] = error; finish(error); return; }
            readEmailCredential(0);
        });
    });
    return true;
}

void AccountsService::readEmailCredential(qsizetype index) {
    if (!operation_ || index >= operation_->readReferences.size()) { beginMailProbes(); return; }
    const auto reference = operation_->readReferences.at(index);
    vaultWork([reference](CredentialVault &vault, GCancellable *cancel) {
        return vault.read(reference, true, cancel);
    }, [this, index](VaultResult value) mutable {
        if (operation_->cancelled || operation_->timedOut) {
            finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
        }
        const auto error = vaultError(value.status);
        if (!error.isEmpty()) {
            emailStatus_[operation_->accountId] = error;
            finish(error); return;
        }
        QStringList authorities;
        const MailConnection *connection = nullptr;
        if (operation_->mailShared) {
            connection = &operation_->incomingMail;
            authorities = {canonicalMailAuthority(operation_->incomingMail),
                canonicalMailAuthority(operation_->outgoingMail)};
            if (value.credential.loginName != operation_->outgoingMail.loginName) connection = nullptr;
        } else if (index == 0) {
            connection = &operation_->incomingMail;
            authorities = {canonicalMailAuthority(*connection)};
        } else {
            connection = &operation_->outgoingMail;
            authorities = {canonicalMailAuthority(*connection)};
        }
        if (!connection || !exactMailCredential(value.credential, *connection, authorities)) {
            value.credential.password.fill('\0');
            emailStatus_[operation_->accountId] = QStringLiteral("invalid-credentials");
            finish("invalid-credentials"); return;
        }
        operation_->serviceCredentials.append(std::move(value.credential));
        readEmailCredential(index + 1);
    });
}

void AccountsService::beginMailProbes() {
    if (!operation_ || operation_->serviceCredentials.isEmpty()) { finish("invalid-credentials"); return; }
    operation_->incomingReady = false;
    mailWork(operation_->incomingMail, operation_->serviceCredentials.constFirst().password,
        [this](MailProbeResult result) { mailProbeCompleted(true, result); });
}

void AccountsService::mailProbeCompleted(bool incoming, const MailProbeResult &probeResult) {
    if (!operation_ || (operation_->kind != QStringLiteral("connect-email")
        && operation_->kind != QStringLiteral("check-email"))) return;
    if (operation_->cancelled || operation_->timedOut) {
        finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
    }
    const auto code = mailProbeStatusCode(probeResult.status);
    if (!probeResult.ready() || !QStringList{QStringLiteral("PLAIN"), QStringLiteral("LOGIN"),
            QStringLiteral("PASSWORD")}.contains(probeResult.authenticationMechanism)) {
        const auto failure = probeResult.ready() ? QStringLiteral("protocol-error") : code;
        if (operation_->kind == QStringLiteral("check-email"))
            emailStatus_[operation_->accountId] = failure;
        finish(failure);
        return;
    }
    if (incoming) {
        operation_->incomingProbe = probeResult;
        operation_->incomingReady = true;
        const qsizetype outgoingCredential = operation_->mailShared ? 0 : 1;
        if (outgoingCredential >= operation_->serviceCredentials.size()) {
            finish("invalid-credentials"); return;
        }
        mailWork(operation_->outgoingMail, operation_->serviceCredentials.at(outgoingCredential).password,
            [this](MailProbeResult result) { mailProbeCompleted(false, result); });
        return;
    }
    if (!operation_->incomingReady) { finish("protocol-error"); return; }
    operation_->outgoingProbe = probeResult;
    if (operation_->kind == QStringLiteral("connect-email")) {
        prepareMailCandidate();
        return;
    }
    auto candidate = saved_;
    auto *connection = findEmailConnection(candidate, operation_->accountId);
    auto *account = findAccount(candidate, operation_->accountId);
    if (!connection || !connection->email || !account) { finish("storage-error"); return; }
    connection->email->incoming.authentication = operation_->incomingProbe.authenticationMechanism;
    connection->email->outgoing.authentication = operation_->outgoingProbe.authenticationMechanism;
    connection->lastCheckedUtc = QDateTime::currentDateTimeUtc();
    if (operation_->providerId == QStringLiteral("proton")) connection->companion = operation_->companion;
    if (connection->grantIds.contains(account->primaryGrantId)) account->lastCheckedUtc = connection->lastCheckedUtc;
    const bool stored = save(candidate);
    emailStatus_[operation_->accountId] = stored ? QStringLiteral("connected") : QStringLiteral("storage-error");
    finish(stored ? QString() : QStringLiteral("storage-error"));
}

void AccountsService::prepareMailCandidate() {
    if (!operation_ || operation_->kind != QStringLiteral("connect-email")) return;
    auto candidate = saved_;
    QString accountId = operation_->accountId;
    AccountRecord *account = accountId.isEmpty() ? nullptr : findAccount(candidate, accountId);
    if (!account) {
        accountId = uuid();
        AccountRecord created;
        created.id = accountId;
        created.providerId = operation_->providerId;
        created.identity = operation_->incomingMail.loginName;
        created.displayName = operation_->incomingMail.loginName.left(256);
        if (!created.displayName.isEmpty() && created.displayName.back().isHighSurrogate()) created.displayName.chop(1);
        created.lastCheckedUtc = QDateTime::currentDateTimeUtc();
        candidate.accounts.append(created);
        account = &candidate.accounts.last();
        operation_->createdAccount = true;
    }

    QString connectionId = uuid();
    QStringList oldGrantIds;
    if (const auto *oldConnection = findEmailConnection(candidate, accountId)) {
        connectionId = oldConnection->id;
        oldGrantIds = oldConnection->grantIds;
        for (const auto &grantId : oldGrantIds) {
            const auto *grant = findGrant(candidate, grantId);
            if (grant) operation_->replacedReferences.append(grant->credential);
        }
    }
    candidate.serviceConnections.removeIf([&](const ServiceConnection &value) {
        return value.accountId == accountId && value.kind == QStringLiteral("email");
    });
    candidate.grants.removeIf([&](const AuthorizationGrant &value) { return oldGrantIds.contains(value.id); });

    if (operation_->mailShared) {
        if (operation_->serviceCredentials.size() != 2) { finish("invalid-credentials"); return; }
        operation_->serviceCredentials[0].authorities = {
            canonicalMailAuthority(operation_->incomingMail), canonicalMailAuthority(operation_->outgoingMail)};
        operation_->serviceCredentials[1].password.fill('\0');
        operation_->serviceCredentials.removeAt(1);
    } else {
        if (operation_->serviceCredentials.size() != 2) { finish("invalid-credentials"); return; }
        operation_->serviceCredentials[0].authorities = {canonicalMailAuthority(operation_->incomingMail)};
        operation_->serviceCredentials[1].authorities = {canonicalMailAuthority(operation_->outgoingMail)};
    }

    QStringList newGrantIds;
    operation_->stagedReferences.clear();
    for (qsizetype index = 0; index < operation_->serviceCredentials.size(); ++index) {
        const QString grantId = uuid();
        const CredentialReference reference{accountId, uuid()};
        AuthorizationGrant grant;
        grant.id = grantId;
        grant.accountId = accountId;
        grant.authType = QStringLiteral("mail-password");
        grant.credential = reference;
        if (operation_->mailShared) {
            grant.roles = {QStringLiteral("incoming"), QStringLiteral("outgoing")};
            grant.audiences = operation_->serviceCredentials[index].authorities;
        } else if (index == 0) {
            grant.roles = {QStringLiteral("incoming")};
            grant.audiences = operation_->serviceCredentials[index].authorities;
        } else {
            grant.roles = {QStringLiteral("outgoing")};
            grant.audiences = operation_->serviceCredentials[index].authorities;
        }
        candidate.grants.append(grant);
        newGrantIds.append(grantId);
        operation_->stagedReferences.append(reference);
    }
    if (account->primaryGrantId.isEmpty() || oldGrantIds.contains(account->primaryGrantId)) {
        account->primaryGrantId = newGrantIds.constFirst();
        account->server.clear();
        account->identity = operation_->incomingMail.loginName;
        account->lastCheckedUtc = QDateTime::currentDateTimeUtc();
    }
    account->removalPending = false;

    ServiceConnection connection;
    connection.id = connectionId;
    connection.accountId = accountId;
    connection.kind = QStringLiteral("email");
    connection.adapter = operation_->providerId == QStringLiteral("proton")
        ? QStringLiteral("proton-mail-bridge") : QStringLiteral("imap-smtp");
    connection.grantIds = newGrantIds;
    connection.lastCheckedUtc = QDateTime::currentDateTimeUtc();
    connection.email = EmailServiceDetails{
        storedMailEndpoint(operation_->incomingMail, operation_->incomingProbe.authenticationMechanism),
        storedMailEndpoint(operation_->outgoingMail, operation_->outgoingProbe.authenticationMechanism)};
    if (operation_->providerId == QStringLiteral("proton")) connection.companion = operation_->companion;
    candidate.serviceConnections.append(connection);
    operation_->replacedReferences.removeIf([&](const CredentialReference &reference) {
        return credentialReferenced(candidate, reference);
    });
    operation_->accountId = accountId;
    operation_->candidateSnapshot = candidate;
    reconcileEmailConsumerBindings(operation_->candidateSnapshot);
    if (!validAccountSnapshot(operation_->candidateSnapshot)) { finish("storage-error"); return; }
    stageServiceCandidate();
}

void AccountsService::stageServiceCandidate() {
    if (!operation_) return;
    if (operation_->stagedReferences.isEmpty()) { commitServiceCandidate(); return; }
    auto staged = saved_;
    if (operation_->createdAccount) {
        staged = operation_->candidateSnapshot;
        auto *account = findAccount(staged, operation_->accountId);
        if (!account) { finish("storage-error"); return; }
        account->removalPending = true;
    } else {
        for (const auto &reference : operation_->stagedReferences) appendCleanup(staged, reference);
    }
    if (!save(staged)) { finish("storage-error"); return; }
    operation_->staged = true;
    publish();
    writeServiceCredential(0);
}

void AccountsService::writeServiceCredential(qsizetype index) {
    if (!operation_) return;
    if (index >= operation_->stagedReferences.size()) { commitServiceCandidate(); return; }
    if (index >= operation_->serviceCredentials.size()) { abandonServiceCandidate("storage-error"); return; }
    const auto reference = operation_->stagedReferences.at(index);
    auto credential = operation_->serviceCredentials.at(index);
    vaultWork([reference, credential = std::move(credential),
               allowPrompt = !operation_->apiLeaseCompleted && !operation_->driveCompleted](
                  CredentialVault &vault, GCancellable *cancel) mutable {
        const auto status = vault.write(reference, credential, allowPrompt, cancel);
        credential.password.fill('\0');
        credential.refreshToken.fill('\0');
        credential.dpopKey.fill('\0');
        credential.sessionState.fill('\0');
        credential.loginName.fill(QChar{});
        credential.nonce.fill(QChar{});
        credential.oidcNonce.fill(QChar{});
        return result(status);
    }, [this, index](VaultResult value) {
        if (index < operation_->serviceCredentials.size()) {
            auto &credential = operation_->serviceCredentials[index];
            credential.password.fill('\0');
            credential.refreshToken.fill('\0');
            credential.dpopKey.fill('\0');
            credential.sessionState.fill('\0');
            credential.loginName.fill(QChar{});
            credential.nonce.fill(QChar{});
            credential.oidcNonce.fill(QChar{});
        }
        const QString failure = operation_->cancelled ? QStringLiteral("cancelled")
            : operation_->timedOut ? QStringLiteral("timed-out") : vaultError(value.status);
        if (!failure.isEmpty()) { abandonServiceCandidate(failure); return; }
        writeServiceCredential(index + 1);
    });
}

void AccountsService::commitServiceCandidate() {
    if (!operation_) return;
    auto committed = operation_->candidateSnapshot;
    for (const auto &reference : operation_->stagedReferences)
        committed.cleanupRecords.removeIf([&](const CleanupRecord &cleanup) {
            return cleanup.credential == reference;
        });
    for (const auto &reference : operation_->replacedReferences) appendCleanup(committed, reference);
    const bool rotation = driveRenewal_ && operation_->kind == "check-service" && operation_->serviceKind == "files";
    const auto before = rotation ? saved_ : AccountSnapshot{};
    if (!save(committed)) {
        if (lastSaveMayHaveCommitted_) {
            operation_->committed = true;
            finish("storage-error");
        } else if (!operation_->stagedReferences.isEmpty()) {
            abandonServiceCandidate("storage-error");
        } else {
            finish("storage-error");
        }
        return;
    }
    operation_->committed = true;
    if (rotation)
        driveRenewal_(before, saved_, operation_->accountId);
    if (operation_->kind == QStringLiteral("connect-email"))
        emailStatus_[operation_->accountId] = QStringLiteral("connected");
    else if (operation_->kind == QStringLiteral("connect-files"))
        filesStatus_[operation_->accountId] = QStringLiteral("connected");
    else if (operation_->kind == QStringLiteral("connect-icloud-files")
        || operation_->kind == QStringLiteral("check-icloud-files"))
        filesStatus_[operation_->accountId] = QStringLiteral("connected");
    else if (operation_->kind == QStringLiteral("connect-service")
        || operation_->kind == QStringLiteral("check-service")) {
        auto &serviceStatus = operation_->serviceKind == QStringLiteral("calendar") ? calendarStatus_
            : operation_->serviceKind == QStringLiteral("email") ? emailStatus_ : filesStatus_;
        serviceStatus[operation_->accountId] = QStringLiteral("connected");
    }
    const auto *record = findAccount(saved_, operation_->accountId);
    const auto *primary = record ? findGrant(saved_, record->primaryGrantId) : nullptr;
    const bool secondaryICloudEmail = operation_->kind == QStringLiteral("connect-email")
        && operation_->providerId == QStringLiteral("icloud")
        && primary && primary->authType != QStringLiteral("mail-password");
    if (operation_->kind != QStringLiteral("connect-icloud-files")
        && operation_->kind != QStringLiteral("check-icloud-files")
        && !secondaryICloudEmail)
        status_[operation_->accountId] = QStringLiteral("connected");
    publish();
    cleanReferences(operation_->accountId, false, [this](QString code) {
        finish(code.isEmpty() ? QString() : QStringLiteral("cleanup-required"));
    });
}

void AccountsService::abandonServiceCandidate(const QString &code) {
    if (!operation_) return;
    const auto references = operation_->stagedReferences;
    vaultWork([references](CredentialVault &vault, GCancellable *cancel) {
        for (const auto &reference : references) {
            const auto status = vault.remove(reference, false, cancel);
            if (status != VaultStatus::Ready && status != VaultStatus::NotFound) return result(status);
        }
        return result(VaultStatus::Ready);
    }, [this, references, code](VaultResult value) {
        if (value.status != VaultStatus::Ready) { finish("cleanup-required"); return; }
        auto candidate = saved_;
        for (const auto &reference : references)
            candidate.cleanupRecords.removeIf([&](const CleanupRecord &cleanup) {
                return cleanup.credential == reference;
            });
        if (operation_->createdAccount && !queuedRemoval_) eraseAccountGraph(candidate, operation_->accountId);
        finish(save(candidate) ? code : QStringLiteral("storage-error"));
    });
}

bool AccountsService::ConnectFiles(const QString &id, const QString &accountId,
        const QString &providerId, const QString &server, const QString &loginName,
        const QString &appPassword) {
    if (!filesProvider(providerId))
        return reject("InvalidRequest", "Choose a supported files provider.");
    const auto account = resolveAccount(saved_, accountId);
    const bool customAlias = account && (providerId == QStringLiteral("custom") || providerId == QStringLiteral("webdav"))
        && (account->providerId == QStringLiteral("custom") || account->providerId == QStringLiteral("webdav"));
    if ((!accountId.isEmpty() && (!account || (account->providerId != providerId && !customAlias)
            || account->removalPending))
        || (accountId.isEmpty() && providerId == QStringLiteral("nextcloud")))
        return reject("InvalidRequest", "Choose a compatible saved account for this files connection.");
    const QString effectiveProvider = account ? account->providerId : providerId;
    if (providerId == QStringLiteral("nextcloud")) {
        if (!server.isEmpty() || !loginName.isEmpty() || !appPassword.isEmpty())
            return reject("InvalidRequest", "Nextcloud Files reuses the saved Nextcloud sign-in.");
    } else if (!credentialInput(loginName, appPassword)) {
        return reject("InvalidRequest", "Enter dedicated WebDAV credentials.");
    }
    const QString preset = webDavPreset(effectiveProvider);
    if ((effectiveProvider == QStringLiteral("fastmail") || effectiveProvider == QStringLiteral("mailbox"))
        && !server.isEmpty())
        return reject("InvalidRequest", "The selected provider uses its fixed WebDAV endpoint.");
    const QString root = effectiveProvider == QStringLiteral("nextcloud") ? QString()
        : WebDavProvider::canonicalRoot(preset, server, loginName);
    if (effectiveProvider != QStringLiteral("nextcloud") && root.isEmpty())
        return reject("InvalidRequest", "Use the provider's HTTPS WebDAV collection root.");
    if (accountId.isEmpty()) {
        if (saved_.accounts.size() >= 32)
            return reject("InvalidRequest", "The account limit has been reached.");
        for (const auto &stored : saved_.accounts)
            if (stored.providerId == providerId && stored.server.isEmpty() && stored.identity == loginName)
                return reject("DuplicateAccount", "That WebDAV identity is already saved.");
    }
    if (!admit(id, QStringLiteral("connect-files"), accountId)) return false;
    operation_->providerId = effectiveProvider;
    operation_->filesPreset = preset;
    operation_->createdAccount = accountId.isEmpty();
    operation_->server = root;
    operation_->endpointInput = effectiveProvider == QStringLiteral("nextcloud") ? account->server : root;
    if (effectiveProvider == QStringLiteral("nextcloud")) {
        const auto *record = findAccount(saved_, accountId);
        const auto *grant = record ? findGrant(saved_, record->primaryGrantId) : nullptr;
        if (!grant || grant->authType != QStringLiteral("nextcloud-login")) {
            finish("invalid-credentials"); return true;
        }
        operation_->reusePrimary = true;
        operation_->readReferences = {grant->credential};
        const auto generation = operation_->generation;
        QTimer::singleShot(0, this, [this, generation] {
            if (!operation_ || operation_->generation != generation) return;
            cleanReferences(operation_->accountId, true, [this](QString error) {
                if (!error.isEmpty()) { finish(error); return; }
                readFilesCredential();
            });
        });
        return true;
    }
    operation_->filesCredential.providerId = QStringLiteral("webdav-password");
    operation_->filesCredential.loginName = loginName;
    operation_->filesCredential.password = appPassword.toUtf8();
    operation_->filesCredential.issuer = root;
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        vaultWork([](CredentialVault &vault, GCancellable *cancel) {
            return result(vault.ensureReady(true, cancel));
        }, [this](VaultResult value) {
            if (operation_->cancelled || operation_->timedOut) {
                finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
            }
            const auto error = vaultError(value.status);
            if (!error.isEmpty()) { finish(error); return; }
            const auto account = operation_->accountId.isEmpty()
                ? ResolvedAccount{} : resolveAccount(saved_, operation_->accountId).value_or(ResolvedAccount{});
            beginFilesDiscovery(account, operation_->filesCredential, false);
        });
    });
    return true;
}

bool AccountsService::CheckFiles(const QString &id, const QString &accountId) {
    const auto account = resolveAccount(saved_, accountId);
    const auto *connection = account ? findFilesConnection(saved_, accountId) : nullptr;
    if (connection && connection->registered) return checkRegisteredService(id, accountId, QStringLiteral("files"));
    if (connection && connection->experimental) {
        if (!icloudDrive_->availability().available)
            return reject("ProviderUnavailable", "The qualified iCloud Drive adapter is unavailable.");
        if (!account || account->providerId != QStringLiteral("icloud") || account->removalPending
            || !account->experimentalFiles || connection->adapter != QStringLiteral("rclone-icloud-drive")
            || connection->grantIds.size() != 1)
            return reject("InvalidRequest", "Choose a valid experimental iCloud Drive connection.");
        const auto *grant = findGrant(saved_, connection->grantIds.constFirst());
        if (!grant || grant->authType != QStringLiteral("icloud-drive-session"))
            return reject("InvalidRequest", "The iCloud Drive authorization is unavailable.");
        if (!admit(id, QStringLiteral("check-icloud-files"), accountId)) return false;
        operation_->providerId = QStringLiteral("icloud");
        operation_->serviceKind = QStringLiteral("files");
        operation_->readReferences = {grant->credential};
        const auto generation = operation_->generation;
        QTimer::singleShot(0, this, [this, generation] {
            if (!operation_ || operation_->generation != generation) return;
            readICloudSessionCredential();
        });
        return true;
    }
    if (connection && connection->companion) {
        if (!account || account->providerId != QStringLiteral("proton") || account->removalPending
            || connection->adapter != QStringLiteral("proton-drive-cli") || !connection->grantIds.isEmpty())
            return reject("InvalidRequest", "Choose a valid linked Proton Drive CLI session.");
        if (!admit(id, QStringLiteral("check-proton-files"), accountId)) return false;
        operation_->providerId = QStringLiteral("proton");
        operation_->serviceKind = QStringLiteral("files");
        protonDrive_->checkSession();
        return true;
    }
    if (!account || account->removalPending || !account->files || !connection
        || connection->grantIds.size() != 1)
        return reject("InvalidRequest", "Choose an account with connected files.");
    const auto *grant = findGrant(saved_, connection->grantIds.constFirst());
    if (!grant) return reject("InvalidRequest", "The files authorization is unavailable.");
    if (!admit(id, QStringLiteral("check-files"), accountId)) return false;
    operation_->providerId = account->providerId;
    operation_->filesPreset = webDavPreset(account->providerId);
    operation_->server = account->files->details.endpoint.server;
    operation_->endpointInput = account->providerId == QStringLiteral("nextcloud")
        ? account->server : operation_->server;
    operation_->reusePrimary = grant->authType == QStringLiteral("nextcloud-login");
    operation_->readReferences = {grant->credential};
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        cleanReferences(operation_->accountId, true, [this](QString error) {
            if (operation_->cancelled || operation_->timedOut) {
                finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
            }
            if (!error.isEmpty()) { filesStatus_[operation_->accountId] = error; finish(error); return; }
            readFilesCredential();
        });
    });
    return true;
}

void AccountsService::readICloudSessionCredential() {
    if (!operation_ || operation_->kind != QStringLiteral("check-icloud-files")
        || operation_->readReferences.size() != 1) {
        finish(QStringLiteral("storage-error"));
        return;
    }
    const auto reference = operation_->readReferences.constFirst();
    vaultWork([reference](CredentialVault &vault, GCancellable *cancel) {
        // A routine health check must never open an unlock prompt.
        return vault.read(reference, false, cancel);
    }, [this](VaultResult value) mutable {
        if (operation_->cancelled || operation_->timedOut) {
            value.credential.password.fill('\0');
            value.credential.sessionState.fill('\0');
            finish(operation_->timedOut ? QStringLiteral("timed-out") : QStringLiteral("cancelled"));
            return;
        }
        const auto error = vaultError(value.status);
        const auto account = resolveAccount(saved_, operation_->accountId);
        if (!error.isEmpty() || !account || !account->experimentalFiles
            || !exactICloudDriveSessionCredential(value.credential,
                                                   *account->experimentalFiles)) {
            value.credential.password.fill('\0');
            value.credential.sessionState.fill('\0');
            const auto code = !error.isEmpty() ? error : QStringLiteral("reconnect-required");
            filesStatus_[operation_->accountId] = code;
            finish(code);
            return;
        }
        operation_->icloudCredential = std::move(value.credential);
        QByteArray state = operation_->icloudCredential.sessionState;
        icloudDrive_->check(state);
        state.fill('\0');
        value.credential.password.fill('\0');
        value.credential.sessionState.fill('\0');
    });
}

void AccountsService::readFilesCredential() {
    if (!operation_ || operation_->readReferences.size() != 1) { finish("storage-error"); return; }
    const auto reference = operation_->readReferences.constFirst();
    vaultWork([reference, prompt = !operation_->driveCompleted](CredentialVault &vault, GCancellable *cancel) {
        return vault.read(reference, prompt, cancel);
    }, [this](VaultResult value) mutable {
        if (operation_->cancelled || operation_->timedOut) {
            finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
        }
        const auto error = vaultError(value.status);
        if (!error.isEmpty()) {
            if (operation_->kind == QStringLiteral("check-files")) filesStatus_[operation_->accountId] = error;
            finish(error); return;
        }
        const auto account = resolveAccount(saved_, operation_->accountId);
        if (!account || !account->files && operation_->kind == QStringLiteral("check-files")) {
            value.credential.password.fill('\0'); finish("storage-error"); return;
        }
        if (operation_->reusePrimary) {
            if (account->providerId != QStringLiteral("nextcloud")
                || !exactNextcloudCredential(value.credential)) {
                value.credential.password.fill('\0');
                if (operation_->kind == QStringLiteral("check-files"))
                    filesStatus_[operation_->accountId] = QStringLiteral("invalid-credentials");
                finish("invalid-credentials"); return;
            }
            const auto root = WebDavProvider::canonicalRoot(QStringLiteral("nextcloud"),
                account->server, value.credential.loginName);
            if (root.isEmpty() || (operation_->kind == QStringLiteral("check-files") && root != operation_->server)) {
                value.credential.password.fill('\0'); finish("invalid-credentials"); return;
            }
            operation_->server = root;
        } else if (!account->files || !exactWebDavCredential(value.credential,
                       account->files->details.endpoint.loginName, operation_->server)) {
            value.credential.password.fill('\0');
            filesStatus_[operation_->accountId] = QStringLiteral("invalid-credentials");
            finish("invalid-credentials"); return;
        }
        if (operation_->driveCompleted) {
            if (account->files->details.endpoint.loginName != value.credential.loginName) {
                value.credential.password.fill('\0');
                finish("invalid-credentials");
                return;
            }
            operation_->filesCredential = std::move(value.credential);
            finish({});
            return;
        }
        operation_->filesCredential = std::move(value.credential);
        beginFilesDiscovery(*account, operation_->filesCredential, operation_->reusePrimary);
    });
}

void AccountsService::beginFilesDiscovery(const ResolvedAccount &account,
        const Credential &credential, bool reusePrimary) {
    if (!operation_ || !credentialInput(credential.loginName, QString::fromUtf8(credential.password))) {
        finish("invalid-credentials"); return;
    }
    operation_->reusePrimary = reusePrimary;
    if (reusePrimary) {
        operation_->server = WebDavProvider::canonicalRoot(QStringLiteral("nextcloud"),
            account.server, credential.loginName);
        operation_->endpointInput = account.server;
    }
    if (operation_->server.isEmpty()) { finish("invalid-server"); return; }
    webdav_->start(operation_->filesPreset, operation_->endpointInput,
        credential.loginName, QString::fromUtf8(credential.password));
}

void AccountsService::webDavFailed(const QString &code) {
    if (!operation_ || (operation_->kind != QStringLiteral("connect-files")
        && operation_->kind != QStringLiteral("check-files"))) return;
    if (operation_->kind == QStringLiteral("check-files")) filesStatus_[operation_->accountId] = code;
    finish(code);
}

void AccountsService::webDavDiscovered(const WebDavDiscovery &discovery) {
    if (!operation_ || operation_->cancelled || (operation_->kind != QStringLiteral("connect-files")
        && operation_->kind != QStringLiteral("check-files"))) return;
    if (discovery.rootUrl != operation_->server
        || !validWebDavDiscovery(operation_->filesPreset, discovery)) {
        webDavFailed("invalid-response"); return;
    }
    if (operation_->kind == QStringLiteral("connect-files")) {
        prepareFilesCandidate(discovery);
        return;
    }
    auto candidate = saved_;
    auto *connection = findFilesConnection(candidate, operation_->accountId);
    auto *account = findAccount(candidate, operation_->accountId);
    if (!connection || !connection->files || !account) { finish("storage-error"); return; }
    connection->files->displayName = discovery.displayName;
    connection->files->davCompliance = discovery.davCompliance;
    connection->files->methods = discovery.advertisedMethods;
    connection->files->quotaAvailable = discovery.quotaAvailableBytes;
    connection->files->quotaUsed = discovery.quotaUsedBytes;
    connection->lastCheckedUtc = QDateTime::currentDateTimeUtc();
    if (connection->grantIds.contains(account->primaryGrantId)) account->lastCheckedUtc = connection->lastCheckedUtc;
    const bool stored = save(candidate);
    filesStatus_[operation_->accountId] = stored ? QStringLiteral("connected") : QStringLiteral("storage-error");
    finish(stored ? QString() : QStringLiteral("storage-error"));
}

void AccountsService::prepareFilesCandidate(const WebDavDiscovery &discovery) {
    if (!operation_ || operation_->kind != QStringLiteral("connect-files")) return;
    auto candidate = saved_;
    QString accountId = operation_->accountId;
    AccountRecord *account = accountId.isEmpty() ? nullptr : findAccount(candidate, accountId);
    if (!account) {
        accountId = uuid();
        AccountRecord created;
        created.id = accountId;
        created.providerId = operation_->providerId;
        created.identity = operation_->filesCredential.loginName;
        created.displayName = discovery.displayName.isEmpty()
            ? operation_->filesCredential.loginName.left(256) : discovery.displayName;
        if (!created.displayName.isEmpty() && created.displayName.back().isHighSurrogate()) created.displayName.chop(1);
        created.lastCheckedUtc = QDateTime::currentDateTimeUtc();
        candidate.accounts.append(created);
        account = &candidate.accounts.last();
        operation_->createdAccount = true;
    }
    QString connectionId = uuid();
    QStringList oldGrantIds;
    if (const auto *oldConnection = findFilesConnection(candidate, accountId)) {
        connectionId = oldConnection->id;
        oldGrantIds = oldConnection->grantIds;
        for (const auto &grantId : oldGrantIds) {
            const auto *grant = findGrant(candidate, grantId);
            if (grant && grant->authType == QStringLiteral("webdav-password"))
                operation_->replacedReferences.append(grant->credential);
        }
    }
    candidate.serviceConnections.removeIf([&](const ServiceConnection &value) {
        return value.accountId == accountId && value.kind == QStringLiteral("files");
    });
    candidate.grants.removeIf([&](const AuthorizationGrant &value) {
        return oldGrantIds.contains(value.id) && value.authType == QStringLiteral("webdav-password");
    });

    QString grantId;
    operation_->stagedReferences.clear();
    operation_->serviceCredentials.clear();
    if (operation_->reusePrimary) {
        grantId = account->primaryGrantId;
        const auto *grant = findGrant(candidate, grantId);
        if (!grant || grant->authType != QStringLiteral("nextcloud-login")) { finish("storage-error"); return; }
    } else {
        grantId = uuid();
        const CredentialReference reference{accountId, uuid()};
        AuthorizationGrant grant;
        grant.id = grantId;
        grant.accountId = accountId;
        grant.authType = QStringLiteral("webdav-password");
        grant.credential = reference;
        grant.audiences = {operation_->server};
        grant.roles = {QStringLiteral("files")};
        candidate.grants.append(grant);
        operation_->stagedReferences = {reference};
        operation_->serviceCredentials = {operation_->filesCredential};
        if (account->primaryGrantId.isEmpty() || oldGrantIds.contains(account->primaryGrantId)) {
            account->primaryGrantId = grantId;
            account->server.clear();
            account->identity = operation_->filesCredential.loginName;
            account->lastCheckedUtc = QDateTime::currentDateTimeUtc();
        }
    }
    account->removalPending = false;
    ServiceConnection connection;
    connection.id = connectionId;
    connection.accountId = accountId;
    connection.kind = QStringLiteral("files");
    connection.adapter = QStringLiteral("webdav");
    connection.grantIds = {grantId};
    connection.lastCheckedUtc = QDateTime::currentDateTimeUtc();
    connection.files = FilesServiceDetails{{operation_->server, operation_->filesCredential.loginName},
        discovery.displayName, discovery.davCompliance, discovery.advertisedMethods,
        discovery.quotaAvailableBytes, discovery.quotaUsedBytes};
    candidate.serviceConnections.append(connection);
    operation_->replacedReferences.removeIf([&](const CredentialReference &reference) {
        return credentialReferenced(candidate, reference);
    });
    operation_->accountId = accountId;
    operation_->candidateSnapshot = candidate;
    if (!validAccountSnapshot(candidate)) { finish("storage-error"); return; }
    stageServiceCandidate();
}

bool AccountsService::DisconnectEmail(const QString &id, const QString &accountId) {
    return disconnectService(id, accountId, QStringLiteral("email"));
}

bool AccountsService::SetEmailConsumerState(const QString &id, const QString &accountId,
                                            const QString &activationState,
                                            bool backgroundEnabled) {
    if (!QStringList{QStringLiteral("active"), QStringLiteral("paused"),
                     QStringLiteral("off")}.contains(activationState)
        || (activationState != QStringLiteral("active") && backgroundEnabled))
        return reject("InvalidRequest", "Choose an Emaild activation state and a compatible background policy.");
    const auto account = resolveAccount(saved_, accountId);
    const auto *connection = findEmailConnection(saved_, accountId);
    const auto *existing = findEmailConsumerBinding(saved_, accountId);
    if (!account || account->removalPending || !connection)
        return reject("InvalidRequest", "Choose a saved Email connection.");
    if (activationState != QStringLiteral("active") && activationState != QStringLiteral("off")
        && !existing)
        return reject("InvalidRequest", "Enable this account in Emaild before pausing it.");
    if (activationState == QStringLiteral("off") && !existing)
        return reject("InvalidRequest", "This account is not enabled in Emaild.");
    const auto credentialGenerations = emailCredentialGenerations(saved_, *connection);
    if (credentialGenerations.isEmpty())
        return reject("Unavailable", "The Email credential linkage is unavailable.");
    if (!admit(id, QStringLiteral("email-consumer-state"), accountId)) return false;
    // Consumer authority transitions are persistent once admitted. Losing the
    // Settings caller must not revive a receipt after Accounts has stopped
    // admitting it.
    operation_->committed = true;
    const auto operationGeneration = operation_->generation;
    QTimer::singleShot(0, this, [this, operationGeneration, accountId, activationState,
                                 backgroundEnabled] {
        if (!operation_ || operation_->generation != operationGeneration) return;
        auto candidate = saved_;
        auto *connection = findEmailConnection(candidate, accountId);
        if (!connection) { finish(QStringLiteral("binding-changed")); return; }
        auto *binding = findEmailConsumerBinding(candidate, accountId);

        if (activationState == QStringLiteral("active")) {
            const bool alreadyActive = binding && binding->activationState == activationState;
            const bool revoking = alreadyActive && binding->backgroundEnabled && !backgroundEnabled;
            if (alreadyActive) {
                // This is an account policy change, not a new mail connection.
                binding->backgroundEnabled = backgroundEnabled;
            } else if (!binding) {
                EmailConsumerBinding created;
                created.profileId = uuid();
                created.accountId = accountId;
                created.serviceConnectionId = connection->id;
                created.adapterKind = connection->adapter;
                created.credentialGenerations = emailCredentialGenerations(candidate, *connection);
                created.bindingReceipt = uuid();
                created.activationState = activationState;
                created.backgroundEnabled = backgroundEnabled;
                candidate.emailConsumerBindings.append(created);
            } else {
                binding->serviceConnectionId = connection->id;
                binding->adapterKind = connection->adapter;
                binding->credentialGenerations = emailCredentialGenerations(candidate, *connection);
                binding->bindingReceipt = uuid();
                binding->generation = nextEmailGeneration(binding->generation);
                binding->activationState = activationState;
                binding->backgroundEnabled = backgroundEnabled;
                binding->allowedResourceIds.clear();
                binding->sendingIdentityIds.clear();
            }
            if (!save(candidate)) { finish(QStringLiteral("storage-error")); return; }
            publish();
            const auto active = *findEmailConsumerBinding(saved_, accountId);
            reconcileEmailBinding(operation_->id, active,
                [this, operationGeneration, receipt = active.bindingReceipt, revoking]
                (EmailReconcileResult result) {
                    if (!operation_ || operation_->generation != operationGeneration) return;
                    const auto *current = findEmailConsumerBinding(saved_, operation_->accountId);
                    if (!current || current->bindingReceipt != receipt) {
                        finish(QStringLiteral("binding-changed"));
                        return;
                    }
                    if (!result.acknowledged && revoking) {
                        // The old grant might still be in use. Invalidate its
                        // lease authority even if Emaild remains unavailable.
                        auto fallback = saved_;
                        auto *replacement = findEmailConsumerBinding(fallback, current->accountId);
                        replacement->bindingReceipt = uuid();
                        replacement->generation = nextEmailGeneration(replacement->generation);
                        if (!save(fallback)) { finish(QStringLiteral("storage-error")); return; }
                        publish();
                        reconcileEmailBinding(uuid(), *findEmailConsumerBinding(saved_, operation_->accountId),
                                              [](EmailReconcileResult) {});
                    }
                    finish(result.acknowledged ? QString() : result.errorCode);
                });
            return;
        }

        if (!binding) { finish(QStringLiteral("binding-changed")); return; }
        if (binding->activationState == QStringLiteral("paused")
            && activationState == QStringLiteral("paused")) {
            finish();
            return;
        }
        if (binding->activationState == QStringLiteral("off-retained")) {
            if (activationState != QStringLiteral("off")) {
                finish(QStringLiteral("binding-changed"));
                return;
            }
            const auto retained = *binding;
            emailConsumerBridge_->retire(operation_->id, retained,
                retained.generation, QStringLiteral("remove-empty"),
                [this, operationGeneration, receipt = retained.bindingReceipt]
                (EmailRetireResult result) {
                    if (!operation_ || operation_->generation != operationGeneration) return;
                    const auto *current = findEmailConsumerBinding(saved_, operation_->accountId);
                    if (!current || current->bindingReceipt != receipt
                        || current->activationState != QStringLiteral("off-retained")) {
                        finish(QStringLiteral("binding-changed"));
                        return;
                    }
                    if (!result.acknowledged) {
                        finish(result.errorCode);
                        return;
                    }
                    if (result.removed) {
                        auto finalized = saved_;
                        finalized.emailConsumerBindings.removeIf(
                            [&](const EmailConsumerBinding &value) {
                                return value.accountId == operation_->accountId;
                            });
                        if (!save(finalized)) { finish(QStringLiteral("storage-error")); return; }
                        publish();
                    }
                    finish(result.removed ? QString()
                                          : QStringLiteral("emaild-work-retained"));
                });
            return;
        }

        // Stop new lease admission durably before asking Emaild to quiesce the
        // exact current receipt. The receipt is deliberately not rotated until
        // the generation-bound acknowledgement is validated.
        const auto expectedReceipt = binding->bindingReceipt;
        const auto pauseGeneration = nextEmailGeneration(binding->generation);
        binding->activationState = QStringLiteral("pausing");
        binding->backgroundEnabled = false;
        if (!save(candidate)) { finish(QStringLiteral("storage-error")); return; }
        publish();
        const auto pending = *findEmailConsumerBinding(saved_, accountId);
        emailConsumerBridge_->preparePause(operation_->id, pending, pauseGeneration,
            [this, operationGeneration, activationState, expectedReceipt, pauseGeneration]
            (EmailPauseResult result) {
                if (!operation_ || operation_->generation != operationGeneration) return;
                const auto *current = findEmailConsumerBinding(saved_, operation_->accountId);
                if (!current || current->bindingReceipt != expectedReceipt
                    || current->activationState != QStringLiteral("pausing")) {
                    finish(QStringLiteral("binding-changed"));
                    return;
                }
                if (!result.acknowledged || !result.safeToPause) {
                    markEmailPauseUnconfirmed(operationGeneration, expectedReceipt,
                                              result.errorCode);
                    return;
                }

                auto finalized = saved_;
                auto *finalBinding = findEmailConsumerBinding(finalized,
                                                               operation_->accountId);
                if (!finalBinding || finalBinding->bindingReceipt != expectedReceipt) {
                    finish(QStringLiteral("binding-changed"));
                    return;
                }
                if (activationState == QStringLiteral("off")) {
                    const auto retiring = *finalBinding;
                    emailConsumerBridge_->retire(operation_->id, retiring,
                        pauseGeneration, QStringLiteral("remove-empty"),
                        [this, operationGeneration, expectedReceipt, pauseGeneration]
                        (EmailRetireResult retired) {
                            if (!operation_ || operation_->generation != operationGeneration) return;
                            const auto *current = findEmailConsumerBinding(saved_, operation_->accountId);
                            if (!current || current->bindingReceipt != expectedReceipt
                                || current->activationState != QStringLiteral("pausing")) {
                                finish(QStringLiteral("binding-changed"));
                                return;
                            }
                            if (!retired.acknowledged) {
                                markEmailPauseUnconfirmed(operationGeneration,
                                                          expectedReceipt,
                                                          retired.errorCode);
                                return;
                            }
                            auto completed = saved_;
                            auto *completedBinding = findEmailConsumerBinding(
                                completed, operation_->accountId);
                            if (!completedBinding) {
                                finish(QStringLiteral("binding-changed"));
                                return;
                            }
                            if (retired.removed) {
                                completed.emailConsumerBindings.removeIf(
                                    [&](const EmailConsumerBinding &value) {
                                        return value.accountId == operation_->accountId;
                                    });
                            } else {
                                completedBinding->generation = pauseGeneration;
                                completedBinding->activationState =
                                    QStringLiteral("off-retained");
                                completedBinding->backgroundEnabled = false;
                            }
                            if (!save(completed)) { finish(QStringLiteral("storage-error")); return; }
                            publish();
                            finish(retired.removed ? QString()
                                : QStringLiteral("emaild-work-retained"));
                        });
                    return;
                }

                finalBinding->bindingReceipt = uuid();
                finalBinding->generation = pauseGeneration;
                finalBinding->activationState = QStringLiteral("paused");
                finalBinding->backgroundEnabled = false;
                if (!save(finalized)) { finish(QStringLiteral("storage-error")); return; }
                publish();
                const auto paused = *findEmailConsumerBinding(saved_, operation_->accountId);
                reconcileEmailBinding(uuid(), paused,
                    [this, operationGeneration](EmailReconcileResult) {
                        if (!operation_ || operation_->generation != operationGeneration) return;
                        // PrepareProfilePause already established the safety
                        // barrier. Owner-replacement replay repairs a lost
                        // post-barrier receipt acknowledgement.
                        finish();
                    });
            });
    });
    return true;
}

void AccountsService::markEmailPauseUnconfirmed(quint64 operationGeneration,
                                                const QString &expectedReceipt,
                                                const QString &)
{
    if (!operation_ || operation_->generation != operationGeneration) return;
    auto candidate = saved_;
    auto *binding = findEmailConsumerBinding(candidate, operation_->accountId);
    if (!binding || binding->bindingReceipt != expectedReceipt) {
        finish(QStringLiteral("binding-changed"));
        return;
    }
    binding->activationState = QStringLiteral("pause-unconfirmed");
    binding->backgroundEnabled = false;
    if (!save(candidate)) { finish(QStringLiteral("storage-error")); return; }
    publish();
    const auto retained = *findEmailConsumerBinding(saved_, operation_->accountId);
    reconcileEmailBinding(uuid(), retained, [](EmailReconcileResult) {});
    finish(QStringLiteral("pause-unconfirmed"));
}

bool AccountsService::DisconnectCalendars(const QString &id, const QString &accountId) {
    const auto *connection = findCalendarConnection(saved_, accountId);
    if (!connection || !connection->registered)
        return reject("InvalidRequest", "Only a provider API calendar can be disconnected independently.");
    return disconnectService(id, accountId, QStringLiteral("calendar"));
}

bool AccountsService::DisconnectFiles(const QString &id, const QString &accountId) {
    return disconnectService(id, accountId, QStringLiteral("files"));
}

bool AccountsService::disconnectService(const QString &id, const QString &accountId, const QString &kind) {
    const auto account = resolveAccount(saved_, accountId);
    const auto *storedConnection = kind == QStringLiteral("calendar")
        ? findCalendarConnection(saved_, accountId) : kind == QStringLiteral("email")
            ? findEmailConnection(saved_, accountId) : findFilesConnection(saved_, accountId);
    if (!account || account->removalPending || !storedConnection
        || (kind != QStringLiteral("calendar") && kind != QStringLiteral("email") && kind != QStringLiteral("files")))
        return reject("InvalidRequest", "Choose a connected service to disconnect.");
    if (kind == QStringLiteral("email") && findEmailConsumerBinding(saved_, accountId))
        return reject("DependentService",
            "Remove this account from Emaild before disconnecting its Email authorization.");

    const auto *storedAccount = findAccount(saved_, accountId);
    const auto *primary = storedAccount
        ? findGrant(saved_, storedAccount->primaryGrantId) : nullptr;
    const bool keepsIdentityGrant = primary
        && QStringList{QStringLiteral("nextcloud-login"), QStringLiteral("google-oauth"),
                       QStringLiteral("microsoft-oauth"), QStringLiteral("fastmail-oauth")}
               .contains(primary->authType);
    const bool removesPrimary = primary && storedConnection->grantIds.contains(primary->id)
        && !keepsIdentityGrant;
    const auto *experimentalFiles = findFilesConnection(saved_, accountId);
    if (removesPrimary && account->providerId == QStringLiteral("icloud")
        && experimentalFiles && experimentalFiles->experimental) {
        return reject("DependentService",
            "Disconnect iCloud Drive before removing the primary iCloud identity service.");
    }
    bool hasRemainingConnection = false;
    bool hasPrimaryReplacement = false;
    if (removesPrimary) {
        for (const auto &connection : saved_.serviceConnections) {
            if (connection.accountId != accountId || connection.id == storedConnection->id)
                continue;
            hasRemainingConnection = true;
            for (const auto &grantId : connection.grantIds) {
                const auto *grant = findGrant(saved_, grantId);
                if (grant && canBecomePrimaryGrant(*grant, connection)) {
                    hasPrimaryReplacement = true;
                    break;
                }
            }
        }
    }
    if (removesPrimary && !hasRemainingConnection && contactsDependency_ && contactsDependency_(accountId))
        return reject("DependentService", "Disconnect Contacts before removing the last account service.");
    if (hasRemainingConnection && !hasPrimaryReplacement)
        return reject("DependentService",
            "Disconnect iCloud Drive before removing the last iCloud identity service.");

    const bool experimentalICloudDrive = storedConnection->experimental.has_value();
    if (!admit(id, QStringLiteral("disconnect-") + kind, accountId)) return false;

    auto candidate = saved_;
    const QStringList targetGrantIds = storedConnection->grantIds;
    candidate.serviceConnections.removeIf([&](const ServiceConnection &connection) {
        return connection.accountId == accountId && connection.kind == kind;
    });
    if (storedConnection->companion && storedConnection->grantIds.isEmpty()
        && std::none_of(candidate.serviceConnections.cbegin(), candidate.serviceConnections.cend(),
            [&accountId](const ServiceConnection &connection) {
                return connection.accountId == accountId;
            })) {
        detachAccountGraph(candidate, accountId);
        if (!validAccountSnapshot(candidate) || !save(candidate)) {
            finish(QStringLiteral("storage-error"));
            return true;
        }
        operation_->committed = true;
        status_.remove(accountId);
        calendarStatus_.remove(accountId);
        emailStatus_.remove(accountId);
        filesStatus_.remove(accountId);
        finish();
        return true;
    }
    QList<CredentialReference> removedReferences;
    if (storedConnection->experimental
        && storedConnection->experimental->retainedPasswordGeneration) {
        removedReferences.append({accountId,
            *storedConnection->experimental->retainedPasswordGeneration});
    }
    for (const auto &grantId : targetGrantIds) {
        const auto *grant = findGrant(candidate, grantId);
        if (!grant) continue;
        bool serviceReferenced = false;
        for (const auto &connection : candidate.serviceConnections)
            if (connection.grantIds.contains(grantId)) { serviceReferenced = true; break; }
        const bool identityGrant = grantId == candidate.accounts[indexOf(accountId)].primaryGrantId
            && QStringList{QStringLiteral("nextcloud-login"), QStringLiteral("google-oauth"),
                QStringLiteral("microsoft-oauth"), QStringLiteral("fastmail-oauth")}.contains(grant->authType);
        if (!serviceReferenced && !identityGrant) {
            removedReferences.append(grant->credential);
            candidate.grants.removeIf([&](const AuthorizationGrant &value) { return value.id == grantId; });
        }
    }

    auto *record = findAccount(candidate, accountId);
    if (!record) { finish("storage-error"); return true; }
    if (!findGrant(candidate, record->primaryGrantId)) {
        const AuthorizationGrant *replacement = nullptr;
        const ServiceConnection *replacementConnection = nullptr;
        for (const auto &connection : candidate.serviceConnections) {
            if (connection.accountId != accountId) continue;
            for (const auto &grantId : connection.grantIds) {
                if (const auto *grant = findGrant(candidate, grantId)) {
                    if (canBecomePrimaryGrant(*grant, connection)) {
                        replacement = grant;
                        replacementConnection = &connection;
                        break;
                    }
                }
            }
            if (replacement) break;
        }
        if (!replacement || !replacementConnection) {
            auto pending = saved_;
            auto *pendingAccount = findAccount(pending, accountId);
            if (!pendingAccount) { finish("storage-error"); return true; }
            pendingAccount->removalPending = true;
            if (!save(pending)) { finish("storage-error"); return true; }
            operation_->committed = true;
            publish();
            removeCredentials();
            return true;
        }
        record->primaryGrantId = replacement->id;
        record->lastCheckedUtc = replacementConnection->lastCheckedUtc;
        if (replacement->authType == QStringLiteral("caldav-password") && replacementConnection->calendar) {
            record->server = replacementConnection->calendar->server;
            record->identity = replacementConnection->calendar->principalUrl;
        } else if (replacement->authType == QStringLiteral("mail-password") && replacementConnection->email) {
            record->server.clear();
            record->identity = replacement->roles.constFirst() == QStringLiteral("outgoing")
                ? replacementConnection->email->outgoing.loginName
                : replacementConnection->email->incoming.loginName;
        } else if (replacement->authType == QStringLiteral("webdav-password") && replacementConnection->files) {
            record->server.clear();
            record->identity = replacementConnection->files->endpoint.loginName;
        } else {
            finish("storage-error"); return true;
        }
    }
    for (const auto &reference : removedReferences) appendCleanup(candidate, reference);
    if (!validAccountSnapshot(candidate) || !save(candidate)) { finish("storage-error"); return true; }
    operation_->committed = true;
    if (kind == QStringLiteral("calendar")) calendarStatus_.remove(accountId);
    else if (kind == QStringLiteral("email")) emailStatus_.remove(accountId);
    else filesStatus_.remove(accountId);
    if (kind == QStringLiteral("email") && account->providerId == QStringLiteral("icloud")) {
        if (removesPrimary) status_[accountId] = calendarStatus_.value(accountId, QStringLiteral("saved"));
    } else if (!experimentalICloudDrive) {
        status_[accountId] = QStringLiteral("saved");
    }
    publish();
    cleanReferences(accountId, false, [this](QString code) {
        finish(code.isEmpty() ? QString() : QStringLiteral("cleanup-required"));
    });
    return true;
}

bool AccountsService::BeginNextcloud(const QString &id, const QString &server, const QString &reconnect) {
    const auto canonical = NextcloudProvider::canonicalServer(server);
    if (canonical.isEmpty()) return reject("InvalidRequest", "Use the account's HTTPS server address.");
    return beginSignIn(id, "nextcloud", canonical, reconnect);
}

bool AccountsService::BeginGoogle(const QString &id, const QString &reconnect) {
    if (!google_->configured()) return reject("ProviderUnavailable", "Google sign-in is not configured in this build.");
    const int index = indexOf(reconnect);
    const auto account = index >= 0 ? resolveAccount(saved_, reconnect) : std::optional<ResolvedAccount>{};
    if (account && account->providerId == "google" && account->clientId != google_->clientId())
        return reject("ProviderUnavailable", "The saved Google client registration is unavailable in this build.");
    return beginSignIn(id, "google", "https://accounts.google.com", reconnect);
}

bool AccountsService::BeginMicrosoft(const QString &id, const QString &reconnect) {
    if (!microsoft_->configured()) return reject("ProviderUnavailable", "Microsoft sign-in is not configured in this build.");
    const int index = indexOf(reconnect);
    const auto account = index >= 0 ? resolveAccount(saved_, reconnect) : std::optional<ResolvedAccount>{};
    if (account && account->providerId == "microsoft" && account->clientId != microsoft_->clientId())
        return reject("ProviderUnavailable", "The saved Microsoft client registration is unavailable in this build.");
    // A newly verified ID token supplies the tenant issuer. Reconnect retains
    // the original tenant binding; the common authority is not an identity.
    return beginSignIn(id, "microsoft", account ? account->server : QString(), reconnect);
}

bool AccountsService::BeginFastmail(const QString &id, const QString &reconnect) {
    if (!fastmail_->configured()) return reject("ProviderUnavailable", "Fastmail sign-in is not configured in this build.");
    const int index = indexOf(reconnect);
    const auto account = index >= 0 ? resolveAccount(saved_, reconnect) : std::optional<ResolvedAccount>{};
    if (account && account->providerId == "fastmail" && account->clientId != fastmail_->clientId())
        return reject("ProviderUnavailable", "The saved Fastmail client registration is unavailable in this build.");
    return beginSignIn(id, "fastmail", "https://api.fastmail.com", reconnect);
}

bool AccountsService::BeginServiceAuthorization(const QString &id, const QString &accountId,
                                                 const QString &kind) {
    const auto account = resolveAccount(saved_, accountId);
    const auto *record = findAccount(saved_, accountId);
    const auto *primary = record ? findGrant(saved_, record->primaryGrantId) : nullptr;
    if (!account || account->removalPending || !primary || !registeredKind(account->providerId, kind)
        || primary->authType != account->providerId + QStringLiteral("-oauth"))
        return reject("InvalidRequest", "Choose an existing compatible identity account and service.");
    if (kind == QStringLiteral("calendar") && account->calendar)
        return reject("InvalidRequest", "Disconnect the CalDAV calendar before changing its connection method.");
    const bool available = account->providerId == QStringLiteral("google")
        ? google_->configured() && account->clientId == google_->clientId()
        : account->providerId == QStringLiteral("microsoft")
            ? microsoft_->configured() && account->clientId == microsoft_->clientId()
            : fastmail_->configured() && account->clientId == fastmail_->clientId();
    if (!available) return reject("ProviderUnavailable", "The saved provider registration is unavailable in this build.");
    if (!admit(id, QStringLiteral("connect-service"), accountId)) return false;
    operation_->providerId = account->providerId;
    operation_->serviceKind = kind;
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        vaultWork([](CredentialVault &vault, GCancellable *cancel) {
            return result(vault.ensureReady(true, cancel));
        }, [this](VaultResult value) {
            if (operation_->cancelled || operation_->timedOut) {
                finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
            }
            const auto error = vaultError(value.status);
            if (!error.isEmpty()) { finish(error); return; }
            const auto account = resolveAccount(saved_, operation_->accountId);
            if (!account) { finish("storage-error"); return; }
            if (operation_->providerId == QStringLiteral("google"))
                google_->beginService(operation_->serviceKind, account->identity, account->server);
            else if (operation_->providerId == QStringLiteral("microsoft"))
                microsoft_->beginService(operation_->serviceKind, account->identity, account->server);
            else fastmail_->beginService(operation_->serviceKind, account->identity);
        });
    });
    return true;
}

bool AccountsService::BeginDropboxFiles(const QString &id, const QString &reconnect) {
    if (!dropbox_->configured() || !validDropboxClientId(dropbox_->clientId()))
        return reject("ProviderUnavailable", "Dropbox is not configured in this build.");
    const auto account = reconnect.isEmpty() ? std::optional<ResolvedAccount>{}
        : resolveAccount(saved_, reconnect);
    if (!reconnect.isEmpty() && (!account || account->providerId != QStringLiteral("dropbox")
        || account->removalPending))
        return reject("InvalidRequest", "Choose the original Dropbox files account to reconnect.");
    if (account && account->clientId != dropbox_->clientId())
        return reject("ProviderUnavailable", "The saved Dropbox client registration is unavailable in this build.");
    if (reconnect.isEmpty() && saved_.accounts.size() >= 32)
        return reject("InvalidRequest", "The account limit has been reached.");
    if (!admit(id, QStringLiteral("connect-service"), reconnect)) return false;
    operation_->providerId = QStringLiteral("dropbox");
    operation_->serviceKind = QStringLiteral("files");
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        vaultWork([](CredentialVault &vault, GCancellable *cancel) {
            return result(vault.ensureReady(true, cancel));
        }, [this](VaultResult value) {
            if (operation_->cancelled || operation_->timedOut) {
                finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
            }
            const auto error = vaultError(value.status);
            if (!error.isEmpty()) { finish(error); return; }
            const auto account = operation_->accountId.isEmpty() ? std::optional<ResolvedAccount>{}
                : resolveAccount(saved_, operation_->accountId);
            dropbox_->beginService(account ? account->identity : QString());
        });
    });
    return true;
}

bool AccountsService::BeginProtonDriveFiles(const QString &id, const QString &reconnect) {
    if (!protonDrive_->available())
        return reject("ProviderUnavailable", "The supported Proton Drive CLI executable is unavailable.");
    const auto account = reconnect.isEmpty() ? std::optional<ResolvedAccount>{}
        : resolveAccount(saved_, reconnect);
    if (!reconnect.isEmpty() && (!account || account->providerId != QStringLiteral("proton")
        || !account->companionFiles || account->removalPending))
        return reject("InvalidRequest", "Choose the original Proton Drive CLI connection to relink.");
    if (reconnect.isEmpty()) {
        if (saved_.accounts.size() >= 32)
            return reject("InvalidRequest", "The account limit has been reached.");
        for (const auto &stored : saved_.accounts) {
            const auto existing = resolveAccount(saved_, stored.id);
            if (existing && existing->providerId == QStringLiteral("proton") && existing->companionFiles)
                return reject("DuplicateAccount", "The current user's single Proton Drive CLI session is already linked.");
        }
    }
    if (!admit(id, QStringLiteral("connect-proton-files"), reconnect)) return false;
    operation_->providerId = QStringLiteral("proton");
    operation_->serviceKind = QStringLiteral("files");
    operation_->createdAccount = reconnect.isEmpty();
    protonDrive_->checkSession();
    return true;
}

void AccountsService::protonDriveChecked(const ProtonDriveCompanionResult &result) {
    if (!operation_ || operation_->providerId != QStringLiteral("proton")
        || (operation_->kind != QStringLiteral("connect-proton-files")
            && operation_->kind != QStringLiteral("check-proton-files"))) return;
    if (operation_->cancelled || operation_->timedOut) {
        finish(operation_->timedOut ? QStringLiteral("timed-out") : QStringLiteral("cancelled"));
        return;
    }
    const auto existing = operation_->accountId.isEmpty() ? std::optional<ResolvedAccount>{}
        : resolveAccount(saved_, operation_->accountId);
    if (result.version != QStringLiteral("0.8.0") || result.sessionSlot != QStringLiteral("auth-session")
        || result.sessionOwnerUid != static_cast<quint64>(::geteuid()) || result.resourceId.isEmpty()) {
        protonDriveFailed(QStringLiteral("invalid-response")); return;
    }
    if (existing && existing->identity != result.resourceId) {
        protonDriveFailed(QStringLiteral("identity-mismatch")); return;
    }
    if (!existing) for (const auto &stored : saved_.accounts) {
        const auto duplicate = resolveAccount(saved_, stored.id);
        if (duplicate && duplicate->providerId == QStringLiteral("proton") && duplicate->companionFiles) {
            protonDriveFailed(QStringLiteral("duplicate-account")); return;
        }
    }
    auto candidate = saved_;
    QString accountId = existing ? existing->id : uuid();
    AccountRecord *record = existing ? findAccount(candidate, accountId) : nullptr;
    if (!record) {
        AccountRecord created;
        created.id = accountId;
        created.providerId = QStringLiteral("proton");
        created.identity = result.resourceId;
        created.displayName = result.displayName;
        created.lastCheckedUtc = QDateTime::currentDateTimeUtc();
        candidate.accounts.append(created);
        record = &candidate.accounts.last();
    }
    const auto *old = findFilesConnection(candidate, accountId);
    const QString connectionId = old ? old->id : uuid();
    candidate.serviceConnections.removeIf([&](const ServiceConnection &connection) {
        return connection.accountId == accountId && connection.kind == QStringLiteral("files");
    });
    const QDateTime checked = QDateTime::currentDateTimeUtc();
    ServiceConnection connection;
    connection.id = connectionId;
    connection.accountId = accountId;
    connection.kind = QStringLiteral("files");
    connection.adapter = QStringLiteral("proton-drive-cli");
    connection.lastCheckedUtc = checked;
    connection.companion = CompanionServiceDetails{QStringLiteral("proton-drive-cli"), result.version,
        QString::number(result.sessionOwnerUid), result.sessionSlot, QStringLiteral("external-companion"),
        result.resourceId, result.displayName};
    candidate.serviceConnections.append(connection);
    record->identity = result.resourceId;
    record->displayName = result.displayName;
    record->lastCheckedUtc = checked;
    record->removalPending = false;
    if (!validAccountSnapshot(candidate) || !save(candidate)) {
        protonDriveFailed(QStringLiteral("storage-error")); return;
    }
    operation_->accountId = accountId;
    operation_->committed = true;
    filesStatus_[accountId] = QStringLiteral("connected");
    status_[accountId] = QStringLiteral("connected");
    finish();
}

void AccountsService::protonDriveFailed(const QString &code) {
    if (!operation_ || operation_->providerId != QStringLiteral("proton")
        || (operation_->kind != QStringLiteral("connect-proton-files")
            && operation_->kind != QStringLiteral("check-proton-files"))) return;
    const QString projectedCode = code == QStringLiteral("executable-changed")
        ? QStringLiteral("unsafe-executable") : code;
    if (!operation_->accountId.isEmpty()) {
        filesStatus_[operation_->accountId] = projectedCode;
        status_[operation_->accountId] = code == QStringLiteral("session-not-connected")
            || code == QStringLiteral("identity-mismatch") ? QStringLiteral("reconnect-required")
                                                           : QStringLiteral("offline");
    }
    finish(projectedCode);
}

bool AccountsService::BeginICloudDriveFiles(const QString &id, const QString &accountId,
        const QString &appleAccount, const QString &primaryPassword,
        bool retainPrimaryPassword) {
    const auto availability = icloudDrive_->availability();
    if (!availability.available)
        return reject("ProviderUnavailable", "The qualified iCloud Drive adapter is unavailable.");
    const auto account = resolveAccount(saved_, accountId);
    const auto *record = findAccount(saved_, accountId);
    const auto *primary = record ? findGrant(saved_, record->primaryGrantId) : nullptr;
    const auto *files = findFilesConnection(saved_, accountId);
    const bool useRetainedPassword = primaryPassword.isEmpty() && files && files->experimental
        && files->experimental->retentionMode == QStringLiteral("primary-password-retained")
        && files->experimental->retainedPasswordGeneration.has_value();
    if (!appleAccountIdentity(appleAccount)
        || (!useRetainedPassword && !applePrimaryPassword(primaryPassword)))
        return reject("InvalidRequest", "Enter a valid Apple Account and its primary password.");
    if (!account || account->providerId != QStringLiteral("icloud") || account->removalPending
        || !primary || !QStringList{QStringLiteral("caldav-password"),
                                    QStringLiteral("mail-password")}.contains(primary->authType)
        || (files && (!files->experimental
            || files->adapter != QStringLiteral("rclone-icloud-drive"))))
        return reject("InvalidRequest", "Choose an existing iCloud account with a compatible identity credential.");
    if (!admit(id, QStringLiteral("connect-icloud-files"), accountId)) return false;
    operation_->providerId = QStringLiteral("icloud");
    operation_->serviceKind = QStringLiteral("files");
    operation_->icloudAppleAccount = appleAccount;
    operation_->icloudAuthenticationPassword = primaryPassword.toUtf8();
    operation_->icloudCredential.loginName = appleAccount;
    operation_->icloudCredential.providerId = QStringLiteral("icloud-drive-session");
    operation_->icloudRetainPrimaryPassword = retainPrimaryPassword;
    if (retainPrimaryPassword && !operation_->icloudAuthenticationPassword.isEmpty()) {
        operation_->icloudReconnectCredential.providerId =
            QStringLiteral("icloud-drive-reconnect-password");
        operation_->icloudReconnectCredential.loginName = appleAccount;
        operation_->icloudReconnectCredential.password = operation_->icloudAuthenticationPassword;
        operation_->icloudReconnectCredential.rootBinding = icloudRootBinding(appleAccount);
    }
    operation_->readReferences = {primary->credential};
    if (files && files->experimental && files->experimental->retainedPasswordGeneration)
        operation_->icloudRetainedReference = {accountId,
            *files->experimental->retainedPasswordGeneration};
    if (useRetainedPassword && !validCredentialReference(operation_->icloudRetainedReference)) {
        finish(QStringLiteral("reconnect-required"));
        return true;
    }
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        readICloudIdentityCredential();
    });
    return true;
}

void AccountsService::readICloudIdentityCredential() {
    if (!operation_ || operation_->kind != QStringLiteral("connect-icloud-files")
        || operation_->readReferences.size() != 1) {
        finish(QStringLiteral("storage-error"));
        return;
    }
    const auto reference = operation_->readReferences.constFirst();
    vaultWork([reference](CredentialVault &vault, GCancellable *cancel) {
        return vault.read(reference, true, cancel);
    }, [this](VaultResult value) mutable {
        if (operation_->cancelled || operation_->timedOut) {
            value.credential.password.fill('\0');
            finish(operation_->timedOut ? QStringLiteral("timed-out") : QStringLiteral("cancelled"));
            return;
        }
        const auto error = vaultError(value.status);
        if (!error.isEmpty()) {
            value.credential.password.fill('\0');
            finish(error);
            return;
        }
        const auto *record = findAccount(saved_, operation_->accountId);
        const auto *primary = record ? findGrant(saved_, record->primaryGrantId) : nullptr;
        const bool expectedCredential = primary
            && ((primary->authType == QStringLiteral("caldav-password")
                    && value.credential.providerId == QStringLiteral("caldav"))
                || (primary->authType == QStringLiteral("mail-password")
                    && value.credential.providerId == QStringLiteral("mail-password")));
        const bool sameIdentity = expectedCredential
            && value.credential.loginName.trimmed().toCaseFolded()
                == operation_->icloudAppleAccount.toCaseFolded();
        value.credential.password.fill('\0');
        value.credential.sessionState.fill('\0');
        if (!sameIdentity) {
            finish(QStringLiteral("identity-mismatch"));
            return;
        }
        if (operation_->icloudAuthenticationPassword.isEmpty()) {
            readICloudRetainedPassword();
            return;
        }
        QByteArray password = operation_->icloudAuthenticationPassword;
        operation_->icloudAuthenticationPassword.fill('\0');
        operation_->icloudAuthenticationPassword.clear();
        icloudDrive_->begin(operation_->icloudAppleAccount, password);
        password.fill('\0');
    });
}

void AccountsService::readICloudRetainedPassword() {
    if (!operation_ || operation_->kind != QStringLiteral("connect-icloud-files")
        || !validCredentialReference(operation_->icloudRetainedReference)) {
        finish(QStringLiteral("reconnect-required"));
        return;
    }
    const auto reference = operation_->icloudRetainedReference;
    vaultWork([reference](CredentialVault &vault, GCancellable *cancel) {
        // This is an explicit reconnect, so unlocking the saved opt-in secret
        // is permitted. Routine CheckFiles never reaches this path.
        return vault.read(reference, true, cancel);
    }, [this](VaultResult value) mutable {
        if (operation_->cancelled || operation_->timedOut) {
            value.credential.password.fill('\0');
            value.credential.sessionState.fill('\0');
            finish(operation_->timedOut ? QStringLiteral("timed-out") : QStringLiteral("cancelled"));
            return;
        }
        const auto error = vaultError(value.status);
        const auto account = resolveAccount(saved_, operation_->accountId);
        if (!error.isEmpty() || !account || !account->experimentalFiles
            || account->experimentalFiles->details.retentionMode
                != QStringLiteral("primary-password-retained")
            || !account->experimentalFiles->details.retainedPasswordGeneration
            || *account->experimentalFiles->details.retainedPasswordGeneration
                != operation_->icloudRetainedReference.generation
            || !exactICloudDriveReconnectCredential(value.credential,
                                                     operation_->icloudAppleAccount)) {
            value.credential.password.fill('\0');
            value.credential.sessionState.fill('\0');
            finish(!error.isEmpty() ? error : QStringLiteral("reconnect-required"));
            return;
        }
        QByteArray password = std::move(value.credential.password);
        if (operation_->icloudRetainPrimaryPassword) {
            operation_->icloudReconnectCredential = value.credential;
            operation_->icloudReconnectCredential.password = password;
        }
        value.credential.sessionState.fill('\0');
        icloudDrive_->begin(operation_->icloudAppleAccount, password);
        password.fill('\0');
    });
}

bool AccountsService::SubmitICloudDriveChallenge(const QString &id, const QString &response) {
    if (!operation_ || operation_->id != id || operation_->owner != caller()
        || operation_->kind != QStringLiteral("connect-icloud-files")
        || !operation_->icloudChallenge)
        return reject("InvalidRequest", "No iCloud Drive challenge is awaiting this caller.");
    const auto pending = *operation_->icloudChallenge;
    const bool smsSwitch = pending == ICloudDriveChallengeKind::TwoFactor
        && operation_->icloudSmsAlternative && response == QStringLiteral("sms");
    static const QRegularExpression codePattern(QStringLiteral("\\A[0-9]{6}\\z"));
    if (!smsSwitch || response != QStringLiteral("sms")) {
        if (!codePattern.match(response).hasMatch())
            return reject("InvalidRequest", "Enter the six-digit verification code.");
    }
    const auto submitKind = smsSwitch ? ICloudDriveChallengeKind::Sms : pending;
    operation_->icloudChallenge.reset();
    operation_->icloudSmsAlternative = false;
    QString secret = smsSwitch ? QString() : response;
    icloudDrive_->submitChallenge(submitKind, secret);
    secret.fill(QChar{});
    return true;
}

void AccountsService::icloudDriveChallenge(const HyprShelld::ICloudDriveChallenge &challenge) {
    if (!operation_ || operation_->kind != QStringLiteral("connect-icloud-files")
        || operation_->cancelled) return;
    operation_->icloudChallenge = challenge.kind;
    operation_->icloudSmsAlternative = challenge.smsAlternativeAvailable;
    emit icloudDriveChallengeRequested(operation_->owner, operation_->id,
        challenge.kind == ICloudDriveChallengeKind::TwoFactor
            ? QStringLiteral("two-factor") : QStringLiteral("sms"),
        challenge.smsAlternativeAvailable ? QStringLiteral("sms-available") : QString());
}

void AccountsService::icloudDriveCompleted(const ICloudDriveResult &result) {
    if (!operation_ || operation_->cancelled
        || (operation_->kind != QStringLiteral("connect-icloud-files")
            && operation_->kind != QStringLiteral("check-icloud-files"))) return;
    const auto expectedRoot = icloudRootBinding(operation_->kind == QStringLiteral("connect-icloud-files")
        ? operation_->icloudAppleAccount : operation_->icloudCredential.loginName);
    if (result.version != QStringLiteral("1.75.1")
        || result.rootLabel != QStringLiteral("iCloud Drive")
        || !validExperimentalAccountBinding(result.rootBinding)
        || !passwordlessICloudSession(result.protectedConfigState)) {
        filesStatus_[operation_->accountId] = QStringLiteral("adapter-protocol-changed");
        finish(QStringLiteral("adapter-protocol-changed"));
        return;
    }
    const auto account = resolveAccount(saved_, operation_->accountId);
    if (!account || result.rootBinding != expectedRoot) {
        filesStatus_[operation_->accountId] = QStringLiteral("apple-account-binding-mismatch");
        finish(QStringLiteral("apple-account-binding-mismatch"));
        return;
    }
    prepareICloudDriveCandidate(result);
}

void AccountsService::prepareICloudDriveCandidate(const ICloudDriveResult &result) {
    if (!operation_) return;
    const bool checking = operation_->kind == QStringLiteral("check-icloud-files");
    auto candidate = saved_;
    auto *record = findAccount(candidate, operation_->accountId);
    auto *connection = findFilesConnection(candidate, operation_->accountId);
    const QString connectionId = connection ? connection->id : uuid();
    const QString existingRetentionMode = connection && connection->experimental
        ? connection->experimental->retentionMode : QString();
    const std::optional<QString> existingRetainedPasswordGeneration =
        connection && connection->experimental
            ? connection->experimental->retainedPasswordGeneration : std::nullopt;
    QString grantId;
    CredentialReference replaced;
    if (connection && connection->grantIds.size() == 1) {
        grantId = connection->grantIds.constFirst();
        if (const auto *grant = findGrant(candidate, grantId)) replaced = grant->credential;
    } else {
        grantId = uuid();
    }
    if (!record || (connection && (!connection->experimental
            || connection->adapter != QStringLiteral("rclone-icloud-drive")))) {
        finish(QStringLiteral("storage-error"));
        return;
    }
    const CredentialReference reference{operation_->accountId, uuid()};
    auto *grant = findGrant(candidate, grantId);
    if (!grant) {
        AuthorizationGrant created;
        created.id = grantId;
        created.accountId = operation_->accountId;
        created.authType = QStringLiteral("icloud-drive-session");
        created.credential = reference;
        created.roles = {QStringLiteral("files")};
        candidate.grants.append(created);
    } else {
        grant->credential = reference;
        grant->authType = QStringLiteral("icloud-drive-session");
        grant->clientId.clear();
        grant->grantedScopes.clear();
        grant->renewalPending = false;
        grant->audiences.clear();
        grant->roles = {QStringLiteral("files")};
    }
    candidate.serviceConnections.removeIf([&](const ServiceConnection &value) {
        return value.accountId == operation_->accountId && value.kind == QStringLiteral("files");
    });
    const auto checked = QDateTime::currentDateTimeUtc();
    QString resourceId;
    if (const auto existing = resolveAccount(saved_, operation_->accountId);
        existing && existing->experimentalFiles)
        resourceId = existing->experimentalFiles->details.resourceId;
    do {
        if (resourceId.isEmpty() || resourceId == result.rootBinding)
            resourceId = opaqueExperimentalResourceId();
    } while (!validExperimentalResourceId(resourceId) || resourceId == result.rootBinding);
    ServiceConnection replacement;
    replacement.id = connectionId;
    replacement.accountId = operation_->accountId;
    replacement.kind = QStringLiteral("files");
    replacement.adapter = QStringLiteral("rclone-icloud-drive");
    replacement.grantIds = {grantId};
    replacement.lastCheckedUtc = checked;
    std::optional<QString> retainedPasswordGeneration;
    QString retentionMode = QStringLiteral("session-only");
    if (checking) {
        retentionMode = existingRetentionMode;
        retainedPasswordGeneration = existingRetainedPasswordGeneration;
    } else if (operation_->icloudRetainPrimaryPassword) {
        retentionMode = QStringLiteral("primary-password-retained");
        retainedPasswordGeneration = uuid();
    }
    replacement.experimental = ExperimentalServiceDetails{
        QStringLiteral("1.75.1"), resourceId, QStringLiteral("iCloud Drive"),
        QStringLiteral("hyprshelld-secret-service"),
        QStringLiteral("apple-account-verified"), retentionMode,
        {QStringLiteral("drive-service-validation")}, retainedPasswordGeneration};
    candidate.serviceConnections.append(replacement);

    operation_->icloudCredential.sessionState = result.protectedConfigState;
    operation_->icloudCredential.rootBinding = result.rootBinding;
    operation_->stagedReferences = {reference};
    operation_->replacedReferences.clear();
    if (validCredentialReference(replaced)) operation_->replacedReferences.append(replaced);
    operation_->serviceCredentials.clear();
    operation_->serviceCredentials.append(operation_->icloudCredential);
    if (!checking && validCredentialReference(operation_->icloudRetainedReference)
        && !operation_->replacedReferences.contains(operation_->icloudRetainedReference))
        operation_->replacedReferences.append(operation_->icloudRetainedReference);
    if (!checking && retainedPasswordGeneration) {
        const CredentialReference passwordReference{
            operation_->accountId, *retainedPasswordGeneration};
        operation_->icloudReconnectCredential.rootBinding = result.rootBinding;
        if (!exactICloudDriveReconnectCredential(operation_->icloudReconnectCredential,
                                                  operation_->icloudAppleAccount)) {
            finish(QStringLiteral("storage-error"));
            return;
        }
        operation_->stagedReferences.append(passwordReference);
        operation_->serviceCredentials.append(operation_->icloudReconnectCredential);
    }
    operation_->icloudCredential.password.fill('\0');
    operation_->icloudCredential.sessionState.fill('\0');
    operation_->icloudReconnectCredential.password.fill('\0');
    operation_->candidateSnapshot = candidate;
    if (!validAccountSnapshot(candidate)) {
        finish(QStringLiteral("storage-error"));
        return;
    }
    stageServiceCandidate();
}

void AccountsService::icloudDriveFailed(ICloudDriveError error) {
    if (!operation_ || (operation_->kind != QStringLiteral("connect-icloud-files")
        && operation_->kind != QStringLiteral("check-icloud-files"))) return;
    const auto code = icloudDriveFailure(error);
    if (!operation_->accountId.isEmpty()) filesStatus_[operation_->accountId] = code;
    finish(code);
}

bool AccountsService::BeginCalDav(const QString &id, const QString &preset, const QString &server,
        const QString &loginName, const QString &appPassword, const QString &reconnect) {
    if ((!calendarAccount(preset) && preset != "fastmail") || !calendarInput(loginName, appPassword))
        return reject("InvalidRequest", "Choose a calendar provider and enter its dedicated app credentials.");
    const auto canonical = CalDavProvider::canonicalServer(preset, server);
    if (canonical.isEmpty()) return reject("InvalidRequest", "Use the calendar provider's HTTPS address.");
    const int index = indexOf(reconnect);
    const auto account = index >= 0 ? resolveAccount(saved_, reconnect) : std::optional<ResolvedAccount>{};
    if (!reconnect.isEmpty() && (!account || !calendarAccount(*account)
        || account->providerId != preset || account->server != canonical || account->removalPending))
        return reject("InvalidRequest", "Choose the original calendar account to reconnect.");
    if (account && account->providerId == QStringLiteral("icloud") && account->experimentalFiles)
        return reject("DependentService",
            "Disconnect iCloud Drive before reconnecting the iCloud Calendar identity.");
    if (reconnect.isEmpty() && saved_.accounts.size() >= 32)
        return reject("InvalidRequest", "The account limit has been reached.");
    if (!admit(id, reconnect.isEmpty() ? "add" : "reconnect", reconnect)) return false;
    operation_->providerId = preset;
    operation_->server = canonical;
    operation_->calendarCredential.providerId = "caldav";
    operation_->calendarCredential.loginName = loginName;
    operation_->calendarCredential.password = appPassword.toUtf8();
    operation_->calendarCredential.issuer = canonical;
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        vaultWork([](CredentialVault &vault, GCancellable *cancel) { return result(vault.ensureReady(true, cancel)); },
            [this](VaultResult value) {
                if (operation_->cancelled || operation_->timedOut) {
                    finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
                }
                const auto error = vaultError(value.status);
                if (!error.isEmpty()) { finish(error); return; }
                caldav_->start(operation_->providerId, operation_->server, operation_->calendarCredential.loginName,
                    QString::fromUtf8(operation_->calendarCredential.password));
            });
    });
    return true;
}

bool AccountsService::ConnectCalendars(const QString &id, const QString &accountId,
        const QString &loginName, const QString &appPassword) {
    return calendarOperation(id, accountId, loginName, appPassword, false);
}

bool AccountsService::CheckCalendars(const QString &id, const QString &accountId) {
    if (const auto *connection = findCalendarConnection(saved_, accountId);
        connection && connection->registered) return checkRegisteredService(id, accountId, QStringLiteral("calendar"));
    return calendarOperation(id, accountId, {}, {}, true);
}

bool AccountsService::checkRegisteredService(const QString &id, const QString &accountId,
                                              const QString &kind) {
    const auto account = resolveAccount(saved_, accountId);
    const auto *connection = kind == QStringLiteral("calendar") ? findCalendarConnection(saved_, accountId)
        : kind == QStringLiteral("email") ? findEmailConnection(saved_, accountId)
        : findFilesConnection(saved_, accountId);
    if (!account || account->removalPending || !connection || !connection->registered
        || connection->grantIds.size() != 1 || !registeredKind(account->providerId, kind))
        return reject("InvalidRequest", "Choose a connected provider API service.");
    const auto *grant = findGrant(saved_, connection->grantIds.constFirst());
    if (!grant) return reject("InvalidRequest", "The service authorization is unavailable.");
    const bool available = account->providerId == QStringLiteral("google")
        ? google_->configured() && account->clientId == google_->clientId()
        : account->providerId == QStringLiteral("microsoft")
            ? microsoft_->configured() && account->clientId == microsoft_->clientId()
            : account->providerId == QStringLiteral("fastmail")
                ? fastmail_->configured() && account->clientId == fastmail_->clientId()
                : dropbox_->configured() && validDropboxClientId(dropbox_->clientId())
                    && account->clientId == dropbox_->clientId();
    if (!available) return reject("ProviderUnavailable", "The saved provider registration is unavailable in this build.");
    if (grant->renewalPending)
        return reject("ReconnectRequired", "Service renewal was interrupted. Reconnect this service first.");
    if (!admit(id, QStringLiteral("check-service"), accountId)) return false;
    operation_->providerId = account->providerId;
    operation_->serviceKind = kind;
    operation_->readReferences = {grant->credential};
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        cleanReferences(operation_->accountId, !operation_->apiLeaseCompleted && !operation_->driveCompleted, [this](QString error) {
            if (operation_->cancelled || operation_->timedOut) {
                finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
            }
            if (!error.isEmpty()) { finish(error); return; }
            const auto reference = operation_->readReferences.constFirst();
            vaultWork([reference, allowPrompt = !operation_->apiLeaseCompleted && !operation_->driveCompleted](
                          CredentialVault &vault, GCancellable *cancel) {
                return vault.read(reference, allowPrompt, cancel);
            }, [this](VaultResult value) {
                if (operation_->cancelled || operation_->timedOut) {
                    finish(operation_->timedOut ? "timed-out" : "cancelled"); return;
                }
                const auto error = vaultError(value.status);
                if (!error.isEmpty()) {
                    const auto kind = operation_->serviceKind;
                    if (kind == QStringLiteral("calendar")) {
                        if (value.status != VaultStatus::Cancelled)
                            calendarStatus_[operation_->accountId] = calendarVaultFailure(value.status);
                    } else {
                        auto &status = kind == QStringLiteral("email") ? emailStatus_ : filesStatus_;
                        status[operation_->accountId] = error;
                    }
                    finish(error); return;
                }
                const auto account = resolveAccount(saved_, operation_->accountId);
                const auto *connection = operation_->serviceKind == QStringLiteral("calendar")
                    ? findCalendarConnection(saved_, operation_->accountId)
                    : operation_->serviceKind == QStringLiteral("email")
                        ? findEmailConnection(saved_, operation_->accountId)
                        : findFilesConnection(saved_, operation_->accountId);
                const auto *grant = connection && connection->grantIds.size() == 1
                    ? findGrant(saved_, connection->grantIds.constFirst()) : nullptr;
                if (!account || !grant || value.credential.providerId != account->providerId) {
                    finish("invalid-credentials"); return;
                }
                if (operation_->providerId == QStringLiteral("google"))
                    google_->checkService(operation_->serviceKind, *account, grant->grantedScopes, value.credential);
                else if (operation_->providerId == QStringLiteral("microsoft"))
                    microsoft_->checkService(operation_->serviceKind, *account, grant->grantedScopes, value.credential);
                else if (operation_->providerId == QStringLiteral("fastmail")) {
                    const auto serviceScopes = grant->grantedScopes;
                    auto pending = saved_;
                    auto *pendingGrant = findGrant(pending, grant->id);
                    if (!pendingGrant) { finish("storage-error"); return; }
                    pendingGrant->renewalPending = true;
                    if (!save(pending)) { finish("storage-error"); return; }
                    publish();
                    auto scoped = *account;
                    scoped.grantedScopes = serviceScopes;
                    fastmail_->checkService(scoped, value.credential, operation_->serviceKind);
                } else dropbox_->checkService(*account, value.credential);
            });
        });
    });
    return true;
}

bool AccountsService::rebuildCalendarBindings(AccountSnapshot &snapshot, const QString &accountId, const QString &loginName) {
    const auto account = resolveAccount(snapshot, accountId);
    auto *binding = findCalendarBinding(snapshot, accountId);
    if (!binding) return true;

    QList<CalendarSourceBinding> currentSources;
    QList<CalendarSourceBinding> detachedSources;
    for (auto source : std::as_const(binding->sources)) {
        bool discovered = false;
        if (account && account->calendar && !account->removalPending)
            for (const auto &calendar : account->calendar->calendars) if (calendar.url == source.url) {
                discovered = true;
                if (loginName.isEmpty() || source.loginName == loginName)
                    source.displayName = calendar.displayName;
            }
        if (discovered && !loginName.isEmpty() && source.loginName != loginName) {
            // The EDS source UID owns its cache. Never retarget it to a
            // different DAV identity: park the exact old source under an
            // unprivileged orphan owner and create a fresh live source below.
            source.retained = true;
            source.syncState = "paused:" + uuid();
            detachedSources.append(std::move(source));
            continue;
        }
        // Metadata-only account renewal has no independently checked DAV
        // login. It must not reactivate a cache parked by a prior login change.
        source.retained = !discovered || (source.retained && loginName.isEmpty());
        if (discovered) {
            source.accountName = account->displayName;
            source.credentialGeneration = account->calendar->credentialGeneration;
            source.principalUrl = account->calendar->principalUrl;
        }
        source.syncState = (discovered && !source.retained && binding->enabled ? "active:" : "paused:") + uuid();
        currentSources.append(std::move(source));
    }

    qsizetype freshSourceCount = 0;
    if (account && binding->enabled && account->calendar && !loginName.isEmpty()) {
        for (const auto &calendar : account->calendar->calendars) {
            bool exists = false;
            for (const auto &source : std::as_const(currentSources))
                if (source.accountId == accountId && source.url == calendar.url) { exists = true; break; }
            if (!exists) ++freshSourceCount;
        }
    }
    if (calendarSourceCount(snapshot) + freshSourceCount > 256
        || (!detachedSources.isEmpty() && snapshot.consumerBindings.size() >= 288)) return false;

    binding->sources = std::move(currentSources);
    if (account && binding->enabled && account->calendar && !loginName.isEmpty()) {
        for (const auto &calendar : account->calendar->calendars) {
            bool exists = false;
            for (const auto &source : std::as_const(binding->sources))
                if (source.accountId == accountId && source.url == calendar.url) { exists = true; break; }
            if (!exists) binding->sources.append({uuid(), accountId, account->providerId, account->displayName,
                calendar.displayName, calendar.url, loginName, account->calendar->principalUrl,
                account->calendar->credentialGeneration, "active:" + uuid(), false, false});
        }
    }

    if (!detachedSources.isEmpty()) {
        const auto orphanAccountId = uuid();
        for (auto &source : detachedSources) source.accountId = orphanAccountId;
        snapshot.consumerBindings.append({uuid(), orphanAccountId, {}, QStringLiteral("eds-calendar"), false,
                                           std::move(detachedSources)});
    }
    return true;
}

bool AccountsService::SetCalendarSharing(const QString &id, const QString &accountId, bool enabled) {
    if (!storeReady_ || !sharingReady_)
        return reject("Unavailable", "Calendar sharing is unavailable until the account store is safely reloaded.");
    const int index = indexOf(accountId);
    const auto resolved = index >= 0 ? resolveAccount(saved_, accountId) : std::optional<ResolvedAccount>{};
    if (!resolved || resolved->removalPending || !resolved->calendar)
        return reject("InvalidRequest", "Choose a saved calendar connection.");
    if (enabled && resolved->calendar->calendars.isEmpty())
        return reject("InvalidRequest", "No calendars have been discovered for this account yet.");
    if (!admit(id, "calendar-sharing", accountId)) return false;
    const auto account = *resolved;
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation, account, enabled] {
        if (!operation_ || operation_->generation != generation) return;
        auto persist = [this, account, enabled](const QString &login) {
            auto candidate = saved_;
            auto *binding = findCalendarBinding(candidate, account.id);
            if (!binding) { finish("storage-error"); return; }
            binding->enabled = enabled;
            if (!rebuildCalendarBindings(candidate, account.id, login)) { finish("calendar-source-limit"); return; }
            operation_->committed = true;
            operation_->sharingWait = true;
            if (!save(candidate)) { finish("storage-error"); return; }
            sharingDeadline_.start();
            publish();
            finishCalendarSharing();
        };
        if (!enabled) { persist({}); return; }
        vaultWork([reference = CredentialReference{account.id, account.calendar->credentialGeneration}]
                  (CredentialVault &vault, GCancellable *cancel) { return vault.read(reference, true, cancel); },
            [this, account, persist = std::move(persist)](VaultResult value) {
                const auto error = vaultError(value.status);
                if (operation_->cancelled || operation_->timedOut) { finish(operation_->timedOut ? "timed-out" : "cancelled"); return; }
                if (!error.isEmpty()) { finish(error); return; }
                if (value.credential.providerId != "caldav" || value.credential.issuer != account.calendar->server
                    || !calendarInput(value.credential.loginName, QString::fromUtf8(value.credential.password))) {
                    value.credential.password.fill('\0'); finish("invalid-credentials"); return;
                }
                const auto login = value.credential.loginName;
                value.credential.password.fill('\0');
                persist(login);
            });
    });
    return true;
}

bool AccountsService::RequestCalendarAuthentication(const QString &sourceUid) {
    if (!storeReady_ || !sharingReady_ || !validAccountId(sourceUid)) return false;
    for (const auto &source : calendarSources(saved_)) {
        if (source.sourceUid != sourceUid || !calendarBindingAuthorized(saved_, source)) continue;
        calendarBridge_->requestAuthentication(sourceUid);
        return true;
    }
    return false;
}

void AccountsService::calendarSourceChanged(const QString &uid, const QString &token, const QString &status,
                                           const QString &error, bool published) {
    if (!sharingReady_) return;
    bool found = false;
    auto candidate = saved_;
    bool persist = false;
    for (auto &binding : candidate.consumerBindings) for (auto &source : binding.sources) {
        if (source.sourceUid != uid || source.syncState != token) continue;
        found = true;
        if (published && !source.published) { source.published = true; persist = true; }
    }
    if (!found) return;
    sourceStatus_[uid] = status; sourceErrors_[uid] = error; sourceReceipts_[uid] = token;
    if (persist && !save(candidate)) {
        sourceStatus_[uid] = "binding-changed"; sourceErrors_[uid] = "binding-changed";
        calendarBridge_->deny();
    }
    publish();
    finishCalendarSharing();
}

void AccountsService::finishCalendarSharing() {
    if (!operation_ || !operation_->sharingWait) return;
    QString error;
    bool pending = false;
    bool activeSource = false;
    for (const auto &source : calendarSources(saved_)) {
        if (source.accountId != operation_->accountId) continue;
        activeSource = activeSource || source.syncState.startsWith("active:");
        if (sourceReceipts_.value(source.sourceUid) != source.syncState) { pending = true; continue; }
        const auto status = sourceStatus_.value(source.sourceUid);
        if (source.syncState.startsWith("paused:") && status != "paused") error = "pause-unconfirmed";
        else if (source.syncState.startsWith("active:") && status != "active")
            error = sourceErrors_.value(source.sourceUid, "offline");
    }
    if (pending) return;
    const auto account = resolveAccount(saved_, operation_->accountId);
    if (operation_->kind == "calendar-sharing" && account && account->calendarSharing && !activeSource)
        error = "backend-unavailable";
    sharingDeadline_.stop();
    operation_->sharingWait = false;
    if (operation_->kind == "remove" && error.isEmpty()) removeCredentials();
    else finish(error);
}

bool AccountsService::calendarOperation(const QString &id, const QString &accountId,
        const QString &loginName, const QString &appPassword, bool checkOnly) {
    const int index = indexOf(accountId);
    const auto resolved = index >= 0 ? resolveAccount(saved_, accountId) : std::optional<ResolvedAccount>{};
    if (!resolved || resolved->removalPending || !calendarProvider(resolved->providerId))
        return reject("InvalidRequest", "Choose an account with a supported calendar connection.");
    const auto account = *resolved;
    if (checkOnly && !account.calendar)
        return reject("InvalidRequest", "Connect this account's calendars first.");
    if (!checkOnly && calendarAccount(account))
        return reject("InvalidRequest", "Reconnect this calendar account to replace its credentials.");
    const bool needsCredential = !checkOnly && account.providerId == "fastmail";
    if (needsCredential ? !calendarInput(loginName, appPassword) : !loginName.isEmpty() || !appPassword.isEmpty())
        return reject("InvalidRequest", "Use the calendar provider's dedicated app credentials.");
    if (!admit(id, checkOnly ? "check-calendars" : "connect-calendars", accountId)) return false;
    operation_->providerId = account.providerId;
    operation_->server = checkOnly ? account.calendar->server
        : CalDavProvider::canonicalServer(account.providerId, account.providerId == "nextcloud" ? account.server : QString());
    if (needsCredential) {
        operation_->calendarCredential.providerId = "caldav";
        operation_->calendarCredential.loginName = loginName;
        operation_->calendarCredential.password = appPassword.toUtf8();
        operation_->calendarCredential.issuer = operation_->server;
    }
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation, account, checkOnly, needsCredential] {
        if (!operation_ || operation_->generation != generation) return;
        cleanReferences(account.id, true, [this, account, checkOnly, needsCredential](QString error) {
            if (operation_->cancelled || operation_->timedOut) { finish(operation_->timedOut ? "timed-out" : "cancelled"); return; }
            if (!error.isEmpty()) { finish(error); return; }
            const CredentialReference reference{account.id, checkOnly
                ? account.calendar->credentialGeneration : account.credentialGeneration};
            vaultWork([reference, needsCredential](CredentialVault &vault, GCancellable *cancel) {
                return needsCredential ? result(vault.ensureReady(true, cancel)) : vault.read(reference, true, cancel);
            }, [this, account, needsCredential](VaultResult value) {
                if (operation_->cancelled || operation_->timedOut) { finish(operation_->timedOut ? "timed-out" : "cancelled"); return; }
                const auto error = vaultError(value.status);
                if (!error.isEmpty()) {
                    if (value.status != VaultStatus::Cancelled) {
                        const auto state = calendarVaultFailure(value.status);
                        calendarStatus_[account.id] = state;
                        if (calendarAccount(account)) status_[account.id] = state;
                    }
                    finish(error); return;
                }
                beginCalendarDiscovery(account, needsCredential ? operation_->calendarCredential : value.credential);
                value.credential.password.fill('\0');
            });
        });
    });
    return true;
}

void AccountsService::beginCalendarDiscovery(const ResolvedAccount &account, const Credential &credential) {
    if (!operation_) return;
    const bool nextcloudCredential = operation_->kind == "connect-calendars" && account.providerId == "nextcloud"
        && credential.providerId == "nextcloud";
    if ((!nextcloudCredential && (credential.providerId != "caldav" || credential.issuer != operation_->server))
        || !calendarInput(credential.loginName, QString::fromUtf8(credential.password))) {
        providerFailed("invalid-credentials"); return;
    }
    operation_->calendarCredential = credential;
    operation_->calendarCredential.providerId = "caldav";
    operation_->calendarCredential.issuer = operation_->server;
    caldav_->start(account.providerId, operation_->server, credential.loginName, QString::fromUtf8(credential.password));
}

void AccountsService::calendarDiscovered(const CalDavDiscovery &discovery) {
    if (!operation_ || operation_->cancelled || operation_->calendarCredential.providerId != "caldav") return;
    const int index = indexOf(operation_->accountId);
    const bool calendarOnly = operation_->kind == "connect-calendars" || operation_->kind == "check-calendars";
    if (discovery.server != operation_->server || !validCalDavDiscovery(operation_->providerId, discovery)
        || (operation_->kind != "add" && index < 0)) {
        providerFailed("invalid-response"); return;
    }
    const auto existing = index >= 0 ? resolveAccount(saved_, operation_->accountId) : std::optional<ResolvedAccount>{};
    if (existing && ((calendarAccount(*existing) && existing->identity != discovery.principalUrl)
        || (existing->calendar && existing->calendar->principalUrl != discovery.principalUrl))) {
        providerFailed("identity-mismatch"); return;
    }
    if (!calendarOnly) for (const auto &stored : saved_.accounts) {
        const auto account = resolveAccount(saved_, stored.id);
        if (account && account->providerId == operation_->providerId && account->server == discovery.server
            && account->identity == discovery.principalUrl && account->id != operation_->accountId) {
            operation_->accountId = account->id;
            finish("duplicate-account"); return;
        }
    }
    for (const auto &stored : saved_.accounts) {
        const auto account = resolveAccount(saved_, stored.id);
        if (account && account->id != operation_->accountId && account->calendar
            && account->calendar->server == discovery.server && account->calendar->principalUrl == discovery.principalUrl) {
            operation_->accountId = account->id;
            finish("duplicate-account"); return;
        }
    }
    ResolvedAccount candidate = existing.value_or(ResolvedAccount{});
    if (!calendarOnly) {
        candidate.id = index >= 0 ? operation_->accountId : uuid();
        candidate.providerId = operation_->providerId;
        candidate.server = discovery.server;
        candidate.identity = discovery.principalUrl;
        candidate.displayName = operation_->calendarCredential.loginName.left(256);
        if (!candidate.displayName.isEmpty() && candidate.displayName.back().isHighSurrogate()) candidate.displayName.chop(1);
    }
    CalendarConnection connection;
    connection.server = discovery.server;
    connection.principalUrl = discovery.principalUrl;
    connection.calendarHomeUrl = discovery.calendarHomeUrl;
    connection.calendars = discovery.calendars;
    connection.lastCheckedUtc = QDateTime::currentDateTimeUtc();
    connection.credentialGeneration = candidate.calendar ? candidate.calendar->credentialGeneration : QString();
    candidate.calendar = connection;
    if (operation_->kind == "check-calendars") {
        auto checked = saved_;
        auto *storedConnection = findCalendarConnection(checked, candidate.id);
        auto *storedAccount = findAccount(checked, candidate.id);
        if (!storedConnection || !storedConnection->calendar || !storedAccount) {
            finish("storage-error");
            return;
        }
        storedConnection->calendar->server = connection.server;
        storedConnection->calendar->principalUrl = connection.principalUrl;
        storedConnection->calendar->calendarHomeUrl = connection.calendarHomeUrl;
        storedConnection->calendar->calendars = connection.calendars;
        storedConnection->lastCheckedUtc = connection.lastCheckedUtc;
        if (calendarAccount(candidate)) storedAccount->lastCheckedUtc = connection.lastCheckedUtc;
        if (!rebuildCalendarBindings(checked, candidate.id, operation_->calendarCredential.loginName)) {
            finish("calendar-source-limit");
            return;
        }
        const bool stored = save(checked);
        calendarStatus_[candidate.id] = stored ? "connected" : "storage-error";
        if (calendarAccount(candidate)) status_[candidate.id] = stored ? "connected" : "storage-error";
        finish(stored ? QString() : QString("storage-error"));
        return;
    }
    retainCredential(candidate, operation_->calendarCredential);
}

bool AccountsService::beginSignIn(const QString &id, const QString &providerId, const QString &canonical,
                                const QString &reconnect) {
    const int index = indexOf(reconnect);
    const auto account = index >= 0 ? resolveAccount(saved_, reconnect) : std::optional<ResolvedAccount>{};
    if (!reconnect.isEmpty() && (!account || account->providerId != providerId ||
        account->server != canonical || account->removalPending ||
        (providerId == "google" && account->clientId != google_->clientId()) ||
        (providerId == "microsoft" && account->clientId != microsoft_->clientId()) ||
        (providerId == "fastmail" && account->clientId != fastmail_->clientId())))
        return reject("InvalidRequest", "Use the account's HTTPS server address.");
    if (reconnect.isEmpty() && saved_.accounts.size() >= 32)
        return reject("InvalidRequest", "The account limit has been reached.");
    if (!admit(id, reconnect.isEmpty() ? "add" : "reconnect", reconnect)) return false;
    operation_->server = canonical;
    operation_->providerId = providerId;
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        vaultWork([](CredentialVault &vault, GCancellable *cancel) { return result(vault.ensureReady(true, cancel)); },
            [this](VaultResult value) {
                if (operation_->cancelled) { finish("cancelled"); return; }
                if (operation_->timedOut) { finish("timed-out"); return; }
                const auto error = vaultError(value.status);
                if (!error.isEmpty()) { finish(error); return; }
                if (operation_->providerId == "google") google_->begin();
                else if (operation_->providerId == "microsoft") microsoft_->begin();
                else if (operation_->providerId == "fastmail") fastmail_->begin();
                else provider_->begin(operation_->server);
            });
    });
    return true;
}

void AccountsService::finish(const QString &code) {
    if (!operation_) return;
    sharingDeadline_.stop();
    const auto finished = std::move(operation_);
    publish();
    if (finished->driveCompleted) {
        const bool ready = code.isEmpty() && storeReady_ && !queuedRemoval_
            && !finished->cancelled && !finished->timedOut
            && (finished->kind == "check-files" || (finished->committed
                && finished->driveTokenExpiry > QDateTime::currentMSecsSinceEpoch() + 5000));
        finished->driveCompleted(ready ? std::move(finished->filesCredential.password) : QByteArray{});
    } else if (finished->apiLeaseCompleted) {
        EmailCredentialLeaseResolution result;
        result.lease.requestId = finished->id;
        if (code.isEmpty() && finished->committed && storeReady_
            && emailCredentialLeaseStillAuthorized(saved_, finished->apiLease)) {
            result.granted = true;
            result.lease = std::move(finished->apiLease);
        } else {
            result.errorCode = (code == QStringLiteral("vault-locked")
                || code == QStringLiteral("vault-unavailable")
                || code == QStringLiteral("credentials-missing"))
                ? code : QStringLiteral("api-lease-unavailable");
        }
        finished->apiLeaseCompleted(std::move(result));
    } else {
        emit operationCompleted(finished->owner, finished->id, code, finished->accountId);
    }
    if (queuedRemoval_) {
        operation_ = std::move(queuedRemoval_);
        publish();
        startRemoval();
    }
}

void AccountsService::loginAuthenticated(const QString &server, const QString &loginName,
        const QString &password, const QString &identity, const QString &displayName) {
    if (!operation_ || operation_->providerId != "nextcloud" || operation_->cancelled
        || (operation_->kind != "add" && operation_->kind != "reconnect")) return;
    if (server != operation_->server || identity.isEmpty()) { finish("identity-mismatch"); return; }
    int index = indexOf(operation_->accountId);
    const auto existing = index >= 0 ? resolveAccount(saved_, operation_->accountId) : std::optional<ResolvedAccount>{};
    if (operation_->kind == "reconnect" && (!existing || existing->identity != identity)) {
        finish("identity-mismatch"); return;
    }
    for (const auto &stored : saved_.accounts) {
        const auto account = resolveAccount(saved_, stored.id);
        if (account && account->providerId == "nextcloud" && account->server == server
            && account->identity == identity && account->id != operation_->accountId) {
            operation_->accountId = account->id;
            finish("duplicate-account"); return;
        }
    }
    ResolvedAccount candidate = existing.value_or(ResolvedAccount{});
    candidate.id = index >= 0 ? operation_->accountId : uuid();
    candidate.providerId = QStringLiteral("nextcloud");
    candidate.server = server;
    candidate.identity = identity;
    candidate.displayName = displayName;
    retainCredential(candidate, Credential{loginName, password.toUtf8()});
}

void AccountsService::oauthAuthenticated(const QString &providerId, const QString &identity, const QString &displayName,
        bool emailVerified, const QStringList &scopes, const Credential &credential) {
    if (!operation_ || operation_->cancelled || operation_->providerId != providerId
        || (operation_->kind != "add" && operation_->kind != "reconnect" && operation_->kind != "check")) return;
    const int index = indexOf(operation_->accountId);
    const bool google = providerId == "google";
    const bool fastmail = providerId == "fastmail";
    const auto clientId = google ? google_->clientId() : fastmail ? fastmail_->clientId() : microsoft_->clientId();
    const auto issuer = google ? QStringLiteral("https://accounts.google.com") : credential.issuer;
    const auto existing = index >= 0 ? resolveAccount(saved_, operation_->accountId) : std::optional<ResolvedAccount>{};
    if (credential.providerId != providerId || serializeCredential(credential).isEmpty()
        || !(google ? validGoogleScopes(scopes) : fastmail ? validFastmailScopes(scopes) : validMicrosoftScopes(scopes))
        || (fastmail && !validFastmailIdentity(identity))
        || (!google && emailVerified)) {
        providerFailed("invalid-response"); return;
    }
    if (operation_->kind != "add" && (!existing || existing->identity != identity
        || existing->clientId != clientId || existing->server != issuer)) {
        providerFailed("identity-mismatch"); return;
    }
    for (const auto &stored : saved_.accounts) {
        const auto account = resolveAccount(saved_, stored.id);
        if (account && account->providerId == providerId && account->clientId == clientId && account->server == issuer
            && account->identity == identity && account->id != operation_->accountId) {
            operation_->accountId = account->id;
            finish("duplicate-account"); return;
        }
    }
    ResolvedAccount candidate = existing.value_or(ResolvedAccount{});
    candidate.id = index >= 0 ? operation_->accountId : uuid();
    candidate.providerId = providerId;
    candidate.server = issuer;
    candidate.identity = identity;
    candidate.displayName = displayName;
    candidate.clientId = clientId;
    candidate.grantedScopes = scopes;
    candidate.emailVerified = emailVerified;
    candidate.renewalPending = false;
    retainCredential(candidate, credential);
}

void AccountsService::registeredServiceAuthorized(const RegisteredServiceAuthorization &authorization) {
    if (!operation_ || operation_->cancelled
        || (operation_->kind != QStringLiteral("connect-service")
            && operation_->kind != QStringLiteral("check-service"))
        || operation_->providerId != authorization.providerId
        || operation_->serviceKind != authorization.serviceKind) return;
    const auto providerId = authorization.providerId;
    const auto kind = authorization.serviceKind;
    const bool dropbox = providerId == QStringLiteral("dropbox");
    const auto existing = operation_->accountId.isEmpty() ? std::optional<ResolvedAccount>{}
        : resolveAccount(saved_, operation_->accountId);
    const auto clientId = providerId == QStringLiteral("google") ? google_->clientId()
        : providerId == QStringLiteral("microsoft") ? microsoft_->clientId()
        : providerId == QStringLiteral("fastmail") ? fastmail_->clientId() : dropbox_->clientId();
    const bool scopesValid = providerId == QStringLiteral("google")
        ? validGoogleServiceScopes(authorization.grantedScopes, kind)
        : providerId == QStringLiteral("microsoft")
            ? (operation_->kind == QStringLiteral("check-service")
                ? validMicrosoftServiceScopes(authorization.grantedScopes, kind)
                : authorization.grantedScopes == microsoftServiceScopes(kind))
            : providerId == QStringLiteral("fastmail")
                ? validFastmailServiceScopes(authorization.grantedScopes, kind)
                : validDropboxServiceScopes(authorization.grantedScopes, kind);
    const QString issuer = dropbox ? QStringLiteral("https://api.dropboxapi.com")
        : providerId == QStringLiteral("google") ? QStringLiteral("https://accounts.google.com")
        : providerId == QStringLiteral("fastmail") ? QStringLiteral("https://api.fastmail.com")
        : authorization.credential.issuer;
    if (!registeredKind(providerId, kind) || !scopesValid || authorization.identity.isEmpty()
        || authorization.credential.providerId != providerId
        || (authorization.credential.issuer != issuer
            && !(providerId == QStringLiteral("google")
                && authorization.credential.issuer == QStringLiteral("accounts.google.com")))
        || serializeCredential(authorization.credential).isEmpty()
        || (dropbox && (authorization.credential.clientId != clientId
            || authorization.credential.identity != authorization.identity))
        || (existing && (existing->providerId != providerId || existing->identity != authorization.identity
            || existing->server != issuer || existing->clientId != clientId))
        || (!existing && !dropbox)) {
        providerFailed("identity-mismatch"); return;
    }
    if (providerId == QStringLiteral("microsoft") && kind == QStringLiteral("files")) {
        const auto &driveId = authorization.details.resourceId;
        if (driveId.isEmpty()) { providerFailed("drive-unavailable"); return; }
        if (existing->registeredFiles && !existing->registeredFiles->resourceId.isEmpty()
            && existing->registeredFiles->resourceId != driveId) {
            providerFailed("drive-changed"); return;
        }
    }
    if (!existing) for (const auto &record : saved_.accounts) {
        if (record.providerId == QStringLiteral("dropbox") && record.identity == authorization.identity
            && record.server == issuer) {
            operation_->accountId = record.id;
            finish("duplicate-account"); return;
        }
    }
    auto candidate = saved_;
    QString accountId = existing ? existing->id : uuid();
    operation_->createdAccount = !existing;
    if (!existing) {
        AccountRecord account;
        account.id = accountId;
        account.providerId = providerId;
        account.server = issuer;
        account.identity = authorization.identity;
        account.displayName = authorization.accountDisplayName;
        account.primaryGrantId = uuid();
        account.lastCheckedUtc = QDateTime::currentDateTimeUtc();
        candidate.accounts.append(account);
    }
    auto *previousConnection = kind == QStringLiteral("calendar") ? findCalendarConnection(candidate, accountId)
        : kind == QStringLiteral("email") ? findEmailConnection(candidate, accountId)
        : findFilesConnection(candidate, accountId);
    if (kind == "files" && operation_->kind == "check-service"
        && previousConnection && previousConnection->registered) {
        if (!previousConnection->registered->resourceId.isEmpty()
            && authorization.details.resourceId != previousConnection->registered->resourceId) {
            providerFailed("identity-mismatch");
            return;
        }
        if (operation_->driveCompleted && authorization.mailAccessToken != authorization.credential.refreshToken) {
            operation_->filesCredential.password = authorization.mailAccessToken;
            operation_->driveTokenExpiry = authorization.mailAccessExpiresAtUnixMs;
        }
    }
    if (kind == QStringLiteral("email") && operation_->kind == QStringLiteral("check-service")
        && previousConnection && previousConnection->registered) {
        auto *grant = previousConnection->grantIds.size() == 1
            ? findGrant(candidate, previousConnection->grantIds.first()) : nullptr;
        if (!grant || grant->grantedScopes != authorization.grantedScopes
            || grant->credential != operation_->readReferences.constFirst()
            || previousConnection->adapter != authorization.adapter
            || (providerId == QStringLiteral("fastmail")
                && authorization.details.resourceId != authorization.identity)
            || (providerId == QStringLiteral("google")
                && authorization.details.resourceId != previousConnection->registered->resourceId)) {
            providerFailed(QStringLiteral("identity-mismatch"));
            return;
        }
        // Renewal replaces only the vault reference. Keeping the same grant
        // and consumer receipt lets the original request commit its results.
        // A new sign-in or a changed connection still invalidates the receipt.
        const CredentialReference reference{accountId, uuid()};
        operation_->replacedReferences = {grant->credential};
        grant->credential = reference;
        grant->renewalPending = false;
        previousConnection->registered = authorization.details;
        previousConnection->lastCheckedUtc = QDateTime::currentDateTimeUtc();
        if (auto *binding = findEmailConsumerBinding(candidate, accountId))
            binding->credentialGenerations = {reference.generation};
        if (!validAccountSnapshot(candidate)) { finish("invalid-response"); return; }
        if (operation_->apiLeaseCompleted) {
            auto &lease = operation_->apiLease;
            lease.credentialGeneration = reference.generation;
            const auto now = QDateTime::currentMSecsSinceEpoch();
            lease.expiresAtUnixMs = qMin(authorization.mailAccessExpiresAtUnixMs,
                                         now + EmailCredentialLease::maximumApiLifetimeMs);
            // Persist even an already-expired response's rotated refresh
            // credential. Only the final, unexpired bearer can be released.
            if (authorization.mailAccessToken != authorization.credential.refreshToken)
                lease.secret = authorization.mailAccessToken;
        }
        operation_->candidateSnapshot = std::move(candidate);
        operation_->stagedReferences = {reference};
        operation_->serviceCredentials = {authorization.credential};
        stageServiceCandidate();
        return;
    }
    if (previousConnection && previousConnection->calendar) {
        providerFailed("invalid-request"); return;
    }
    const QString connectionId = previousConnection ? previousConnection->id : uuid();
    const QStringList oldGrantIds = previousConnection ? previousConnection->grantIds : QStringList{};
    candidate.serviceConnections.removeIf([&](const ServiceConnection &connection) {
        return connection.accountId == accountId && connection.kind == kind;
    });
    for (const auto &grantId : oldGrantIds) {
        const auto *old = findGrant(candidate, grantId);
        if (!old) continue;
        bool shared = false;
        for (const auto &connection : candidate.serviceConnections)
            if (connection.grantIds.contains(grantId)) { shared = true; break; }
        const auto *record = findAccount(candidate, accountId);
        if (!shared && record && record->primaryGrantId != grantId) {
            operation_->replacedReferences.append(old->credential);
            candidate.grants.removeIf([&](const AuthorizationGrant &grant) { return grant.id == grantId; });
        }
    }
    const QString grantId = dropbox && existing ? findAccount(candidate, accountId)->primaryGrantId
        : dropbox ? candidate.accounts.last().primaryGrantId : uuid();
    if (dropbox && existing) {
        auto *old = findGrant(candidate, grantId);
        if (!old) { finish("storage-error"); return; }
        operation_->replacedReferences.append(old->credential);
        candidate.grants.removeIf([&](const AuthorizationGrant &grant) { return grant.id == grantId; });
    }
    const CredentialReference reference{accountId, uuid()};
    candidate.grants.append({grantId, accountId, registeredAuthType(providerId), reference,
        clientId, authorization.grantedScopes, false, {registeredAudience(providerId)}, {kind}});
    ServiceConnection connection;
    connection.id = connectionId;
    connection.accountId = accountId;
    connection.kind = kind;
    connection.adapter = authorization.adapter;
    connection.grantIds = {grantId};
    connection.lastCheckedUtc = QDateTime::currentDateTimeUtc();
    connection.registered = authorization.details;
    candidate.serviceConnections.append(connection);
    reconcileEmailConsumerBindings(candidate);
    if (!validAccountSnapshot(candidate)) { finish("invalid-response"); return; }
    operation_->accountId = accountId;
    operation_->candidateSnapshot = candidate;
    operation_->stagedReferences = {reference};
    operation_->serviceCredentials = {authorization.credential};
    stageServiceCandidate();
}

void AccountsService::retainCredential(ResolvedAccount candidate, const Credential &credential) {
    const int index = indexOf(operation_->accountId);
    const bool attachingCalendar = operation_->kind == "connect-calendars";
    const bool calendarOnly = calendarAccount(candidate);
    const bool calendarCredentialFlow = attachingCalendar || calendarOnly;
    const auto generation = uuid();
    auto committed = saved_;
    AccountRecord *storedAccount = index >= 0 ? findAccount(committed, operation_->accountId) : nullptr;
    if (!storedAccount) {
        candidate.id = candidate.id.isEmpty() ? uuid() : candidate.id;
        AccountRecord account;
        account.id = candidate.id;
        account.providerId = candidate.providerId;
        account.server = candidate.server;
        account.identity = candidate.identity;
        account.displayName = candidate.displayName;
        account.primaryGrantId = uuid();
        account.lastCheckedUtc = QDateTime::currentDateTimeUtc();
        account.emailVerified = candidate.emailVerified;
        committed.accounts.append(account);
        storedAccount = &committed.accounts.last();
        committed.grants.append({account.primaryGrantId, account.id,
            authTypeFor(account.providerId, calendarOnly), {account.id, generation},
            candidate.clientId, candidate.grantedScopes, candidate.renewalPending});
    } else if (!attachingCalendar) {
        storedAccount->providerId = candidate.providerId;
        storedAccount->server = candidate.server;
        storedAccount->identity = candidate.identity;
        storedAccount->displayName = candidate.displayName;
        storedAccount->lastCheckedUtc = QDateTime::currentDateTimeUtc();
        storedAccount->removalPending = false;
        storedAccount->emailVerified = candidate.emailVerified;
    }

    QString targetGrantId = storedAccount->primaryGrantId;
    ServiceConnection *calendarConnection = findCalendarConnection(committed, storedAccount->id);
    if (attachingCalendar) {
        if (calendarConnection && calendarConnection->grantIds.size() == 1
            && calendarConnection->grantIds.constFirst() != storedAccount->primaryGrantId)
            targetGrantId = calendarConnection->grantIds.constFirst();
        else targetGrantId = uuid();
    }
    auto *targetGrant = findGrant(committed, targetGrantId);
    if (!targetGrant) {
        committed.grants.append({targetGrantId, storedAccount->id, QStringLiteral("caldav-password"),
            {storedAccount->id, generation}, {}, {}, false});
        targetGrant = &committed.grants.last();
    }
    operation_->replacedGeneration = targetGrant->credential.generation;
    targetGrant->accountId = storedAccount->id;
    targetGrant->authType = authTypeFor(candidate.providerId, calendarCredentialFlow);
    targetGrant->credential = {storedAccount->id, generation};
    targetGrant->clientId = calendarCredentialFlow ? QString{} : candidate.clientId;
    targetGrant->grantedScopes = calendarCredentialFlow ? QStringList{} : candidate.grantedScopes;
    targetGrant->renewalPending = calendarCredentialFlow ? false : candidate.renewalPending;

    if (calendarCredentialFlow && candidate.calendar) {
        if (!calendarConnection) {
            committed.serviceConnections.append({uuid(), storedAccount->id, QStringLiteral("calendar"),
                QStringLiteral("caldav"), {targetGrantId}});
            calendarConnection = &committed.serviceConnections.last();
        }
        calendarConnection->grantIds = {targetGrantId};
        calendarConnection->calendar = CalendarServiceDetails{
            candidate.calendar->server,
            candidate.calendar->principalUrl,
            candidate.calendar->calendarHomeUrl,
            candidate.calendar->calendars,
        };
        calendarConnection->lastCheckedUtc = candidate.calendar->lastCheckedUtc;
        auto *binding = findCalendarBinding(committed, storedAccount->id);
        if (!binding) {
            committed.consumerBindings.append({uuid(), storedAccount->id, calendarConnection->id,
                QStringLiteral("eds-calendar"), candidate.calendarSharing, {}});
        } else {
            binding->serviceConnectionId = calendarConnection->id;
        }
    }

    operation_->accountId = storedAccount->id;
    const auto resolvedCandidate = resolveAccount(committed, storedAccount->id);
    if (!resolvedCandidate) { finish("storage-error"); return; }
    operation_->candidate = *resolvedCandidate;
    operation_->candidateSnapshot = committed;
    const CredentialReference reference{storedAccount->id, generation};
    operation_->stagedReference = reference;
    auto staged = saved_;
    if (index < 0) {
        staged = committed;
        auto *incomplete = findAccount(staged, storedAccount->id);
        if (!incomplete) { finish("storage-error"); return; }
        incomplete->removalPending = true;
    } else staged.cleanupRecords.append({QStringLiteral("vault-credential"), reference});
    if (!save(staged)) { finish("storage-error"); return; }
    operation_->staged = true;
    publish();
    vaultWork([reference, credential](CredentialVault &vault, GCancellable *cancel) {
        return result(vault.write(reference, credential, true, cancel));
    }, [this, reference](VaultResult value) {
        const QString failure = operation_->cancelled ? "cancelled" : operation_->timedOut ? "timed-out" : vaultError(value.status);
        if (!failure.isEmpty()) { abandonCandidate(failure); return; }
        auto committed = operation_->candidateSnapshot;
        if (!operation_->replacedGeneration.isEmpty() && operation_->replacedGeneration != reference.generation) {
            const CredentialReference old{reference.accountId, operation_->replacedGeneration};
            bool stillLive = false;
            for (const auto &grant : committed.grants) if (grant.credential == old) { stillLive = true; break; }
            if (!stillLive) committed.cleanupRecords.append({QStringLiteral("vault-credential"), old});
        }
        committed.cleanupRecords.removeIf([&](const CleanupRecord &cleanup) { return cleanup.credential == reference; });
        if (operation_->candidate.calendar
            && !rebuildCalendarBindings(committed, operation_->candidate.id,
                operation_->calendarCredential.providerId == "caldav" ? operation_->calendarCredential.loginName : QString())) {
            abandonCandidate("calendar-source-limit");
            return;
        }
        if (!save(committed)) {
            if (lastSaveMayHaveCommitted_) {
                operation_->committed = true;
                finish("storage-error");
            } else abandonCandidate("storage-error");
            return;
        }
        operation_->committed = true;
        if (operation_->kind != "connect-calendars") status_[operation_->accountId] = "connected";
        if (operation_->calendarCredential.providerId == "caldav") calendarStatus_[operation_->accountId] = "connected";
        publish();
        cleanReferences(operation_->accountId, false, [this](QString code) { finish(code.isEmpty() ? QString() : QString("cleanup-required")); });
    });
}

void AccountsService::abandonCandidate(const QString &code) {
    const auto reference = operation_->stagedReference;
    vaultWork([reference](CredentialVault &vault, GCancellable *cancel) {
        return result(vault.remove(reference, false, cancel));
    }, [this, reference, code](VaultResult value) {
        if (value.status != VaultStatus::Ready && value.status != VaultStatus::NotFound) { finish("cleanup-required"); return; }
        auto candidate = saved_;
        candidate.cleanupRecords.removeIf([&](const CleanupRecord &cleanup) { return cleanup.credential == reference; });
        if (operation_->kind == "add" && !queuedRemoval_) {
            eraseAccountGraph(candidate, operation_->accountId);
        }
        finish(save(candidate) ? code : QString("storage-error"));
    });
}

void AccountsService::cleanReferences(const QString &id, bool allowPrompt, std::function<void(QString)> completed) {
    QList<CredentialReference> references;
    for (const auto &cleanup : saved_.cleanupRecords)
        if (cleanup.credential.accountId == id) references.append(cleanup.credential);
    if (references.isEmpty()) { completed({}); return; }
    vaultWork([references, allowPrompt](CredentialVault &vault, GCancellable *cancel) {
        for (const auto &reference : references) {
            const auto status = vault.remove(reference, allowPrompt, cancel);
            if (status != VaultStatus::Ready && status != VaultStatus::NotFound) return result(status);
        }
        return result(VaultStatus::Ready);
    }, [this, references, completed = std::move(completed)](VaultResult value) {
        if (value.status != VaultStatus::Ready) { completed(vaultError(value.status)); return; }
        auto candidate = saved_;
        for (const auto &reference : references)
            candidate.cleanupRecords.removeIf([&](const CleanupRecord &cleanup) { return cleanup.credential == reference; });
        completed(save(candidate) ? QString() : QString("storage-error"));
    });
}

bool AccountsService::CheckAccount(const QString &id, const QString &accountId) {
    const int index = indexOf(accountId);
    const auto resolved = index >= 0 ? resolveAccount(saved_, accountId) : std::optional<ResolvedAccount>{};
    if (!resolved || resolved->removalPending)
        return reject("InvalidRequest", "Choose a saved account that is not being removed.");
    if (calendarAccount(*resolved)) return CheckCalendars(id, accountId);
    if (resolved->companionEmail) return CheckEmail(id, accountId);
    if (resolved->companionFiles) return CheckFiles(id, accountId);
    const auto *record = findAccount(saved_, accountId);
    const auto *primary = record ? findGrant(saved_, record->primaryGrantId) : nullptr;
    if (primary && primary->authType == QStringLiteral("mail-password")) return CheckEmail(id, accountId);
    if (primary && primary->authType == QStringLiteral("webdav-password")) return CheckFiles(id, accountId);
    if (primary && primary->authType == QStringLiteral("dropbox-oauth")) return CheckFiles(id, accountId);
    if (resolved->providerId == "google" && (!google_->configured() || resolved->clientId != google_->clientId()))
        return reject("ProviderUnavailable", "The saved Google client registration is unavailable in this build.");
    if (resolved->providerId == "microsoft" && (!microsoft_->configured() || resolved->clientId != microsoft_->clientId()))
        return reject("ProviderUnavailable", "The saved Microsoft client registration is unavailable in this build.");
    if (resolved->providerId == "fastmail" && (!fastmail_->configured() || resolved->clientId != fastmail_->clientId()))
        return reject("ProviderUnavailable", "The saved Fastmail client registration is unavailable in this build.");
    if (resolved->renewalPending)
        return reject("ReconnectRequired", "Fastmail renewal was interrupted. Reconnect before checking this account.");
    if (!admit(id, "check", accountId)) return false;
    operation_->providerId = resolved->providerId;
    operation_->server = resolved->server;
    const auto generation = operation_->generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (!operation_ || operation_->generation != generation) return;
        cleanReferences(operation_->accountId, true, [this](QString error) {
            if (operation_->cancelled || operation_->timedOut) { finish(operation_->timedOut ? "timed-out" : "cancelled"); return; }
            if (!error.isEmpty()) { finish(error); return; }
            const auto account = resolveAccount(saved_, operation_->accountId);
            if (!account) { finish("storage-error"); return; }
            const CredentialReference reference{account->id, account->credentialGeneration};
            vaultWork([reference](CredentialVault &vault, GCancellable *cancel) { return vault.read(reference, true, cancel); },
                [this, account = *account](VaultResult value) {
                    if (operation_->cancelled || operation_->timedOut) { finish(operation_->timedOut ? "timed-out" : "cancelled"); return; }
                    const auto error = vaultError(value.status);
                    if (!error.isEmpty()) {
                        if (value.status == VaultStatus::NotFound || value.status == VaultStatus::Invalid)
                            status_[account.id] = "reconnect-required";
                        else if (value.status == VaultStatus::Locked) status_[account.id] = "vault-locked";
                        else if (value.status != VaultStatus::Cancelled) status_[account.id] = "storage-error";
                        finish(error); return;
                    }
                    if (value.credential.providerId != account.providerId) { providerFailed("credentials-rejected"); return; }
                    if (account.providerId == "google") google_->check(account, value.credential);
                    else if (account.providerId == "microsoft") microsoft_->check(account, value.credential);
                    else if (account.providerId == "fastmail") {
                        // Refresh is destructive at this provider: replay of a
                        // consumed token revokes the grant. Persist uncertainty
                        // before transport can send, including across restart.
                        auto pending = saved_;
                        const auto *storedAccount = findAccount(pending, account.id);
                        auto *grant = storedAccount ? findGrant(pending, storedAccount->primaryGrantId) : nullptr;
                        if (!grant) { finish("storage-error"); return; }
                        grant->renewalPending = true;
                        if (!save(pending)) { finish("storage-error"); return; }
                        publish();
                        const auto pendingAccount = resolveAccount(pending, account.id);
                        if (!pendingAccount) { finish("storage-error"); return; }
                        fastmail_->check(*pendingAccount, value.credential);
                    }
                    else provider_->check(account.server, value.credential.loginName, QString::fromUtf8(value.credential.password));
                    value.credential.password.fill('\0');
                });
        });
    });
    return true;
}

void AccountsService::checked(const QString &identity, const QString &displayName) {
    if (!operation_ || operation_->providerId != "nextcloud" || operation_->kind != "check" || operation_->cancelled) return;
    const int index = indexOf(operation_->accountId);
    if (index < 0 || saved_.accounts[index].identity != identity) {
        status_[operation_->accountId] = "reconnect-required";
        finish("identity-mismatch"); return;
    }
    auto candidate = saved_;
    candidate.accounts[index].displayName = displayName;
    candidate.accounts[index].lastCheckedUtc = QDateTime::currentDateTimeUtc();
    const bool stored = save(candidate);
    status_[operation_->accountId] = stored ? "connected" : "storage-error";
    finish(stored ? QString() : QString("storage-error"));
}
void AccountsService::providerFailed(const QString &code) {
    if (!operation_) return;
    if (operation_->providerId == QStringLiteral("microsoft") && operation_->serviceKind == QStringLiteral("files")
        && (code == QStringLiteral("drive-unavailable") || code == QStringLiteral("drive-changed"))) {
        filesStatus_[operation_->accountId] = code;
        finish(code); return;
    }
    if (operation_->kind == QStringLiteral("check-service")) {
        auto &serviceStatus = operation_->serviceKind == QStringLiteral("calendar") ? calendarStatus_
            : operation_->serviceKind == QStringLiteral("email") ? emailStatus_ : filesStatus_;
        const auto *connection = operation_->serviceKind == QStringLiteral("calendar")
            ? findCalendarConnection(saved_, operation_->accountId)
            : operation_->serviceKind == QStringLiteral("email")
                ? findEmailConnection(saved_, operation_->accountId)
                : findFilesConnection(saved_, operation_->accountId);
        const auto *grant = connection && connection->grantIds.size() == 1
            ? findGrant(saved_, connection->grantIds.constFirst()) : nullptr;
        if (grant && grant->renewalPending) {
            serviceStatus[operation_->accountId] = QStringLiteral("reconnect-required");
            finish("fastmail-renewal-uncertain"); return;
        }
        serviceStatus[operation_->accountId] = reconnectFailure(code)
            || code == QStringLiteral("microsoft-interaction-required")
            || code == QStringLiteral("microsoft-policy-blocked")
            ? QStringLiteral("reconnect-required") : QStringLiteral("offline");
        finish(code); return;
    }
    if (operation_->kind == "check-calendars" || operation_->kind == "connect-calendars"
        || (operation_->kind == "reconnect" && operation_->calendarCredential.providerId == "caldav")) {
        const bool reconnect = code == "credentials-rejected" || code == "identity-mismatch" || code == "invalid-credentials";
        if (!operation_->accountId.isEmpty()) {
            calendarStatus_[operation_->accountId] = reconnect ? "reconnect-required" : "offline";
            const int index = indexOf(operation_->accountId);
            const auto account = index >= 0 ? resolveAccount(saved_, operation_->accountId) : std::optional<ResolvedAccount>{};
            if (account && calendarAccount(*account))
                status_[operation_->accountId] = reconnect ? "reconnect-required" : "offline";
        }
        finish(code);
        return;
    }
    const int index = indexOf(operation_->accountId);
    const auto account = index >= 0 ? resolveAccount(saved_, operation_->accountId) : std::optional<ResolvedAccount>{};
    if (operation_->kind == "check" && account && account->renewalPending) {
        status_[operation_->accountId] = "reconnect-required";
        finish("fastmail-renewal-uncertain");
        return;
    }
    if (!operation_->accountId.isEmpty() && operation_->kind == "check")
        status_[operation_->accountId] = code == "credentials-rejected" || code == "identity-mismatch"
            || code == "invalid-credentials"
            || code == "microsoft-interaction-required" || code == "microsoft-policy-blocked"
            ? "reconnect-required" : "offline";
    finish(code);
}

bool AccountsService::RemoveAccount(const QString &id, const QString &accountId) {
    if (!validAccountId(id) || !validAccountId(accountId) || indexOf(accountId) < 0)
        return reject("InvalidRequest", "Choose a saved account.");
    if (!storeReady_) return reject("Unavailable", "The local account records are unavailable.");
    if (contactsDependency_ && contactsDependency_(accountId))
        return reject("DependentService",
            "Disconnect Contacts before removing this Online Account.");
    if (findEmailConsumerBinding(saved_, accountId))
        return reject("DependentService",
            "Remove this account from Emaild before removing its Online Account.");
    if (queuedRemoval_ || (operation_ && (operation_->accountId != accountId || operation_->kind == "remove")))
        return reject("Busy", "An account operation is already running.");
    auto candidate = saved_;
    candidate.accounts[indexOf(accountId)].removalPending = true;
    if (auto *binding = findCalendarBinding(candidate, accountId)) binding->enabled = false;
    rebuildCalendarBindings(candidate, accountId);
    if (!save(candidate)) {
        publish();
        return reject("Unavailable", "The local removal request could not be saved.");
    }
    auto removal = std::make_unique<Operation>();
    removal->generation = ++generation_;
    removal->id = id; removal->owner = caller(); removal->kind = "remove";
    removal->accountId = accountId; removal->committed = true;
    if (operation_) {
        queuedRemoval_ = std::move(removal);
        operation_->cancelled = true;
        provider_->cancel();
        google_->cancel();
        microsoft_->cancel();
        fastmail_->cancel();
        caldav_->cancel();
        webdav_->cancel();
        dropbox_->cancel();
        protonBridge_->cancel();
        protonDrive_->cancel();
        icloudDrive_->cancel();
        publish();
        if (vaultBusy_) cancelVaultOperation(cancellation_);
        else finish("cancelled");
    } else {
        operation_ = std::move(removal);
        publish();
        startRemoval();
    }
    return true;
}

void AccountsService::startRemoval() {
    operation_->sharingWait = true;
    sharingDeadline_.start();
    finishCalendarSharing();
}

void AccountsService::removeCredentials() {
    const auto generation = operation_->generation;
    const auto accountId = operation_->accountId;
    publish();
    QTimer::singleShot(0, this, [this, generation, accountId] {
        if (!operation_ || operation_->generation != generation) return;
        const bool hasOwnedCredentials = std::any_of(saved_.grants.cbegin(), saved_.grants.cend(),
            [&accountId](const AuthorizationGrant &grant) {
                return grant.accountId == accountId;
            }) || std::any_of(saved_.cleanupRecords.cbegin(), saved_.cleanupRecords.cend(),
            [&accountId](const CleanupRecord &cleanup) {
                return cleanup.credential.accountId == accountId;
            });
        if (!hasOwnedCredentials) {
            auto candidate = saved_;
            detachAccountGraph(candidate, accountId);
            const bool removed = save(candidate);
            if (removed) {
                status_.remove(accountId);
                calendarStatus_.remove(accountId);
                emailStatus_.remove(accountId);
                filesStatus_.remove(accountId);
            }
            finish(removed ? QString() : QStringLiteral("storage-error"));
            return;
        }
        vaultWork([accountId](CredentialVault &vault, GCancellable *cancel) { return result(vault.removeAccount(accountId, true, cancel)); },
            [this, accountId](VaultResult value) {
                if (value.status != VaultStatus::Ready && value.status != VaultStatus::NotFound) { finish(vaultError(value.status)); return; }
                auto candidate = saved_;
                detachAccountGraph(candidate, accountId);
                const bool removed = save(candidate);
                if (removed) {
                    status_.remove(accountId);
                    calendarStatus_.remove(accountId);
                    emailStatus_.remove(accountId);
                    filesStatus_.remove(accountId);
                }
                finish(removed ? QString() : QString("storage-error"));
            });
    });
}

void AccountsService::cancelOperation() {
    if (!operation_ || operation_->committed) return;
    operation_->cancelled = true;
    provider_->cancel();
    google_->cancel();
    microsoft_->cancel();
    fastmail_->cancel();
    caldav_->cancel();
    webdav_->cancel();
    dropbox_->cancel();
    protonBridge_->cancel();
    protonDrive_->cancel();
    icloudDrive_->cancel();
    if (vaultBusy_) cancelVaultOperation(cancellation_);
    else finish("cancelled");
}
bool AccountsService::Cancel(const QString &id) {
    if (!operation_ || operation_->id != id || operation_->owner != caller() || operation_->committed) return false;
    cancelOperation();
    return true;
}
void AccountsService::ownerChanged(const QString &name, const QString &, const QString &newOwner) {
    if (operation_ && name == operation_->owner && newOwner.isEmpty()) cancelOperation();
}
} // namespace HyprShelld
