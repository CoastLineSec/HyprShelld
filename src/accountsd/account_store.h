#pragma once

#include "caldav_types.h"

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
    bool operator==(const AuthorizationGrant &) const = default;
};

struct ServiceConnection {
    QString id;
    QString accountId;
    QString kind = QStringLiteral("calendar");
    QString adapter = QStringLiteral("caldav");
    QStringList grantIds;
    QString server;
    QString principalUrl;
    QString calendarHomeUrl;
    QList<CalDavCalendar> calendars;
    QDateTime lastCheckedUtc;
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
bool calendarBindingAuthorized(const AccountSnapshot &snapshot, const CalendarSourceBinding &source);
bool validGoogleClientId(const QString &value);
bool validGoogleScopes(const QStringList &scopes);
bool validMicrosoftClientId(const QString &value);
bool validMicrosoftIssuer(const QString &value);
bool validMicrosoftScopes(const QStringList &scopes);
bool validFastmailClientId(const QString &value);
bool validFastmailIdentity(const QString &value);
bool validFastmailScopes(const QStringList &scopes);

AccountRecord *findAccount(AccountSnapshot &snapshot, const QString &id);
const AccountRecord *findAccount(const AccountSnapshot &snapshot, const QString &id);
AuthorizationGrant *findGrant(AccountSnapshot &snapshot, const QString &id);
const AuthorizationGrant *findGrant(const AccountSnapshot &snapshot, const QString &id);
ServiceConnection *findServiceConnection(AccountSnapshot &snapshot, const QString &id);
const ServiceConnection *findServiceConnection(const AccountSnapshot &snapshot, const QString &id);
ServiceConnection *findCalendarConnection(AccountSnapshot &snapshot, const QString &accountId);
const ServiceConnection *findCalendarConnection(const AccountSnapshot &snapshot, const QString &accountId);
ConsumerBinding *findConsumerBinding(AccountSnapshot &snapshot, const QString &id);
const ConsumerBinding *findConsumerBinding(const AccountSnapshot &snapshot, const QString &id);
ConsumerBinding *findCalendarBinding(AccountSnapshot &snapshot, const QString &accountId);
const ConsumerBinding *findCalendarBinding(const AccountSnapshot &snapshot, const QString &accountId);
std::optional<ResolvedAccount> resolveAccount(const AccountSnapshot &snapshot, const QString &accountId);

class AccountStore final {
public:
    explicit AccountStore(QString path = defaultPath());
    static QString defaultPath();
    StoreResult load() const;
    StoreStatus save(const AccountSnapshot &snapshot) const;
    QString path() const { return path_; }

private:
    QString path_;
};

} // namespace HyprShelld::Accounts
