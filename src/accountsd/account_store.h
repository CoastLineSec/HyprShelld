#pragma once

#include "caldav_types.h"
#include "companion_service_types.h"
#include "experimental_service_types.h"
#include "registered_service_types.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace HyprShelld::Accounts {

struct CredentialReference {
    QString accountId;
    QString generation;
    bool operator==(const CredentialReference &) const = default;
};

// Persisted account identity. Authorization and service state deliberately
// live in separate records so adding a service cannot broaden another grant.
struct AccountRecord {
    QString id;
    QString providerId = QStringLiteral("nextcloud");
    QString server;
    QString identity;
    QString displayName;
    QString primaryGrantId;
    QDateTime lastCheckedUtc;
    bool removalPending = false;
    bool emailVerified = false;
    bool operator==(const AccountRecord &) const = default;
};

struct AuthorizationGrant {
    QString id;
    QString accountId;
    QString authType;
    CredentialReference credential;
    QString clientId;
    QStringList grantedScopes;
    // Fastmail refresh credentials are single-use. Persist before sending a
    // refresh so an interrupted operation cannot replay the old credential.
    bool renewalPending = false;
    // Password grants are bound to exact transport-qualified endpoint
    // authorities and closed service roles. Identity and CalDAV grants keep
    // both lists empty for version-six compatibility.
    QStringList audiences;
    QStringList roles;
    bool operator==(const AuthorizationGrant &) const = default;
};

struct CalendarServiceDetails {
    QString server;
    QString principalUrl;
    QString calendarHomeUrl;
    QList<CalDavCalendar> calendars;
    bool operator==(const CalendarServiceDetails &) const = default;
};

struct StoredMailEndpoint {
    QString protocol;
    QString host;
    quint16 port = 0;
    QString transport;
    QString authentication;
    QString loginName;
    // Lower-case SHA-256 fingerprint of the exact TLS certificate accepted
    // for a local companion endpoint. Empty for ordinary Internet mail.
    QString certificateSha256;
    bool operator==(const StoredMailEndpoint &) const = default;
};

struct EmailServiceDetails {
    StoredMailEndpoint incoming;
    StoredMailEndpoint outgoing;
    bool operator==(const EmailServiceDetails &) const = default;
};

struct StoredWebDavEndpoint {
    QString server;
    QString loginName;
    bool operator==(const StoredWebDavEndpoint &) const = default;
};

struct FilesServiceDetails {
    StoredWebDavEndpoint endpoint;
    QString displayName;
    QStringList davCompliance;
    QStringList methods;
    std::optional<quint64> quotaAvailable;
    std::optional<quint64> quotaUsed;
    bool operator==(const FilesServiceDetails &) const = default;
};

struct ServiceConnection {
    QString id;
    QString accountId;
    QString kind = QStringLiteral("calendar");
    QString adapter = QStringLiteral("caldav");
    QStringList grantIds;
    QDateTime lastCheckedUtc;
    std::optional<CalendarServiceDetails> calendar;
    std::optional<EmailServiceDetails> email;
    std::optional<FilesServiceDetails> files;
    std::optional<RegisteredServiceDetails> registered;
    std::optional<CompanionServiceDetails> companion;
    std::optional<ExperimentalServiceDetails> experimental;
    bool operator==(const ServiceConnection &) const = default;
};

// This remains the exact durable description of an EDS source. sourceUid is
// also the identity of EDS cache/offline state and must never be regenerated
// by registry migration.
struct CalendarSourceBinding {
    QString sourceUid;
    QString accountId;
    QString providerId;
    QString accountName;
    QString displayName;
    QString url;
    QString loginName;
    QString principalUrl;
    QString credentialGeneration;
    QString syncState;
    bool retained = false;
    bool published = false;
    bool operator==(const CalendarSourceBinding &) const = default;
};

struct ConsumerBinding {
    QString id;
    QString accountId;
    QString serviceConnectionId;
    QString consumer = QStringLiteral("eds-calendar");
    bool enabled = false;
    QList<CalendarSourceBinding> sources;
    bool operator==(const ConsumerBinding &) const = default;
};

// Versioned, first-party authorization for Emaild. This is deliberately
// separate from the EDS Calendar binding: enabling one consumer must never
// broaden the other. credentialGenerations are private registry linkage and
// are never projected on the public Accounts1 interface.
struct EmailConsumerBinding {
    int version = 1;
    QString profileId;
    QString accountId;
    QString serviceConnectionId;
    QString adapterKind;
    QStringList credentialGenerations;
    QString bindingReceipt;
    quint64 generation = 1;
    QString activationState = QStringLiteral("paused");
    bool backgroundEnabled = false;
    QStringList allowedResourceIds;
    QStringList sendingIdentityIds;
    bool operator==(const EmailConsumerBinding &) const = default;
};

struct CleanupRecord {
    QString kind = QStringLiteral("vault-credential");
    CredentialReference credential;
    bool operator==(const CleanupRecord &) const = default;
};

struct AccountSnapshot {
    QList<AccountRecord> accounts;
    QList<AuthorizationGrant> grants;
    QList<ServiceConnection> serviceConnections;
    QList<ConsumerBinding> consumerBindings;
    QList<EmailConsumerBinding> emailConsumerBindings;
    QList<CleanupRecord> cleanupRecords;
    bool operator==(const AccountSnapshot &) const = default;
};

// Compatibility projection for provider/service code while it moves from the
// v5 flattened record to the normalized graph. It is never persisted.
struct CalendarConnection {
    QString server;
    QString principalUrl;
    QString calendarHomeUrl;
    QList<CalDavCalendar> calendars;
    QString credentialGeneration;
    QDateTime lastCheckedUtc;
    bool operator==(const CalendarConnection &) const = default;
};

struct ResolvedMailEndpoint {
    StoredMailEndpoint endpoint;
    QString credentialGeneration;
    bool operator==(const ResolvedMailEndpoint &) const = default;
};

struct EmailConnection {
    ResolvedMailEndpoint incoming;
    ResolvedMailEndpoint outgoing;
    QDateTime lastCheckedUtc;
    bool operator==(const EmailConnection &) const = default;
};

struct FilesConnection {
    FilesServiceDetails details;
    QString credentialGeneration;
    QDateTime lastCheckedUtc;
    bool operator==(const FilesConnection &) const = default;
};

struct ExperimentalFilesConnection {
    ExperimentalServiceDetails details;
    QString credentialGeneration;
    QDateTime lastCheckedUtc;
    bool operator==(const ExperimentalFilesConnection &) const = default;
};

struct ResolvedAccount {
    QString id;
    QString providerId;
    QString server;
    QString identity;
    QString displayName;
    QString credentialGeneration;
    QDateTime lastCheckedUtc;
    bool removalPending = false;
    QString clientId;
    QStringList grantedScopes;
    bool emailVerified = false;
    bool renewalPending = false;
    std::optional<CalendarConnection> calendar;
    std::optional<EmailConnection> email;
    std::optional<FilesConnection> files;
    std::optional<RegisteredServiceDetails> registeredCalendar;
    std::optional<RegisteredServiceDetails> registeredEmail;
    std::optional<RegisteredServiceDetails> registeredFiles;
    std::optional<CompanionServiceDetails> companionEmail;
    std::optional<CompanionServiceDetails> companionFiles;
    std::optional<ExperimentalFilesConnection> experimentalFiles;
    std::optional<EmailConsumerBinding> emailConsumer;
    bool calendarSharing = false;
    QList<CalendarSourceBinding> calendarSources;
    bool operator==(const ResolvedAccount &) const = default;
};

enum class StoreStatus { Ready, Invalid, Unsupported, UnsafePath, IoError, DurabilityUnknown };
struct StoreResult {
    StoreStatus status = StoreStatus::IoError;
    AccountSnapshot snapshot;
};

bool validAccountId(const QString &value);
bool validCredentialReference(const CredentialReference &reference);
bool validAccountSnapshot(const AccountSnapshot &snapshot);
bool validCalendarSyncState(const QString &value);
QString canonicalMailAuthority(const StoredMailEndpoint &endpoint);
bool validStoredMailEndpoint(const StoredMailEndpoint &endpoint, const QString &role);
bool validStoredWebDavEndpoint(const StoredWebDavEndpoint &endpoint);
bool calendarBindingAuthorized(const AccountSnapshot &snapshot, const CalendarSourceBinding &source);
bool validGoogleClientId(const QString &value);
bool validGoogleScopes(const QStringList &scopes);
bool validMicrosoftClientId(const QString &value);
bool validMicrosoftIssuer(const QString &value);
bool validMicrosoftScopes(const QStringList &scopes);
bool validFastmailClientId(const QString &value);
bool validFastmailIdentity(const QString &value);
bool validFastmailScopes(const QStringList &scopes);
bool validGoogleServiceScopes(const QStringList &scopes, const QString &kind);
QStringList microsoftServiceScopes(const QString &kind);
bool validMicrosoftServiceScopes(const QStringList &scopes, const QString &kind);
bool validFastmailServiceScopes(const QStringList &scopes, const QString &kind);
bool validDropboxServiceScopes(const QStringList &scopes, const QString &kind);
bool validDropboxClientId(const QString &value);

AccountRecord *findAccount(AccountSnapshot &snapshot, const QString &id);
const AccountRecord *findAccount(const AccountSnapshot &snapshot, const QString &id);
AuthorizationGrant *findGrant(AccountSnapshot &snapshot, const QString &id);
const AuthorizationGrant *findGrant(const AccountSnapshot &snapshot, const QString &id);
ServiceConnection *findServiceConnection(AccountSnapshot &snapshot, const QString &id);
const ServiceConnection *findServiceConnection(const AccountSnapshot &snapshot, const QString &id);
ServiceConnection *findCalendarConnection(AccountSnapshot &snapshot, const QString &accountId);
const ServiceConnection *findCalendarConnection(const AccountSnapshot &snapshot, const QString &accountId);
ServiceConnection *findEmailConnection(AccountSnapshot &snapshot, const QString &accountId);
const ServiceConnection *findEmailConnection(const AccountSnapshot &snapshot, const QString &accountId);
ServiceConnection *findFilesConnection(AccountSnapshot &snapshot, const QString &accountId);
const ServiceConnection *findFilesConnection(const AccountSnapshot &snapshot, const QString &accountId);
ConsumerBinding *findConsumerBinding(AccountSnapshot &snapshot, const QString &id);
const ConsumerBinding *findConsumerBinding(const AccountSnapshot &snapshot, const QString &id);
ConsumerBinding *findCalendarBinding(AccountSnapshot &snapshot, const QString &accountId);
const ConsumerBinding *findCalendarBinding(const AccountSnapshot &snapshot, const QString &accountId);
EmailConsumerBinding *findEmailConsumerBinding(AccountSnapshot &snapshot, const QString &accountId);
const EmailConsumerBinding *findEmailConsumerBinding(const AccountSnapshot &snapshot, const QString &accountId);
std::optional<ResolvedAccount> resolveAccount(const AccountSnapshot &snapshot, const QString &accountId);

class AccountStore final {
public:
    explicit AccountStore(QString path = defaultPath());
    static QString defaultPath();
    StoreResult load() const;
    StoreStatus save(const AccountSnapshot &snapshot) const;
    // Contacts has an independent schema and must not consume slots in the
    // existing account graph. Both files use the same private directory.
    std::pair<StoreStatus, QByteArray> loadContacts() const;
    StoreStatus saveContacts(const QByteArray &bytes) const;
    std::pair<StoreStatus, QByteArray> loadDriveGrants() const;
    StoreStatus saveDriveGrants(const QByteArray &bytes) const;
    std::pair<StoreStatus, QByteArray> loadNoteGrants() const;
    StoreStatus saveNoteGrants(const QByteArray &bytes) const;
    QString path() const { return path_; }

private:
    QString path_;
};

} // namespace HyprShelld::Accounts
