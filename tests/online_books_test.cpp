#include "contactsd/contact_store.h"
#include "contactsd/protocol.h"
#include "contactsd/sync_schedule.h"
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <sys/wait.h>
#include <unistd.h>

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
  void onlineLabels_data() {
    QTest::addColumn<Map>("fields");
    QTest::newRow("email") << person("");
    QTest::newRow("phone") << Map{{"phones", QVariantList{Map{{"value", "123"}}}}};
    for (const auto *kind : {"prefix", "suffix", "middleName", "nickname"})
      QTest::newRow(kind) << Map{{"details", QVariantList{
          Map{{"type", kind}, {"value", "Label"}}}}};
  }

  void onlineLabels() {
    QFETCH(Map, fields);
    QTemporaryDir dir;
    Server server;
    server.data.clear();
    const auto path = dir.filePath("private");
    auto store = std::make_unique<ContactStore>(path);
    QString key;
    auto run = [&](QString action, Map args = {}) {
      args["key"] = key;
      args["action"] = action;
      return store->online(args, [&](const auto &op) { return server.call(op); });
    };
    const auto info = [&] { return run("books").value("books").toList().value(0).toMap(); };
    const auto row = [&] { return run("listOnline").value("items").toList().value(0).toMap(); };
    key = info().value("key").toString();
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(run("saveOnline", {{"card", fields}}).value("ok").toBool());
    for (int i = 0; i < 2; ++i)
      QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(info().value("skippedCount").toInt(), 0);
    auto card = row();
    QVERIFY(!card.isEmpty() && !card.value("incomplete").toBool() &&
            !card.value("pending").toBool());
    card["notes"] = "Offline edit";
    QVERIFY(run("saveOnline", {{"card", card}}).value("ok").toBool());
    const auto original = server.data;
    const auto remote = server.data.firstKey();
    server.data[remote] = Map{{"remote", remote}, {"etag", "etag2"}, {"skipped", true}};
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(row().value("incomplete").toBool() && row().value("pending").toBool());
    QCOMPARE(server.writes, 1);
    store = std::make_unique<ContactStore>(path);
    server.data = original;
    for (int i = 0; i < 2; ++i)
      QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(server.writes, 2);
    card = row();
    QVERIFY(!card.value("incomplete").toBool() && !card.value("pending").toBool()
            && !card.value("conflict").toBool());
    QVERIFY(server.data.first().toMap().value("card").toMap().value("notes") == "Offline edit");
    QVERIFY(run("deleteOnline", card).value("ok").toBool());
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(server.data.isEmpty());
  }

  void partialLabelKeepsOtherReadableFields() {
    QTemporaryDir dir;
    Server server;
    ContactStore store(dir.filePath("private"));
    QString key;
    auto run = [&](QString action) {
      return store.online({{"action", action}, {"key", key}},
                          [&](const auto &op) { return server.call(op); });
    };
    auto partial = person("");
    partial["phones"] = QVariantList{Map{{"value", "unknown"}}};
    partial["jobTitle"] = "Job";
    partial["notes"] = "Details";
    partial["details"] = QVariantList{Map{{"type", "birthday"}, {"value", "--03-02"}}};
    const auto item = [](QString remote, const Map &fields) {
      return Map{{"remote", remote}, {"etag", "1"}, {"card", fields}};
    };
    server.data = {{"a", item("a", partial)},
                   {"b", item("b", {{"emails", QVariantList{Map{{"value", "invalid"}}}}})}};
    key = run("books").value("books").toList().value(0).toMap().value("key").toString();
    QVERIFY(run("sync").value("ok").toBool());
    const auto list = run("listOnline");
    const auto rows = list.value("items").toList();
    QCOMPARE(rows.size(), 1);
    const auto card = rows.first().toMap();
    QVERIFY(card.value("incomplete").toBool());
    QVERIFY(card.value("jobTitle") == "Job" && card.value("notes") == "Details");
    QCOMPARE(card.value("emails").toList().size(), 1);
    QCOMPARE(card.value("details").toList().size(), 1);
    QVERIFY(list.value("skippedNames").toStringList().contains("invalid"));
    QCOMPARE(server.writes, 0);
  }

  void partialRecordsCannotBeWritten_data() {
    QTest::addColumn<QString>("provider");
    for (const auto *id : {"nextcloud", "google", "microsoft", "fastmail-jmap"})
      QTest::newRow(id) << QString::fromLatin1(id);
  }

  void partialRecordsCannotBeWritten() {
    QFETCH(QString, provider);
    QTemporaryDir dir;
    const auto path = dir.filePath("private");
    auto store = std::make_unique<ContactStore>(path);
    const Map book{{"id", "work"}, {"selected", true}, {"writable", true}};
    Map account{{"id", "a"},
                {"provider", provider},
                {"generation", "1"},
                {"books", QVariantList{book}}};
    auto record = [&](QString id, Map card) {
      Map r{{"remote", id}, {"card", card}, {"etag", "1"}};
      if (provider == "fastmail-jmap")
        r["books"] = QStringList{"work"};
      return r;
    };
    const bool jmap = provider == "fastmail-jmap";
    auto clean = record("a", person("A"));
    auto waiting = record("b", person("B"));
    auto skipped = record("c", person("C"));
    QVariantList server{clean, waiting, skipped};
    int writes = 0;
    bool delta = false, removed = false, unsafe = false;
    QString key;
    auto run = [&](QString action, Map input = {}) {
      input["action"] = action;
      input["key"] = key;
      return store->online(input, [&](const Map &op) -> Map {
        if (op.value("action") == "status")
          return {{"ok", true}, {"accounts", QVariantList{account}}};
        if (op.value("action") == "pull") {
          Map reply{{"ok", true},
                    {"records", server},
                    {"writable", true},
                    {"groups", QVariantList{}}};
          if (!jmap)
            reply["cursor"] = "position";
          if (delta) {
            reply["delta"] = true;
            if (removed)
              reply["removed"] = QStringList{"c", "no-name"};
          }
          return reply;
        }
        ++writes;
        if (op.value("remote") != "a") {
          unsafe = true;
          return failure("unexpected write");
        }
        clean["card"] = op.value("card");
        clean["etag"] = "2";
        server[0] = clean;
        return {
            {"ok", true}, {"record", clean}, {"remote", "a"}, {"etag", "2"}};
      });
    };
    auto info = [&] {
      return run("books").value("books").toList().value(0).toMap();
    };
    key = info().value("key").toString();
    auto row = [&](const QString &name) {
      const auto list = run("listOnline").value("items").toList();
      for (const auto &item : list)
        if (item.toMap().value("firstName") == name)
          return item.toMap();
      return Map{};
    };
    QVERIFY(run("sync").value("ok").toBool());
    for (const auto name : {"A", "B"}) {
      auto card = row(name);
      card["jobTitle"] = "Draft";
      QVERIFY(run("saveOnline", {{"card", card}}).value("ok").toBool());
    }
    auto invalid = person("D");
    auto channels = invalid.value("emails").toList();
    channels.append(Map{{"value", "invalid"}});
    invalid["emails"] = channels;
    invalid["phones"] =
        QVariantList{Map{{"value", "bad"}}, Map{{"value", "123"}}};
    invalid["notes"] = QString(8193, 'x');
    auto partial = record("d", invalid);
    auto bad = invalid;
    bad["firstName"] = "B";
    bad["jobTitle"] = "Draft";
    waiting["card"] = bad; // Its readable subset must not confirm a send.
    auto missing = skipped;
    missing["skipped"] = true;
    missing["name"] = "C";
    missing.remove("card");
    server = {clean,
              waiting,
              missing,
              partial,
              record("e", person("E")),
              record("no-name", {{"notes", "No label"}})};
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(writes, 1);
    QVERIFY(!unsafe);
    QVERIFY(!row("E").isEmpty());
    QVERIFY(row("B").value("pending").toBool());
    QVERIFY(!row("B").value("conflict").toBool());
    QVERIFY(row("C").value("incomplete").toBool());
    QCOMPARE(info().value("skippedCount").toInt(), 2);
    QVERIFY(
        run("listOnline").value("skippedNames").toStringList().contains("C"));
    auto limited = row("D");
    QVERIFY(limited.value("incomplete").toBool());
    QCOMPARE(limited.value("emails").toList().size(), 1);
    QCOMPARE(limited.value("phones").toList().size(), 1);
    QVERIFY(limited.value("notes").toString().isEmpty());
    if (!jmap) {
      delta = true;
      server.clear();
    }
    store.reset();
    store = std::make_unique<ContactStore>(path);
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(info().value("skippedCount").toInt(), 2);
    limited = row("D");
    limited.remove("incomplete"); // The store, not the client, owns the guard.
    limited["jobTitle"] = "Another edit";
    limited["groups"] = QStringList{"new"};
    auto blocked = [](const Map &result) {
      return !result.value("ok").toBool() &&
             result.value("error").toString().contains("incomplete");
    };
    QVERIFY(blocked(run("saveOnline", {{"card", limited}})));
    QVERIFY(blocked(run("deleteOnline", limited)));
    limited["choice"] = "local";
    QVERIFY(blocked(run("resolveOnline", limited)));
    if (provider == "microsoft")
      QVERIFY(blocked(run("startMoveOnline", limited)));
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(writes, 1);
    QVERIFY(!unsafe);
    QVERIFY(row("B").value("pending").toBool());
    removed = true;
    auto repaired = record("d", person("D"));
    if (!jmap)
      server = {repaired};
    else
      server = {clean, waiting, repaired, record("e", person("E"))};
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(!row("D").value("incomplete").toBool());
    QVERIFY(row("C").isEmpty());
    QCOMPARE(info().value("skippedCount").toInt(), 0);
    QVERIFY(!unsafe);
  }

  void incompleteGoogleReplacementPreservesOlderCard() {
    QTemporaryDir dir;
    const auto path = dir.filePath("private");
    auto store = std::make_unique<ContactStore>(path);
    const Map book{{"id", "work"}, {"selected", true}, {"writable", true}};
    const Map account{{"id", "a"},
                      {"generation", "1"},
                      {"provider", "google"},
                      {"books", QVariantList{book}}};
    Map server{{"ok", true},
               {"cursor", "C"},
               {"writable", true},
               {"groups", QVariantList{}},
               {"records", QVariantList{Map{{"remote", "id1"},
                                            {"etag", "v1"},
                                            {"card", person("Before")}}}}};
    QString key;
    auto run = [&](QString action) {
      return store->online(
          {{"key", key}, {"action", action}}, [&](const Map &r) -> Map {
            if (r.value("action") == "status")
              return {{"ok", true}, {"accounts", QVariantList{account}}};
            if (r.value("action") == "pull")
              return server;
            return failure("Unexpected upload");
          });
    };
    key = run("books")
              .value("books")
              .toList()
              .value(0)
              .toMap()
              .value("key")
              .toString();
    auto first = [&] {
      return run("listOnline").value("items").toList().value(0).toMap();
    };
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(!first().isEmpty());
    server["delta"] = true;
    server["removed"] = QStringList{"id1"};
    server["records"] = QVariantList{Map{{"remote", "id2"},
                                         {"etag", "v2"},
                                         {"skipped", true},
                                         {"previous", QStringList{"id1"}}}};
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(first().value("incomplete").toBool());
    server.remove("removed");
    server["records"] = QVariantList{};
    store.reset();
    store = std::make_unique<ContactStore>(path);
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(first().value("incomplete").toBool());
    server["records"] = QVariantList{
        Map{{"remote", "id2"}, {"etag", "v3"}, {"card", person("After")}}};
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(run("listOnline").value("items").toList().size(), 1);
    QVERIFY(!first().value("incomplete").toBool());
    QVERIFY(first().value("firstName") == "After");
  }

  void skippedNeverCompletesAnUncertainWrite() {
    QTemporaryDir dir;
    Server server;
    auto engine = std::make_unique<ContactStore>(dir.filePath("private"));
    QString key;
    auto run = [&](QString action, Map args = Map{}) {
      args["key"] = key;
      args["action"] = action;
      return engine->online(args,
                            [&](const Map &op) { return server.call(op); });
    };
    auto info = [&] {
      return run("books").value("books").toList().value(0).toMap();
    };
    key = info().value("key").toString();
    auto current = [&] {
      return run("listOnline").value("items").toList().value(0).toMap();
    };
    QVERIFY(run("sync").value("ok").toBool());
    auto row = current();
    row["jobTitle"] = "Draft";
    QVERIFY(run("saveOnline", {{"card", row}}).value("ok").toBool());
    server.interrupt = true;
    QVERIFY(!run("sync").value("ok").toBool());
    QCOMPARE(server.writes, 1);
    server.interrupt = false;
    const auto good = server.data.first().toMap();
    auto partial = good;
    partial["incomplete"] = true;
    server.data["a.vcf"] = partial;
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(current().value("incomplete").toBool());
    QVERIFY(current().value("pending").toBool());
    QVERIFY(!current().value("conflict").toBool());
    partial.remove("card");
    partial.remove("incomplete");
    partial["skipped"] = true;
    server.data["a.vcf"] = partial;
    server.data["b.vcf"] =
        Map{{"remote", "b.vcf"}, {"etag", "v1"}, {"skipped", true}};
    engine.reset();
    engine = std::make_unique<ContactStore>(dir.filePath("private"));
    QVERIFY(run("sync").value("ok").toBool());
    QVERIFY(current().value("pending").toBool());
    QVERIFY(!current().value("conflict").toBool());
    QCOMPARE(info().value("skippedCount").toInt(), 2);
    server.data["a.vcf"] = good;
    QVERIFY(run("sync").value("ok").toBool());
    QCOMPARE(server.writes, 1);
    QVERIFY(!current().value("pending").toBool());
    QVERIFY(!current().value("incomplete").toBool());
    QCOMPARE(info().value("skippedCount").toInt(), 1);
    server.selected = false;
    QVERIFY(info().isEmpty());
    server.selected = true;
    QCOMPARE(info().value("skippedCount").toInt(), 0);
  }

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

  void interruptedTransfer_data() {
    QTest::addColumn<bool>("applied");
    QTest::newRow("server saved") << true;
    QTest::newRow("unknown delivery") << false;
  }

  void interruptedTransfer() {
    QFETCH(bool, applied);
    QTemporaryDir dir;
    const auto path = dir.filePath("private");
    Server server;
    QString key;
    auto call = [&](ContactStore &store, QString action, Map args = Map{}) {
      args["action"] = action;
      args["key"] = key;
      return store.online(args, [&](const Map &op) { return server.call(op); });
    };
    {
      ContactStore store(path);
      key = call(store, "books")
                .value("books")
                .toList()
                .at(0)
                .toMap()
                .value("key")
                .toString();
      QVERIFY(call(store, "sync").value("ok").toBool());
      auto card =
          call(store, "listOnline").value("items").toList().at(0).toMap();
      card["firstName"] = "Revised";
      QVERIFY(call(store, "saveOnline", {{"card", card}}).value("ok").toBool());
    }
    const auto child = ::fork();
    QVERIFY(child >= 0);
    if (!child) {
      ContactStore store(path);
      // Exit inside the provider call, with no cleanup or response.
      (void)store.online({{"action", "sync"}, {"key", key}},
                         [&](const Map &op) {
                           if (op.value("action") == "put")
                             ::_exit(22);
                           return server.call(op);
                         });
      ::_exit(1);
    }
    int status = 0;
    QCOMPARE(::waitpid(child, &status, 0), child);
    QVERIFY(WIFEXITED(status));
    QCOMPARE(WEXITSTATUS(status), 22);
    if (applied) {
      auto item = server.data.value("a.vcf").toMap();
      item["etag"] = "v2";
      item["card"] = person("Revised");
      server.data["a.vcf"] = item;
    }
    ContactStore restarted(path);
    QVERIFY(call(restarted, "sync").value("ok").toBool());
    const auto row =
        call(restarted, "listOnline").value("items").toList().at(0).toMap();
    QCOMPARE(row.value("firstName"), "Revised");
    QCOMPARE(row.value("conflict").toBool(), !applied);
    QCOMPARE(row.value("pending").toBool(), !applied);
    QCOMPARE(server.writes, 0);
  }

  void preferencesAndSchedule() {
    QTemporaryDir dir;
    const auto path = dir.filePath("private");
    const auto hint = path + "/background";
    auto engine = std::make_unique<ContactStore>(path);
    Server server;
    QString key;
    int calls = 0;
    auto run = [&](QString action, Map args = Map{}) {
      args["action"] = action;
      args["key"] = key;
      return engine->online(args, [&](const Map &op) {
        ++calls;
        return server.call(op);
      });
    };
    QCOMPARE(run("defaultOnline").value("key").toString(), QString{});
    QCOMPARE(calls, 0);
    auto book = [&] {
      return run("books").value("books").toList().value(0).toMap();
    };
    key = book().value("key").toString();
    QVERIFY(!key.isEmpty());
    QVERIFY(!QFile::exists(hint));
    Map pref{{"makeDefault", true},
             {"downloadOnly", false},
             {"intervalMinutes", 15},
             {"allowBattery", false},
             {"allowMetered", false}};
    auto invalid = pref;
    invalid["intervalMinutes"] = 17;
    QVERIFY(!run("preferencesOnline", invalid).value("ok").toBool());
    invalid = pref;
    invalid["downloadOnly"] = true;
    QVERIFY(!run("preferencesOnline", invalid).value("ok").toBool());
    QVERIFY(QFile::link(dir.filePath("absent"), hint));
    QVERIFY(!run("preferencesOnline", pref).value("ok").toBool());
    QCOMPARE(book().value("intervalMinutes").toInt(), 0);
    QVERIFY(QFile::remove(hint));
    QVERIFY(run("preferencesOnline", pref).value("ok").toBool());
    QVERIFY(QFile::exists(hint));
    engine = std::make_unique<ContactStore>(path);
    QCOMPARE(run("defaultOnline").value("key").toString(), key);
    QVERIFY(!run("sync", {{"automatic", true}}).value("ok").toBool());
    server.paused = true;
    QVERIFY(!run("defaultOnline").value("ok").toBool());
    server.paused = false;
    QVERIFY(run("sync").value("ok").toBool());
    auto ready = book();
    const auto start = QDateTime::fromString(ready.value("lastSync").toString(),
                                             Qt::ISODateWithMs)
                           .toMSecsSinceEpoch();
    const qint64 due = start + 900000;
    HyprShelld::SyncConditions device{
        .online = true, .meteringKnown = true, .powerKnown = true};
    auto next = [&] { return nextRefresh({ready}, device, {}, due); };
    QVERIFY(nextRefresh({ready}, device, {}, due - 1).isEmpty());
    QCOMPARE(next(), key);
    QVERIFY(nextRefresh({ready}, device, {{key, due + 1}}, due).isEmpty());
    device.metered = true;
    QVERIFY(next().isEmpty());
    device.metered = false;
    device.meteringKnown = false;
    QVERIFY(next().isEmpty());
    ready["allowMetered"] = true;
    QCOMPARE(next(), key);
    device.powerKnown = false;
    QVERIFY(next().isEmpty());
    device.powerKnown = true;
    device.onBattery = true;
    QVERIFY(next().isEmpty());
    ready["allowBattery"] = true;
    QCOMPARE(next(), key);
    for (auto *flag :
         {&device.powerSaver, &device.sleeping, &device.lowBattery}) {
      *flag = true;
      QVERIFY(next().isEmpty());
      *flag = false;
    }
    device.online = false;
    QVERIFY(next().isEmpty());
    auto card = run("listOnline").value("items").toList().first().toMap();
    card["firstName"] = "Changed";
    QVERIFY(run("saveOnline", {{"card", card}}).value("ok").toBool());
    pref["downloadOnly"] = true;
    pref["makeDefault"] = false;
    QVERIFY(run("preferencesOnline", pref).value("ok").toBool());
    QVERIFY(!book().value("writable").toBool());
    QVERIFY(book().value("serverWritable").toBool());
    QVERIFY(!run("saveOnline", {{"card", person("New")}}).value("ok").toBool());
    QVERIFY(run("sync", {{"automatic", true}}).value("ok").toBool());
    QCOMPARE(server.writes, 0);
    QCOMPARE(book().value("pending").toInt(), 1);
    QCOMPARE(run("defaultOnline").value("key").toString(), QString{});
    pref["downloadOnly"] = false;
    pref["makeDefault"] = true;
    QVERIFY(run("preferencesOnline", pref).value("ok").toBool());
    QVERIFY(run("sync", {{"automatic", true}}).value("ok").toBool());
    QCOMPARE(server.writes, 1);
    server.selected = false;
    QVERIFY(!run("defaultOnline").value("ok").toBool());
    QVERIFY(run("books").value("books").toList().isEmpty());
    QVERIFY(!QFile::exists(hint));
    QVERIFY(run("resetDefaultOnline").value("ok").toBool());
    QCOMPARE(run("defaultOnline").value("key").toString(), QString{});
  }

  void cardDavCursors() {
    QTemporaryDir dir;
    ContactStore store(dir.filePath("private"));
    Server server;
    QString key, previous;
    int step = 0;
    auto call = [&](QString action) {
      return store.online(
          {{"action", action}, {"key", key}}, [&](const Map &op) {
            auto result = server.call(op);
            if (op.value("action") == "pull") {
              previous = op.value("cursor").toString();
              if (step < 2)
                result["cursor"] = QString("urn:change:%1").arg(step);
              if (step == 1) {
                result["records"] = QVariantList{};
                result["delta"] = true;
                result["removed"] = QStringList{};
              }
              ++step;
            }
            return result;
          });
    };
    key = call("books")
              .value("books")
              .toList()
              .first()
              .toMap()
              .value("key")
              .toString();
    QVERIFY(call("sync").value("ok").toBool());
    QVERIFY(previous.isEmpty());
    QVERIFY(call("sync").value("ok").toBool());
    QCOMPARE(previous, "urn:change:0");
    QCOMPARE(call("listOnline").value("total").toInt(), 1);
    QVERIFY(call("sync").value("ok").toBool());
    QCOMPARE(previous, "urn:change:1");
    QVERIFY(call("sync").value("ok").toBool());
    QVERIFY(previous.isEmpty());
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

  void outlookMoves_data() {
    QTest::addColumn<bool>("unreadableCopy");
    QTest::addColumn<bool>("unreadableMove");
    QTest::newRow("normal") << false << false;
    QTest::newRow("copy-no-longer-readable") << true << false;
    QTest::newRow("moved-elsewhere") << false << true;
  }

  void outlookMoves() {
    QFETCH(bool, unreadableCopy);
    QFETCH(bool, unreadableMove);
    QTemporaryDir dir;
    const auto path = dir.filePath("private");
    auto engine = std::make_unique<ContactStore>(path);
    const auto folder = [](QString id) {
      return Map{
          {"id", id}, {"label", id}, {"writable", true}, {"selected", true}};
    };
    Map account{{"id", "acct"},
                {"generation", "g"},
                {"provider", "microsoft"},
                {"books", QVariantList{folder("A"), folder("B")}}};
    auto foreign = account;
    foreign["id"] = "other";
    // Even a repeated generation must not cross the account boundary.
    foreign["books"] = QVariantList{folder("C")};
    auto item = [](QString id, QString name, QString tag) {
      return Map{{"remote", id},
                 {"etag", tag},
                 {"card", person(name)},
                 {"raw", "opaque"}};
    };
    auto original = item("immutable", "Avery", "one");
    QMap<QString, QVariantList> records{{"A", {original}}};
    int writes = 0, removals = 0;
    bool denied = false;
    auto run = [&](QString key, QString action, Map input = Map{}) {
      input["action"] = action;
      input["key"] = key;
      return engine->online(input, [&](const Map &op) -> Map {
        const auto method = op.value("action").toString(),
                   book = op.value("book").toString();
        if (method == "status")
          return {{"ok", true}, {"accounts", QVariantList{account, foreign}}};
        if (method == "pull") {
          if (denied && book == "B")
            return failure("No access");
          if (!op.value("cursor").toString().isEmpty() &&
              op.value("cursor") != "cursor" + book)
            return failure("Wrong folder cursor");
          return {{"ok", true},
                  {"records", records.value(book)},
                  {"writable", true},
                  {"cursor", "cursor" + book}};
        }
        if (method == "put" && book == "B" &&
            op.value("etag").toString().isEmpty() &&
            op.value("raw").toString().isEmpty()) {
          ++writes;
          const auto saved = item("new", "Avery", "two");
          records[book] = {saved};
          return {{"ok", true},
                  {"record", saved},
                  {"remote", "new"},
                  {"etag", "two"}};
        }
        if (method == "delete" && book == "A" && op.value("etag") == "one") {
          records[book].clear();
          ++removals;
          return {{"ok", true}};
        }
        return failure("Unexpected request");
      });
    };
    const auto all = run({}, "books").value("books").toList();
    QCOMPARE(all.size(), 3);
    const auto key = [&](int i) {
      return all.at(i).toMap().value("key").toString();
    };
    const auto a = key(0), b = key(1), c = key(2);
    QCOMPARE(all.first().toMap().value("siblings").toList().size(), 1);
    auto first = [&](QString key) {
      return run(key, "listOnline").value("items").toList().value(0).toMap();
    };
    auto move = [&](QString action, QString target = QString{}) {
      auto record = first(a);
      record["destination"] = target;
      return run(a, action, record).value("ok").toBool();
    };
    records["C"] = {original};
    QVERIFY(run(c, "sync").value("ok").toBool());
    QVERIFY(run(a, "sync").value("ok").toBool());
    QCOMPARE(first(c).value("firstName"), "Avery");
    QVERIFY(!move("startMoveOnline", a));
    QVERIFY(!move("startMoveOnline", c));
    QVERIFY(move("startMoveOnline", b));
    QVERIFY(!move("finishMoveOnline"));
    QCOMPARE(first(a).value("moveState"), "copying");
    QVERIFY(!run(b, "sync", {{"automatic", true}}).value("ok").toBool());
    QCOMPARE(writes, 0);
    QVERIFY(first(b).value("moveCopy").toBool());
    QVERIFY(!run(b, "deleteOnline", first(b)).value("ok").toBool());
    QVERIFY(move("cancelMoveOnline"));
    QVERIFY(first(b).isEmpty());
    QVERIFY(move("startMoveOnline", b));
    engine = std::make_unique<ContactStore>(path);
    QVERIFY(run(b, "sync").value("ok").toBool());
    QCOMPARE(writes, 1);
    QCOMPARE(first(a).value("moveState"), "ready");
    QVERIFY(move("finishMoveOnline"));
    QCOMPARE(first(a).value("moveState"), "removing");
    if (unreadableCopy) {
      // Before removing the source, Outlook stops returning a readable copy.
      records["B"] = {Map{{"remote", "new"}, {"etag", "three"}, {"skipped", true}}};
      run(a, "sync");
      QCOMPARE(removals, 0);
      QVERIFY(!records["A"].isEmpty());
      QVERIFY(!first(a).isEmpty());
      return;
    }
    denied = true;
    QVERIFY(!run(a, "sync").value("ok").toBool());
    QCOMPARE(removals, 0);
    denied = false;
    records["B"] = {item("new", "Changed", "three")};
    QVERIFY(!run(a, "sync").value("ok").toBool());
    QCOMPARE(removals, 0);
    QCOMPARE(first(a).value("moveState"), "unavailable");
    QVERIFY(move("cancelMoveOnline"));
    QCOMPARE(first(b).value("firstName"), "Changed");
    QCOMPARE(first(a).value("firstName"), "Avery");
    records["B"].clear();
    QVERIFY(run(b, "sync").value("ok").toBool());
    QVERIFY(move("startMoveOnline", b));
    QVERIFY(run(b, "sync").value("ok").toBool());
    QVERIFY(move("finishMoveOnline"));
    engine = std::make_unique<ContactStore>(path);
    QVERIFY(run(a, "sync").value("ok").toBool());
    QCOMPARE(removals, 1);
    QVERIFY(first(a).isEmpty());
    QCOMPARE(first(b).value("firstName"), "Avery");
    // A move in Outlook has the same immutable contact id. Never copy an
    // offline local change into another folder without a conflict review.
    records["A"] = {records["B"].first()};
    records["B"].clear();
    QVERIFY(run(a, "sync").value("ok").toBool());
    QVERIFY(first(b).isEmpty());
    if (unreadableMove) {
      // A move by another client retains the immutable id. Until the new
      // record can be read the last good card must remain visible.
      const auto prior = first(a);
      const auto remote = records["A"].first().toMap().value("remote");
      records["B"] = {Map{{"remote", remote}, {"etag", "nine"}, {"skipped", true}}};
      records["A"].clear();
      QVERIFY(run(b, "sync").value("ok").toBool());
      const auto retained = first(a);
      QVERIFY(retained.value("incomplete").toBool());
      QVERIFY(retained.value("firstName") == prior.value("firstName"));
      return;
    }
    auto edit = first(a);
    edit["notes"] = "pending";
    QVERIFY(run(a, "saveOnline", {{"card", edit}}).value("ok").toBool());
    records["B"] = {records["A"].first()};
    records["A"].clear();
    QVERIFY(run(b, "sync").value("ok").toBool());
    QVERIFY(first(a).value("conflict").toBool());
    QCOMPARE(first(a).value("notes"), "pending");
    QVERIFY(first(b).value("notes").toString().isEmpty());
    QCOMPARE(removals, 1);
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
