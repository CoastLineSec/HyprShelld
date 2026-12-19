#include "contactsd/contact_store.h"
#include "contactsd/protocol.h"
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld::Contacts;
using Map = QVariantMap;

class OnlineBooksTest : public QObject {
  Q_OBJECT
  static Map person(QString name) {
    return {{"firstName", name},
            {"emails", QVariantList{Map{{"label", "Work"},
                                        {"value", "user@example.test"}}}}};
  }
  struct Server {
    bool selected = true, paused = false, writable = true, interrupt = false,
         malformed = false;
    QString reject;
    int writes = 0;
    Map data{{"a.vcf", Map{{"remote", "a.vcf"},
                           {"etag", "etag1"},
                           {"raw", "original"},
                           {"card", person("Work")}}}};
    Map call(const Map &r) {
      const auto action = r.value("action").toString();
      if (action == "status") {
        const Map book{{"id", "work"},
                       {"label", "Shared"},
                       {"selected", selected},
                       {"writable", writable}};
        Map owner{{"id", "account"},        {"label", "Team"},
                  {"provider", "fastmail"}, {"generation", "first"},
                  {"paused", paused},       {"books", QVariantList{book}}};
        return {{"ok", true}, {"accounts", QVariantList{owner}}};
      }
      if (r.value("id") != "account" || r.value("generation") != "first" ||
          r.value("book") != "work")
        return failure("Wrong grant");
      if (action == "pull") {
        auto rows = data.values();
        if (malformed)
          rows.append(Map{});
        return {{"ok", true}, {"writable", writable}, {"records", rows}};
      }
      if (!reject.isEmpty())
        return {{"ok", false}, {"code", reject}, {"error", "Access changed"}};
      ++writes;
      const auto remote = r.value("remote").toString();
      const auto previous = data.value(remote).toMap();
      if (previous.value("etag").toString() != r.value("etag").toString() ||
          previous.value("raw").toString() != r.value("raw").toString())
        return failure("Stale server version");
      if (action == "delete")
        data.remove(remote);
      else {
        if (r.value("card").toMap().contains("privateNote"))
          return failure("Private field");
        data[remote] = Map{{"remote", remote},
                           {"etag", QString("r%1").arg(writes)},
                           {"card", r.value("card")},
                           {"raw", "changed"}};
      }
      if (interrupt)
        return failure("Connection lost after submission");
      return {{"ok", true}, {"remote", remote}};
    }
  };

private slots:
  void serverDeletesWhileOffline() {
    QTemporaryDir dir;
    Server server;
    ContactStore engine(dir.filePath("private"));
    QString key;
    auto run = [&](QString action, Map args = Map{}) {
      args["key"] = key;
      args["action"] = action;
      return engine.online(args,
                           [&](const Map &op) { return server.call(op); });
    };
    key = run("books")
              .value("books")
              .toList()
              .first()
              .toMap()
              .value("key")
              .toString();
    auto current = [&] {
      return run("listOnline").value("items").toList().value(0).toMap();
    };
    QVERIFY(run("sync").value("ok").toBool());
    auto row = current();
    row["firstName"] = "Edited";
    QVERIFY(run("saveOnline", {{"card", row}}).value("ok").toBool());
    server.data.clear();
    QVERIFY(run("sync").value("ok").toBool());
    auto conflict = current();
    QVERIFY(conflict.value("conflict").toBool());
    QVERIFY(conflict.value("remoteCard").isNull());
    QCOMPARE(server.writes, 0);
    conflict["choice"] = "local";
    QVERIFY(run("resolveOnline", conflict).value("ok").toBool());
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(server.writes, 1);
    QCOMPARE(server.data.size(), 1);
    QVERIFY(!server.data.contains("a.vcf"));
    row = current();
    row["privateNote"] = "Private details";
    QVERIFY(!run("saveOnline", {{"card", row}}).value("ok").toBool());
    QVERIFY(run("deleteOnline", row).value("ok").toBool());
    auto changed = server.data.first().toMap();
    changed["etag"] = "phone";
    changed["card"] = person("Another person");
    server.data[server.data.firstKey()] = changed;
    QVERIFY(run("sync").value("ok").toBool());
    conflict = current();
    QVERIFY(conflict.value("deleted").toBool());
    QVERIFY(conflict.value("conflict").toBool());
    conflict["choice"] = "remote";
    QVERIFY(run("resolveOnline", conflict).value("ok").toBool());
    QCOMPARE(current().value("displayName"), "Another person");
    QCOMPARE(server.writes, 1);
  }

  void savedPeopleChanges() {
    QTemporaryDir dir;
    const auto path = dir.filePath("private");
    auto engine = std::make_unique<ContactStore>(path);
    const Map group{
        {"id", "contactGroups/team"}, {"label", "Team"}, {"writable", true}};
    const Map book{{"id", "contacts"},
                   {"label", "Work"},
                   {"selected", true},
                   {"writable", true}};
    Map owner{{"id", "a"},
              {"provider", "google"},
              {"generation", "g"},
              {"books", QVariantList{book}}};
    auto remote = [](QString id, QString name, QString tag) {
      return Map{{"remote", id},
                 {"etag", tag},
                 {"card", person(name)},
                 {"groups", QStringList{}}};
    };
    auto a = remote("people/a", "Avery", "v1"),
         b = remote("people/b", "Bailey", "v1");
    Map reply{{"ok", true},
              {"writable", true},
              {"records", QVariantList{a, b}},
              {"groups", QVariantList{group}},
              {"cursor", "first"}};
    QString key, cursor;
    int writes = 0;
    bool interrupt = false;
    auto run = [&](QString action, Map input = Map{}) {
      input["action"] = action;
      input["key"] = key;
      return engine->online(input, [&](const Map &op) -> Map {
        if (op.value("action") == "status")
          return {{"ok", true}, {"accounts", QVariantList{owner}}};
        if (op.value("action") == "pull") {
          cursor = op.value("cursor").toString();
          return reply;
        }
        if (op.value("action") != "put" ||
            op.value("card").toMap().contains("books"))
          return failure("Unexpected write");
        ++writes;
        if (interrupt) {
          a = remote("people/c", "Casey", "v3");
          a["uid"] = op.value("remote").toString().chopped(4);
          return {
              {"ok", false}, {"code", "uncertain"}, {"error", "Interrupted"}};
        }
        b["card"] = op.value("card");
        b["groups"] = op.value("card").toMap().value("groups");
        b["etag"] = "v2";
        return {{"ok", true},
                {"record", b},
                {"remote", "people/b"},
                {"etag", "v2"}};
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
    QVERIFY(!run("books").value("books").toList().first().toMap().contains(
        "cursor"));
    engine = std::make_unique<ContactStore>(path);
    reply["delta"] = true;
    reply["removed"] = QStringList{"people/a"};
    reply["cursor"] = "second";
    reply["records"] = QVariantList{a};
    QVERIFY(!run("sync").value("ok").toBool());
    QCOMPARE(cursor, "first");
    QCOMPARE(run("listOnline").value("total").toInt(), 2);
    reply["records"] = QVariantList{};
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(cursor, "first");
    auto first = [&] {
      return run("listOnline").value("items").toList().value(0).toMap();
    };
    QCOMPARE(first().value("firstName"), "Bailey");
    QCOMPARE(run("listOnline").value("total").toInt(), 1);
    auto card = first();
    card["groups"] = QStringList{"unapproved"};
    QVERIFY(!run("saveOnline", {{"card", card}}).value("ok").toBool());
    card["groups"] = QStringList{"contactGroups/team"};
    QVERIFY(run("saveOnline", {{"card", card}}).value("ok").toBool());
    reply["removed"] = QStringList{};
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(cursor, "second");
    QCOMPARE(writes, 1);
    QVERIFY(!first().value("pending").toBool());
    QCOMPARE(run("listOnline", {{"group", "contactGroups/team"}})
                 .value("total")
                 .toInt(),
             1);
    interrupt = true;
    QVERIFY(
        run("saveOnline", {{"card", person("Casey")}}).value("ok").toBool());
    QVERIFY(!run("sync").value("ok").toBool());
    engine = std::make_unique<ContactStore>(path);
    QVERIFY(!run("sync").value("ok").toBool());
    QVERIFY(cursor.isEmpty());
    reply["delta"] = false;
    reply["records"] = QVariantList{a, b};
    reply["cursor"] = "third";
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(writes, 2);
    QCOMPARE(run("listOnline").value("total").toInt(), 2);
    QCOMPARE(run("books")
                 .value("books")
                 .toList()
                 .first()
                 .toMap()
                 .value("pending")
                 .toInt(),
             0);
    auto edit = first();
    edit["firstName"] = "Offline";
    QVERIFY(run("saveOnline", {{"card", edit}}).value("ok").toBool());
    // An expired token triggers a replacement, including a server-side
    // deletion.
    reply["records"] = QVariantList{a};
    reply["cursor"] = "fourth";
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(cursor, "third");
    QCOMPARE(run("books")
                 .value("books")
                 .toList()
                 .first()
                 .toMap()
                 .value("conflicts")
                 .toInt(),
             1);
    QCOMPARE(writes, 2);
    // Recoverable work survives deselection. Unmodified cards are removed,
    // so the old cursor cannot be reused when this same book returns.
    owner["books"] = QVariantList{};
    const auto detached = run("books").value("books").toList().value(0).toMap();
    QVERIFY(detached.value("removed").toBool());
    QVERIFY(!detached.contains("groups"));
    QCOMPARE(run("listOnline").value("total").toInt(), 1);
    owner["books"] = QVariantList{book};
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(cursor.isEmpty());
    QCOMPARE(run("listOnline").value("total").toInt(), 2);
    QCOMPARE(writes, 2);
  }

  void jmapMemberships() {
    QTemporaryDir dir;
    ContactStore engine(dir.filePath("private"));
    auto book = [](const QString &id) {
      return Map{
          {"id", id}, {"label", id}, {"selected", true}, {"writable", true}};
    };
    const Map account{{"id", "abc"},
                      {"provider", "fastmail-jmap"},
                      {"label", "Personal"},
                      {"generation", "grant"},
                      {"books", QVariantList{book("A"), book("B")}}};
    const QStringList both{"A", "B"};
    const Map original{{"remote", "people-id"}, {"uid", "person"},
                       {"etag", "e1"},          {"card", person("Avery")},
                       {"books", both},         {"groups", QStringList{}}};
    QVariantList records{original}, groups{book("Team")};
    int writes = 0;
    bool interrupt = false;
    auto transport = [&](const Map &request) -> Map {
      const auto op = request.value("action").toString();
      if (op == "status")
        return {{"ok", true}, {"accounts", QVariantList{account}}};
      if (op == "pull")
        return {{"ok", true},
                {"records", records},
                {"writable", true},
                {"groups", groups},
                {"cursor", "a"}};
      if (op == "createGroup") {
        groups.append(book(request.value("label").toString()));
        return {{"ok", true}};
      }
      ++writes;
      auto fields = request.value("card").toMap();
      Map changed{{"card", fields},
                  {"etag", "updated"},
                  {"remote", "people-id"},
                  {"uid", "person"},
                  {"groups", fields.value("groups")},
                  {"books", fields.value("books")}};
      if (request.value("etag").toString().isEmpty()) {
        changed["uid"] = request.value("remote").toString().chopped(4);
        changed["remote"] = "new-on-server";
        records.append(changed);
      } else {
        records[0] = changed;
      }
      if (interrupt)
        return failure("Confirmation unavailable");
      return {{"ok", true}, {"remote", changed.value("remote")}};
    };
    QString key;
    auto run = [&](QString action, Map args = Map{}) {
      args["key"] = key;
      args["action"] = action;
      return engine.online(args, transport);
    };
    auto entry = [&] {
      return run("listOnline").value("items").toList().value(0).toMap();
    };
    auto books = run("books").value("books").toList();
    QCOMPARE(books.size(), 2);
    const auto a = books[0].toMap().value("key").toString(),
               b = books[1].toMap().value("key").toString();
    for (const auto &source : {a, b}) {
      key = source;
      QVERIFY(run("sync").value("ok").toBool());
      QCOMPARE(entry().value("books").toStringList(), both);
    }
    QCOMPARE(engine.request({{"action", "list"}, {"unified", true}})
                 .value("total")
                 .toInt(),
             1);
    key = a;
    auto card = entry();
    card["groups"] = QStringList{"Unknown"};
    QVERIFY(!run("saveOnline", {{"card", card}}).value("ok").toBool());
    card["firstName"] = "New shared name";
    card["groups"] = QStringList{"Team"};
    QVERIFY(run("saveOnline", {{"card", card}}).value("ok").toBool());
    key = b;
    QVERIFY(!run("saveOnline", {{"card", entry()}}).value("ok").toBool());
    key = a;
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(writes, 1);
    key = b;
    QCOMPARE(entry().value("displayName"), "New shared name");
    QVERIFY(entry().value("groups").toStringList().isEmpty());
    QVERIFY(!run("saveOnline", {{"card", entry()}}).value("ok").toBool());
    key = a;
    QCOMPARE(run("listOnline", {{"group", "Team"}}).value("total").toInt(), 1);
    QCOMPARE(run("listOnline", {{"group", "Elsewhere"}}).value("total").toInt(),
             0);
    QVERIFY(run("createGroup", {{"label", "Studio"}}).value("ok").toBool());
    QCOMPARE(run("books")
                 .value("books")
                 .toList()
                 .first()
                 .toMap()
                 .value("groups")
                 .toList()
                 .size(),
             2);
    QVERIFY(run("saveOnline", {{"card", person("New")}}).value("ok").toBool());
    interrupt = true;
    QVERIFY(!run("sync").value("ok").toBool());
    interrupt = false;
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(writes, 2);
    QCOMPARE(run("listOnline").value("total").toInt(), 2);
    QCOMPARE(run("books")
                 .value("books")
                 .toList()
                 .first()
                 .toMap()
                 .value("pending")
                 .toInt(),
             0);
  }

  void recoveryAndRights() {
    QTemporaryDir dir;
    Server server;
    auto engine = std::make_unique<ContactStore>(dir.filePath("private"));
    QString key;
    auto run = [&](QString action, Map args = Map{}) {
      args["key"] = key;
      args["action"] = action;
      return engine->online(args,
                            [&](const auto &op) { return server.call(op); });
    };
    auto rows = [&] { return run("listOnline").value("items").toList(); };
    auto current = [&] { return rows().value(0).toMap(); };
    const auto status = run("books");
    key =
        status.value("books").toList().value(0).toMap().value("key").toString();
    QVERIFY2(!key.isEmpty(), qPrintable(status.value("error").toString()));
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(current().value("displayName"), "Work");
    QCOMPARE(engine->request({{"action", "list"}, {"unified", true}})
                 .value("total")
                 .toInt(),
             1);
    QCOMPARE(engine->request({{"action", "list"}}).value("total").toInt(), 0);
    const auto profile = QString(64, 'a');
    QVERIFY(
        !engine->emailSuggestions(profile, false).value("granted").toBool());
    QVERIFY(run("shareOnline",
                {{"profile", profile}, {"label", "Team"}, {"allowed", true}})
                .value("ok")
                .toBool());
    QCOMPARE(engine->emailSuggestions(profile, false)
                 .value("candidates")
                 .toStringList()
                 .size(),
             1);
    QVERIFY(!engine->emailSuggestions(QString(64, 'b'), false)
                 .value("granted")
                 .toBool());
    auto edit = current();
    edit["firstName"] = "Revised";
    QVERIFY(run("saveOnline", {{"card", edit}}).value("ok").toBool());
    QVERIFY(!run("saveOnline", {{"card", edit}}).value("ok").toBool());
    engine = std::make_unique<ContactStore>(dir.filePath("private"));
    server.paused = true;
    QVERIFY(!run("sync").value("ok").toBool());
    QVERIFY(
        !engine->emailSuggestions(profile, false).value("granted").toBool());
    QCOMPARE(server.writes, 0);
    server.paused = false;
    server.writable = false;
    QVERIFY(!run("sync").value("ok").toBool());
    QCOMPARE(server.writes, 0);
    server.writable = true;
    // A pre-dispatch denial leaves the queue retryable. Only uncertain
    // outcomes require reconciliation against the provider.
    for (const auto *reason : {"keyring", "authorization", "storage", "busy",
                               "stale", "forbidden"}) {
      server.reject = reason;
      QCOMPARE(run("sync").value("code").toString(), server.reject);
      QVERIFY(!current().value("conflict").toBool());
    }
    server.reject.clear();
    QCOMPARE(server.writes, 0);
    server.interrupt = true;
    QVERIFY(!run("sync").value("ok").toBool());
    QCOMPARE(server.writes, 1);
    engine = std::make_unique<ContactStore>(dir.filePath("private"));
    server.interrupt = false;
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(server.writes, 1);
    QCOMPARE(current().value("displayName"), "Revised");
    QVERIFY(!current().value("pending").toBool());
    server.malformed = true;
    QVERIFY(!run("sync").value("ok").toBool());
    QCOMPARE(rows().size(), 1);
    server.malformed = false;
    auto another = person("New");
    QVERIFY(run("saveOnline", {{"card", another}}).value("ok").toBool());
    server.interrupt = true;
    QVERIFY(!run("sync").value("ok").toBool());
    server.interrupt = false;
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(server.writes, 2);
    QCOMPARE(rows().size(), 2);
    QVERIFY(run("deleteOnline", current()).value("ok").toBool());
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(rows().size(), 1);
    edit = current();
    edit["firstName"] = "Keep offline";
    QVERIFY(run("saveOnline", {{"card", edit}}).value("ok").toBool());
    auto remote = server.data.value("a.vcf").toMap();
    remote["etag"] = "remote-edited";
    remote["card"] = person("Edited on phone");
    server.data["a.vcf"] = remote;
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(current().value("conflict").toBool());
    QCOMPARE(current().value("remoteCard").toMap().value("displayName"),
             "Edited on phone");
    auto resolve = current();
    resolve["choice"] = "both";
    QVERIFY(run("resolveOnline", resolve).value("ok").toBool());
    QCOMPARE(rows().size(), 2);
    server.selected = false;
    QVERIFY(run("books").value("ok").toBool());
    QCOMPARE(rows().size(), 1);
    QVERIFY(
        !engine->emailSuggestions(profile, false).value("granted").toBool());
    QCOMPARE(engine->request({{"action", "list"}, {"unified", true}})
                 .value("total")
                 .toInt(),
             0);
    QVERIFY(run("recoverOnline", current()).value("ok").toBool());
    QCOMPARE(engine->request({{"action", "list"}}).value("total").toInt(), 1);
    QCOMPARE(rows().size(), 0);
  }
};
QTEST_GUILESS_MAIN(OnlineBooksTest)
#include "online_books_test.moc"
