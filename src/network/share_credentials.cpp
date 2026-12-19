#include <libsecret/secret.h>

#include "share_credentials.h"

#include <algorithm>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QScopeGuard>

namespace HyprShelld::Shares {
namespace {
const SecretSchema schema = [] {
    SecretSchema value{};
    value.name = "org.hyprshelld.SmbCredential1";
    value.flags = SECRET_SCHEMA_NONE;
    value.attributes[0] = {"target", SECRET_SCHEMA_ATTRIBUTE_STRING};
    value.attributes[1] = {"user", SECRET_SCHEMA_ATTRIBUTE_STRING};
    value.attributes[2] = {"domain", SECRET_SCHEMA_ATTRIBUTE_STRING};
    value.attributes[3] = {"lifetime", SECRET_SCHEMA_ATTRIBUTE_STRING};
    return value;
}();

QString tr(const char *message)
{
    return QCoreApplication::translate("ShareCredentials", message);
}

bool clean(const QString &text)
{
    return text.isValidUtf16() && std::none_of(text.begin(), text.end(), [](QChar c) {
        return c.category() == QChar::Other_Control || c.category() == QChar::Other_Format
            || c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph;
    });
}

QString unavailable()
{
    return tr("The keyring is unavailable. Check your desktop Secret Service and try again.");
}

QString locked()
{
    return tr("Unlock the keyring and try again.");
}

QString changed()
{
    return tr("This saved sign-in changed or expired. Refresh and select it again.");
}

// Listing is deliberately metadata-only. A new service owner or an item
// replaced under a different path invalidates a previously selected row.
QString identity(SecretItem *item, const Account &account)
{
    auto *proxy = G_DBUS_PROXY(item);
    g_autofree gchar *owner = g_dbus_proxy_get_name_owner(proxy);
    if (!owner)
        return {};
    return QString::fromUtf8(QJsonDocument(QJsonArray{
        QString::fromUtf8(owner), QString::fromUtf8(g_dbus_proxy_get_object_path(proxy)),
        account.target.toString(QUrl::FullyEncoded), account.user, account.domain, account.lifetime
    }).toJson(QJsonDocument::Compact));
}

QString aliasPath(SecretService *service, const char *alias, GCancellable *cancel)
{
    g_autoptr(GVariant) reply = g_dbus_proxy_call_sync(G_DBUS_PROXY(service), "ReadAlias",
        g_variant_new("(s)", alias), G_DBUS_CALL_FLAGS_NONE, 5000, cancel, nullptr);
    if (!reply)
        return {};
    const gchar *object = nullptr;
    g_variant_get(reply, "(&o)", &object);
    return QString::fromUtf8(object);
}

QString perform(SecretService *service, const QString &lifetime, Action action, const Account &account,
                const Secret &password, Result &result, GCancellable *cancel)
{
    const bool session = lifetime == "session";
    const auto *alias = session ? SECRET_COLLECTION_SESSION : SECRET_COLLECTION_DEFAULT;
    const auto other = aliasPath(service, session ? SECRET_COLLECTION_DEFAULT : SECRET_COLLECTION_SESSION, cancel);
    g_autoptr(SecretCollection) collection = secret_collection_for_alias_sync(
        service, alias, SECRET_COLLECTION_NONE, cancel, nullptr);
    if (!collection || other.isEmpty())
        return session ? tr("The keyring has no available session collection.")
                       : tr("The default keyring is unavailable.");
    const auto path = QString::fromUtf8(g_dbus_proxy_get_object_path(G_DBUS_PROXY(collection)));
    if (path == other || (!session && path == "/org/freedesktop/secrets/collection/session"))
        return tr("The keyring must keep temporary and permanent sign-ins separate.");
    if (secret_collection_get_locked(collection))
        return locked();

    g_autoptr(GHashTable) attributes = secret_attributes_build(&schema, "lifetime", session ? "session" : "permanent", nullptr);
    const auto target = account.target.toEncoded();
    if (!target.isEmpty())
        g_hash_table_insert(attributes, g_strdup("target"), g_strdup(target.constData()));
    if (action != Action::List) {
        g_hash_table_insert(attributes, g_strdup("user"), g_strdup(account.user.toUtf8().constData()));
        g_hash_table_insert(attributes, g_strdup("domain"), g_strdup(account.domain.toUtf8().constData()));
    }
    if (action == Action::Save) {
        g_autoptr(SecretValue) secret = secret_value_new(password->bytes.constData(), password->bytes.size(), "text/plain");
        g_autoptr(SecretItem) item = secret_item_create_sync(collection, &schema, attributes,
            tr("HyprShelld network sign-in").toUtf8().constData(), secret, SECRET_ITEM_CREATE_REPLACE, cancel, nullptr);
        return item ? QString() : tr("The keyring could not save this sign-in. Check the keyring and try again.");
    }

    g_autoptr(GError) error = nullptr;
    auto *items = secret_collection_search_sync(collection, &schema, attributes, SECRET_SEARCH_ALL, cancel, &error);
    const auto cleanup = qScopeGuard([&] { g_list_free_full(items, g_object_unref); });
    if (error)
        return unavailable();
    SecretItem *match = nullptr;
    for (auto *it = items; it; it = it->next) {
        auto *item = SECRET_ITEM(it->data);
        g_autoptr(GHashTable) attrs = secret_item_get_attributes(item);
        if (!attrs)
            continue;
        auto attr = [&](const char *key) {
            return QString::fromUtf8(static_cast<const char *>(g_hash_table_lookup(attrs, key)));
        };
        if (attr("xdg:schema") != schema.name || attr("lifetime") != lifetime
            || !g_hash_table_contains(attrs, "domain"))
            continue;
        Account row{QUrl(attr("target"), QUrl::StrictMode), attr("user"), attr("domain"), lifetime, {}};
        if (!row.valid() || row.target.toString(QUrl::FullyEncoded) != attr("target")
            || (!account.target.isEmpty() && account.target != row.target))
            continue;
        row.id = identity(item, row);
        if (row.id.isEmpty())
            continue;
        if (action == Action::List) {
            result.accounts.append(row);
        } else if (row.id == account.id && row.user == account.user && row.domain == account.domain) {
            if (match)
                return changed();
            match = item;
        }
    }
    if (action == Action::List)
        return {};
    if (!match)
        return changed();
    if (secret_item_get_locked(match))
        return locked();
    if (action == Action::Forget)
        return secret_item_delete_sync(match, cancel, nullptr) ? QString() : tr("Could not forget this sign-in.");
    if (action == Action::Update) {
        g_autoptr(SecretValue) secret = secret_value_new(password->bytes.constData(), password->bytes.size(), "text/plain");
        return secret_item_set_secret_sync(match, secret, cancel, nullptr) ? QString() : tr("Could not update this password.");
    }
    if (!secret_item_load_secret_sync(match, cancel, nullptr))
        return tr("The keyring could not provide this sign-in. Enter your password or try again.");
    g_autoptr(SecretValue) value = secret_item_get_secret(match);
    gsize length = 0;
    const char *data = value ? secret_value_get(value, &length) : nullptr;
    if (!data || length == 0 || length > 16384)
        return changed();
    auto retrieved = std::make_shared<Password>(QByteArray(data, qsizetype(length)));
    if (!retrieved->valid())
        return changed();
    result.password = std::move(retrieved);
    return {};
}
} // namespace

bool Account::valid() const
{
    const auto path = target.path(QUrl::FullyDecoded);
    return target.isValid() && target.scheme() == "smb" && !target.host().isEmpty() && target.port() != 0
        && !target.authority().contains('@') && !target.hasQuery() && !target.hasFragment()
        && !path.contains('\\') && path.indexOf('/', 1) < 0 && path != "/." && path != "/.." && path != "/"
        && clean(path) && target.toEncoded().size() <= 4096
        && !user.trimmed().isEmpty() && user.size() <= 256 && domain.size() <= 256
        && clean(user) && clean(domain) && (lifetime == "session" || lifetime == "permanent");
}

bool Password::valid() const
{
    return !bytes.isEmpty() && bytes.size() <= 16384 && !bytes.contains('\0') && bytes.isValidUtf8();
}

QVariantMap Account::display() const
{
    return {{"target", target.toDisplayString()}, {"user", user}, {"domain", domain},
            {"lifetime", lifetime}, {"id", id}};
}

Result execute(Action action, const Account &account, const Secret &password, GCancellable *cancel)
{
    Result result;
    if (action != Action::List && (!account.valid() || (action != Action::Save && account.id.isEmpty())
        || ((action == Action::Save || action == Action::Update) && (!password || !password->valid())))) {
        result.error = tr("Check the network location, username and password.");
        return result;
    }
    g_autoptr(GMainContext) context = g_main_context_new();
    g_main_context_push_thread_default(context);
    const auto release = qScopeGuard([&] {
        for (int i = 0; i < 1024 && g_main_context_pending(context); ++i)
            g_main_context_iteration(context, false);
        g_main_context_pop_thread_default(context);
    });
    g_autoptr(SecretService) service = secret_service_open_sync(
        SECRET_TYPE_SERVICE, nullptr, SECRET_SERVICE_NONE, cancel, nullptr);
    if (!service) {
        result.error = unavailable();
        return result;
    }
    if (action != Action::List) {
        result.error = perform(service, account.lifetime, action, account, password, result, cancel);
        return result;
    }
    QStringList issues;
    for (const auto &lifetime : {QStringLiteral("session"), QStringLiteral("permanent")}) {
        const auto error = perform(service, lifetime, action, account, {}, result, cancel);
        if (!error.isEmpty() && !issues.contains(error))
            issues.append(error);
    }
    result.error = issues.join(' ');
    return result;
}
} // namespace HyprShelld::Shares
