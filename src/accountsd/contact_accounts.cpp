#include "contact_accounts.h"

#include "component/strict_json.h"
#include "webdav_types.h"

#include <QJsonDocument>
#include <QSet>
#include <QUuid>

namespace HyprShelld::Accounts {
namespace {

using Map = QVariantMap;
using List = QVariantList;

QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
Map fail(const QString &text, const QString &code = "invalid")
{
    return {{"ok", false}, {"error", text}, {"code", code}};
}
Map storageError() { return fail("Could not safely read or save Contacts access.", "storage"); }
Map stale() { return fail("Contacts access changed. Refresh and try again.", "stale"); }
Map unavailable() { return fail("Unlock the account keyring or reconnect Contacts.", "keyring"); }
Map malformed() { return fail("Invalid address book request."); }
Map success() { return {{"ok", true}}; }

bool text(const QVariant &value, qsizetype limit)
{
    if (value.typeId() != QMetaType::QString)
        return false;
    const auto string = value.toString();
    if (string.size() > limit || string.trimmed().isEmpty() || !string.isValidUtf16())
        return false;
    for (const auto c : string)
        if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format
            || c == QChar::LineSeparator || c == QChar::ParagraphSeparator)
            return false;
    return true;
}

bool boolean(const QVariant &value) { return value.typeId() == QMetaType::Bool; }

bool sameOrigin(const QString &url, const QString &book)
{
    // A discovered collection can be outside the discovery URL's path.
    // Preserve the server's encoding (including %40 in principal names).
    QUrl server(url, QUrl::StrictMode);
    server.setPath("/");
    const QUrl path(book, QUrl::StrictMode);
    return book.endsWith('/') && path.toString(QUrl::FullyEncoded) == book
        && !path.authority().contains('@')
        && webDavEndpointAllowed("webdav", server.toString(QUrl::FullyEncoded), path);
}

bool allowed(const Map &entry, const AccountSnapshot &legacy)
{
    const auto *account = findAccount(legacy, entry.value("id").toString());
    if (!entry.value("linked").toBool())
        return !account;
    if (!account || account->removalPending)
        return false;
    const auto provider = entry.value("provider").toString();
    return provider == account->providerId || (provider == "custom"
        && (account->providerId == "caldav" || account->providerId == "webdav"));
}

bool validAccount(const Map &entry)
{
    const auto url = entry.value("url").toString();
    const auto provider = entry.value("provider").toString();
    if (entry.size() != 9 || !validAccountId(entry.value("id").toString())
        || !validAccountId(entry.value("generation").toString())
        || !validAccountId(entry.value("secret").toString())
        || !text(entry.value("label"), 128) || !boolean(entry.value("paused"))
        || !boolean(entry.value("linked")) || !validWebDavRoot("webdav", url)
        || !(provider == "custom" || (provider == "fastmail" && url == "https://carddav.fastmail.com/")))
        return false;
    const auto books = entry.value("books").toList();
    if (books.isEmpty() || books.size() > 64)
        return false;
    QSet<QString> ids;
    for (const auto &value : books) {
        const auto book = value.toMap();
        const auto id = book.value("id").toString();
        if (book.size() != 4 || !sameOrigin(url, id) || ids.contains(id)
            || !text(book.value("label"), 256) || !boolean(book.value("selected"))
            || !boolean(book.value("writable")))
            return false;
        ids.insert(id);
    }
    return true;
}

Map project(Map entry)
{
    entry.remove("url");
    entry.remove("secret");
    entry.remove("linked");
    return entry;
}

bool selectBooks(Map &entry, const QVariant &selection, bool requireChoice)
{
    if (selection.typeId() != QMetaType::QVariantList && selection.typeId() != QMetaType::QStringList)
        return false;
    const auto list = selection.toList();
    if ((requireChoice && list.isEmpty()) || list.size() > 64)
        return false;
    QSet<QString> selected;
    for (const auto &id : list)
        selected.insert(id.toString());
    if (selected.size() != list.size())
        return false;
    auto books = entry.value("books").toList();
    for (auto &value : books) {
        auto book = value.toMap();
        book["selected"] = selected.remove(book.value("id").toString()) > 0;
        value = book;
    }
    entry["books"] = books;
    return selected.isEmpty();
}

CredentialReference reference(const Map &account)
{
    return {account.value("id").toString(), account.value("secret").toString()};
}

struct Registry {
    QMap<QString, Map> accounts;
    QList<CredentialReference> cleanup;

    bool load(const AccountStore &store)
    {
        const auto [status, bytes] = store.loadContacts();
        if (status != StoreStatus::Ready)
            return false;
        if (bytes.isEmpty())
            return true;
        const auto parsed = Components::parseStrictJsonObject(bytes, {8 * 1024 * 1024, 8});
        if (!parsed || parsed.value->size() != 3 || parsed.value->value("version") != QJsonValue(1)
            || !parsed.value->value("accounts").isArray() || !parsed.value->value("cleanup").isArray())
            return false;
        const auto root = parsed.value->toVariantMap();
        const auto entries = root.value("accounts").toList();
        const auto retired = root.value("cleanup").toList();
        if (entries.size() > 64 || retired.size() > 128)
            return false;
        for (const auto &value : entries) {
            const auto entry = value.toMap();
            const auto id = entry.value("id").toString();
            if (!validAccount(entry) || accounts.contains(id))
                return false;
            accounts.insert(id, entry);
        }
        for (const auto &value : retired) {
            const auto item = value.toMap();
            const auto ref = reference(item);
            if (item.size() != 2 || !validCredentialReference(ref) || cleanup.contains(ref)
                || reference(accounts.value(ref.accountId)) == ref)
                return false;
            cleanup.append(ref);
        }
        return true;
    }

    bool save(const AccountStore &store) const
    {
        List entries, retired;
        if (accounts.size() > 64 || cleanup.size() > 128)
            return false;
        for (const auto &entry : accounts) {
            if (!validAccount(entry))
                return false;
            entries.append(entry);
        }
        for (const auto &ref : cleanup)
            retired.append(Map{{"id", ref.accountId}, {"secret", ref.generation}});
        const Map root{{"version", 1}, {"accounts", entries}, {"cleanup", retired}};
        return store.saveContacts(QJsonDocument::fromVariant(root).toJson(QJsonDocument::Compact))
            == StoreStatus::Ready;
    }

    // The journal covers interruptions both before keyring publication and
    // after revocation. Never remove a credential belonging to another role.
    void retire(const AccountStore &store, CredentialVault &vault, const ContactCancellation &cancel)
    {
        const auto original = cleanup;
        for (const auto &ref : original) {
            if (cancel.stopped)
                break;
            const auto result = vault.read(ref, false, cancel.vault.get());
            if (result.status == VaultStatus::NotFound || (result.status == VaultStatus::Ready
                && result.credential.providerId == "carddav-password"
                && vault.remove(ref, false, cancel.vault.get()) == VaultStatus::Ready))
                cleanup.removeAll(ref);
            else
                break;
        }
        if (cleanup != original)
            save(store);
    }
};

Map providerError(const Map &result)
{
    const auto code = result.value("code").toString();
    if (code == "uncertain") return fail("Check the server for changes before trying again.", code);
    if (code == "invalid") return fail("Check the address book, sign-in and server address.", code);
    if (code == "conflict") return fail("The server copy changed. Review both copies.", code);
    if (code == "forbidden") return fail("The server refused access to this address book.", code);
    if (code == "incomplete") return fail("The server returned an incomplete address book.", code);
    if (code == "auth" || code == "unauthorized")
        return fail("Check the login and app password and try again.", code);
    return fail("Could not reach or verify the address book server.", "offline");
}

} // namespace

ContactAccounts::ContactAccounts(QString registry, std::shared_ptr<CredentialVault> vault, Provider provider)
    : store_(std::move(registry)), vault_(std::move(vault)), provider_(std::move(provider))
{}

void ContactAccounts::forgetDiscovery() { discovery_ = {}; }

bool ContactAccounts::dependsOn(const QString &account) const
{
    Registry registry;
    return !registry.load(store_) || registry.accounts.contains(account);
}

QVariantMap ContactAccounts::status() const
{
    Registry registry;
    const auto legacy = store_.load();
    if (legacy.status != StoreStatus::Ready || !registry.load(store_))
        return storageError();
    List accounts;
    for (const auto &entry : registry.accounts) {
        auto current = project(entry);
        if (!allowed(entry, legacy.snapshot))
            current["paused"] = true;
        accounts.append(current);
    }
    return {{"ok", true}, {"accounts", accounts}};
}

QVariantMap ContactAccounts::request(const QString &owner, bool settings, const Map &input,
                                     const ContactCancellation &cancel)
{
    const auto action = input.value("action").toString();
    if (owner.isEmpty() || cancel.stopped)
        return stale();
    if (action == "status")
        return status();
    if (discovery_.expires.hasExpired())
        forgetDiscovery();
    const auto legacy = store_.load();
    Registry registry;
    if (legacy.status != StoreStatus::Ready || !registry.load(store_))
        return storageError();

    if (settings && action == "discover") {
        forgetDiscovery();
        const auto provider = input.value("provider").toString();
        auto id = input.value("accountId").toString();
        const bool newAccount = id.isEmpty();
        if (input.contains("accountId") && input.value("accountId").typeId() != QMetaType::QString)
            return malformed();
        if (newAccount)
            id = uuid();
        const auto old = registry.accounts.value(id);
        const bool linked = !newAccount && (old.isEmpty() || old.value("linked").toBool());
        if (newAccount && std::count_if(registry.accounts.cbegin(), registry.accounts.cend(),
            [](const Map &account) { return !account.value("linked").toBool(); }) >= 32)
            return fail("Remove an unused Contacts account before adding another.");
        if (!validAccountId(id) || !text(input.value("label"), 128)
            || !text(input.value("login"), 320) || !text(input.value("password"), 4096))
            return malformed();
        const auto login = input.value("login").toString().trimmed();
        auto server = input.value("url").toString().trimmed();
        if (provider == "fastmail" && server.isEmpty())
            server = "https://carddav.fastmail.com/";
        server = canonicalWebDavRoot("webdav", server, login);
        if (server.isEmpty() || !(provider == "custom"
            || (provider == "fastmail" && server == "https://carddav.fastmail.com/")))
            return fail("Choose a valid HTTPS address book server.");
        Credential credential;
        credential.providerId = "carddav-password";
        credential.issuer = server;
        credential.loginName = login;
        credential.password = input.value("password").toString().toUtf8();
        if (credential.password.size() > 4096 || serializeCredential(credential).isEmpty())
            return fail("Check the login and app password.");
        Map entry{{"id", id}, {"label", input.value("label").toString().trimmed()},
                  {"provider", provider}, {"url", server}, {"paused", false}, {"linked", linked},
                  {"generation", uuid()}, {"secret", uuid()}};
        if (!allowed(entry, legacy.snapshot) || (!old.isEmpty() && old.value("provider") != provider))
            return stale();
        const auto reply = provider_({{"action", action}, {"provider", provider}, {"url", server}},
                                     login, credential.password, cancel.stopped);
        if (!reply.value("ok").toBool())
            return providerError(reply);
        List discovered, books;
        for (const auto &value : reply.value("books").toList()) {
            const auto book = value.toMap();
            Map item{{"id", book.value("id")}, {"label", book.value("label")},
                     {"writable", book.value("writable")}};
            discovered.append(item);
            item["selected"] = false;
            books.append(item);
        }
        entry.insert("books", books);
        if (!validAccount(entry))
            return fail("The server returned an incomplete or unsupported book list.", "incomplete");
        const auto current = store_.load();
        if (cancel.stopped || current.status != StoreStatus::Ready || !allowed(entry, current.snapshot))
            return stale();
        discovery_ = {owner, uuid(), QDeadlineTimer(300000), entry, credential, old.value("generation").toString()};
        return {{"ok", true}, {"token", discovery_.token}, {"books", discovered}};
    }

    if (settings && (action == "cancel" || action == "connect")) {
        if (discovery_.owner != owner || input.value("token") != discovery_.token)
            return fail("Search for address books again. The previous review expired.", "stale");
        if (action == "cancel") {
            forgetDiscovery();
            return success();
        }
        auto entry = discovery_.account;
        const auto id = entry.value("id").toString();
        const auto old = registry.accounts.value(id);
        if (!allowed(entry, legacy.snapshot) || discovery_.previous != old.value("generation").toString())
            return stale();
        if (!selectBooks(entry, input.value("selected"), true))
            return fail("Select at least one discovered address book.");
        registry.retire(store_, *vault_, cancel);
        const auto ref = reference(entry);
        // Persist cleanup intent first. An interrupted write must neither
        // replace the old authorization nor strand an untracked password.
        registry.cleanup.append(ref);
        if (!registry.save(store_))
            return storageError();
        if (cancel.stopped || vault_->write(ref, discovery_.credential, true, cancel.vault.get()) != VaultStatus::Ready)
            return unavailable();
        const auto current = store_.load();
        if (cancel.stopped || current.status != StoreStatus::Ready || !allowed(entry, current.snapshot))
            return stale();
        registry.cleanup.removeAll(ref);
        if (!old.isEmpty())
            registry.cleanup.append(reference(old));
        registry.accounts.insert(id, entry);
        if (!registry.save(store_))
            return storageError();
        forgetDiscovery();
        registry.retire(store_, *vault_, cancel);
        return success();
    }

    const auto id = input.value("id").toString();
    auto entry = registry.accounts.value(id);
    if (entry.isEmpty() || entry.value("generation") != input.value("generation"))
        return stale();
    if (settings) {
        if (action == "remove") {
            registry.accounts.remove(id);
            registry.cleanup.append(reference(entry));
        } else if (action == "select") {
            if (!selectBooks(entry, input.value("selected"), false))
                return malformed();
            registry.accounts.insert(id, entry);
        } else if (action == "pause" && boolean(input.value("paused"))) {
            entry["paused"] = input.value("paused");
            registry.accounts.insert(id, entry);
        } else {
            return malformed();
        }
        if (action != "remove" && !allowed(entry, legacy.snapshot))
            return stale();
        if (cancel.stopped || !registry.save(store_))
            return storageError();
        if (discovery_.account.value("id") == id)
            forgetDiscovery();
        registry.retire(store_, *vault_, cancel);
        return success();
    }

    if (action != "pull" && action != "put" && action != "delete")
        return malformed();
    if (entry.value("paused").toBool() || !allowed(entry, legacy.snapshot))
        return stale();
    const auto target = input.value("book").toString();
    auto books = entry.value("books").toList();
    auto it = std::find_if(books.begin(), books.end(), [&target](const QVariant &value) {
        const auto book = value.toMap();
        return book.value("id") == target && book.value("selected").toBool();
    });
    if (it == books.end())
        return stale();
    const bool read = action == "pull";
    if (!read && !it->toMap().value("writable").toBool())
        return fail("This address book is read-only.", "forbidden");
    const auto stored = vault_->read(reference(entry), false, cancel.vault.get());
    if (stored.status != VaultStatus::Ready || stored.credential.providerId != "carddav-password"
        || stored.credential.issuer != entry.value("url").toString()
        || serializeCredential(stored.credential).isEmpty())
        return unavailable();
    const auto stillGranted = [&] {
        const auto now = store_.load();
        Registry grants;
        return !cancel.stopped && now.status == StoreStatus::Ready && allowed(entry, now.snapshot)
            && grants.load(store_) && grants.accounts.value(id) == entry;
    };
    if (!stillGranted())
        return stale();
    Map request{{"action", action}, {"provider", entry.value("provider")},
                {"url", entry.value("url")}, {"book", target}};
    if (!read)
        for (const auto field : {"remote", "etag", "card", "raw", "operation"})
            if (input.contains(field))
                request.insert(field, input.value(field));
    const auto result = provider_(request, stored.credential.loginName, stored.credential.password, cancel.stopped);
    if (!stillGranted())
        return read ? stale() : fail("Check the server for changes before trying again.", "uncertain");
    if (!result.value("ok").toBool())
        return providerError(result);
    if (read) {
        if (!boolean(result.value("writable")) || result.value("records").typeId() != QMetaType::QVariantList)
            return fail("The server did not return a complete address book.", "incomplete");
        auto book = it->toMap();
        book["writable"] = result.value("writable");
        if (text(result.value("label"), 256))
            book["label"] = result.value("label");
        if (*it != book) {
            *it = book;
            entry["books"] = books;
            registry.accounts.insert(id, entry);
            if (!registry.save(store_))
                return storageError();
        }
        return {{"ok", true}, {"records", result.value("records")}, {"writable", book.value("writable")}};
    }
    Map reply = success();
    if (action == "put")
        for (const auto field : {"remote", "etag", "raw"})
            if (result.contains(field))
                reply.insert(field, result.value(field));
    return reply;
}
} // namespace HyprShelld::Accounts
