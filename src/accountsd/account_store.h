#pragma once

#include "caldav_types.h"
#include <QString>
#include <QDateTime>
#include <QList>
#include <QStringList>
#include <optional>

namespace HyprShelld::Accounts {

struct CredentialReference {
    QString accountId;
    QString generation;
    bool operator==(const CredentialReference &) const = default;
};

struct CalendarConnection {
    QString server;
    QString principalUrl;
    QString calendarHomeUrl;
    QList<CalDavCalendar> calendars;
    QString credentialGeneration;
    QDateTime lastCheckedUtc;
    bool operator==(const CalendarConnection &) const = default;
};

struct AccountRecord {
    QString id;
    QString providerId = QStringLiteral("nextcloud");
    QString server;
    QString identity;
    QString displayName;
    QString credentialGeneration;
    QDateTime lastCheckedUtc;
    bool removalPending = false;
    QString clientId;
    QStringList grantedScopes;
    bool emailVerified = false;
    // Fastmail refresh credentials are single-use. Persist before sending a
    // refresh so an interrupted operation cannot replay the old credential.
    bool renewalPending = false;
    std::optional<CalendarConnection> calendar;
    bool calendarSharing = false;
    bool operator==(const AccountRecord &) const = default;
};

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

struct AccountSnapshot {
    QList<AccountRecord> accounts;
    QList<CredentialReference> pendingCleanup;
    QList<CalendarSourceBinding> calendarSources;
    bool operator==(const AccountSnapshot &) const = default;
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
bool calendarBindingAuthorized(const AccountSnapshot &snapshot, const CalendarSourceBinding &binding);
bool validGoogleClientId(const QString &value);
bool validGoogleScopes(const QStringList &scopes);
bool validMicrosoftClientId(const QString &value);
bool validMicrosoftIssuer(const QString &value);
bool validMicrosoftScopes(const QStringList &scopes);
bool validFastmailClientId(const QString &value);
bool validFastmailIdentity(const QString &value);
bool validFastmailScopes(const QStringList &scopes);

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
