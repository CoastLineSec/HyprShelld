#include "account_store.h"
#include "component/strict_json.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <QUrl>
#include <cerrno>
#include <cmath>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Accounts {
namespace {
// Versions 1-5 accepted at most 256 KiB. Version 6 preserves that complete
// input domain but normalizes it into bounded account, grant, connection,
// consumer and cleanup records. No variable-sized legacy value is duplicated.
// The added compact-JSON metadata is bounded conservatively by 512 bytes for
// each account/grant/connection/binding, 256 bytes per cleanup record, and a
// 1-KiB root allowance: 32*512 + 64*512 + 32*512 + 288*512 + 128*256 + 1024
// = 246,784 bytes. One further 256-KiB budget therefore covers every graph
// admitted by the legacy validator, not only typical migrations.
constexpr qsizetype maximumLegacyBytes = 256 * 1024;
constexpr qsizetype maximumMigrationMetadataBytes = 32 * 512 + 64 * 512 + 32 * 512
    + 288 * 512 + 128 * 256 + 1024;
static_assert(maximumMigrationMetadataBytes < 256 * 1024);
constexpr qsizetype maximumNormalizedBytes = maximumLegacyBytes + 256 * 1024;
const QUuid migrationNamespace(QStringLiteral("7acb5b94-49d6-5a4d-9bc4-386bf29f616d"));

struct Directory {
    int fd = -1;
    StoreStatus status = StoreStatus::UnsafePath;
    bool absent = false;
    ~Directory() { if (fd >= 0) ::close(fd); }
};

struct LegacyAccountRecord {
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
};

struct LegacySnapshot {
    QList<LegacyAccountRecord> accounts;
    QList<CredentialReference> pendingCleanup;
    QList<CalendarSourceBinding> calendarSources;
};

bool safeText(const QString &text, qsizetype maximum, bool empty = false)
{
    if ((!empty && text.isEmpty()) || text.size() > maximum || text.toUtf8().size() > maximum * 4)
        return false;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (c.isHighSurrogate()) {
            if (++i >= text.size() || !text[i].isLowSurrogate()) return false;
        } else if (c.isLowSurrogate() || c.category() == QChar::Other_Control
                   || c.category() == QChar::Other_Format || c.category() == QChar::Separator_Line
                   || c.category() == QChar::Separator_Paragraph) return false;
    }
    return true;
}

bool canonicalServer(const QString &server)
{
    if (!safeText(server, 2048)) return false;
    const QUrl url(server, QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != QStringLiteral("https") || url.host().isEmpty()
        || !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment()
        || server.endsWith(u'/') || url.port() == 0 || url.port() == 443) return false;
    const auto normalized = url.adjusted(QUrl::NormalizePathSegments | QUrl::StripTrailingSlash);
    return normalized.toString(QUrl::FullyEncoded) == server;
}

bool keys(const QJsonObject &object, std::initializer_list<QString> expected)
{
    if (object.size() != static_cast<qsizetype>(expected.size())) return false;
    for (const auto &key : expected) if (!object.contains(key)) return false;
    return true;
}

bool utcTimestamp(const QJsonValue &value, QDateTime &result)
{
    if (!value.isString()) return false;
    const QString text = value.toString();
    result = QDateTime::fromString(text, Qt::ISODateWithMs);
    return text.endsWith(u'Z') && result.isValid()
        && result.toUTC().toString(Qt::ISODateWithMs) == text;
}

QString migratedId(const QString &accountId, const QString &role)
{
    return QUuid::createUuidV5(migrationNamespace, (accountId + u'\n' + role).toUtf8())
        .toString(QUuid::WithoutBraces);
}

QString legacyAuthType(const LegacyAccountRecord &account)
{
    if (account.providerId == QStringLiteral("nextcloud")) return QStringLiteral("nextcloud-login");
    if (account.providerId == QStringLiteral("google")) return QStringLiteral("google-oauth");
    if (account.providerId == QStringLiteral("microsoft")) return QStringLiteral("microsoft-oauth");
    if (account.providerId == QStringLiteral("fastmail") && !account.clientId.isEmpty())
        return QStringLiteral("fastmail-oauth");
    return QStringLiteral("caldav-password");
}

bool legacyCalendarAuthorized(const LegacySnapshot &snapshot, const CalendarSourceBinding &source)
{
    if (source.retained || !source.syncState.startsWith(QStringLiteral("active:"))) return false;
    for (const auto &account : snapshot.accounts) {
        if (account.id != source.accountId) continue;
        if (!account.calendarSharing || account.removalPending || !account.calendar
            || account.providerId != source.providerId || account.calendar->principalUrl != source.principalUrl
            || account.calendar->credentialGeneration != source.credentialGeneration) return false;
        for (const auto &calendar : account.calendar->calendars)
            if (calendar.url == source.url) return true;
    }
    return false;
}

bool validSourceShape(const CalendarSourceBinding &source)
{
    const QUrl url(source.url, QUrl::StrictMode);
    const QUrl principal(source.principalUrl, QUrl::StrictMode);
    return validAccountId(source.sourceUid) && validAccountId(source.accountId)
        && validAccountId(source.credentialGeneration) && validCalendarSyncState(source.syncState)
        && QStringList{QStringLiteral("nextcloud"), QStringLiteral("icloud"), QStringLiteral("yahoo"),
                       QStringLiteral("fastmail"), QStringLiteral("caldav")}.contains(source.providerId)
        && safeText(source.accountName, 256, true) && safeText(source.displayName, 256, true)
        && safeText(source.loginName, 1024) && !source.loginName.contains(u':')
        && safeText(source.url, 4096) && safeText(source.principalUrl, 4096)
        && url.isValid() && url.scheme() == QStringLiteral("https") && !url.host().isEmpty()
        && url.userInfo().isEmpty() && !url.hasQuery() && !url.hasFragment() && url.port() != 0
        && url.adjusted(QUrl::NormalizePathSegments).toString(QUrl::FullyEncoded) == source.url
        && principal.isValid() && principal.scheme() == QStringLiteral("https") && !principal.host().isEmpty()
        && principal.userInfo().isEmpty() && !principal.hasQuery() && !principal.hasFragment()
        && (!source.retained || source.syncState.startsWith(QStringLiteral("paused:")));
}

bool validLegacySnapshot(const LegacySnapshot &snapshot)
{
    if (snapshot.accounts.size() > 32 || snapshot.pendingCleanup.size() > 128
        || snapshot.calendarSources.size() > 256) return false;
    QSet<QString> ids;
    QSet<QString> identities;
    QSet<QString> calendarIdentities;
    for (const auto &account : snapshot.accounts) {
        const QString identityKey = account.providerId + u'\n' + account.server + u'\n'
            + account.clientId + u'\n' + account.identity;
        const bool nextcloud = account.providerId == QStringLiteral("nextcloud") && canonicalServer(account.server)
            && account.clientId.isEmpty() && account.grantedScopes.isEmpty() && !account.emailVerified;
        const bool google = account.providerId == QStringLiteral("google")
            && account.server == QStringLiteral("https://accounts.google.com")
            && validGoogleClientId(account.clientId) && validGoogleScopes(account.grantedScopes)
            && safeText(account.identity, 255);
        const bool microsoft = account.providerId == QStringLiteral("microsoft")
            && validMicrosoftIssuer(account.server) && validMicrosoftClientId(account.clientId)
            && validMicrosoftScopes(account.grantedScopes) && safeText(account.identity, 255)
            && !account.emailVerified;
        const bool fastmail = account.providerId == QStringLiteral("fastmail")
            && account.server == QStringLiteral("https://api.fastmail.com")
            && validFastmailClientId(account.clientId) && validFastmailScopes(account.grantedScopes)
            && validFastmailIdentity(account.identity) && !account.emailVerified;
        const bool calendarOnly = (account.providerId == QStringLiteral("icloud")
                || account.providerId == QStringLiteral("yahoo") || account.providerId == QStringLiteral("caldav")
                || account.providerId == QStringLiteral("fastmail"))
            && account.calendar && account.clientId.isEmpty() && account.grantedScopes.isEmpty()
            && !account.emailVerified && !account.renewalPending
            && account.server == account.calendar->server && account.identity == account.calendar->principalUrl
            && account.credentialGeneration == account.calendar->credentialGeneration;
        if (!validAccountId(account.id) || !validAccountId(account.credentialGeneration)
            || (!nextcloud && !google && !microsoft && !fastmail && !calendarOnly)
            || (account.renewalPending && !fastmail)
            || !safeText(account.identity, calendarOnly ? 4096 : 1024)
            || !safeText(account.displayName, 256, true) || !account.lastCheckedUtc.isValid()
            || ids.contains(account.id) || identities.contains(identityKey)) return false;
        if (account.calendar) {
            const auto &calendar = *account.calendar;
            const QString calendarKey = calendar.server + u'\n' + calendar.principalUrl;
            if ((!calendarOnly && !nextcloud && !fastmail)
                || !validCalDavDiscovery(account.providerId,
                    {calendar.server, calendar.principalUrl, calendar.calendarHomeUrl, calendar.calendars})
                || !validAccountId(calendar.credentialGeneration) || !calendar.lastCheckedUtc.isValid()
                || (nextcloud && calendar.server != account.server)
                || (!calendarOnly && calendar.credentialGeneration == account.credentialGeneration)
                || calendarIdentities.contains(calendarKey)) return false;
            calendarIdentities.insert(calendarKey);
        }
        if (account.calendarSharing && (!account.calendar || account.removalPending)) return false;
        ids.insert(account.id);
        identities.insert(identityKey);
    }
    QSet<QString> sourceUids;
    QSet<QString> sourceResources;
    for (const auto &source : snapshot.calendarSources) {
        const QString resource = source.accountId + u'\n' + source.url;
        if (!validSourceShape(source) || sourceUids.contains(source.sourceUid)
            || (!source.retained && !ids.contains(source.accountId)) || sourceResources.contains(resource)) return false;
        if (source.syncState.startsWith(QStringLiteral("active:"))
            && !legacyCalendarAuthorized(snapshot, source)) return false;
        if (!source.retained) {
            bool linked = false;
            for (const auto &account : snapshot.accounts) {
                if (account.id != source.accountId || account.providerId != source.providerId || !account.calendar
                    || account.calendar->principalUrl != source.principalUrl
                    || account.calendar->credentialGeneration != source.credentialGeneration) continue;
                for (const auto &calendar : account.calendar->calendars)
                    if (calendar.url == source.url) linked = true;
            }
            if (!linked) return false;
        }
        sourceUids.insert(source.sourceUid);
        sourceResources.insert(resource);
    }
    QSet<QString> refs;
    for (const auto &reference : snapshot.pendingCleanup) {
        const QString key = reference.accountId + u'/' + reference.generation;
        if (!validCredentialReference(reference) || refs.contains(key) || !ids.contains(reference.accountId))
            return false;
        for (const auto &account : snapshot.accounts) {
            if (account.id == reference.accountId && (account.credentialGeneration == reference.generation
                || (account.calendar && account.calendar->credentialGeneration == reference.generation))) return false;
        }
        refs.insert(key);
    }
    return true;
}

bool parseCalendar(const QJsonValue &value, CalendarConnection &result)
{
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    if (!keys(object, {QStringLiteral("server"), QStringLiteral("principalUrl"),
                       QStringLiteral("calendarHomeUrl"), QStringLiteral("calendars"),
                       QStringLiteral("credentialGeneration"), QStringLiteral("lastCheckedUtc")})
        || !object.value(QStringLiteral("server")).isString()
        || !object.value(QStringLiteral("principalUrl")).isString()
        || !object.value(QStringLiteral("calendarHomeUrl")).isString()
        || !object.value(QStringLiteral("credentialGeneration")).isString()
        || !object.value(QStringLiteral("calendars")).isArray()
        || !utcTimestamp(object.value(QStringLiteral("lastCheckedUtc")), result.lastCheckedUtc)) return false;
    result.server = object.value(QStringLiteral("server")).toString();
    result.principalUrl = object.value(QStringLiteral("principalUrl")).toString();
    result.calendarHomeUrl = object.value(QStringLiteral("calendarHomeUrl")).toString();
    result.credentialGeneration = object.value(QStringLiteral("credentialGeneration")).toString();
    for (const auto &entry : object.value(QStringLiteral("calendars")).toArray()) {
        if (!entry.isObject()) return false;
        const auto item = entry.toObject();
        if (!keys(item, {QStringLiteral("url"), QStringLiteral("displayName")})
            || !item.value(QStringLiteral("url")).isString()
            || !item.value(QStringLiteral("displayName")).isString()) return false;
        result.calendars.append({item.value(QStringLiteral("url")).toString(),
                                 item.value(QStringLiteral("displayName")).toString()});
    }
    return true;
}

bool parseSource(const QJsonValue &value, CalendarSourceBinding &result)
{
    if (!value.isObject()) return false;
    const auto source = value.toObject();
    if (!keys(source, {QStringLiteral("sourceUid"), QStringLiteral("accountId"),
                       QStringLiteral("providerId"), QStringLiteral("accountName"),
                       QStringLiteral("displayName"), QStringLiteral("url"), QStringLiteral("loginName"),
                       QStringLiteral("principalUrl"), QStringLiteral("credentialGeneration"),
                       QStringLiteral("syncState"), QStringLiteral("retained"), QStringLiteral("published")}))
        return false;
    for (auto it = source.begin(); it != source.end(); ++it) {
        if ((it.key() == QStringLiteral("retained") || it.key() == QStringLiteral("published"))
                ? !it->isBool() : !it->isString()) return false;
    }
    result = {source.value(QStringLiteral("sourceUid")).toString(),
        source.value(QStringLiteral("accountId")).toString(),
        source.value(QStringLiteral("providerId")).toString(),
        source.value(QStringLiteral("accountName")).toString(),
        source.value(QStringLiteral("displayName")).toString(),
        source.value(QStringLiteral("url")).toString(),
        source.value(QStringLiteral("loginName")).toString(),
        source.value(QStringLiteral("principalUrl")).toString(),
        source.value(QStringLiteral("credentialGeneration")).toString(),
        source.value(QStringLiteral("syncState")).toString(),
        source.value(QStringLiteral("retained")).toBool(),
        source.value(QStringLiteral("published")).toBool()};
    return true;
}

bool parseCredential(const QJsonValue &value, CredentialReference &result)
{
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    if (!keys(object, {QStringLiteral("accountId"), QStringLiteral("generation")})
        || !object.value(QStringLiteral("accountId")).isString()
        || !object.value(QStringLiteral("generation")).isString()) return false;
    result = {object.value(QStringLiteral("accountId")).toString(),
              object.value(QStringLiteral("generation")).toString()};
    return true;
}

std::optional<LegacySnapshot> parseLegacy(const QJsonObject &root, int version)
{
    LegacySnapshot snapshot;
    for (const auto &value : root.value(QStringLiteral("accounts")).toArray()) {
        if (!value.isObject()) return std::nullopt;
        auto object = value.toObject();
        LegacyAccountRecord account;
        if (version >= 5) {
            if (!object.value(QStringLiteral("calendarSharing")).isBool()) return std::nullopt;
            account.calendarSharing = object.take(QStringLiteral("calendarSharing")).toBool();
        }
        if (version >= 4) {
            const auto calendar = object.take(QStringLiteral("calendar"));
            if (!calendar.isNull()) {
                CalendarConnection parsed;
                if (!parseCalendar(calendar, parsed)) return std::nullopt;
                account.calendar = parsed;
            }
        }
        if (version >= 3) {
            if (!object.value(QStringLiteral("renewalPending")).isBool()) return std::nullopt;
            account.renewalPending = object.take(QStringLiteral("renewalPending")).toBool();
        }
        if (version >= 2) {
            if (!object.value(QStringLiteral("clientId")).isString()
                || !object.value(QStringLiteral("grantedScopes")).isArray()
                || !object.value(QStringLiteral("emailVerified")).isBool()) return std::nullopt;
            account.clientId = object.take(QStringLiteral("clientId")).toString();
            for (const auto &scope : object.take(QStringLiteral("grantedScopes")).toArray()) {
                if (!scope.isString()) return std::nullopt;
                account.grantedScopes.append(scope.toString());
            }
            account.emailVerified = object.take(QStringLiteral("emailVerified")).toBool();
        } else if (object.value(QStringLiteral("providerId")) != QStringLiteral("nextcloud")) {
            return std::nullopt;
        }
        if (!keys(object, {QStringLiteral("id"), QStringLiteral("providerId"), QStringLiteral("server"),
                           QStringLiteral("identity"), QStringLiteral("displayName"),
                           QStringLiteral("credentialGeneration"), QStringLiteral("lastCheckedUtc"),
                           QStringLiteral("removalPending")})) return std::nullopt;
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (it.key() == QStringLiteral("removalPending") ? !it->isBool() : !it->isString())
                return std::nullopt;
        }
        account.id = object.value(QStringLiteral("id")).toString();
        account.providerId = object.value(QStringLiteral("providerId")).toString();
        account.server = object.value(QStringLiteral("server")).toString();
        account.identity = object.value(QStringLiteral("identity")).toString();
        account.displayName = object.value(QStringLiteral("displayName")).toString();
        account.credentialGeneration = object.value(QStringLiteral("credentialGeneration")).toString();
        account.removalPending = object.value(QStringLiteral("removalPending")).toBool();
        if (!utcTimestamp(object.value(QStringLiteral("lastCheckedUtc")), account.lastCheckedUtc))
            return std::nullopt;
        snapshot.accounts.append(account);
    }
    for (const auto &value : root.value(QStringLiteral("pendingCleanup")).toArray()) {
        CredentialReference reference;
        if (!parseCredential(value, reference)) return std::nullopt;
        snapshot.pendingCleanup.append(reference);
    }
    if (version >= 5) {
        for (const auto &value : root.value(QStringLiteral("calendarSources")).toArray()) {
            CalendarSourceBinding source;
            if (!parseSource(value, source)) return std::nullopt;
            snapshot.calendarSources.append(source);
        }
    }
    if (!validLegacySnapshot(snapshot)) return std::nullopt;
    return snapshot;
}

AccountSnapshot migrateLegacy(const LegacySnapshot &legacy)
{
    AccountSnapshot result;
    for (const auto &old : legacy.accounts) {
        const QString primaryId = migratedId(old.id, QStringLiteral("primary-grant"));
        result.accounts.append({old.id, old.providerId, old.server, old.identity, old.displayName,
                                primaryId, old.lastCheckedUtc, old.removalPending, old.emailVerified});
        result.grants.append({primaryId, old.id, legacyAuthType(old),
            {old.id, old.credentialGeneration}, old.clientId, old.grantedScopes, old.renewalPending});

        QString connectionId;
        if (old.calendar) {
            QString calendarGrantId = primaryId;
            if (old.calendar->credentialGeneration != old.credentialGeneration) {
                calendarGrantId = migratedId(old.id, QStringLiteral("calendar-grant"));
                result.grants.append({calendarGrantId, old.id, QStringLiteral("caldav-password"),
                    {old.id, old.calendar->credentialGeneration}, {}, {}, false});
            }
            connectionId = migratedId(old.id, QStringLiteral("calendar-connection"));
            result.serviceConnections.append({connectionId, old.id, QStringLiteral("calendar"),
                QStringLiteral("caldav"), {calendarGrantId}, old.calendar->server,
                old.calendar->principalUrl, old.calendar->calendarHomeUrl, old.calendar->calendars,
                old.calendar->lastCheckedUtc});
        }

        QList<CalendarSourceBinding> sources;
        for (const auto &source : legacy.calendarSources)
            if (source.accountId == old.id) sources.append(source);
        if (old.calendar || !sources.isEmpty()) {
            result.consumerBindings.append({migratedId(old.id, QStringLiteral("eds-calendar")), old.id,
                connectionId, QStringLiteral("eds-calendar"), old.calendarSharing, sources});
        }
    }

    QSet<QString> knownAccounts;
    for (const auto &account : legacy.accounts) knownAccounts.insert(account.id);
    QSet<QString> detachedAccounts;
    for (const auto &source : legacy.calendarSources) {
        if (knownAccounts.contains(source.accountId) || detachedAccounts.contains(source.accountId)) continue;
        QList<CalendarSourceBinding> sources;
        for (const auto &candidate : legacy.calendarSources)
            if (candidate.accountId == source.accountId) sources.append(candidate);
        result.consumerBindings.append({migratedId(source.accountId, QStringLiteral("eds-calendar")),
            source.accountId, {}, QStringLiteral("eds-calendar"), false, sources});
        detachedAccounts.insert(source.accountId);
    }
    for (const auto &reference : legacy.pendingCleanup)
        result.cleanupRecords.append({QStringLiteral("vault-credential"), reference});
    return result;
}

std::optional<AccountSnapshot> parseVersionSix(const QJsonObject &root)
{
    AccountSnapshot snapshot;
    for (const auto &value : root.value(QStringLiteral("accounts")).toArray()) {
        if (!value.isObject()) return std::nullopt;
        const auto object = value.toObject();
        if (!keys(object, {QStringLiteral("id"), QStringLiteral("providerId"), QStringLiteral("server"),
                           QStringLiteral("identity"), QStringLiteral("displayName"),
                           QStringLiteral("primaryGrantId"), QStringLiteral("lastCheckedUtc"),
                           QStringLiteral("removalPending"), QStringLiteral("emailVerified")})) return std::nullopt;
        for (auto it = object.begin(); it != object.end(); ++it) {
            const bool boolean = it.key() == QStringLiteral("removalPending")
                || it.key() == QStringLiteral("emailVerified");
            if (boolean ? !it->isBool() : (it.key() == QStringLiteral("lastCheckedUtc") ? !it->isString() : !it->isString()))
                return std::nullopt;
        }
        AccountRecord account;
        account.id = object.value(QStringLiteral("id")).toString();
        account.providerId = object.value(QStringLiteral("providerId")).toString();
        account.server = object.value(QStringLiteral("server")).toString();
        account.identity = object.value(QStringLiteral("identity")).toString();
        account.displayName = object.value(QStringLiteral("displayName")).toString();
        account.primaryGrantId = object.value(QStringLiteral("primaryGrantId")).toString();
        account.removalPending = object.value(QStringLiteral("removalPending")).toBool();
        account.emailVerified = object.value(QStringLiteral("emailVerified")).toBool();
        if (!utcTimestamp(object.value(QStringLiteral("lastCheckedUtc")), account.lastCheckedUtc))
            return std::nullopt;
        snapshot.accounts.append(account);
    }
    for (const auto &value : root.value(QStringLiteral("grants")).toArray()) {
        if (!value.isObject()) return std::nullopt;
        const auto object = value.toObject();
        if (!keys(object, {QStringLiteral("id"), QStringLiteral("accountId"), QStringLiteral("authType"),
                           QStringLiteral("credential"), QStringLiteral("clientId"),
                           QStringLiteral("grantedScopes"), QStringLiteral("renewalPending")})
            || !object.value(QStringLiteral("id")).isString()
            || !object.value(QStringLiteral("accountId")).isString()
            || !object.value(QStringLiteral("authType")).isString()
            || !object.value(QStringLiteral("clientId")).isString()
            || !object.value(QStringLiteral("grantedScopes")).isArray()
            || !object.value(QStringLiteral("renewalPending")).isBool()) return std::nullopt;
        AuthorizationGrant grant;
        grant.id = object.value(QStringLiteral("id")).toString();
        grant.accountId = object.value(QStringLiteral("accountId")).toString();
        grant.authType = object.value(QStringLiteral("authType")).toString();
        grant.clientId = object.value(QStringLiteral("clientId")).toString();
        grant.renewalPending = object.value(QStringLiteral("renewalPending")).toBool();
        if (!parseCredential(object.value(QStringLiteral("credential")), grant.credential)) return std::nullopt;
        for (const auto &scope : object.value(QStringLiteral("grantedScopes")).toArray()) {
            if (!scope.isString()) return std::nullopt;
            grant.grantedScopes.append(scope.toString());
        }
        snapshot.grants.append(grant);
    }
    for (const auto &value : root.value(QStringLiteral("serviceConnections")).toArray()) {
        if (!value.isObject()) return std::nullopt;
        const auto object = value.toObject();
        if (!keys(object, {QStringLiteral("id"), QStringLiteral("accountId"), QStringLiteral("kind"),
                           QStringLiteral("adapter"), QStringLiteral("grantIds"), QStringLiteral("server"),
                           QStringLiteral("principalUrl"), QStringLiteral("calendarHomeUrl"),
                           QStringLiteral("calendars"), QStringLiteral("lastCheckedUtc")})
            || !object.value(QStringLiteral("id")).isString()
            || !object.value(QStringLiteral("accountId")).isString()
            || !object.value(QStringLiteral("kind")).isString()
            || !object.value(QStringLiteral("adapter")).isString()
            || !object.value(QStringLiteral("grantIds")).isArray()
            || !object.value(QStringLiteral("server")).isString()
            || !object.value(QStringLiteral("principalUrl")).isString()
            || !object.value(QStringLiteral("calendarHomeUrl")).isString()
            || !object.value(QStringLiteral("calendars")).isArray()) return std::nullopt;
        ServiceConnection connection;
        connection.id = object.value(QStringLiteral("id")).toString();
        connection.accountId = object.value(QStringLiteral("accountId")).toString();
        connection.kind = object.value(QStringLiteral("kind")).toString();
        connection.adapter = object.value(QStringLiteral("adapter")).toString();
        connection.server = object.value(QStringLiteral("server")).toString();
        connection.principalUrl = object.value(QStringLiteral("principalUrl")).toString();
        connection.calendarHomeUrl = object.value(QStringLiteral("calendarHomeUrl")).toString();
        if (!utcTimestamp(object.value(QStringLiteral("lastCheckedUtc")), connection.lastCheckedUtc))
            return std::nullopt;
        for (const auto &grantId : object.value(QStringLiteral("grantIds")).toArray()) {
            if (!grantId.isString()) return std::nullopt;
            connection.grantIds.append(grantId.toString());
        }
        for (const auto &entry : object.value(QStringLiteral("calendars")).toArray()) {
            if (!entry.isObject()) return std::nullopt;
            const auto calendar = entry.toObject();
            if (!keys(calendar, {QStringLiteral("url"), QStringLiteral("displayName")})
                || !calendar.value(QStringLiteral("url")).isString()
                || !calendar.value(QStringLiteral("displayName")).isString()) return std::nullopt;
            connection.calendars.append({calendar.value(QStringLiteral("url")).toString(),
                                         calendar.value(QStringLiteral("displayName")).toString()});
        }
        snapshot.serviceConnections.append(connection);
    }
    for (const auto &value : root.value(QStringLiteral("consumerBindings")).toArray()) {
        if (!value.isObject()) return std::nullopt;
        const auto object = value.toObject();
        if (!keys(object, {QStringLiteral("id"), QStringLiteral("accountId"),
                           QStringLiteral("serviceConnectionId"), QStringLiteral("consumer"),
                           QStringLiteral("enabled"), QStringLiteral("sources")})
            || !object.value(QStringLiteral("id")).isString()
            || !object.value(QStringLiteral("accountId")).isString()
            || !object.value(QStringLiteral("serviceConnectionId")).isString()
            || !object.value(QStringLiteral("consumer")).isString()
            || !object.value(QStringLiteral("enabled")).isBool()
            || !object.value(QStringLiteral("sources")).isArray()) return std::nullopt;
        ConsumerBinding binding;
        binding.id = object.value(QStringLiteral("id")).toString();
        binding.accountId = object.value(QStringLiteral("accountId")).toString();
        binding.serviceConnectionId = object.value(QStringLiteral("serviceConnectionId")).toString();
        binding.consumer = object.value(QStringLiteral("consumer")).toString();
        binding.enabled = object.value(QStringLiteral("enabled")).toBool();
        for (const auto &sourceValue : object.value(QStringLiteral("sources")).toArray()) {
            CalendarSourceBinding source;
            if (!parseSource(sourceValue, source)) return std::nullopt;
            binding.sources.append(source);
        }
        snapshot.consumerBindings.append(binding);
    }
    for (const auto &value : root.value(QStringLiteral("cleanupRecords")).toArray()) {
        if (!value.isObject()) return std::nullopt;
        const auto object = value.toObject();
        if (!keys(object, {QStringLiteral("kind"), QStringLiteral("credential")})
            || !object.value(QStringLiteral("kind")).isString()) return std::nullopt;
        CleanupRecord record;
        record.kind = object.value(QStringLiteral("kind")).toString();
        if (!parseCredential(object.value(QStringLiteral("credential")), record.credential)) return std::nullopt;
        snapshot.cleanupRecords.append(record);
    }
    if (!validAccountSnapshot(snapshot)) return std::nullopt;
    return snapshot;
}

StoreResult parse(const QByteArray &bytes)
{
    const auto parsed = Components::parseStrictJsonObject(bytes, {maximumNormalizedBytes, 10});
    if (!parsed) return {StoreStatus::Invalid, {}};
    const auto &root = *parsed.value;
    if (!root.value(QStringLiteral("version")).isDouble()) return {StoreStatus::Invalid, {}};
    const double rawVersion = root.value(QStringLiteral("version")).toDouble();
    if (rawVersion > 6 && rawVersion == std::floor(rawVersion)) return {StoreStatus::Unsupported, {}};
    if (rawVersion < 1 || rawVersion > 6 || rawVersion != std::floor(rawVersion))
        return {StoreStatus::Invalid, {}};
    const int version = static_cast<int>(rawVersion);
    if (version < 6 && bytes.size() > maximumLegacyBytes) return {StoreStatus::Invalid, {}};
    const bool rootShape = version == 6
        ? keys(root, {QStringLiteral("version"), QStringLiteral("accounts"), QStringLiteral("grants"),
                      QStringLiteral("serviceConnections"), QStringLiteral("consumerBindings"),
                      QStringLiteral("cleanupRecords")})
        : (version == 5
            ? keys(root, {QStringLiteral("version"), QStringLiteral("accounts"),
                          QStringLiteral("pendingCleanup"), QStringLiteral("calendarSources")})
            : keys(root, {QStringLiteral("version"), QStringLiteral("accounts"),
                          QStringLiteral("pendingCleanup")}));
    if (!rootShape || !root.value(QStringLiteral("accounts")).isArray())
        return {StoreStatus::Invalid, {}};
    if (version == 6) {
        if (!root.value(QStringLiteral("grants")).isArray()
            || !root.value(QStringLiteral("serviceConnections")).isArray()
            || !root.value(QStringLiteral("consumerBindings")).isArray()
            || !root.value(QStringLiteral("cleanupRecords")).isArray()) return {StoreStatus::Invalid, {}};
        const auto snapshot = parseVersionSix(root);
        return snapshot ? StoreResult{StoreStatus::Ready, *snapshot}
                        : StoreResult{StoreStatus::Invalid, {}};
    }
    if (!root.value(QStringLiteral("pendingCleanup")).isArray()
        || (version == 5 && !root.value(QStringLiteral("calendarSources")).isArray()))
        return {StoreStatus::Invalid, {}};
    const auto legacy = parseLegacy(root, version);
    if (!legacy) return {StoreStatus::Invalid, {}};
    auto migrated = migrateLegacy(*legacy);
    if (!validAccountSnapshot(migrated)) return {StoreStatus::Invalid, {}};
    return {StoreStatus::Ready, migrated};
}

void openDirectory(const QString &path, bool create, Directory &result)
{
    if (!QDir::isAbsolutePath(path) || QDir::cleanPath(path) != path
        || QFileInfo(path).fileName() != QStringLiteral("accounts.json")) return;
    const auto parts = QFileInfo(path).absolutePath().split(u'/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return;
    int fd = ::open("/", O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (fd < 0) { result.status = StoreStatus::IoError; return; }
    for (const auto &part : parts) {
        const auto name = QFile::encodeName(part);
        int next = ::openat(fd, name.constData(), O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (next < 0 && errno == ENOENT && create) {
            if (::mkdirat(fd, name.constData(), 0700) != 0 && errno != EEXIST) {
                ::close(fd); result.status = StoreStatus::IoError; return;
            }
            next = ::openat(fd, name.constData(), O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        }
        if (next < 0) {
            const int error = errno;
            ::close(fd);
            result.absent = error == ENOENT;
            result.status = result.absent ? StoreStatus::Ready : StoreStatus::UnsafePath;
            return;
        }
        ::close(fd);
        fd = next;
    }
    struct stat state {};
    if (::fstat(fd, &state) != 0 || state.st_uid != ::geteuid() || (state.st_mode & 0077) != 0) {
        ::close(fd); return;
    }
    result.fd = fd;
    result.status = StoreStatus::Ready;
}

StoreResult readDirectory(int directory)
{
    const int fd = ::openat(directory, "accounts.json", O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return {errno == ENOENT ? StoreStatus::Ready : StoreStatus::UnsafePath, {}};
    struct stat state {};
    if (::fstat(fd, &state) != 0 || !S_ISREG(state.st_mode) || state.st_uid != ::geteuid()
        || (state.st_mode & 0077) != 0 || state.st_nlink != 1) {
        ::close(fd); return {StoreStatus::UnsafePath, {}};
    }
    if (state.st_size < 0 || state.st_size > maximumNormalizedBytes) {
        ::close(fd); return {StoreStatus::Invalid, {}};
    }
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd); return {StoreStatus::IoError, {}};
    }
    const auto bytes = file.read(maximumNormalizedBytes + 1);
    if (file.error() != QFileDevice::NoError) return {StoreStatus::IoError, {}};
    return parse(bytes);
}

QJsonObject credentialObject(const CredentialReference &reference)
{
    return {{QStringLiteral("accountId"), reference.accountId},
            {QStringLiteral("generation"), reference.generation}};
}

QJsonObject sourceObject(const CalendarSourceBinding &source)
{
    return {{QStringLiteral("sourceUid"), source.sourceUid},
        {QStringLiteral("accountId"), source.accountId}, {QStringLiteral("providerId"), source.providerId},
        {QStringLiteral("accountName"), source.accountName}, {QStringLiteral("displayName"), source.displayName},
        {QStringLiteral("url"), source.url}, {QStringLiteral("loginName"), source.loginName},
        {QStringLiteral("principalUrl"), source.principalUrl},
        {QStringLiteral("credentialGeneration"), source.credentialGeneration},
        {QStringLiteral("syncState"), source.syncState}, {QStringLiteral("retained"), source.retained},
        {QStringLiteral("published"), source.published}};
}
} // namespace

bool validAccountId(const QString &value)
{
    const QUuid id(value);
    return !id.isNull() && id.toString(QUuid::WithoutBraces) == value;
}

bool validCredentialReference(const CredentialReference &reference)
{
    return validAccountId(reference.accountId) && validAccountId(reference.generation);
}

bool validCalendarSyncState(const QString &value)
{
    return (value.startsWith(QStringLiteral("active:")) && validAccountId(value.mid(7)))
        || (value.startsWith(QStringLiteral("paused:")) && validAccountId(value.mid(7)));
}

bool validGoogleClientId(const QString &value)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9_-]{1,220}\\.apps\\.googleusercontent\\.com\\z"));
    return pattern.match(value).hasMatch();
}

bool validGoogleScopes(const QStringList &scopes)
{
    return scopes == QStringList{QStringLiteral("openid"), QStringLiteral("email")};
}

bool validMicrosoftClientId(const QString &value)
{
    return validAccountId(value);
}

bool validMicrosoftIssuer(const QString &value)
{
    const QString prefix = QStringLiteral("https://login.microsoftonline.com/");
    const QString suffix = QStringLiteral("/v2.0");
    return value.startsWith(prefix) && value.endsWith(suffix)
        && validAccountId(value.mid(prefix.size(), value.size() - prefix.size() - suffix.size()));
}

bool validMicrosoftScopes(const QStringList &scopes)
{
    return scopes == QStringList{QStringLiteral("openid"), QStringLiteral("profile"), QStringLiteral("email")};
}

bool validFastmailClientId(const QString &value)
{
    if (value.isEmpty() || value.size() > 256) return false;
    for (const auto character : value)
        if (character.unicode() < 0x21 || character.unicode() > 0x7e) return false;
    return true;
}

bool validFastmailIdentity(const QString &value)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9_-]{1,255}\\z"));
    return pattern.match(value).hasMatch();
}

bool validFastmailScopes(const QStringList &scopes)
{
    return scopes == QStringList{QStringLiteral("urn:ietf:params:jmap:core")};
}

AccountRecord *findAccount(AccountSnapshot &snapshot, const QString &id)
{
    for (auto &account : snapshot.accounts) if (account.id == id) return &account;
    return nullptr;
}

const AccountRecord *findAccount(const AccountSnapshot &snapshot, const QString &id)
{
    for (const auto &account : snapshot.accounts) if (account.id == id) return &account;
    return nullptr;
}

AuthorizationGrant *findGrant(AccountSnapshot &snapshot, const QString &id)
{
    for (auto &grant : snapshot.grants) if (grant.id == id) return &grant;
    return nullptr;
}

const AuthorizationGrant *findGrant(const AccountSnapshot &snapshot, const QString &id)
{
    for (const auto &grant : snapshot.grants) if (grant.id == id) return &grant;
    return nullptr;
}

ServiceConnection *findServiceConnection(AccountSnapshot &snapshot, const QString &id)
{
    for (auto &connection : snapshot.serviceConnections) if (connection.id == id) return &connection;
    return nullptr;
}

const ServiceConnection *findServiceConnection(const AccountSnapshot &snapshot, const QString &id)
{
    for (const auto &connection : snapshot.serviceConnections) if (connection.id == id) return &connection;
    return nullptr;
}

ServiceConnection *findCalendarConnection(AccountSnapshot &snapshot, const QString &accountId)
{
    for (auto &connection : snapshot.serviceConnections)
        if (connection.accountId == accountId && connection.kind == QStringLiteral("calendar")) return &connection;
    return nullptr;
}

const ServiceConnection *findCalendarConnection(const AccountSnapshot &snapshot, const QString &accountId)
{
    for (const auto &connection : snapshot.serviceConnections)
        if (connection.accountId == accountId && connection.kind == QStringLiteral("calendar")) return &connection;
    return nullptr;
}

ConsumerBinding *findConsumerBinding(AccountSnapshot &snapshot, const QString &id)
{
    for (auto &binding : snapshot.consumerBindings) if (binding.id == id) return &binding;
    return nullptr;
}

const ConsumerBinding *findConsumerBinding(const AccountSnapshot &snapshot, const QString &id)
{
    for (const auto &binding : snapshot.consumerBindings) if (binding.id == id) return &binding;
    return nullptr;
}

ConsumerBinding *findCalendarBinding(AccountSnapshot &snapshot, const QString &accountId)
{
    for (auto &binding : snapshot.consumerBindings)
        if (binding.accountId == accountId && binding.consumer == QStringLiteral("eds-calendar")) return &binding;
    return nullptr;
}

const ConsumerBinding *findCalendarBinding(const AccountSnapshot &snapshot, const QString &accountId)
{
    for (const auto &binding : snapshot.consumerBindings)
        if (binding.accountId == accountId && binding.consumer == QStringLiteral("eds-calendar")) return &binding;
    return nullptr;
}

bool calendarBindingAuthorized(const AccountSnapshot &snapshot, const CalendarSourceBinding &source)
{
    if (source.retained || !source.syncState.startsWith(QStringLiteral("active:"))) return false;
    const auto *account = findAccount(snapshot, source.accountId);
    const auto *connection = findCalendarConnection(snapshot, source.accountId);
    const auto *binding = findCalendarBinding(snapshot, source.accountId);
    if (!account || !connection || !binding || !binding->enabled || account->removalPending
        || binding->serviceConnectionId != connection->id || account->providerId != source.providerId
        || connection->principalUrl != source.principalUrl || connection->grantIds.size() != 1) return false;
    bool owned = false;
    for (const auto &candidate : binding->sources)
        if (candidate.sourceUid == source.sourceUid && candidate == source) owned = true;
    if (!owned) return false;
    const auto *grant = findGrant(snapshot, connection->grantIds.first());
    if (!grant || grant->accountId != account->id || grant->credential.generation != source.credentialGeneration)
        return false;
    for (const auto &calendar : connection->calendars)
        if (calendar.url == source.url) return true;
    return false;
}

std::optional<ResolvedAccount> resolveAccount(const AccountSnapshot &snapshot, const QString &accountId)
{
    const auto *account = findAccount(snapshot, accountId);
    if (!account) return std::nullopt;
    const auto *primary = findGrant(snapshot, account->primaryGrantId);
    if (!primary || primary->accountId != account->id) return std::nullopt;
    ResolvedAccount result{account->id, account->providerId, account->server, account->identity,
        account->displayName, primary->credential.generation, account->lastCheckedUtc,
        account->removalPending, primary->clientId, primary->grantedScopes, account->emailVerified,
        primary->renewalPending};
    if (const auto *connection = findCalendarConnection(snapshot, accountId)) {
        if (connection->grantIds.size() != 1) return std::nullopt;
        const auto *grant = findGrant(snapshot, connection->grantIds.first());
        if (!grant || grant->accountId != accountId) return std::nullopt;
        result.calendar = CalendarConnection{connection->server, connection->principalUrl,
            connection->calendarHomeUrl, connection->calendars, grant->credential.generation,
            connection->lastCheckedUtc};
    }
    if (const auto *binding = findCalendarBinding(snapshot, accountId)) {
        result.calendarSharing = binding->enabled;
        result.calendarSources = binding->sources;
    }
    return result;
}

bool validAccountSnapshot(const AccountSnapshot &snapshot)
{
    // A v5 file can contain 32 live calendar accounts plus 256 retained
    // orphan-source owners. Migration keeps each owner isolated, so the
    // normalized binding limit must cover that complete legacy topology.
    if (snapshot.accounts.size() > 32 || snapshot.grants.size() > 64
        || snapshot.serviceConnections.size() > 32 || snapshot.consumerBindings.size() > 288
        || snapshot.cleanupRecords.size() > 128) return false;

    QSet<QString> accountIds;
    for (const auto &account : snapshot.accounts) {
        if (!validAccountId(account.id) || !validAccountId(account.primaryGrantId)
            || !safeText(account.displayName, 256, true) || !account.lastCheckedUtc.isValid()
            || accountIds.contains(account.id)) return false;
        accountIds.insert(account.id);
    }

    QSet<QString> grantIds;
    QSet<QString> liveCredentials;
    for (const auto &grant : snapshot.grants) {
        const auto *account = findAccount(snapshot, grant.accountId);
        const QString credentialKey = grant.credential.accountId + u'/' + grant.credential.generation;
        if (!validAccountId(grant.id) || grantIds.contains(grant.id) || !account
            || !validCredentialReference(grant.credential) || grant.credential.accountId != grant.accountId
            || liveCredentials.contains(credentialKey)) return false;
        const bool nextcloud = grant.authType == QStringLiteral("nextcloud-login")
            && account->providerId == QStringLiteral("nextcloud") && grant.clientId.isEmpty()
            && grant.grantedScopes.isEmpty() && !grant.renewalPending;
        const bool google = grant.authType == QStringLiteral("google-oauth")
            && account->providerId == QStringLiteral("google") && validGoogleClientId(grant.clientId)
            && validGoogleScopes(grant.grantedScopes) && !grant.renewalPending;
        const bool microsoft = grant.authType == QStringLiteral("microsoft-oauth")
            && account->providerId == QStringLiteral("microsoft") && validMicrosoftClientId(grant.clientId)
            && validMicrosoftScopes(grant.grantedScopes) && !grant.renewalPending;
        const bool fastmail = grant.authType == QStringLiteral("fastmail-oauth")
            && account->providerId == QStringLiteral("fastmail") && validFastmailClientId(grant.clientId)
            && validFastmailScopes(grant.grantedScopes);
        const bool caldav = grant.authType == QStringLiteral("caldav-password")
            && QStringList{QStringLiteral("nextcloud"), QStringLiteral("icloud"), QStringLiteral("yahoo"),
                           QStringLiteral("fastmail"), QStringLiteral("caldav")}.contains(account->providerId)
            && grant.clientId.isEmpty() && grant.grantedScopes.isEmpty() && !grant.renewalPending;
        if (!nextcloud && !google && !microsoft && !fastmail && !caldav) return false;
        grantIds.insert(grant.id);
        liveCredentials.insert(credentialKey);
    }

    QSet<QString> identities;
    QSet<QString> referencedGrants;
    for (const auto &account : snapshot.accounts) {
        const auto *primary = findGrant(snapshot, account.primaryGrantId);
        if (!primary || primary->accountId != account.id) return false;
        const QString identityKey = account.providerId + u'\n' + account.server + u'\n'
            + primary->clientId + u'\n' + account.identity;
        const bool nextcloud = account.providerId == QStringLiteral("nextcloud")
            && primary->authType == QStringLiteral("nextcloud-login") && canonicalServer(account.server)
            && !account.emailVerified && safeText(account.identity, 1024);
        const bool google = account.providerId == QStringLiteral("google")
            && primary->authType == QStringLiteral("google-oauth")
            && account.server == QStringLiteral("https://accounts.google.com") && safeText(account.identity, 255);
        const bool microsoft = account.providerId == QStringLiteral("microsoft")
            && primary->authType == QStringLiteral("microsoft-oauth") && validMicrosoftIssuer(account.server)
            && safeText(account.identity, 255) && !account.emailVerified;
        const bool fastmail = account.providerId == QStringLiteral("fastmail")
            && primary->authType == QStringLiteral("fastmail-oauth")
            && account.server == QStringLiteral("https://api.fastmail.com")
            && validFastmailIdentity(account.identity) && !account.emailVerified;
        const bool calendarOnly = primary->authType == QStringLiteral("caldav-password")
            && QStringList{QStringLiteral("icloud"), QStringLiteral("yahoo"), QStringLiteral("fastmail"),
                           QStringLiteral("caldav")}.contains(account.providerId)
            && safeText(account.identity, 4096) && !account.emailVerified;
        if ((!nextcloud && !google && !microsoft && !fastmail && !calendarOnly)
            || identities.contains(identityKey)) return false;
        identities.insert(identityKey);
        referencedGrants.insert(primary->id);
    }

    QSet<QString> connectionIds;
    QSet<QString> connectionAccounts;
    QSet<QString> calendarIdentities;
    for (const auto &connection : snapshot.serviceConnections) {
        const auto *account = findAccount(snapshot, connection.accountId);
        if (!validAccountId(connection.id) || connectionIds.contains(connection.id) || !account
            || connectionAccounts.contains(connection.accountId)
            || connection.kind != QStringLiteral("calendar") || connection.adapter != QStringLiteral("caldav")
            || connection.grantIds.size() != 1 || !connection.lastCheckedUtc.isValid()) return false;
        const auto *grant = findGrant(snapshot, connection.grantIds.first());
        if (!grant || grant->accountId != account->id || grant->authType != QStringLiteral("caldav-password"))
            return false;
        const auto *primary = findGrant(snapshot, account->primaryGrantId);
        const bool calendarOnly = primary && primary->authType == QStringLiteral("caldav-password");
        const bool attached = primary && (primary->authType == QStringLiteral("nextcloud-login")
                                          || primary->authType == QStringLiteral("fastmail-oauth"));
        const QString identityKey = connection.server + u'\n' + connection.principalUrl;
        if ((!calendarOnly && !attached)
            || !validCalDavDiscovery(account->providerId,
                {connection.server, connection.principalUrl, connection.calendarHomeUrl, connection.calendars})
            || (account->providerId == QStringLiteral("nextcloud") && connection.server != account->server)
            || (calendarOnly && (account->server != connection.server
                || account->identity != connection.principalUrl || account->primaryGrantId != grant->id))
            || (attached && account->primaryGrantId == grant->id) || calendarIdentities.contains(identityKey))
            return false;
        connectionIds.insert(connection.id);
        connectionAccounts.insert(connection.accountId);
        calendarIdentities.insert(identityKey);
        referencedGrants.insert(grant->id);
    }
    for (const auto &account : snapshot.accounts) {
        const auto *primary = findGrant(snapshot, account.primaryGrantId);
        if (primary && primary->authType == QStringLiteral("caldav-password")
            && !findCalendarConnection(snapshot, account.id)) return false;
    }
    if (referencedGrants.size() != snapshot.grants.size()) return false;

    QSet<QString> bindingIds;
    QSet<QString> bindingAccounts;
    QSet<QString> boundConnections;
    QSet<QString> sourceUids;
    QSet<QString> sourceResources;
    qsizetype sourceCount = 0;
    for (const auto &binding : snapshot.consumerBindings) {
        if (!validAccountId(binding.id) || !validAccountId(binding.accountId)
            || bindingIds.contains(binding.id) || bindingAccounts.contains(binding.accountId)
            || binding.consumer != QStringLiteral("eds-calendar")) return false;
        const auto *account = findAccount(snapshot, binding.accountId);
        const ServiceConnection *connection = nullptr;
        if (!binding.serviceConnectionId.isEmpty()) {
            if (!validAccountId(binding.serviceConnectionId)
                || !(connection = findServiceConnection(snapshot, binding.serviceConnectionId))
                || connection->accountId != binding.accountId || connection->kind != QStringLiteral("calendar")
                || boundConnections.contains(connection->id)) return false;
            boundConnections.insert(connection->id);
        } else if (binding.enabled || binding.sources.isEmpty()) {
            return false;
        }
        if (binding.enabled && (!account || account->removalPending)) return false;
        sourceCount += binding.sources.size();
        if (sourceCount > 256) return false;
        for (const auto &source : binding.sources) {
            const QString resource = source.accountId + u'\n' + source.url;
            if (source.accountId != binding.accountId || !validSourceShape(source)
                || sourceUids.contains(source.sourceUid) || sourceResources.contains(resource)) return false;
            if (!source.retained) {
                if (!account || !connection || source.providerId != account->providerId
                    || source.principalUrl != connection->principalUrl || connection->grantIds.size() != 1)
                    return false;
                const auto *grant = findGrant(snapshot, connection->grantIds.first());
                bool resourceFound = false;
                for (const auto &calendar : connection->calendars)
                    if (calendar.url == source.url) resourceFound = true;
                if (!grant || grant->credential.generation != source.credentialGeneration || !resourceFound)
                    return false;
            }
            if (source.syncState.startsWith(QStringLiteral("active:"))
                && !calendarBindingAuthorized(snapshot, source)) return false;
            sourceUids.insert(source.sourceUid);
            sourceResources.insert(resource);
        }
        if (!connection) {
            for (const auto &source : binding.sources) if (!source.retained) return false;
        }
        bindingIds.insert(binding.id);
        bindingAccounts.insert(binding.accountId);
    }
    if (boundConnections.size() != snapshot.serviceConnections.size()) return false;

    QSet<QString> cleanupRefs;
    for (const auto &record : snapshot.cleanupRecords) {
        const QString key = record.credential.accountId + u'/' + record.credential.generation;
        if (record.kind != QStringLiteral("vault-credential")
            || !validCredentialReference(record.credential) || !accountIds.contains(record.credential.accountId)
            || cleanupRefs.contains(key) || liveCredentials.contains(key)) return false;
        cleanupRefs.insert(key);
    }
    return true;
}

AccountStore::AccountStore(QString path) : path_(std::move(path)) {}

QString AccountStore::defaultPath()
{
    QString root = qEnvironmentVariable("XDG_DATA_HOME");
    if (!QDir::isAbsolutePath(root)) root = QDir::homePath() + QStringLiteral("/.local/share");
    return QDir::cleanPath(root) + QStringLiteral("/hyprshelld/accounts/accounts.json");
}

StoreResult AccountStore::load() const
{
    Directory directory;
    openDirectory(path_, false, directory);
    if (directory.status != StoreStatus::Ready || directory.absent) return {directory.status, {}};
    return readDirectory(directory.fd);
}

StoreStatus AccountStore::save(const AccountSnapshot &snapshot) const
{
    if (!validAccountSnapshot(snapshot)) return StoreStatus::Invalid;
    Directory directory;
    openDirectory(path_, true, directory);
    if (directory.status != StoreStatus::Ready) return directory.status;
    const auto previous = readDirectory(directory.fd);
    if (previous.status != StoreStatus::Ready) return previous.status;

    QJsonArray accounts;
    for (const auto &account : snapshot.accounts) {
        accounts.append(QJsonObject{{QStringLiteral("id"), account.id},
            {QStringLiteral("providerId"), account.providerId}, {QStringLiteral("server"), account.server},
            {QStringLiteral("identity"), account.identity}, {QStringLiteral("displayName"), account.displayName},
            {QStringLiteral("primaryGrantId"), account.primaryGrantId},
            {QStringLiteral("lastCheckedUtc"), account.lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)},
            {QStringLiteral("removalPending"), account.removalPending},
            {QStringLiteral("emailVerified"), account.emailVerified}});
    }
    QJsonArray grants;
    for (const auto &grant : snapshot.grants) {
        grants.append(QJsonObject{{QStringLiteral("id"), grant.id},
            {QStringLiteral("accountId"), grant.accountId}, {QStringLiteral("authType"), grant.authType},
            {QStringLiteral("credential"), credentialObject(grant.credential)},
            {QStringLiteral("clientId"), grant.clientId},
            {QStringLiteral("grantedScopes"), QJsonArray::fromStringList(grant.grantedScopes)},
            {QStringLiteral("renewalPending"), grant.renewalPending}});
    }
    QJsonArray connections;
    for (const auto &connection : snapshot.serviceConnections) {
        QJsonArray calendars;
        for (const auto &calendar : connection.calendars)
            calendars.append(QJsonObject{{QStringLiteral("url"), calendar.url},
                                         {QStringLiteral("displayName"), calendar.displayName}});
        connections.append(QJsonObject{{QStringLiteral("id"), connection.id},
            {QStringLiteral("accountId"), connection.accountId}, {QStringLiteral("kind"), connection.kind},
            {QStringLiteral("adapter"), connection.adapter},
            {QStringLiteral("grantIds"), QJsonArray::fromStringList(connection.grantIds)},
            {QStringLiteral("server"), connection.server},
            {QStringLiteral("principalUrl"), connection.principalUrl},
            {QStringLiteral("calendarHomeUrl"), connection.calendarHomeUrl},
            {QStringLiteral("calendars"), calendars},
            {QStringLiteral("lastCheckedUtc"), connection.lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)}});
    }
    QJsonArray bindings;
    for (const auto &binding : snapshot.consumerBindings) {
        QJsonArray sources;
        for (const auto &source : binding.sources) sources.append(sourceObject(source));
        bindings.append(QJsonObject{{QStringLiteral("id"), binding.id},
            {QStringLiteral("accountId"), binding.accountId},
            {QStringLiteral("serviceConnectionId"), binding.serviceConnectionId},
            {QStringLiteral("consumer"), binding.consumer}, {QStringLiteral("enabled"), binding.enabled},
            {QStringLiteral("sources"), sources}});
    }
    QJsonArray cleanup;
    for (const auto &record : snapshot.cleanupRecords)
        cleanup.append(QJsonObject{{QStringLiteral("kind"), record.kind},
                                   {QStringLiteral("credential"), credentialObject(record.credential)}});
    const QByteArray bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 6},
        {QStringLiteral("accounts"), accounts}, {QStringLiteral("grants"), grants},
        {QStringLiteral("serviceConnections"), connections},
        {QStringLiteral("consumerBindings"), bindings},
        {QStringLiteral("cleanupRecords"), cleanup}}).toJson(QJsonDocument::Compact);
    if (bytes.size() > maximumNormalizedBytes) return StoreStatus::Invalid;
    QSaveFile file(QStringLiteral("/proc/self/fd/%1/accounts.json").arg(directory.fd));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)
        || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.commit()) return StoreStatus::IoError;
    if (::fsync(directory.fd) != 0) return StoreStatus::DurabilityUnknown;
    return StoreStatus::Ready;
}
} // namespace HyprShelld::Accounts
