#include "accounts_client.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <limits>

namespace HyprShelld {
namespace {
const QString name = QStringLiteral("org.hyprshelld.Accounts1");
const QString path = QStringLiteral("/org/hyprshelld/Accounts1");
const QString drivePath = path + "/Files";
const QString driveInterface = QStringLiteral("org.hyprshelld.Accounts.Files1");
const QString notesPath = path + "/Notes";
const QString notesInterface = QStringLiteral("org.hyprshelld.Accounts.Notes1");
// The normalized v8+ account registry is capped at 2 MiB. Accounts1 projects its
// variable-sized values at most once, then adds bounded state for at most 32
// accounts and 256 sources. A second registry-sized budget is a conservative
// typed-projection allowance while keeping untrusted D-Bus input finite before
// JSON parsing.
constexpr qsizetype maximumNormalizedRegistryBytes = 2 * 1024 * 1024;
constexpr qsizetype maximumTypedProjectionOverheadBytes = 1024 * 1024;
constexpr qsizetype maximumSnapshotBytes = maximumNormalizedRegistryBytes + maximumTypedProjectionOverheadBytes;
QDBusMessage request(const QString &owner, const QString &method, const QVariantList &arguments = {}) {
    auto message = QDBusMessage::createMethodCall(owner.isEmpty() ? name : owner, path, name, method);
    message.setArguments(arguments);
    return message;
}
bool safeText(const QJsonValue &value, int maximum, bool empty = false) {
    if (!value.isString()) return false;
    const auto text = value.toString();
    if (!text.isValidUtf16() || text.size() > maximum || (!empty && text.isEmpty())) return false;
    for (const auto ch : text)
        if (ch.isNull() || ch.category() == QChar::Other_Control || ch.category() == QChar::Other_Format || ch.category() == QChar::Separator_Line
            || ch.category() == QChar::Separator_Paragraph) return false;
    return true;
}
bool safeText(const QString &text, int maximum, bool empty = false) {
    return safeText(QJsonValue(text), maximum, empty);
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
bool serviceProjection(const QJsonValue &value, QVariantMap &result, bool v2Connection = false,
                       bool v3Connection = false, bool v4Connection = false,
                       bool v5Connection = false, bool v6EmailConsumer = false) {
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    QStringList connectionErrors{"", "offline", "vault-locked", "reconnect-required", "storage-error"};
    if (v2Connection) connectionErrors.append({"dependency-unavailable", "tls-error",
        "starttls-unavailable", "authentication-rejected", "authentication-method-unavailable",
        "protocol-error", "timed-out", "credentials-rejected", "access-denied",
        "discovery-unavailable", "network", "tls", "invalid-response", "unsafe-endpoint",
        "server-unavailable", "invalid-credentials", "invalid-server", "credentials-missing",
        "cleanup-required", "vault-unavailable", "vault-cancelled", "vault-error",
        "invalid-request", "cancelled"});
    if (v3Connection) connectionErrors.append({"provider-unavailable", "insufficient-scope",
        "identity-mismatch", "microsoft-policy-blocked", "microsoft-interaction-required",
        "fastmail-renewal-uncertain"});
    if (v4Connection) connectionErrors.append({"companion-unavailable", "unsafe-executable",
        "unsupported-version", "session-not-connected", "session-unavailable",
        "session-owner-mismatch", "keyring-unavailable", "keyring-locked",
        "certificate-changed", "companion-busy"});
    if (v5Connection) connectionErrors.append({"icloud-drive-unavailable",
        "icloud-drive-unsafe-executable", "icloud-drive-unsupported-version",
        "advanced-data-protection-approval-required", "terms-required",
        "security-key-unsupported", "rate-limited", "adapter-protocol-changed",
        "apple-account-binding-mismatch"});
    if (!memberOf(object.value("providerCapability"), {"available", "conditional", "not-offered", "unknown"})
        || !memberOf(object.value("implementation"), {"implemented", "experimental", "not-implemented"})
        || !memberOf(object.value("readiness"), {"ready", "registration-unavailable", "dependency-unavailable", "policy-blocked", "not-applicable"})
        || !memberOf(object.value("authorization"), {"authorized", "not-authorized", "reconnect-required", "removal-pending", "not-applicable", "unknown"})
        || !memberOf(object.value("validation"), {"not-checked", "valid", "offline", "blocked", "failed", "unknown"})
        || !safeText(object.value("lastValidated"), 64, true)
        || (!object.value("lastValidated").toString().isEmpty()
            && !QDateTime::fromString(object.value("lastValidated").toString(), Qt::ISODateWithMs).isValid())
        || !memberOf(object.value("connectionErrorCode"), connectionErrors)
        || !object.value("consumerEnabled").isBool()
        || !memberOf(object.value("consumerState"), {"off", "starting", "active", "pausing", "paused", "pause-unconfirmed",
            "offline", "backend-unavailable", "vault-locked", "binding-changed", "reconnect-required", "unavailable", "error"})
        || !memberOf(object.value("syncHealth"), {"not-running", "unknown", "healthy", "offline", "blocked", "degraded"})
        || !memberOf(object.value("consumerErrorCode"), {"", "offline", "backend-unavailable",
            "vault-locked", "binding-changed", "reconnect-required", "pause-unconfirmed",
            "storage-error"})) return false;
    if (v2Connection && !v6EmailConsumer && (object.value("consumerEnabled").toBool()
            || object.value("consumerState").toString() != "off"
            || object.value("syncHealth").toString() != "not-running"
            || !object.value("consumerErrorCode").toString().isEmpty())) return false;
    for (const auto &key : {"providerCapability", "implementation", "readiness", "authorization", "validation",
             "lastValidated", "connectionErrorCode", "consumerEnabled", "consumerState", "syncHealth", "consumerErrorCode"})
        result.insert(QString::fromLatin1(key), object.value(QLatin1String(key)).toVariant());
    if (v6EmailConsumer) {
        const auto profileId = object.value(QStringLiteral("consumerProfileId")).toString();
        const auto adapter = object.value(QStringLiteral("consumerAdapter")).toString();
        const auto receipt = object.value(QStringLiteral("consumerBindingReceipt")).toString();
        const auto generationText = object.value(QStringLiteral("consumerGeneration")).toString();
        const auto activation = object.value(QStringLiteral("activationState")).toString();
        const bool background = object.value(QStringLiteral("backgroundEnabled")).toBool();
        const bool retainedProfile = object.value(QStringLiteral("retainedProfile")).toBool();
        bool generationOk = false;
        const auto generation = generationText.toULongLong(&generationOk, 10);
        const bool off = activation == QStringLiteral("off");
        const bool active = activation == QStringLiteral("active");
        const bool paused = activation == QStringLiteral("paused");
        const bool pausing = activation == QStringLiteral("pausing");
        const bool pauseUnconfirmed = activation == QStringLiteral("pause-unconfirmed");
        const bool offRetained = activation == QStringLiteral("off-retained");
        if (!object.value(QStringLiteral("backgroundEnabled")).isBool()
            || !object.value(QStringLiteral("retainedProfile")).isBool()
            || object.value(QStringLiteral("mailboxMetadataState")) != QStringLiteral("not-requested")
            || (!off && !active && !paused && !pausing && !pauseUnconfirmed && !offRetained)
            || !generationOk
            || generation > std::numeric_limits<quint32>::max()
            || (off && (!profileId.isEmpty() || !adapter.isEmpty() || !receipt.isEmpty()
                || generation != 0 || background || object.value("consumerEnabled").toBool()
                || object.value("consumerState") != QStringLiteral("off")
                || object.value("syncHealth") != QStringLiteral("not-running")))
            || (!off && (!canonicalUuid(profileId) || !canonicalUuid(receipt) || generation == 0
                || !QStringList{QStringLiteral("imap-smtp"), QStringLiteral("gmail-api"),
                    QStringLiteral("microsoft-graph-mail"), QStringLiteral("fastmail-jmap-mail"),
                    QStringLiteral("proton-mail-bridge")}.contains(adapter)))
            || (off && retainedProfile)
            || (!off && !offRetained && (retainedProfile
                || !object.value("consumerEnabled").toBool()))
            || (offRetained && (!retainedProfile || background
                || object.value("consumerEnabled").toBool()
                || object.value("consumerState") != QStringLiteral("off")
                || object.value("syncHealth") != QStringLiteral("not-running")))
            || (active && (object.value("consumerState") != QStringLiteral("starting")
                || object.value("syncHealth") != QStringLiteral("unknown")))
            || (paused && (background || object.value("consumerState") != QStringLiteral("paused")
                || object.value("syncHealth") != QStringLiteral("not-running")))
            || (pausing && (background || object.value("consumerState") != QStringLiteral("pausing")
                || object.value("syncHealth") != QStringLiteral("not-running")))
            || (pauseUnconfirmed && (background
                || object.value("consumerState") != QStringLiteral("pause-unconfirmed")
                || object.value("syncHealth") != QStringLiteral("not-running")))) return false;
        // Profile IDs, receipts, adapter authority and generation counters are
        // validated above but remain inside the Accounts/Emaild coordination
        // boundary. QML receives only state needed to present user policy.
        for (const auto &key : {"activationState", "backgroundEnabled",
                 "retainedProfile", "mailboxMetadataState"})
            result.insert(QString::fromLatin1(key), object.value(QLatin1String(key)).toVariant());
    }
    return true;
}

QString canonicalMailHost(QString host) {
    if (host.isEmpty() || host.size() > 253 || host != host.trimmed()
        || host.contains('/') || host.contains('\\') || host.contains('@')
        || host.contains('[') || host.contains(']')) return {};
    QHostAddress address;
    if (address.setAddress(host)) return address.scopeId().isEmpty() ? address.toString().toLower() : QString{};
    if (host.endsWith('.')) host.chop(1);
    const auto encoded = QUrl::toAce(host);
    if (encoded.isEmpty() || encoded.size() > 253) return {};
    const auto result = QString::fromLatin1(encoded).toLower();
    for (const auto &label : result.split('.', Qt::KeepEmptyParts)) {
        if (label.isEmpty() || label.size() > 63 || label.startsWith('-') || label.endsWith('-')) return {};
        for (const auto ch : label) if (!ch.isLetterOrNumber() && ch != '-') return {};
    }
    return result;
}

bool jsonPort(const QJsonValue &value, int &port) {
    if (!value.isDouble() || value.toDouble() < 1 || value.toDouble() > 65535
        || value.toDouble() != static_cast<int>(value.toDouble())) return false;
    port = value.toInt();
    return true;
}

bool mailEndpointProjection(const QJsonValue &value, const QString &protocol, QVariantMap &result) {
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    int port = 0;
    const auto host = object.value("host").toString();
    if (object.value("protocol") != protocol || !safeText(object.value("host"), 253)
        || canonicalMailHost(host) != host || !jsonPort(object.value("port"), port)
        || !memberOf(object.value("security"), {"implicit-tls", "starttls-required"})
        || !safeText(object.value("loginName"), 1024) || object.value("loginName").toString().contains(':')
        || object.value("authentication") != "password") return false;
    result = {{"protocol", protocol}, {"host", host}, {"port", port},
        {"security", object.value("security").toString()}, {"loginName", object.value("loginName").toString()},
        {"authentication", QStringLiteral("password")}};
    return true;
}

bool fixedMailEndpoints(const QString &provider, const QVariantMap &incoming, const QVariantMap &outgoing) {
    QString incomingHost, outgoingHost, outgoingSecurity;
    int outgoingPort = 465;
    if (provider == "icloud") {
        incomingHost = "imap.mail.me.com"; outgoingHost = "smtp.mail.me.com";
        outgoingPort = 587; outgoingSecurity = "starttls-required";
    } else if (provider == "yahoo") {
        incomingHost = "imap.mail.yahoo.com"; outgoingHost = "smtp.mail.yahoo.com";
        outgoingSecurity = "implicit-tls";
    } else if (provider == "fastmail") {
        incomingHost = "imap.fastmail.com"; outgoingHost = "smtp.fastmail.com";
        outgoingSecurity = "implicit-tls";
    } else if (provider == "mailbox") {
        incomingHost = "imap.mailbox.org"; outgoingHost = "smtp.mailbox.org";
        outgoingSecurity = "implicit-tls";
    } else {
        return QStringList{"nextcloud", "synology", "custom"}.contains(provider);
    }
    return incoming.value("host") == incomingHost && incoming.value("port") == 993
        && incoming.value("security") == "implicit-tls" && outgoing.value("host") == outgoingHost
        && outgoing.value("port") == outgoingPort && outgoing.value("security") == outgoingSecurity;
}

bool emailProjection(const QJsonValue &value, const QString &provider, QVariantMap &result) {
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    QVariantMap incoming, outgoing;
    if (!mailEndpointProjection(object.value("incoming"), "imap", incoming)
        || !mailEndpointProjection(object.value("outgoing"), "smtp", outgoing)
        || !fixedMailEndpoints(provider, incoming, outgoing)
        || !safeText(object.value("lastChecked"), 64)
        || !QDateTime::fromString(object.value("lastChecked").toString(), Qt::ISODateWithMs).isValid()) return false;
    result = {{"incoming", incoming}, {"outgoing", outgoing},
        {"lastChecked", object.value("lastChecked").toString()}};
    return true;
}

QString canonicalCollection(const QString &text) {
    if (text.isEmpty() || text.size() > 4096 || text != text.trimmed()) return {};
    QUrl url(text, QUrl::StrictMode);
    if (!safeHttps(text, false) || url.port(443) < 1 || url.port(443) > 65535
        || url.toEncoded().size() > 4096) return {};
    const auto encoded = url.path(QUrl::FullyEncoded).toLower();
    auto path = url.path(QUrl::FullyDecoded);
    if (!safeText(path, 4096, true) || path.contains('\\') || path.contains("//")
        || encoded.contains("%2f") || encoded.contains("%5c") || encoded.contains("%25")) return {};
    for (const auto &segment : path.split('/')) if (segment == "." || segment == "..") return {};
    if (path.isEmpty()) path = "/";
    else if (!path.endsWith('/')) path += '/';
    url.setPath(path);
    if (url.port() == 443) url.setPort(-1);
    const auto result = url.toString(QUrl::FullyEncoded);
    return safeHttps(result, false) && result.size() <= 4096 ? result : QString{};
}

bool decimalUint64(const QJsonValue &value) {
    if (value.isNull()) return true;
    if (!value.isString()) return false;
    const auto text = value.toString();
    if (text.isEmpty()) return true;
    static const QRegularExpression pattern(QStringLiteral("\\A(?:0|[1-9][0-9]{0,19})\\z"));
    if (!pattern.match(text).hasMatch()) return false;
    bool ok = false;
    text.toULongLong(&ok);
    return ok;
}

bool capabilityList(const QJsonValue &value, bool methods, QStringList &result) {
    if (!value.isArray() || value.toArray().size() > 32) return false;
    static const QRegularExpression compliance(QStringLiteral("\\A[!-~]{1,256}\\z"));
    static const QRegularExpression method(QStringLiteral("\\A[A-Z][A-Z0-9-]{0,31}\\z"));
    static const QSet<QString> allowedMethods{"COPY", "DELETE", "GET", "HEAD", "LOCK", "MKCOL",
        "MOVE", "OPTIONS", "PROPFIND", "PROPPATCH", "PUT", "UNLOCK"};
    for (const auto &entry : value.toArray()) {
        if (!entry.isString() || !(methods ? method : compliance).match(entry.toString()).hasMatch()
            || entry.toString().contains(',') || (!result.isEmpty() && result.last() >= entry.toString())
            || (methods && !allowedMethods.contains(entry.toString()))) return false;
        result.append(entry.toString());
    }
    return true;
}

bool filesRoot(const QString &provider, const QString &root, const QString &accountServer,
               const QString &loginName) {
    if (canonicalCollection(root) != root) return false;
    if (provider == "fastmail") return root == "https://myfiles.fastmail.com/";
    if (provider == "mailbox")
        return root == "https://dav.mailbox.org/servlet/webdav.infostore/Userstore/";
    if (provider == "nextcloud") {
        if (!safeText(loginName, 1024) || loginName.contains(':') || loginName.contains('/')
            || loginName.contains('\\') || loginName.contains('%') || loginName == "." || loginName == "..") return false;
        const QUrl base(accountServer, QUrl::StrictMode), endpoint(root, QUrl::StrictMode);
        auto basePath = base.path(QUrl::FullyDecoded);
        if (basePath.endsWith('/')) basePath.chop(1);
        const auto prefix = basePath + "/remote.php/dav/files/";
        const auto endpointPath = endpoint.path(QUrl::FullyDecoded);
        return !accountServer.isEmpty() && base.scheme() == endpoint.scheme() && base.host() == endpoint.host()
            && base.port(443) == endpoint.port(443) && endpointPath == prefix + loginName + '/';
    }
    return QStringList{"synology", "custom", "webdav"}.contains(provider);
}

bool filesProjection(const QJsonValue &value, const QString &provider, const QString &accountServer,
                     QVariantMap &result) {
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    const auto root = object.value("root").toString();
    const auto loginName = object.value("loginName").toString();
    QStringList compliance, methods;
    if (!safeText(object.value("root"), 4096) || !filesRoot(provider, root, accountServer, loginName)
        || !safeText(object.value("loginName"), 1024) || loginName.contains(':')
        || !safeText(object.value("displayName"), 256, true)
        || !capabilityList(object.value("davCompliance"), false, compliance)
        || !capabilityList(object.value("methods"), true, methods)
        || !decimalUint64(object.value("quotaAvailableBytes"))
        || !decimalUint64(object.value("quotaUsedBytes"))
        || !safeText(object.value("lastChecked"), 64)
        || !QDateTime::fromString(object.value("lastChecked").toString(), Qt::ISODateWithMs).isValid()) return false;
    result = {{"root", root}, {"loginName", loginName},
        {"displayName", object.value("displayName").toString()}, {"davCompliance", compliance},
        {"methods", methods}, {"quotaAvailableBytes", object.value("quotaAvailableBytes").isString()
            ? object.value("quotaAvailableBytes").toString() : QString{}},
        {"quotaUsedBytes", object.value("quotaUsedBytes").isString()
            ? object.value("quotaUsedBytes").toString() : QString{}},
        {"lastChecked", object.value("lastChecked").toString()}};
    return true;
}

bool registeredServiceProjection(const QJsonValue &value, const QString &provider,
                                 const QString &serviceKind, QVariantMap &result) {
    if (!value.isObject()) return false;
    const auto object = value.toObject();
    const auto adapter = object.value("adapter").toString();
    QString expectedAdapter;
    if (provider == "google") {
        if (serviceKind == "calendar") expectedAdapter = "google-calendar-api";
        else if (serviceKind == "email") expectedAdapter = "gmail-api";
        else if (serviceKind == "files") expectedAdapter = "google-drive-api";
    } else if (provider == "microsoft") {
        if (serviceKind == "calendar") expectedAdapter = "microsoft-graph-calendar";
        else if (serviceKind == "email") expectedAdapter = "microsoft-graph-mail";
        else if (serviceKind == "files") expectedAdapter = "microsoft-graph-files";
    } else if (provider == "fastmail" && serviceKind == "email") {
        expectedAdapter = "fastmail-jmap-mail";
    } else if (provider == "dropbox" && serviceKind == "files") {
        expectedAdapter = "dropbox-files-api";
    }
    const auto resourceId = object.value("resourceId").toString();
    if (expectedAdapter.isEmpty() || object.value("connectionMethod") != "provider-api"
        || adapter != expectedAdapter || !safeText(object.value("resourceId"), 1024, true)
        || ((provider == "fastmail" || provider == "dropbox") && resourceId.isEmpty())
        || resourceId.contains("://") || resourceId.contains('?') || resourceId.contains('#')
        || !safeText(object.value("displayName"), 256, true)
        || !object.value("authorizedOperations").isArray()
        || !safeText(object.value("lastChecked"), 64)
        || !QDateTime::fromString(object.value("lastChecked").toString(), Qt::ISODateWithMs).isValid()) return false;
    QStringList operations;
    for (const auto &entry : object.value("authorizedOperations").toArray()) {
        if (!entry.isString() || !QStringList{"read", "send", "write"}.contains(entry.toString())
            || (!operations.isEmpty() && operations.last() >= entry.toString())) return false;
        operations.append(entry.toString());
    }
    const QStringList expectedOperations = serviceKind == "email"
        ? QStringList{"read", "send", "write"} : QStringList{"read", "write"};
    if (operations != expectedOperations) return false;
    const auto available = object.contains("quotaAvailableBytes")
        ? object.value("quotaAvailableBytes") : QJsonValue(QJsonValue::Null);
    const auto used = object.contains("quotaUsedBytes")
        ? object.value("quotaUsedBytes") : QJsonValue(QJsonValue::Null);
    if (!decimalUint64(available) || !decimalUint64(used)
        || (serviceKind != "files" && (!available.isNull() || !used.isNull()))) return false;
    result = {{"connectionMethod", QStringLiteral("provider-api")}, {"adapter", adapter},
        {"resourceId", resourceId}, {"displayName", object.value("displayName").toString()},
        {"authorizedOperations", operations},
        {"quotaAvailableBytes", available.isString() ? available.toString() : QString{}},
        {"quotaUsedBytes", used.isString() ? used.toString() : QString{}},
        {"lastChecked", object.value("lastChecked").toString()}};
    return true;
}

bool companionServiceProjection(const QJsonValue &value, const QString &provider,
                                const QString &serviceKind, QVariantMap &result) {
    if (provider != QStringLiteral("proton") || !value.isObject()) return false;
    const auto object = value.toObject();
    const bool mail = serviceKind == QStringLiteral("email");
    const bool files = serviceKind == QStringLiteral("files");
    if (!mail && !files) return false;
    const QString adapter = object.value(QStringLiteral("adapter")).toString();
    const QString companionId = object.value(QStringLiteral("companionId")).toString();
    const QString version = object.value(QStringLiteral("version")).toString();
    const QString owner = object.value(QStringLiteral("sessionOwnerUid")).toString();
    const QString slot = object.value(QStringLiteral("sessionSlot")).toString();
    const QString binding = object.value(QStringLiteral("accountBinding")).toString();
    const QString resourceId = object.value(QStringLiteral("resourceId")).toString();
    static const QRegularExpression uidPattern(QStringLiteral("\\A(?:0|[1-9][0-9]{0,9})\\z"));
    static const QRegularExpression driveRootUid(QStringLiteral(
        "\\A(?:[A-Za-z0-9=_-]{88,108}|[A-Za-z0-9_-]{22})~"
        "(?:[A-Za-z0-9=_-]{88,108}|[A-Za-z0-9_-]{22})\\z"));
    bool ownerOk = false;
    owner.toULongLong(&ownerOk, 10);
    if (object.value(QStringLiteral("connectionMethod")) != QStringLiteral("official-companion")
        || object.value(QStringLiteral("credentialOwner")) != QStringLiteral("external-companion")
        || !ownerOk || !uidPattern.match(owner).hasMatch()
        || !safeText(object.value(QStringLiteral("resourceId")), 1024)
        || resourceId.contains(QStringLiteral("://"))
        || !safeText(object.value(QStringLiteral("displayName")), 256)
        || !safeText(object.value(QStringLiteral("lastChecked")), 64)
        || !QDateTime::fromString(object.value(QStringLiteral("lastChecked")).toString(), Qt::ISODateWithMs).isValid())
        return false;
    if (mail) {
        if (adapter != QStringLiteral("proton-mail-bridge") || companionId != adapter
            || !QStringList{QStringLiteral("3.26.0"), QStringLiteral("3.27.0")}.contains(version)
            || slot != QStringLiteral("default") || binding != QStringLiteral("verified-mailbox")
            || object.value(QStringLiteral("displayName")) != QStringLiteral("Proton Mail Bridge")) return false;
        QVariantMap incoming, outgoing;
        if (!mailEndpointProjection(object.value(QStringLiteral("incoming")), QStringLiteral("imap"), incoming)
            || !mailEndpointProjection(object.value(QStringLiteral("outgoing")), QStringLiteral("smtp"), outgoing)
            || incoming.value(QStringLiteral("host")) != QStringLiteral("127.0.0.1")
            || outgoing.value(QStringLiteral("host")) != QStringLiteral("127.0.0.1")
            || incoming.value(QStringLiteral("loginName")) != outgoing.value(QStringLiteral("loginName"))
            || resourceId != incoming.value(QStringLiteral("loginName"))) return false;
        result.insert(QStringLiteral("incoming"), incoming);
        result.insert(QStringLiteral("outgoing"), outgoing);
    } else if (adapter != QStringLiteral("proton-drive-cli") || companionId != adapter
        || version != QStringLiteral("0.8.0") || slot != QStringLiteral("auth-session")
        || binding != QStringLiteral("identity-unavailable")
        || object.value(QStringLiteral("displayName")) != QStringLiteral("Proton Drive")
        || !driveRootUid.match(resourceId).hasMatch()) return false;
    for (const auto &key : {"connectionMethod", "adapter", "companionId", "version",
             "sessionOwnerUid", "sessionSlot", "credentialOwner", "resourceId",
             "displayName", "accountBinding", "lastChecked"})
        result.insert(QString::fromLatin1(key), object.value(QLatin1String(key)).toVariant());
    return true;
}

bool experimentalServiceProjection(const QJsonValue &value, const QString &provider,
                                   const QString &serviceKind, QVariantMap &result) {
    if (provider != QStringLiteral("icloud") || serviceKind != QStringLiteral("files")
        || !value.isObject()) return false;
    const auto object = value.toObject();
    const auto resourceId = object.value(QStringLiteral("resourceId")).toString();
    static const QRegularExpression opaqueResource(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    if (object.value(QStringLiteral("connectionMethod")) != QStringLiteral("experimental-adapter")
        || object.value(QStringLiteral("adapter")) != QStringLiteral("rclone-icloud-drive")
        || object.value(QStringLiteral("version")) != QStringLiteral("1.75.1")
        || object.value(QStringLiteral("credentialOwner")) != QStringLiteral("hyprshelld-secret-service")
        || object.value(QStringLiteral("accountBinding")) != QStringLiteral("apple-account-verified")
        || object.value(QStringLiteral("displayName")) != QStringLiteral("iCloud Drive")
        || !opaqueResource.match(resourceId).hasMatch()
        || !memberOf(object.value(QStringLiteral("retentionMode")),
                     {"session-only", "primary-password-retained"})
        || !object.value(QStringLiteral("authorizedOperations")).isArray()
        || object.value(QStringLiteral("authorizedOperations")).toArray()
               != QJsonArray{QStringLiteral("drive-service-validation")}
        || !safeText(object.value(QStringLiteral("lastChecked")), 64)
        || !QDateTime::fromString(object.value(QStringLiteral("lastChecked")).toString(),
                                  Qt::ISODateWithMs).isValid()) return false;
    for (const auto &key : {"connectionMethod", "adapter", "version", "credentialOwner",
             "resourceId", "displayName", "accountBinding", "retentionMode", "lastChecked"})
        result.insert(QString::fromLatin1(key), object.value(QLatin1String(key)).toVariant());
    result.insert(QStringLiteral("authorizedOperations"),
                  QStringList{QStringLiteral("drive-service-validation")});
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
bool persistentOperation(const QString &operation) {
    return operation == "remove" || operation == "disconnect-calendars"
        || operation == "disconnect-email" || operation == "disconnect-files"
        || operation == "activate-emaild" || operation == "pause-emaild"
        || operation == "remove-emaild" || sharingOperation(operation);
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
            icloudDriveChallenge_.clear(); icloudDriveChallengeHint_.clear();
            owner_ = owner; available_ = false; storeReady_ = false; serverBusy_ = false;
            ++driveObservation_;
            driveAccess_.clear();
            driveAccessError_.clear();
            savingDriveAccess_ = false;
            emit driveAccessChanged();
            clearNotesAccess();
            notice_.clear();
            if (interrupted || active_) error_ = errorMessageFor("service-unavailable");
            emit changed();
            if (active_ && !owner.isEmpty()) refresh();
        });
    connection_.connect(name, path, name, QStringLiteral("SnapshotChanged"), this, SLOT(snapshotChanged(QString,QDBusMessage)));
    connection_.connect(name, path, name, QStringLiteral("AuthorizationRequired"), this, SLOT(authorizationRequired(QString,QString,QDBusMessage)));
    connection_.connect(name, path, name, QStringLiteral("ICloudDriveChallenge"), this,
        SLOT(icloudDriveChallengeRequired(QString,QString,QString,QDBusMessage)));
    connection_.connect(name, path, name, QStringLiteral("OperationFinished"), this, SLOT(operationFinished(QString,QString,QString,QDBusMessage)));
    connection_.connect(name, drivePath, driveInterface, "Changed", this, SLOT(refreshDriveAccess()));
    connection_.connect(name, notesPath, notesInterface, "Changed", this, SLOT(refreshNotesAccess()));
    deadline_.setParent(this);
    deadline_.setObjectName(QStringLiteral("accountOperationDeadline"));
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] {
        if (persistentOperation(operation_)) {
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

AccountsClient::~AccountsClient() { if (!persistentOperation(operation_)) cancelRemote(); }

void AccountsClient::setActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    if (!active_) clearNotesAccess();
    if (!active_ && !persistentOperation(operation_)) cancel();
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
        if (!version.isDouble() || (version.toDouble() != 1.0 && version.toDouble() != 2.0
                && version.toDouble() != 3.0 && version.toDouble() != 4.0
                && version.toDouble() != 5.0 && version.toDouble() != 6.0)) return false;
        acceptedServiceModelVersion = version.toInt();
    }
    if (object.value("version").toInt() != 1 || (state != "ready" && state != "unavailable")
        || (object.contains("googleAvailable") && !object.value("googleAvailable").isBool())
        || (object.contains("microsoftAvailable") && !object.value("microsoftAvailable").isBool())
        || (object.contains("fastmailAvailable") && !object.value("fastmailAvailable").isBool())
        || (object.contains("dropboxAvailable") && !object.value("dropboxAvailable").isBool())
        || (object.contains("protonMailAvailable") && !object.value("protonMailAvailable").isBool())
        || (object.contains("protonDriveAvailable") && !object.value("protonDriveAvailable").isBool())
        || (object.contains("icloudDriveAvailable") && !object.value("icloudDriveAvailable").isBool())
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
        const bool v2 = acceptedServiceModelVersion >= 2;
        const bool v3 = acceptedServiceModelVersion >= 3;
        const bool v4 = acceptedServiceModelVersion >= 4;
        const bool v5 = acceptedServiceModelVersion >= 5;
        const bool v6 = acceptedServiceModelVersion >= 6;
        const bool calendarProvider = QStringList{"nextcloud", "icloud", "yahoo", "fastmail", "caldav"}.contains(provider);
        const bool v2Provider = QStringList{"mailbox", "synology", "custom", "webdav"}.contains(provider);
        const bool servicePrimary = v2 && account.value("server").toString().isEmpty()
            && (QStringList{"icloud", "yahoo", "fastmail", "mailbox", "synology", "custom", "webdav"}.contains(provider)
                || (v4 && provider == QStringLiteral("proton")));
        if (QUuid(id).isNull() || ids.contains(id)
            || (!QStringList{"nextcloud", "google", "microsoft", "fastmail", "icloud", "yahoo", "caldav"}.contains(provider)
                && !(v2 && v2Provider) && !(v3 && provider == "dropbox")
                && !(v4 && provider == "proton"))
            || (account.contains("calendarOnly") && !account.value("calendarOnly").isBool())
            || (calendarOnly && !calendarProvider) || (servicePrimary && calendarOnly)
            || (!safeText(account.value("server"), 2048, servicePrimary)
                || (!servicePrimary && !safeHttps(account.value("server").toString(), false)))
            || (provider == "google" && account.value("server") != "https://accounts.google.com")
            || (provider == "microsoft" && !microsoftIssuer(account.value("server").toString()))
            || (provider == "dropbox" && account.value("server") != "https://api.dropboxapi.com")
            || (provider == "fastmail" && !servicePrimary
                && (calendarOnly ? account.value("server") != "https://caldav.fastmail.com"
                    : account.value("server") != "https://api.fastmail.com"
                        || !fastmailIdentity(account.value("identity").toString())))
            || (provider == "icloud" && !servicePrimary
                && (!calendarOnly || account.value("server") != "https://caldav.icloud.com"))
            || (provider == "yahoo" && !servicePrimary
                && (!calendarOnly || account.value("server") != "https://caldav.calendar.yahoo.com"))
            || (provider == "caldav" && !calendarOnly)
            || (v2Provider && !servicePrimary && !calendarOnly)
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
        bool registeredCalendar = false;
        if (!calendar.isNull() && !calendar.isUndefined()) {
            QVariantMap projection;
            registeredCalendar = v3 && calendar.isObject()
                && calendar.toObject().value("connectionMethod") == "provider-api";
            if (registeredCalendar) {
                if (calendarOnly || !registeredServiceProjection(calendar, provider, "calendar", projection)) return false;
            } else if (!calendarProvider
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
        if (registeredCalendar && (sharing.value("enabled").toBool()
                || sharing.value("status").toString() != "off"
                || !sharing.value("errorCode").toString().isEmpty())) return false;
        row.insert("calendarSharing", sharing);
        if (v2) {
            if (!account.contains("email") || !account.contains("files")) return false;
            const auto email = account.value("email");
            const bool hasEmail = !email.isNull() && !email.isUndefined();
            if (hasEmail) {
                QVariantMap projection;
                const bool companion = v4 && email.isObject()
                    && email.toObject().value("connectionMethod") == "official-companion";
                const bool registered = v3 && email.isObject()
                    && email.toObject().value("connectionMethod") == "provider-api";
                if (companion ? !companionServiceProjection(email, provider, "email", projection)
                    : registered ? !registeredServiceProjection(email, provider, "email", projection)
                                 : !emailProjection(email, provider, projection)) return false;
                if (companion && projection.value(QStringLiteral("resourceId")).toString()
                        != account.value(QStringLiteral("identity")).toString()) return false;
                row.insert("email", projection);
            } else {
                row.insert("email", QVariant());
            }
            const auto files = account.value("files");
            const bool hasFiles = !files.isNull() && !files.isUndefined();
            if (hasFiles) {
                QVariantMap projection;
                const bool companion = v4 && files.isObject()
                    && files.toObject().value("connectionMethod") == "official-companion";
                const bool experimental = v5 && files.isObject()
                    && files.toObject().value("connectionMethod") == "experimental-adapter";
                const bool registered = v3 && files.isObject()
                    && files.toObject().value("connectionMethod") == "provider-api";
                if (experimental ? !experimentalServiceProjection(files, provider, "files", projection)
                    : companion ? !companionServiceProjection(files, provider, "files", projection)
                    : registered ? !registeredServiceProjection(files, provider, "files", projection)
                                 : !filesProjection(files, provider, account.value("server").toString(), projection)) return false;
                if (companion && projection.value(QStringLiteral("resourceId")).toString()
                        != account.value(QStringLiteral("identity")).toString()) return false;
                row.insert("files", projection);
            } else {
                row.insert("files", QVariant());
            }
            if (servicePrimary && !hasEmail && !hasFiles) return false;
        } else {
            row.insert("email", QVariant());
            row.insert("files", QVariant());
        }
        QVariantMap services;
        if (acceptedServiceModelVersion > 0) {
            if (!account.value("services").isObject()) return false;
            const auto serviceObject = account.value("services").toObject();
            for (const auto &serviceName : {"calendar", "email", "files"}) {
                QVariantMap service;
                if (!serviceProjection(serviceObject.value(QLatin1String(serviceName)), service,
                        acceptedServiceModelVersion >= 2 && (QString::fromLatin1(serviceName) != "calendar"
                            || registeredCalendar), acceptedServiceModelVersion >= 3,
                        acceptedServiceModelVersion >= 4,
                        acceptedServiceModelVersion >= 5
                            && provider == QStringLiteral("icloud")
                            && QString::fromLatin1(serviceName) == QStringLiteral("files"),
                        v6 && QString::fromLatin1(serviceName) == QStringLiteral("email"))) return false;
                services.insert(QString::fromLatin1(serviceName), service);
            }
        } else {
            services = legacyServices(row, object.value("caldavAvailable").toBool(), object.value("calendarSharingAvailable").toBool());
        }
        if (v5 && provider == QStringLiteral("icloud")) {
            const auto filesService = services.value(QStringLiteral("files")).toMap();
            if (filesService.value(QStringLiteral("providerCapability")) != QStringLiteral("conditional")
                || filesService.value(QStringLiteral("implementation")) != QStringLiteral("experimental"))
                return false;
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
    dropboxAvailable_ = object.value("dropboxAvailable").toBool();
    protonMailAvailable_ = object.value("protonMailAvailable").toBool();
    protonDriveAvailable_ = object.value("protonDriveAvailable").toBool();
    icloudDriveAvailable_ = object.value("icloudDriveAvailable").toBool();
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
                    icloudDriveChallenge_.clear(); icloudDriveChallengeHint_.clear();
                    error_ = errorMessageFor("service-unavailable");
                    clearNotesAccess();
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
            icloudDriveChallenge_.clear(); icloudDriveChallengeHint_.clear();
            error_ = errorMessageFor(reply.isError() ? "service-unavailable" : "incompatible");
        } else {
            owner_ = requestedOwner.isEmpty() ? sender : requestedOwner;
            refreshDriveAccess();
            if (storeReady_ && requestId_.isEmpty() && !preserveError) error_.clear();
        }
        refreshNotesAccess();
        emit changed();
    });
}

void AccountsClient::snapshotChanged(const QString &json, const QDBusMessage &message) {
    if (owner_.isEmpty() || message.service() != owner_ || (!active_ && requestId_.isEmpty())) return;
    ++observation_;
    if (!acceptSnapshot(json)) {
        available_ = false; storeReady_ = false; error_ = errorMessageFor("incompatible");
        icloudDriveChallenge_.clear(); icloudDriveChallengeHint_.clear();
        if (!persistentOperation(operation_)) { cancelRemote(); deadline_.stop(); requestId_.clear(); operation_.clear(); operationProvider_.clear(); }
    }
    refreshNotesAccess();
    emit changed();
}

void AccountsClient::refreshDriveAccess()
{
    // This interface is optional on a mixed installation. An unavailable
    // Files consumer never invalidates the version 6 accounts snapshot.
    if (!active_ || !available_ || !storeReady_ || owner_.isEmpty() || savingDriveAccess_)
        return;
    const auto serial = ++driveObservation_;
    const auto request = QDBusMessage::createMethodCall(owner_, drivePath, driveInterface, "Status");
    auto *watch = new QDBusPendingCallWatcher(connection_.asyncCall(request, 5000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, serial](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QByteArray> reply = *call;
        call->deleteLater();
        if (serial != driveObservation_ || !active_)
            return;
        QVariantMap rows;
        const auto data = reply.isError() ? QByteArray{} : reply.value();
        const auto object = data.size() <= 32768 ? QJsonDocument::fromJson(data).object() : QJsonObject{};
        static const QRegularExpression revision("^[0-9a-f]{64}$");
        for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
            const auto row = it.value().toObject();
            if (object.size() > 32 || !canonicalUuid(it.key()) || row.size() != 2
                || !row.value("visible").isBool()
                || !revision.match(row.value("revision").toString()).hasMatch()) {
                rows.clear();
                break;
            }
            rows.insert(it.key(), row.toVariantMap());
        }
        driveAccess_ = rows;
        emit driveAccessChanged();
    });
}

void AccountsClient::setDriveVisible(const QString &accountId, const QString &revision, bool enabled)
{
    const auto state = driveAccess_.value(accountId).toMap();
    if (!canOperate() || !hasAccount(accountId, false) || savingDriveAccess_ || revision.isEmpty()
        || state.value("revision").toString() != revision || state.value("visible").toBool() == enabled)
        return;
    auto request = QDBusMessage::createMethodCall(owner_, drivePath, driveInterface, "SetVisible");
    request << accountId << revision << enabled;
    savingDriveAccess_ = true;
    driveAccessError_.clear();
    const auto serial = ++driveObservation_;
    emit driveAccessChanged();
    auto *watch = new QDBusPendingCallWatcher(connection_.asyncCall(request, 5000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, serial](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<bool> reply = *call;
        call->deleteLater();
        if (serial != driveObservation_) return;
        savingDriveAccess_ = false;
        if (reply.isError() || !reply.value())
            driveAccessError_ = tr("Drive access could not be confirmed. Check the account and try again.");
        emit driveAccessChanged();
        refreshDriveAccess();
    });
}

void AccountsClient::clearNotesAccess()
{
    ++notesObservation_;
    savingNotesAccess_ = false;
    notesAccess_.clear();
    notesAccessError_.clear();
    emit notesAccessChanged();
}

void AccountsClient::setNotesAccountId(const QString &accountId)
{
    if (notesAccountId_ == accountId) return;
    notesAccountId_ = accountId;
    clearNotesAccess();
    refreshNotesAccess();
}

bool AccountsClient::selectedNotesIdentity(bool enabling) const
{
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id").toString() != notesAccountId_) continue;
        if (row.value("removalPending").toBool() || row.value("lastChecked").toString().isEmpty())
            return false;
        if (row.value("provider") == "nextcloud")
            return !row.value("calendarOnly").toBool();
        // Only emailProjection supplies a checked IMAP endpoint for Fastmail.
        // Keep revocation available even when Email needs to reconnect.
        const auto email = row.value("email").toMap();
        const auto service = row.value("services").toMap().value("email").toMap();
        return row.value("provider") == "fastmail" && email.contains("incoming")
            && (!enabling || service.value("authorization") == "authorized");
    }
    return false;
}

void AccountsClient::refreshNotesAccess(bool changeFailed)
{
    // Calendar and Email also use AccountsClient. Only Online Accounts selects
    // an identity for this separate Settings permission.
    if (notesAccountId_.isEmpty()) return;
    if (!active_ || !available_ || !storeReady_ || owner_.isEmpty() || !selectedNotesIdentity()) {
        clearNotesAccess();
        return;
    }
    if (savingNotesAccess_) return;
    const auto serial = ++notesObservation_;
    const auto request = QDBusMessage::createMethodCall(owner_, notesPath, notesInterface, "Status");
    auto *watch = new QDBusPendingCallWatcher(connection_.asyncCall(request, 5000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, serial, changeFailed](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QByteArray> reply = *call;
        call->deleteLater();
        if (serial != notesObservation_) return;
        const auto data = reply.isError() ? QByteArray{} : reply.value();
        const auto document = data.size() <= 32768 ? QJsonDocument::fromJson(data) : QJsonDocument{};
        const auto object = document.object();
        const auto row = object.value(notesAccountId_).toObject();
        static const QRegularExpression revision(R"(\A[0-9a-f]{64}\z)");
        notesAccess_.clear();
        notesAccessError_.clear();
        if (object.size() <= 32 && canonicalUuid(notesAccountId_) && row.size() == 2
            && row.value("enabled").isBool() && revision.match(row.value("revision").toString()).hasMatch())
            notesAccess_ = row.toVariantMap();
        else if (!document.isObject() || object.size() > 32 || object.contains(notesAccountId_))
            notesAccessError_ = tr("Could not check Notes access. Reload accounts to try again.");
        if (changeFailed)
            notesAccessError_ = tr("Could not confirm the change to Notes access. Check this account and try again.");
        emit notesAccessChanged();
    });
}

void AccountsClient::setNotesEnabled(const QString &accountId, const QString &revision, bool enabled)
{
    if (!canOperate() || savingNotesAccess_ || accountId != notesAccountId_
        || !hasAccount(accountId, false) || !selectedNotesIdentity(enabled)
        || revision.isEmpty() || notesAccess_.value("revision").toString() != revision
        || notesAccess_.value("enabled").toBool() == enabled)
        return;
    auto request = QDBusMessage::createMethodCall(owner_, notesPath, notesInterface, "SetEnabled");
    request << accountId << revision << enabled;
    const auto serial = ++notesObservation_;
    savingNotesAccess_ = true;
    notesAccessError_.clear();
    notesAccess_.clear();
    emit notesAccessChanged();
    auto *watch = new QDBusPendingCallWatcher(connection_.asyncCall(request, 5000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, serial](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<bool> reply = *call;
        call->deleteLater();
        if (serial != notesObservation_) return;
        savingNotesAccess_ = false;
        refreshNotesAccess(reply.isError() || !reply.value());
    });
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
    beginOperation(reconnectAccountId.isEmpty() ? "add" : "reconnect", "BeginGoogle", {reconnectAccountId}, "google");
}

void AccountsClient::beginMicrosoft(const QString &reconnectAccountId) {
    if (!canOperate()) return;
    if (!microsoftAvailable()) { error_ = errorMessageFor("microsoft-registration-unavailable"); emit changed(); return; }
    if (!reconnectAccountId.isEmpty() && !hasAccount(reconnectAccountId, false, "microsoft")) return;
    beginOperation(reconnectAccountId.isEmpty() ? "add" : "reconnect", "BeginMicrosoft", {reconnectAccountId}, "microsoft");
}

void AccountsClient::beginFastmail(const QString &reconnectAccountId) {
    if (!canOperate()) return;
    if (!fastmailAvailable()) { error_ = errorMessageFor("fastmail-registration-unavailable"); emit changed(); return; }
    if (!reconnectAccountId.isEmpty() && !hasAccount(reconnectAccountId, false, "fastmail")) return;
    beginOperation(reconnectAccountId.isEmpty() ? "add" : "reconnect", "BeginFastmail", {reconnectAccountId}, "fastmail");
}

void AccountsClient::authorizeService(const QString &accountId, const QString &serviceKind) {
    if (!canOperate() || !QStringList{"calendar", "email", "files"}.contains(serviceKind)) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id") != accountId || row.value("busy").toBool()
            || row.value("removalPending").toBool()) continue;
        const auto provider = row.value("provider").toString();
        if (!QStringList{"google", "microsoft", "fastmail"}.contains(provider)
            || (provider == "fastmail" && serviceKind != "email")) return;
        const bool providerAvailable = provider == "google" ? googleAvailable()
            : provider == "microsoft" ? microsoftAvailable() : fastmailAvailable();
        if (!providerAvailable) {
            error_ = errorMessageFor(provider == "microsoft" ? "microsoft-registration-unavailable"
                : provider == "fastmail" ? "fastmail-registration-unavailable" : "provider-unavailable");
            emit changed();
            return;
        }
        beginOperation("authorize-" + serviceKind, "BeginServiceAuthorization",
                       {accountId, serviceKind}, provider);
        return;
    }
}

void AccountsClient::beginDropboxFiles(const QString &reconnectAccountId) {
    if (!canOperate()) return;
    if (!dropboxAvailable()) { error_ = errorMessageFor("dropbox-registration-unavailable"); emit changed(); return; }
    if (!reconnectAccountId.isEmpty() && !hasAccount(reconnectAccountId, false, "dropbox")) return;
    beginOperation(reconnectAccountId.isEmpty() ? "add-dropbox" : "reconnect-dropbox",
                   "BeginDropboxFiles", {reconnectAccountId}, "dropbox");
}

void AccountsClient::beginProtonBridgeEmail(const QString &reconnectAccountId,
                                            const QString &mailboxIdentity,
                                            const QString &bridgePassword,
                                            int imapPort, const QString &imapSecurity,
                                            int smtpPort, const QString &smtpSecurity,
                                            const QString &certificateSha256) {
    if (!canOperate()) return;
    static const QRegularExpression fingerprint(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    if (!protonMailAvailable() || !safeText(mailboxIdentity, 1024)
        || mailboxIdentity.contains(u':') || !safeText(bridgePassword, 4096)
        || imapPort < 1 || imapPort > 65535 || smtpPort < 1 || smtpPort > 65535
        || !QStringList{QStringLiteral("implicit-tls"), QStringLiteral("starttls-required")}.contains(imapSecurity)
        || !QStringList{QStringLiteral("implicit-tls"), QStringLiteral("starttls-required")}.contains(smtpSecurity)
        || !fingerprint.match(certificateSha256).hasMatch()) {
        error_ = protonMailAvailable()
            ? tr("Enter the Bridge mailbox, generated password, exact ports, encryption modes and complete certificate fingerprint.")
            : errorMessageFor(QStringLiteral("companion-unavailable"));
        emit changed();
        return;
    }
    if (!reconnectAccountId.isEmpty() && !hasAccount(reconnectAccountId, false, QStringLiteral("proton"))) return;
    beginOperation(reconnectAccountId.isEmpty() ? QStringLiteral("connect-proton-email")
                                                : QStringLiteral("reconnect-proton-email"),
        QStringLiteral("BeginProtonBridgeEmail"), {reconnectAccountId, mailboxIdentity,
            bridgePassword, imapPort, imapSecurity, smtpPort, smtpSecurity, certificateSha256},
        QStringLiteral("proton"));
}

void AccountsClient::beginProtonDriveFiles(const QString &reconnectAccountId) {
    if (!canOperate()) return;
    if (!protonDriveAvailable()) {
        error_ = errorMessageFor(QStringLiteral("companion-unavailable"));
        emit changed();
        return;
    }
    if (!reconnectAccountId.isEmpty() && !hasAccount(reconnectAccountId, false, QStringLiteral("proton"))) return;
    beginOperation(reconnectAccountId.isEmpty() ? QStringLiteral("connect-proton-files")
                                                : QStringLiteral("reconnect-proton-files"),
        QStringLiteral("BeginProtonDriveFiles"), {reconnectAccountId}, QStringLiteral("proton"));
}

void AccountsClient::beginICloudDriveFiles(const QString &accountId, const QString &appleAccount,
                                           const QString &primaryPassword,
                                           bool retainPrimaryPassword) {
    if (!canOperate() || !hasAccount(accountId, false, QStringLiteral("icloud"))) return;
    if (serviceModelVersion_ < 5 || !icloudDriveAvailable()) {
        error_ = errorMessageFor(QStringLiteral("icloud-drive-unavailable"));
        emit changed();
        return;
    }
    bool reconnect = false;
    bool retainedPasswordAvailable = false;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("id")) == accountId) {
            const auto files = row.value(QStringLiteral("files")).toMap();
            reconnect = files.value(QStringLiteral("connectionMethod"))
                == QStringLiteral("experimental-adapter");
            retainedPasswordAvailable = reconnect
                && files.value(QStringLiteral("retentionMode"))
                    == QStringLiteral("primary-password-retained");
            break;
        }
    }
    if (!safeText(appleAccount, 254) || appleAccount != appleAccount.trimmed()
        || appleAccount.count(u'@') != 1 || appleAccount.startsWith(u'@')
        || appleAccount.endsWith(u'@') || appleAccount.contains(u':')
        || appleAccount.contains(u'[') || appleAccount.contains(u']')
        || appleAccount.contains(u'=')
        || (primaryPassword.isEmpty() ? !retainedPasswordAvailable
                                      : !safeText(primaryPassword, 1024)
                                          || primaryPassword.toUtf8().size() > 1024)) {
        error_ = retainedPasswordAvailable
            ? tr("Enter the Apple Account used by this saved iCloud connection. You may use its retained primary password or enter a replacement; an app-specific password does not authorize Drive.")
            : tr("Enter the Apple Account used by this saved iCloud connection and its primary account password. Do not enter an app-specific password.");
        emit changed();
        return;
    }
    beginOperation(reconnect ? QStringLiteral("reconnect-icloud-files")
                             : QStringLiteral("connect-icloud-files"),
        QStringLiteral("BeginICloudDriveFiles"),
        {accountId, appleAccount, primaryPassword, retainPrimaryPassword}, QStringLiteral("icloud"));
}

void AccountsClient::submitICloudDriveChallenge(const QString &response) {
    if (!active_ || !available_ || !storeReady_ || owner_.isEmpty() || requestId_.isEmpty()
        || !QStringList{QStringLiteral("connect-icloud-files"),
                        QStringLiteral("reconnect-icloud-files")}.contains(operation_)
        || icloudDriveChallenge_.isEmpty()) return;
    static const QRegularExpression sixDigits(QStringLiteral("\\A[0-9]{6}\\z"));
    const bool smsSwitch = response == QStringLiteral("sms")
        && icloudDriveChallenge_ == QStringLiteral("two-factor")
        && icloudDriveChallengeHint_ == QStringLiteral("sms-available");
    if (!smsSwitch && !sixDigits.match(response).hasMatch()) return;
    const auto id = requestId_;
    const auto owner = owner_;
    // Retire the submitted prompt before dispatch. A following challenge may
    // arrive before the method reply and must not be erased by that reply.
    icloudDriveChallenge_.clear();
    icloudDriveChallengeHint_.clear();
    emit changed();
    auto message = request(owner, QStringLiteral("SubmitICloudDriveChallenge"), {id, response});
    message.setAutoStartService(false);
    auto *pending = new QDBusPendingCallWatcher(connection_.asyncCall(message, 5000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this,
        [this, id, owner](QDBusPendingCallWatcher *call) {
            const QDBusPendingReply<bool> reply = *call;
            call->deleteLater();
            if (id != requestId_ || owner != owner_) return;
            if (reply.isError() || !reply.value()) {
                cancellationError_ = QStringLiteral("invalid-request");
                cancel();
                return;
            }
            deadline_.start(5 * 60 * 1000);
            emit changed();
        });
}

void AccountsClient::clearICloudDrivePrompt() {
    if (!requestId_.isEmpty() || icloudDriveChallenge_.isEmpty()) return;
    icloudDriveChallenge_.clear();
    icloudDriveChallengeHint_.clear();
    emit changed();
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
    if (!canOperate() || !hasAccount(accountId, false)) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        const auto calendar = row.value("calendar").toMap();
        if (row.value("id") == accountId && !calendar.isEmpty()) {
            const bool registered = calendar.value("connectionMethod") == "provider-api";
            if (!registered && !caldavAvailable()) return;
            beginOperation("check-calendars", "CheckCalendars", {accountId},
                           registered ? row.value("provider").toString() : QStringLiteral("caldav"));
            return;
        }
    }
}

void AccountsClient::disconnectCalendars(const QString &accountId) {
    if (!canOperate() || !hasAccount(accountId, false)) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        const auto calendar = row.value("calendar").toMap();
        if (row.value("id") == accountId && !row.value("calendarOnly").toBool()
            && calendar.value("connectionMethod") == "provider-api") {
            beginOperation("disconnect-calendars", "DisconnectCalendars", {accountId});
            return;
        }
    }
}

void AccountsClient::setCalendarSharing(const QString &accountId, bool enabled) {
    if (!canOperate() || !hasAccount(accountId, false) || (enabled && !calendarSharingAvailable())) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id") != accountId || row.value("calendar").toMap().isEmpty()
            || row.value("calendar").toMap().value("connectionMethod") == "provider-api") continue;
        // A retry may request the saved value again after an unconfirmed pause
        // or unavailable backend. The service issues a new generation.
        beginOperation(enabled ? "enable-calendar-sharing" : "pause-calendar-sharing", "SetCalendarSharing", {accountId, enabled});
        return;
    }
}

void AccountsClient::beginMailPassword(const QString &accountId, const QString &provider,
                                       const QString &incomingHost, int incomingPort,
                                       const QString &incomingSecurity, const QString &incomingLogin,
                                       const QString &incomingPassword, const QString &outgoingHost,
                                       int outgoingPort, const QString &outgoingSecurity,
                                       const QString &outgoingLogin, const QString &outgoingPassword) {
    if (!canOperate()) return;
    const QStringList providers{"icloud", "yahoo", "fastmail", "mailbox", "synology", "custom", "nextcloud"};
    const auto canonicalIncomingHost = canonicalMailHost(incomingHost);
    const auto canonicalOutgoingHost = canonicalMailHost(outgoingHost);
    QVariantMap incoming{{"host", canonicalIncomingHost}, {"port", incomingPort}, {"security", incomingSecurity}};
    QVariantMap outgoing{{"host", canonicalOutgoingHost}, {"port", outgoingPort}, {"security", outgoingSecurity}};
    if (!providers.contains(provider) || canonicalIncomingHost.isEmpty() || canonicalOutgoingHost.isEmpty()
        || incomingPort < 1 || incomingPort > 65535 || outgoingPort < 1 || outgoingPort > 65535
        || !QStringList{"implicit-tls", "starttls-required"}.contains(incomingSecurity)
        || !QStringList{"implicit-tls", "starttls-required"}.contains(outgoingSecurity)
        || !safeText(incomingLogin, 1024) || incomingLogin.contains(':')
        || !safeText(outgoingLogin, 1024) || outgoingLogin.contains(':')
        || !safeText(incomingPassword, 4096) || !safeText(outgoingPassword, 4096)
        || !fixedMailEndpoints(provider, incoming, outgoing)) {
        error_ = tr("Enter valid encrypted IMAP and SMTP settings, account logins and app passwords.");
        emit changed();
        return;
    }
    bool accountMatches = accountId.isEmpty();
    if (!accountId.isEmpty()) {
        for (const auto &value : accounts_) {
            const auto row = value.toMap();
            if (row.value("id") == accountId && row.value("provider") == provider
                && !row.value("busy").toBool() && !row.value("removalPending").toBool()) {
                accountMatches = true;
                break;
            }
        }
    }
    if (!accountMatches || (provider == "nextcloud" && accountId.isEmpty())) return;
    beginOperation("connect-email", "BeginMailPassword", {accountId, provider,
        canonicalIncomingHost, incomingPort, incomingSecurity, incomingLogin, incomingPassword,
        canonicalOutgoingHost, outgoingPort, outgoingSecurity, outgoingLogin, outgoingPassword});
}

void AccountsClient::checkEmail(const QString &accountId) {
    if (!canOperate() || !hasAccount(accountId, false)) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id") == accountId && !row.value("email").toMap().isEmpty()) {
            beginOperation("check-email", "CheckEmail", {accountId});
            return;
        }
    }
}

void AccountsClient::disconnectEmail(const QString &accountId) {
    if (!canOperate() || !hasAccount(accountId, false)) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id") == accountId && !row.value("email").toMap().isEmpty()) {
            beginOperation("disconnect-email", "DisconnectEmail", {accountId});
            return;
        }
    }
}

void AccountsClient::setEmailConsumerState(const QString &accountId,
                                           const QString &activationState,
                                           bool backgroundEnabled) {
    if (!canOperate() || serviceModelVersion_ < 6 || !hasAccount(accountId, false)
        || !QStringList{QStringLiteral("active"), QStringLiteral("paused"),
                        QStringLiteral("off")}.contains(activationState)
        || (activationState != QStringLiteral("active") && backgroundEnabled)) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value(QStringLiteral("id")) != accountId
            || row.value(QStringLiteral("email")).toMap().isEmpty()) continue;
        const auto email = row.value(QStringLiteral("services")).toMap()
            .value(QStringLiteral("email")).toMap();
        const auto current = email.value(QStringLiteral("activationState")).toString();
        if (current.isEmpty() || (activationState == QStringLiteral("paused")
            && current == QStringLiteral("off"))
            || (activationState == QStringLiteral("off")
                && current == QStringLiteral("off"))) return;
        const QString operation = activationState == QStringLiteral("active")
            ? QStringLiteral("activate-emaild")
            : activationState == QStringLiteral("paused")
                ? QStringLiteral("pause-emaild") : QStringLiteral("remove-emaild");
        beginOperation(operation, QStringLiteral("SetEmailConsumerState"),
                       {accountId, activationState, backgroundEnabled});
        return;
    }
}

void AccountsClient::connectFiles(const QString &accountId, const QString &provider,
                                  const QString &server, const QString &loginName,
                                  const QString &appPassword) {
    if (!canOperate()) return;
    const auto canonicalProvider = provider == "custom" ? QStringLiteral("webdav") : provider;
    if (!QStringList{"nextcloud", "fastmail", "mailbox", "synology", "webdav"}.contains(canonicalProvider)) {
        error_ = tr("Choose a supported files provider."); emit changed(); return;
    }
    bool accountMatches = accountId.isEmpty();
    if (!accountId.isEmpty()) {
        for (const auto &value : accounts_) {
            const auto row = value.toMap();
            const auto accountProvider = row.value("provider").toString();
            const bool providerMatches = accountProvider == canonicalProvider
                || ((accountProvider == "custom" || accountProvider == "webdav") && canonicalProvider == "webdav");
            if (row.value("id") == accountId && providerMatches && !row.value("busy").toBool()
                && !row.value("removalPending").toBool()) {
                accountMatches = true;
                break;
            }
        }
    }
    if (!accountMatches || (canonicalProvider == "nextcloud" && accountId.isEmpty())) return;

    QString canonicalServer;
    if (canonicalProvider == "nextcloud") {
        if (!server.isEmpty() || !loginName.isEmpty() || !appPassword.isEmpty()) {
            error_ = tr("Nextcloud Files uses the saved Nextcloud sign-in. Reload the account and try again.");
            emit changed(); return;
        }
    } else if (canonicalProvider == "fastmail" || canonicalProvider == "mailbox") {
        if (!server.isEmpty() || !safeText(loginName, 1024) || loginName.contains(':')
            || !safeText(appPassword, 4096)) {
            error_ = tr("Enter the account login and an app password; this provider uses its fixed secure files address.");
            emit changed(); return;
        }
    } else {
        canonicalServer = canonicalCollection(server);
        if (canonicalServer.isEmpty() || !safeText(loginName, 1024) || loginName.contains(':')
            || !safeText(appPassword, 4096)) {
            error_ = tr("Enter a full HTTPS WebDAV collection address, account login and app password.");
            emit changed(); return;
        }
    }
    beginOperation("connect-files", "ConnectFiles",
        {accountId, canonicalProvider, canonicalServer, loginName, appPassword});
}

void AccountsClient::checkFiles(const QString &accountId) {
    if (!canOperate() || !hasAccount(accountId, false)) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id") == accountId && !row.value("files").toMap().isEmpty()) {
            beginOperation("check-files", "CheckFiles", {accountId},
                           row.value("provider").toString());
            return;
        }
    }
}

void AccountsClient::disconnectFiles(const QString &accountId) {
    if (!canOperate() || !hasAccount(accountId, false)) return;
    for (const auto &value : accounts_) {
        const auto row = value.toMap();
        if (row.value("id") == accountId && !row.value("files").toMap().isEmpty()) {
            beginOperation("disconnect-files", "DisconnectFiles", {accountId});
            return;
        }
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
    icloudDriveChallenge_.clear(); icloudDriveChallengeHint_.clear();
    args.prepend(id);
    const bool browserAuthorization = operation == "add" || operation == "reconnect"
        || operation == "add-dropbox" || operation == "reconnect-dropbox"
        || operation.startsWith("authorize-");
    const bool icloudAuthorization = operation == QStringLiteral("connect-icloud-files")
        || operation == QStringLiteral("reconnect-icloud-files");
    deadline_.start(browserAuthorization ? 21 * 60 * 1000
        : icloudAuthorization ? 10 * 60 * 1000 : 90 * 1000);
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
            const auto errorName = reply.isError() ? reply.error().name() : QString{};
            const auto code = errorName.endsWith(QStringLiteral(".InvalidRequest"))
                ? QStringLiteral("invalid-request")
                : errorName.endsWith(QStringLiteral(".DependentService"))
                ? QStringLiteral("dependent-service")
                : errorName.endsWith(QStringLiteral(".DuplicateAccount"))
                ? QStringLiteral("duplicate-account")
                : errorName.endsWith(QStringLiteral(".ReconnectRequired"))
                ? QStringLiteral("fastmail-renewal-uncertain")
                : errorName.endsWith(QStringLiteral(".ProviderUnavailable"))
                    && operationProvider_ == QStringLiteral("icloud")
                    && (operation_ == QStringLiteral("connect-icloud-files")
                        || operation_ == QStringLiteral("reconnect-icloud-files")
                        || operation_ == QStringLiteral("check-files"))
                ? QStringLiteral("icloud-drive-unavailable")
                : errorName.endsWith(QStringLiteral(".ProviderUnavailable"))
                ? QStringLiteral("provider-unavailable")
                : errorName.endsWith(QStringLiteral(".Unavailable"))
                ? QStringLiteral("store-unavailable")
                : reply.isError() && !errorName.endsWith(QStringLiteral(".Busy"))
                ? QStringLiteral("service-unavailable") : QStringLiteral("busy");
            finish(code);
        }
    });
}

void AccountsClient::authorizationRequired(const QString &requestId, const QString &url, const QDBusMessage &message) {
    const bool browserAuthorization = operation_ == "add" || operation_ == "reconnect"
        || operation_ == "add-dropbox" || operation_ == "reconnect-dropbox"
        || operation_.startsWith("authorize-");
    if (!active_ || cancellationRequested_ || requestId != requestId_ || requestId_.isEmpty() || message.service() != owner_ || browserOpened_
        || !browserAuthorization) return;
    browserOpened_ = true;
    const QUrl parsed(url, QUrl::StrictMode);
    const bool expectedProviderUrl = operationProvider_ == "google"
        ? parsed.host() == "accounts.google.com" && parsed.port() == -1
            && parsed.path() == "/o/oauth2/v2/auth"
        : operationProvider_ == "microsoft"
        ? parsed.host() == "login.microsoftonline.com" && parsed.port() == -1
            && parsed.path().endsWith("/oauth2/v2.0/authorize")
        : operationProvider_ == "fastmail"
        ? parsed.host() == "api.fastmail.com" && parsed.port() == -1
            && parsed.path() == "/oauth/authorize"
        : operationProvider_ == "dropbox"
        ? parsed.host() == "www.dropbox.com" && parsed.port() == -1
            && parsed.path() == "/oauth2/authorize"
        : true;
    if (!safeHttps(url, true) || !expectedProviderUrl) {
        cancellationError_ = "invalid-response"; cancel(); return;
    }
    if (!openBrowser_(QUrl(url, QUrl::StrictMode))) { cancellationError_ = "browser-unavailable"; cancel(); }
}

void AccountsClient::icloudDriveChallengeRequired(const QString &requestId,
        const QString &challenge, const QString &hint, const QDBusMessage &message) {
    const bool icloudOperation = operation_ == QStringLiteral("connect-icloud-files")
        || operation_ == QStringLiteral("reconnect-icloud-files");
    const bool validChallenge = QStringList{QStringLiteral("two-factor"),
        QStringLiteral("sms")}.contains(challenge);
    const bool validHint = challenge == QStringLiteral("two-factor")
        ? hint.isEmpty() || hint == QStringLiteral("sms-available")
        : hint.isEmpty();
    if (!active_ || cancellationRequested_ || requestId != requestId_ || requestId_.isEmpty()
        || message.service() != owner_ || !icloudOperation) return;
    if (!validChallenge || !validHint) {
        cancellationError_ = QStringLiteral("invalid-response");
        cancel();
        return;
    }
    icloudDriveChallenge_ = challenge;
    icloudDriveChallengeHint_ = hint;
    deadline_.start(5 * 60 * 1000);
    emit changed();
}

void AccountsClient::operationFinished(const QString &id, const QString &code, const QString &, const QDBusMessage &message) {
    if (id != requestId_ || id.isEmpty() || message.service() != owner_) return;
    finish(code == "cancelled" && !cancellationError_.isEmpty() ? cancellationError_ : code);
}

void AccountsClient::finish(QString code) {
    deadline_.stop();
    const auto completed = operation_;
    const bool calendarOperation = completed.contains("calendar");
    const bool emailOperation = completed.contains("email");
    const bool filesOperation = completed.contains("files");
    const auto completedProvider = operationProvider_;
    const bool icloudOperation = completed == QStringLiteral("connect-icloud-files")
        || completed == QStringLiteral("reconnect-icloud-files");
    QString terminalICloudPrompt;
    if (icloudOperation) {
        if (code == QStringLiteral("advanced-data-protection-approval-required"))
            terminalICloudPrompt = QStringLiteral("adp");
        else if (code == QStringLiteral("terms-required"))
            terminalICloudPrompt = QStringLiteral("terms");
        else if (code == QStringLiteral("security-key-unsupported"))
            terminalICloudPrompt = QStringLiteral("security-key");
        else if (code == QStringLiteral("rate-limited"))
            terminalICloudPrompt = QStringLiteral("rate-limited");
    }
    requestId_.clear(); operation_.clear(); operationProvider_.clear(); browserOpened_ = false; cancellationRequested_ = false; cancellationError_.clear();
    icloudDriveChallenge_ = terminalICloudPrompt; icloudDriveChallengeHint_.clear();
    const bool retainedEmailWork = code == QStringLiteral("emaild-work-retained");
    error_ = code.isEmpty() || code == "cancelled" || retainedEmailWork
        ? QString{} : errorMessageFor(code);
    if (code == QStringLiteral("authentication-rejected")
        && (icloudOperation || (completed == QStringLiteral("check-files")
            && completedProvider == QStringLiteral("icloud"))))
        error_ = tr("Apple rejected the iCloud Drive authentication. Check the Apple Account primary password or reconnect the saved session, then try again.");
    if (code == QStringLiteral("dependent-service")
        && completed == QStringLiteral("disconnect-email"))
        error_ = tr("Remove this account from Emaild and disconnect any dependent iCloud Drive service, then disconnect Email. Calendar and unrelated services remain unchanged.");
    if (code == QStringLiteral("pause-unconfirmed")
        && (completed == QStringLiteral("pause-emaild")
            || completed == QStringLiteral("remove-emaild")))
        error_ = tr("Emaild access is fail-closed, but Emaild did not confirm that its earlier work reached a safe pause barrier. Drafts, outbox entries and any retained local mail state remain stored. Retry before removing the Online Account Email authorization.");
    if (code == "identity-mismatch" && calendarOperation && completedProvider == "caldav")
        error_ = tr("The calendar server returned a different principal. The saved connection was retained. Verify the account and server; if the provider moved its calendar address, remove this local connection and add it again.");
    if (retainedEmailWork) notice_ = tr("Emaild access is off, but protected local drafts, queued work or other retained local state remain. The provider Email authorization cannot be disconnected yet. Retry safe removal after reviewing the retained work, or resume the account in Emaild.");
    else if (code == "cancelled") notice_ = sharingOperation(completed)
        ? tr("The calendar-sharing request stopped. Review its saved status; changes already accepted by the calendar service are not undone.")
        : completed.contains("calendar")
        ? tr("Calendar connection cancelled. Existing saved access is unchanged; manage provider-side revocation in your provider's security settings.")
        : emailOperation
        ? tr("Email connection cancelled. Existing saved access is unchanged; manage provider-side revocation in your provider's security settings.")
        : filesOperation
        ? tr("Files connection cancelled. Existing saved access is unchanged; manage provider-side revocation in your provider's security settings.")
        : tr("Connection cancelled. Access already approved in your browser may still need revoking in your provider's security settings.");
    else if (code.isEmpty()) notice_ = completed == "remove" ? tr("Account removed from this computer. Previously shared calendars and cached changes are retained locally; your provider account and browser session are unchanged.")
        : completed == "enable-calendar-sharing" ? tr("Calendar sharing is enabled. Review each calendar's status; this does not confirm that pending changes have uploaded.")
        : completed == "pause-calendar-sharing" ? tr("Calendar sharing is paused. Downloaded events and accepted offline changes remain on this computer and are available to compatible calendar applications.")
        : completed == "disconnect-calendars" ? tr("Calendar access was removed from this computer. No events or provider data were deleted, and provider-side access may still need to be revoked.")
        : completed == "disconnect-email" ? tr("Email access was removed from this computer. No messages or provider data were deleted, and any provider-side credential must still be revoked with the provider.")
        : completed == "activate-emaild" ? tr("Emaild access is enabled for this account with the selected background policy. No mailbox metadata is claimed to have been read yet.")
        : completed == "pause-emaild" ? tr("Emaild access is paused for this account. Earlier access is no longer accepted, and any retained local mail state remains stored.")
        : completed == "remove-emaild" ? tr("This account was removed from Emaild. Its Online Account Email authorization remains saved, and no provider messages were deleted.")
        : completed == "disconnect-files" ? tr("Files access was removed from this computer. No remote files were changed, and provider-side access may still need to be revoked.")
        : completed == "connect-email" || completed == "authorize-email" ? tr("Email sign-in verified and securely saved. It is ready for Emaild but remains off by default; no mailbox metadata or messages were downloaded, and no background service was started.")
        : completed == "check-email" ? tr("Email connection verified. No messages were downloaded.")
        : icloudOperation
        ? tr("The experimental iCloud Drive service/session was validated and securely saved. No root metadata or files were accessed, listed, downloaded, mounted or indexed.")
        : completed == "connect-files" || completed == "authorize-files"
            || completed == "add-dropbox" || completed == "reconnect-dropbox"
        ? tr("Files access verified and securely saved. No files were listed, downloaded, mounted or indexed.")
        : completed == "check-files" && completedProvider == QStringLiteral("icloud")
        ? tr("The experimental iCloud Drive service/session was validated. No root metadata or files were accessed, listed, downloaded, mounted or indexed.")
        : completed == "check-files" ? tr("Files connection verified. No files were listed, downloaded, mounted or indexed.")
        : completed == "authorize-calendar" ? tr("Calendar access verified and securely saved. No events were downloaded, and this provider connection is not currently published to Calendard.")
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
    if (requestId_.isEmpty() || persistentOperation(operation_) || cancellationRequested_) return;
    cancellationRequested_ = true;
    icloudDriveChallenge_.clear();
    icloudDriveChallengeHint_.clear();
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
    if (code == "outcome-unconfirmed") return tr("The account service did not confirm the saved operation in time. It was not cancelled. Review the refreshed account and service status before trying again.");
    if (code == "dependent-service") return tr("Remove any Emaild binding or disconnect the dependent iCloud Drive service first, then retry. Calendar, Email, and Files remain unchanged.");
    if (code == "calendar-source-limit") return tr("The shared calendar limit has been reached. No additional calendars were enabled.");
    if (code == "backend-unavailable") return tr("Connected calendars require the compatible HyprShelld calendar backend. Sharing was not confirmed; local calendars and retained data remain available.");
    if (code == "pause-unconfirmed") return tr("Calendar sharing is set to pause, but the calendar service has not confirmed that earlier activity stopped. Cached data and offline changes are retained. Retry the pause before removing this account.");
    if (code == "emaild-unavailable") return tr("The Emaild permission was saved, but the Emaild engine did not acknowledge it. No mailbox synchronization is being claimed; retry after Emaild is available.");
    if (code == "emaild-work-retained") return tr("Emaild access is off, but protected local work remains. Retry safe removal or resume the account before disconnecting its Email authorization.");
    if (code == "malformed-acknowledgement") return tr("A first-party service returned an invalid lifecycle acknowledgement. The saved authorization remains fail-closed; refresh and retry.");
    if (code == "binding-changed") return tr("The calendar source no longer matches its saved account connection. Credentials were not released. Cached data has been retained; review the connection before trying again.");
    if (code == "invalid-request") return tr("The account request is no longer valid. Reload accounts before trying again.");
    if (code == "invalid-server") return tr("Enter an HTTPS server address without a username, password, query or fragment.");
    if (code == "access-denied") return tr("The server refused access. Check the app password's service permissions and try again.");
    if (code == "discovery-unavailable") return tr("No usable service collection was found. Check the server address and whether access is enabled for this account.");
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
    if (code == "dependency-unavailable") return tr("The required local protocol support is unavailable. Install the complete HyprShelld dependencies and try again.");
    if (code == "icloud-drive-unavailable") return tr("Experimental iCloud Drive requires the qualified rclone 1.75.1 executable at /usr/bin/rclone. HyprShelld does not install it or import your global rclone configuration.");
    if (code == "icloud-drive-unsafe-executable") return tr("The iCloud Drive adapter failed ownership or permission checks. Install the qualified rclone package at /usr/bin/rclone before trying again.");
    if (code == "icloud-drive-unsupported-version") return tr("Experimental iCloud Drive is qualified only with rclone 1.75.1. Install that exact supported version before trying again.");
    if (code == "advanced-data-protection-approval-required") return tr("Advanced Data Protection can remain enabled. Turn on Access iCloud Data on the Web in Apple’s settings and approve any trusted-device prompt, then return and retry. HyprShelld cannot change this setting or disable ADP.");
    if (code == "terms-required") return tr("Apple requires you to review updated terms. Open Apple's site, complete them yourself, then retry. HyprShelld will not accept terms for you.");
    if (code == "security-key-unsupported") return tr("This Apple Account uses a security-key flow this version has not qualified. No new or replacement experimental Drive connection was saved; any previous connection remains unchanged.");
    if (code == "rate-limited") return tr("Apple temporarily limited sign-in attempts. Stop retrying and try again later; your Calendar and Email connections remain unchanged.");
    if (code == "adapter-protocol-changed") return tr("Apple or the qualified adapter returned an authentication flow HyprShelld has not reviewed. No new or replacement connection was saved; any previous connection remains unchanged. Update HyprShelld before retrying.");
    if (code == "apple-account-binding-mismatch") return tr("The Apple Account no longer matches this saved iCloud Drive connection. The previous session was retained; reconnect with the original Apple Account.");
    if (code == "companion-unavailable") return tr("The required official Proton companion was not found as a trusted supported executable. Install it from Proton, sign in there, and try again.");
    if (code == "unsafe-executable") return tr("The Proton companion executable failed ownership or permission checks. Install an unmodified trusted package before linking it.");
    if (code == "unsupported-version") return tr("This Proton companion version has not been qualified with HyprShelld. Install a supported version and try again.");
    if (code == "session-not-connected") return tr("The Proton Drive CLI is not signed in. Run its official login command yourself, finish browser sign-in, then return here.");
    if (code == "session-unavailable" || code == "session-owner-mismatch") return tr("The companion session could not be safely associated with the current Linux user. Its existing session was not changed.");
    if (code == "keyring-unavailable" || code == "keyring-locked") return tr("The companion could not use its system keyring. Unlock or configure the keyring in the companion, then try again.");
    if (code == "certificate-changed") return tr("Proton Mail Bridge presented a different local certificate. Confirm the new fingerprint in Bridge before reconnecting; it was not trusted automatically.");
    if (code == "companion-busy") return tr("The Proton companion is still finishing an earlier check. Wait a moment and try again.");
    if (code == "starttls-unavailable") return tr("The mail server did not offer the required STARTTLS encryption. The connection was not saved; insecure fallback is not allowed.");
    if (code == "authentication-method-unavailable") return tr("The server does not offer a supported password authentication method over the required encrypted connection.");
    if (code == "protocol-error") return tr("The server returned an invalid protocol response. Check the endpoint and try again.");
    if (code == "browser-unavailable") return tr("The sign-in browser could not be opened. Check your default browser and try again.");
    if (code == "provider-unavailable") return tr("This build has no app registration for this provider, or it differs from this connection's original registration. Use a build with the matching HyprShelld app registration to sign in; local removal remains available.");
    if (code == "google-registration-unavailable") return tr("This Google connection belongs to a different app registration. Use a build with its original registration to check or reconnect it, or remove the local connection.");
    if (code == "microsoft-registration-unavailable") return tr("Microsoft sign-in is unavailable: this build has no matching HyprShelld Microsoft app registration. Use a build with the connection's original registration to check or reconnect it; local removal remains available.");
    if (code == "microsoft-policy-blocked") return tr("Microsoft or your organization blocked this sign-in. Review the provider's sign-in page or contact your administrator; HyprShelld cannot bypass account or device policies.");
    if (code == "microsoft-interaction-required") return tr("Microsoft requires another browser sign-in or approval. Reconnect this account to continue; your saved connection has been retained.");
    if (code == "drive-unavailable") return tr("Microsoft returned no OneDrive for this account. Try again when a drive is available.");
    if (code == "drive-changed") return tr("Microsoft returned a different drive. The saved connection is unchanged. To use the new drive, disconnect Files and connect again.");
    if (code == "fastmail-registration-unavailable") return tr("Fastmail sign-in is unavailable: this build has no matching HyprShelld Fastmail app registration. Use a build with the connection's original registration to check or reconnect it; local removal remains available.");
    if (code == "dropbox-registration-unavailable") return tr("Dropbox Files sign-in is unavailable: this build has no matching HyprShelld Dropbox app registration. Use a build with the connection's original registration to check or reconnect it; local removal remains available.");
    if (code == "fastmail-identity-unavailable") return tr("Fastmail did not identify exactly one personal account in its session. No ambiguous connection was accepted; your existing account, if any, is retained.");
    if (code == "fastmail-temporarily-unavailable") return tr("Fastmail sign-in is temporarily unavailable. Check the saved connection state before trying again.");
    if (code == "fastmail-renewal-uncertain") return tr("Fastmail authorization renewal was interrupted or could not be confirmed. Reconnect this account to save a fresh credential; the previous refresh credential will not be reused.");
    if (code == "callback-unavailable") return tr("The local browser sign-in callback could not be opened. Close the sign-in attempt and try again.");
    if (code == "authorization-denied") return tr("Provider sign-in was declined. No new connection was saved; try again when you want to authorize it.");
    if (code == "insufficient-scope") return tr("The provider did not return the exact permissions required for this connection. Review the consent screen and reconnect; no partial or broader grant was accepted.");
    if (code == "invalid-response") return tr("The server response could not be verified. No unverified connection or credential will be accepted.");
    if (code == "duplicate-account") return tr("This account is already connected. Select it below to check or reconnect it.");
    if (code == "identity-mismatch") return tr("That is a different account. Reconnect using the original account, or add the other account separately.");
    if (code == "reconnect-required") return tr("The saved credential is no longer accepted. Reconnect this account to authorize a new one.");
    if (code == "authentication-rejected" || code == "credentials-rejected" || code == "invalid-credentials") return tr("The provider rejected the account login or app password. Check the credential and try again.");
    if (code == "removal-pending") return tr("Removal is pending. No further account access will occur; retry removal to finish deleting the local credential.");
    if (code == "tls-error" || code == "tls") return tr("The server's secure connection could not be verified. Check its certificate; insecure connections are not allowed.");
    if (code == "unsafe-endpoint") return tr("The server returned an unsafe sign-in endpoint. Check its HTTPS configuration; credentials will not be sent there.");
    return tr("The account operation could not be completed. Check the account status and try again.");
}

} // namespace HyprShelld
