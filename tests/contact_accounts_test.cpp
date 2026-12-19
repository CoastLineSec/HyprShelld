#include "accountsd/contact_accounts.h"
#include "accountsd/contact_accounts_service.h"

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
        if (locked || (!prompt && credential.providerId != "fastmail-contacts")) return VaultStatus::Locked;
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
private slots:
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
