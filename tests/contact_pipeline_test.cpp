#include "accountsd/carddav_provider.h"
#include "accountsd/contact_accounts.h"
#include "accountsd/google_contacts.h"
#include "accountsd/google_crypto.h"
#include "accountsd/jmap_contacts.h"
#include "accountsd/microsoft_contacts.h"
#include "contacts/vcard.h"
#include "contactsd/contact_store.h"
#include "contactsd/protocol.h"
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>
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
  void retainedPhotoFitsBeforeSaving() {
    using namespace Contacts;
    QTemporaryDir dir;
    ContactStore store(dir.filePath("private"));
    const QByteArray prefix = "BEGIN:VCARD\r\nVERSION:4.0\r\nUID:sample\r\nFN:Label\r\n";
    const QByteArray end = "\r\nEND:VCARD\r\n";
    const auto raw = prefix + "PHOTO:data:image/webp;base64," + QByteArray(63200, 'A') + end;
    // A complete stored original may predate the current provider reader.
    auto card = VCard::parse(raw).value("cards").toList().value(0).toMap();
    Map row{{"remote", "a.vcf"}, {"card", card}, {"etag", "1"},
                  {"raw", QString::fromLatin1(raw.toBase64())}};
    const Map book{{"id", "work"}, {"selected", true}, {"writable", true}};
    const Map account{{"id", "a"}, {"provider", "nextcloud"},
                      {"generation", "1"}, {"books", List{book}}};
    int writes = 0;
    QString key;
    auto run = [&](QString action, Map args = {}) {
      args["key"] = key;
      args["action"] = action;
      return store.online(args, [&](const Map &op) -> Map {
        if (op.value("action") == "status")
          return {{"ok", true}, {"accounts", List{account}}};
        if (op.value("action") == "pull")
          return {{"ok", true}, {"records", List{row}}, {"writable", true}};
        ++writes;
        return Contacts::failure("Unexpected upload");
      });
    };
    key = run("books").value("books").toList().value(0).toMap().value("key").toString();
    QVERIFY(run("sync").value("ok").toBool());
    auto current = [&] { return run("listOnline").value("items").toList().value(0).toMap(); };
    card = current();
    QVERIFY(!card.isEmpty() && !card.value("incomplete").toBool());
    // A single inline pixel becomes a normal editor JPEG.
    const auto png = prefix + "PHOTO:data:image/png;base64,"
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=" + end;
    card["photo"] = VCard::parse(png).value("cards").toList().value(0).toMap().value("photo");
    QVERIFY(!card.value("photo").toString().isEmpty());
    QVERIFY(!ContactStore::onlineFields(card).isEmpty());
    QVERIFY(!run("saveOnline", {{"card", card}}).value("ok").toBool());
    QVERIFY(!current().value("pending").toBool());
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(writes, 0);

    // A concurrent edit can supply a larger original while our picture
    // is waiting. Reject merging the two without destroying either one.
    row["raw"] = QString::fromLatin1((prefix + "PHOTO:" + end).toBase64());
    row["etag"] = "2";
    QVERIFY(run("sync").value("ok").toBool());
    const auto photo = card.value("photo");
    card = current();
    card["photo"] = photo;
    QVERIFY(run("saveOnline", {{"card", card}}).value("ok").toBool());
    row["raw"] = QString::fromLatin1(raw.toBase64());
    row["etag"] = "3";
    QVERIFY(run("sync").value("ok").toBool());
    auto choice = current();
    QVERIFY(choice.value("conflict").toBool());
    choice["choice"] = "local";
    QVERIFY(!run("resolveOnline", choice).value("ok").toBool());
    QVERIFY(current().value("conflict").toBool());
    QCOMPARE(writes, 0);
  }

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
    int reads = 0, writes = 0, changes = 0, external = 0;
    const bool tokens = provider == "nextcloud";
    QByteArray item =
        "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:sample-1\r\n"
        "N:Stone;Avery;;;\r\nFN:Avery Stone\r\n"
        "item1.EMAIL;TYPE=WORK:work@example.test\r\nitem1.X-ABLabel:Studio\r\n"
        "item2.NOTE:Earlier\r\nitem2.X-ABLabel:Extra\r\nNOTE:Latest\r\n"
        "TITLE:Earlier title\r\nTITLE:Latest title\r\n"
        "ORG:Earlier group;One\r\nX-DEPARTMENT:Two\r\nORG:Latest group;Three\r\n"
        "PHOTO;VALUE=URI:https://example.test/hidden\r\n"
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
                (tokens ? "<d:sync-token>urn:batch:" +
                              QByteArray::number(writes + external) +
                              "</d:sync-token>"
                        : QByteArray{}) +
                "<d:displayname>Example</d:displayname>"
                "<d:current-user-privilege-set><d:privilege><d:read/></"
                "d:privilege>" +
                (deny ? QByteArray{}
                      : QByteArray("<d:privilege><d:write/></d:privilege>")) +
                "</d:current-user-privilege-set>"));
      }
      if (target == url && request.method == "REPORT") {
        ++reads;
        if (request.body.contains("sync-collection")) {
          ++changes;
          auto token = "<d:sync-token>urn:batch:" +
                       QByteArray::number(writes + external) +
                       "</d:sync-token>";
          if (request.body.contains(token))
            return multi(token);
          if (item.isEmpty())
            return multi("<d:response><d:href>" + file.toUtf8() +
                         "</d:href><d:status>HTTP/1.1 404 Not "
                         "Found</d:status></d:response>" +
                         token);
          return multi(node(file, etag) + token);
        }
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
      return {204, {}, tokens ? tag : QByteArray{}, {}};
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
    QVERIFY(!card.value("incomplete").toBool());
    card["photo"] = "";
    card["organization"] = "New group";
    card["jobTitle"] = "New title";
    auto departments = card.value("details").toList();
    QCOMPARE(departments.size(), 3);
    departments.removeLast();
    card["details"] = departments;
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
    QVERIFY(item.contains("PHOTO;VALUE=URI:https://example.test/hidden"));
    QVERIFY(item.contains("X-PROVIDER:retained"));
    QVERIFY(item.contains("X-ABLabel:Studio"));
    QVERIFY(item.contains("item2.NOTE:Earlier\r\nitem2.X-ABLabel:Extra"));
    QVERIFY(item.contains("TITLE:Earlier title\r\n"));
    QVERIFY(item.contains("ORG:Earlier group\r\n"));
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(writes, 1);
    QVERIFY(!current().value("pending").toBool());
    QVERIFY(current().value("details").toList() == departments);
    QVERIFY(current().value("jobTitle") == "New title");
    QVERIFY(current().value("organization") == "New group");
    QVERIFY(item.contains("Updated at work"));
    QVERIFY(!current().value("conflict").toBool());
    // A later server update adds a field the editor cannot represent.
    // A caller cannot turn the partial download into a writable baseline.
    const auto complete = item;
    item.replace("END:VCARD", "TEL:unknown\r\nEND:VCARD");
    tag = "\"partial\"";
    ++external;
    QVERIFY(run("sync").value("ok").toBool());
    auto reduced = current();
    QVERIFY(reduced.value("incomplete").toBool());
    reduced.remove("incomplete");
    reduced["notes"] = "Unsent";
    QVERIFY(!run("saveOnline", {{"card", reduced}}).value("ok").toBool());
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(item.contains("TEL:unknown"));
    QCOMPARE(writes, 1);
    item = complete;
    tag = "\"restored\"";
    ++external;
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(!current().value("incomplete").toBool());
    QVERIFY(run("deleteOnline", current()).value("ok").toBool());
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(item.isEmpty());
    QCOMPARE(writes, 2);
    QCOMPARE(changes > 0, tokens);
    QCOMPARE(run("listOnline").value("total").toInt(), 0);
  }

  void googlePeople() {
    QTemporaryDir dir;
    auto vault = std::make_shared<TestVault>();
    ContactCancellation cancel;
    const QString subject = "105123456789012345678";
    int transfers = 0;
    auto authorize = [&](const QString &, const ResolvedAccount &a,
                         const Credential &, const ContactCancellation &) {
      RegisteredServiceAuthorization auth;
      auth.providerId = "google";
      auth.serviceKind = "contacts";
      auth.adapter = "google-people-api";
      auth.identity = auth.details.resourceId = subject;
      auth.details.displayName = "Contacts";
      auth.details.authorizedOperations = {"read", "write"};
      auth.grantedScopes = a.grantedScopes;
      auth.credential.providerId = "google";
      auth.credential.issuer = "https://accounts.google.com";
      auth.credential.refreshToken = "fixture-refresh";
      auth.credential.dpopKey = GoogleCrypto::generateDpopPrivateKey();
      auth.credential.oidcNonce = QString(43, 'n');
      auth.mailAccessToken = "fixture-access";
      auth.mailAccessExpiresAtUnixMs =
          QDateTime::currentMSecsSinceEpoch() + 120000;
      return auth;
    };
    QByteArray name = "Avery", tag = "one";
    QString after;
    bool deleted = false, partial = false;
    int patches = 0;
    auto mock = [&](const QByteArray &method, const QUrl &url,
                    const QByteArray &body) -> GoogleContacts::Reply {
      if (url.host() != "people.googleapis.com")
        return {};
      const QUrlQuery query(url);
      if (url.path() == "/v1/contactGroups" && method == "GET")
        return {200, "{\"contactGroups\":[{\"resourceName\":\"contactGroups/"
                     "1\",\"groupType\":\"USER_CONTACT_GROUP\",\"name\":"
                     "\"Studio\",\"etag\":\"g1\"}]}"};
      auto person = [&] {
        return "{\"resourceName\":\"people/c1\",\"etag\":\"top" + tag +
               "\",\"metadata\":{\"sources\":[{\"type\":\"CONTACT\",\"id\":"
               "\"1\",\"etag\":\"" +
               tag + "\"}]},\"names\":[{\"givenName\":\"" + name +
               "\"}],\"emailAddresses\":[{\"value\":\"" +
               (partial ? "invalid" : "work@example.test") +
               "\","
               "\"type\":\"work\"}]}";
      };
      if (url.path() == "/v1/people/me/connections" && method == "GET" &&
          query.queryItemValue("sources") == "READ_SOURCE_TYPE_CONTACT") {
        if (query.queryItemValue("personFields") == "metadata")
          return {200, "{}"};
        after = query.queryItemValue("syncToken");
        ++transfers;
        const QByteArray entry =
            deleted ? QByteArray("{\"resourceName\":\"people/"
                                 "c1\",\"metadata\":{\"deleted\":true}}")
                    : person();
        return {200, "{\"connections\":[" + entry +
                         "],\"nextSyncToken\":\"batch" +
                         QByteArray::number(transfers) + "\"}"};
      }
      if (url.path() == "/v1/people/c1" && method == "GET")
        return {200, person()};
      if (url.path() == "/v1/people/c1:updateContact" && method == "PATCH" &&
          body.contains("Rowan") && body.contains("one")) {
        ++patches;
        name = "Rowan";
        tag = "two";
        return {200, person()};
      }
      return {};
    };
    auto route = [&](const Map &op, const QString &id, const QByteArray &token,
                     const std::atomic_bool &stop) -> Map {
      if (id != subject || token != "fixture-access")
        return Contacts::failure("Wrong token");
      return GoogleContacts::transfer(op, id, stop, mock);
    };
    ContactAccounts accounts(
        dir.filePath("accounts.json"), vault, {}, {},
        {"fixture-client.apps.googleusercontent.com", route, authorize});
    auto manage = [&](Map input) {
      return wire(accounts.request(":1.9", true, wire(input), cancel));
    };
    auto discovery = manage(
        {{"action", "discover"},
         {"provider", "google"},
         {"label", "Work"},
         {"writable", true},
         {"requestId", QUuid::createUuid().toString(QUuid::WithoutBraces)}});
    QVERIFY2(discovery.value("ok").toBool(),
             qPrintable(discovery.value("error").toString()));
    const auto grant = manage({{"action", "connect"},
                               {"token", discovery.value("token")},
                               {"selected", List{"contacts"}}});
    QVERIFY2(grant.value("ok").toBool(),
             qPrintable(grant.value("error").toString()));
    QCOMPARE(transfers, 0);
    Contacts::ContactStore store(dir.filePath("contacts"));
    QString key;
    auto run = [&](QString action, Map input = Map{}) {
      input["action"] = action;
      input["key"] = key;
      return wire(store.online(input, [&](const Map &op) {
        return wire(accounts.request(":1.8", false, wire(op), cancel));
      }));
    };
    auto meta = [&] {
      return run("books").value("books").toList().value(0).toMap();
    };
    key = meta().value("key").toString();
    QVERIFY(!key.isEmpty());
    const auto initial = run("sync");
    QVERIFY2(initial.value("ok").toBool(),
             qPrintable(initial.value("error").toString()));
    QCOMPARE(meta().value("groups").toList().size(), 1);
    auto card = run("listOnline").value("items").toList().value(0).toMap();
    QCOMPARE(card.value("firstName"), "Avery");
    card["firstName"] = "Rowan";
    QVERIFY(run("saveOnline", {{"card", card}}).value("ok").toBool());
    auto changed = run("sync");
    QVERIFY2(changed.value("ok").toBool(),
             qPrintable(changed.value("error").toString()));
    QCOMPARE(after, "batch1");
    QCOMPARE(name, "Rowan");
    QCOMPARE(meta().value("pending").toInt(), 0);
    partial = true;
    tag = "three";
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(after, "batch2");
    auto reduced = run("listOnline").value("items").toList().value(0).toMap();
    QVERIFY(reduced.value("incomplete").toBool());
    reduced["jobTitle"] = "Draft";
    QVERIFY(!run("saveOnline", {{"card", reduced}}).value("ok").toBool());
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(patches, 1);
    deleted = true;
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(after, "batch4");
    QCOMPARE(run("listOnline").value("total").toInt(), 0);
  }

  void outlookFolders() {
    QTemporaryDir dir;
    auto vault = std::make_shared<TestVault>();
    ContactCancellation cancel;
    const QString subject = "synthetic-subject";
    auto authorize = [&](const QString &, const ResolvedAccount &a,
                         const Credential &, const ContactCancellation &) {
      RegisteredServiceAuthorization auth;
      auth.providerId = auth.credential.providerId = "microsoft";
      auth.identity = auth.details.resourceId = subject;
      auth.details.authorizedOperations = {"read", "write"};
      auth.serviceKind = "contacts";
      auth.adapter = "microsoft-graph-contacts";
      auth.grantedScopes = a.grantedScopes;
      auth.credential.issuer = "https://login.microsoftonline.com/"
                               "fedcba98-7654-4321-8123-456789abcdef/v2.0";
      auth.credential.refreshToken = "fixture-refresh";
      auth.credential.oidcNonce = QString(43, 'n');
      auth.mailAccessToken = "fixture-access";
      auth.mailAccessExpiresAtUnixMs =
          QDateTime::currentMSecsSinceEpoch() + 120000;
      return auth;
    };
    const QString folders = "/v1.0/me/contactFolders",
                  contacts = folders + "/B/contacts";
    QString name = "Avery", version = "one";
    bool partial = false;
    auto record = [&]() {
      return Map{
          {"id", "person"},
          {"parentFolderId", "B"},
          {"changeKey", version},
          {"@odata.etag", "W/\"" + version + "\""},
          {"givenName", name},
          {"displayName", name},
          {"emailAddresses",
           List{Map{{"name", "Avery"},
                    {"address", partial ? "invalid" : "work@example.test"}}}}};
    };
    int pulls = 0, writes = 0;
    auto mock = [&](const QByteArray &method, const QUrl &url,
                    const QByteArray &data,
                    const QByteArray &condition) -> MicrosoftContacts::Reply {
      auto path = url.path();
      if (url.host() != "graph.microsoft.com")
        return {};
      if (method == "GET" &&
          (path == folders || path.endsWith("/childFolders"))) {
        List items;
        if (path == folders)
          items.append(Map{{"id", "A"},
                           {"displayName", "Company"},
                           {"parentFolderId", "Root"}});
        else if (path == folders + "/A/childFolders")
          items.append(Map{
              {"id", "B"}, {"displayName", "Team"}, {"parentFolderId", "A"}});
        else if (path != folders + "/B/childFolders")
          return {};
        return {200, Contacts::encode({{"value", items}})};
      }
      if (method == "GET" && path == contacts + "/delta") {
        const auto token = QUrlQuery(url).queryItemValue("$deltatoken");
        if (pulls && token != QString::number(pulls))
          return {};
        const auto next = "https://graph.microsoft.com" + path +
                          "?$deltatoken=" + QString::number(++pulls);
        return {200, Contacts::encode(
                         {{"@odata.deltaLink", next},
                          {"value",
                           pulls == 1 || partial ? List{record()} : List{}}})};
      }
      if (path == contacts + "/person") {
        if (method == "GET")
          return {200, Contacts::encode(record())};
        if (method == "PATCH" && data.contains("Rowan") &&
            condition == "W/\"one\"") {
          name = "Rowan";
          version = "two";
          ++writes;
          return {200, Contacts::encode(record())};
        }
      }
      return {};
    };
    auto route = [&](const Map &op, const QString &id, const QByteArray &token,
                     const std::atomic_bool &stop) {
      if (id != subject || token != "fixture-access")
        return Contacts::failure("Wrong token");
      return MicrosoftContacts::transfer(op, id, stop, mock);
    };
    ContactAccounts accounts(
        dir.filePath("accounts.json"), vault, {}, {}, {},
        {"01234567-89ab-4cde-8f01-23456789abcd", route, authorize});
    auto manage = [&](Map input) {
      return wire(accounts.request(":1.9", true, wire(input), cancel));
    };
    auto discovery = manage(
        {{"action", "discover"},
         {"provider", "microsoft"},
         {"label", "Work"},
         {"writable", true},
         {"requestId", QUuid::createUuid().toString(QUuid::WithoutBraces)}});
    QVERIFY2(discovery.value("ok").toBool(),
             qPrintable(discovery.value("error").toString()));
    const auto grant = manage({{"action", "connect"},
                               {"token", discovery.value("token")},
                               {"selected", List{"B"}}});
    QVERIFY2(grant.value("ok").toBool(),
             qPrintable(grant.value("error").toString()));
    QCOMPARE(pulls, 0);
    Contacts::ContactStore store(dir.filePath("contacts"));
    QString key;
    auto run = [&](QString action, Map input = Map{}) {
      input["action"] = action;
      input["key"] = key;
      return wire(store.online(input, [&](const Map &op) {
        return wire(accounts.request(":1.8", false, wire(op), cancel));
      }));
    };
    auto all = run("books").value("books").toList();
    QCOMPARE(all.size(), 1);
    key = all.first().toMap().value("key").toString();
    auto initial = run("sync");
    QVERIFY2(initial.value("ok").toBool(),
             qPrintable(initial.value("error").toString()));
    auto first = [&] {
      return run("listOnline").value("items").toList().value(0).toMap();
    };
    auto card = first();
    QCOMPARE(card.value("firstName"), "Avery");
    card["firstName"] = "Rowan";
    QVERIFY(run("saveOnline", {{"card", card}}).value("ok").toBool());
    auto result = run("sync");
    QVERIFY2(result.value("ok").toBool(),
             qPrintable(result.value("error").toString()));
    QCOMPARE(writes, 1);
    QCOMPARE(pulls, 2);
    QVERIFY(!first().value("pending").toBool());
    QCOMPARE(first().value("firstName"), "Rowan");
    partial = true;
    version = "three";
    QVERIFY(run("sync").value("ok").toBool());
    auto reduced = first();
    QVERIFY(reduced.value("incomplete").toBool());
    reduced["jobTitle"] = "Draft";
    QVERIFY(!run("saveOnline", {{"card", reduced}}).value("ok").toBool());
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(writes, 1);
  }

  void fastmailIncompleteCard() {
    QTemporaryDir dir;
    Contacts::ContactStore store(dir.filePath("private"));
    std::atomic_bool stopped = false;
    int mutations = 0;
    const QString uri = "urn:ietf:params:jmap:contacts";
    auto exchange = [&](const QUrl &,
                        const QByteArray &body) -> JmapContacts::Reply {
      if (body.isEmpty())
        return {200,
                Contacts::encode(
                    {{"apiUrl", "https://api.fastmail.com/jmap/api/"},
                     {"capabilities",
                      Map{{"urn:ietf:params:jmap:core", Map{}}, {uri, Map{}}}},
                     {"primaryAccounts", Map{{uri, "p"}}},
                     {"accounts", Map{{"p", Map{{"isPersonal", true},
                                                {"isReadOnly", false},
                                                {"accountCapabilities",
                                                 Map{{uri, Map{}}}}}}}}})};
      const auto parts = QJsonDocument::fromJson(body)
                             .object()
                             .toVariantMap()
                             .value("methodCalls")
                             .toList()
                             .value(0)
                             .toList();
      const auto method = parts.value(0).toString();
      Map response{{"accountId", "p"}};
      if (method == "AddressBook/get")
        response["list"] =
            List{Map{{"id", "main"},
                     {"name", "Main"},
                     {"myRights", Map{{"mayRead", true}, {"mayWrite", true}}}}};
      else if (method == "ContactCard/query")
        response.insert(Map{{"ids", List{"one"}},
                            {"total", 1},
                            {"position", 0},
                            {"queryState", "Q"}});
      else if (method == "ContactCard/get") {
        response["state"] = "S";
        response["notFound"] = List{};
        const Map remote{
            {"id", "one"},
            {"uid", "uid1"},
            {"name", Map{{"full", "Example"}}},
            {"addressBookIds", Map{{"main", true}}},
            {"phones", Map{{"home", Map{{"number", "unusable"}}}}}};
        response["list"] =
            parts.value(1).toMap().value("ids").toList().isEmpty()
                ? List{}
                : List{remote};
      } else {
        ++mutations;
        return {};
      }
      return {200, Contacts::encode(
                       {{"methodResponses",
                         List{QVariant(List{method, response, "sync"})}}})};
    };
    const Map book{{"id", "main"}, {"selected", true}, {"writable", true}};
    const Map account{{"id", "a"},
                      {"generation", "1"},
                      {"provider", "fastmail-jmap"},
                      {"books", List{book}}};
    QString key;
    auto run = [&](QString action, Map input = {}) {
      input["key"] = key;
      input["action"] = action;
      return store.online(input, [&](Map request) -> Map {
        if (request.value("action") == "status")
          return {{"ok", true}, {"accounts", List{account}}};
        request["selected"] = QStringList{"main"};
        return wire(JmapContacts::transfer(request, "p", stopped, exchange));
      });
    };
    key = run("books")
              .value("books")
              .toList()
              .value(0)
              .toMap()
              .value("key")
              .toString();
    QVERIFY(run("sync").value("ok").toBool());
    auto view = run("listOnline").value("items").toList().value(0).toMap();
    QVERIFY(view.value("incomplete").toBool());
    view["jobTitle"] = "Edit";
    QVERIFY(!run("saveOnline", {{"card", view}}).value("ok").toBool());
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(mutations, 0);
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
