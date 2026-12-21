#include "account_store.h"
#include "component/strict_json.h"
#include "mail_types.h"
#include "webdav_types.h"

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
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Accounts {
namespace {
// Versions 1-5 accepted at most 256 KiB and version 6 accepted 512 KiB. Version
// 7 through 11 keep both complete input domains while allowing 32 accounts to carry one
// Calendar, Email and Files connection, distinct incoming/outgoing mail grants,
// and twice the old cleanup backlog. Beyond the old 512-KiB envelope, the new
// bounded metadata budget is conservatively 160*2048 bytes for grants,
// 64*8192 for the additional service connections, 128*256 for additional
// cleanup records, and 4096 root bytes: 884,736 bytes. A 2-MiB ceiling leaves
// substantial JSON escaping headroom without accepting an unbounded registry.
constexpr qsizetype maximumLegacyBytes = 256 * 1024;
constexpr qsizetype maximumVersionSixBytes = 512 * 1024;
constexpr qsizetype maximumVersionSevenMetadataBytes = 160 * 2048 + 64 * 8192
    + 128 * 256 + 4096;
static_assert(maximumVersionSixBytes + maximumVersionSevenMetadataBytes < 2 * 1024 * 1024);
constexpr qsizetype maximumCurrentBytes = 2 * 1024 * 1024;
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

QString calendarPreset(const QString &providerId)
{
    if (QStringList{QStringLiteral("nextcloud"), QStringLiteral("icloud"),
                    QStringLiteral("yahoo"), QStringLiteral("fastmail"),
                    QStringLiteral("caldav")}.contains(providerId)) return providerId;
    if (QStringList{QStringLiteral("mailbox"), QStringLiteral("synology"),
                    QStringLiteral("custom")}.contains(providerId)) return QStringLiteral("caldav");
    return {};
}

bool mailProvider(const QString &providerId)
{
    return QStringList{QStringLiteral("icloud"), QStringLiteral("yahoo"),
                       QStringLiteral("fastmail"), QStringLiteral("mailbox"),
                       QStringLiteral("nextcloud"), QStringLiteral("synology"),
                       QStringLiteral("custom")}.contains(providerId);
}

bool filesProvider(const QString &providerId)
{
    return QStringList{QStringLiteral("fastmail"), QStringLiteral("nextcloud"),
                       QStringLiteral("mailbox"), QStringLiteral("synology"),
                       QStringLiteral("custom"), QStringLiteral("webdav")}.contains(providerId);
}

QString filesPreset(const QString &providerId)
{
    if (QStringList{QStringLiteral("fastmail"), QStringLiteral("nextcloud"),
                    QStringLiteral("mailbox"), QStringLiteral("synology")}.contains(providerId))
        return providerId;
    if (providerId == QStringLiteral("custom") || providerId == QStringLiteral("webdav"))
        return QStringLiteral("webdav");
    return {};
}

bool matchesMailPreset(const StoredMailEndpoint &endpoint, const MailEndpointPreset &preset)
{
    const QString protocol = preset.protocol == MailProtocol::Imap
        ? QStringLiteral("imap") : QStringLiteral("smtp");
    const QString transport = preset.security == MailTransportSecurity::ImplicitTls
        ? QStringLiteral("tls") : QStringLiteral("starttls");
    return endpoint.protocol == protocol && endpoint.host == preset.host
        && endpoint.port == preset.port && endpoint.transport == transport;
}

bool canonicalMailAudienceForRole(const QString &audience, const QString &role)
{
    const QUrl url(audience, QUrl::StrictMode);
    if (!url.isValid() || url.isRelative() || url.host().isEmpty() || url.port() <= 0
        || url.port() > 65535 || !url.userInfo().isEmpty() || !url.path().isEmpty()
        || url.hasQuery() || url.hasFragment()
        || url.toString(QUrl::FullyEncoded) != audience) return false;
    const QString scheme = url.scheme();
    return role == QStringLiteral("incoming")
        ? (scheme == QStringLiteral("imaps") || scheme == QStringLiteral("imap+starttls"))
        : role == QStringLiteral("outgoing")
            && (scheme == QStringLiteral("smtps") || scheme == QStringLiteral("smtp+starttls"));
}

bool validRegisteredDetails(const RegisteredServiceDetails &details, const QString &kind)
{
    if (!safeText(details.resourceId, 1024, true) || details.resourceId.contains(QStringLiteral("://"))
        || details.resourceId.contains(u'?') || details.resourceId.contains(u'#')
        || !safeText(details.displayName, 256, true)) return false;
    if (kind == QStringLiteral("email"))
        return details.authorizedOperations == QStringList{QStringLiteral("read"),
            QStringLiteral("send"), QStringLiteral("write")}
            && !details.quotaAvailable && !details.quotaUsed;
    if (kind == QStringLiteral("calendar"))
        return details.authorizedOperations == QStringList{QStringLiteral("read"), QStringLiteral("write")}
            && !details.quotaAvailable && !details.quotaUsed;
    return kind == QStringLiteral("files")
        && details.authorizedOperations == QStringList{QStringLiteral("read"), QStringLiteral("write")};
}

bool validCompanionDetails(const CompanionServiceDetails &details, const QString &adapter)
{
    static const QRegularExpression versionPattern(QStringLiteral(
        "\\A(?:0|[1-9][0-9]{0,5})\\.(?:0|[1-9][0-9]{0,5})"
        "\\.(?:0|[1-9][0-9]{0,5})\\z"));
    static const QRegularExpression uidPattern(QStringLiteral("\\A(?:0|[1-9][0-9]{0,9})\\z"));
    if (details.companionId != adapter
        || !QStringList{QStringLiteral("proton-mail-bridge"),
                        QStringLiteral("proton-drive-cli")}.contains(adapter)
        || !safeText(details.version, 96) || !versionPattern.match(details.version).hasMatch()
        || !safeText(details.sessionOwnerUid, 10)
        || !uidPattern.match(details.sessionOwnerUid).hasMatch()
        || details.credentialOwner != QStringLiteral("external-companion")
        || !safeText(details.resourceId, 1024)
        || details.resourceId.contains(QStringLiteral("://")) || details.resourceId.contains(u'?')
        || details.resourceId.contains(u'#') || !safeText(details.displayName, 256)) return false;
    bool uidOk = false;
    const auto uid = details.sessionOwnerUid.toULongLong(&uidOk, 10);
    if (!uidOk || uid > std::numeric_limits<uid_t>::max()
        || uid != static_cast<quint64>(::geteuid())) return false;
    if (adapter == QStringLiteral("proton-mail-bridge"))
        return QStringList{QStringLiteral("3.26.0"), QStringLiteral("3.27.0")}.contains(details.version)
            && details.sessionSlot == QStringLiteral("default")
            && details.displayName == QStringLiteral("Proton Mail Bridge");
    static const QRegularExpression driveRootUid(QStringLiteral(
        "\\A(?:[A-Za-z0-9=_-]{88,108}|[A-Za-z0-9_-]{22})~"
        "(?:[A-Za-z0-9=_-]{88,108}|[A-Za-z0-9_-]{22})\\z"));
    return details.version == QStringLiteral("0.8.0")
        && details.sessionSlot == QStringLiteral("auth-session")
        && details.displayName == QStringLiteral("Proton Drive")
        && driveRootUid.match(details.resourceId).hasMatch();
}

bool validExperimentalDetails(const ExperimentalServiceDetails &details,
                              const QString &adapter)
{
    const bool retained = details.retentionMode
        == QStringLiteral("primary-password-retained");
    return adapter == QStringLiteral("rclone-icloud-drive")
        && details.adapterVersion == QStringLiteral("1.75.1")
        && validExperimentalResourceId(details.resourceId)
        && details.displayName == QStringLiteral("iCloud Drive")
        && details.credentialOwner == QStringLiteral("hyprshelld-secret-service")
        && details.accountBinding == QStringLiteral("apple-account-verified")
        && validExperimentalRetentionMode(details.retentionMode)
        && retained == details.retainedPasswordGeneration.has_value()
        && (!details.retainedPasswordGeneration
            || validAccountId(*details.retainedPasswordGeneration))
        && details.authorizedOperations == QStringList{QStringLiteral("drive-service-validation")};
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
        && !calendarPreset(source.providerId).isEmpty()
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

bool parseStringList(const QJsonValue &value, QStringList &result);

bool parseEmailConsumerBinding(const QJsonValue &value, EmailConsumerBinding &result)
{
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    if (!keys(object, {QStringLiteral("version"), QStringLiteral("profileId"),
                       QStringLiteral("accountId"), QStringLiteral("serviceConnectionId"),
                       QStringLiteral("adapterKind"), QStringLiteral("credentialGenerations"),
                       QStringLiteral("bindingReceipt"), QStringLiteral("generation"),
                       QStringLiteral("activationState"), QStringLiteral("backgroundEnabled"),
                       QStringLiteral("allowedResourceIds"), QStringLiteral("sendingIdentityIds")})
        || !object.value(QStringLiteral("version")).isDouble()
        || object.value(QStringLiteral("version")).toDouble() != 1.0
        || !object.value(QStringLiteral("profileId")).isString()
        || !object.value(QStringLiteral("accountId")).isString()
        || !object.value(QStringLiteral("serviceConnectionId")).isString()
        || !object.value(QStringLiteral("adapterKind")).isString()
        || !object.value(QStringLiteral("bindingReceipt")).isString()
        || !object.value(QStringLiteral("generation")).isString()
        || !object.value(QStringLiteral("activationState")).isString()
        || !object.value(QStringLiteral("backgroundEnabled")).isBool()) return false;
    bool generationOk = false;
    const auto generation = object.value(QStringLiteral("generation")).toString().toULongLong(&generationOk, 10);
    if (!generationOk || generation == 0
        || QString::number(generation) != object.value(QStringLiteral("generation")).toString()
        || !parseStringList(object.value(QStringLiteral("credentialGenerations")),
                            result.credentialGenerations)
        || !parseStringList(object.value(QStringLiteral("allowedResourceIds")),
                            result.allowedResourceIds)
        || !parseStringList(object.value(QStringLiteral("sendingIdentityIds")),
                            result.sendingIdentityIds)) return false;
    result.version = 1;
    result.profileId = object.value(QStringLiteral("profileId")).toString();
    result.accountId = object.value(QStringLiteral("accountId")).toString();
    result.serviceConnectionId = object.value(QStringLiteral("serviceConnectionId")).toString();
    result.adapterKind = object.value(QStringLiteral("adapterKind")).toString();
    result.bindingReceipt = object.value(QStringLiteral("bindingReceipt")).toString();
    result.generation = generation;
    result.activationState = object.value(QStringLiteral("activationState")).toString();
    result.backgroundEnabled = object.value(QStringLiteral("backgroundEnabled")).toBool();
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

bool parseStringList(const QJsonValue &value, QStringList &result)
{
    if (!value.isArray()) return false;
    for (const auto &entry : value.toArray()) {
        if (!entry.isString()) return false;
        result.append(entry.toString());
    }
    return true;
}

bool parseCalendarDetails(const QJsonValue &value, CalendarServiceDetails &result)
{
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    if (!keys(object, {QStringLiteral("server"), QStringLiteral("principalUrl"),
                       QStringLiteral("calendarHomeUrl"), QStringLiteral("calendars")})
        || !object.value(QStringLiteral("server")).isString()
        || !object.value(QStringLiteral("principalUrl")).isString()
        || !object.value(QStringLiteral("calendarHomeUrl")).isString()
        || !object.value(QStringLiteral("calendars")).isArray()) return false;
    result.server = object.value(QStringLiteral("server")).toString();
    result.principalUrl = object.value(QStringLiteral("principalUrl")).toString();
    result.calendarHomeUrl = object.value(QStringLiteral("calendarHomeUrl")).toString();
    for (const auto &entry : object.value(QStringLiteral("calendars")).toArray()) {
        if (!entry.isObject()) return false;
        const auto calendar = entry.toObject();
        if (!keys(calendar, {QStringLiteral("url"), QStringLiteral("displayName")})
            || !calendar.value(QStringLiteral("url")).isString()
            || !calendar.value(QStringLiteral("displayName")).isString()) return false;
        result.calendars.append({calendar.value(QStringLiteral("url")).toString(),
                                 calendar.value(QStringLiteral("displayName")).toString()});
    }
    return true;
}

bool parseMailEndpoint(const QJsonValue &value, StoredMailEndpoint &result, bool versionNine)
{
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    const bool shape = versionNine
        ? keys(object, {QStringLiteral("protocol"), QStringLiteral("host"), QStringLiteral("port"),
                        QStringLiteral("transport"), QStringLiteral("authentication"),
                        QStringLiteral("loginName"), QStringLiteral("certificateSha256")})
        : keys(object, {QStringLiteral("protocol"), QStringLiteral("host"), QStringLiteral("port"),
                        QStringLiteral("transport"), QStringLiteral("authentication"),
                        QStringLiteral("loginName")});
    if (!shape
        || !object.value(QStringLiteral("protocol")).isString()
        || !object.value(QStringLiteral("host")).isString()
        || !object.value(QStringLiteral("port")).isDouble()
        || !object.value(QStringLiteral("transport")).isString()
        || !object.value(QStringLiteral("authentication")).isString()
        || !object.value(QStringLiteral("loginName")).isString()
        || (versionNine && !object.value(QStringLiteral("certificateSha256")).isString())) return false;
    const double rawPort = object.value(QStringLiteral("port")).toDouble();
    if (rawPort < 1 || rawPort > 65535 || rawPort != std::floor(rawPort)) return false;
    result.protocol = object.value(QStringLiteral("protocol")).toString();
    result.host = object.value(QStringLiteral("host")).toString();
    result.port = static_cast<quint16>(rawPort);
    result.transport = object.value(QStringLiteral("transport")).toString();
    result.authentication = object.value(QStringLiteral("authentication")).toString();
    result.loginName = object.value(QStringLiteral("loginName")).toString();
    result.certificateSha256 = versionNine
        ? object.value(QStringLiteral("certificateSha256")).toString() : QString();
    return true;
}

bool parseCompanionDetails(const QJsonValue &value, CompanionServiceDetails &result)
{
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    if (!keys(object, {QStringLiteral("companionId"), QStringLiteral("version"),
                       QStringLiteral("sessionOwnerUid"), QStringLiteral("sessionSlot"),
                       QStringLiteral("credentialOwner"), QStringLiteral("resourceId"),
                       QStringLiteral("displayName")})) return false;
    for (auto it = object.begin(); it != object.end(); ++it)
        if (!it.value().isString()) return false;
    result = {object.value(QStringLiteral("companionId")).toString(),
              object.value(QStringLiteral("version")).toString(),
              object.value(QStringLiteral("sessionOwnerUid")).toString(),
              object.value(QStringLiteral("sessionSlot")).toString(),
              object.value(QStringLiteral("credentialOwner")).toString(),
              object.value(QStringLiteral("resourceId")).toString(),
              object.value(QStringLiteral("displayName")).toString()};
    return true;
}

bool parseExperimentalDetails(const QJsonValue &value, ExperimentalServiceDetails &result)
{
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    if (!keys(object, {QStringLiteral("adapterVersion"), QStringLiteral("resourceId"),
                       QStringLiteral("displayName"), QStringLiteral("credentialOwner"),
                       QStringLiteral("accountBinding"), QStringLiteral("retentionMode"),
                       QStringLiteral("authorizedOperations"),
                       QStringLiteral("retainedPasswordGeneration")})
        || !object.value(QStringLiteral("adapterVersion")).isString()
        || !object.value(QStringLiteral("resourceId")).isString()
        || !object.value(QStringLiteral("displayName")).isString()
        || !object.value(QStringLiteral("credentialOwner")).isString()
        || !object.value(QStringLiteral("accountBinding")).isString()
        || !object.value(QStringLiteral("retentionMode")).isString()
        || (!object.value(QStringLiteral("retainedPasswordGeneration")).isNull()
            && !object.value(QStringLiteral("retainedPasswordGeneration")).isString())
        || !parseStringList(object.value(QStringLiteral("authorizedOperations")),
                            result.authorizedOperations)) return false;
    result.adapterVersion = object.value(QStringLiteral("adapterVersion")).toString();
    result.resourceId = object.value(QStringLiteral("resourceId")).toString();
    result.displayName = object.value(QStringLiteral("displayName")).toString();
    result.credentialOwner = object.value(QStringLiteral("credentialOwner")).toString();
    result.accountBinding = object.value(QStringLiteral("accountBinding")).toString();
    result.retentionMode = object.value(QStringLiteral("retentionMode")).toString();
    const auto retainedPassword = object.value(QStringLiteral("retainedPasswordGeneration"));
    if (retainedPassword.isNull()) result.retainedPasswordGeneration.reset();
    else result.retainedPasswordGeneration = retainedPassword.toString();
    return true;
}

bool parseOptionalUInt64(const QJsonValue &value, std::optional<quint64> &result)
{
    if (value.isNull()) {
        result.reset();
        return true;
    }
    if (!value.isString()) return false;
    const QString text = value.toString();
    if (text.isEmpty() || text.size() > 20 || (text.size() > 1 && text.startsWith(u'0'))) return false;
    for (const auto character : text) if (!character.isDigit()) return false;
    bool ok = false;
    const quint64 parsed = text.toULongLong(&ok, 10);
    if (!ok || QString::number(parsed) != text) return false;
    result = parsed;
    return true;
}

bool parseFilesDetails(const QJsonValue &value, FilesServiceDetails &result)
{
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    if (!keys(object, {QStringLiteral("endpoint"), QStringLiteral("displayName"),
                       QStringLiteral("davCompliance"), QStringLiteral("methods"),
                       QStringLiteral("quotaAvailable"), QStringLiteral("quotaUsed")})
        || !object.value(QStringLiteral("endpoint")).isObject()
        || !object.value(QStringLiteral("displayName")).isString()) return false;
    const auto endpoint = object.value(QStringLiteral("endpoint")).toObject();
    if (!keys(endpoint, {QStringLiteral("server"), QStringLiteral("loginName")})
        || !endpoint.value(QStringLiteral("server")).isString()
        || !endpoint.value(QStringLiteral("loginName")).isString()
        || !parseStringList(object.value(QStringLiteral("davCompliance")), result.davCompliance)
        || !parseStringList(object.value(QStringLiteral("methods")), result.methods)
        || !parseOptionalUInt64(object.value(QStringLiteral("quotaAvailable")), result.quotaAvailable)
        || !parseOptionalUInt64(object.value(QStringLiteral("quotaUsed")), result.quotaUsed)) return false;
    result.endpoint = {endpoint.value(QStringLiteral("server")).toString(),
                       endpoint.value(QStringLiteral("loginName")).toString()};
    result.displayName = object.value(QStringLiteral("displayName")).toString();
    return true;
}

bool parseRegisteredDetails(const QJsonValue &value, RegisteredServiceDetails &result)
{
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    if (!keys(object, {QStringLiteral("resourceId"), QStringLiteral("displayName"),
                       QStringLiteral("authorizedOperations"), QStringLiteral("quotaAvailable"),
                       QStringLiteral("quotaUsed")})
        || !object.value(QStringLiteral("resourceId")).isString()
        || !object.value(QStringLiteral("displayName")).isString()
        || !parseStringList(object.value(QStringLiteral("authorizedOperations")), result.authorizedOperations)
        || !parseOptionalUInt64(object.value(QStringLiteral("quotaAvailable")), result.quotaAvailable)
        || !parseOptionalUInt64(object.value(QStringLiteral("quotaUsed")), result.quotaUsed)) return false;
    result.resourceId = object.value(QStringLiteral("resourceId")).toString();
    result.displayName = object.value(QStringLiteral("displayName")).toString();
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
            ServiceConnection connection;
            connection.id = connectionId;
            connection.accountId = old.id;
            connection.kind = QStringLiteral("calendar");
            connection.adapter = QStringLiteral("caldav");
            connection.grantIds = {calendarGrantId};
            connection.lastCheckedUtc = old.calendar->lastCheckedUtc;
            connection.calendar = CalendarServiceDetails{old.calendar->server,
                old.calendar->principalUrl, old.calendar->calendarHomeUrl, old.calendar->calendars};
            result.serviceConnections.append(connection);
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

bool validVersionSixTopology(const AccountSnapshot &snapshot)
{
    if (snapshot.accounts.size() > 32 || snapshot.grants.size() > 64
        || snapshot.serviceConnections.size() > 32 || snapshot.consumerBindings.size() > 288
        || snapshot.cleanupRecords.size() > 128) return false;
    const QStringList calendarProviders{QStringLiteral("nextcloud"), QStringLiteral("icloud"),
        QStringLiteral("yahoo"), QStringLiteral("fastmail"), QStringLiteral("caldav")};
    const QStringList calendarOnlyProviders{QStringLiteral("icloud"), QStringLiteral("yahoo"),
        QStringLiteral("fastmail"), QStringLiteral("caldav")};
    for (const auto &grant : snapshot.grants) {
        const auto *account = findAccount(snapshot, grant.accountId);
        if (grant.authType == QStringLiteral("caldav-password")
            && (!account || !calendarProviders.contains(account->providerId))) return false;
    }
    for (const auto &account : snapshot.accounts) {
        const auto *primary = findGrant(snapshot, account.primaryGrantId);
        if (primary && primary->authType == QStringLiteral("caldav-password")
            && !calendarOnlyProviders.contains(account.providerId)) return false;
    }
    return true;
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
        if (!utcTimestamp(object.value(QStringLiteral("lastCheckedUtc")), connection.lastCheckedUtc))
            return std::nullopt;
        for (const auto &grantId : object.value(QStringLiteral("grantIds")).toArray()) {
            if (!grantId.isString()) return std::nullopt;
            connection.grantIds.append(grantId.toString());
        }
        CalendarServiceDetails details;
        details.server = object.value(QStringLiteral("server")).toString();
        details.principalUrl = object.value(QStringLiteral("principalUrl")).toString();
        details.calendarHomeUrl = object.value(QStringLiteral("calendarHomeUrl")).toString();
        for (const auto &entry : object.value(QStringLiteral("calendars")).toArray()) {
            if (!entry.isObject()) return std::nullopt;
            const auto calendar = entry.toObject();
            if (!keys(calendar, {QStringLiteral("url"), QStringLiteral("displayName")})
                || !calendar.value(QStringLiteral("url")).isString()
                || !calendar.value(QStringLiteral("displayName")).isString()) return std::nullopt;
            details.calendars.append({calendar.value(QStringLiteral("url")).toString(),
                                      calendar.value(QStringLiteral("displayName")).toString()});
        }
        connection.calendar = details;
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
    if (!validVersionSixTopology(snapshot) || !validAccountSnapshot(snapshot)) return std::nullopt;
    return snapshot;
}

std::optional<AccountSnapshot> parseVersionSevenOrLater(const QJsonObject &root, int version)
{
    AccountSnapshot snapshot;
    for (const auto &value : root.value(QStringLiteral("accounts")).toArray()) {
        if (!value.isObject()) return std::nullopt;
        const auto object = value.toObject();
        if (!keys(object, {QStringLiteral("id"), QStringLiteral("providerId"), QStringLiteral("server"),
                           QStringLiteral("identity"), QStringLiteral("displayName"),
                           QStringLiteral("primaryGrantId"), QStringLiteral("lastCheckedUtc"),
                           QStringLiteral("removalPending"), QStringLiteral("emailVerified")})
            || !object.value(QStringLiteral("id")).isString()
            || !object.value(QStringLiteral("providerId")).isString()
            || !object.value(QStringLiteral("server")).isString()
            || !object.value(QStringLiteral("identity")).isString()
            || !object.value(QStringLiteral("displayName")).isString()
            || !object.value(QStringLiteral("primaryGrantId")).isString()
            || !object.value(QStringLiteral("removalPending")).isBool()
            || !object.value(QStringLiteral("emailVerified")).isBool()) return std::nullopt;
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
                           QStringLiteral("grantedScopes"), QStringLiteral("renewalPending"),
                           QStringLiteral("audiences"), QStringLiteral("roles")})
            || !object.value(QStringLiteral("id")).isString()
            || !object.value(QStringLiteral("accountId")).isString()
            || !object.value(QStringLiteral("authType")).isString()
            || !object.value(QStringLiteral("clientId")).isString()
            || !object.value(QStringLiteral("renewalPending")).isBool()) return std::nullopt;
        AuthorizationGrant grant;
        grant.id = object.value(QStringLiteral("id")).toString();
        grant.accountId = object.value(QStringLiteral("accountId")).toString();
        grant.authType = object.value(QStringLiteral("authType")).toString();
        grant.clientId = object.value(QStringLiteral("clientId")).toString();
        grant.renewalPending = object.value(QStringLiteral("renewalPending")).toBool();
        if (!parseCredential(object.value(QStringLiteral("credential")), grant.credential)
            || !parseStringList(object.value(QStringLiteral("grantedScopes")), grant.grantedScopes)
            || !parseStringList(object.value(QStringLiteral("audiences")), grant.audiences)
            || !parseStringList(object.value(QStringLiteral("roles")), grant.roles)) return std::nullopt;
        snapshot.grants.append(grant);
    }
    for (const auto &value : root.value(QStringLiteral("serviceConnections")).toArray()) {
        if (!value.isObject()) return std::nullopt;
        const auto object = value.toObject();
        if (!keys(object, {QStringLiteral("id"), QStringLiteral("accountId"), QStringLiteral("kind"),
                           QStringLiteral("adapter"), QStringLiteral("grantIds"),
                           QStringLiteral("lastCheckedUtc"), QStringLiteral("details")})
            || !object.value(QStringLiteral("id")).isString()
            || !object.value(QStringLiteral("accountId")).isString()
            || !object.value(QStringLiteral("kind")).isString()
            || !object.value(QStringLiteral("adapter")).isString()) return std::nullopt;
        ServiceConnection connection;
        connection.id = object.value(QStringLiteral("id")).toString();
        connection.accountId = object.value(QStringLiteral("accountId")).toString();
        connection.kind = object.value(QStringLiteral("kind")).toString();
        connection.adapter = object.value(QStringLiteral("adapter")).toString();
        if (!parseStringList(object.value(QStringLiteral("grantIds")), connection.grantIds)
            || !utcTimestamp(object.value(QStringLiteral("lastCheckedUtc")), connection.lastCheckedUtc))
            return std::nullopt;
        const bool versionNineFields = version >= 9;
        if (versionNineFields && connection.adapter == QStringLiteral("proton-mail-bridge")) {
            const auto detailsValue = object.value(QStringLiteral("details"));
            if (!detailsValue.isObject()) return std::nullopt;
            const auto details = detailsValue.toObject();
            if (!keys(details, {QStringLiteral("incoming"), QStringLiteral("outgoing"),
                                QStringLiteral("companion")})) return std::nullopt;
            EmailServiceDetails email;
            CompanionServiceDetails companion;
            if (!parseMailEndpoint(details.value(QStringLiteral("incoming")), email.incoming, true)
                || !parseMailEndpoint(details.value(QStringLiteral("outgoing")), email.outgoing, true)
                || !parseCompanionDetails(details.value(QStringLiteral("companion")), companion))
                return std::nullopt;
            connection.email = email;
            connection.companion = companion;
        } else if (versionNineFields && connection.adapter == QStringLiteral("proton-drive-cli")) {
            CompanionServiceDetails companion;
            if (!parseCompanionDetails(object.value(QStringLiteral("details")), companion))
                return std::nullopt;
            connection.companion = companion;
        } else if (version >= 10 && connection.adapter == QStringLiteral("rclone-icloud-drive")) {
            ExperimentalServiceDetails details;
            if (!parseExperimentalDetails(object.value(QStringLiteral("details")), details))
                return std::nullopt;
            connection.experimental = details;
        } else if (version >= 8 && connection.adapter != QStringLiteral("caldav")
            && connection.adapter != QStringLiteral("imap-smtp")
            && connection.adapter != QStringLiteral("webdav")) {
            RegisteredServiceDetails details;
            if (!parseRegisteredDetails(object.value(QStringLiteral("details")), details)) return std::nullopt;
            connection.registered = details;
        } else if (connection.kind == QStringLiteral("calendar")) {
            CalendarServiceDetails details;
            if (!parseCalendarDetails(object.value(QStringLiteral("details")), details)) return std::nullopt;
            connection.calendar = details;
        } else if (connection.kind == QStringLiteral("email")) {
            const auto detailsObject = object.value(QStringLiteral("details"));
            if (!detailsObject.isObject()) return std::nullopt;
            const auto details = detailsObject.toObject();
            if (!keys(details, {QStringLiteral("incoming"), QStringLiteral("outgoing")})) return std::nullopt;
            EmailServiceDetails parsed;
            if (!parseMailEndpoint(details.value(QStringLiteral("incoming")), parsed.incoming,
                                   versionNineFields)
                || !parseMailEndpoint(details.value(QStringLiteral("outgoing")), parsed.outgoing,
                                      versionNineFields))
                return std::nullopt;
            connection.email = parsed;
        } else if (connection.kind == QStringLiteral("files")) {
            FilesServiceDetails details;
            if (!parseFilesDetails(object.value(QStringLiteral("details")), details)) return std::nullopt;
            connection.files = details;
        } else {
            return std::nullopt;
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
    if (version >= 11) {
        for (const auto &value : root.value(QStringLiteral("emailConsumerBindings")).toArray()) {
            EmailConsumerBinding binding;
            if (!parseEmailConsumerBinding(value, binding)) return std::nullopt;
            snapshot.emailConsumerBindings.append(binding);
        }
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
    const auto parsed = Components::parseStrictJsonObject(bytes, {maximumCurrentBytes, 12});
    if (!parsed) return {StoreStatus::Invalid, {}};
    const auto &root = *parsed.value;
    if (!root.value(QStringLiteral("version")).isDouble()) return {StoreStatus::Invalid, {}};
    const double rawVersion = root.value(QStringLiteral("version")).toDouble();
    if (rawVersion > 11 && rawVersion == std::floor(rawVersion)) return {StoreStatus::Unsupported, {}};
    if (rawVersion < 1 || rawVersion > 11 || rawVersion != std::floor(rawVersion))
        return {StoreStatus::Invalid, {}};
    const int version = static_cast<int>(rawVersion);
    if (version < 6 && bytes.size() > maximumLegacyBytes) return {StoreStatus::Invalid, {}};
    if (version == 6 && bytes.size() > maximumVersionSixBytes) return {StoreStatus::Invalid, {}};
    const bool rootShape = version >= 11
        ? keys(root, {QStringLiteral("version"), QStringLiteral("accounts"), QStringLiteral("grants"),
                      QStringLiteral("serviceConnections"), QStringLiteral("consumerBindings"),
                      QStringLiteral("emailConsumerBindings"), QStringLiteral("cleanupRecords")})
        : version >= 6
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
    if (version >= 6) {
        if (!root.value(QStringLiteral("grants")).isArray()
            || !root.value(QStringLiteral("serviceConnections")).isArray()
            || !root.value(QStringLiteral("consumerBindings")).isArray()
            || (version >= 11 && !root.value(QStringLiteral("emailConsumerBindings")).isArray())
            || !root.value(QStringLiteral("cleanupRecords")).isArray()) return {StoreStatus::Invalid, {}};
        const auto snapshot = version == 6 ? parseVersionSix(root) : parseVersionSevenOrLater(root, version);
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

std::pair<StoreStatus, QByteArray> readRegistry(int directory, const char *name, qsizetype limit)
{
    const int fd = ::openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return {errno == ENOENT ? StoreStatus::Ready : StoreStatus::UnsafePath, {}};
    struct stat state {};
    if (::fstat(fd, &state) != 0 || !S_ISREG(state.st_mode) || state.st_uid != ::geteuid()
        || (state.st_mode & 0077) != 0 || state.st_nlink != 1) {
        ::close(fd); return {StoreStatus::UnsafePath, {}};
    }
    if (state.st_size < 0 || state.st_size > limit) {
        ::close(fd); return {StoreStatus::Invalid, {}};
    }
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd); return {StoreStatus::IoError, {}};
    }
    const auto bytes = file.read(limit + 1);
    if (file.error() != QFileDevice::NoError) return {StoreStatus::IoError, {}};
    if (bytes.isEmpty() || bytes.size() > limit) return {StoreStatus::Invalid, {}};
    return {StoreStatus::Ready, bytes};
}

constexpr qsizetype maximumDriveGrantsBytes = 32 * 1024;
constexpr qsizetype maximumNoteGrantsBytes = 32 * 1024;
constexpr qsizetype maximumContactsBytes = 8 * 1024 * 1024;

StoreResult readDirectory(int directory)
{
    const auto [status, bytes] = readRegistry(directory, "accounts.json", maximumCurrentBytes);
    if (status != StoreStatus::Ready || bytes.isEmpty()) return {status, {}};
    return parse(bytes);
}

StoreStatus writeRegistry(int directory, const QString &name, const QByteArray &bytes)
{
    QSaveFile file(QStringLiteral("/proc/self/fd/%1/%2").arg(directory).arg(name));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)
        || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.flush()) return StoreStatus::IoError;
    // QSaveFile can commit despite a sync error. Check the staged file before
    // replacing the registry so a failed write leaves the previous grants intact.
    if (::fsync(file.handle()) != 0 || !file.commit()) return StoreStatus::IoError;
    if (::fsync(directory) != 0) return StoreStatus::DurabilityUnknown;
    return StoreStatus::Ready;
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

QString canonicalMailAuthority(const StoredMailEndpoint &endpoint)
{
    MailConnection connection;
    if (endpoint.protocol == QStringLiteral("imap")) connection.protocol = MailProtocol::Imap;
    else if (endpoint.protocol == QStringLiteral("smtp")) connection.protocol = MailProtocol::Smtp;
    else return {};
    if (endpoint.transport == QStringLiteral("tls"))
        connection.security = MailTransportSecurity::ImplicitTls;
    else if (endpoint.transport == QStringLiteral("starttls"))
        connection.security = MailTransportSecurity::StartTlsRequired;
    else return {};
    connection.host = endpoint.host;
    connection.port = endpoint.port;
    connection.loginName = endpoint.loginName;
    return HyprShelld::Accounts::canonicalMailAuthority(connection);
}

bool validStoredMailEndpoint(const StoredMailEndpoint &endpoint, const QString &role)
{
    static const QRegularExpression fingerprint(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    if ((role == QStringLiteral("incoming") && endpoint.protocol != QStringLiteral("imap"))
        || (role == QStringLiteral("outgoing") && endpoint.protocol != QStringLiteral("smtp"))
        || (role != QStringLiteral("incoming") && role != QStringLiteral("outgoing"))
        || !QStringList{QStringLiteral("PLAIN"), QStringLiteral("LOGIN"),
                        QStringLiteral("PASSWORD")}.contains(endpoint.authentication)
        || !safeText(endpoint.loginName, 1024)
        || (!endpoint.certificateSha256.isEmpty()
            && !fingerprint.match(endpoint.certificateSha256).hasMatch())) return false;
    return !canonicalMailAuthority(endpoint).isEmpty();
}

bool validStoredWebDavEndpoint(const StoredWebDavEndpoint &endpoint)
{
    return HyprShelld::validWebDavRoot(QStringLiteral("webdav"), endpoint.server)
        && safeText(endpoint.loginName, 1024)
        && !endpoint.loginName.contains(u':');
}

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

bool validGoogleServiceScopes(const QStringList &scopes, const QString &kind)
{
    const QStringList identity{QStringLiteral("openid"), QStringLiteral("email")};
    if (kind == QStringLiteral("calendar"))
        return scopes == (identity + QStringList{QStringLiteral("https://www.googleapis.com/auth/calendar")});
    if (kind == QStringLiteral("email"))
        return scopes == (identity + QStringList{QStringLiteral("https://www.googleapis.com/auth/gmail.modify")});
    if (kind == QStringLiteral("files"))
        return scopes == (identity + QStringList{QStringLiteral("https://www.googleapis.com/auth/drive")});
    return false;
}

QStringList microsoftServiceScopes(const QString &kind)
{
    const QStringList identity{QStringLiteral("openid"), QStringLiteral("profile"), QStringLiteral("email")};
    if (kind == QStringLiteral("calendar"))
        return identity + QStringList{QStringLiteral("Calendars.ReadWrite")};
    if (kind == QStringLiteral("email"))
        return identity + QStringList{QStringLiteral("Mail.ReadWrite"), QStringLiteral("Mail.Send"),
                                      QStringLiteral("User.Read")};
    if (kind == QStringLiteral("files"))
        return identity + QStringList{QStringLiteral("Files.ReadWrite")};
    if (kind == QStringLiteral("contacts-readonly"))
        return identity + QStringList{QStringLiteral("Contacts.Read")};
    if (kind == QStringLiteral("contacts"))
        return identity + QStringList{QStringLiteral("Contacts.ReadWrite")};
    return {};
}

bool validMicrosoftServiceScopes(const QStringList &scopes, const QString &kind)
{
    auto expected = microsoftServiceScopes(kind);
    // Existing mail connections can still read mail. Only an interactive
    // authorization can add profile access for sender verification.
    if (kind == QStringLiteral("email") && !scopes.contains(QStringLiteral("User.Read")))
        expected.removeAll(QStringLiteral("User.Read"));
    return !expected.isEmpty() && scopes == expected;
}

bool validFastmailServiceScopes(const QStringList &scopes, const QString &kind)
{
    return kind == QStringLiteral("email")
        && scopes == QStringList{QStringLiteral("urn:ietf:params:jmap:core"),
                                 QStringLiteral("urn:ietf:params:jmap:mail"),
                                 QStringLiteral("urn:ietf:params:jmap:submission")};
}

bool validDropboxServiceScopes(const QStringList &scopes, const QString &kind)
{
    return kind == QStringLiteral("files")
        && scopes == QStringList{QStringLiteral("account_info.read"),
                                 QStringLiteral("files.metadata.read"),
                                 QStringLiteral("files.content.read"),
                                 QStringLiteral("files.content.write")};
}

bool validDropboxClientId(const QString &value)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9_-]{1,256}\\z"));
    return pattern.match(value).hasMatch();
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

ServiceConnection *findEmailConnection(AccountSnapshot &snapshot, const QString &accountId)
{
    for (auto &connection : snapshot.serviceConnections)
        if (connection.accountId == accountId && connection.kind == QStringLiteral("email")) return &connection;
    return nullptr;
}

const ServiceConnection *findEmailConnection(const AccountSnapshot &snapshot, const QString &accountId)
{
    for (const auto &connection : snapshot.serviceConnections)
        if (connection.accountId == accountId && connection.kind == QStringLiteral("email")) return &connection;
    return nullptr;
}

ServiceConnection *findFilesConnection(AccountSnapshot &snapshot, const QString &accountId)
{
    for (auto &connection : snapshot.serviceConnections)
        if (connection.accountId == accountId && connection.kind == QStringLiteral("files")) return &connection;
    return nullptr;
}

const ServiceConnection *findFilesConnection(const AccountSnapshot &snapshot, const QString &accountId)
{
    for (const auto &connection : snapshot.serviceConnections)
        if (connection.accountId == accountId && connection.kind == QStringLiteral("files")) return &connection;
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

EmailConsumerBinding *findEmailConsumerBinding(AccountSnapshot &snapshot, const QString &accountId)
{
    for (auto &binding : snapshot.emailConsumerBindings)
        if (binding.accountId == accountId) return &binding;
    return nullptr;
}

const EmailConsumerBinding *findEmailConsumerBinding(const AccountSnapshot &snapshot,
                                                     const QString &accountId)
{
    for (const auto &binding : snapshot.emailConsumerBindings)
        if (binding.accountId == accountId) return &binding;
    return nullptr;
}

bool calendarBindingAuthorized(const AccountSnapshot &snapshot, const CalendarSourceBinding &source)
{
    if (source.retained || !source.syncState.startsWith(QStringLiteral("active:"))) return false;
    const auto *account = findAccount(snapshot, source.accountId);
    const auto *connection = findCalendarConnection(snapshot, source.accountId);
    const auto *binding = findCalendarBinding(snapshot, source.accountId);
    if (!account || !connection || !connection->calendar || !binding || !binding->enabled || account->removalPending
        || binding->serviceConnectionId != connection->id || account->providerId != source.providerId
        || connection->calendar->principalUrl != source.principalUrl
        || connection->grantIds.size() != 1) return false;
    bool owned = false;
    for (const auto &candidate : binding->sources)
        if (candidate.sourceUid == source.sourceUid && candidate == source) owned = true;
    if (!owned) return false;
    const auto *grant = findGrant(snapshot, connection->grantIds.first());
    if (!grant || grant->accountId != account->id || grant->credential.generation != source.credentialGeneration)
        return false;
    for (const auto &calendar : connection->calendar->calendars)
        if (calendar.url == source.url) return true;
    return false;
}

std::optional<ResolvedAccount> resolveAccount(const AccountSnapshot &snapshot, const QString &accountId)
{
    const auto *account = findAccount(snapshot, accountId);
    if (!account) return std::nullopt;
    const auto *primary = findGrant(snapshot, account->primaryGrantId);
    const bool externalDrive = account->providerId == QStringLiteral("proton")
        && account->primaryGrantId.isEmpty();
    if ((!externalDrive && (!primary || primary->accountId != account->id))
        || (externalDrive && primary)) return std::nullopt;
    if (externalDrive) {
        const auto *drive = findFilesConnection(snapshot, accountId);
        if (!drive || drive->adapter != QStringLiteral("proton-drive-cli") || !drive->companion
            || !drive->grantIds.isEmpty() || drive->files || findCalendarConnection(snapshot, accountId)
            || findEmailConnection(snapshot, accountId)) return std::nullopt;
    }
    ResolvedAccount result;
    result.id = account->id;
    result.providerId = account->providerId;
    result.server = account->server;
    result.identity = account->identity;
    result.displayName = account->displayName;
    result.lastCheckedUtc = account->lastCheckedUtc;
    result.removalPending = account->removalPending;
    result.emailVerified = account->emailVerified;
    if (primary) {
        result.credentialGeneration = primary->credential.generation;
        result.clientId = primary->clientId;
        result.grantedScopes = primary->grantedScopes;
        result.renewalPending = primary->renewalPending;
    }
    if (const auto *connection = findCalendarConnection(snapshot, accountId)) {
        if (connection->registered) {
            result.registeredCalendar = connection->registered;
        } else {
            if (!connection->calendar || connection->grantIds.size() != 1) return std::nullopt;
            const auto *grant = findGrant(snapshot, connection->grantIds.first());
            if (!grant || grant->accountId != accountId) return std::nullopt;
            result.calendar = CalendarConnection{connection->calendar->server,
                connection->calendar->principalUrl, connection->calendar->calendarHomeUrl,
                connection->calendar->calendars, grant->credential.generation, connection->lastCheckedUtc};
        }
    }
    if (const auto *connection = findEmailConnection(snapshot, accountId)) {
        if (connection->companion) {
            if (connection->adapter != QStringLiteral("proton-mail-bridge") || !connection->email
                || connection->grantIds.size() != 1
                || !validCompanionDetails(*connection->companion, connection->adapter)) return std::nullopt;
            const auto *grant = findGrant(snapshot, connection->grantIds.first());
            if (!grant || grant->accountId != accountId) return std::nullopt;
            result.email = EmailConnection{
                {connection->email->incoming, grant->credential.generation},
                {connection->email->outgoing, grant->credential.generation}, connection->lastCheckedUtc};
            result.companionEmail = connection->companion;
        } else if (connection->registered) {
            result.registeredEmail = connection->registered;
        } else {
            if (!connection->email || (connection->grantIds.size() != 1 && connection->grantIds.size() != 2))
                return std::nullopt;
            const auto *incoming = findGrant(snapshot, connection->grantIds.first());
            const auto *outgoing = findGrant(snapshot, connection->grantIds.size() == 1
                ? connection->grantIds.first() : connection->grantIds.last());
            if (!incoming || !outgoing || incoming->accountId != accountId || outgoing->accountId != accountId)
                return std::nullopt;
            result.email = EmailConnection{
                {connection->email->incoming, incoming->credential.generation},
                {connection->email->outgoing, outgoing->credential.generation}, connection->lastCheckedUtc};
        }
    }
    if (const auto *connection = findFilesConnection(snapshot, accountId)) {
        if (connection->experimental) {
            if (account->providerId != QStringLiteral("icloud")
                || connection->kind != QStringLiteral("files")
                || connection->adapter != QStringLiteral("rclone-icloud-drive")
                || connection->grantIds.size() != 1 || connection->calendar
                || connection->email || connection->files || connection->registered
                || connection->companion
                || !validExperimentalDetails(*connection->experimental,
                                             connection->adapter)) return std::nullopt;
            const auto *grant = findGrant(snapshot, connection->grantIds.first());
            if (!grant || grant->accountId != accountId
                || grant->id == account->primaryGrantId
                || grant->authType != QStringLiteral("icloud-drive-session")
                || !grant->clientId.isEmpty() || !grant->grantedScopes.isEmpty()
                || grant->renewalPending || !grant->audiences.isEmpty()
                || grant->roles != QStringList{QStringLiteral("files")}) return std::nullopt;
            result.experimentalFiles = ExperimentalFilesConnection{
                *connection->experimental, grant->credential.generation,
                connection->lastCheckedUtc};
        } else if (connection->companion) {
            if (connection->adapter != QStringLiteral("proton-drive-cli")
                || !connection->grantIds.isEmpty() || connection->files
                || !validCompanionDetails(*connection->companion, connection->adapter)) return std::nullopt;
            result.companionFiles = connection->companion;
        } else if (connection->registered) {
            result.registeredFiles = connection->registered;
        } else {
            if (!connection->files || connection->grantIds.size() != 1) return std::nullopt;
            const auto *grant = findGrant(snapshot, connection->grantIds.first());
            if (!grant || grant->accountId != accountId) return std::nullopt;
            result.files = FilesConnection{*connection->files, grant->credential.generation,
                                           connection->lastCheckedUtc};
        }
    }
    if (const auto *binding = findCalendarBinding(snapshot, accountId)) {
        result.calendarSharing = binding->enabled;
        result.calendarSources = binding->sources;
    }
    if (const auto *binding = findEmailConsumerBinding(snapshot, accountId))
        result.emailConsumer = *binding;
    return result;
}

bool validAccountSnapshot(const AccountSnapshot &snapshot)
{
    // A v5 file can contain 32 live calendar accounts plus 256 retained
    // orphan-source owners. Migration keeps each owner isolated, so the
    // normalized binding limit must cover that complete legacy topology.
    if (snapshot.accounts.size() > 32 || snapshot.grants.size() > 160
        || snapshot.serviceConnections.size() > 96 || snapshot.consumerBindings.size() > 288
        || snapshot.emailConsumerBindings.size() > 32
        || snapshot.cleanupRecords.size() > 256) return false;

    QSet<QString> accountIds;
    for (const auto &account : snapshot.accounts) {
        const bool grantlessProton = account.providerId == QStringLiteral("proton")
            && account.primaryGrantId.isEmpty();
        if (!validAccountId(account.id) || (!grantlessProton && !validAccountId(account.primaryGrantId))
            || !safeText(account.providerId, 32)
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
            && grant.grantedScopes.isEmpty() && !grant.renewalPending
            && grant.audiences.isEmpty() && grant.roles.isEmpty();
        const bool google = grant.authType == QStringLiteral("google-oauth")
            && account->providerId == QStringLiteral("google") && validGoogleClientId(grant.clientId)
            && validGoogleScopes(grant.grantedScopes) && !grant.renewalPending
            && grant.audiences.isEmpty() && grant.roles.isEmpty();
        const bool microsoft = grant.authType == QStringLiteral("microsoft-oauth")
            && account->providerId == QStringLiteral("microsoft") && validMicrosoftClientId(grant.clientId)
            && validMicrosoftScopes(grant.grantedScopes) && !grant.renewalPending
            && grant.audiences.isEmpty() && grant.roles.isEmpty();
        const bool fastmail = grant.authType == QStringLiteral("fastmail-oauth")
            && account->providerId == QStringLiteral("fastmail") && validFastmailClientId(grant.clientId)
            && validFastmailScopes(grant.grantedScopes)
            && grant.audiences.isEmpty() && grant.roles.isEmpty();
        const bool caldav = grant.authType == QStringLiteral("caldav-password")
            && !calendarPreset(account->providerId).isEmpty() && grant.clientId.isEmpty()
            && grant.grantedScopes.isEmpty() && !grant.renewalPending
            && grant.audiences.isEmpty() && grant.roles.isEmpty();
        const bool mail = grant.authType == QStringLiteral("mail-password")
            && (mailProvider(account->providerId) || account->providerId == QStringLiteral("proton"))
            && grant.clientId.isEmpty() && grant.grantedScopes.isEmpty() && !grant.renewalPending
            && (grant.roles == QStringList{QStringLiteral("incoming")}
                || grant.roles == QStringList{QStringLiteral("outgoing")}
                || grant.roles == QStringList{QStringLiteral("incoming"), QStringLiteral("outgoing")})
            && grant.audiences.size() == grant.roles.size();
        const bool webdav = grant.authType == QStringLiteral("webdav-password")
            && filesProvider(account->providerId) && account->providerId != QStringLiteral("nextcloud")
            && grant.clientId.isEmpty()
            && grant.grantedScopes.isEmpty() && !grant.renewalPending
            && grant.roles == QStringList{QStringLiteral("files")} && grant.audiences.size() == 1
            && HyprShelld::validWebDavRoot(QStringLiteral("webdav"), grant.audiences.first());
        const bool registeredRole = grant.roles.size() == 1 &&
            QStringList{QStringLiteral("calendar"), QStringLiteral("email"),
                        QStringLiteral("files")}.contains(grant.roles.first());
        const QString role = registeredRole ? grant.roles.first() : QString();
        const bool googleService = registeredRole && grant.authType == QStringLiteral("google-service-oauth")
            && account->providerId == QStringLiteral("google") && validGoogleClientId(grant.clientId)
            && validGoogleServiceScopes(grant.grantedScopes, role) && !grant.renewalPending
            && grant.audiences == QStringList{QStringLiteral("https://www.googleapis.com")};
        const bool microsoftService = registeredRole && grant.authType == QStringLiteral("microsoft-service-oauth")
            && account->providerId == QStringLiteral("microsoft") && validMicrosoftClientId(grant.clientId)
            && validMicrosoftServiceScopes(grant.grantedScopes, role) && !grant.renewalPending
            && grant.audiences == QStringList{QStringLiteral("https://graph.microsoft.com")};
        const bool fastmailService = registeredRole && grant.authType == QStringLiteral("fastmail-service-oauth")
            && account->providerId == QStringLiteral("fastmail") && validFastmailClientId(grant.clientId)
            && validFastmailServiceScopes(grant.grantedScopes, role)
            && grant.audiences == QStringList{QStringLiteral("https://api.fastmail.com")};
        const bool dropboxService = registeredRole && grant.authType == QStringLiteral("dropbox-oauth")
            && account->providerId == QStringLiteral("dropbox") && validDropboxClientId(grant.clientId)
            && validDropboxServiceScopes(grant.grantedScopes, role) && !grant.renewalPending
            && grant.audiences == QStringList{QStringLiteral("https://api.dropboxapi.com")};
        const bool experimentalICloudDrive = grant.authType == QStringLiteral("icloud-drive-session")
            && account->providerId == QStringLiteral("icloud") && grant.clientId.isEmpty()
            && grant.grantedScopes.isEmpty() && !grant.renewalPending
            && grant.audiences.isEmpty()
            && grant.roles == QStringList{QStringLiteral("files")};
        if (mail) {
            for (qsizetype index = 0; index < grant.roles.size(); ++index)
                if (!canonicalMailAudienceForRole(grant.audiences[index], grant.roles[index])) return false;
        }
        if (!nextcloud && !google && !microsoft && !fastmail && !caldav && !mail && !webdav
            && !googleService && !microsoftService && !fastmailService && !dropboxService
            && !experimentalICloudDrive) return false;
        grantIds.insert(grant.id);
        liveCredentials.insert(credentialKey);
    }

    QSet<QString> identities;
    QSet<QString> referencedGrants;
    for (const auto &account : snapshot.accounts) {
        const auto *primary = findGrant(snapshot, account.primaryGrantId);
        qsizetype serviceCount = 0;
        for (const auto &connection : snapshot.serviceConnections)
            if (connection.accountId == account.id) ++serviceCount;
        if (!primary) {
            const auto *drive = findFilesConnection(snapshot, account.id);
            const QString identityKey = account.providerId + QStringLiteral("\nexternal-companion\n")
                + account.identity;
            if (!account.primaryGrantId.isEmpty() || account.providerId != QStringLiteral("proton")
                || !account.server.isEmpty() || account.emailVerified || !safeText(account.identity, 255)
                || account.identity.contains(u'@') || account.identity.contains(QStringLiteral("://"))
                || account.identity.contains(u'?') || account.identity.contains(u'#')
                || serviceCount != 1 || !drive || drive->adapter != QStringLiteral("proton-drive-cli")
                || !drive->companion || findCalendarConnection(snapshot, account.id)
                || findEmailConnection(snapshot, account.id) || identities.contains(identityKey)) return false;
            identities.insert(identityKey);
            continue;
        }
        if (primary->accountId != account.id) return false;
        const QString identityKey = account.providerId + u'\n' + account.server + u'\n'
            + primary->clientId + u'\n' + account.identity;
        const bool nextcloud = account.providerId == QStringLiteral("nextcloud")
            && primary->authType == QStringLiteral("nextcloud-login")
            && canonicalServer(account.server)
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
            && !calendarPreset(account.providerId).isEmpty()
            && safeText(account.identity, 4096) && !account.emailVerified;
        const bool mailOnly = primary->authType == QStringLiteral("mail-password")
            && mailProvider(account.providerId) && account.providerId != QStringLiteral("nextcloud")
            && account.server.isEmpty()
            && safeText(account.identity, 1024) && !account.emailVerified;
        const auto *emailConnection = findEmailConnection(snapshot, account.id);
        const bool protonMail = account.providerId == QStringLiteral("proton")
            && primary->authType == QStringLiteral("mail-password") && account.server.isEmpty()
            && safeText(account.identity, 1024) && !account.emailVerified && serviceCount == 1
            && emailConnection && emailConnection->adapter == QStringLiteral("proton-mail-bridge")
            && emailConnection->companion && !findCalendarConnection(snapshot, account.id)
            && !findFilesConnection(snapshot, account.id);
        const bool filesOnly = primary->authType == QStringLiteral("webdav-password")
            && filesProvider(account.providerId) && account.providerId != QStringLiteral("nextcloud")
            && account.server.isEmpty()
            && safeText(account.identity, 1024) && !account.emailVerified;
        const bool dropbox = account.providerId == QStringLiteral("dropbox")
            && primary->authType == QStringLiteral("dropbox-oauth")
            && account.server == QStringLiteral("https://api.dropboxapi.com")
            && validDropboxClientId(primary->clientId) && safeText(account.identity, 255)
            && !account.emailVerified;
        if ((!nextcloud && !google && !microsoft && !fastmail && !calendarOnly && !mailOnly
             && !protonMail && !filesOnly && !dropbox)
            || identities.contains(identityKey)) return false;
        identities.insert(identityKey);
        referencedGrants.insert(primary->id);
    }

    QSet<QString> connectionIds;
    QSet<QString> connectionKinds;
    QSet<QString> calendarIdentities;
    QSet<QString> driveCompanionSlots;
    qsizetype calendarConnectionCount = 0;
    auto sortedUnique = [](const QStringList &values) {
        for (qsizetype index = 1; index < values.size(); ++index)
            if (values[index - 1] >= values[index]) return false;
        return true;
    };
    auto validDavTokens = [&](const QStringList &values, bool methods) {
        if (values.size() > 32 || !sortedUnique(values)) return false;
        static const QRegularExpression compliance(QStringLiteral("\\A[!-~]{1,256}\\z"));
        static const QRegularExpression method(QStringLiteral("\\A[A-Z][A-Z0-9-]{0,31}\\z"));
        static const QSet<QString> supportedMethods{
            QStringLiteral("COPY"), QStringLiteral("DELETE"), QStringLiteral("GET"),
            QStringLiteral("HEAD"), QStringLiteral("LOCK"), QStringLiteral("MKCOL"),
            QStringLiteral("MOVE"), QStringLiteral("OPTIONS"), QStringLiteral("PROPFIND"),
            QStringLiteral("PROPPATCH"), QStringLiteral("PUT"), QStringLiteral("UNLOCK")};
        for (const auto &value : values) {
            if (value.contains(u',') || !(methods ? method : compliance).match(value).hasMatch()
                || (methods && !supportedMethods.contains(value))) return false;
        }
        return true;
    };
    for (const auto &connection : snapshot.serviceConnections) {
        const auto *account = findAccount(snapshot, connection.accountId);
        const QString connectionKey = connection.accountId + u'\n' + connection.kind;
        if (!validAccountId(connection.id) || connectionIds.contains(connection.id) || !account
            || connectionKinds.contains(connectionKey) || !connection.lastCheckedUtc.isValid()) return false;
        QSet<QString> connectionGrantIds;
        for (const auto &grantId : connection.grantIds) {
            const auto *grant = findGrant(snapshot, grantId);
            if (!validAccountId(grantId) || connectionGrantIds.contains(grantId)
                || !grant || grant->accountId != account->id) return false;
            connectionGrantIds.insert(grantId);
        }
        const auto *primary = findGrant(snapshot, account->primaryGrantId);
        if (connection.experimental) {
            if (account->providerId != QStringLiteral("icloud")
                || connection.kind != QStringLiteral("files")
                || connection.adapter != QStringLiteral("rclone-icloud-drive")
                || connection.grantIds.size() != 1 || connection.calendar
                || connection.email || connection.files || connection.registered
                || connection.companion
                || !validExperimentalDetails(*connection.experimental,
                                             connection.adapter)) return false;
            const auto *grant = findGrant(snapshot, connection.grantIds.first());
            if (!grant || grant->authType != QStringLiteral("icloud-drive-session")
                || grant->roles != QStringList{QStringLiteral("files")}
                || grant->id == account->primaryGrantId) return false;
            if (connection.experimental->retainedPasswordGeneration) {
                const QString credentialKey = account->id + u'/'
                    + *connection.experimental->retainedPasswordGeneration;
                if (liveCredentials.contains(credentialKey)) return false;
                liveCredentials.insert(credentialKey);
            }
            referencedGrants.insert(grant->id);
        } else if (connection.companion) {
            if (!validCompanionDetails(*connection.companion, connection.adapter)
                || connection.calendar || connection.files || connection.registered
                || connection.experimental) return false;
            if (connection.adapter == QStringLiteral("proton-mail-bridge")) {
                if (account->providerId != QStringLiteral("proton")
                    || connection.kind != QStringLiteral("email") || !connection.email || !primary
                    || connection.grantIds != QStringList{primary->id}
                    || primary->authType != QStringLiteral("mail-password")
                    || primary->roles != QStringList{QStringLiteral("incoming"), QStringLiteral("outgoing")}
                    || !validStoredMailEndpoint(connection.email->incoming, QStringLiteral("incoming"))
                    || !validStoredMailEndpoint(connection.email->outgoing, QStringLiteral("outgoing"))
                    || connection.email->incoming.host != QStringLiteral("127.0.0.1")
                    || connection.email->outgoing.host != QStringLiteral("127.0.0.1")
                    || connection.email->incoming.certificateSha256.isEmpty()
                    || connection.email->incoming.certificateSha256
                        != connection.email->outgoing.certificateSha256
                    || connection.email->incoming.loginName != connection.email->outgoing.loginName
                    || account->identity != connection.email->incoming.loginName
                    || connection.companion->resourceId != account->identity) return false;
                const QString incomingAudience = canonicalMailAuthority(connection.email->incoming);
                const QString outgoingAudience = canonicalMailAuthority(connection.email->outgoing);
                if (primary->audiences != QStringList{incomingAudience, outgoingAudience}) return false;
                referencedGrants.insert(primary->id);
            } else if (connection.adapter == QStringLiteral("proton-drive-cli")) {
                const QString slot = connection.adapter + u'\n' + connection.companion->sessionOwnerUid
                    + u'\n' + connection.companion->sessionSlot;
                if (account->providerId != QStringLiteral("proton")
                    || connection.kind != QStringLiteral("files") || connection.email || primary
                    || !account->primaryGrantId.isEmpty() || !connection.grantIds.isEmpty()
                    || connection.companion->resourceId != account->identity
                    || driveCompanionSlots.contains(slot)) return false;
                driveCompanionSlots.insert(slot);
            } else {
                return false;
            }
        } else if (!primary) {
            return false;
        } else if (connection.registered) {
            if (connection.calendar || connection.email || connection.files || connection.companion
                || connection.experimental || connection.grantIds.size() != 1
                || !validRegisteredDetails(*connection.registered, connection.kind)) return false;
            const auto *grant = findGrant(snapshot, connection.grantIds.first());
            if (!grant || grant->roles != QStringList{connection.kind}
                || grant->clientId != primary->clientId) return false;
            const bool google = account->providerId == QStringLiteral("google")
                && grant->authType == QStringLiteral("google-service-oauth")
                && ((connection.kind == QStringLiteral("calendar") && connection.adapter == QStringLiteral("google-calendar-api"))
                    || (connection.kind == QStringLiteral("email") && connection.adapter == QStringLiteral("gmail-api"))
                    || (connection.kind == QStringLiteral("files") && connection.adapter == QStringLiteral("google-drive-api")));
            const bool microsoft = account->providerId == QStringLiteral("microsoft")
                && grant->authType == QStringLiteral("microsoft-service-oauth")
                && ((connection.kind == QStringLiteral("calendar") && connection.adapter == QStringLiteral("microsoft-graph-calendar"))
                    || (connection.kind == QStringLiteral("email") && connection.adapter == QStringLiteral("microsoft-graph-mail"))
                    || (connection.kind == QStringLiteral("files") && connection.adapter == QStringLiteral("microsoft-graph-files")));
            const bool fastmail = account->providerId == QStringLiteral("fastmail")
                && grant->authType == QStringLiteral("fastmail-service-oauth")
                && connection.kind == QStringLiteral("email") && connection.adapter == QStringLiteral("fastmail-jmap-mail");
            const bool dropbox = account->providerId == QStringLiteral("dropbox")
                && grant->authType == QStringLiteral("dropbox-oauth")
                && connection.kind == QStringLiteral("files") && connection.adapter == QStringLiteral("dropbox-files-api")
                && account->primaryGrantId == grant->id;
            if (!google && !microsoft && !fastmail && !dropbox) return false;
            referencedGrants.insert(grant->id);
        } else if (connection.kind == QStringLiteral("calendar")) {
            ++calendarConnectionCount;
            if (connection.adapter != QStringLiteral("caldav") || connection.grantIds.size() != 1
                || !connection.calendar || connection.email || connection.files || connection.companion
                || connection.experimental) return false;
            const auto *grant = findGrant(snapshot, connection.grantIds.first());
            const QString preset = calendarPreset(account->providerId);
            const auto &details = *connection.calendar;
            const QString identityKey = details.server + u'\n' + details.principalUrl;
            if (!grant || grant->authType != QStringLiteral("caldav-password") || preset.isEmpty()
                || !validCalDavDiscovery(preset,
                    {details.server, details.principalUrl, details.calendarHomeUrl, details.calendars})
                || (account->providerId == QStringLiteral("nextcloud") && details.server != account->server)
                || (primary->authType == QStringLiteral("caldav-password")
                    && (account->server != details.server || account->identity != details.principalUrl
                        || account->primaryGrantId != grant->id))
                || (primary->authType != QStringLiteral("caldav-password")
                    && account->primaryGrantId == grant->id)
                || calendarIdentities.contains(identityKey)) return false;
            calendarIdentities.insert(identityKey);
            referencedGrants.insert(grant->id);
        } else if (connection.kind == QStringLiteral("email")) {
            if (connection.adapter != QStringLiteral("imap-smtp") || !connection.email
                || connection.calendar || connection.files || connection.companion
                || connection.experimental
                || !mailProvider(account->providerId)
                || (connection.grantIds.size() != 1 && connection.grantIds.size() != 2)
                || !validStoredMailEndpoint(connection.email->incoming, QStringLiteral("incoming"))
                || !validStoredMailEndpoint(connection.email->outgoing, QStringLiteral("outgoing"))
                || !connection.email->incoming.certificateSha256.isEmpty()
                || !connection.email->outgoing.certificateSha256.isEmpty())
                return false;
            if (const auto preset = mailProviderPreset(account->providerId);
                preset && (!matchesMailPreset(connection.email->incoming, preset->incoming)
                    || !matchesMailPreset(connection.email->outgoing, preset->outgoing))) return false;
            const QString incomingAudience = canonicalMailAuthority(connection.email->incoming);
            const QString outgoingAudience = canonicalMailAuthority(connection.email->outgoing);
            const auto *incomingGrant = findGrant(snapshot, connection.grantIds.first());
            const auto *outgoingGrant = findGrant(snapshot, connection.grantIds.size() == 1
                ? connection.grantIds.first() : connection.grantIds.last());
            if (!incomingGrant || !outgoingGrant
                || incomingGrant->authType != QStringLiteral("mail-password")
                || outgoingGrant->authType != QStringLiteral("mail-password")) return false;
            if (connection.grantIds.size() == 1) {
                if (incomingGrant->roles != QStringList{QStringLiteral("incoming"), QStringLiteral("outgoing")}
                    || incomingGrant->audiences != QStringList{incomingAudience, outgoingAudience}
                    || connection.email->incoming.loginName != connection.email->outgoing.loginName) return false;
            } else if (incomingGrant->roles != QStringList{QStringLiteral("incoming")}
                || incomingGrant->audiences != QStringList{incomingAudience}
                || outgoingGrant->roles != QStringList{QStringLiteral("outgoing")}
                || outgoingGrant->audiences != QStringList{outgoingAudience}) return false;
            if (primary->authType == QStringLiteral("mail-password")) {
                if (!connection.grantIds.contains(primary->id) || !account->server.isEmpty()) return false;
                const QString primaryLogin = primary->roles.first() == QStringLiteral("outgoing")
                    ? connection.email->outgoing.loginName : connection.email->incoming.loginName;
                if (account->identity != primaryLogin) return false;
            }
            for (const auto &grantId : connection.grantIds) referencedGrants.insert(grantId);
        } else if (connection.kind == QStringLiteral("files")) {
            if (connection.adapter != QStringLiteral("webdav") || connection.grantIds.size() != 1
                || !connection.files || connection.calendar || connection.email || connection.companion
                || connection.experimental
                || !filesProvider(account->providerId)
                || !validStoredWebDavEndpoint(connection.files->endpoint)
                || !HyprShelld::validWebDavRoot(filesPreset(account->providerId),
                                                connection.files->endpoint.server)
                || !safeText(connection.files->displayName, 256, true)
                || !validDavTokens(connection.files->davCompliance, false)
                || !validDavTokens(connection.files->methods, true)) return false;
            const auto *grant = findGrant(snapshot, connection.grantIds.first());
            const bool nextcloudPrimary = account->providerId == QStringLiteral("nextcloud") && grant
                && grant->id == account->primaryGrantId
                && grant->authType == QStringLiteral("nextcloud-login")
                && grant->roles.isEmpty() && grant->audiences.isEmpty()
                && HyprShelld::canonicalWebDavRoot(QStringLiteral("nextcloud"), account->server,
                    connection.files->endpoint.loginName) == connection.files->endpoint.server;
            const bool passwordGrant = grant && grant->authType == QStringLiteral("webdav-password")
                && grant->roles == QStringList{QStringLiteral("files")}
                && grant->audiences == QStringList{connection.files->endpoint.server};
            if (!nextcloudPrimary && !passwordGrant) return false;
            if (primary->authType == QStringLiteral("webdav-password")
                && (account->primaryGrantId != grant->id || !account->server.isEmpty()
                    || account->identity != connection.files->endpoint.loginName)) return false;
            referencedGrants.insert(grant->id);
        } else {
            return false;
        }
        connectionIds.insert(connection.id);
        connectionKinds.insert(connectionKey);
    }
    for (const auto &account : snapshot.accounts) {
        const auto *primary = findGrant(snapshot, account.primaryGrantId);
        if (primary && primary->authType == QStringLiteral("caldav-password")
            && !findCalendarConnection(snapshot, account.id)) return false;
        if (primary && primary->authType == QStringLiteral("mail-password")) {
            const auto *connection = findEmailConnection(snapshot, account.id);
            if (!connection || !connection->grantIds.contains(primary->id)) return false;
        }
        if (primary && primary->authType == QStringLiteral("webdav-password")) {
            const auto *connection = findFilesConnection(snapshot, account.id);
            if (!connection || !connection->grantIds.contains(primary->id)) return false;
        }
        if (primary && primary->authType == QStringLiteral("dropbox-oauth")) {
            const auto *connection = findFilesConnection(snapshot, account.id);
            if (!connection || !connection->registered || !connection->grantIds.contains(primary->id)) return false;
        }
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
                || !connection->calendar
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
                    || source.principalUrl != connection->calendar->principalUrl
                    || connection->grantIds.size() != 1)
                    return false;
                const auto *grant = findGrant(snapshot, connection->grantIds.first());
                bool resourceFound = false;
                for (const auto &calendar : connection->calendar->calendars)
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
    if (boundConnections.size() != calendarConnectionCount) return false;

    QSet<QString> emailProfileIds;
    QSet<QString> emailBindingAccounts;
    QSet<QString> emailBindingConnections;
    for (const auto &binding : snapshot.emailConsumerBindings) {
        const auto *account = findAccount(snapshot, binding.accountId);
        const auto *connection = findServiceConnection(snapshot, binding.serviceConnectionId);
        QStringList credentialGenerations;
        if (connection) {
            for (const auto &grantId : connection->grantIds) {
                const auto *grant = findGrant(snapshot, grantId);
                if (!grant) return false;
                credentialGenerations.append(grant->credential.generation);
            }
        }
        if (binding.version != 1 || !validAccountId(binding.profileId)
            || !validAccountId(binding.accountId)
            || !validAccountId(binding.serviceConnectionId)
            || !validAccountId(binding.bindingReceipt)
            || binding.generation == 0
            || binding.generation > std::numeric_limits<quint32>::max()
            || !QStringList{QStringLiteral("active"), QStringLiteral("paused"),
                            QStringLiteral("pausing"),
                            QStringLiteral("pause-unconfirmed"),
                            QStringLiteral("off-retained")}
                    .contains(binding.activationState)
            || (binding.backgroundEnabled && binding.activationState != QStringLiteral("active"))
            || !account || account->removalPending || !connection
            || connection->accountId != binding.accountId
            || connection->kind != QStringLiteral("email")
            || binding.adapterKind != connection->adapter
            || binding.credentialGenerations != credentialGenerations
            || binding.credentialGenerations.isEmpty()
            || !binding.allowedResourceIds.isEmpty()
            || !binding.sendingIdentityIds.isEmpty()
            || emailProfileIds.contains(binding.profileId)
            || emailBindingAccounts.contains(binding.accountId)
            || emailBindingConnections.contains(binding.serviceConnectionId)) return false;
        for (const auto &generation : binding.credentialGenerations)
            if (!validAccountId(generation)) return false;
        emailProfileIds.insert(binding.profileId);
        emailBindingAccounts.insert(binding.accountId);
        emailBindingConnections.insert(binding.serviceConnectionId);
    }

    QSet<QString> cleanupRefs;
    for (const auto &record : snapshot.cleanupRecords) {
        const QString key = record.credential.accountId + u'/' + record.credential.generation;
        const auto *account = findAccount(snapshot, record.credential.accountId);
        if (record.kind != QStringLiteral("vault-credential")
            || !validCredentialReference(record.credential) || !accountIds.contains(record.credential.accountId)
            || !account || account->primaryGrantId.isEmpty()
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
            {QStringLiteral("renewalPending"), grant.renewalPending},
            {QStringLiteral("audiences"), QJsonArray::fromStringList(grant.audiences)},
            {QStringLiteral("roles"), QJsonArray::fromStringList(grant.roles)}});
    }
    QJsonArray connections;
    for (const auto &connection : snapshot.serviceConnections) {
        QJsonObject details;
        auto endpointObject = [](const StoredMailEndpoint &endpoint) {
            return QJsonObject{{QStringLiteral("protocol"), endpoint.protocol},
                {QStringLiteral("host"), endpoint.host}, {QStringLiteral("port"), endpoint.port},
                {QStringLiteral("transport"), endpoint.transport},
                {QStringLiteral("authentication"), endpoint.authentication},
                {QStringLiteral("loginName"), endpoint.loginName},
                {QStringLiteral("certificateSha256"), endpoint.certificateSha256}};
        };
        if (connection.experimental) {
            details = {{QStringLiteral("adapterVersion"), connection.experimental->adapterVersion},
                {QStringLiteral("resourceId"), connection.experimental->resourceId},
                {QStringLiteral("displayName"), connection.experimental->displayName},
                {QStringLiteral("credentialOwner"), connection.experimental->credentialOwner},
                {QStringLiteral("accountBinding"), connection.experimental->accountBinding},
                {QStringLiteral("retentionMode"), connection.experimental->retentionMode},
                {QStringLiteral("authorizedOperations"),
                 QJsonArray::fromStringList(connection.experimental->authorizedOperations)},
                {QStringLiteral("retainedPasswordGeneration"),
                 connection.experimental->retainedPasswordGeneration
                    ? QJsonValue(*connection.experimental->retainedPasswordGeneration)
                    : QJsonValue(QJsonValue::Null)}};
        } else if (connection.companion) {
            const QJsonObject companion{{QStringLiteral("companionId"), connection.companion->companionId},
                {QStringLiteral("version"), connection.companion->version},
                {QStringLiteral("sessionOwnerUid"), connection.companion->sessionOwnerUid},
                {QStringLiteral("sessionSlot"), connection.companion->sessionSlot},
                {QStringLiteral("credentialOwner"), connection.companion->credentialOwner},
                {QStringLiteral("resourceId"), connection.companion->resourceId},
                {QStringLiteral("displayName"), connection.companion->displayName}};
            if (connection.adapter == QStringLiteral("proton-mail-bridge") && connection.email) {
                details = {{QStringLiteral("incoming"), endpointObject(connection.email->incoming)},
                           {QStringLiteral("outgoing"), endpointObject(connection.email->outgoing)},
                           {QStringLiteral("companion"), companion}};
            } else {
                details = companion;
            }
        } else if (connection.registered) {
            const auto quotaValue = [](const std::optional<quint64> &quota) {
                return quota ? QJsonValue(QString::number(*quota)) : QJsonValue(QJsonValue::Null);
            };
            details = {{QStringLiteral("resourceId"), connection.registered->resourceId},
                {QStringLiteral("displayName"), connection.registered->displayName},
                {QStringLiteral("authorizedOperations"), QJsonArray::fromStringList(connection.registered->authorizedOperations)},
                {QStringLiteral("quotaAvailable"), quotaValue(connection.registered->quotaAvailable)},
                {QStringLiteral("quotaUsed"), quotaValue(connection.registered->quotaUsed)}};
        } else if (connection.calendar) {
            QJsonArray calendars;
            for (const auto &calendar : connection.calendar->calendars)
                calendars.append(QJsonObject{{QStringLiteral("url"), calendar.url},
                                             {QStringLiteral("displayName"), calendar.displayName}});
            details = {{QStringLiteral("server"), connection.calendar->server},
                {QStringLiteral("principalUrl"), connection.calendar->principalUrl},
                {QStringLiteral("calendarHomeUrl"), connection.calendar->calendarHomeUrl},
                {QStringLiteral("calendars"), calendars}};
        } else if (connection.email) {
            details = {{QStringLiteral("incoming"), endpointObject(connection.email->incoming)},
                       {QStringLiteral("outgoing"), endpointObject(connection.email->outgoing)}};
        } else if (connection.files) {
            const auto quotaValue = [](const std::optional<quint64> &quota) {
                return quota ? QJsonValue(QString::number(*quota)) : QJsonValue(QJsonValue::Null);
            };
            details = {{QStringLiteral("endpoint"), QJsonObject{
                            {QStringLiteral("server"), connection.files->endpoint.server},
                            {QStringLiteral("loginName"), connection.files->endpoint.loginName}}},
                {QStringLiteral("displayName"), connection.files->displayName},
                {QStringLiteral("davCompliance"), QJsonArray::fromStringList(connection.files->davCompliance)},
                {QStringLiteral("methods"), QJsonArray::fromStringList(connection.files->methods)},
                {QStringLiteral("quotaAvailable"), quotaValue(connection.files->quotaAvailable)},
                {QStringLiteral("quotaUsed"), quotaValue(connection.files->quotaUsed)}};
        }
        connections.append(QJsonObject{{QStringLiteral("id"), connection.id},
            {QStringLiteral("accountId"), connection.accountId}, {QStringLiteral("kind"), connection.kind},
            {QStringLiteral("adapter"), connection.adapter},
            {QStringLiteral("grantIds"), QJsonArray::fromStringList(connection.grantIds)},
            {QStringLiteral("lastCheckedUtc"), connection.lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)},
            {QStringLiteral("details"), details}});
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
    QJsonArray emailBindings;
    for (const auto &binding : snapshot.emailConsumerBindings) {
        emailBindings.append(QJsonObject{
            {QStringLiteral("version"), binding.version},
            {QStringLiteral("profileId"), binding.profileId},
            {QStringLiteral("accountId"), binding.accountId},
            {QStringLiteral("serviceConnectionId"), binding.serviceConnectionId},
            {QStringLiteral("adapterKind"), binding.adapterKind},
            {QStringLiteral("credentialGenerations"),
             QJsonArray::fromStringList(binding.credentialGenerations)},
            {QStringLiteral("bindingReceipt"), binding.bindingReceipt},
            {QStringLiteral("generation"), QString::number(binding.generation)},
            {QStringLiteral("activationState"), binding.activationState},
            {QStringLiteral("backgroundEnabled"), binding.backgroundEnabled},
            {QStringLiteral("allowedResourceIds"),
             QJsonArray::fromStringList(binding.allowedResourceIds)},
            {QStringLiteral("sendingIdentityIds"),
             QJsonArray::fromStringList(binding.sendingIdentityIds)}});
    }
    QJsonArray cleanup;
    for (const auto &record : snapshot.cleanupRecords)
        cleanup.append(QJsonObject{{QStringLiteral("kind"), record.kind},
                                   {QStringLiteral("credential"), credentialObject(record.credential)}});
    const QByteArray bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 11},
        {QStringLiteral("accounts"), accounts}, {QStringLiteral("grants"), grants},
        {QStringLiteral("serviceConnections"), connections},
        {QStringLiteral("consumerBindings"), bindings},
        {QStringLiteral("emailConsumerBindings"), emailBindings},
        {QStringLiteral("cleanupRecords"), cleanup}}).toJson(QJsonDocument::Compact);
    if (bytes.size() > maximumCurrentBytes) return StoreStatus::Invalid;
    return writeRegistry(directory.fd, QStringLiteral("accounts.json"), bytes);
}

std::pair<StoreStatus, QByteArray> AccountStore::loadContacts() const
{
    Directory directory;
    openDirectory(path_, false, directory);
    if (directory.status != StoreStatus::Ready || directory.absent) return {directory.status, {}};
    return readRegistry(directory.fd, "contacts.json", maximumContactsBytes);
}

StoreStatus AccountStore::saveContacts(const QByteArray &bytes) const
{
    if (bytes.isEmpty() || bytes.size() > maximumContactsBytes) return StoreStatus::Invalid;
    Directory directory;
    openDirectory(path_, true, directory);
    if (directory.status != StoreStatus::Ready) return directory.status;
    const auto status = readRegistry(directory.fd, "contacts.json", maximumContactsBytes).first;
    if (status != StoreStatus::Ready) return status;
    return writeRegistry(directory.fd, QStringLiteral("contacts.json"), bytes);
}

std::pair<StoreStatus, QByteArray> AccountStore::loadDriveGrants() const
{
    Directory directory;
    openDirectory(path_, false, directory);
    if (directory.status != StoreStatus::Ready || directory.absent) return {directory.status, {}};
    return readRegistry(directory.fd, "drives.json", maximumDriveGrantsBytes);
}

StoreStatus AccountStore::saveDriveGrants(const QByteArray &bytes) const
{
    if (bytes.isEmpty() || bytes.size() > maximumDriveGrantsBytes) return StoreStatus::Invalid;
    Directory directory;
    openDirectory(path_, true, directory);
    if (directory.status != StoreStatus::Ready) return directory.status;
    const auto status = readRegistry(directory.fd, "drives.json", maximumDriveGrantsBytes).first;
    if (status != StoreStatus::Ready) return status;
    return writeRegistry(directory.fd, QStringLiteral("drives.json"), bytes);
}

std::pair<StoreStatus, QByteArray> AccountStore::loadNoteGrants() const
{
    Directory directory;
    openDirectory(path_, false, directory);
    if (directory.status != StoreStatus::Ready || directory.absent) return {directory.status, {}};
    return readRegistry(directory.fd, "notes.json", maximumNoteGrantsBytes);
}

StoreStatus AccountStore::saveNoteGrants(const QByteArray &bytes) const
{
    if (bytes.isEmpty() || bytes.size() > maximumNoteGrantsBytes) return StoreStatus::Invalid;
    Directory directory;
    openDirectory(path_, true, directory);
    if (directory.status != StoreStatus::Ready) return directory.status;
    const auto status = readRegistry(directory.fd, "notes.json", maximumNoteGrantsBytes).first;
    if (status != StoreStatus::Ready) return status;
    return writeRegistry(directory.fd, QStringLiteral("notes.json"), bytes);
}
} // namespace HyprShelld::Accounts
