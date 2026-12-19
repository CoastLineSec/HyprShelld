#include "accountsd/contact_accounts.h"
#include "accountsd/contact_accounts_service.h"
#include "accountsd/google_crypto.h"

#include <QDBusPendingReply>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using namespace HyprShelld::Accounts;

namespace {
using Map = QVariantMap;
using List = QVariantList;
const QString root = "https://carddav.fastmail.com/";
const QString book = root + "personal/";
const QString other = root + "work%40example.test/";
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QByteArray json(const Map &input) { return QJsonDocument::fromVariant(input).toJson(QJsonDocument::Compact); }

class Vault final : public CredentialVault {
public:
    QMap<QString, Credential> data;
    bool locked = false;
    int reads = 0;
    VaultStatus ensureReady(bool, GCancellable *) override { return VaultStatus::Ready; }
    VaultResult read(const CredentialReference &ref, bool interactive, GCancellable *) override {
        ++reads;
        if (interactive || locked) return {VaultStatus::Locked, {}};
        if (!data.contains(ref.generation)) return {VaultStatus::NotFound, {}};
        return {VaultStatus::Ready, data.value(ref.generation)};
    }
    VaultStatus write(const CredentialReference &ref, const Credential &credential,
                      bool prompt, GCancellable *) override {
        if (locked || (!prompt && credential.providerId == "carddav-password")) return VaultStatus::Locked;
        data.insert(ref.generation, credential);
        return VaultStatus::Ready;
    }
    VaultStatus remove(const CredentialReference &ref, bool, GCancellable *) override {
        data.remove(ref.generation);
        return VaultStatus::Ready;
    }
    VaultStatus removeAccount(const QString &, bool, GCancellable *) override { return VaultStatus::Failed; }
};

struct Fixture {
    QTemporaryDir dir;
    const QString path = dir.filePath("accounts.json");
    std::shared_ptr<Vault> vault = std::make_shared<Vault>();
    ContactCancellation cancel;
    Map discover{{"action", "discover"}, {"provider", "fastmail"}, {"login", "private@example.test"},
                 {"label", "Test"}, {"password", "synthetic-only-password"}};
    List books{Map{{"id", book}, {"label", "Home"}, {"writable", true}},
               Map{{"id", other}, {"label", "Office"}, {"writable", false}}};
    Map latest;
    Map network{{"ok", true}, {"writable", true}, {"records", List{}}};
    std::function<void()> during;
    int calls = 0;
    ContactAccounts::Provider provider = [this](const Map &request, const QString &login,
                                                const QByteArray &password, const std::atomic_bool &) {
        latest = request;
        ++calls;
        if (login != discover.value("login") || password != discover.value("password").toByteArray())
            return Map{{"ok", false}};
        if (request.value("action") == "discover")
            return Map{{"ok", true}, {"books", books}, {"password", password}};
        if (during) during();
        return network;
    };
    ContactAccounts contacts{path, vault, provider};
    Map manage(const Map &input) { return contacts.request(":1.9", true, input, cancel); }
    Map transfer(const Map &input) { return contacts.request(":1.8", false, input, cancel); }
    Map add() {
        const auto found = manage(discover);
        return manage({{"action", "connect"}, {"token", found.value("token")}, {"selected", List{book}}});
    }
    Map account() const {
        return contacts.status().value("accounts").toList().value(0).toMap();
    }
    Map operation(const QString &action) const {
        const auto entry = account();
        return {{"action", action}, {"id", entry.value("id")}, {"generation", entry.value("generation")},
                {"book", book}};
    }
};

struct BrowserFixture {
    Fixture base;
    QString identity = "u-test";
    QString expected;
    bool badScope = false;
    bool interrupt = false;
    bool pending = false;
    QString error;
    int renewals = 0;
    Map operation;
    Map discover{{"action", "discover"}, {"provider", "fastmail-jmap"}, {"requestId", uuid()},
                 {"label", "Sample"}};
    ContactAccounts::BrowserRoute route{
        "client-id",
        [this](const Map &request, const QString &subject, const QByteArray &access,
               const std::atomic_bool &) -> Map {
            operation = request;
            if (!error.isEmpty())
                return {{"ok", false}, {"code", error}};
            if (subject != identity || !access.startsWith("short-"))
                return {{"ok", false}};
            if (request.value("action") == "discover") {
                List books{Map{{"id", "home"}, {"label", "Home"}, {"writable", true}},
                           Map{{"id", "team"}, {"label", "Team"}, {"writable", false}}};
                return {{"ok", true}, {"books", books}};
            }
            if (request.value("action") == "pull")
                return {{"ok", true}, {"records", List{}}, {"groups", List{Map{{"id","friends"}}}},
                        {"writable", true}, {"cursor", "snapshot-1"}};
            return {{"ok", true}, {"remote", "remote-id"}, {"access", access}};
        },
        [this](const QString &request, const ResolvedAccount &account, const Credential &current,
               const ContactCancellation &) -> RegisteredServiceAuthorization {
            expected = account.identity;
            if (request.isEmpty()) {
                ++renewals;
                pending = AccountStore(base.path).loadContacts().second.contains(R"("renewalPending":true)");
                if (interrupt || current.providerId != "fastmail" || current.refreshToken.isEmpty()
                    || current.issuer != "https://api.fastmail.com")
                    return {};
            }
            RegisteredServiceAuthorization grant;
            grant.serviceKind = "contacts";
            grant.adapter = "fastmail-jmap-contacts";
            grant.providerId = "fastmail";
            grant.identity = identity;
            grant.details.resourceId = identity;
            grant.grantedScopes = {"urn:ietf:params:jmap:core", "urn:ietf:params:jmap:contacts"};
            if (badScope)
                grant.grantedScopes.append("urn:ietf:params:jmap:mail");
            grant.credential.providerId = "fastmail";
            grant.credential.issuer = "https://api.fastmail.com";
            grant.credential.refreshToken = "rotation-" + QByteArray::number(renewals);
            grant.mailAccessToken = "short-" + QByteArray::number(renewals);
            grant.mailAccessExpiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 60000;
            return grant;
        }};
    ContactAccounts accounts{base.path, base.vault, base.provider, route};
    Map manage(const Map &input) { return accounts.request(":1.9", true, input, base.cancel); }
    Map transfer(const Map &input) { return accounts.request(":1.8", false, input, base.cancel); }
    Map add() {
        const auto found = manage(discover);
        if (!found.value("ok").toBool()) return found;
        return manage({{"action","connect"},{"token",found.value("token")},{"selected",List{"home"}}});
    }
    Map call(const QString &action) {
        auto input = base.operation(action);
        input["book"] = "home";
        return input;
    }
};

struct ScopedFixture {
    explicit ScopedFixture(const QString &provider)
        : microsoft(provider == "microsoft") {
        discover["provider"] = provider;
        if (microsoft) pull.remove("groups");
    }
    Fixture base;
    const bool microsoft;
    const QString folder = microsoft ? "AAMk-T_123==" : "contacts";
    QString issuer = microsoft ? "https://login.microsoftonline.com/" + uuid() + "/v2.0"
                               : QStringLiteral("accounts.google.com");
    QString expectedIssuer;
    QStringList expectedScopes;
    bool extraScope = false;
    QString subject = "sample-subject";
    QString expected;
    int calls = 0;
    int renewals = 0;
    bool escalate = false;
    bool rotate = false;
    Map latest;
    Map discover{{"action", "discover"}, {"requestId", uuid()},
                 {"label", "Example"}};
    Map pull{{"ok", true}, {"records", List{}}, {"groups", List{}}, {"cursor", "sync-token"}};
    ContactAccounts::BrowserRoute route{
        microsoft ? uuid() : QStringLiteral("test-client.apps.googleusercontent.com"),
        [this](const Map &request, const QString &identity, const QByteArray &access,
               const std::atomic_bool &) -> Map {
            ++calls;
            latest = request;
            if (identity != subject || access != "transient-bearer")
                return {{"ok", false}};
            const auto writable = request.value("writable").toBool();
            if (request.value("action") == "discover") {
                List books{Map{{"id", folder}, {"label", "Work / Team"}, {"writable", writable}}};
                if (microsoft)
                    books.append(Map{{"id", "default"}, {"label", "Contacts"}, {"writable", writable}});
                return {{"ok", true}, {"books", books}};
            }
            if (request.value("action") == "pull") {
                auto result = pull;
                result["writable"] = writable;
                return result;
            }
            const auto remote = microsoft ? "AAM-id" : "people/p123";
            const Map record{{"remote", remote}, {"etag", "v2"}, {"card", Map{{"firstName", "Saved"}}}};
            return {{"ok", true}, {"remote", remote}, {"record", record}, {"transient", access}};
        },
        [this](const QString &request, const ResolvedAccount &account, const Credential &current,
               const ContactCancellation &) -> RegisteredServiceAuthorization {
            expected = account.identity;
            expectedIssuer = account.server;
            expectedScopes = account.grantedScopes;
            RegisteredServiceAuthorization grant;
            grant.serviceKind = "contacts";
            grant.adapter = microsoft ? "microsoft-graph-contacts" : "google-people-api";
            grant.providerId = microsoft ? "microsoft" : "google";
            grant.identity = subject;
            grant.details.resourceId = subject;
            grant.grantedScopes = account.grantedScopes;
            if (extraScope)
                grant.grantedScopes.append("Mail.Read");
            grant.details.authorizedOperations = {"read"};
            if (escalate || (microsoft ? expectedScopes.contains("Contacts.ReadWrite")
                                       : !expectedScopes.last().endsWith(".readonly")))
                grant.details.authorizedOperations.append("write");
            if (request.isEmpty()) {
                ++renewals;
                if (current.providerId != grant.providerId || current.refreshToken.isEmpty()
                    || current.dpopKey.isEmpty() != microsoft || !current.identity.isEmpty())
                    return {};
                grant.credential = current;
                if (rotate)
                    grant.credential.refreshToken = "rotated-refresh";
            } else {
                grant.credential.providerId = grant.providerId;
                grant.credential.refreshToken = "initial-refresh";
                if (!microsoft)
                    grant.credential.dpopKey = HyprShelld::GoogleCrypto::generateDpopPrivateKey();
                grant.credential.oidcNonce = QString::fromLatin1(HyprShelld::GoogleCrypto::randomUrlToken());
            }
            grant.credential.issuer = issuer;
            grant.mailAccessToken = "transient-bearer";
            grant.mailAccessExpiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 120000;
            return grant;
        }};
    ContactAccounts accounts{base.path, base.vault, base.provider, {},
        microsoft ? ContactAccounts::BrowserRoute{} : route, microsoft ? route : ContactAccounts::BrowserRoute{}};
    Map manage(const Map &input) { return accounts.request(":1.9", true, input, base.cancel); }
    Map transfer(const Map &input) { return accounts.request(":1.8", false, input, base.cancel); }
    Map add() {
        const auto found = manage(discover);
        if (!found.value("ok").toBool()) return found;
        return manage({{"action", "connect"}, {"token", found.value("token")}, {"selected", List{folder}}});
    }
    Map operation(const QString &action) const {
        auto item = base.operation(action);
        item["book"] = folder;
        return item;
    }
};

AccountSnapshot legacyAccount(const QString &provider, const QString &server)
{
    AccountSnapshot result;
    const auto id = uuid(), grant = uuid();
    const auto checked = QDateTime::currentDateTimeUtc();
    const auto principal = server + "/principals/person/";
    const bool nextcloud = provider == "nextcloud";
    result.accounts.append({id, provider, server, nextcloud ? QStringLiteral("person") : principal,
                            "Legacy", grant, checked, false, false});
    result.grants.append({grant, id, nextcloud ? "nextcloud-login" : "caldav-password",
                          {id, uuid()}, {}, {}, false});
    if (!nextcloud) {
        ServiceConnection calendar;
        calendar.id = uuid();
        calendar.accountId = id;
        calendar.grantIds = {grant};
        calendar.lastCheckedUtc = checked;
        calendar.calendar = CalendarServiceDetails{server, principal, server + "/calendars/person/",
            {{server + "/calendars/person/home/", "Personal"}}};
        result.serviceConnections.append(calendar);
        result.consumerBindings.append({uuid(), id, calendar.id, "eds-calendar", false, {}});
    }
    return result;
}

AccountSnapshot fullRegistry()
{
    AccountSnapshot result;
    for (int i = 0; i < 32; ++i) {
        const auto id = uuid(), grant = uuid();
        result.accounts.append({id, "fastmail", "https://api.fastmail.com", "u-user-" + QString::number(i),
                                "Example", grant, QDateTime::currentDateTimeUtc(), false, false});
        result.grants.append({grant, id, "fastmail-oauth", {id, uuid()}, "sample-client",
                             {"urn:ietf:params:jmap:core"}, false});
    }
    return result;
}
} // namespace

class ContactAccountsTest final : public QObject {
    Q_OBJECT

    void verifyPreset(const QString &provider, const QString &legacyId, const QString &base,
                      const QString &server, const QString &target, const QString &denied)
    {
        for (const bool linked : {false, true}) {
            Fixture f;
            AccountStore store(f.path);
            const auto legacy = legacyAccount(legacyId, base);
            QCOMPARE(store.save(legacy), StoreStatus::Ready);
            f.discover["provider"] = provider;
            if (linked)
                f.discover["accountId"] = legacy.accounts.first().id;
            if (provider == "nextcloud" || provider == "synology")
                f.discover["url"] = server;
            f.books = {Map{{"id", target}, {"label", "Work"}, {"writable", true}, {"shared", true}}};
            const auto found = f.manage(f.discover);
            QVERIFY2(found.value("ok").toBool(), qPrintable(found.value("error").toString()));
            QCOMPARE(f.latest.value("url"), server);
            QCOMPARE(f.latest.value("provider"), provider);
            QVERIFY(f.vault->data.isEmpty());
            QVERIFY(!f.latest.contains("password"));
            QVERIFY(f.manage({{"action", "connect"}, {"token", found.value("token")},
                              {"selected", List{target}}}).value("ok").toBool());
            const auto row = f.account();
            QCOMPARE(row.value("provider"), provider);
            QCOMPARE(row.value("id") == legacy.accounts.first().id, linked);
            if (linked && provider == "nextcloud")
                QCOMPARE(row.value("server"), base);
            QVERIFY(row.value("books").toList().first().toMap().value("shared").toBool());
            QCOMPARE(f.vault->data.size(), 1);
            QCOMPARE(f.vault->data.first().providerId, "carddav-password");
            QCOMPARE(f.vault->data.first().issuer, server);
            QVERIFY(!f.vault->data.contains(legacy.grants.first().credential.generation));
            ContactAccounts restarted(f.path, f.vault, f.provider);
            auto pull = f.operation("pull");
            pull["book"] = denied;
            QVERIFY(!restarted.request(":1.8", false, pull, f.cancel).value("ok").toBool());
            pull["book"] = target;
            pull["url"] = "https://wrong.test/";
            QVERIFY(restarted.request(":1.8", false, pull, f.cancel).value("ok").toBool());
            QCOMPARE(f.latest.value("url"), server);
            QCOMPARE(f.latest.value("book"), target);
            QVERIFY(f.manage(f.operation("remove")).value("ok").toBool());
            QVERIFY(f.vault->data.isEmpty());
            QCOMPARE(store.load().snapshot, legacy);
            f.books = {Map{{"id", denied}, {"label", "Other"}, {"writable", true}}};
            QVERIFY(!f.manage(f.discover).value("ok").toBool());
            QVERIFY(f.vault->data.isEmpty());
        }
    }

private slots:
    void nextcloudPreset() {
        const QString base = "https://cloud.example.test:8443/office";
        const auto server = base + "/remote.php/dav/";
        verifyPreset("nextcloud", "nextcloud", base, server,
                     server + "addressbooks/users/person/contacts/", server + "addressbooks/system/directory/");
        Fixture f;
        const auto legacy = legacyAccount("nextcloud", base);
        QCOMPARE(AccountStore(f.path).save(legacy), StoreStatus::Ready);
        f.discover["provider"] = "nextcloud";
        f.discover["accountId"] = legacy.accounts.first().id;
        f.discover["url"] = "https://wrong.test/remote.php/dav/";
        QVERIFY(!f.manage(f.discover).value("ok").toBool());
        f.discover["url"] = base + "/other/remote.php/dav/";
        QVERIFY(!f.manage(f.discover).value("ok").toBool());
        QCOMPARE(f.calls, 0);
    }

    void icloudPreset() {
        verifyPreset("icloud", "icloud", "https://caldav.icloud.com", "https://contacts.icloud.com/",
                     "https://p23-contacts.icloud.com/42/carddavhome/card/",
                     "https://p23-contacts.icloud.com.example.test/42/carddavhome/card/");
        Fixture f;
        f.discover["provider"] = "icloud";
        f.discover["url"] = "https://p23-contacts.icloud.com/";
        QVERIFY(!f.manage(f.discover).value("ok").toBool());
        QCOMPARE(f.calls, 0);
    }

    void mailboxPreset() {
        verifyPreset("mailbox-org", "mailbox", "https://dav.mailbox.org/caldav",
                     "https://dav.mailbox.org/carddav/", "https://dav.mailbox.org/carddav/contacts/",
                     "https://dav.mailbox.org.example.test/carddav/contacts/");
        Fixture f;
        f.discover["provider"] = "mailbox-org";
        f.discover["url"] = "https://dav.mailbox.org/caldav/";
        QVERIFY(!f.manage(f.discover).value("ok").toBool());
        QCOMPARE(f.calls, 0);
    }

    void synologyPreset() {
        const QString server = "https://nas.example.test:5001/carddav/person/contacts/";
        verifyPreset("synology", "synology", "https://nas.example.test:5001/caldav",
                     server, server, "https://nas.example.test:5001/carddav/person/other/");
        Fixture f;
        f.discover["provider"] = "synology";
        f.discover["url"] = "http://nas.example.test:5000/carddav/person/contacts/";
        QVERIFY(!f.manage(f.discover).value("ok").toBool());
        QCOMPARE(f.calls, 0);
    }

    void missingOrMismatchedPreset() {
        Fixture f;
        const auto legacy = legacyAccount("icloud", "https://caldav.icloud.com");
        QCOMPARE(AccountStore(f.path).save(legacy), StoreStatus::Ready);
        f.discover["provider"] = "mailbox-org";
        f.discover["accountId"] = legacy.accounts.first().id;
        QVERIFY(!f.manage(f.discover).value("ok").toBool());
        f.discover.remove("accountId");
        f.discover["provider"] = "yahoo";
        f.discover["url"] = "https://contacts.example.test/";
        QVERIFY(!f.manage(f.discover).value("ok").toBool());
        QCOMPARE(f.calls, 0);
    }

    void consentAndPrivateVault() {
        Fixture f;
        QVERIFY(!f.transfer(f.discover).value("ok").toBool());
        QCOMPARE(f.calls, 0);
        const auto found = f.manage(f.discover);
        QVERIFY2(found.value("ok").toBool(), qPrintable(found.value("error").toString()));
        QVERIFY(!json(found).contains("synthetic-only"));
        QVERIFY(!f.latest.contains("password"));
        const Map grant{{"action", "connect"}, {"token", found.value("token")}, {"selected", List{book}}};
        QVERIFY(!f.contacts.request(":1.10", true, grant, f.cancel).value("ok").toBool());
        QVERIFY(!f.transfer(grant).value("ok").toBool());
        QVERIFY(!f.manage({{"action", "connect"}, {"token", found.value("token")},
                           {"selected", List{root + "other/"}}}).value("ok").toBool());
        QVERIFY(f.vault->data.isEmpty());
        QVERIFY(f.manage(grant).value("ok").toBool());
        QVERIFY(!f.manage(grant).value("ok").toBool());
        QCOMPARE(f.vault->data.size(), 1);
        const auto saved = f.vault->data.first();
        QCOMPARE(saved.providerId, "carddav-password");
        QCOMPARE(saved.issuer, root);
        QCOMPARE(parseCredential(serializeCredential(saved)).credential, saved);
        auto forged = serializeCredential(saved);
        forged.replace("carddav-password", "webdav-password");
        QCOMPARE(parseCredential(forged).status, VaultStatus::Invalid);
        const auto file = AccountStore(f.path).loadContacts().second;
        QVERIFY(!file.contains("synthetic-only"));
        QVERIFY(!file.contains("private@example.test"));
        QVERIFY(!QFileInfo::exists(f.path));
        const auto status = json(f.contacts.status());
        QVERIFY(!status.contains("synthetic-only"));
        QVERIFY(!status.contains("private@example.test"));
        QVERIFY(!status.contains(f.vault->data.firstKey().toUtf8()));
        QVERIFY(!status.contains("secret"));
        QVERIFY(f.contacts.dependsOn(f.account().value("id").toString()));
        ContactAccounts restarted(f.path, f.vault, f.provider);
        QCOMPARE(restarted.status(), f.contacts.status());
        QVERIFY(restarted.request(":1.8", false, f.operation("pull"), f.cancel).value("ok").toBool());
    }

    void invalidDiscoveryAndCancellation() {
        Fixture f;
        f.discover["url"] = "https://wrong.test/";
        QVERIFY(!f.manage(f.discover).value("ok").toBool());
        f.discover["provider"] = "custom";
        f.discover["url"] = "http://wrong.test/";
        QVERIFY(!f.manage(f.discover).value("ok").toBool());
        QCOMPARE(f.calls, 0);
        f.discover["url"] = "https://wrong.test/";
        QVERIFY(!f.manage(f.discover).value("ok").toBool());
        f.discover["url"] = root;
        f.books.append(f.books.first());
        QVERIFY(!f.manage(f.discover).value("ok").toBool());
        f.books.removeLast();
        const auto found = f.manage(f.discover);
        QVERIFY(found.value("ok").toBool());
        QVERIFY(f.manage({{"action","cancel"},{"token",found.value("token")}}).value("ok").toBool());
        QVERIFY(!f.manage({{"action","connect"},{"token",found.value("token")},
                           {"selected",List{book}}}).value("ok").toBool());
        QVERIFY(f.vault->data.isEmpty());
    }

    void exactBookRightsAndRevocation() {
        Fixture f;
        QVERIFY(f.add().value("ok").toBool());
        auto pull = f.operation("pull");
        auto forged = pull;
        forged["book"] = other;
        QVERIFY(!f.transfer(forged).value("ok").toBool());
        forged = pull;
        forged["generation"] = uuid();
        QVERIFY(!f.transfer(forged).value("ok").toBool());
        QVERIFY(!f.manage(pull).value("ok").toBool());
        QCOMPARE(f.vault->reads, 0);
        pull["url"] = "https://wrong.test/";
        f.network["writable"] = false;
        QVERIFY(f.transfer(pull).value("ok").toBool());
        QCOMPARE(f.latest.value("url"), root);
        QCOMPARE(f.transfer(f.operation("put")).value("code"), "forbidden");
        auto select = f.operation("select");
        select["selected"] = List{other};
        QVERIFY(f.manage(select).value("ok").toBool());
        QVERIFY(!f.transfer(pull).value("ok").toBool());
        pull["book"] = other;
        QVERIFY(f.transfer(pull).value("ok").toBool());
        auto pause = f.operation("pause");
        pause["paused"] = true;
        QVERIFY(!f.transfer(pause).value("ok").toBool());
        QVERIFY(f.manage(pause).value("ok").toBool());
        QVERIFY(!f.transfer(pull).value("ok").toBool());
        pause["paused"] = false;
        QVERIFY(f.manage(pause).value("ok").toBool());
        QVERIFY(f.transfer(pull).value("ok").toBool());
        QVERIFY(f.manage(f.operation("remove")).value("ok").toBool());
        QVERIFY(f.vault->data.isEmpty());
        QVERIFY(!f.transfer(pull).value("ok").toBool());
        QVERIFY(f.account().isEmpty());
    }

    void replacementAndFailedCredentialSave() {
        Fixture f;
        QVERIFY(f.add().value("ok").toBool());
        auto previous = f.operation("pull");
        f.discover["accountId"] = previous.value("id");
        f.vault->locked = true;
        QVERIFY(!f.add().value("ok").toBool());
        QCOMPARE(f.operation("pull"), previous);
        QVERIFY(!f.transfer(previous).value("ok").toBool());
        f.vault->locked = false;
        QVERIFY(f.transfer(previous).value("ok").toBool());
        QVERIFY(f.add().value("ok").toBool());
        QVERIFY(!f.transfer(previous).value("ok").toBool());
        QCOMPARE(f.vault->data.size(), 1);
        QVERIFY(f.transfer(f.operation("pull")).value("ok").toBool());
        f.vault->data.first().issuer = "https://different.example.test/";
        QVERIFY(!f.transfer(f.operation("pull")).value("ok").toBool());
    }

    void lockedRemovalAndJournalRecovery() {
        Fixture f;
        QVERIFY(f.add().value("ok").toBool());
        const auto pull = f.operation("pull");
        f.vault->locked = true;
        QVERIFY(f.manage(f.operation("remove")).value("ok").toBool());
        QCOMPARE(f.vault->data.size(), 1);
        ContactAccounts restarted(f.path, f.vault, f.provider);
        QVERIFY(!restarted.request(":1.8", false, pull, f.cancel).value("ok").toBool());
        f.vault->locked = false;
        const auto found = restarted.request(":1.9", true, f.discover, f.cancel);
        QVERIFY(found.value("ok").toBool());
        const auto reply = restarted.request(":1.9", true, {{"action", "connect"},
            {"token", found.value("token")}, {"selected", List{book}}}, f.cancel);
        QVERIFY(reply.value("ok").toBool());
        QCOMPARE(f.vault->data.size(), 1);
    }

    void unsafeRegistryFailsClosed() {
        Fixture f;
        QVERIFY(f.add().value("ok").toBool());
        const auto op = f.operation("pull");
        const auto file = f.dir.filePath("contacts.json");
        QVERIFY(QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::ReadOther));
        QVERIFY(!f.contacts.status().value("ok").toBool());
        QVERIFY(!f.transfer(op).value("ok").toBool());
        QCOMPARE(f.vault->reads, 0);
        QCOMPARE(f.calls, 1);
    }

    void changedDuringTransfer() {
        Fixture f;
        QVERIFY(f.add().value("ok").toBool());
        auto pause = f.operation("pause");
        pause["paused"] = true;
        ContactAccounts second(f.path, f.vault, f.provider);
        f.during = [&] {
            QVERIFY(!second.status().value("accounts").toList().first().toMap().value("paused").toBool());
            QVERIFY(second.request(":1.9", true, pause, f.cancel).value("ok").toBool());
            QVERIFY(f.account().value("paused").toBool());
        };
        f.network["records"] = List{Map{{"private","server data"}}};
        const auto result = f.transfer(f.operation("pull"));
        QCOMPARE(result.value("code"), "stale");
        QVERIFY(!result.contains("records"));
        pause["paused"] = false;
        QVERIFY(f.manage(pause).value("ok").toBool());
        f.during = [&] { f.cancel.cancel(); };
        QCOMPARE(f.transfer(f.operation("delete")).value("code"), "uncertain");
    }

    void completeLegacyRegistryPreserved() {
        Fixture f;
        AccountStore legacy(f.path);
        auto before = fullRegistry();
        QCOMPARE(legacy.save(before), StoreStatus::Ready);
        QVERIFY(f.add().value("ok").toBool());
        f.discover["accountId"] = before.accounts.first().id;
        f.discover["login"] = "different@example.test";
        QVERIFY(f.add().value("ok").toBool());
        QCOMPARE(legacy.load().snapshot, before);
        QCOMPARE(f.contacts.status().value("accounts").toList().size(), 2);
        QVERIFY(f.contacts.dependsOn(before.accounts.first().id));
        before.accounts.first().removalPending = true;
        QCOMPARE(legacy.save(before), StoreStatus::Ready);
        for (const auto &item : f.contacts.status().value("accounts").toList()) {
            const auto entry = item.toMap();
            if (entry.value("id") != before.accounts.first().id) continue;
            QVERIFY(entry.value("paused").toBool());
            QVERIFY(!f.transfer({{"action", "pull"}, {"id", entry.value("id")},
                {"generation", entry.value("generation")}, {"book", book}}).value("ok").toBool());
        }
    }

    void unrelatedChangePreservesDiscovery() {
        Fixture f;
        QVERIFY(f.add().value("ok").toBool());
        const auto original = f.operation("pause");
        f.discover["login"] = "second@example.test";
        const auto second = f.manage(f.discover);
        QVERIFY(second.value("ok").toBool());
        auto pause = original;
        pause["paused"] = true;
        QVERIFY(f.manage(pause).value("ok").toBool());
        QVERIFY(f.manage({{"action", "connect"}, {"token", second.value("token")},
                          {"selected", List{book}}}).value("ok").toBool());
        QCOMPARE(f.contacts.status().value("accounts").toList().size(), 2);
    }

    void googleReadOnlyAndScopedCredentials() {
        ScopedFixture f("google");
        QVERIFY(f.accounts.status().value("googleRegistered").toBool());
        QVERIFY(!f.base.contacts.status().value("googleRegistered").toBool());
        f.escalate = true;
        QVERIFY(!f.add().value("ok").toBool());
        QCOMPARE(f.calls, 0);
        f.escalate = false;
        QVERIFY(f.add().value("ok").toBool());
        QCOMPARE(f.latest.value("writable"), false);
        QCOMPARE(f.base.vault->data.size(), 1);
        const auto saved = f.base.vault->data.first();
        QCOMPARE(saved.providerId, "google-contacts-readonly");
        QCOMPARE(saved.identity, f.subject);
        QCOMPARE(parseCredential(serializeCredential(saved)).credential, saved);
        auto wrongRole = serializeCredential(saved);
        wrongRole.replace("google-contacts-readonly", "google");
        QCOMPARE(parseCredential(wrongRole).status, VaultStatus::Invalid);
        const auto registry = AccountStore(f.base.path).loadContacts().second;
        QVERIFY(!registry.contains("initial-refresh"));
        QVERIFY(!registry.contains("transient-bearer"));
        QVERIFY(!json(f.accounts.status()).contains("sample-subject"));
        for (const auto action : {"put", "delete", "createGroup"}) {
            auto write = f.operation(action);
            write["writable"] = true;
            QCOMPARE(f.transfer(write).value("code"), "forbidden");
        }
        QCOMPARE(f.calls, 1);
        auto pull = f.operation("pull");
        pull["writable"] = true;
        QVERIFY(f.transfer(pull).value("ok").toBool());
        QCOMPARE(f.latest.value("writable"), false);
        QCOMPARE(f.add().value("code"), "duplicate");
    }

    void googleDeltaAndRenewal() {
        ScopedFixture f("google");
        QVERIFY(f.add().value("ok").toBool());
        auto pull = f.operation("pull");
        f.pull["delta"] = true;
        f.pull["removed"] = List{"people/old"};
        QCOMPARE(f.transfer(pull).value("code"), "incomplete");
        pull["cursor"] = "previous";
        ContactAccounts restarted(f.base.path, f.base.vault, f.base.provider, {}, f.route);
        const auto delta = restarted.request(":1.8", false, pull, f.base.cancel);
        QCOMPARE(f.latest.value("cursor"), "previous");
        QCOMPARE(delta.value("cursor"), "sync-token");
        QCOMPARE(delta.value("delta"), true);
        QCOMPARE(delta.value("removed"), f.pull.value("removed"));
        QCOMPARE(f.renewals, 1);
        QVERIFY(!f.base.account().value("reconnectRequired").toBool());
        f.rotate = true;
        ContactAccounts rotated(f.base.path, f.base.vault, f.base.provider, {}, f.route);
        QVERIFY(rotated.request(":1.8", false, pull, f.base.cancel).value("ok").toBool());
        QCOMPARE(f.base.vault->data.size(), 1);
        QCOMPARE(f.base.vault->data.first().refreshToken, "rotated-refresh");
        QCOMPARE(f.renewals, 2);
        pull["cursor"] = QString(4097,'a');
        QVERIFY(!f.transfer(pull).value("ok").toBool());
    }

    void googleLinkedSubjectAndWriteReview() {
        ScopedFixture f("google");
        const auto id = uuid(), grant = uuid();
        AccountSnapshot legacy;
        legacy.accounts.append({id, "google", "https://accounts.google.com", "linked-user",
            "Linked", grant, QDateTime::currentDateTimeUtc(), false, false});
        legacy.grants.append({grant, id, "google-oauth", {id, uuid()}, "test-client.apps.googleusercontent.com",
                              {"openid", "email"}, false});
        QCOMPARE(AccountStore(f.base.path).save(legacy), StoreStatus::Ready);
        f.discover["accountId"] = id;
        QVERIFY(!f.add().value("ok").toBool());
        QCOMPARE(f.expected, "linked-user");
        f.subject = f.expected;
        QVERIFY(f.add().value("ok").toBool());
        const auto stale = f.operation("pull");
        f.discover["writable"] = true;
        QVERIFY(f.add().value("ok").toBool());
        QVERIFY(!f.transfer(stale).value("ok").toBool());
        QCOMPARE(f.base.vault->data.first().providerId, "google-contacts");
        auto put = f.operation("put");
        put["card"] = Map{{"groups", List{"contactGroups/team"}}};
        const auto result = f.transfer(put);
        QCOMPARE(result.value("record").toMap().value("remote"), "people/p123");
        QVERIFY(!result.contains("transient"));
        QCOMPARE(f.latest.value("writable"), true);
        put["card"] = Map{{"groups", List{"people/not-a-group"}}};
        QCOMPARE(f.transfer(put).value("code"), "forbidden");
        auto create = f.operation("createGroup");
        create["operation"] = uuid();
        create["label"] = "Team";
        QVERIFY(f.transfer(create).value("ok").toBool());
        QCOMPARE(AccountStore(f.base.path).load().snapshot, legacy);
        f.base.vault->data.first().providerId = "google-contacts-readonly";
        QVERIFY(!f.transfer(create).value("ok").toBool());
    }

    void microsoftReadOnlyAndSelectedFolders() {
        ScopedFixture f("microsoft");
        QVERIFY(f.accounts.status().value("microsoftRegistered").toBool());
        QVERIFY(!f.base.contacts.status().value("microsoftRegistered").toBool());
        QVERIFY(!f.base.manage(f.discover).value("ok").toBool());
        f.extraScope = true;
        QCOMPARE(f.add().value("code"), "authorization");
        f.extraScope = false;
        f.escalate = true;
        QCOMPARE(f.add().value("code"), "authorization");
        QCOMPARE(f.calls, 0);
        f.escalate = false;
        QVERIFY(f.add().value("ok").toBool());
        QVERIFY(f.expectedIssuer.isEmpty());
        QCOMPARE(f.expectedScopes, QStringList({"openid", "profile", "email", "Contacts.Read"}));
        QCOMPARE(f.base.account().value("writable"), false);
        QCOMPARE(f.base.account().value("books").toList().first().toMap().value("label"), "Work / Team");
        const auto saved = f.base.vault->data.first();
        QCOMPARE(saved.providerId, "microsoft-contacts-readonly");
        QCOMPARE(saved.clientId, f.route.clientId);
        QCOMPARE(saved.identity, f.subject);
        QCOMPARE(saved.issuer, f.issuer);
        QCOMPARE(parseCredential(serializeCredential(saved)).credential, saved);
        auto wrongRole = serializeCredential(saved);
        wrongRole.replace("microsoft-contacts-readonly", "microsoft");
        QCOMPARE(parseCredential(wrongRole).status, VaultStatus::Invalid);
        const auto status = json(f.accounts.status());
        QVERIFY(!status.contains(f.issuer.toUtf8()) && !status.contains(f.subject.toUtf8()));
        const auto registry = AccountStore(f.base.path).loadContacts().second;
        QVERIFY(!registry.contains("initial-refresh") && !registry.contains("transient-bearer"));
        auto pull = f.operation("pull");
        pull["writable"] = true;
        pull["book"] = "default";
        QCOMPARE(f.transfer(pull).value("code"), "stale");
        pull["book"] = f.folder;
        QVERIFY(f.transfer(pull).value("ok").toBool());
        QCOMPARE(f.latest.value("writable"), false);
        QCOMPARE(f.transfer(f.operation("put")).value("code"), "forbidden");
        QCOMPARE(f.transfer(f.operation("delete")).value("code"), "forbidden");
        QCOMPARE(f.calls, 2);
        QCOMPARE(f.add().value("code"), "duplicate");
    }

    void microsoftDeltaRefreshAndTenantBinding() {
        ScopedFixture f("microsoft");
        QVERIFY(f.add().value("ok").toBool());
        auto pull = f.operation("pull");
        f.pull["delta"] = true;
        f.pull["removed"] = List{"item-1"};
        QCOMPARE(f.transfer(pull).value("code"), "incomplete");
        pull["cursor"] = "previous";
        f.rotate = true;
        ContactAccounts restart(f.base.path, f.base.vault, f.base.provider, {}, {}, f.route);
        const auto result = restart.request(":1.8", false, pull, f.base.cancel);
        QCOMPARE(f.expectedIssuer, f.issuer);
        QCOMPARE(f.expected, f.subject);
        QCOMPARE(f.latest.value("cursor"), "previous");
        QCOMPARE(f.latest.value("book"), f.folder);
        QCOMPARE(result.value("removed"), f.pull.value("removed"));
        QCOMPARE(result.value("delta"), true);
        QCOMPARE(result.value("cursor"), "sync-token");
        QVERIFY(!result.contains("groups"));
        QCOMPARE(f.renewals, 1);
        QCOMPARE(f.base.vault->data.size(), 1);
        QCOMPARE(f.base.vault->data.first().refreshToken, "rotated-refresh");
        const auto original = f.issuer;
        f.issuer = "https://login.microsoftonline.com/" + uuid() + "/v2.0";
        ContactAccounts changed(f.base.path, f.base.vault, f.base.provider, {}, {}, f.route);
        QCOMPARE(changed.request(":1.8", false, pull, f.base.cancel).value("code"), "authorization");
        QCOMPARE(f.base.vault->data.first().issuer, original);
        f.discover["accountId"] = f.base.account().value("id");
        QCOMPARE(f.add().value("code"), "authorization");
        QCOMPARE(f.expectedIssuer, original);
        f.issuer = original;
        QVERIFY(changed.request(":1.8", false, pull, f.base.cancel).value("ok").toBool());
    }

    void microsoftLinkedReauthorization() {
        ScopedFixture f("microsoft");
        const auto id = uuid(), grant = uuid(), tenant = f.issuer;
        AccountSnapshot legacy;
        legacy.accounts.append({id, "microsoft", tenant, "linked-user",
            "Linked", grant, QDateTime::currentDateTimeUtc(), false, false});
        legacy.grants.append({grant, id, "microsoft-oauth", {id, uuid()}, f.route.clientId,
                              {"openid", "profile", "email"}, false});
        QCOMPARE(AccountStore(f.base.path).save(legacy), StoreStatus::Ready);
        f.discover["accountId"] = id;
        QCOMPARE(f.add().value("code"), "authorization");
        QCOMPARE(f.expected, "linked-user");
        QCOMPARE(f.expectedIssuer, tenant);
        f.subject = f.expected;
        QVERIFY(f.add().value("ok").toBool());
        const auto previous = f.operation("pull");
        f.discover["writable"] = true;
        QVERIFY(f.add().value("ok").toBool());
        QCOMPARE(f.expectedScopes, QStringList({"openid", "profile", "email", "Contacts.ReadWrite"}));
        QCOMPARE(f.transfer(previous).value("code"), "stale");
        QCOMPARE(f.base.vault->data.size(), 1);
        QCOMPARE(f.base.vault->data.first().providerId, "microsoft-contacts");
        QCOMPARE(f.transfer(f.operation("createGroup")).value("code"), "invalid");
        auto put = f.operation("put");
        put["card"] = Map{{"groups", List{"group"}}};
        QCOMPARE(f.transfer(put).value("code"), "unsupported");
        put["card"] = Map{{"firstName", "Saved"}};
        auto result = f.transfer(put);
        QCOMPARE(result.value("record").toMap().value("remote"), "AAM-id");
        QVERIFY(!result.contains("transient"));
        QVERIFY(f.latest.value("writable").toBool());
        QCOMPARE(AccountStore(f.base.path).load().snapshot, legacy);
        f.base.vault->data.first().providerId = "microsoft-contacts-readonly";
        QVERIFY(!f.transfer(put).value("ok").toBool());
    }

    void independentBrowserAuthorization() {
        BrowserFixture f;
        QVERIFY(!f.base.contacts.status().value("fastmailRegistered").toBool());
        QVERIFY(f.accounts.status().value("fastmailRegistered").toBool());
        QVERIFY(!f.base.manage(f.discover).value("ok").toBool());
        f.badScope = true;
        QVERIFY(!f.add().value("ok").toBool());
        QVERIFY(f.base.vault->data.isEmpty());
        f.badScope = false;
        QVERIFY(f.add().value("ok").toBool());
        QCOMPARE(f.base.vault->data.size(), 1);
        const auto original = f.base.vault->data.first();
        QCOMPARE(original.providerId, "fastmail-contacts");
        QCOMPARE(original.clientId, "client-id");
        QCOMPARE(original.identity, f.identity);
        QCOMPARE(parseCredential(serializeCredential(original)).credential, original);
        auto envelope = serializeCredential(original);
        envelope.replace("fastmail-contacts", "fastmail");
        QCOMPARE(parseCredential(envelope).status, VaultStatus::Invalid);
        const auto before = f.call("pull");
        QVERIFY(f.transfer(before).value("ok").toBool());
        QCOMPARE(f.renewals, 0);
        ContactAccounts restarted(f.base.path, f.base.vault, f.base.provider, f.route);
        const auto pulled = restarted.request(":1.8", false, before, f.base.cancel);
        QCOMPARE(pulled.value("cursor"), "snapshot-1");
        QCOMPARE(pulled.value("groups").toList().size(), 1);
        QVERIFY(f.pending);
        QCOMPARE(f.renewals, 1);
        QCOMPARE(f.operation.value("selected").toStringList(), QStringList{"home"});
        QCOMPARE(before.value("generation"), f.base.account().value("generation"));
        QCOMPARE(f.base.vault->data.size(), 1);
        QVERIFY(original.refreshToken != f.base.vault->data.first().refreshToken);
        QVERIFY(restarted.request(":1.8", false, before, f.base.cancel).value("ok").toBool());
        QCOMPARE(f.renewals, 1);
        const auto registry = AccountStore(f.base.path).loadContacts().second;
        QVERIFY(!registry.contains("rotation-"));
        QVERIFY(!registry.contains("short-"));
        const auto status = json(f.accounts.status());
        QVERIFY(!status.contains("rotation-"));
        QVERIFY(!status.contains("short-"));
        QVERIFY(!status.contains(f.identity.toUtf8()));
        QCOMPARE(f.add().value("code"), "duplicate");
    }

    void membershipsAndGroupsRespectBookSelection() {
        BrowserFixture f;
        QVERIFY(f.add().value("ok").toBool());
        auto update = f.call("put");
        update["card"] = Map{{"books", List{"home","team"}}};
        QCOMPARE(f.transfer(update).value("code"), "forbidden");
        update["card"] = Map{{"books", List{"home"}}, {"groups",List{"friends"}}};
        update["selected"] = List{"team"};
        const auto written = f.transfer(update);
        QCOMPARE(written.value("remote"), "remote-id");
        QVERIFY(!written.contains("access"));
        QCOMPARE(f.operation.value("selected").toStringList(), QStringList{"home"});
        QCOMPARE(f.operation.value("card"), update.value("card"));
        auto create = f.call("createGroup");
        create["operation"] = uuid();
        create["label"] = "Neighbours";
        QVERIFY(f.transfer(create).value("ok").toBool());
        QCOMPARE(f.operation.value("label"), "Neighbours");
        create["book"] = "team";
        QVERIFY(!f.transfer(create).value("ok").toBool());
        auto select = f.call("select");
        select["selected"] = List{"home", "team"};
        QVERIFY(f.manage(select).value("ok").toBool());
        QCOMPARE(f.transfer(create).value("code"), "forbidden");
    }

    void rejectedBearerAndAmbiguousWrite() {
        BrowserFixture f;
        QVERIFY(f.add().value("ok").toBool());
        f.error = "unauthorized";
        const auto refused = f.transfer(f.call("pull"));
        QVERIFY(refused.value("error").toString().contains("Reconnect"));
        QVERIFY(!refused.value("error").toString().contains("password"));
        f.error.clear();
        QVERIFY(f.transfer(f.call("pull")).value("ok").toBool());
        QCOMPARE(f.renewals, 1);
        f.error = "uncertain";
        QCOMPARE(f.transfer(f.call("delete")).value("code"), "uncertain");
        f.error = "unknown-response";
        QCOMPARE(f.transfer(f.call("put")).value("code"), "uncertain");
    }

    void noReplayAfterInterruptedRenewal() {
        BrowserFixture f;
        QVERIFY(f.add().value("ok").toBool());
        f.interrupt = true;
        auto pull = f.call("pull");
        ContactAccounts active(f.base.path, f.base.vault, f.base.provider, f.route);
        QCOMPARE(active.request(":1.8", false, pull, f.base.cancel).value("code"), "authorization");
        QCOMPARE(f.renewals, 1);
        ContactAccounts restart(f.base.path, f.base.vault, f.base.provider, f.route);
        QVERIFY(!restart.request(":1.8", false, pull, f.base.cancel).value("ok").toBool());
        QCOMPARE(f.renewals, 1);
        QVERIFY(f.base.account().value("reconnectRequired").toBool());
        f.discover["accountId"] = pull.value("id");
        f.interrupt = false;
        QVERIFY(f.add().value("ok").toBool());
        QVERIFY(!f.transfer(pull).value("ok").toBool());
        QVERIFY(restart.request(":1.8", false, f.call("pull"), f.base.cancel).value("ok").toBool());
        QCOMPARE(f.renewals, 2);
    }

    void linkedFastmailSubjectAndRouteSwitch() {
        BrowserFixture f;
        const auto legacy = fullRegistry();
        QCOMPARE(AccountStore(f.base.path).save(legacy), StoreStatus::Ready);
        f.discover["accountId"] = legacy.accounts.first().id;
        QVERIFY(!f.add().value("ok").toBool());
        QCOMPARE(f.expected, legacy.accounts.first().identity);
        f.identity = f.expected;
        QVERIFY(f.add().value("ok").toBool());
        const auto pull = f.call("pull");
        QCOMPARE(f.base.manage(f.base.discover).value("code"), "confirmParallel");
        f.base.discover["accountId"] = pull.value("id");
        QCOMPARE(f.base.manage(f.base.discover).value("code"), "replaceRoute");
        f.base.discover["replaceRoute"] = true;
        QVERIFY(f.base.add().value("ok").toBool());
        QCOMPARE(f.base.account().value("provider"), "fastmail");
        QCOMPARE(f.base.account().value("id"), pull.value("id"));
        f.discover.remove("accountId");
        f.discover["confirmParallel"] = true;
        QCOMPARE(f.add().value("code"), "duplicate");
        f.identity = "u-unrelated";
        QVERIFY(f.add().value("ok").toBool());
        QVERIFY(!f.transfer(pull).value("ok").toBool());
        QCOMPARE(AccountStore(f.base.path).load().snapshot, legacy);
        QCOMPARE(f.base.vault->data.size(), 2);
    }

    void unverifiedBusPeers() {
        Fixture f;
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        ContactAccountsService service(bus, f.path, f.vault);
        const QString path = "/org/hyprshelld/Accounts1/Contacts";
        QVERIFY(bus.registerObject(path, &service, QDBusConnection::ExportAllSlots));
        for (const auto method : {"Manage", "Transfer"}) {
            auto call = QDBusMessage::createMethodCall(bus.baseService(), path,
                "org.hyprshelld.Accounts.Contacts1", method);
            call << json(f.discover);
            const QDBusPendingReply<QByteArray> result = bus.asyncCall(call);
            QTRY_VERIFY(result.isFinished());
            QVERIFY(!result.isError());
            QVERIFY(result.value().isEmpty());
        }
        QVERIFY(f.vault->data.isEmpty());
        QVERIFY(!QFileInfo::exists(f.dir.filePath("contacts.json")));
        bus.unregisterObject(path);
    }
};

QTEST_GUILESS_MAIN(ContactAccountsTest)
#include "contact_accounts_test.moc"
