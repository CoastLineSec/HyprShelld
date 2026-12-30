#include "accountsd/carddav_provider.h"
#include "contacts/vcard.h"

#include <QTest>

using namespace HyprShelld::Accounts::CardDav;
namespace {
using Map = QVariantMap;
const QString base = "https://dav.example.test/";
const QString book = base + "books/user/main/";
const QByteArray types =
    "<d:resourcetype><d:collection/><c:addressbook/></d:resourcetype>";
const QByteArray rights =
    "<d:current-user-privilege-set><d:privilege><d:read/></d:privilege>"
    "<d:privilege><d:write/></d:privilege></d:current-user-privilege-set>";
const QByteArray versions =
    R"(<c:supported-address-data><c:address-data-type content-type="text/vcard" version="4.0"/></c:supported-address-data>)";
const QByteArray tag = "<d:getetag>&quot;first&quot;</d:getetag>";
const QByteArray original =
    "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:my-uid\r\nFN:Alex "
    "Smith\r\nN:Smith;Alex;;;\r\n"
    "item1.EMAIL;TYPE=WORK;X-ORIGINAL=1:a@example.test\r\nitem1.X-ABLabel:"
    "Desk\r\n"
    "X-SERVER:some\\,opaque\r\n data\r\nNOTE:Original\r\nEND:VCARD\r\n";
const QByteArray resource = "/books/user/main/a.vcf";
const QByteArray path = "/books/user/main/";
const QByteArray discoverBook =
    types + rights + "<d:displayname>Personal</d:displayname>";
QByteArray item(QByteArray url, QByteArray properties) {
  return "<d:response><d:href>" + url + "</d:href><d:propstat><d:prop>" +
         properties +
         "</d:prop><d:status>HTTP/1.1 200 "
         "OK</d:status></d:propstat></d:response>";
}
Reply response(const QByteArray &contents) {
  return {
      207,
      R"(<d:multistatus xmlns:d="DAV:" xmlns:c="urn:ietf:params:xml:ns:carddav">)" +
          contents + "</d:multistatus>",
      {},
      {}};
}
Reply describe(const QByteArray &properties = discoverBook) {
  return response(item(path, properties));
}
Reply inventory() { return response(item(path, types) + item(resource, tag)); }
Reply report(const QByteArray &raw = original) {
  return response(
      item(resource, tag + "<c:address-data>" + raw + "</c:address-data>"));
}

const QByteArray capability =
    "<d:supported-report-set><d:supported-report><d:report>"
    "<d:sync-collection/></d:report></d:supported-report></"
    "d:supported-report-set>";
const QByteArray current = "<d:sync-token>urn:example:now</d:sync-token>";
const QByteArray firstPage =
    "<d:sync-token>urn:example:intermediate</d:sync-token>";
const QByteArray truncated =
    "<d:response><d:href>" + path +
    "</d:href>"
    "<d:status>HTTP/1.1 507 Insufficient Storage</d:status>"
    "<d:error><d:number-of-matches-within-limits/></d:error></d:response>";
QByteArray tombstone(const QByteArray &url) {
  return "<d:response><d:href>" + url +
         "</d:href>"
         "<d:status>HTTP/1.1 404 Not Found</d:status></d:response>";
}
Reply syncBook() { return describe(discoverBook + capability + current); }

Map request(const QString &action) {
  return {{"action", action},
          {"provider", "custom"},
          {"url", base},
          {"book", book}};
}
struct Mock {
  QList<Reply> replies;
  QList<Request> calls;
  std::atomic_bool cancelled = false;
  Map run(const Map &args) {
    return transfer(args, cancelled, [this](const Request &request) {
      calls.append(request);
      return replies.isEmpty() ? Reply{} : replies.takeFirst();
    });
  }
};
} // namespace

class CardDavProviderTest final : public QObject {
  Q_OBJECT
private slots:
  void discover() {
    Mock server;
    server.replies = {
        {301, {}, {}, "/dav/"},
        response(item("/dav/", "<d:current-user-principal><d:href>/users/1/</"
                               "d:href></d:current-user-principal>")),
        response(item("/users/1/", "<c:addressbook-home-set><d:href>/books/"
                                   "user/</d:href></c:addressbook-home-set>")),
        response(item("/books/user/",
                      "<d:resourcetype><d:collection/></d:resourcetype>") +
                 item(path, discoverBook) +
                 item("/books/user/shared/", types))};
    const auto result = server.run(request("discover"));
    QVERIFY(result.value("ok").toBool());
    QCOMPARE(server.calls.size(), 4);
    QCOMPARE(server.calls.first().url, QUrl(base + ".well-known/carddav"));
    QCOMPARE(server.calls.last().depth, 1);
    const auto books = result.value("books").toList();
    QCOMPARE(books.size(), 2);
    QCOMPARE(books.first().toMap().value("id").toString(), book);
    QVERIFY(books.first().toMap().value("writable").toBool());
    QVERIFY(!books.last().toMap().value("writable").toBool());
    auto direct = request("discover");
    direct["url"] = book;
    server.replies = {describe()};
    QCOMPARE(server.run(direct).value("books").toList().size(), 1);
    direct["provider"] = "fastmail";
    QVERIFY(!server.run(direct).value("ok").toBool());
    direct["url"] = "https://carddav.fastmail.com/";
    server.replies = {{302, {}, {}, "/books/user/main/"}, describe()};
    QCOMPARE(server.run(direct)
                 .value("books")
                 .toList()
                 .first()
                 .toMap()
                 .value("id")
                 .toString(),
             "https://carddav.fastmail.com/books/user/main/");
  }

  void providers_data() {
    QTest::addColumn<QString>("provider");
    QTest::addColumn<QString>("server");
    QTest::addColumn<QString>("target");
    const QString cloud = "https://cloud.example.test:8443/sub/remote.php/dav/";
    const QString nas = "https://nas.example.test:5001/carddav/user/home/";
    QTest::newRow("nextcloud")
        << QString("nextcloud") << cloud
        << cloud + "addressbooks/users/user%40example.test/personal/";
    QTest::newRow("icloud")
        << QString("icloud") << QString("https://contacts.icloud.com/")
        << QString("https://p23-contacts.icloud.com/42/carddavhome/card/");
    QTest::newRow("mailbox")
        << QString("mailbox-org") << QString("https://dav.mailbox.org/carddav/")
        << QString("https://dav.mailbox.org/carddav/32/");
    QTest::newRow("synology") << QString("synology") << nas << nas;
  }

  void providers() {
    QFETCH(QString, provider);
    QFETCH(QString, server);
    QFETCH(QString, target);
    Mock transport;
    Map args{{"action", "discover"}, {"provider", provider}, {"url", server}};
    const auto href = target.toUtf8();
    const auto principal =
        QByteArray("<d:current-user-principal><d:href>/users/me/</d:href></"
                   "d:current-user-principal>");
    const auto owner =
        QByteArray("<d:owner><d:href>/users/team/</d:href></d:owner>");
    const auto direct = item(href, discoverBook + principal + owner);
    if (provider == "synology")
      transport.replies = {response(direct)};
    else {
      const auto home = href.left(href.lastIndexOf('/', -2) + 1);
      auto initial = server.toUtf8();
      if (provider == "icloud")
        initial += ".well-known/carddav";
      const auto redirect =
          item(initial, "<c:addressbook-home-set><d:href>" + home +
                            "</d:href></c:addressbook-home-set>");
      auto listing = direct;
      if (provider == "nextcloud") {
        listing += item(home + "z-server-generated--system/", discoverBook);
        listing +=
            item(initial + "addressbooks/system/directory/", discoverBook);
        QVERIFY(!allowedBook(
            provider, server,
            QString::fromUtf8(home + "z-server-generated--system/")));
      }
      transport.replies = {response(redirect), response(listing)};
    }
    const auto books = transport.run(args).value("books").toList();
    QCOMPARE(books.size(), 1);
    const auto entry = books.first().toMap();
    QCOMPARE(entry.value("id"), target);
    QVERIFY(entry.value("shared").toBool());
    QCOMPARE(entry.value("label").toString(), "Personal");
    QVERIFY(entry.value("writable").toBool());
    const auto resource = href + "client.vcf";
    args.insert("book", target);
    args["action"] = "pull";
    transport.replies = {
        response(direct), response(item(href, types) + item(resource, tag)),
        response(item(resource, tag + "<c:address-data>" + original +
                                    "</c:address-data>"))};
    const auto records = transport.run(args).value("records").toList();
    QCOMPARE(records.size(), 1);
    args.insert(records.first().toMap());
    auto card = args.value("card").toMap();
    QCOMPARE(card.value("emails")
                 .toList()
                 .value(0)
                 .toMap()
                 .value("label")
                 .toString(),
             "Desk");
    card["notes"] = "Updated";
    args["card"] = card;
    args["action"] = "put";
    transport.replies = {response(item(href, types))};
    QCOMPARE(transport.run(args).value("code").toString(), "forbidden");
    QCOMPARE(transport.calls.last().method, "PROPFIND");
    transport.replies = {response(item(
        href, discoverBook + "<c:max-resource-size>80</c:max-resource-size>"))};
    QCOMPARE(transport.run(args).value("code").toString(), "too-large");
    QCOMPARE(transport.calls.last().method, "PROPFIND");
    transport.replies = {response(direct), {204, {}, {}, {}}};
    QVERIFY(transport.run(args).value("ok").toBool());
    const auto write = transport.calls.last();
    QCOMPARE(write.url, QUrl(QString::fromUtf8(resource)));
    QCOMPARE(write.condition, "\"first\"");
    QVERIFY(write.body.contains("item1.X-ABLabel:Desk"));
    QVERIFY(write.body.contains("NOTE:Updated"));
    QVERIFY(write.body.contains("X-SERVER:some\\,opaquedata"));
    args["action"] = "delete";
    transport.replies = {response(direct), {204, {}, {}, {}}};
    QVERIFY(transport.run(args).value("ok").toBool());
    QCOMPARE(transport.calls.last().method, "DELETE");
    auto group = original;
    group.replace("END:VCARD", "X-ADDRESSBOOKSERVER-KIND:group\r\nEND:VCARD");
    args["raw"] = group.toBase64();
    transport.replies = {response(direct)};
    QCOMPARE(transport.run(args).value("code").toString(), "invalid");
    QCOMPARE(transport.calls.last().method, "PROPFIND");
  }

  void appleRedirects() {
    const QString root = "https://contacts.icloud.com/";
    const Map args{
        {"action", "discover"}, {"provider", "icloud"}, {"url", root}};
    const QString target =
        "https://p23-contacts.icloud.com/42/carddavhome/card/";
    Mock server;
    server.replies = {{307, {}, {}, target},
                      response(item(target.toUtf8(), discoverBook))};
    QVERIFY(server.run(args).value("ok").toBool());
    QCOMPARE(server.calls.last().url, QUrl(target));
    for (const auto &bad :
         {"http://p23-contacts.icloud.com/", "https://p2-contacts.icloud.com/",
          "https://p23-contacts.icloud.com:8443/",
          "https://p23-contacts.icloud.com.example.test/",
          "https://p23-contacts.icloud.com@evil.test/",
          "https://p23-contacts.icloud.com/?foo=1",
          "https://p23-contacts.icloud.com/../",
          "https://p23-contacts.icloud.com/%2Fbook/"}) {
      server.calls.clear();
      server.replies = {{301, {}, {}, bad}};
      QVERIFY(!server.run(args).value("ok").toBool());
      QCOMPARE(server.calls.size(), 1);
      QVERIFY(!allowedBook("icloud", root, bad));
    }
    server.calls.clear();
    server.replies = {{301, {}, {}, target},
                      {307, {}, {}, "https://p21-contacts.icloud.com/other/"}};
    QVERIFY(!server.run(args).value("ok").toBool());
    QCOMPARE(server.calls.size(), 2);
  }

  void scopeAndCancellation() {
    for (const auto &path :
         {"https://other.invalid/test", "http://dav.example.test/book/",
          "https://bob@dav.example.test/", "../other", "/../other",
          "//example.test/", "/dav/%2e%2e/user", "/dav/%2Fother", "/dav/%255c",
          "/foo?key=evil", "/foo#bar"}) {
      Mock server;
      server.replies = {{302, {}, {}, path}, describe()};
      QVERIFY(!server.run(request("discover")).value("ok").toBool());
      QCOMPARE(server.calls.size(), 1);
    }
    Mock server;
    server.cancelled = true;
    QVERIFY(!server.run(request("pull")).value("ok").toBool());
    QVERIFY(server.calls.isEmpty());
    for (const auto &target :
         {"https://other.invalid/", "http://dav.example.test/", "/book/"}) {
      auto args = request("pull");
      args["book"] = target;
      QVERIFY(!server.run(args).value("ok").toBool());
      QVERIFY(server.calls.isEmpty());
    }
  }

  void pullAndPreserve() {
    Mock server;
    server.replies = {describe(), inventory(), report()};
    auto result = server.run(request("pull"));
    QVERIFY(result.value("ok").toBool());
    QCOMPARE(server.calls.last().method, "REPORT");
    QVERIFY(server.calls.last().body.contains("version=\"3.0\""));
    const auto records = result.value("records").toList();
    QCOMPARE(records.size(), 1);
    auto record = records.first().toMap();
    QCOMPARE(record.value("remote").toString(), "a.vcf");
    QCOMPARE(record.value("uid").toString(), "my-uid");
    QCOMPARE(record.value("etag").toString(), "\"first\"");
    auto card = record.value("card").toMap();
    QCOMPARE(card.value("firstName").toString(), "Alex");
    card["notes"] = "Changed";
    card["privateNote"] = "SECRET";
    card["lists"] = QVariantList{"SECRET"};
    card["favorite"] = true;
    card["id"] = "SECRET";
    auto args = request("put");
    args.insert(record);
    args["card"] = card;
    server.replies = {describe(), {204, {}, "\"updated\"", {}}};
    result = server.run(args);
    QVERIFY(result.value("ok").toBool());
    const auto put = server.calls.last();
    QCOMPARE(put.method, "PUT");
    QCOMPARE(put.url, QUrl(book + "a.vcf"));
    QCOMPARE(put.condition, "\"first\"");
    QVERIFY(!put.body.contains("SECRET"));
    QVERIFY(put.body.contains("UID:my-uid\r\n"));
    QVERIFY(
        put.body.contains("item1.EMAIL;TYPE=WORK;X-ORIGINAL=1:a@example.test"));
    QVERIFY(put.body.contains("X-SERVER:some\\,opaquedata"));
    QVERIFY(put.body.contains("NOTE:Changed"));
    QVERIFY(!put.body.contains("NOTE:Original"));
    QCOMPARE(result.value("etag").toString(), "\"updated\"");
    QCOMPARE(QByteArray::fromBase64(result.value("raw").toByteArray()),
             put.body);
  }

  void unreadableEntryRetainsItsIdentity() {
    auto old = original;
    old.replace("VERSION:3.0", "VERSION:2.1");
    auto noUid = original;
    noUid.replace("UID:my-uid\r\n", "");
    for (const auto &raw : QList<QByteArray>{
             "malformed", original + original, old, noUid,
             "BEGIN:VCARD\r\nVERSION:4.0\r\nUID:one\r\nEND:VCARD\r\n"}) {
      Mock server;
      server.replies = {describe(), inventory(), report(raw)};
      const auto result = server.run(request("pull"));
      QVERIFY(result.value("ok").toBool());
      const auto row = result.value("records").toList().value(0).toMap();
      QVERIFY(row.value("skipped").toBool());
      QVERIFY(row.value("remote") == "a.vcf");
      QVERIFY(!row.contains("raw"));
    }
  }

  void oversizedDetailsAndGroups() {
    auto person = original;
    auto group = original;
    group.replace("UID:my-uid", "UID:group-id\r\nKIND:group");
    group.replace("END:VCARD",
                  QByteArray("MEMBER:urn:uuid:member\r\n").repeated(4000) +
                      "END:VCARD");
    person.replace("END:VCARD", QByteArray("TEL:12345\r\n").repeated(40) +
                                    "PHOTO;ENCODING=b:" +
                                    QByteArray(90000, 'A') + "\r\nEND:VCARD");
    const auto second = path + "b.vcf";
    Mock server;
    server.replies = {
        describe(),
        response(item(path, types) + item(resource, tag) + item(second, tag)),
        response(item(resource,
                      tag + "<c:address-data>" + person + "</c:address-data>") +
                 item(second,
                      tag + "<c:address-data>" + group + "</c:address-data>"))};
    const auto result = server.run(request("pull"));
    QVERIFY(result.value("ok").toBool());
    const auto list = result.value("records").toList();
    QCOMPARE(list.size(), 1);
    const auto row = list.first().toMap();
    QVERIFY(row.value("incomplete").toBool());
    QVERIFY(!row.contains("raw"));
    QVERIFY(!row.value("card").toMap().value("firstName").toString().isEmpty());
    QVERIFY(!HyprShelld::Contacts::VCard::parse(person).value("ok").toBool());
  }

  void incompleteStillCountsTowardResponseLimit() {
    auto card = original;
    card.replace("END:VCARD",
                 "PHOTO;ENCODING=b:" + QByteArray(11520 * 1024, 'A') +
                     "\r\nEND:VCARD");
    Mock server;
    server.replies = {describe(), inventory(), report(card)};
    QVERIFY(server.replies.last().body.size() < 12 * 1024 * 1024);
    const auto result = server.run(request("pull"));
    QVERIFY(!result.value("ok").toBool());
    QVERIFY(!result.contains("records"));
  }

  void rejectIncomplete() {
    const auto injection = QByteArray("<!DOCTYPE doc [<!ENTITY x 'ignored'>]>");
    auto manipulated = describe();
    manipulated.body.prepend(injection);
    auto mismatch = report();
    mismatch.body.replace("first", "other");
    auto duplicate = inventory();
    duplicate.body.replace("</d:multistatus>",
                           item(resource, tag) + "</d:multistatus>");
    auto denied = report();
    denied.body.replace("200 OK", "403 Forbidden");
    for (const auto &replies : QList<QList<Reply>>{
             {manipulated},
             {describe(), duplicate},
             {describe(), inventory(), mismatch},
             {describe(), inventory(), response({})},
             {describe(), inventory(), denied},
             {describe(), inventory(),
              response(item("/books/user/shared/a.vcf", tag))},
             {describe(), inventory(), {507, {}, {}, {}}}}) {
      Mock server;
      server.replies = replies;
      const auto result = server.run(request("pull"));
      QVERIFY(!result.value("ok").toBool());
      QVERIFY(!result.contains("records"));
    }
    Mock server;
    server.replies = {describe(types), response(item(path, types)),
                      response({})};
    const auto result = server.run(request("pull"));
    QVERIFY(result.value("ok").toBool());
    QVERIFY(!result.value("writable").toBool());
    QVERIFY(result.value("records").toList().isEmpty());
  }

  void incrementalSync() {
    Mock server;
    auto args = request("pull");
    server.replies = {syncBook(), inventory(), report()};
    const auto baseline = server.run(args);
    QVERIFY(baseline.value("ok").toBool());
    QCOMPARE(baseline.value("cursor").toString(), "urn:example:now");
    QVERIFY(!baseline.contains("delta"));
    QVERIFY(server.calls.first().body.contains("d:sync-token"));
    QVERIFY(server.calls.last().body.contains("addressbook-query"));
    args["cursor"] = "https://dav.example.test/sync?t=old&book=01";
    const auto gone = tombstone(path + "gone.vcf");
    const auto groupPath = path + "group.vcf";
    const auto group =
        QByteArray("BEGIN:VCARD\nVERSION:3.0\nUID:new-group\n"
                   "X-ADDRESSBOOKSERVER-KIND:group\nEND:VCARD\n");
    const auto batch =
        item(resource,
             tag + "<c:address-data>" + original + "</c:address-data>") +
        item(groupPath, tag + "<c:address-data>" + group + "</c:address-data>");
    server.calls.clear();
    server.replies = {
        syncBook(), response(firstPage + item(resource, tag) + truncated),
        response(gone + item(groupPath, tag) + current), response(batch)};
    const auto result = server.run(args);
    QVERIFY(result.value("ok").toBool());
    QVERIFY(result.value("delta").toBool());
    QCOMPARE(result.value("cursor").toString(), "urn:example:now");
    QCOMPARE(result.value("records").toList().size(), 1);
    auto removed = result.value("removed").toStringList();
    removed.sort();
    QCOMPARE(removed, QStringList({"gone.vcf", "group.vcf"}));
    QCOMPARE(server.calls.size(), 4);
    for (auto i = 1; i < 4; ++i) {
      QCOMPARE(server.calls.at(i).method, "REPORT");
      QCOMPARE(server.calls.at(i).depth, 0);
      QCOMPARE(server.calls.at(i).url, QUrl(book));
    }
    QVERIFY(server.calls.at(1).body.contains("<d:sync-level>1</d:sync-level>"));
    QVERIFY(server.calls.at(1).body.contains("old&amp;book=01"));
    QVERIFY(server.calls.at(2).body.contains("urn:example:intermediate"));
    QVERIFY(server.calls.last().body.contains("addressbook-multiget"));
    QVERIFY(server.calls.last().body.contains("version=\"3.0\""));
    QVERIFY(!server.calls.last().body.contains("gone.vcf"));
    args["cursor"] = result.value("cursor");
    server.calls.clear();
    server.replies = {describe(types + current), response(current)};
    const auto unchanged = server.run(args);
    QVERIFY(unchanged.value("delta").toBool());
    QVERIFY(!unchanged.value("writable").toBool());
    QVERIFY(unchanged.value("records").toList().isEmpty());
    QVERIFY(unchanged.value("removed").toStringList().isEmpty());
    QCOMPARE(server.calls.size(), 2);
  }

  void multigetBatches() {
    auto args = request("pull");
    args["cursor"] = "urn:example:old";
    QByteArray changes, first, last;
    for (int i = 100; i <= 228; ++i) {
      const auto id = QByteArray::number(i);
      const auto href = path + id + ".vcf";
      const auto raw = QByteArray(original).replace("my-uid", id);
      changes += item(href, tag);
      (i == 228 ? last : first) +=
          item(href, tag + "<c:address-data>" + raw + "</c:address-data>");
    }
    Mock server;
    server.replies = {syncBook(), response(changes + current), response(first),
                      response(last)};
    const auto pulled = server.run(args);
    QVERIFY(pulled.value("ok").toBool());
    QCOMPARE(pulled.value("records").toList().size(), 129);
    QCOMPARE(server.calls.at(2).body.count("<d:href>"), 128);
    QCOMPARE(server.calls.at(3).body.count("<d:href>"), 1);
    server.replies = {syncBook(), response(changes + current), response(first),
                      response({})};
    const auto partial = server.run(args);
    QVERIFY(!partial.value("ok").toBool());
    QVERIFY(!partial.contains("records"));
    QVERIFY(!partial.contains("cursor"));
    server.replies = {syncBook(),
                      response(changes + current),
                      {405, {}, {}, {}},
                      inventory(),
                      report()};
    const auto fallback = server.run(args);
    QVERIFY(fallback.value("ok").toBool());
    QVERIFY(!fallback.contains("delta"));
    QVERIFY(!fallback.contains("cursor"));
  }

  void expiredAndUnsupported() {
    auto args = request("pull");
    args["cursor"] = "urn:example:old";
    const Reply expired{
        403,
        R"(<d:error xmlns:d="DAV:"><d:valid-sync-token/></d:error>)",
        {},
        {}};
    Mock server;
    server.replies = {syncBook(), expired, inventory(), report()};
    const auto refreshed = server.run(args);
    QVERIFY(refreshed.value("ok").toBool());
    QVERIFY(!refreshed.contains("delta"));
    QCOMPARE(refreshed.value("cursor").toString(), "urn:example:now");
    QVERIFY(server.calls.last().body.contains("addressbook-query"));
    for (const auto &replies : QList<QList<Reply>>{
             {describe(), inventory(), report()},
             {describe(discoverBook + current + "<d:supported-report-set/>"),
              inventory(), report()},
             {syncBook(), {501, {}, {}, {}}, inventory(), report()},
             {syncBook(), {405, {}, {}, {}}, inventory(), report()}}) {
      server.replies = replies;
      const auto full = server.run(args);
      QVERIFY(full.value("ok").toBool());
      QVERIFY(!full.contains("cursor"));
      QVERIFY(!full.contains("delta"));
      QCOMPARE(full.value("records").toList().size(), 1);
    }
    server.calls.clear();
    server.replies = {syncBook(), {403, {}, {}, {}}, inventory(), report()};
    QCOMPARE(server.run(args).value("code").toString(), "forbidden");
    QCOMPARE(server.calls.size(), 2);
    server.replies = {syncBook(), expired, inventory(), response({})};
    QVERIFY(!server.run(args).value("ok").toBool());
  }

  void incompleteDelta() {
    auto args = request("pull");
    args["cursor"] = "urn:example:old";
    const auto gone = tombstone(path + "gone.vcf");
    const auto change = gone + item(resource, tag) + current;
    Mock unreadable;
    unreadable.replies = {syncBook(), response(change), report("invalid")};
    const auto partial = unreadable.run(args);
    QVERIFY(partial.value("ok").toBool());
    QVERIFY(partial.value("records")
                .toList()
                .value(0)
                .toMap()
                .value("skipped")
                .toBool());
    QVERIFY(partial.value("removed").toStringList() == QStringList{"gone.vcf"});
    QVERIFY(partial.value("cursor") == "urn:example:now");
    auto mismatch = report();
    mismatch.body.replace("first", "newer");
    for (const auto &replies : QList<QList<Reply>>{
             {response(gone)},
             {response(current + current)},
             {response(gone + gone + current)},
             {response(gone + "<d:sync-token>bad token</d:sync-token>")},
             {response(tombstone("/another/book/file.vcf") + current)},
             {response(tombstone("https://cross.invalid/f.vcf") + current)},
             {response(gone + truncated + firstPage),
              response(firstPage + truncated)},
             {response(gone + truncated + firstPage), {401, {}, {}, {}}},
             {response(change), response({})},
             {response(change), mismatch},
             {response(change), {507, {}, {}, {}}},
             {response(change), response(item("/other/book/a.vcf", tag))}}) {
      Mock server;
      server.replies = replies;
      server.replies.prepend(syncBook());
      const auto failed = server.run(args);
      QVERIFY(!failed.value("ok").toBool());
      QVERIFY(!failed.contains("cursor"));
      QVERIFY(!failed.contains("records"));
      QVERIFY(!failed.contains("removed"));
    }
  }

  void conditionalWrites() {
    auto args = request("put");
    args["remote"] = "12345678-1234-1234-aaaa-1234567890ab.vcf";
    args["card"] = Map{{"firstName", "Alex"}};
    Mock server;
    server.replies = {describe(discoverBook + versions), {201, {}, {}, {}}};
    QVERIFY(server.run(args).value("ok").toBool());
    QCOMPARE(server.calls.last().condition, "*");
    QVERIFY(server.calls.last().body.contains("VERSION:4.0"));
    QVERIFY(server.calls.last().body.contains(
        "UID:urn:uuid:12345678-1234-1234-aaaa-1234567890ab"));
    server.replies = {describe(types)};
    QCOMPARE(server.run(args).value("code").toString(), "forbidden");
    QCOMPARE(server.calls.last().method, "PROPFIND");
    server.replies = {describe(), {412, {}, {}, {}}};
    QCOMPARE(server.run(args).value("code").toString(), "conflict");
    server.replies = {describe(), {}};
    QCOMPARE(server.run(args).value("code").toString(), "uncertain");
    args["action"] = "delete";
    args["raw"] = original.toBase64();
    for (const auto &etag : {"", "*", "W/\"abc\"", "\"abc\"\r\nInjected: 1"}) {
      args["etag"] = etag;
      server.replies = {describe()};
      QCOMPARE(server.run(args).value("code").toString(), "invalid");
      QCOMPARE(server.calls.last().method, "PROPFIND");
    }
    args["etag"] = "\"fresh\"";
    args["remote"] = "../other/a.vcf";
    server.replies = {describe()};
    QCOMPARE(server.run(args).value("code").toString(), "invalid");
    args["remote"] = "x";
    server.replies = {describe(), {204, {}, {}, {}}};
    QVERIFY(server.run(args).value("ok").toBool());
    QCOMPARE(server.calls.last().method, "DELETE");
    QCOMPARE(server.calls.last().url, QUrl(book + "x"));
    QCOMPARE(server.calls.last().condition, "\"fresh\"");
    QVERIFY(server.calls.last().body.isEmpty());
  }
};
QTEST_GUILESS_MAIN(CardDavProviderTest)
#include "carddav_provider_test.moc"
