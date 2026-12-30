#include "accountsd/jmap_contacts.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

using namespace HyprShelld::Accounts::JmapContacts;
using namespace Qt::StringLiterals;
namespace {
using Map = QVariantMap;
using Object = QJsonObject;
using Array = QJsonArray;
const QString core = "urn:ietf:params:jmap:core",
              contacts = "urn:ietf:params:jmap:contacts";
const QString uid = "383111a2-c3d1-4af1-a42d-f28bedf46ad9";
const QString actor = "personal";
const QString api = "https://api.fastmail.com/jmap/api/";
QByteArray encode(const Object &object) {
  return QJsonDocument(object).toJson(QJsonDocument::Compact);
}
Map args(const QString &action) {
  return {{"action", action},
          {"selected", QStringList{"main", "team"}},
          {"book", "main"}};
}
Object book(const QString &key, bool read = true, bool write = true) {
  return {{"id", key},
          {"name", "Book " + key},
          {"myRights", Object{{"mayRead", read}, {"mayWrite", write}}}};
}

struct Mock {
  Object session{
      {"apiUrl", api},
      {"primaryAccounts", Object{{contacts, actor}}},
      {"accounts", Object{{actor, Object{{"isPersonal", true},
                                         {"isReadOnly", false},
                                         {"accountCapabilities",
                                          Object{{contacts, Object{}}}}}}}},
      {"capabilities",
       Object{{core, Object{{"maxObjectsInGet", 1}}}, {contacts, Object{}}}}};
  Array books{book("main"), book("team"), book("hidden", false),
              book("readonly", true, false)};
  Object person{{"id", "person"},
                {"uid", "abc"},
                {"kind", "individual"},
                {"addressBookIds", Object{{"main", true}, {"hidden", true}}},
                {"name", Object{{"full", "Morgan"}}},
                {"emails", Object{{"work", Object{{"address", "m@example.com"},
                                                  {"pref", 1},
                                                  {"label", "Work"},
                                                  {"opaque", "keep"}}}}},
                {"media", Object{{"photo", Object{{"blobId", "untouched"}}}}},
                {"opaque", "keep"}};
  Object group{{"id", "teamgroup"},
               {"uid", "group-id"},
               {"kind", "group"},
               {"addressBookIds", Object{{"main", true}}},
               {"name", Object{{"full", "Conference"}}},
               {"members", Object{{"abc", true}, {"another", true}}}};
  Object extra;
  Object mutation;
  int requests = 0;
  bool mismatch = false, lost = false, stale = false, badResponse = false;
  bool valid = true;
  std::atomic_bool cancel = false;
  Map run(const Map &request) {
    return transfer(
        request, actor, cancel,
        [&](const QUrl &url, const QByteArray &body) -> Reply {
          ++requests;
          if (body.isEmpty()) {
            valid &= url == QUrl("https://api.fastmail.com/jmap/session");
            if (badResponse)
              return {200, "{\"apiUrl\":\"x\",\"apiUrl\":\"y\"}"};
            return {200, encode(session)};
          }
          const auto envelope = QJsonDocument::fromJson(body).object();
          const auto calls = envelope["methodCalls"].toArray();
          const auto parts = calls.first().toArray();
          auto name = parts[0].toString();
          const auto args = parts[1].toObject();
          valid &= url == QUrl(api) &&
                   envelope["using"] == Array{core, contacts} &&
                   calls.size() == 1 && parts[2] == "sync" &&
                   args["accountId"] == actor;
          Object result{{"accountId", actor}};
          if (name == "AddressBook/get") {
            result["list"] = books;
          } else if (name == "ContactCard/get") {
            const auto ids = args["ids"].toArray();
            Array rows;
            if (ids.contains("person"))
              rows.append(person);
            if (ids.contains("second"))
              rows.append(extra);
            if (ids.contains("teamgroup"))
              rows.append(group);
            result["list"] = rows;
            result["state"] = stale && !ids.isEmpty() ? "changed" : "s1";
            result["notFound"] = Array{};
          } else if (name == "ContactCard/query") {
            valid &= args[u"filter"_s][u"inAddressBook"_s] == "main" &&
                     args["limit"] == 1;
            const auto position = args["position"].toInt();
            result["ids"] = Array{position == 2 ? "second" : position ? "teamgroup" : "person"};
            result["position"] = position;
            result["total"] = extra.isEmpty() ? 2 : 3;
            result["queryState"] = "q1";
          } else if (name == "ContactCard/set") {
            mutation = args;
            valid &= args["ifInState"] == "s1";
            if (lost)
              return {};
            if (mismatch) {
              name = "error";
              result = {{"type", "stateMismatch"}};
            } else {
              result["oldState"] = "s1";
              result["newState"] = "s2";
              Object saved;
              for (const auto &key : args["update"].toObject().keys())
                saved[key] = QJsonValue::Null;
              result["updated"] = saved;
              if (args.contains("create"))
                result["created"] = Object{{"new", Object{{"id", "created"}}}};
              if (args.contains("destroy"))
                result["destroyed"] = args["destroy"];
            }
          } else
            valid = false;
          return {200, encode({{"methodResponses",
                                Array{Array{name, result, "sync"}}}})};
        });
  }
  Map update() {
    const auto record =
        run(args("pull")).value("records").toList().value(0).toMap();
    auto update = args("put");
    update.insert(record);
    return update;
  }
};
} // namespace

class JmapContactsTest final : public QObject {
  Q_OBJECT
private slots:
  void discoverAndScope() {
    Mock server;
    const auto result = server.run(args("discover"));
    QVERIFY(result.value("ok").toBool());
    QCOMPARE(result.value("books").toList().size(), 3);
    QVERIFY(server.valid);
    for (const auto &endpoint :
         {"https://example.org/", "http://api.fastmail.com/jmap/api/",
          "https://api.fastmail.com/jmap/api/?q=x"}) {
      Mock fake;
      fake.session["apiUrl"] = endpoint;
      QVERIFY(!fake.run(args("discover")).value("ok").toBool());
      QCOMPARE(fake.requests, 1);
    }
    Mock fake;
    fake.session["primaryAccounts"] = Object{{contacts, "other"}};
    QCOMPARE(fake.run(args("pull")).value("code").toString(), "forbidden");
    fake.badResponse = true;
    QVERIFY(!fake.run(args("discover")).value("ok").toBool());
    server.cancel = true;
    QVERIFY(!server.run(args("pull")).value("ok").toBool());
    QCOMPARE(server.requests, 2);
  }
  void membershipsAndPatch() {
    Mock server;
    auto update = server.update();
    auto card = update.value("card").toMap();
    QCOMPARE(update.value("groups").toStringList(), QStringList{"teamgroup"});
    QCOMPARE(update.value("books").toStringList(), QStringList{"main"});
    QCOMPARE(card.value("firstName").toString(), "Morgan");
    QVERIFY(!card.contains("media"));
    QVERIFY(!QByteArray::fromBase64(update.value("raw").toByteArray())
                 .contains("hidden"));
    card["groups"] = QStringList{};
    card["books"] = QStringList{"main", "team"};
    card["lastName"] = "Updated";
    card["privateNote"] = "do not send";
    update["card"] = card;
    const auto result = server.run(update);
    QVERIFY(result.value("ok").toBool());
    QVERIFY(server.valid);
    const auto patch = server.mutation.value("update").toObject();
    const auto person = patch.value("person").toObject();
    QVERIFY(!person.contains("emails") && !person.contains("media") &&
            !person.contains("opaque"));
    QVERIFY(!encode(server.mutation).contains("do not send"));
    QCOMPARE(person.value("addressBookIds").toObject().size(), 3);
    const auto members =
        patch.value("teamgroup").toObject().value("members").toObject();
    QVERIFY(!members.contains("abc") && members.value("another").toBool());
  }
  void conditionalWritesAndDeletes() {
    Mock server;
    auto update = server.update();
    auto card = update.value("card").toMap();
    card["notes"] = "Changed";
    update["card"] = card;
    server.mismatch = true;
    QCOMPARE(server.run(update).value("code").toString(), "conflict");
    server.mismatch = false;
    server.lost = true;
    QCOMPARE(server.run(update).value("code").toString(), "uncertain");
    server.lost = false;
    server.mutation = {};
    server.person["updated"] = "2025-12-01T00:00:00Z";
    QCOMPARE(server.run(update).value("code").toString(), "conflict");
    QVERIFY(server.mutation.isEmpty());
    auto remove = server.update();
    remove["action"] = "delete";
    QVERIFY(server.run(remove).value("ok").toBool());
    QVERIFY(!server.mutation.contains("destroy"));
    QCOMPARE(server.mutation.value("update")[u"person"_s][u"addressBookIds"_s]
                 .toObject()
                 .keys(),
             QStringList{"hidden"});
    server.person["addressBookIds"] = Object{{"main", true}};
    remove = server.update();
    remove["action"] = "delete";
    QVERIFY(server.run(remove).value("ok").toBool());
    QCOMPARE(server.mutation.value("destroy").toArray(), Array{"person"});
  }
  void failClosed() {
    Mock server;
    auto update = server.update();
    server.stale = true;
    const auto result = server.run(args("pull"));
    QVERIFY(!result.value("ok").toBool() && !result.contains("records"));
    server.stale = false;
    server.books = Array{book("main", true, false)};
    QCOMPARE(server.run(update).value("code").toString(), "forbidden");
    server.books = Array{book("main")};
    server.group["uid"] = "abc";
    QVERIFY(!server.run(args("pull")).value("ok").toBool());
    QVERIFY(server.mutation.isEmpty());
  }
  void scopedChanges() {
    Mock server;
    auto update = server.update();
    auto person = update.value("card").toMap();
    person["books"] = QStringList{"main", "hidden"};
    update["card"] = person;
    QCOMPARE(server.run(update).value("code").toString(), "forbidden");
    QVERIFY(server.mutation.isEmpty());
    person.remove("books");
    person["emails"] =
        QVariantList{Map{{"value", "new@example.com"}, {"label", "Work"}}};
    update["card"] = person;
    QVERIFY(server.run(update).value("ok").toBool());
    const auto work =
        server.mutation.value("update")[u"person"_s][u"emails"_s][u"work"_s];
    QCOMPARE(work[u"opaque"_s].toString(), "keep");
    QCOMPARE(work[u"address"_s].toString(), "new@example.com");
    server.person["emails"] = Object{{"work", "malformed"}};
    QVERIFY(!server.run(args("pull")).value("ok").toBool());
  }

  void partialImportCannotAuthorizeWrites_data() {
    QTest::addColumn<QString>("issue");
    for (const auto *issue : {"payload", "missing-uid", "oversized-field", "extra-rows"})
      QTest::newRow(issue) << QString::fromLatin1(issue);
  }

  void partialImportCannotAuthorizeWrites() {
    QFETCH(QString, issue);
    Mock server;
    server.extra = server.person;
    server.extra["id"] = "second";
    server.extra["uid"] = "other";
    if (issue == "payload")
      server.person["opaque"] = QString(97 * 1024, QChar(u'x'));
    if (issue == "missing-uid")
      server.person.remove("uid");
    if (issue == "oversized-field")
      server.person["phones"] = Object{{"x", Object{{"number", QString(129, QChar(u'1'))}}}};
    if (issue == "extra-rows") {
      Object phones;
      for (int i = 0; i < 129; ++i)
        phones[QString::number(i)] = Object{{"number", "555"}};
      server.person["phones"] = phones;
    }
    const auto result = server.run(args("pull"));
    QVERIFY(result.value("ok").toBool());
    const auto rows = result.value("records").toList();
    QCOMPARE(rows.size(), 2);
    auto record = rows.first().toMap();
    QCOMPARE(record.value("books").toStringList(), QStringList{"main"});
    QVERIFY(!record.contains("raw"));
    QVERIFY(!record.value("etag").toString().isEmpty());
    if (issue == "missing-uid") {
      QVERIFY(record.value("skipped").toBool());
      QVERIFY(!record.value("name").toString().isEmpty());
    } else {
      QVERIFY(record.value("incomplete").toBool());
      QVERIFY(!record.value("card").toMap().value("firstName").toString().isEmpty());
    }
    auto edit = [&](Map row) {
      auto request = args("put");
      request.insert(row);
      auto card = row.value("card").toMap();
      card["jobTitle"] = "Updated";
      request["card"] = card;
      return request;
    };
    const auto changed = edit(record);
    QVERIFY(!server.run(changed).value("ok").toBool());
    auto remove = changed;
    remove["action"] = "delete";
    QVERIFY(!server.run(remove).value("ok").toBool());
    QVERIFY(server.mutation.isEmpty());
    const auto other = rows.last().toMap();
    QVERIFY(other.contains("raw"));
    QVERIFY(server.run(edit(other)).value("ok").toBool());
    QVERIFY(!server.mutation.value("update").toObject().contains("person"));
  }

  void createAndDeduplicate() {
    Mock server;
    auto create = args("put");
    create["remote"] = uid + ".vcf";
    create["card"] =
        Map{{"firstName", "New"}, {"groups", QStringList{"teamgroup"}}};
    QCOMPARE(server.run(create).value("remote").toString(), "created");
    QCOMPARE(server.mutation.value("create")[u"new"_s][u"uid"_s].toString(),
             uid);
    QVERIFY(server.mutation.value("update")[u"teamgroup"_s][u"members"_s]
                .toObject()
                .contains(uid));
    auto createGroup = args("createGroup");
    createGroup["label"] = "Workshop";
    createGroup["operation"] = uid;
    QCOMPARE(server.run(createGroup).value("remote").toString(), "created");
    QCOMPARE(server.mutation.value("create")[u"new"_s][u"kind"_s].toString(),
             "group");
    server.mutation = {};
    server.person["uid"] = uid;
    QCOMPARE(server.run(create).value("code").toString(), "conflict");
    QVERIFY(server.mutation.isEmpty());
  }
};
QTEST_GUILESS_MAIN(JmapContactsTest)
#include "jmap_contacts_test.moc"
