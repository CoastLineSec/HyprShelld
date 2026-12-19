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
        if (locked || !prompt) return VaultStatus::Locked;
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
