#include "credential_vault.h"
#include "component/strict_json.h"
#include "google_crypto.h"
#include "mail_types.h"
#include "webdav_types.h"

#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QUrl>
#include <QStringDecoder>
#include <QRegularExpression>

#ifdef signals
#pragma push_macro("signals")
#undef signals
#define HSD_RESTORE_SIGNALS
#endif
#include <libsecret/secret.h>
#ifdef HSD_RESTORE_SIGNALS
#pragma pop_macro("signals")
#undef HSD_RESTORE_SIGNALS
#endif

namespace HyprShelld::Accounts {
namespace {
const SecretSchema schema = [] {
    SecretSchema value {};
    value.name = "org.hyprshelld.AccountCredential1";
    value.flags = SECRET_SCHEMA_NONE;
    value.attributes[0] = {"account", SECRET_SCHEMA_ATTRIBUTE_STRING};
    value.attributes[1] = {"generation", SECRET_SCHEMA_ATTRIBUTE_STRING};
    return value;
}();

template<typename T> struct ObjectDeleter { void operator()(T *value) const { if (value) g_object_unref(value); } };
template<typename T> using Object = std::unique_ptr<T, ObjectDeleter<T>>;
struct Error {
    GError *value = nullptr;
    ~Error() { if (value) g_error_free(value); }
};
struct Items {
    GList *value = nullptr;
    ~Items() { g_list_free_full(value, g_object_unref); }
};
struct Context {
    GMainContext *value = g_main_context_new();
    Context() { g_main_context_push_thread_default(value); }
    ~Context() {
        // GDBus schedules proxy-unsubscription cleanup on the creating context.
        // Retire those callbacks after the proxies, before abandoning the worker
        // context. There are no application timers or long-lived sources here.
        for (int i = 0; i < 1024 && g_main_context_pending(value); ++i)
            g_main_context_iteration(value, false);
        g_main_context_pop_thread_default(value);
        g_main_context_unref(value);
    }
};
using Attributes = std::unique_ptr<GHashTable, decltype(&g_hash_table_unref)>;
using Secret = std::unique_ptr<SecretValue, decltype(&secret_value_unref)>;

VaultStatus errorStatus(const Error &error)
{
    if (!error.value) return VaultStatus::Failed;
    if (g_error_matches(error.value, G_IO_ERROR, G_IO_ERROR_CANCELLED)) return VaultStatus::Cancelled;
    if (g_error_matches(error.value, SECRET_ERROR, SECRET_ERROR_IS_LOCKED)) return VaultStatus::Locked;
    if (g_error_matches(error.value, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)
        || g_error_matches(error.value, G_DBUS_ERROR, G_DBUS_ERROR_NAME_HAS_NO_OWNER)
        || g_error_matches(error.value, G_IO_ERROR, G_IO_ERROR_NOT_CONNECTED)
        || g_error_matches(error.value, G_IO_ERROR, G_IO_ERROR_CONNECTION_CLOSED)
        || g_error_matches(error.value, G_IO_ERROR, G_IO_ERROR_NOT_FOUND)) return VaultStatus::Unavailable;
    return VaultStatus::Failed;
}

bool cancelled(GCancellable *cancel) { return cancel && g_cancellable_is_cancelled(cancel); }

bool validPasswordText(const QString &text, qsizetype maximum, bool colonAllowed)
{
    if (text.trimmed().isEmpty() || text.size() > maximum || !text.isValidUtf16()
        || (!colonAllowed && text.contains(u':'))) return false;
    for (const auto character : text)
        if (character.isNull() || character.category() == QChar::Other_Control
            || character.category() == QChar::Other_Format || character == QChar::LineSeparator
            || character == QChar::ParagraphSeparator) return false;
    return true;
}

bool validPasswordPair(const Credential &credential, bool colonAllowed,
                       qsizetype maximumBytes = 16384)
{
    if (credential.password.isEmpty() || credential.password.size() > maximumBytes) return false;
    const auto password = QString::fromUtf8(credential.password);
    return validPasswordText(credential.loginName, 1024, colonAllowed)
        && validPasswordText(password, 4096, true) && password.toUtf8() == credential.password;
}

bool validICloudSessionState(const QByteArray &state)
{
    if (state.isEmpty() || state.size() > 16384 || state.contains('\0')
        || QString::fromUtf8(state).toUtf8() != state) return false;
    for (const auto &line : QString::fromUtf8(state).split(u'\n')) {
        const auto separator = line.indexOf(u'=');
        if (separator < 0) continue;
        const auto key = line.first(separator).trimmed();
        if (key == QStringLiteral("password") || key == QStringLiteral("_auth_session"))
            return false;
    }
    return true;
}

bool validMailAuthority(const QString &authority)
{
    if (authority.size() > 1024) return false;
    const QUrl url(authority, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || url.port() < 1 || url.port() > 65535
        || !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment()
        || (!url.path().isEmpty() && url.path() != QStringLiteral("/"))) return false;
    MailConnection connection;
    if (url.scheme() == QStringLiteral("imaps")) {
        connection.protocol = MailProtocol::Imap;
        connection.security = MailTransportSecurity::ImplicitTls;
    } else if (url.scheme() == QStringLiteral("imap+starttls")) {
        connection.protocol = MailProtocol::Imap;
        connection.security = MailTransportSecurity::StartTlsRequired;
    } else if (url.scheme() == QStringLiteral("smtps")) {
        connection.protocol = MailProtocol::Smtp;
        connection.security = MailTransportSecurity::ImplicitTls;
    } else if (url.scheme() == QStringLiteral("smtp+starttls")) {
        connection.protocol = MailProtocol::Smtp;
        connection.security = MailTransportSecurity::StartTlsRequired;
    } else {
        return false;
    }
    connection.host = url.host();
    connection.port = static_cast<quint16>(url.port());
    connection.loginName = QStringLiteral("validation-only");
    return validMailConnection(connection) && canonicalMailAuthority(connection) == authority;
}

Attributes attributes(const QString &account, const QString &generation = {})
{
    Attributes result(g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free), &g_hash_table_unref);
    const auto id = account.toUtf8();
    g_hash_table_insert(result.get(), g_strdup("account"), g_strdup(id.constData()));
    if (!generation.isEmpty()) {
        const auto version = generation.toUtf8();
        g_hash_table_insert(result.get(), g_strdup("generation"), g_strdup(version.constData()));
    }
    return result;
}

bool validCredential(const Credential &credential)
{
    if (credential.providerId == "icloud-drive-session") {
        if (!credential.clientId.isEmpty() || !credential.identity.isEmpty()
            || !credential.refreshToken.isEmpty() || !credential.dpopKey.isEmpty()
            || !credential.nonce.isEmpty() || !credential.oidcNonce.isEmpty()
            || !credential.issuer.isEmpty() || !credential.authorities.isEmpty()
            || !validPasswordText(credential.loginName, 1024, false)
            || !credential.password.isEmpty()
            || !validICloudSessionState(credential.sessionState)
            || !validExperimentalAccountBinding(credential.rootBinding)) return false;
        return true;
    }
    if (credential.providerId == "icloud-drive-reconnect-password") {
        return credential.clientId.isEmpty() && credential.identity.isEmpty()
            && credential.refreshToken.isEmpty() && credential.dpopKey.isEmpty()
            && credential.nonce.isEmpty() && credential.oidcNonce.isEmpty()
            && credential.issuer.isEmpty() && credential.authorities.isEmpty()
            && credential.sessionState.isEmpty()
            && validExperimentalAccountBinding(credential.rootBinding)
            && validPasswordPair(credential, false, 1024);
    }
    if (!credential.sessionState.isEmpty() || !credential.rootBinding.isEmpty()) return false;
    const bool microsoftContacts = credential.providerId == "microsoft-contacts"
        || credential.providerId == "microsoft-contacts-readonly";
    if (microsoftContacts || credential.providerId == "google-contacts"
        || credential.providerId == "google-contacts-readonly") {
        if (!(microsoftContacts ? validMicrosoftClientId(credential.clientId) : validGoogleClientId(credential.clientId))
            || !validPasswordText(credential.identity, 255, true))
            return false;
        auto bundle = credential;
        bundle.providerId = microsoftContacts ? "microsoft" : "google";
        bundle.clientId.clear();
        bundle.identity.clear();
        return validCredential(bundle);
    }
    if (credential.providerId == "fastmail-contacts") {
        if (!credential.loginName.isEmpty() || !credential.password.isEmpty()
            || !credential.dpopKey.isEmpty() || !credential.nonce.isEmpty() || !credential.oidcNonce.isEmpty()
            || !credential.authorities.isEmpty() || credential.issuer != "https://api.fastmail.com"
            || !validFastmailClientId(credential.clientId) || !validFastmailIdentity(credential.identity)
            || credential.refreshToken.isEmpty() || credential.refreshToken.size() > 16384) return false;
        for (const auto c : credential.refreshToken)
            if (static_cast<unsigned char>(c) < 0x21 || static_cast<unsigned char>(c) > 0x7e) return false;
        return true;
    }
    if (credential.providerId == "dropbox") {
        static const QRegularExpression identityPattern(QStringLiteral("\\Adbid:[A-Za-z0-9_-]{1,255}\\z"));
        if (!credential.loginName.isEmpty() || !credential.password.isEmpty()
            || !credential.dpopKey.isEmpty() || !credential.nonce.isEmpty() || !credential.oidcNonce.isEmpty()
            || !credential.authorities.isEmpty() || credential.issuer != "https://api.dropboxapi.com"
            || credential.clientId.isEmpty() || credential.clientId.size() > 256
            || !identityPattern.match(credential.identity).hasMatch()
            || credential.refreshToken.isEmpty() || credential.refreshToken.size() > 16384) return false;
        for (const auto character : credential.clientId)
            if (character.unicode() < 0x21 || character.unicode() > 0x7e) return false;
        for (const auto c : credential.refreshToken)
            if (static_cast<unsigned char>(c) < 0x21 || static_cast<unsigned char>(c) > 0x7e) return false;
        return true;
    }
    if (!credential.clientId.isEmpty() || !credential.identity.isEmpty()) return false;
    if (credential.providerId == "mail-password") {
        if (!credential.refreshToken.isEmpty() || !credential.dpopKey.isEmpty() || !credential.nonce.isEmpty()
            || !credential.oidcNonce.isEmpty() || !credential.issuer.isEmpty()
            || credential.authorities.isEmpty() || credential.authorities.size() > 2
            || !validPasswordPair(credential, true, 4096)) return false;
        QStringList seen;
        for (const auto &authority : credential.authorities) {
            if (!validMailAuthority(authority) || seen.contains(authority)) return false;
            seen.append(authority);
        }
        return true;
    }
    if (credential.providerId == "webdav-password" || credential.providerId == "carddav-password") {
        return credential.authorities.isEmpty() && !credential.issuer.isEmpty()
            && validWebDavRoot(QStringLiteral("webdav"), credential.issuer)
            && credential.refreshToken.isEmpty() && credential.dpopKey.isEmpty()
            && credential.nonce.isEmpty() && credential.oidcNonce.isEmpty()
            && validPasswordPair(credential, false);
    }
    if (!credential.authorities.isEmpty()) return false;
    if (credential.providerId == "caldav") {
        if (credential.issuer.isEmpty() || canonicalCalDavServer(QStringLiteral("caldav"), credential.issuer) != credential.issuer
            || !credential.refreshToken.isEmpty() || !credential.dpopKey.isEmpty() || !credential.nonce.isEmpty()
            || !credential.oidcNonce.isEmpty() || credential.loginName.contains(u':')
            || credential.password.isEmpty() || credential.password.size() > 16384) return false;
        return validPasswordPair(credential, false);
    }
    if (credential.providerId == "fastmail") {
        if (!credential.loginName.isEmpty() || !credential.password.isEmpty()
            || !credential.dpopKey.isEmpty() || !credential.nonce.isEmpty()
            || !credential.oidcNonce.isEmpty() || credential.issuer != "https://api.fastmail.com"
            || credential.refreshToken.isEmpty() || credential.refreshToken.size() > 16384) return false;
        for (const auto c : credential.refreshToken)
            if (static_cast<unsigned char>(c) < 0x21 || static_cast<unsigned char>(c) > 0x7e) return false;
        return true;
    }
    if (credential.providerId == "microsoft") {
        static const QRegularExpression noncePattern(QStringLiteral("\\A[A-Za-z0-9_-]{43,128}\\z"));
        if (!credential.loginName.isEmpty() || !credential.password.isEmpty()
            || !credential.dpopKey.isEmpty() || !credential.nonce.isEmpty()
            || credential.refreshToken.isEmpty() || credential.refreshToken.size() > 16384
            || !noncePattern.match(credential.oidcNonce).hasMatch()
            || !validMicrosoftIssuer(credential.issuer)) return false;
        for (const auto c : credential.refreshToken)
            if (static_cast<unsigned char>(c) < 0x21 || static_cast<unsigned char>(c) > 0x7e) return false;
        return true;
    }
    if (credential.providerId == "google") {
        static const QRegularExpression noncePattern(QStringLiteral("\\A[A-Za-z0-9_-]{43,128}\\z"));
        if (!credential.loginName.isEmpty() || !credential.password.isEmpty()
            || credential.refreshToken.isEmpty() || credential.refreshToken.size() > 16384
            || credential.nonce.size() > 1024 || !noncePattern.match(credential.oidcNonce).hasMatch()
            || (credential.issuer != "accounts.google.com" && credential.issuer != "https://accounts.google.com")
            || !GoogleCrypto::isValidDpopPrivateKey(credential.dpopKey)) return false;
        for (const auto c : credential.refreshToken)
            if (static_cast<unsigned char>(c) < 0x21 || static_cast<unsigned char>(c) > 0x7e) return false;
        for (const auto c : credential.nonce)
            if (c.unicode() < 0x21 || c.unicode() > 0x7e) return false;
        return true;
    }
    if (credential.providerId != "nextcloud" || !credential.refreshToken.isEmpty()
        || !credential.dpopKey.isEmpty() || !credential.nonce.isEmpty()
        || !credential.oidcNonce.isEmpty() || !credential.issuer.isEmpty()) return false;
    if (credential.loginName.isEmpty() || credential.loginName.size() > 1024
        || credential.password.isEmpty() || credential.password.size() > 16384) return false;
    for (const auto character : credential.loginName) {
        if (character.isNull() || character == u'\r' || character == u'\n' || character == u':') return false;
    }
    const auto login = credential.loginName.toUtf8();
    return QString::fromUtf8(login) == credential.loginName;
}

struct Connection {
    Context context;
    Object<SecretService> service;
    Object<SecretCollection> collection;

    VaultStatus open(GCancellable *cancel)
    {
        if (cancelled(cancel)) return VaultStatus::Cancelled;
        Error error;
        service.reset(secret_service_open_sync(SECRET_TYPE_SERVICE, nullptr, SECRET_SERVICE_NONE,
                                               cancel, &error.value));
        if (!service) return error.value ? errorStatus(error) : VaultStatus::Unavailable;
        return VaultStatus::Ready;
    }

    VaultStatus unlock(GDBusProxy *object, bool locked, bool allowPrompt, GCancellable *cancel)
    {
        if (!locked) return VaultStatus::Ready;
        if (!allowPrompt) return VaultStatus::Locked;
        Error error;
        GList only {object, nullptr, nullptr};
        Items unlocked;
        const int count = secret_service_unlock_sync(service.get(), &only, cancel, &unlocked.value, &error.value);
        if (error.value) return errorStatus(error);
        if (cancelled(cancel)) return VaultStatus::Cancelled;
        // A dismissed Secret Service prompt can return no error and no objects.
        return count > 0 ? VaultStatus::Ready : VaultStatus::Cancelled;
    }

    VaultStatus persistentCollection(bool allowPrompt, GCancellable *cancel)
    {
        Error error;
        collection.reset(secret_collection_for_alias_sync(service.get(), SECRET_COLLECTION_DEFAULT,
                                                           SECRET_COLLECTION_NONE, cancel, &error.value));
        if (!collection) return error.value ? errorStatus(error) : VaultStatus::Unavailable;
        const char *path = g_dbus_proxy_get_object_path(G_DBUS_PROXY(collection.get()));
        Error aliasError;
        GVariant *alias = g_dbus_proxy_call_sync(G_DBUS_PROXY(service.get()), "ReadAlias",
            g_variant_new("(s)", SECRET_COLLECTION_SESSION), G_DBUS_CALL_FLAGS_NONE, 5000, cancel, &aliasError.value);
        if (!alias) return errorStatus(aliasError);
        const gchar *sessionPath = nullptr;
        g_variant_get(alias, "(&o)", &sessionPath);
        const bool ephemeral = g_strcmp0(path, sessionPath) == 0
            || g_strcmp0(path, "/org/freedesktop/secrets/collection/session") == 0;
        g_variant_unref(alias);
        if (ephemeral) return VaultStatus::Unavailable;
        // Resolve the persistent collection before negotiating a transfer session.
        // A desktop without a keyring is an ordinary availability failure.
        if (!secret_service_ensure_session_sync(service.get(), cancel, &error.value))
            return errorStatus(error);
        return unlock(G_DBUS_PROXY(collection.get()), secret_collection_get_locked(collection.get()),
                      allowPrompt, cancel);
    }

    VaultStatus search(const QString &account, const QString &generation, Items &items, GCancellable *cancel)
    {
        auto query = attributes(account, generation);
        Error error;
        items.value = secret_service_search_sync(service.get(), &schema, query.get(), SECRET_SEARCH_ALL,
                                                 cancel, &error.value);
        return error.value ? errorStatus(error) : VaultStatus::Ready;
    }

    VaultStatus searchableCollections(GCancellable *cancel)
    {
        Error error;
        if (!secret_service_load_collections_sync(service.get(), cancel, &error.value)) return errorStatus(error);
        Items collections {secret_service_get_collections(service.get())};
        for (GList *entry = collections.value; entry; entry = entry->next) {
            if (secret_collection_get_locked(SECRET_COLLECTION(entry->data))) return VaultStatus::Locked;
        }
        return VaultStatus::Ready;
    }
};

VaultStatus erase(const QString &account, const QString &generation, bool allowPrompt, GCancellable *cancel)
{
    Connection connection;
    auto status = connection.open(cancel);
    if (status != VaultStatus::Ready) return status;
    status = connection.persistentCollection(allowPrompt, cancel);
    if (status != VaultStatus::Ready) return status;
    // Locked collections can conceal attributes, including orphan generations.
    // Never claim complete erasure from a search that could not see them. Other
    // collections must be unlocked by their owner; do not prompt indiscriminately.
    status = connection.searchableCollections(cancel);
    if (status != VaultStatus::Ready) return status;
    Items items;
    status = connection.search(account, generation, items, cancel);
    if (status != VaultStatus::Ready) return status;
    // Unlock every match before deleting any, so a cancelled prompt does not
    // leave a partially removed account without a visible pending state.
    for (GList *entry = items.value; entry; entry = entry->next) {
        auto *item = SECRET_ITEM(entry->data);
        status = connection.unlock(G_DBUS_PROXY(item), secret_item_get_locked(item), allowPrompt, cancel);
        if (status != VaultStatus::Ready) return status;
    }
    for (GList *entry = items.value; entry; entry = entry->next) {
        Error error;
        if (!secret_item_delete_sync(SECRET_ITEM(entry->data), cancel, &error.value))
            return error.value ? errorStatus(error) : VaultStatus::Failed;
    }
    return VaultStatus::Ready;
}
} // namespace

std::shared_ptr<GCancellable> makeVaultCancellation()
{
    return {g_cancellable_new(), [](GCancellable *value) { g_object_unref(value); }};
}

void cancelVaultOperation(const std::shared_ptr<GCancellable> &cancel)
{
    if (cancel) g_cancellable_cancel(cancel.get());
}

VaultStatus SecretServiceVault::ensureReady(bool allowPrompt, GCancellable *cancel)
{
    Connection connection;
    const auto status = connection.open(cancel);
    return status == VaultStatus::Ready ? connection.persistentCollection(allowPrompt, cancel) : status;
}

VaultResult SecretServiceVault::read(const CredentialReference &reference, bool allowPrompt, GCancellable *cancel)
{
    if (!validCredentialReference(reference)) return {VaultStatus::Invalid, {}};
    Connection connection;
    auto status = connection.open(cancel);
    if (status != VaultStatus::Ready) return {status, {}};
    status = connection.persistentCollection(allowPrompt, cancel);
    if (status != VaultStatus::Ready) return {status, {}};
    Items items;
    status = connection.search(reference.accountId, reference.generation, items, cancel);
    if (status != VaultStatus::Ready) return {status, {}};
    if (!items.value) {
        status = connection.searchableCollections(cancel);
        return {status == VaultStatus::Ready ? VaultStatus::NotFound : status, {}};
    }
    if (items.value->next) return {VaultStatus::Failed, {}};
    auto *item = SECRET_ITEM(items.value->data);
    status = connection.unlock(G_DBUS_PROXY(item), secret_item_get_locked(item), allowPrompt, cancel);
    if (status != VaultStatus::Ready) return {status, {}};
    Error error;
    if (!secret_item_load_secret_sync(item, cancel, &error.value)) return {errorStatus(error), {}};
    Secret secret(secret_item_get_secret(item), &secret_value_unref);
    // GNOME Keyring returns UTF-8 secrets as text/plain rather than preserving
    // arbitrary MIME labels. The bounded versioned envelope validates content.
    if (!secret || (g_strcmp0(secret_value_get_content_type(secret.get()), "text/plain") != 0
                    && g_strcmp0(secret_value_get_content_type(secret.get()), "application/json") != 0))
        return {VaultStatus::Invalid, {}};
    gsize length = 0;
    const char *bytes = secret_value_get(secret.get(), &length);
    if (!bytes || length > 32768) return {VaultStatus::Invalid, {}};
    return parseCredential(QByteArray(bytes, static_cast<qsizetype>(length)));
}

VaultResult parseCredential(const QByteArray &bytes)
{
    const auto parsed = Components::parseStrictJsonObject(bytes, {32768, 2});
    if (!parsed) return {VaultStatus::Invalid, {}};
    const auto &object = *parsed.value;
    if (object.value("version") == QJsonValue(9)) {
        const auto provider = object.value("provider");
        if (object.size() != 5 || !provider.isString()
            || !object.value("loginName").isString()
            || !object.value("rootBinding").isString())
            return {VaultStatus::Invalid, {}};
        Credential credential;
        credential.providerId = provider.toString();
        credential.loginName = object.value("loginName").toString();
        credential.rootBinding = object.value("rootBinding").toString();
        if (credential.providerId == QStringLiteral("icloud-drive-session")) {
            if (!object.value("sessionStateBase64").isString()
                || object.contains("passwordBase64")) return {VaultStatus::Invalid, {}};
            const auto encoded = object.value("sessionStateBase64").toString().toLatin1();
            const auto decoded = QByteArray::fromBase64Encoding(
                encoded, QByteArray::AbortOnBase64DecodingErrors);
            if (!decoded || decoded.decoded.toBase64() != encoded)
                return {VaultStatus::Invalid, {}};
            credential.sessionState = decoded.decoded;
        } else if (credential.providerId == QStringLiteral("icloud-drive-reconnect-password")) {
            if (!object.value("passwordBase64").isString()
                || object.contains("sessionStateBase64")) return {VaultStatus::Invalid, {}};
            const auto encoded = object.value("passwordBase64").toString().toLatin1();
            const auto decoded = QByteArray::fromBase64Encoding(
                encoded, QByteArray::AbortOnBase64DecodingErrors);
            if (!decoded || decoded.decoded.toBase64() != encoded)
                return {VaultStatus::Invalid, {}};
            credential.password = decoded.decoded;
        } else {
            return {VaultStatus::Invalid, {}};
        }
        return validCredential(credential) ? VaultResult{VaultStatus::Ready, credential}
                                           : VaultResult{VaultStatus::Invalid, {}};
    }
    if (object.value("version") == QJsonValue(8) || object.value("version") == QJsonValue(11)) {
        const QString provider = object.value("version") == QJsonValue(8)
            ? QStringLiteral("dropbox") : QStringLiteral("fastmail-contacts");
        if (object.size() != 6 || object.value("provider") != QJsonValue(provider))
            return {VaultStatus::Invalid, {}};
        for (const auto &key : {"clientId", "identity", "refreshToken", "issuer"})
            if (!object.value(QLatin1String(key)).isString()) return {VaultStatus::Invalid, {}};
        Credential credential;
        credential.providerId = provider;
        credential.clientId = object.value("clientId").toString();
        credential.identity = object.value("identity").toString();
        credential.refreshToken = object.value("refreshToken").toString().toUtf8();
        credential.issuer = object.value("issuer").toString();
        return validCredential(credential) ? VaultResult{VaultStatus::Ready, credential}
                                           : VaultResult{VaultStatus::Invalid, {}};
    }
    if (object.value("version") == QJsonValue(7)) {
        if (object.size() != 6 || object.value("provider") != QJsonValue("mail-password")
            || !object.value("loginName").isString() || !object.value("passwordBase64").isString()
            || !object.value("authorities").isArray() || !object.value("issuer").isString()
            || !object.value("issuer").toString().isEmpty()) return {VaultStatus::Invalid, {}};
        const auto encoded = object.value("passwordBase64").toString().toLatin1();
        const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded || decoded.decoded.toBase64() != encoded) return {VaultStatus::Invalid, {}};
        Credential credential{object.value("loginName").toString(), decoded.decoded};
        credential.providerId = "mail-password";
        const auto values = object.value("authorities").toArray();
        if (values.isEmpty() || values.size() > 2) return {VaultStatus::Invalid, {}};
        for (const auto &value : values) {
            if (!value.isString()) return {VaultStatus::Invalid, {}};
            credential.authorities.append(value.toString());
        }
        return validCredential(credential) ? VaultResult{VaultStatus::Ready, credential}
                                           : VaultResult{VaultStatus::Invalid, {}};
    }
    if (object.value("version") == QJsonValue(6) || object.value("version") == QJsonValue(10)) {
        const QString provider = object.value("version") == QJsonValue(6)
            ? QStringLiteral("webdav-password") : QStringLiteral("carddav-password");
        if (object.size() != 5 || object.value("provider") != QJsonValue(provider)
            || !object.value("loginName").isString() || !object.value("passwordBase64").isString()
            || !object.value("issuer").isString()) return {VaultStatus::Invalid, {}};
        const auto encoded = object.value("passwordBase64").toString().toLatin1();
        const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded || decoded.decoded.toBase64() != encoded) return {VaultStatus::Invalid, {}};
        Credential credential{object.value("loginName").toString(), decoded.decoded};
        credential.providerId = provider;
        credential.issuer = object.value("issuer").toString();
        return validCredential(credential) ? VaultResult{VaultStatus::Ready, credential}
                                           : VaultResult{VaultStatus::Invalid, {}};
    }
    if (object.value("version") == QJsonValue(5)) {
        if (object.size() != 5 || object.value("provider") != QJsonValue("caldav")
            || !object.value("loginName").isString() || !object.value("passwordBase64").isString()
            || !object.value("issuer").isString()) return {VaultStatus::Invalid, {}};
        const auto encoded = object.value("passwordBase64").toString().toLatin1();
        const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded || decoded.decoded.toBase64() != encoded) return {VaultStatus::Invalid, {}};
        Credential credential{object.value("loginName").toString(), decoded.decoded};
        credential.providerId = "caldav";
        credential.issuer = object.value("issuer").toString();
        return validCredential(credential) ? VaultResult{VaultStatus::Ready, credential} : VaultResult{VaultStatus::Invalid, {}};
    }
    if (object.value("version") == QJsonValue(4)) {
        if (object.size() != 4 || object.value("provider") != "fastmail"
            || !object.value("refreshToken").isString() || !object.value("issuer").isString())
            return {VaultStatus::Invalid, {}};
        Credential credential;
        credential.providerId = "fastmail";
        credential.refreshToken = object.value("refreshToken").toString().toUtf8();
        credential.issuer = object.value("issuer").toString();
        return validCredential(credential) ? VaultResult{VaultStatus::Ready, credential} : VaultResult{VaultStatus::Invalid, {}};
    }
    if (object.value("version") == QJsonValue(3) || object.value("version") == QJsonValue(13)) {
        const bool contacts = object.value("version") == QJsonValue(13);
        const auto provider = object.value("provider").toString();
        if (contacts ? (object.size() != 7 || (provider != "microsoft-contacts" && provider != "microsoft-contacts-readonly")
                        || !object.value("identity").isString() || !object.value("clientId").isString())
                     : (object.size() != 5 || provider != "microsoft"))
            return {VaultStatus::Invalid, {}};
        for (const auto &key : {"refreshToken", "oidcNonce", "issuer"})
            if (!object.value(QLatin1String(key)).isString()) return {VaultStatus::Invalid, {}};
        Credential credential;
        credential.providerId = provider;
        if (contacts) {
            credential.identity = object.value("identity").toString();
            credential.clientId = object.value("clientId").toString();
        }
        credential.refreshToken = object.value("refreshToken").toString().toUtf8();
        credential.oidcNonce = object.value("oidcNonce").toString();
        credential.issuer = object.value("issuer").toString();
        return validCredential(credential) ? VaultResult{VaultStatus::Ready, credential} : VaultResult{VaultStatus::Invalid, {}};
    }
    if (object.value("version") == QJsonValue(2) || object.value("version") == QJsonValue(12)) {
        const bool contacts = object.value("version") == QJsonValue(12);
        const auto provider = object.value("provider").toString();
        if (contacts ? (object.size() != 9 || (provider != "google-contacts" && provider != "google-contacts-readonly")
                        || !object.value("identity").isString() || !object.value("clientId").isString())
                     : (object.size() != 7 || provider != "google"))
            return {VaultStatus::Invalid, {}};
        for (const auto &key : {"refreshToken", "dpopKey", "nonce", "oidcNonce", "issuer"})
            if (!object.value(QLatin1String(key)).isString()) return {VaultStatus::Invalid, {}};
        Credential credential;
        credential.providerId = provider;
        if (contacts) {
            credential.clientId = object.value("clientId").toString();
            credential.identity = object.value("identity").toString();
        }
        const auto encoded = object.value("dpopKey").toString().toLatin1();
        const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded || decoded.decoded.toBase64() != encoded) return {VaultStatus::Invalid, {}};
        credential.dpopKey = decoded.decoded;
        credential.refreshToken = object.value("refreshToken").toString().toUtf8();
        credential.nonce = object.value("nonce").toString();
        credential.oidcNonce = object.value("oidcNonce").toString();
        credential.issuer = object.value("issuer").toString();
        return validCredential(credential) ? VaultResult{VaultStatus::Ready, credential} : VaultResult{VaultStatus::Invalid, {}};
    }
    if (object.size() != 3 || object.value(QStringLiteral("version")) != QJsonValue(1)
        || !object.value(QStringLiteral("loginName")).isString()
        || !object.value(QStringLiteral("passwordBase64")).isString()) return {VaultStatus::Invalid, {}};
    const auto encoded = object.value(QStringLiteral("passwordBase64")).toString().toLatin1();
    const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || decoded.decoded.toBase64() != encoded) return {VaultStatus::Invalid, {}};
    Credential credential {object.value(QStringLiteral("loginName")).toString(), decoded.decoded};
    if (!validCredential(credential)) return {VaultStatus::Invalid, {}};
    return {VaultStatus::Ready, credential};
}

QByteArray serializeCredential(const Credential &credential)
{
    if (!validCredential(credential)) return {};
    QJsonObject object;
    if (credential.providerId == "icloud-drive-session") {
        object = {{"version", 9}, {"provider", "icloud-drive-session"},
            {"loginName", credential.loginName},
            {"sessionStateBase64", QString::fromLatin1(credential.sessionState.toBase64())},
            {"rootBinding", credential.rootBinding}};
    } else if (credential.providerId == "icloud-drive-reconnect-password") {
        object = {{"version", 9}, {"provider", "icloud-drive-reconnect-password"},
            {"loginName", credential.loginName},
            {"passwordBase64", QString::fromLatin1(credential.password.toBase64())},
            {"rootBinding", credential.rootBinding}};
    } else if (credential.providerId == "dropbox" || credential.providerId == "fastmail-contacts") {
        object = {{"version", credential.providerId == "dropbox" ? 8 : 11},
            {"provider", credential.providerId}, {"clientId", credential.clientId},
            {"identity", credential.identity}, {"refreshToken", QString::fromUtf8(credential.refreshToken)},
            {"issuer", credential.issuer}};
    } else if (credential.providerId == "mail-password") {
        QJsonArray authorities;
        for (const auto &authority : credential.authorities) authorities.append(authority);
        object = {{"version", 7}, {"provider", "mail-password"}, {"loginName", credential.loginName},
            {"passwordBase64", QString::fromLatin1(credential.password.toBase64())},
            {"authorities", authorities}, {"issuer", ""}};
    } else if (credential.providerId == "webdav-password" || credential.providerId == "carddav-password") {
        object = {{"version", credential.providerId == "webdav-password" ? 6 : 10},
            {"provider", credential.providerId}, {"loginName", credential.loginName},
            {"passwordBase64", QString::fromLatin1(credential.password.toBase64())}, {"issuer", credential.issuer}};
    } else if (credential.providerId == "caldav") {
        object = {{"version", 5}, {"provider", "caldav"}, {"loginName", credential.loginName},
            {"passwordBase64", QString::fromLatin1(credential.password.toBase64())}, {"issuer", credential.issuer}};
    } else if (credential.providerId == "fastmail") {
        object = {{"version", 4}, {"provider", "fastmail"},
            {"refreshToken", QString::fromUtf8(credential.refreshToken)}, {"issuer", credential.issuer}};
    } else if (credential.providerId == "microsoft" || credential.providerId == "microsoft-contacts"
               || credential.providerId == "microsoft-contacts-readonly") {
        const bool contacts = credential.providerId != "microsoft";
        object = {{"version", contacts ? 13 : 3}, {"provider", credential.providerId},
            {"refreshToken", QString::fromUtf8(credential.refreshToken)},
            {"oidcNonce", credential.oidcNonce}, {"issuer", credential.issuer}};
        if (contacts) {
            object["identity"] = credential.identity;
            object["clientId"] = credential.clientId;
        }
    } else if (credential.providerId == "google" || credential.providerId == "google-contacts"
               || credential.providerId == "google-contacts-readonly") {
        const bool contacts = credential.providerId != "google";
        object = {{"version", contacts ? 12 : 2}, {"provider", credential.providerId},
            {"refreshToken", QString::fromUtf8(credential.refreshToken)},
            {"dpopKey", QString::fromLatin1(credential.dpopKey.toBase64())},
            {"nonce", credential.nonce}, {"oidcNonce", credential.oidcNonce}, {"issuer", credential.issuer}};
        if (contacts) {
            object["identity"] = credential.identity;
            object["clientId"] = credential.clientId;
        }
    } else {
        object = {{"version", 1}, {"loginName", credential.loginName},
            {"passwordBase64", QString::fromLatin1(credential.password.toBase64())}};
    }
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    return bytes.size() <= 32768 ? bytes : QByteArray{};
}

VaultStatus SecretServiceVault::write(const CredentialReference &reference, const Credential &credential,
                                     bool allowPrompt, GCancellable *cancel)
{
    if (!validCredentialReference(reference)) return VaultStatus::Invalid;
    const auto bytes = serializeCredential(credential);
    if (bytes.isEmpty()) return VaultStatus::Invalid;
    Connection connection;
    auto status = connection.open(cancel);
    if (status != VaultStatus::Ready) return status;
    status = connection.persistentCollection(allowPrompt, cancel);
    if (status != VaultStatus::Ready) return status;
    auto query = attributes(reference.accountId, reference.generation);
    Secret secret(secret_value_new(bytes.constData(), bytes.size(), "text/plain"), &secret_value_unref);
    Error error;
    Object<SecretItem> item(secret_item_create_sync(connection.collection.get(), &schema, query.get(),
        "HyprShelld account", secret.get(), SECRET_ITEM_CREATE_REPLACE, cancel, &error.value));
    if (!item) return error.value ? errorStatus(error) : VaultStatus::Failed;
    return VaultStatus::Ready;
}

VaultStatus SecretServiceVault::remove(const CredentialReference &reference, bool allowPrompt, GCancellable *cancel)
{
    if (!validCredentialReference(reference)) return VaultStatus::Invalid;
    return erase(reference.accountId, reference.generation, allowPrompt, cancel);
}

VaultStatus SecretServiceVault::removeAccount(const QString &accountId, bool allowPrompt, GCancellable *cancel)
{
    if (!validAccountId(accountId)) return VaultStatus::Invalid;
    return erase(accountId, {}, allowPrompt, cancel);
}
} // namespace HyprShelld::Accounts
