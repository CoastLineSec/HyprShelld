#include "accounts_client.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

namespace HyprShelld {
namespace {
const QString name = QStringLiteral("org.hyprshelld.Accounts1");
const QString path = QStringLiteral("/org/hyprshelld/Accounts1");
// The normalized account registry is capped at 512 KiB. Accounts1 projects its
// variable-sized values at most once, then adds bounded state for at most 32
// accounts and 256 sources. A second registry-sized budget is a conservative
// typed-projection allowance while keeping untrusted D-Bus input finite before
// JSON parsing.
constexpr qsizetype maximumNormalizedRegistryBytes = 512 * 1024;
constexpr qsizetype maximumTypedProjectionOverheadBytes = 512 * 1024;
constexpr qsizetype maximumSnapshotBytes = maximumNormalizedRegistryBytes + maximumTypedProjectionOverheadBytes;
QDBusMessage request(const QString &owner, const QString &method, const QVariantList &arguments = {}) {
    auto message = QDBusMessage::createMethodCall(owner.isEmpty() ? name : owner, path, name, method);
    message.setArguments(arguments);
    return message;
}
bool safeText(const QJsonValue &value, int maximum, bool empty = false) {
    if (!value.isString() || !value.toString().isValidUtf16() || value.toString().size() > maximum || (!empty && value.toString().isEmpty())) return false;
    for (const auto ch : value.toString())
        if (ch.isNull() || ch.category() == QChar::Other_Control || ch.category() == QChar::Other_Format || ch.category() == QChar::Separator_Line
            || ch.category() == QChar::Separator_Paragraph) return false;
    return true;
}
bool safeHttps(const QString &text, bool queryAllowed) {
    const QUrl url(text, QUrl::StrictMode);
    return text.size() <= 8192 && url.isValid() && url.scheme() == "https" && !url.host().isEmpty()
        && url.userInfo().isEmpty() && !url.hasFragment() && (queryAllowed || !url.hasQuery());
}
bool microsoftIssuer(const QString &text) {
    static const QRegularExpression pattern(QStringLiteral(
        "\\Ahttps://login\\.microsoftonline\\.com/([0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})/v2\\.0\\z"));
    const auto match = pattern.match(text);
    return match.hasMatch() && !QUuid(match.captured(1)).isNull();
}
bool fastmailIdentity(const QString &text) {
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9_-]{1,255}\\z"));
    return pattern.match(text).hasMatch();
}
bool canonicalUuid(const QString &text) {
    const QUuid id(text);
    return !id.isNull() && id.toString(QUuid::WithoutBraces) == text;
}
bool sourceSharingStatus(const QString &value) {
    return QStringList{"off", "starting", "active", "pausing", "paused", "pause-unconfirmed",
        "backend-unavailable", "vault-locked", "reconnect-required", "offline", "binding-changed"}.contains(value);
}
bool accountSharingStatus(const QString &value) {
    return value == "unavailable" || sourceSharingStatus(value);
}
bool memberOf(const QJsonValue &value, const QStringList &allowed) {
    return value.isString() && allowed.contains(value.toString());
}
bool serviceProjection(const QJsonValue &value, QVariantMap &result) {
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    if (!memberOf(object.value("providerCapability"), {"available", "conditional", "not-offered", "unknown"})
        || !memberOf(object.value("implementation"), {"implemented", "experimental", "not-implemented"})
        || !memberOf(object.value("readiness"), {"ready", "registration-unavailable", "dependency-unavailable", "policy-blocked", "not-applicable"})
        || !memberOf(object.value("authorization"), {"authorized", "not-authorized", "reconnect-required", "removal-pending", "not-applicable", "unknown"})
        || !memberOf(object.value("validation"), {"not-checked", "valid", "offline", "blocked", "failed", "unknown"})
        || !safeText(object.value("lastValidated"), 64, true)
        || (!object.value("lastValidated").toString().isEmpty()
            && !QDateTime::fromString(object.value("lastValidated").toString(), Qt::ISODateWithMs).isValid())
        || !memberOf(object.value("connectionErrorCode"), {"", "offline", "vault-locked",
            "reconnect-required", "storage-error"})
        || !object.value("consumerEnabled").isBool()
        || !memberOf(object.value("consumerState"), {"off", "starting", "active", "pausing", "paused", "pause-unconfirmed",
            "offline", "backend-unavailable", "vault-locked", "binding-changed", "reconnect-required", "unavailable", "error"})
        || !memberOf(object.value("syncHealth"), {"not-running", "unknown", "healthy", "offline", "blocked", "degraded"})
        || !memberOf(object.value("consumerErrorCode"), {"", "offline", "backend-unavailable",
            "vault-locked", "binding-changed", "reconnect-required", "pause-unconfirmed",
            "storage-error"})) return false;
    for (const auto &key : {"providerCapability", "implementation", "readiness", "authorization", "validation",
             "lastValidated", "connectionErrorCode", "consumerEnabled", "consumerState", "syncHealth", "consumerErrorCode"})
        result.insert(QString::fromLatin1(key), object.value(QLatin1String(key)).toVariant());
    return true;
}
QVariantMap unavailableLegacyService() {
    return {{"providerCapability", "unknown"}, {"implementation", "not-implemented"}, {"readiness", "not-applicable"},
        {"authorization", "not-applicable"}, {"validation", "not-checked"}, {"lastValidated", ""},
        {"connectionErrorCode", ""}, {"consumerEnabled", false}, {"consumerState", "unavailable"},
        {"syncHealth", "not-running"}, {"consumerErrorCode", ""}};
}
QVariantMap legacyServices(const QVariantMap &account, bool caldavAvailable, bool calendarSharingAvailable) {
    auto calendar = unavailableLegacyService();
    const auto provider = account.value("provider").toString();
    const bool implementationAvailable = QStringList{"nextcloud", "fastmail", "icloud", "yahoo", "caldav"}.contains(provider);
    const auto connection = account.value("calendar").toMap();
    const auto connectionState = account.value("calendarStatus").toString();
    const auto sharing = account.value("calendarSharing").toMap();
    calendar.insert("implementation", implementationAvailable ? "implemented" : "not-implemented");
    calendar.insert("readiness", implementationAvailable
        ? (caldavAvailable ? "ready" : "dependency-unavailable") : "not-applicable");
    if (account.value("removalPending").toBool()) calendar.insert("authorization", "removal-pending");
    else if (connection.isEmpty()) calendar.insert("authorization", implementationAvailable ? "not-authorized" : "not-applicable");
    else calendar.insert("authorization", connectionState == "reconnect-required" ? "reconnect-required" : "authorized");
    calendar.insert("validation", connection.isEmpty() ? "not-checked"
        : connectionState == "connected" ? "valid"
        : connectionState == "offline" ? "offline"
        : QStringList{"vault-locked", "reconnect-required"}.contains(connectionState) ? "blocked"
        : connectionState == "storage-error" ? "failed" : "not-checked");
    calendar.insert("lastValidated", connection.isEmpty() ? QString{} : connection.value("lastChecked").toString());
    calendar.insert("connectionErrorCode", QStringList{"offline", "vault-locked", "reconnect-required", "storage-error"}.contains(connectionState)
        ? connectionState : QString{});
    calendar.insert("consumerEnabled", sharing.value("enabled").toBool());
    const auto sharingState = sharing.value("status").toString();
    calendar.insert("consumerState", calendarSharingAvailable ? sharingState : "unavailable");
    calendar.insert("syncHealth", QStringList{"active", "starting", "pausing"}.contains(sharingState) ? "unknown"
        : sharingState == "offline" ? "offline"
        : QStringList{"backend-unavailable", "vault-locked", "binding-changed", "reconnect-required"}.contains(sharingState) ? "blocked"
        : sharingState == "pause-unconfirmed" ? "degraded" : "not-running");
    calendar.insert("consumerErrorCode", sharing.value("errorCode").toString());
    return {{"calendar", calendar}, {"email", unavailableLegacyService()}, {"files", unavailableLegacyService()}};
}
bool sharingOperation(const QString &operation) {
    return operation == "enable-calendar-sharing" || operation == "pause-calendar-sharing";
}
bool calendarEndpoint(const QString &provider, const QString &text, const QString &server) {
    if (!safeHttps(text, false) || text.size() > 4096) return false;
    const QUrl url(text, QUrl::StrictMode), base(server, QUrl::StrictMode);
    if (url.toString(QUrl::FullyEncoded) != text || url.port(443) <= 0 || url.port(443) > 65535) return false;
    const auto path = url.path(QUrl::FullyDecoded);
    const auto encoded = url.path(QUrl::FullyEncoded).toLower();
    if (!safeText(path, 4096, true) || path.contains('\\') || path.contains("//")
        || encoded.contains("%2f") || encoded.contains("%5c") || encoded.contains("%25")) return false;
    for (const auto &segment : path.split('/')) if (segment == "." || segment == "..") return false;
    if (provider == "nextcloud" && path != base.path() && !path.startsWith(base.path() + '/')) return false;
    if (provider == "icloud") {
        static const QRegularExpression host(QStringLiteral("\\A(?:caldav|p[0-9]+-caldav)\\.icloud\\.com\\z"));
        return url.port(443) == 443 && host.match(url.host()).hasMatch();
    }
    return url.host() == base.host() && url.port(443) == base.port(443);
}
bool calendarProjection(const QJsonValue &value, const QString &provider, const QString &server, QVariantMap &result) {
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    const auto base = object.value("server").toString();
    if (!safeText(object.value("server"), 2048) || !safeHttps(base, false)
        || (provider == "icloud" && base != "https://caldav.icloud.com")
        || (provider == "yahoo" && base != "https://caldav.calendar.yahoo.com")
        || (provider == "fastmail" && base != "https://caldav.fastmail.com")
        || ((provider == "nextcloud" || provider == "caldav") && base != server)
        || !safeText(object.value("principal"), 4096) || !calendarEndpoint(provider, object.value("principal").toString(), base)
        || !safeText(object.value("home"), 4096) || !calendarEndpoint(provider, object.value("home").toString(), base)
        || !safeText(object.value("lastChecked"), 64)
        || !QDateTime::fromString(object.value("lastChecked").toString(), Qt::ISODateWithMs).isValid()
        || !object.value("calendars").isArray() || object.value("calendars").toArray().size() > 256) return false;
    QVariantList calendars;
    QSet<QString> urls;
    const QUrl home(object.value("home").toString());
    const auto homePath = home.path().endsWith('/') ? home.path() : home.path() + '/';
    for (const auto &entry : object.value("calendars").toArray()) {
        if (!entry.isObject()) return false;
        const auto calendar = entry.toObject();
        const auto url = calendar.value("url").toString();
        const QUrl endpoint(url);
        if (!safeText(calendar.value("url"), 4096) || !calendarEndpoint(provider, url, base) || urls.contains(url)
            || endpoint.host() != home.host() || endpoint.port(443) != home.port(443)
            || (url != object.value("home").toString() && !endpoint.path().startsWith(homePath))
            || !safeText(calendar.value("displayName"), 256, true)) return false;
        urls.insert(url);
        calendars.append(QVariantMap{{"url", url}, {"displayName", calendar.value("displayName").toString()}});
    }
    for (const auto &key : {"server", "principal", "home", "lastChecked"})
        result.insert(QString::fromLatin1(key), object.value(QLatin1String(key)).toString());
    result.insert("calendars", calendars);
    return true;
}
}

AccountsClient::AccountsClient(QObject *parent)
    : AccountsClient(QDBusConnection::sessionBus(), [](const QUrl &url) { return QDesktopServices::openUrl(url); }, parent) {}

AccountsClient::AccountsClient(QDBusConnection connection, std::function<bool(const QUrl &)> openBrowser, QObject *parent)
    : QObject(parent), connection_(std::move(connection)), openBrowser_(std::move(openBrowser)) {
    auto *watcher = new QDBusServiceWatcher(name, connection_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &owner) {
            ++observation_;
            const bool interrupted = !requestId_.isEmpty();
            deadline_.stop(); requestId_.clear(); operation_.clear(); operationProvider_.clear(); browserOpened_ = false;
            cancellationRequested_ = false; cancellationError_.clear();
            owner_ = owner; available_ = false; storeReady_ = false; serverBusy_ = false;
            notice_.clear();
            if (interrupted || active_) error_ = errorMessageFor("service-unavailable");
            emit changed();
            if (active_ && !owner.isEmpty()) refresh();
        });
    connection_.connect(name, path, name, QStringLiteral("SnapshotChanged"), this, SLOT(snapshotChanged(QString,QDBusMessage)));
    connection_.connect(name, path, name, QStringLiteral("AuthorizationRequired"), this, SLOT(authorizationRequired(QString,QString,QDBusMessage)));
    connection_.connect(name, path, name, QStringLiteral("OperationFinished"), this, SLOT(operationFinished(QString,QString,QString,QDBusMessage)));
    deadline_.setParent(this);
    deadline_.setObjectName(QStringLiteral("accountOperationDeadline"));
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        if (operation_ == "remove" || sharingOperation(operation_)) {
            // A persisted policy/removal must not be undone or left waiting
            // forever for a lost completion signal. Re-read saved service
            // state, keeping an explicit unconfirmed-outcome warning.
            finish("outcome-unconfirmed");
            refreshSnapshot(true);
            return;
        }
        cancellationError_ = "timed-out";
        cancel();
        error_ = errorMessageFor("timed-out");
        emit changed();
    });
}

AccountsClient::~AccountsClient() { if (operation_ != "remove" && !sharingOperation(operation_)) cancelRemote(); }

void AccountsClient::setActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    if (!active_ && operation_ != "remove" && !sharingOperation(operation_)) cancel();
    emit changed();
    if (active_) refresh();
}

bool AccountsClient::acceptSnapshot(const QString &json) {
    const auto bytes = json.toUtf8();
    if (bytes.size() > maximumSnapshotBytes) return false;
    const auto document = QJsonDocument::fromJson(bytes);
    if (!document.isObject()) return false;
    const auto object = document.object();
    const auto state = object.value("storeState").toString();
    int acceptedServiceModelVersion = 0;
    if (object.contains("serviceModelVersion")) {
        const auto version = object.value("serviceModelVersion");
        if (!version.isDouble() || version.toDouble() != 1.0) return false;
        acceptedServiceModelVersion = 1;
    }
    if (object.value("version").toInt() != 1 || (state != "ready" && state != "unavailable")
        || (object.contains("googleAvailable") && !object.value("googleAvailable").isBool())
        || (object.contains("microsoftAvailable") && !object.value("microsoftAvailable").isBool())
        || (object.contains("fastmailAvailable") && !object.value("fastmailAvailable").isBool())
        || (object.contains("caldavAvailable") && !object.value("caldavAvailable").isBool())
        || (object.contains("calendarSharingAvailable") && !object.value("calendarSharingAvailable").isBool())
        || (object.contains("calendarSources") && (!object.value("calendarSources").isArray()
            || object.value("calendarSources").toArray().size() > 256))
        || !object.value("busy").isBool() || !safeText(object.value("errorCode"), 96, true)
        || !object.value("accounts").isArray() || object.value("accounts").toArray().size() > 64) return false;
    QVariantList projected;
    QSet<QString> ids;
    for (const auto value : object.value("accounts").toArray()) {
        if (!value.isObject()) return false;
        const auto account = value.toObject();
        const auto id = account.value("id").toString();
        const auto status = account.value("status").toString();
        const auto checked = account.value("lastChecked").toString();
        const auto provider = account.value("provider").toString();
        const bool calendarOnly = account.value("calendarOnly").toBool();
        const bool davProvider = provider == "icloud" || provider == "yahoo" || provider == "caldav";
        if (QUuid(id).isNull() || ids.contains(id) || (!davProvider && provider != "nextcloud" && provider != "google" && provider != "microsoft" && provider != "fastmail")
            || (account.contains("calendarOnly") && !account.value("calendarOnly").isBool())
            || (davProvider && !calendarOnly) || (calendarOnly && !davProvider && provider != "fastmail")
            || !safeText(account.value("server"), 2048) || !safeHttps(account.value("server").toString(), false)
            || (provider == "google" && account.value("server") != "https://accounts.google.com")
            || (provider == "microsoft" && !microsoftIssuer(account.value("server").toString()))
            || (provider == "fastmail" && (calendarOnly ? account.value("server") != "https://caldav.fastmail.com"
                : account.value("server") != "https://api.fastmail.com" || !fastmailIdentity(account.value("identity").toString())))
            || (provider == "icloud" && account.value("server") != "https://caldav.icloud.com")
            || (provider == "yahoo" && account.value("server") != "https://caldav.calendar.yahoo.com")
            || (account.contains("emailVerified") && !account.value("emailVerified").isBool())
            || !safeText(account.value("identity"), calendarOnly ? 4096 : 1024) || !safeText(account.value("displayName"), 256, true)
            || !QStringList{"saved", "connected", "offline", "reconnect-required", "vault-locked", "removal-pending", "cleanup-required", "storage-error"}.contains(status)
            || !safeText(account.value("lastChecked"), 64, true)
            || (!checked.isEmpty() && !QDateTime::fromString(checked, Qt::ISODateWithMs).isValid())
            || !account.value("busy").isBool() || !account.value("removalPending").isBool()) return false;
        ids.insert(id);
        QVariantMap row;
        for (const auto &key : {"id", "provider", "server", "identity", "displayName", "status", "lastChecked", "busy", "removalPending"})
            row.insert(QString::fromLatin1(key), account.value(QLatin1String(key)).toVariant());
        row.insert(QStringLiteral("emailVerified"), provider == "google" && account.value("emailVerified").toBool());
        row.insert("calendarOnly", calendarOnly);
        const auto calendar = account.value("calendar");
        if (!calendar.isNull() && !calendar.isUndefined()) {
            QVariantMap projection;
            if ((!davProvider && provider != "fastmail" && provider != "nextcloud")
                || !calendarProjection(calendar, provider, account.value("server").toString(), projection)
                || (calendarOnly && projection.value("principal").toString() != account.value("identity").toString())) return false;
            row.insert("calendar", projection);
        } else {
            if (calendarOnly) return false;
            row.insert("calendar", QVariant());
        }
        if (account.contains("calendarStatus") && !account.value("calendarStatus").isString()) return false;
        const auto calendarState = account.value("calendarStatus").toString("not-connected");
        if (!QStringList{"not-connected", "saved", "connected", "offline", "reconnect-required", "vault-locked", "storage-error"}.contains(calendarState)) return false;
        row.insert("calendarStatus", calendarState);
        QVariantMap sharing{{"enabled", false}, {"status", "off"}, {"errorCode", ""}};
        if (account.contains("calendarSharing")) {
            if (!account.value("calendarSharing").isObject()) return false;
            const auto state = account.value("calendarSharing").toObject();
            if (!state.value("enabled").isBool() || !state.value("status").isString()
                || !accountSharingStatus(state.value("status").toString()) || !safeText(state.value("errorCode"), 96, true)
                || (state.value("enabled").toBool() && row.value("calendar").toMap().isEmpty())) return false;
            sharing = {{"enabled", state.value("enabled").toBool()}, {"status", state.value("status").toString()},
                {"errorCode", state.value("errorCode").toString()}};
        }
        row.insert("calendarSharing", sharing);
        QVariantMap services;
        if (acceptedServiceModelVersion == 1) {
            if (!account.value("services").isObject()) return false;
            const auto serviceObject = account.value("services").toObject();
            for (const auto &serviceName : {"calendar", "email", "files"}) {
                QVariantMap service;
                if (!serviceProjection(serviceObject.value(QLatin1String(serviceName)), service)) return false;
                services.insert(QString::fromLatin1(serviceName), service);
            }
        } else {
            services = legacyServices(row, object.value("caldavAvailable").toBool(), object.value("calendarSharingAvailable").toBool());
        }
        row.insert("services", services);
        projected.push_back(row);
    }
    QVariantList sources;
    QSet<QString> sourceIds;
    for (const auto value : object.value("calendarSources").toArray()) {
        if (!value.isObject()) return false;
        const auto source = value.toObject();
        const auto uid = source.value("sourceUid").toString();
        const auto accountId = source.value("accountId").toString();
        const auto uri = source.value("url").toString();
        const auto provider = source.value("provider").toString();
        const auto token = source.value("syncState").toString();
        const auto status = source.value("status").toString();
        const bool active = token.startsWith("active:");
        const bool paused = token.startsWith("paused:");
        if (!canonicalUuid(uid) || sourceIds.contains(uid) || !canonicalUuid(accountId)
            || !QStringList{"nextcloud", "icloud", "yahoo", "fastmail", "caldav"}.contains(provider)
            || !safeText(source.value("url"), 4096) || !calendarEndpoint("caldav", uri, uri)
            || !safeText(source.value("loginName"), 1024) || source.value("loginName").toString().contains(':')
            || !safeText(source.value("displayName"), 256, true) || !safeText(source.value("accountName"), 256, true)
            || !source.value("retained").isBool() || !sourceSharingStatus(status)
            || !safeText(source.value("errorCode"), 96, true)
            || ((!active && !paused) || !canonicalUuid(token.mid(7)))
            || (status == "active" && !active) || (status == "paused" && !paused)) return false;
        if (!source.value("retained").toBool()) {
            bool bound = false;
            for (const auto &rowValue : projected) {
                const auto row = rowValue.toMap();
                if (row.value("id") != accountId || row.value("provider") != provider) continue;
                for (const auto &calendar : row.value("calendar").toMap().value("calendars").toList())
                    if (calendar.toMap().value("url") == uri) { bound = true; break; }
                break;
            }
            if (!bound) return false;
        }
        sourceIds.insert(uid);
        const QString nativeStatus = status == "active" ? "online" : status == "vault-locked" ? "locked"
            : status == "binding-changed" ? "source-changed"
            : QStringList{"paused", "pause-unconfirmed", "offline", "reconnect-required"}.contains(status) ? status : "unavailable";
        const auto accountName = source.value("accountName").toString();
        const auto displayName = source.value("displayName").toString();
        sources.append(QVariantMap{{"sourceId", uid}, {"accountId", accountId},
            {"accountName", accountName.isEmpty() ? tr("Online account") : accountName},
            {"name", displayName.isEmpty() ? tr("Calendar") : displayName}, {"color", "#6e8fd8"},
            {"uri", uri}, {"loginName", source.value("loginName").toString()}, {"syncState", token},
            {"retained", source.value("retained").toBool()}, {"status", nativeStatus},
            {"error", source.value("errorCode").toString().isEmpty() ? QString{} : errorMessageFor(source.value("errorCode").toString())}});
    }
    accounts_ = projected;
    calendarSources_ = sources;
    available_ = true;
    storeReady_ = state == "ready";
    googleAvailable_ = object.value("googleAvailable").toBool();
    microsoftAvailable_ = object.value("microsoftAvailable").toBool();
    fastmailAvailable_ = object.value("fastmailAvailable").toBool();
    caldavAvailable_ = object.value("caldavAvailable").toBool();
    calendarSharingAvailable_ = object.value("calendarSharingAvailable").toBool();
    serviceModelVersion_ = acceptedServiceModelVersion;
    serverBusy_ = object.value("busy").toBool();
    if (!storeReady_) error_ = errorMessageFor(object.value("errorCode").toString());
    return true;
}

void AccountsClient::refresh() {
    refreshSnapshot(false);
}

void AccountsClient::refreshSnapshot(bool preserveError) {
    if (!active_) return;
    const auto serial = ++observation_;
    const auto requestedOwner = owner_;
    auto *pending = new QDBusPendingCallWatcher(connection_.asyncCall(request(requestedOwner, "GetSnapshot"), 5000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, serial, requestedOwner, preserveError](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QString> reply = *call;
        call->deleteLater();
        if (serial != observation_ || !active_) return;
        const auto sender = reply.reply().service();
        if (!reply.isError() && requestedOwner.isEmpty() && sender.isEmpty()) {
            // Qt can deliver an in-process reply without a sender. Do not trust
            // that unbound snapshot or relax signal ownership checks: resolve
            // the current unique owner and read again from that exact peer.
            auto lookup = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                        "org.freedesktop.DBus", "GetNameOwner");
            lookup.setArguments({name});
            auto *resolution = new QDBusPendingCallWatcher(connection_.asyncCall(lookup, 5000), this);
            connect(resolution, &QDBusPendingCallWatcher::finished, this, [this, serial, preserveError](QDBusPendingCallWatcher *resolved) {
                const QDBusPendingReply<QString> result = *resolved;
                resolved->deleteLater();
                if (serial != observation_ || !active_) return;
                if (result.isError() || !result.value().startsWith(':')) {
                    available_ = false; storeReady_ = false; serverBusy_ = false;
                    error_ = errorMessageFor("service-unavailable");
                    emit changed();
                    return;
                }
                owner_ = result.value();
                refreshSnapshot(preserveError);
            });
            return;
        }
        if (!sender.isEmpty() && !requestedOwner.isEmpty() && sender != requestedOwner) return;
        if (reply.isError() || !acceptSnapshot(reply.value())) {
            available_ = false; storeReady_ = false; serverBusy_ = false;
            error_ = errorMessageFor(reply.isError() ? "service-unavailable" : "incompatible");
        } else {
            owner_ = requestedOwner.isEmpty() ? sender : requestedOwner;
            if (storeReady_ && requestId_.isEmpty() && !preserveError) error_.clear();
        }
        emit changed();
    });
}

void AccountsClient::snapshotChanged(const QString &json, const QDBusMessage &message) {
    if (owner_.isEmpty() || message.service() != owner_ || (!active_ && requestId_.isEmpty())) return;
    ++observation_;
    if (!acceptSnapshot(json)) {
        available_ = false; storeReady_ = false; error_ = errorMessageFor("incompatible");
        if (operation_ != "remove" && !sharingOperation(operation_)) { cancelRemote(); deadline_.stop(); requestId_.clear(); operation_.clear(); operationProvider_.clear(); }
    }
    emit changed();
}

bool AccountsClient::canOperate() const { return active_ && available_ && storeReady_ && !busy() && !owner_.isEmpty(); }

bool AccountsClient::hasAccount(const QString &id, bool allowPendingRemoval, const QString &provider) const {
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id").toString() == id)
            return !row.value("busy").toBool() && (provider.isEmpty() || row.value("provider").toString() == provider)
                && (allowPendingRemoval || !row.value("removalPending").toBool());
    }
    return false;
}

void AccountsClient::beginNextcloud(const QString &server, const QString &reconnectAccountId) {
    if (!canOperate()) return;
    if (!safeHttps(server, false) || server.size() > 2048) { error_ = errorMessageFor("invalid-server"); emit changed(); return; }
    if (!reconnectAccountId.isEmpty() && !hasAccount(reconnectAccountId, false, "nextcloud")) return;
    beginOperation(reconnectAccountId.isEmpty() ? "add" : "reconnect", "BeginNextcloud", {server, reconnectAccountId});
}

void AccountsClient::beginGoogle(const QString &reconnectAccountId) {
    if (!canOperate()) return;
    if (!googleAvailable()) { error_ = errorMessageFor("provider-unavailable"); emit changed(); return; }
    if (!reconnectAccountId.isEmpty() && !hasAccount(reconnectAccountId, false, "google")) return;
    beginOperation(reconnectAccountId.isEmpty() ? "add" : "reconnect", "BeginGoogle", {reconnectAccountId});
}

void AccountsClient::beginMicrosoft(const QString &reconnectAccountId) {
    if (!canOperate()) return;
    if (!microsoftAvailable()) { error_ = errorMessageFor("microsoft-registration-unavailable"); emit changed(); return; }
    if (!reconnectAccountId.isEmpty() && !hasAccount(reconnectAccountId, false, "microsoft")) return;
    beginOperation(reconnectAccountId.isEmpty() ? "add" : "reconnect", "BeginMicrosoft", {reconnectAccountId});
}

void AccountsClient::beginFastmail(const QString &reconnectAccountId) {
    if (!canOperate()) return;
    if (!fastmailAvailable()) { error_ = errorMessageFor("fastmail-registration-unavailable"); emit changed(); return; }
    if (!reconnectAccountId.isEmpty() && !hasAccount(reconnectAccountId, false, "fastmail")) return;
    beginOperation(reconnectAccountId.isEmpty() ? "add" : "reconnect", "BeginFastmail", {reconnectAccountId}, "fastmail");
}

void AccountsClient::checkAccount(const QString &accountId) {
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id") == accountId && row.value("calendarOnly").toBool()) {
            checkCalendars(accountId); return;
        }
    }
    if (canOperate() && hasAccount(accountId, false)) beginOperation("check", "CheckAccount", {accountId});
}

void AccountsClient::beginCalDav(const QString &provider, const QString &server, const QString &loginName,
                                const QString &appPassword, const QString &reconnectAccountId) {
    if (!canOperate() || !caldavAvailable()) return;
    if (!QStringList{"icloud", "yahoo", "fastmail", "caldav"}.contains(provider)
        || !safeText(loginName, 1024) || loginName.contains(':') || !safeText(appPassword, 4096)
        || (provider == "caldav" && (server.size() > 2048 || !safeHttps(server, false)))) {
        error_ = tr("Enter your account login and an app-specific password, and a valid HTTPS address for a custom server.");
        emit changed(); return;
    }
    if (!reconnectAccountId.isEmpty()) {
        if (!hasAccount(reconnectAccountId, false, provider)) return;
        for (const auto &value : accounts_) {
            const auto row = value.toMap();
            if (row.value("id") == reconnectAccountId && !row.value("calendarOnly").toBool()) return;
        }
    }
    beginOperation(reconnectAccountId.isEmpty() ? "add-calendar-account" : "reconnect-calendar-account",
                   "BeginCalDav", {provider, server, loginName, appPassword, reconnectAccountId}, "caldav");
}

void AccountsClient::connectCalendars(const QString &accountId, const QString &loginName, const QString &appPassword) {
    if (!canOperate() || !caldavAvailable() || !hasAccount(accountId, false)) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id") != accountId) continue;
        if (row.value("calendarOnly").toBool()) return;
        const auto provider = row.value("provider").toString();
        if (provider != "nextcloud" && provider != "fastmail") return;
        if (provider == "fastmail" && (!safeText(loginName, 1024) || loginName.contains(':') || !safeText(appPassword, 4096))) {
            error_ = tr("Enter your Fastmail login and an app password with calendar access."); emit changed(); return;
        }
        if (provider == "nextcloud" && (!loginName.isEmpty() || !appPassword.isEmpty())) return;
        beginOperation("connect-calendars", "ConnectCalendars", {accountId, loginName, appPassword}, "caldav");
        return;
    }
}

void AccountsClient::checkCalendars(const QString &accountId) {
    if (!canOperate() || !caldavAvailable() || !hasAccount(accountId, false)) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id") == accountId && !row.value("calendar").toMap().isEmpty()) {
            beginOperation("check-calendars", "CheckCalendars", {accountId}, "caldav"); return;
        }
    }
}

void AccountsClient::setCalendarSharing(const QString &accountId, bool enabled) {
    if (!canOperate() || !hasAccount(accountId, false) || (enabled && !calendarSharingAvailable())) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id") != accountId || row.value("calendar").toMap().isEmpty()) continue;
        // A retry may request the saved value again after an unconfirmed pause
        // or unavailable backend. The service issues a new generation.
        beginOperation(enabled ? "enable-calendar-sharing" : "pause-calendar-sharing", "SetCalendarSharing", {accountId, enabled});
        return;
    }
}

void AccountsClient::removeAccount(const QString &accountId) {
    if (canOperate() && hasAccount(accountId, true)) beginOperation("remove", "RemoveAccount", {accountId});
}

void AccountsClient::beginOperation(const QString &operation, const QString &method, QVariantList args, const QString &provider) {
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto owner = owner_;
    requestId_ = id; operation_ = operation; operationProvider_ = provider; browserOpened_ = false; cancellationRequested_ = false;
    cancellationError_.clear(); error_.clear(); notice_.clear();
    args.prepend(id);
    deadline_.start(operation == "add" || operation == "reconnect" ? 21 * 60 * 1000 : 90 * 1000);
    emit changed();
    auto callMessage = request(owner, method, args);
    callMessage.setAutoStartService(false);
    auto *pending = new QDBusPendingCallWatcher(connection_.asyncCall(callMessage, 5000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, id, owner](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<bool> reply = *call;
        call->deleteLater();
        if (id != requestId_ || owner != owner_) return;
        if (reply.isError() || !reply.value()) {
            cancelRemote();
            finish(reply.isError() && reply.error().name().endsWith(".InvalidRequest") ? "invalid-request"
                : reply.isError() && reply.error().name().endsWith(".ReconnectRequired") ? "fastmail-renewal-uncertain"
                : reply.isError() && reply.error().name().endsWith(".ProviderUnavailable") ? "provider-unavailable"
                : reply.isError() && reply.error().name().endsWith(".Unavailable") ? "store-unavailable"
                : reply.isError() && !reply.error().name().endsWith(".Busy") ? "service-unavailable" : "busy");
        }
    });
}

void AccountsClient::authorizationRequired(const QString &requestId, const QString &url, const QDBusMessage &message) {
    if (!active_ || cancellationRequested_ || requestId != requestId_ || requestId_.isEmpty() || message.service() != owner_ || browserOpened_
        || (operation_ != "add" && operation_ != "reconnect")) return;
    browserOpened_ = true;
    const QUrl parsed(url, QUrl::StrictMode);
    if (!safeHttps(url, true) || (operationProvider_ == "fastmail"
            && (parsed.host() != "api.fastmail.com" || parsed.port() != -1 || parsed.path() != "/oauth/authorize"))) {
        cancellationError_ = "invalid-response"; cancel(); return;
    }
    if (!openBrowser_(QUrl(url, QUrl::StrictMode))) { cancellationError_ = "browser-unavailable"; cancel(); }
}

void AccountsClient::operationFinished(const QString &id, const QString &code, const QString &, const QDBusMessage &message) {
    if (id != requestId_ || id.isEmpty() || message.service() != owner_) return;
    finish(code == "cancelled" && !cancellationError_.isEmpty() ? cancellationError_ : code);
}

void AccountsClient::finish(QString code) {
    deadline_.stop();
    const auto completed = operation_;
    const bool calendarOperation = completed.contains("calendar");
    requestId_.clear(); operation_.clear(); operationProvider_.clear(); browserOpened_ = false; cancellationRequested_ = false; cancellationError_.clear();
    error_ = code.isEmpty() || code == "cancelled" ? QString{} : errorMessageFor(code);
    if (code == "identity-mismatch" && calendarOperation)
        error_ = tr("The calendar server returned a different principal. The saved connection was retained. Verify the account and server; if the provider moved its calendar address, remove this local connection and add it again.");
    if (code == "cancelled") notice_ = sharingOperation(completed)
        ? tr("The calendar-sharing request stopped. Review its saved status; changes already accepted by the calendar service are not undone.")
        : completed.contains("calendar")
        ? tr("Calendar connection cancelled. Existing saved credentials are unchanged; manage app-password revocation in your provider's security settings.")
        : tr("Connection cancelled. Access already approved in your browser may still need revoking in your provider's security settings.");
    else if (code.isEmpty()) notice_ = completed == "remove" ? tr("Account removed from this computer. Previously shared calendars and cached changes are retained locally; your provider account and browser session are unchanged.")
        : completed == "enable-calendar-sharing" ? tr("Calendar sharing is enabled. Review each calendar's status; this does not confirm that pending changes have uploaded.")
        : completed == "pause-calendar-sharing" ? tr("Calendar sharing is paused. Downloaded events and accepted offline changes remain on this computer and are available to compatible calendar applications.")
        : completed.contains("calendar") ? tr("Calendar connection verified and available calendars discovered. Discovery alone does not enable event syncing; review calendar sharing below.")
        : completed == "check" ? tr("Account connection verified. No calendars, messages or files were retrieved.")
        : tr("Account connection verified and its sign-in credential securely saved.");
    emit changed();
}

void AccountsClient::cancelRemote() {
    if (requestId_.isEmpty() || owner_.isEmpty()) return;
    auto message = request(owner_, "Cancel", {requestId_});
    message.setAutoStartService(false);
    connection_.asyncCall(message, 3000);
}

void AccountsClient::cancel() {
    if (requestId_.isEmpty() || operation_ == "remove" || sharingOperation(operation_) || cancellationRequested_) return;
    cancellationRequested_ = true;
    emit changed();
    const auto id = requestId_;
    const auto owner = owner_;
    auto message = request(owner, "Cancel", {id});
    message.setAutoStartService(false);
    auto *pending = new QDBusPendingCallWatcher(connection_.asyncCall(message, 5000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, id, owner](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<bool> reply = *call;
        call->deleteLater();
        if (id != requestId_ || owner != owner_) return;
        // A completed save/removal cannot be undone by closing its page. Even
        // accepted cancellation waits for credential cleanup and the terminal signal.
        if (reply.isError()) { error_ = errorMessageFor("service-unavailable"); emit changed(); }
    });
}

QString AccountsClient::errorMessageFor(const QString &code) {
    if (code == "outcome-unconfirmed") return tr("The account service did not confirm the operation in time. Its saved request was not cancelled. Review the refreshed sharing or removal status before trying again.");
    if (code == "calendar-source-limit") return tr("The shared calendar limit has been reached. No additional calendars were enabled.");
    if (code == "backend-unavailable") return tr("Connected calendars require the compatible HyprShelld calendar backend. Sharing was not confirmed; local calendars and retained data remain available.");
    if (code == "pause-unconfirmed") return tr("Calendar sharing is set to pause, but the calendar service has not confirmed that earlier activity stopped. Cached data and offline changes are retained. Retry the pause before removing this account.");
    if (code == "binding-changed") return tr("The calendar source no longer matches its saved account connection. Credentials were not released. Cached data has been retained; review the connection before trying again.");
    if (code == "invalid-request") return tr("The account request is no longer valid. Reload accounts before trying again.");
    if (code == "invalid-server") return tr("Enter an HTTPS server address without a username, password, query or fragment.");
    if (code == "access-denied") return tr("The account could not access calendars. Check the app password's calendar permission and try again.");
    if (code == "discovery-unavailable") return tr("No usable calendar home was found. Check the server address and whether calendar access is enabled for this account.");
    if (code == "service-unavailable") return tr("The account service is unavailable. Reload accounts and review the saved state before trying again.");
    if (code == "incompatible") return tr("The account service returned incompatible data. Update the service and Settings together.");
    if (code == "busy") return tr("Another account operation is in progress. Wait for it to finish and try again.");
    if (code == "vault-locked") return tr("Your credential keyring is locked. Retry the action and unlock it when prompted.");
    if (code == "vault-unavailable") return tr("A usable Secret Service keyring is required. Set up a supported keyring before connecting accounts.");
    if (code == "vault-cancelled") return tr("Keyring access was cancelled. No completed connection is being claimed.");
    if (code == "vault-error") return tr("Your keyring could not complete the credential operation. Check its availability and try again.");
    if (code == "credentials-missing") return tr("The saved sign-in credential is missing. Reconnect the account to authorize and save a new one.");
    if (code == "storage-error" || code == "store-unavailable" || code == "cleanup-required") return tr("Account storage could not be completed. Review the retained account state and retry cleanup before connecting again.");
    if (code == "offline" || code == "network-error" || code == "network" || code == "server-unavailable") return tr("The server could not be reached. Your saved account has been retained; check your connection and try again.");
    if (code == "timeout" || code == "timed-out") return tr("The account operation timed out. Check the saved state before trying again.");
    if (code == "browser-unavailable") return tr("The sign-in browser could not be opened. Check your default browser and try again.");
    if (code == "provider-unavailable") return tr("This build has no app registration for this provider, or it differs from this connection's original registration. Use a build with the matching HyprShelld app registration to sign in; local removal remains available.");
    if (code == "google-registration-unavailable") return tr("This Google connection belongs to a different app registration. Use a build with its original registration to check or reconnect it, or remove the local connection.");
    if (code == "microsoft-registration-unavailable") return tr("Microsoft sign-in is unavailable: this build has no matching HyprShelld Microsoft app registration. Use a build with the connection's original registration to check or reconnect it; local removal remains available.");
    if (code == "microsoft-policy-blocked") return tr("Microsoft or your organization blocked this sign-in. Review the provider's sign-in page or contact your administrator; HyprShelld cannot bypass account or device policies.");
    if (code == "microsoft-interaction-required") return tr("Microsoft requires another browser sign-in or approval. Reconnect this account to continue; your saved connection has been retained.");
    if (code == "fastmail-registration-unavailable") return tr("Fastmail sign-in is unavailable: this build has no matching HyprShelld Fastmail app registration. Use a build with the connection's original registration to check or reconnect it; local removal remains available.");
    if (code == "fastmail-identity-unavailable") return tr("Fastmail did not identify exactly one personal account in its session. No ambiguous connection was accepted; your existing account, if any, is retained.");
    if (code == "fastmail-temporarily-unavailable") return tr("Fastmail sign-in is temporarily unavailable. Check the saved connection state before trying again.");
    if (code == "fastmail-renewal-uncertain") return tr("Fastmail authorization renewal was interrupted or could not be confirmed. Reconnect this account to save a fresh credential; the previous refresh credential will not be reused.");
    if (code == "callback-unavailable") return tr("The local browser sign-in callback could not be opened. Close the sign-in attempt and try again.");
    if (code == "authorization-denied") return tr("Provider sign-in was declined. No new connection was saved; try again when you want to authorize it.");
    if (code == "insufficient-scope") return tr("The provider did not return the expected identity-only permission. Reconnect with this build's identity-only authorization.");
    if (code == "invalid-response") return tr("The provider's sign-in response could not be verified. No unverified identity or credential will be accepted.");
    if (code == "duplicate-account") return tr("This account is already connected. Select it below to check or reconnect it.");
    if (code == "identity-mismatch") return tr("That is a different account. Reconnect using the original account, or add the other account separately.");
    if (code == "reconnect-required" || code == "authentication-rejected" || code == "credentials-rejected" || code == "invalid-credentials") return tr("The provider rejected the saved credential. Reconnect this account to authorize a new one.");
    if (code == "removal-pending") return tr("Removal is pending. No further account access will occur; retry removal to finish deleting the local credential.");
    if (code == "tls-error" || code == "tls") return tr("The server's secure connection could not be verified. Check its HTTPS certificate; insecure connections are not allowed.");
    if (code == "unsafe-endpoint") return tr("The server returned an unsafe sign-in endpoint. Check its HTTPS configuration; credentials will not be sent there.");
    return tr("The account operation could not be completed. Check the account status and try again.");
}

} // namespace HyprShelld
