#include "accountsd/carddav_provider.h"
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
  VaultStatus ensureReady(bool, GCancellable *) override {
    return VaultStatus::Ready;
  }
  VaultResult read(const CredentialReference &ref, bool,
                   GCancellable *) override {
    if (!data.contains(ref.generation))
      return {VaultStatus::NotFound, {}};
    return {VaultStatus::Ready, data.value(ref.generation)};
  }
  VaultStatus write(const CredentialReference &ref, const Credential &secret,
                    bool, GCancellable *) override {
    data.insert(ref.generation, secret);
    return VaultStatus::Ready;
  }
  VaultStatus remove(const CredentialReference &ref, bool,
                     GCancellable *) override {
    data.remove(ref.generation);
    return VaultStatus::Ready;
  }
  VaultStatus removeAccount(const QString &, bool, GCancellable *) override {
    return VaultStatus::Failed;
  }
};

// Exercise the same JSON type conversions used at both private bus boundaries.
Map wire(const Map &input) {
  return QJsonDocument::fromJson(Contacts::encode(input))
      .object()
      .toVariantMap();
}
} // namespace

class ContactPipelineTest : public QObject {
  Q_OBJECT
private slots:
  void cardDavLifecycle_data() {
    QTest::addColumn<QString>("provider");
    QTest::addColumn<QString>("server");
    QTest::addColumn<QString>("url");
    QTest::newRow("nextcloud")
        << QString("nextcloud")
        << QString("https://cloud.example.test/office/remote.php/dav/")
        << QString("https://cloud.example.test/office/remote.php/dav/"
                   "addressbooks/users/person/personal/");
    QTest::newRow("icloud")
        << QString("icloud") << QString("https://contacts.icloud.com/")
        << QString("https://p12-contacts.icloud.com/12345/carddavhome/card/");
    QTest::newRow("mailbox-org")
        << QString("mailbox-org") << QString("https://dav.mailbox.org/carddav/")
        << QString("https://dav.mailbox.org/carddav/32/");
    QTest::newRow("synology")
        << QString("synology")
        << QString("https://nas.example.test:5001/carddav/user/book/")
        << QString("https://nas.example.test:5001/carddav/user/book/");
  }

  void cardDavLifecycle() {
    QFETCH(QString, provider);
    QFETCH(QString, server);
    QFETCH(QString, url);
    using namespace CardDav;
    QTemporaryDir dir;
    auto vault = std::make_shared<TestVault>();
    ContactCancellation cancel;
    int reads = 0, writes = 0;
    QByteArray item =
        "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:sample-1\r\n"
        "N:Stone;Avery;;;\r\nFN:Avery Stone\r\n"
        "item1.EMAIL;TYPE=WORK:work@example.test\r\nitem1.X-ABLabel:Studio\r\n"
        "X-PROVIDER:retained\r\nEND:VCARD\r\n";
    QByteArray tag = "\"v1\"";
    bool deny = false, oversized = false;
    auto mock = [&](const Request &request) -> Reply {
      const auto target = request.url.toString(QUrl::FullyEncoded);
      const auto file = url + "card.vcf";
      auto node = [](QString href, const QByteArray &fields) {
        return "<d:response><d:href>" + href.toHtmlEscaped().toUtf8() +
               "</d:href><d:propstat><d:prop>" + fields +
               "</d:prop><d:status>HTTP/1.1 200 "
               "OK</d:status></d:propstat></d:response>";
      };
      auto multi = [](QByteArray nodes) -> Reply {
        return {207,
                "<d:multistatus xmlns:d=\"DAV:\" "
                "xmlns:c=\"urn:ietf:params:xml:ns:carddav\">" +
                    nodes + "</d:multistatus>",
                {},
                {}};
      };
      const QByteArray resource =
          "<d:resourcetype><d:collection/><c:addressbook/></d:resourcetype>";
      const auto etag = "<d:getetag>" + tag + "</d:getetag>";
      if (request.method == "PROPFIND") {
        if (target != url) {
          const auto home = url.left(url.lastIndexOf('/', url.size() - 2) + 1);
          if (target == home && request.depth == 1)
            return multi(
                node(home, "<d:resourcetype><d:collection/></d:resourcetype>") +
                node(url, resource + "<d:displayname>Example</d:displayname>"
                                     "<d:current-user-privilege-set><d:"
                                     "privilege><d:read/></d:privilege>"
                                     "<d:privilege><d:write/></d:privilege></"
                                     "d:current-user-privilege-set>"));
          return multi(
              node(target, "<d:resourcetype><d:collection/></d:resourcetype>"
                           "<c:addressbook-home-set><d:href>" +
                               home.toUtf8() +
                               "</d:href></c:addressbook-home-set>"));
        }
        if (request.depth)
          return multi(node(url, resource) +
                       (item.isEmpty() ? QByteArray{} : node(file, etag)));
        return multi(node(
            url,
            resource +
                "<d:displayname>Example</d:displayname>"
                "<d:current-user-privilege-set><d:privilege><d:read/></"
                "d:privilege>" +
                (deny ? QByteArray{}
                      : QByteArray("<d:privilege><d:write/></d:privilege>")) +
                "</d:current-user-privilege-set>"));
      }
      if (target == url && request.method == "REPORT") {
        ++reads;
        return multi(
            item.isEmpty()
                ? QByteArray{}
                : node(file,
                       etag + "<c:address-data>" +
                           QString::fromUtf8(item).toHtmlEscaped().toUtf8() +
                           "</c:address-data>"));
      }
      if (target != file || request.condition != tag || deny)
        return {412, {}, {}, {}};
      if (oversized)
        return {413, {}, {}, {}};
      if (request.method == "PUT")
        item = request.body;
      else if (request.method == "DELETE")
        item.clear();
      else
        return {};
      ++writes;
      tag = "\"v2\"";
      return {204, {}, tag, {}};
    };
    auto route = [&](const Map &op, const QString &login,
                     const QByteArray &password,
                     const std::atomic_bool &stopped) {
      if (op.value("provider") != provider || login != "person@example.test" ||
          password != "fixture-local")
        return Contacts::failure("Wrong authorization");
      return CardDav::transfer(op, stopped, mock);
    };
    ContactAccounts accounts(dir.filePath("accounts.json"), vault, route);
    auto manage = [&](Map input) {
      return wire(accounts.request(":1.9", true, wire(input), cancel));
    };
    Contacts::ContactStore contacts(dir.filePath("contacts"));
    QString key;
    auto run = [&](QString action, Map args = Map{}) {
      args["action"] = action;
      args["key"] = key;
      return wire(contacts.online(wire(args), [&](const Map &op) {
        return wire(accounts.request(":1.8", false, wire(op), cancel));
      }));
    };
    const auto discovery = manage({{"action", "discover"},
                                   {"provider", provider},
                                   {"url", server},
                                   {"label", "Personal"},
                                   {"login", "person@example.test"},
                                   {"password", "fixture-local"}});
    QVERIFY2(discovery.value("ok").toBool(),
             qPrintable(discovery.value("error").toString()));
    QCOMPARE(reads, 0);
    const auto connected = manage({{"action", "connect"},
                                   {"token", discovery.value("token")},
                                   {"selected", List{url}}});
    QVERIFY2(connected.value("ok").toBool(),
             qPrintable(connected.value("error").toString()));
    key = run("books")
              .value("books")
              .toList()
              .value(0)
              .toMap()
              .value("key")
              .toString();
    QVERIFY(!key.isEmpty());
    const auto synced = run("sync");
    QVERIFY2(synced.value("ok").toBool(),
             qPrintable(synced.value("error").toString()));
    auto current = [&] {
      return run("listOnline").value("items").toList().value(0).toMap();
    };
    auto card = current();
    QCOMPARE(card.value("displayName"), "Avery Stone");
    card["notes"] = "Updated at work";
    QVERIFY(run("saveOnline", {{"card", card}}).value("ok").toBool());
    deny = true;
    QVERIFY(!run("sync").value("ok").toBool());
    QCOMPARE(writes, 0);
    deny = false;
    oversized = true;
    QCOMPARE(run("sync").value("code"), "too-large");
    QCOMPARE(writes, 0);
    oversized = false;
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(writes, 1);
    QVERIFY(item.contains("X-PROVIDER:retained"));
    QVERIFY(item.contains("X-ABLabel:Studio"));
    QVERIFY(item.contains("Updated at work"));
    QVERIFY(!current().value("conflict").toBool());
    QVERIFY(run("deleteOnline", current()).value("ok").toBool());
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(item.isEmpty());
    QCOMPARE(writes, 2);
    QCOMPARE(run("listOnline").value("total").toInt(), 0);
  }

  void sharingThroughAccountLifecycle_data() {
    QTest::addColumn<bool>("browser");
    QTest::newRow("app-password") << false;
    QTest::newRow("browser") << true;
  }
  void sharingThroughAccountLifecycle() {
    QFETCH(bool, browser);
    const QString source =
        browser ? "Shared" : "https://carddav.fastmail.com/shared/";
    const QString profile(64, 'e');
    QTemporaryDir dir;
    auto vault = std::make_shared<TestVault>();
    int refreshes = 0, people = 0;
    ContactCancellation cancel;
    auto authorize = [&](const QString &, const ResolvedAccount &a,
                         const Credential &, const ContactCancellation &) {
      RegisteredServiceAuthorization auth;
      auth.providerId = "fastmail";
      auth.serviceKind = "contacts";
      auth.adapter = "fastmail-jmap-contacts";
      auth.identity = auth.details.resourceId = "u-personal";
      auth.grantedScopes = a.grantedScopes;
      auth.credential.providerId = "fastmail";
      auth.credential.issuer = a.server;
      auth.credential.refreshToken =
          "fixture-refresh-" + QByteArray::number(++refreshes);
      auth.mailAccessToken = "fixture-access";
      auth.mailAccessExpiresAtUnixMs =
          QDateTime::currentMSecsSinceEpoch() + 120000;
      return auth;
    };
    auto provider = [&](const Map &op, const QString &identity,
                        const QByteArray &token,
                        const std::atomic_bool &) -> Map {
      if (identity != (browser ? "u-personal" : "login@example.test") ||
          token != (browser ? "fixture-access" : "fixture-local"))
        return Contacts::failure("Wrong authorization");
      if (op.value("action") == "discover")
        return {
            {"ok", true},
            {"books",
             List{Map{{"id", source}, {"label", "Work"}, {"writable", true}}}}};
      if (op.value("action") != "pull" || op.value("book") != source)
        return Contacts::failure("Wrong book");
      ++people;
      const Map channel{{"label", "Office"}, {"value", "work@example.test"}};
      const Map fields{{"firstName", "Avery"},
                       {"emails", List{channel}},
                       {"notes", "Never a suggestion"}};
      Map entry{{"remote", "rid"},
                {"etag", "v1"},
                {"card", fields},
                {"uid", "person"}};
      if (browser)
        entry["books"] = QStringList{source};
      return {{"ok", true},
              {"records", List{entry}},
              {"groups", List{}},
              {"cursor", "state1"},
              {"writable", true}};
    };
    ContactAccounts accounts(dir.filePath("accounts.json"), vault, provider,
                             {"fixture-client", provider, authorize});
    auto manage = [&](Map input) {
      return wire(accounts.request(":1.9", true, wire(input), cancel));
    };
    Contacts::ContactStore contacts(dir.filePath("contacts"));
    auto run = [&](Map input) {
      return wire(contacts.online(wire(input), [&](const Map &op) {
        return wire(accounts.request(":1.8", false, wire(op), cancel));
      }));
    };
    Map discovery{{"action", "discover"},
                  {"provider", browser ? "fastmail-jmap" : "fastmail"},
                  {"label", "Work"}};
    if (browser)
      discovery["requestId"] =
          QUuid::createUuid().toString(QUuid::WithoutBraces);
    else {
      discovery["login"] = "login@example.test";
      discovery["password"] = "fixture-local";
    }
    const auto found = manage(discovery);
    QVERIFY2(found.value("ok").toBool(),
             qPrintable(found.value("error").toString()));
    const auto connected = manage({{"action", "connect"},
                                   {"token", found.value("token")},
                                   {"selected", List{source}}});
    QVERIFY2(connected.value("ok").toBool(),
             qPrintable(connected.value("error").toString()));
    const auto catalog = run({{"action", "books"}});
    const auto key = catalog.value("books")
                         .toList()
                         .value(0)
                         .toMap()
                         .value("key")
                         .toString();
    QVERIFY(!key.isEmpty());
    QCOMPARE(people, 0);
    const auto synced = run({{"action", "sync"}, {"key", key}});
    QVERIFY2(synced.value("ok").toBool(),
             qPrintable(synced.value("error").toString()));
    QCOMPARE(people, 1);
    QVERIFY(
        !contacts.emailSuggestions(profile, false).value("granted").toBool());
    QVERIFY(run({{"action", "shareOnline"},
                 {"profile", profile},
                 {"key", key},
                 {"label", "Work"},
                 {"allowed", true}})
                .value("ok")
                .toBool());
    const auto sharing = contacts.emailSuggestions(profile, false);
    QCOMPARE(sharing.value("candidates").toStringList(),
             QStringList{"Avery <work@example.test>"});
    QVERIFY(!Contacts::encode(sharing).contains("Never a suggestion"));
    const auto account =
        accounts.status().value("accounts").toList().value(0).toMap();
    QVERIFY(manage({{"action", "remove"},
                    {"id", account.value("id")},
                    {"generation", account.value("generation")}})
                .value("ok")
                .toBool());
    QVERIFY(run({{"action", "books"}}).value("books").toList().isEmpty());
    QVERIFY(
        !contacts.emailSuggestions(profile, false).value("granted").toBool());
    QVERIFY(vault->data.isEmpty());
  }
};
QTEST_GUILESS_MAIN(ContactPipelineTest)
#include "contact_pipeline_test.moc"
