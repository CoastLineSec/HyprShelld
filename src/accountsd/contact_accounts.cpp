#include "contact_accounts.h"

#include "carddav_provider.h"
#include "component/strict_json.h"
#include "microsoft_contacts.h"
#include "webdav_types.h"
#include "oauth_provider_utils.h"

#include <QJsonDocument>
#include <QRegularExpression>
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

QString cardDavServer(const QString &provider, QString server, const QString &login)
{
    if (server.isEmpty()) {
        if (provider == "fastmail")
            server = "https://carddav.fastmail.com/";
        else if (provider == "icloud")
            server = "https://contacts.icloud.com/";
        else if (provider == "mailbox-org")
            server = "https://dav.mailbox.org/carddav/";
    }
    server = canonicalWebDavRoot("webdav", server, login);
    return CardDav::validProvider(provider, server) ? server : QString{};
}

constexpr auto jmap = "fastmail-jmap";
constexpr auto fastmailOrigin = "https://api.fastmail.com";
constexpr auto googleOrigin = "https://accounts.google.com";
constexpr auto googleWrite = "https://www.googleapis.com/auth/contacts";
constexpr auto googleRead = "https://www.googleapis.com/auth/contacts.readonly";
const QStringList contactScopes{"urn:ietf:params:jmap:core", "urn:ietf:params:jmap:contacts"};

bool fastmailRoute(const QString &provider) { return provider == "fastmail" || provider == jmap; }

bool scopedAccess(const QString &provider) { return provider == "google" || provider == "microsoft"; }

ResolvedAccount browserAccount(const QString &provider, const QString &identity, const QString &client,
                               bool writable, const QString &issuer)
{
    ResolvedAccount account;
    account.identity = identity;
    account.providerId = provider == jmap ? QStringLiteral("fastmail") : provider;
    account.clientId = client;
    if (provider == "microsoft") {
        account.server = issuer;
        account.grantedScopes = microsoftServiceScopes(writable ? "contacts" : "contacts-readonly");
    } else if (provider == "google") {
        account.server = googleOrigin;
        account.grantedScopes = {"openid", "email", writable ? googleWrite : googleRead};
    } else {
        account.server = fastmailOrigin;
        account.grantedScopes = contactScopes;
    }
    return account;
}

QString credentialRole(const QString &provider, bool writable)
{
    if (scopedAccess(provider))
        return provider + (writable ? "-contacts" : "-contacts-readonly");
    return provider == jmap ? "fastmail-contacts" : "carddav-password";
}

bool exactIssuer(const Credential &credential, const QString &issuer)
{
    return credential.issuer == issuer
        || (issuer == googleOrigin && credential.issuer == "accounts.google.com");
}

Credential browserCredential(const RegisteredServiceAuthorization &grant, const ResolvedAccount &expected)
{
    const auto &source = grant.credential;
    const bool microsoft = expected.providerId == "microsoft";
    const bool writable = microsoft ? expected.grantedScopes.contains("Contacts.ReadWrite")
                                    : expected.grantedScopes.contains(googleWrite);
    const auto adapter = microsoft ? "microsoft-graph-contacts"
        : expected.providerId == "google" ? "google-people-api" : "fastmail-jmap-contacts";
    if (scopedAccess(expected.providerId)) {
        const auto operations = writable ? QStringList{"read", "write"} : QStringList{"read"};
        if (!OAuthProviderUtils::identityText(grant.identity, 255) || grant.details.authorizedOperations != operations)
            return {};
    } else if (!validFastmailIdentity(grant.identity)) {
        return {};
    }
    if (grant.providerId != expected.providerId
        || grant.adapter != adapter
        || grant.serviceKind != "contacts" || grant.grantedScopes != expected.grantedScopes
        || grant.details.resourceId != grant.identity
        || (!expected.identity.isEmpty() && grant.identity != expected.identity)
        || source.providerId != expected.providerId
        || (microsoft && expected.identity.isEmpty() ? !validMicrosoftIssuer(source.issuer)
                                                       : !exactIssuer(source, expected.server))
        || serializeCredential(source).isEmpty() || source.refreshToken == grant.mailAccessToken
        || !OAuthProviderUtils::printable(grant.mailAccessToken, 16384)
        || grant.mailAccessExpiresAtUnixMs <= QDateTime::currentMSecsSinceEpoch())
        return {};
    // A Contacts credential cannot be resolved as a primary, Calendar or
    // Email credential, or gain write access by editing the side registry.
    auto bound = source;
    bound.providerId = credentialRole(microsoft || expected.providerId == "google" ? expected.providerId : jmap, writable);
    bound.identity = grant.identity;
    bound.clientId = expected.clientId;
    return bound;
}

bool scopedIdentity(const AccountSnapshot &legacy, const AccountRecord *base, const QString &provider)
{
    if (!base || base->providerId != provider || base->removalPending
        || (provider == "google" ? base->server != googleOrigin : !validMicrosoftIssuer(base->server)))
        return false;
    const auto *grant = findGrant(legacy, base->primaryGrantId);
    return grant && grant->authType == provider + "-oauth" && OAuthProviderUtils::identityText(base->identity, 255);
}

bool browserIdentity(const AccountSnapshot &legacy, const AccountRecord *base)
{
    if (!base || base->providerId != "fastmail" || base->server != fastmailOrigin || base->removalPending)
        return false;
    const auto *grant = findGrant(legacy, base->primaryGrantId);
    return grant && grant->authType == "fastmail-oauth" && validFastmailIdentity(base->identity);
}

bool allowed(const Map &entry, const AccountSnapshot &legacy)
{
    const auto *account = findAccount(legacy, entry.value("id").toString());
    if (!entry.value("linked").toBool())
        return !account;
    if (!account || account->removalPending)
        return false;
    const auto provider = entry.value("provider").toString();
    if (provider == "nextcloud")
        return account->providerId == "nextcloud"
            && entry.value("url") == account->server + "/remote.php/dav/";
    if (provider == "mailbox-org")
        return account->providerId == "mailbox";
    if (scopedAccess(provider))
        return scopedIdentity(legacy, account, provider) && account->identity == entry.value("identity")
            && account->server == entry.value("url");
    if (provider == jmap)
        return browserIdentity(legacy, account) && account->identity == entry.value("identity");
    return provider == account->providerId || (provider == "custom"
        && (account->providerId == "caldav" || account->providerId == "webdav"));
}

bool validAccount(const Map &entry)
{
    const auto url = entry.value("url").toString();
    const auto provider = entry.value("provider").toString();
    const bool scoped = scopedAccess(provider);
    const bool browser = scoped || provider == jmap;
    if (browser && !boolean(entry.value("renewalPending")))
        return false;
    if (provider == jmap && (url != fastmailOrigin || !validFastmailIdentity(entry.value("identity").toString())))
        return false;
    if (scoped && ((provider == "google" ? url != googleOrigin : !validMicrosoftIssuer(url))
        || !text(entry.value("identity"), 255) || !OAuthProviderUtils::identityText(entry.value("identity").toString(), 255)
        || !boolean(entry.value("writable"))))
        return false;
    if (!browser && (!validWebDavRoot("webdav", url) || !CardDav::validProvider(provider, url)))
        return false;
    if (entry.size() != (scoped ? 12 : browser ? 11 : 9) || !validAccountId(entry.value("id").toString())
        || !validAccountId(entry.value("generation").toString())
        || !validAccountId(entry.value("secret").toString())
        || !text(entry.value("label"), 128) || !boolean(entry.value("paused"))
        || !boolean(entry.value("linked")))
        return false;
    const auto books = entry.value("books").toList();
    if (books.isEmpty() || books.size() > 64)
        return false;
    QSet<QString> ids;
    for (const auto &value : books) {
        const auto book = value.toMap();
        const auto id = book.value("id").toString();
        if (book.size() != (book.contains("shared") ? 5 : 4)
            || (book.contains("shared") && !boolean(book.value("shared")))
            || ids.contains(id) || book.value("id").typeId() != QMetaType::QString
            || (scoped && book.value("writable").toBool() && !entry.value("writable").toBool())
            || (provider == "google" && id != "contacts")
            || (provider == "microsoft" && !MicrosoftContacts::validFolder(id))
            || (provider == jmap && !validFastmailIdentity(id))
            || (!browser && !CardDav::allowedBook(provider, url, id))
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
    entry.remove("identity");
    if (entry.take("renewalPending").toBool()) {
        entry["reconnectRequired"] = true;
        entry["paused"] = true;
    }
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
                && (result.credential.providerId == "carddav-password"
                    || result.credential.providerId == "fastmail-contacts"
                    || result.credential.providerId == "google-contacts"
                    || result.credential.providerId == "google-contacts-readonly"
                    || result.credential.providerId == "microsoft-contacts"
                    || result.credential.providerId == "microsoft-contacts-readonly")
                && vault.remove(ref, false, cancel.vault.get()) == VaultStatus::Ready))
                cleanup.removeAll(ref);
            else
                break;
        }
        if (cleanup != original)
            save(store);
    }
};

Map checkRoutes(const Registry &registry, const AccountSnapshot &legacy, const Map &entry,
                const Credential &credential, bool confirmed, CredentialVault &vault,
                const ContactCancellation &cancel)
{
    const auto provider = entry.value("provider").toString();
    if (scopedAccess(provider)) {
        for (const auto &other : registry.accounts)
            if (other.value("provider") == provider && other.value("id") != entry.value("id")
                && other.value("url") == entry.value("url") && other.value("identity") == entry.value("identity"))
                return fail("This account already shares contacts. Reconnect the existing entry.", "duplicate");
        return success();
    }
    if (!fastmailRoute(provider))
        return success();
    const auto subject = [&](const Map &item) {
        if (item.value("provider") == jmap)
            return item.value("identity").toString();
        const auto *base = findAccount(legacy, item.value("id").toString());
        return browserIdentity(legacy, base) ? base->identity : QString{};
    };
    const auto expected = subject(entry);
    for (const auto &other : registry.accounts) {
        const auto route = other.value("provider").toString();
        if (other.value("id") == entry.value("id") || !fastmailRoute(route))
            continue;
        if (!expected.isEmpty() && subject(other) == expected)
            return fail("This Fastmail account is already connected. Reconnect the existing entry.", "duplicate");
        if (route != provider) {
            if (!confirmed)
                return fail("This Fastmail account may already sync using another connection. Confirm "
                            "this is a different account or reconnect the original entry.", "confirmParallel");
            continue;
        }
        if (provider == jmap)
            continue;
        const auto old = vault.read(reference(other), false, cancel.vault.get());
        if (old.status != VaultStatus::Ready || old.credential.providerId != "carddav-password")
            return unavailable();
        if (old.credential.loginName.compare(credential.loginName, Qt::CaseInsensitive) == 0)
            return fail("This Fastmail account is already connected. Reconnect the existing entry.", "duplicate");
    }
    return success();
}

bool validMemberships(const Map &card, const QString &target, const QStringList &selected, bool google)
{
    static const QRegularExpression groupId(QStringLiteral(R"(\AcontactGroups/[a-zA-Z0-9_-]{1,255}\z)"));
    if (google && card.contains("books"))
        return false;
    for (const auto field : {"books", "groups"}) {
        if (!card.contains(field)) continue;
        const auto values = card.value(field);
        if (values.typeId() != QMetaType::QVariantList && values.typeId() != QMetaType::QStringList)
            return false;
        const bool books = QLatin1StringView(field) == u"books";
        if (values.toList().size() > (books ? 64 : 256))
            return false;
        QSet<QString> seen;
        for (const auto &value : values.toList()) {
            const auto id = value.toString();
            if (value.typeId() != QMetaType::QString
                || !(google ? groupId.match(id).hasMatch() : validFastmailIdentity(id))
                || seen.contains(id) || (books && !selected.contains(id)))
                return false;
            seen.insert(id);
        }
        if (books && !seen.contains(target))
            return false;
    }
    return true;
}

Map providerError(const Map &result, const QString &provider, bool writing = false)
{
    const auto code = result.value("code").toString();
    if (code == "uncertain") return fail("Check the server for changes before trying again.", code);
    if (code == "too-large") return fail("This contact exceeds the book’s size limit. "
        "Try a smaller photo or fewer fields.", code);
    if (code == "unsupported") return fail("This provider cannot save one of these fields. Remove the "
        "unsupported field or keep the card on this device.", code);
    if (code == "invalid") return fail("Check the address book, sign-in and server address.", code);
    if (code == "conflict") return fail("The server copy changed. Review both copies.", code);
    if (code == "forbidden") return fail("The server refused access to this address book.", code);
    if (code == "auth" || code == "unauthorized") {
        if (provider == jmap || scopedAccess(provider))
            return fail("Reconnect Contacts in Online Accounts.", "unauthorized");
        return fail("Check the login and app password and try again.", code);
    }
    if (writing && code != "offline")
        return fail("Check the server for changes before trying again.", "uncertain");
    if (code == "incomplete") return fail("The server returned an incomplete address book.", code);
    return fail("Could not reach or verify the address book server.", "offline");
}

} // namespace

ContactAccounts::ContactAccounts(QString registry, std::shared_ptr<CredentialVault> vault, Provider provider,
                                 BrowserRoute fastmail, BrowserRoute google, BrowserRoute microsoft)
    : store_(std::move(registry)), vault_(std::move(vault)), provider_(std::move(provider)),
      fastmail_(std::move(fastmail)), google_(std::move(google)), microsoft_(std::move(microsoft))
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
        if (fastmailRoute(entry.value("provider").toString())) {
            const auto *base = findAccount(legacy.snapshot, entry.value("id").toString());
            current["jmapAllowed"] = !entry.value("linked").toBool() || browserIdentity(legacy.snapshot, base);
        }
        if (!allowed(entry, legacy.snapshot))
            current["paused"] = true;
        else if (entry.value("provider") == "nextcloud" && entry.value("linked").toBool())
            current["server"] = findAccount(legacy.snapshot, entry.value("id").toString())->server;
        accounts.append(current);
    }
    return {{"ok", true}, {"accounts", accounts}, {"fastmailRegistered", fastmail_.configured(jmap)},
            {"googleRegistered", google_.configured("google")},
            {"microsoftRegistered", microsoft_.configured("microsoft")}};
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
        if (!validAccountId(id) || !text(input.value("label"), 128))
            return malformed();
        const auto prior = old.value("provider").toString();
        if (!old.isEmpty() && prior != provider
            && (!fastmailRoute(provider) || !fastmailRoute(prior)
                || !boolean(input.value("replaceRoute")) || !input.value("replaceRoute").toBool()))
            return fail("Confirm replacement of the existing Contacts connection.", "replaceRoute");
        Map entry{{"id", id}, {"label", input.value("label").toString().trimmed()},
                  {"provider", provider}, {"paused", false}, {"linked", linked},
                  {"generation", uuid()}, {"secret", uuid()}};
        Credential credential;
        Access initial;
        Map reply;
        const bool confirmed = boolean(input.value("confirmParallel")) && input.value("confirmParallel").toBool();
        const bool scoped = scopedAccess(provider);
        if (provider == jmap || scoped) {
            const auto &route = provider == "microsoft" ? microsoft_ : provider == "google" ? google_ : fastmail_;
            const auto requestId = input.value("requestId").toString();
            if (!route.configured(provider))
                return fail(provider == "microsoft" ? "This build has no Microsoft browser registration."
                    : provider == "google" ? "This build has no Google browser registration."
                    : "This build has no Fastmail browser registration. Use an app password.");
            if (!validAccountId(requestId) || input.contains("password") || input.contains("url")
                || input.contains("login") || (scoped && input.contains("writable") && !boolean(input.value("writable"))))
                return malformed();
            const auto *base = findAccount(legacy.snapshot, id);
            if (linked && !(scoped ? scopedIdentity(legacy.snapshot, base, provider)
                                   : browserIdentity(legacy.snapshot, base)))
                return stale();
            if (linked && provider == "microsoft"
                && findGrant(legacy.snapshot, base->primaryGrantId)->clientId != route.clientId)
                return fail("Reconnect your Microsoft account before adding Contacts.", "authorization");
            const auto identity = linked ? base->identity : old.value("identity").toString();
            const auto issuer = linked ? base->server : old.value("url").toString();
            const bool writable = scoped && input.value("writable").toBool();
            const auto account = browserAccount(provider, identity, route.clientId, writable, issuer);
            const auto grant = route.authorize(requestId, account, {}, cancel);
            credential = browserCredential(grant, account);
            if (cancel.stopped || credential.providerId != credentialRole(provider, writable))
                return fail("Contacts authorization was not completed. Check the requested account and retry.",
                            "authorization");
            if (scoped)
                entry["writable"] = writable;
            entry["url"] = provider == "microsoft" ? credential.issuer : account.server;
            entry["identity"] = grant.identity;
            entry["renewalPending"] = false;
            const auto check = checkRoutes(registry, legacy.snapshot, entry, credential, confirmed, *vault_, cancel);
            if (!check.value("ok").toBool())
                return check;
            initial = {entry.value("secret").toString(), grant.mailAccessToken,
                       qMin(grant.mailAccessExpiresAtUnixMs, QDateTime::currentMSecsSinceEpoch() + 300000)};
            Map probe{{"action", action}};
            if (scoped)
                probe["writable"] = writable;
            reply = route.transfer(probe, grant.identity, initial.token, cancel.stopped);
        } else {
            if (!text(input.value("login"), 320) || !text(input.value("password"), 4096))
                return malformed();
            const auto login = input.value("login").toString().trimmed();
            if (input.contains("url") && input.value("url").typeId() != QMetaType::QString)
                return malformed();
            const auto server = cardDavServer(provider, input.value("url").toString().trimmed(), login);
            if (server.isEmpty())
                return fail("Choose a valid HTTPS address book server.");
            credential.providerId = "carddav-password";
            credential.issuer = server;
            credential.loginName = login;
            credential.password = input.value("password").toString().toUtf8();
            if (credential.password.size() > 4096 || serializeCredential(credential).isEmpty())
                return fail("Check the login and app password.");
            entry["url"] = server;
            if (!allowed(entry, legacy.snapshot))
                return stale();
            const auto check = checkRoutes(registry, legacy.snapshot, entry, credential, confirmed, *vault_, cancel);
            if (!check.value("ok").toBool())
                return check;
            reply = provider_({{"action", action}, {"provider", provider}, {"url", server}},
                              login, credential.password, cancel.stopped);
        }
        if (!reply.value("ok").toBool())
            return providerError(reply, provider);
        List discovered, books;
        for (const auto &value : reply.value("books").toList()) {
            const auto book = value.toMap();
            Map item{{"id", book.value("id")}, {"label", book.value("label")},
                     {"writable", book.value("writable")}};
            if (boolean(book.value("shared")))
                item["shared"] = book.value("shared");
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
        discovery_ = {owner, uuid(), QDeadlineTimer(300000), entry, credential,
                      old.value("generation").toString(), initial};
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
        access_ = std::move(discovery_.access);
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
        access_ = {};
        if (discovery_.account.value("id") == id)
            forgetDiscovery();
        registry.retire(store_, *vault_, cancel);
        return success();
    }

    const auto provider = entry.value("provider").toString();
    const bool scoped = scopedAccess(provider);
    const bool writable = entry.value("writable").toBool();
    const bool browser = scoped || provider == jmap;
    const bool supportsGroups = provider == "google" || provider == jmap;
    const auto &route = provider == "microsoft" ? microsoft_ : provider == "google" ? google_ : fastmail_;
    if (action != "pull" && action != "put" && action != "delete" && !(supportsGroups && action == "createGroup"))
        return malformed();
    if (browser && (entry.value("renewalPending").toBool() || !route.configured(provider)))
        return fail("Reconnect this account in Online Accounts.", "authorization");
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
    if (!read && ((scoped && !writable) || !it->toMap().value("writable").toBool()))
        return fail("This address book is read-only.", "forbidden");
    Map request{{"action", action}, {"provider", entry.value("provider")}, {"book", target}};
    if (action == "createGroup") {
        if (!text(input.value("label"), 256) || !validAccountId(input.value("operation").toString()))
            return malformed();
        request["label"] = input.value("label");
        request["operation"] = input.value("operation");
    } else if (!read) {
        for (const auto field : {"remote", "etag", "card", "raw", "operation"})
            if (input.contains(field))
                request.insert(field, input.value(field));
    }
    if (browser) {
        QStringList selected;
        for (const auto &value : std::as_const(books)) {
            const auto book = value.toMap();
            if (book.value("selected").toBool())
                selected.append(book.value("id").toString());
        }
        if (action == "put") {
            const auto card = input.value("card").toMap();
            if (!supportsGroups && (card.contains("groups") || card.contains("books")))
                return fail("This provider does not support contact groups.", "unsupported");
            if (supportsGroups && !validMemberships(card, target, selected, provider == "google"))
                return fail("Choose groups and books from the selected account.", "forbidden");
        }
        if (scoped) {
            request["writable"] = writable;
            if (read && !input.value("cursor").toString().isEmpty()) {
                if (!text(input.value("cursor"), 4096))
                    return malformed();
                request["cursor"] = input.value("cursor");
            }
        } else {
            request["selected"] = selected;
        }
    } else {
        request["url"] = entry.value("url");
    }
    const auto stored = vault_->read(reference(entry), false, cancel.vault.get());
    if (stored.status != VaultStatus::Ready
        || stored.credential.providerId != credentialRole(provider, writable)
        || !exactIssuer(stored.credential, entry.value("url").toString())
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
    Map result;
    if (browser) {
        const auto identity = entry.value("identity").toString();
        if (stored.credential.clientId != route.clientId || stored.credential.identity != identity)
            return fail("Reconnect this account in Online Accounts.", "authorization");
        if (access_.secretId != entry.value("secret") ||
            access_.expiresMs <= QDateTime::currentMSecsSinceEpoch() + 15000) {
            access_ = {};
            const auto old = reference(entry);
            const CredentialReference next{id, uuid()};
            // Fastmail refreshes are single use, so record intent before dispatch.
            if (provider == jmap) {
                entry["renewalPending"] = true;
                registry.accounts.insert(id, entry);
                registry.cleanup.append(next);
                if (!registry.save(store_))
                    return storageError();
            }
            const auto account = browserAccount(provider, identity, route.clientId, writable,
                                                entry.value("url").toString());
            auto token = stored.credential;
            token.providerId = account.providerId;
            token.clientId.clear();
            token.identity.clear();
            const auto grant = route.authorize({}, account, token, cancel);
            const auto credential = browserCredential(grant, account);
            if (credential.providerId != credentialRole(provider, writable)
                || (provider == jmap && credential.refreshToken == token.refreshToken) || !stillGranted())
                return fail("Could not renew Contacts access. Reconnect in Online Accounts.", "authorization");
            if (credential != stored.credential) {
                if (scoped) {
                    registry.cleanup.append(next);
                    if (!registry.save(store_))
                        return storageError();
                }
                if (vault_->write(next, credential, false, cancel.vault.get()) != VaultStatus::Ready || !stillGranted())
                    return unavailable();
                entry["secret"] = next.generation;
                entry["renewalPending"] = false;
                registry.accounts.insert(id, entry);
                registry.cleanup.removeAll(next);
                registry.cleanup.append(old);
                if (!registry.save(store_))
                    return storageError();
                registry.retire(store_, *vault_, cancel);
                if (!stillGranted())
                    return stale();
            }
            access_ = {entry.value("secret").toString(), grant.mailAccessToken,
                qMin(grant.mailAccessExpiresAtUnixMs, QDateTime::currentMSecsSinceEpoch() + 300000)};
        }
        result = route.transfer(request, identity, access_.token, cancel.stopped);
        if (result.value("code") == "unauthorized" || result.value("code") == "auth")
            access_ = {};
    } else {
        result = provider_(request, stored.credential.loginName, stored.credential.password, cancel.stopped);
    }
    if (!stillGranted())
        return read ? stale() : fail("Check the server for changes before trying again.", "uncertain");
    if (!result.value("ok").toBool())
        return providerError(result, provider, !read);
    if (read) {
        if (!boolean(result.value("writable")) || result.value("records").typeId() != QMetaType::QVariantList)
            return fail("The server did not return a complete address book.", "incomplete");
        if ((supportsGroups && result.value("groups").typeId() != QMetaType::QVariantList)
            || (browser && !text(result.value("cursor"), 4096)))
            return fail("The server did not return a complete address book.", "incomplete");
        if (scoped && result.contains("delta") && !boolean(result.value("delta")))
            return fail("The server returned an invalid set of changes.", "incomplete");
        if (scoped && result.value("delta").toBool()) {
            const auto removed = result.value("removed");
            if (!request.contains("cursor") || (removed.typeId() != QMetaType::QVariantList
                && removed.typeId() != QMetaType::QStringList))
                return fail("The server returned an incomplete set of changes.", "incomplete");
        }
        auto book = it->toMap();
        book["writable"] = result.value("writable").toBool() && (!scoped || writable);
        if (boolean(result.value("shared")))
            book["shared"] = result.value("shared");
        if (text(result.value("label"), 256))
            book["label"] = result.value("label");
        if (*it != book) {
            *it = book;
            entry["books"] = books;
            registry.accounts.insert(id, entry);
            if (!registry.save(store_))
                return storageError();
        }
        Map snapshot{{"ok", true}, {"records", result.value("records")}, {"writable", book.value("writable")}};
        if (browser) {
            if (scoped && result.value("delta").toBool()) {
                snapshot["delta"] = true;
                snapshot["removed"] = result.value("removed");
            }
            if (supportsGroups)
                snapshot["groups"] = result.value("groups");
            snapshot["cursor"] = result.value("cursor");
        }
        return snapshot;
    }
    Map reply = success();
    if (scoped && action == "put" && result.value("record").typeId() == QMetaType::QVariantMap)
        reply["record"] = result.value("record");
    if (action == "put")
        for (const auto field : {"remote", "etag", "raw"})
            if (result.contains(field))
                reply.insert(field, result.value(field));
    return reply;
}
} // namespace HyprShelld::Accounts
