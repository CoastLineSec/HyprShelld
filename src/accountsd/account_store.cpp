#include "account_store.h"
#include "component/strict_json.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <QUrl>
#include <QRegularExpression>
#include <cerrno>
#include <cmath>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Accounts {
namespace {
constexpr qsizetype maximumBytes = 256 * 1024;

struct Directory {
    int fd = -1;
    StoreStatus status = StoreStatus::UnsafePath;
    bool absent = false;
    ~Directory() { if (fd >= 0) ::close(fd); }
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

StoreResult parse(const QByteArray &bytes)
{
    const auto parsed = Components::parseStrictJsonObject(bytes, {maximumBytes, 8});
    if (!parsed) return {StoreStatus::Invalid, {}};
    const auto &root = *parsed.value;
    if (!root.value(QStringLiteral("version")).isDouble()) return {StoreStatus::Invalid, {}};
    const double version = root.value(QStringLiteral("version")).toDouble();
    if (version > 5 && version == std::floor(version)) return {StoreStatus::Unsupported, {}};
    if ((version < 1 || version > 5 || version != std::floor(version))
        || !(version == 5 ? keys(root, {"version", "accounts", "pendingCleanup", "calendarSources"})
                         : keys(root, {"version", "accounts", "pendingCleanup"}))
        || !root.value(QStringLiteral("accounts")).isArray()
        || !root.value(QStringLiteral("pendingCleanup")).isArray()) return {StoreStatus::Invalid, {}};
    AccountSnapshot snapshot;
    for (const auto &value : root.value(QStringLiteral("accounts")).toArray()) {
        if (!value.isObject()) return {StoreStatus::Invalid, {}};
        auto object = value.toObject();
        QString clientId;
        QStringList scopes;
        bool emailVerified = false;
        bool renewalPending = false;
        bool calendarSharing = false;
        if (version >= 5) {
            if (!object.value("calendarSharing").isBool()) return {StoreStatus::Invalid, {}};
            calendarSharing = object.take("calendarSharing").toBool();
        }
        std::optional<CalendarConnection> calendar;
        if (version >= 4) {
            const auto value = object.take("calendar");
            if (!value.isNull()) {
                if (!value.isObject()) return {StoreStatus::Invalid, {}};
                const auto connection = value.toObject();
                if (!keys(connection, {"server", "principalUrl", "calendarHomeUrl", "calendars",
                                       "credentialGeneration", "lastCheckedUtc"})
                    || !connection.value("calendars").isArray()) return {StoreStatus::Invalid, {}};
                for (auto it = connection.begin(); it != connection.end(); ++it)
                    if (it.key() != "calendars" && !it->isString()) return {StoreStatus::Invalid, {}};
                CalendarConnection parsedCalendar;
                parsedCalendar.server = connection.value("server").toString();
                parsedCalendar.principalUrl = connection.value("principalUrl").toString();
                parsedCalendar.calendarHomeUrl = connection.value("calendarHomeUrl").toString();
                parsedCalendar.credentialGeneration = connection.value("credentialGeneration").toString();
                const auto timestamp = connection.value("lastCheckedUtc").toString();
                parsedCalendar.lastCheckedUtc = QDateTime::fromString(timestamp, Qt::ISODateWithMs);
                if (!timestamp.endsWith(u'Z') || parsedCalendar.lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs) != timestamp)
                    return {StoreStatus::Invalid, {}};
                for (const auto &entry : connection.value("calendars").toArray()) {
                    if (!entry.isObject()) return {StoreStatus::Invalid, {}};
                    const auto item = entry.toObject();
                    if (!keys(item, {"url", "displayName"}) || !item.value("url").isString()
                        || !item.value("displayName").isString()) return {StoreStatus::Invalid, {}};
                    parsedCalendar.calendars.append({item.value("url").toString(), item.value("displayName").toString()});
                }
                calendar = parsedCalendar;
            }
        }
        if (version >= 3) {
            if (!object.value("renewalPending").isBool()) return {StoreStatus::Invalid, {}};
            renewalPending = object.take("renewalPending").toBool();
        }
        if (version >= 2) {
            if (!object.value("clientId").isString() || !object.value("grantedScopes").isArray()
                || !object.value("emailVerified").isBool()) return {StoreStatus::Invalid, {}};
            clientId = object.take("clientId").toString();
            for (const auto &scope : object.take("grantedScopes").toArray()) {
                if (!scope.isString()) return {StoreStatus::Invalid, {}};
                scopes.append(scope.toString());
            }
            emailVerified = object.take("emailVerified").toBool();
        } else if (object.value("providerId") != "nextcloud") return {StoreStatus::Invalid, {}};
        if (!keys(object, {QStringLiteral("id"), QStringLiteral("providerId"), QStringLiteral("server"),
                           QStringLiteral("identity"), QStringLiteral("displayName"),
                           QStringLiteral("credentialGeneration"), QStringLiteral("lastCheckedUtc"),
                           QStringLiteral("removalPending")})) return {StoreStatus::Invalid, {}};
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (it.key() == QStringLiteral("removalPending") ? !it->isBool() : !it->isString())
                return {StoreStatus::Invalid, {}};
        }
        const auto timeString = object.value(QStringLiteral("lastCheckedUtc")).toString();
        const auto checked = QDateTime::fromString(timeString, Qt::ISODateWithMs);
        if (!timeString.endsWith(u'Z') || checked.toUTC().toString(Qt::ISODateWithMs) != timeString)
            return {StoreStatus::Invalid, {}};
        snapshot.accounts.append({object.value(QStringLiteral("id")).toString(),
            object.value(QStringLiteral("providerId")).toString(), object.value(QStringLiteral("server")).toString(),
            object.value(QStringLiteral("identity")).toString(), object.value(QStringLiteral("displayName")).toString(),
            object.value(QStringLiteral("credentialGeneration")).toString(), checked,
            object.value(QStringLiteral("removalPending")).toBool(), clientId, scopes, emailVerified, renewalPending, calendar,
            calendarSharing});
    }
    for (const auto &value : root.value(QStringLiteral("pendingCleanup")).toArray()) {
        if (!value.isObject()) return {StoreStatus::Invalid, {}};
        const auto object = value.toObject();
        if (!keys(object, {QStringLiteral("accountId"), QStringLiteral("generation")})
            || !object.value(QStringLiteral("accountId")).isString()
            || !object.value(QStringLiteral("generation")).isString()) return {StoreStatus::Invalid, {}};
        snapshot.pendingCleanup.append({object.value(QStringLiteral("accountId")).toString(),
                                        object.value(QStringLiteral("generation")).toString()});
    }
    if (version >= 5) {
        if (!root.value("calendarSources").isArray()) return {StoreStatus::Invalid, {}};
        for (const auto &value : root.value("calendarSources").toArray()) {
            if (!value.isObject()) return {StoreStatus::Invalid, {}};
            const auto source = value.toObject();
            if (!keys(source, {"sourceUid", "accountId", "providerId", "accountName", "displayName", "url", "loginName",
                               "principalUrl", "credentialGeneration", "syncState", "retained", "published"}))
                return {StoreStatus::Invalid, {}};
            for (auto it = source.begin(); it != source.end(); ++it)
                if ((it.key() == "retained" || it.key() == "published") ? !it->isBool() : !it->isString())
                    return {StoreStatus::Invalid, {}};
            snapshot.calendarSources.append({source["sourceUid"].toString(), source["accountId"].toString(),
                source["providerId"].toString(), source["accountName"].toString(), source["displayName"].toString(),
                source["url"].toString(), source["loginName"].toString(), source["principalUrl"].toString(),
                source["credentialGeneration"].toString(), source["syncState"].toString(), source["retained"].toBool(),
                source["published"].toBool()});
        }
    }
    if (!validAccountSnapshot(snapshot)) return {StoreStatus::Invalid, {}};
    return {StoreStatus::Ready, snapshot};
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
    if (state.st_size < 0 || state.st_size > maximumBytes) {
        ::close(fd); return {StoreStatus::Invalid, {}};
    }
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd); return {StoreStatus::IoError, {}};
    }
    const auto bytes = file.read(maximumBytes + 1);
    if (file.error() != QFileDevice::NoError) return {StoreStatus::IoError, {}};
    return parse(bytes);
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
    return (value.startsWith("active:") && validAccountId(value.mid(7)))
        || (value.startsWith("paused:") && validAccountId(value.mid(7)));
}

bool calendarBindingAuthorized(const AccountSnapshot &snapshot, const CalendarSourceBinding &binding)
{
    if (binding.retained || !binding.syncState.startsWith("active:")) return false;
    for (const auto &account : snapshot.accounts) {
        if (account.id != binding.accountId) continue;
        if (!account.calendarSharing || account.removalPending || !account.calendar
            || account.providerId != binding.providerId || account.calendar->principalUrl != binding.principalUrl
            || account.calendar->credentialGeneration != binding.credentialGeneration) return false;
        for (const auto &calendar : account.calendar->calendars)
            if (calendar.url == binding.url) return true;
    }
    return false;
}

bool validGoogleClientId(const QString &value)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9_-]{1,220}\\.apps\\.googleusercontent\\.com\\z"));
    return pattern.match(value).hasMatch();
}

bool validGoogleScopes(const QStringList &scopes)
{
    // Provider aliases are normalized before persistence. No content grants.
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
    // Access-token grants are normalized; offline_access controls refresh-token
    // issuance, not access to an additional resource.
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

bool validAccountSnapshot(const AccountSnapshot &snapshot)
{
    if (snapshot.accounts.size() > 32 || snapshot.pendingCleanup.size() > 128 || snapshot.calendarSources.size() > 256) return false;
    QSet<QString> ids;
    QSet<QString> identities;
    QSet<QString> calendarIdentities;
    for (const auto &account : snapshot.accounts) {
        const QString identityKey = account.providerId + u'\n' + account.server + u'\n'
            + account.clientId + u'\n' + account.identity;
        const bool nextcloud = account.providerId == "nextcloud" && canonicalServer(account.server)
            && account.clientId.isEmpty() && account.grantedScopes.isEmpty() && !account.emailVerified;
        const bool google = account.providerId == "google" && account.server == "https://accounts.google.com"
            && validGoogleClientId(account.clientId) && validGoogleScopes(account.grantedScopes)
            && safeText(account.identity, 255);
        const bool microsoft = account.providerId == "microsoft" && validMicrosoftIssuer(account.server)
            && validMicrosoftClientId(account.clientId) && validMicrosoftScopes(account.grantedScopes)
            && safeText(account.identity, 255) && !account.emailVerified;
        const bool fastmail = account.providerId == "fastmail" && account.server == "https://api.fastmail.com"
            && validFastmailClientId(account.clientId) && validFastmailScopes(account.grantedScopes)
            && validFastmailIdentity(account.identity) && !account.emailVerified;
        const bool calendarOnly = (account.providerId == "icloud" || account.providerId == "yahoo"
                || account.providerId == "caldav" || account.providerId == "fastmail")
            && account.calendar && account.clientId.isEmpty() && account.grantedScopes.isEmpty()
            && !account.emailVerified && !account.renewalPending
            && account.server == account.calendar->server && account.identity == account.calendar->principalUrl
            && account.credentialGeneration == account.calendar->credentialGeneration;
        if (!validAccountId(account.id) || !validAccountId(account.credentialGeneration)
            || (!nextcloud && !google && !microsoft && !fastmail && !calendarOnly)
            || (account.renewalPending && !fastmail)
            || !safeText(account.identity, calendarOnly ? 4096 : 1024) || !safeText(account.displayName, 256, true)
            || !account.lastCheckedUtc.isValid() || ids.contains(account.id) || identities.contains(identityKey))
            return false;
        if (account.calendar) {
            const auto &calendar = *account.calendar;
            const auto calendarKey = calendar.server + u'\n' + calendar.principalUrl;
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
        const QUrl url(source.url, QUrl::StrictMode);
        const QUrl principal(source.principalUrl, QUrl::StrictMode);
        const QString resource = source.accountId + u'\n' + source.url;
        if (!validAccountId(source.sourceUid) || sourceUids.contains(source.sourceUid)
            || !validAccountId(source.accountId) || !validAccountId(source.credentialGeneration)
            || !validCalendarSyncState(source.syncState)
            || !QStringList{"nextcloud", "icloud", "yahoo", "fastmail", "caldav"}.contains(source.providerId)
            || !safeText(source.accountName, 256, true) || !safeText(source.displayName, 256, true)
            || !safeText(source.loginName, 1024) || source.loginName.contains(u':')
            || !safeText(source.url, 4096) || !safeText(source.principalUrl, 4096)
            || !url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty()
            || url.hasQuery() || url.hasFragment() || url.port() == 0
            || url.adjusted(QUrl::NormalizePathSegments).toString(QUrl::FullyEncoded) != source.url
            || !principal.isValid() || principal.scheme() != "https" || principal.host().isEmpty()
            || !principal.userInfo().isEmpty() || principal.hasQuery() || principal.hasFragment()
            || (source.retained && !source.syncState.startsWith("paused:"))
            || (!source.retained && !ids.contains(source.accountId)) || sourceResources.contains(resource)) return false;
        if (source.syncState.startsWith("active:") && !calendarBindingAuthorized(snapshot, source)) return false;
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
        const auto key = reference.accountId + u'/' + reference.generation;
        if (!validCredentialReference(reference) || refs.contains(key) || !ids.contains(reference.accountId)) return false;
        for (const auto &account : snapshot.accounts) {
            if (account.id == reference.accountId && (account.credentialGeneration == reference.generation
                || (account.calendar && account.calendar->credentialGeneration == reference.generation))) return false;
        }
        refs.insert(key);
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
        QJsonValue calendar = QJsonValue::Null;
        if (account.calendar) {
            const auto &connection = *account.calendar;
            QJsonArray calendars;
            for (const auto &entry : connection.calendars)
                calendars.append(QJsonObject{{"url", entry.url}, {"displayName", entry.displayName}});
            calendar = QJsonObject{{"server", connection.server}, {"principalUrl", connection.principalUrl},
                {"calendarHomeUrl", connection.calendarHomeUrl}, {"calendars", calendars},
                {"credentialGeneration", connection.credentialGeneration},
                {"lastCheckedUtc", connection.lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)}};
        }
        accounts.append(QJsonObject{{QStringLiteral("id"), account.id},
            {QStringLiteral("providerId"), account.providerId}, {QStringLiteral("server"), account.server},
            {QStringLiteral("identity"), account.identity}, {QStringLiteral("displayName"), account.displayName},
            {QStringLiteral("credentialGeneration"), account.credentialGeneration},
            {QStringLiteral("lastCheckedUtc"), account.lastCheckedUtc.toUTC().toString(Qt::ISODateWithMs)},
            {QStringLiteral("removalPending"), account.removalPending},
            {QStringLiteral("clientId"), account.clientId},
            {QStringLiteral("grantedScopes"), QJsonArray::fromStringList(account.grantedScopes)},
            {QStringLiteral("emailVerified"), account.emailVerified},
            {QStringLiteral("renewalPending"), account.renewalPending}, {QStringLiteral("calendar"), calendar},
            {QStringLiteral("calendarSharing"), account.calendarSharing}});
    }
    QJsonArray cleanup;
    for (const auto &reference : snapshot.pendingCleanup) cleanup.append(QJsonObject{
        {QStringLiteral("accountId"), reference.accountId}, {QStringLiteral("generation"), reference.generation}});
    QJsonArray sources;
    for (const auto &source : snapshot.calendarSources) sources.append(QJsonObject{
        {"sourceUid", source.sourceUid}, {"accountId", source.accountId}, {"providerId", source.providerId},
        {"accountName", source.accountName}, {"displayName", source.displayName}, {"url", source.url},
        {"loginName", source.loginName}, {"principalUrl", source.principalUrl},
        {"credentialGeneration", source.credentialGeneration}, {"syncState", source.syncState},
        {"retained", source.retained}, {"published", source.published}});
    const QByteArray bytes = QJsonDocument(QJsonObject{{QStringLiteral("version"), 5},
        {QStringLiteral("accounts"), accounts}, {QStringLiteral("pendingCleanup"), cleanup},
        {QStringLiteral("calendarSources"), sources}}).toJson(QJsonDocument::Compact);
    if (bytes.size() > maximumBytes) return StoreStatus::Invalid;
    // Pin replacement to the validated directory descriptor, including rename.
    QSaveFile file(QStringLiteral("/proc/self/fd/%1/accounts.json").arg(directory.fd));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)
        || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.commit()) return StoreStatus::IoError;
    if (::fsync(directory.fd) != 0) return StoreStatus::DurabilityUnknown;
    return StoreStatus::Ready;
}
} // namespace HyprShelld::Accounts
