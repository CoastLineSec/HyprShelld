#include "accountsd/contact_accounts.h"
#include "contactsd/contact_store.h"
#include "contactsd/protocol.h"
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using namespace HyprShelld;
using namespace HyprShelld::Accounts;

namespace {
using Map = QVariantMap;
using List = QVariantList;

class TestVault final : public CredentialVault {
public:
    QMap<QString, Credential> data;
    VaultStatus ensureReady(bool, GCancellable *) override { return VaultStatus::Ready; }
    VaultResult read(const CredentialReference &ref, bool, GCancellable *) override {
        if (!data.contains(ref.generation))
            return {VaultStatus::NotFound, {}};
        return {VaultStatus::Ready, data.value(ref.generation)};
    }
    VaultStatus write(const CredentialReference &ref, const Credential &secret, bool, GCancellable *) override {
        data.insert(ref.generation, secret);
        return VaultStatus::Ready;
    }
    VaultStatus remove(const CredentialReference &ref, bool, GCancellable *) override {
        data.remove(ref.generation);
        return VaultStatus::Ready;
    }
    VaultStatus removeAccount(const QString &, bool, GCancellable *) override { return VaultStatus::Failed; }
};

// Exercise the same JSON type conversions used at both private bus boundaries.
Map wire(const Map &input) {
    return QJsonDocument::fromJson(Contacts::encode(input)).object().toVariantMap();
}
} // namespace

class ContactPipelineTest : public QObject {
    Q_OBJECT
private slots:
    void sharingThroughAccountLifecycle_data() {
        QTest::addColumn<bool>("browser");
        QTest::newRow("app-password") << false;
        QTest::newRow("browser") << true;
    }
    void sharingThroughAccountLifecycle() {
        QFETCH(bool, browser);
        const QString source = browser ? "Shared" : "https://carddav.fastmail.com/shared/";
        const QString profile(64, 'e');
        QTemporaryDir dir;
        auto vault = std::make_shared<TestVault>();
        int refreshes = 0, people = 0;
        ContactCancellation cancel;
        auto authorize = [&](const QString &, const ResolvedAccount &a, const Credential &, const ContactCancellation &) {
            RegisteredServiceAuthorization auth;
            auth.providerId = "fastmail";
            auth.serviceKind = "contacts";
            auth.adapter = "fastmail-jmap-contacts";
            auth.identity = auth.details.resourceId = "u-personal";
            auth.grantedScopes = a.grantedScopes;
            auth.credential.providerId = "fastmail";
            auth.credential.issuer = a.server;
            auth.credential.refreshToken = "fixture-refresh-" + QByteArray::number(++refreshes);
            auth.mailAccessToken = "fixture-access";
            auth.mailAccessExpiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 120000;
            return auth;
        };
        auto provider = [&](const Map &op, const QString &identity, const QByteArray &token, const std::atomic_bool &) -> Map {
            if (identity != (browser ? "u-personal" : "login@example.test") ||
                token != (browser ? "fixture-access" : "fixture-local"))
                return Contacts::failure("Wrong authorization");
            if (op.value("action") == "discover")
                return {{"ok",true},{"books",List{Map{{"id",source},{"label","Work"},{"writable",true}}}}};
            if (op.value("action") != "pull" || op.value("book") != source)
                return Contacts::failure("Wrong book");
            ++people;
            const Map channel{{"label","Office"},{"value","work@example.test"}};
            const Map fields{{"firstName","Avery"},{"emails",List{channel}},{"notes","Never a suggestion"}};
            Map entry{{"remote","rid"},{"etag","v1"},{"card",fields},{"uid","person"}};
            if (browser) entry["books"] = QStringList{source};
            return {{"ok",true},{"records",List{entry}},{"groups",List{}},{"cursor","state1"},{"writable",true}};
        };
        ContactAccounts accounts(dir.filePath("accounts.json"),vault,provider,{"fixture-client",provider,authorize});
        auto manage = [&](Map input) {return wire(accounts.request(":1.9",true,wire(input),cancel));};
        Contacts::ContactStore contacts(dir.filePath("contacts"));
        auto run = [&](Map input) {
            return wire(contacts.online(wire(input),[&](const Map &op) {
                return wire(accounts.request(":1.8",false,wire(op),cancel));
            }));
        };
        Map discovery{{"action","discover"},{"provider",browser ? "fastmail-jmap" : "fastmail"},{"label","Work"}};
        if (browser) discovery["requestId"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
        else {
            discovery["login"]="login@example.test";
            discovery["password"]="fixture-local";
        }
        const auto found=manage(discovery);
        QVERIFY2(found.value("ok").toBool(),qPrintable(found.value("error").toString()));
        const auto connected=manage({{"action","connect"},{"token",found.value("token")},{"selected",List{source}}});
        QVERIFY2(connected.value("ok").toBool(),qPrintable(connected.value("error").toString()));
        const auto catalog=run({{"action","books"}});
        const auto key=catalog.value("books").toList().value(0).toMap().value("key").toString();
        QVERIFY(!key.isEmpty());
        QCOMPARE(people,0);
        const auto synced=run({{"action","sync"},{"key",key}});
        QVERIFY2(synced.value("ok").toBool(),qPrintable(synced.value("error").toString()));
        QCOMPARE(people,1);
        QVERIFY(!contacts.emailSuggestions(profile,false).value("granted").toBool());
        QVERIFY(run({{"action","shareOnline"},{"profile",profile},{"key",key},{"label","Work"},{"allowed",true}}).value("ok").toBool());
        const auto sharing=contacts.emailSuggestions(profile,false);
        QCOMPARE(sharing.value("candidates").toStringList(),QStringList{"Avery <work@example.test>"});
        QVERIFY(!Contacts::encode(sharing).contains("Never a suggestion"));
        const auto account=accounts.status().value("accounts").toList().value(0).toMap();
        QVERIFY(manage({{"action","remove"},{"id",account.value("id")},{"generation",account.value("generation")}}).value("ok").toBool());
        QVERIFY(run({{"action","books"}}).value("books").toList().isEmpty());
        QVERIFY(!contacts.emailSuggestions(profile,false).value("granted").toBool());
        QVERIFY(vault->data.isEmpty());
    }
};
QTEST_GUILESS_MAIN(ContactPipelineTest)
#include "contact_pipeline_test.moc"
