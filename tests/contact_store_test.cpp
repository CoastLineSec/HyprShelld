#include "contactsd/contact_sql.h"
#include "contactsd/contact_store.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QScopeGuard>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

#include <array>
#include <barrier>
#include <thread>

#include <sqlite3.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace HyprShelld::Contacts;

namespace {
QVariantMap channel(const QString &label, const QString &value) {
  return {{"label", label}, {"value", value}};
}
QVariantMap save(ContactStore &s, const QVariantMap &card) {
  return s.request({{"action", "save"}, {"card", card}});
}
QVariantMap perform(ContactStore &s, const QString &action,
                    const QVariantMap &card) {
  return s.request({{"action", action},
                    {"id", card.value("id")},
                    {"revision", card.value("revision")}});
}
QVariantMap list(ContactStore &s, const QString &query = {},
                 const QString &filter = "all", int offset = 0,
                 int limit = 100) {
  return s.request({{"action", "list"},
                    {"filter", filter},
                    {"query", query},
                    {"offset", offset},
                    {"limit", limit}});
}
} // namespace

class ContactStoreTest final : public QObject {
  Q_OBJECT
private slots:
  void roundTripAndSearch() {
    QTemporaryDir dir;
    const auto path = dir.filePath("new/book");
    QVariantMap saved;
    {
      ContactStore s(path);
      const auto result = save(
          s,
          {{"firstName", "  José "},
           {"lastName", "Chen"},
           {"organization", "North Press"},
           {"favorite", true},
           {"emails", QVariantList{channel("Home", "one@example.test"),
                                   channel("Alias", "work+two@example.test")}},
           {"phones", QVariantList{channel("Office", "+1 313-555-0139")}},
           {"addresses",
            QVariantList{channel("Work", "Maple Street\nSuite 100")}},
           {"notes", "Do not index."}});
      QVERIFY2(result.value("ok").toBool(),
               qPrintable(result.value("error").toString()));
      saved = result.value("card").toMap();
      QCOMPARE(saved.value("revision").toInt(), 1);
      QCOMPARE(saved.value("displayName").toString(),
               QStringLiteral("José Chen"));
      QVERIFY(!saved.value("id").toString().isEmpty());
      QCOMPARE(saved.value("emails").toList().size(), 2);
    }
    ContactStore s(path);
    QCOMPARE(perform(s, "get", saved).value("card").toMap(), saved);
    for (const auto &query :
         QStringList{"JOSE\u0301", "north press", "Work+Two", "313555",
                     "street suite"}) {
      const auto page = list(s, query, "favorites");
      QCOMPARE(page.value("total").toInt(), 1);
      QCOMPARE(page.value("items").toList().first().toMap(), saved);
    }
    QCOMPARE(list(s, "Do not index").value("total").toInt(), 0);
    const auto card = save(s, {{"company", true},
                               {"organization", "100% _ Ltd"},
                               {"firstName", "Alex"}})
                          .value("card")
                          .toMap();
    QCOMPARE(card.value("displayName").toString(),
             QStringLiteral("100% _ Ltd"));
    QCOMPARE(list(s, "% _").value("total").toInt(), 1);
    QCOMPARE(list(s).value("total").toInt(), 2);
    for (auto file : QDir(path).entryInfoList(QDir::Files)) {
      struct stat st{};
      QCOMPARE(::stat(QFile::encodeName(file.filePath()).constData(), &st), 0);
      QCOMPARE(st.st_mode & 0777, 0600u);
    }
  }
  void richFieldsAndPhoto() {
    QTemporaryDir dir;
    ContactStore s(dir.path());
    QByteArray jpeg;
    QBuffer image(&jpeg);
    QVERIFY(image.open(QIODevice::WriteOnly));
    QImage portrait(36, 36, QImage::Format_RGB32);
    portrait.fill(Qt::blue);
    QVERIFY(portrait.save(&image, "JPEG"));
    const auto photo =
        "data:image/jpeg;base64," + QString::fromLatin1(jpeg.toBase64());
    const QVariantList details{
        QVariantMap{{"type", "middleName"}, {"value", "V."}},
        QVariantMap{
            {"type", "nickname"}, {"label", "Travel"}, {"value", "Robin"}},
        QVariantMap{{"type", "birthday"}, {"value", "--02-29"}},
        QVariantMap{{"type", "anniversary"}, {"value", "2016-02-29"}}};
    const auto result = save(s, {{"firstName", "Jordan"},
                                 {"lastName", "Stone"},
                                 {"details", details},
                                 {"photo", photo},
                                 {"privateNote", "Secret test text"}});
    QVERIFY2(result.value("ok").toBool(),
             qPrintable(result.value("error").toString()));
    auto card = result.value("card").toMap();
    QCOMPARE(card.value("displayName").toString(),
             QStringLiteral("Jordan V. Stone"));
    QCOMPARE(card.value("details").toList().size(), 4);
    QCOMPARE(card.value("photo").toString(), photo);
    QCOMPARE(list(s, "robin").value("total").toInt(), 1);
    QCOMPARE(list(s, "Secret test text").value("total").toInt(), 0);
    for (const auto &invalid :
         QStringList{"file:///tmp/picture", "https://example.test/avatar",
                     "data:image/jpeg;base64,QUJD"}) {
      card.insert("photo", invalid);
      QVERIFY(!save(s, card).value("ok").toBool());
    }
    for (const auto &date : QStringList{"--02-30", "--00-02", "2019-02-29",
                                        "2004-04-21T00:00:00"}) {
      QVERIFY(
          !save(s, {{"firstName", "One"},
                    {"details", QVariantList{QVariantMap{{"type", "birthday"},
                                                         {"value", date}}}}})
               .value("ok")
               .toBool());
    }
    QCOMPARE(
        perform(s, "get", card).value("card").toMap().value("photo").toString(),
        photo);
    card.insert("photo", "");
    card.insert("privateNote", "");
    const auto cleared = save(s, card).value("card").toMap();
    QCOMPARE(cleared.value("revision").toInt(), 2);
    QVERIFY(cleared.value("photo").toString().isEmpty());
    QVERIFY(cleared.value("privateNote").toString().isEmpty());
  }

  void listsAndPersonalCard() {
    QTemporaryDir dir;
    ContactStore s(dir.path());
    auto a =
        save(s, {{"firstName", "Morgan"},
                 {"lists", QStringList{"Family", "  family  ", "Book club"}}})
            .value("card")
            .toMap();
    const auto id = a.value("id");
    QCOMPARE(a.value("lists").toList().size(), 2);
    QVERIFY(s.request({{"action", "myCard"}, {"id", id}}).value("ok").toBool());
    QVERIFY(s.request({{"action", "saveSmartList"},
                       {"name", "Readers"},
                       {"query", "Morgan"}})
                .value("ok")
                .toBool());
    QVERIFY(
        !s.request(
              {{"action", "saveSmartList"}, {"name", "Bad"}, {"query", " "}})
             .value("ok")
             .toBool());
    ContactStore peer(dir.path());
    QVERIFY(!s.request({{"action", "saveSmartList"},
                        {"name", "  READERS  "},
                        {"query", "different"}})
                 .value("ok")
                 .toBool());
    auto page = list(peer);
    QCOMPARE(page.value("myCardId"), id);
    QCOMPARE(page.value("lists").toList().size(), 2);
    QCOMPARE(page.value("smartLists").toList().size(), 1);
    QCOMPARE(list(peer, "", "me").value("total").toInt(), 1);
    const auto readers =
        QVariantMap{{"action", "list"}, {"smartList", "readers"}};
    const auto family = QVariantMap{{"action", "list"}, {"list", "Family"}};
    QCOMPARE(peer.request(family).value("total").toInt(), 1);
    QCOMPARE(peer.request(readers).value("total").toInt(), 1);
    auto removed = perform(s, "trash", a).value("card").toMap();
    QVERIFY(list(peer).value("myCardId").toString().isEmpty());
    QVERIFY(
        !s.request({{"action", "myCard"}, {"id", id}}).value("ok").toBool());
    a = perform(s, "restore", removed).value("card").toMap();
    a.insert("lists", QStringList{"Book club"});
    a.insert("firstName", "Sam");
    QVERIFY(save(s, a).value("ok").toBool());
    QCOMPARE(peer.request(family).value("total").toInt(), 0);
    QCOMPARE(peer.request(readers).value("total").toInt(), 0);
    QVERIFY(s.request({{"action", "myCard"}, {"id", ""}}).value("ok").toBool());
    QVERIFY(s.request({{"action", "deleteSmartList"}, {"name", "Readers"}})
                .value("ok")
                .toBool());
    QVERIFY(!peer.request(readers).value("ok").toBool());
    QVERIFY(list(peer).value("myCardId").toString().isEmpty());
    QCOMPARE(list(peer).value("total").toInt(), 1);
  }

  void reversibleLinking() {
    QTemporaryDir dir;
    ContactStore s(dir.path());
    auto makeCard = [&](const QString &name) {
      return save(s, {{"firstName", name}}).value("card").toMap();
    };
    auto link = [&](const QVariantMap &a, const QVariantMap &b,
                    QString action = "link") {
      return s
          .request({{"action", action},
                    {"id", a.value("id")},
                    {"otherId", b.value("id")}})
          .value("ok")
          .toBool();
    };
    const QVariantMap unified{{"action", "list"}, {"unified", true}};
    auto peers = [&](const QVariantMap &card) {
      return perform(s, "get", card)
          .value("card")
          .toMap()
          .value("linkedIds")
          .toList();
    };
    auto a = makeCard("Avery");
    auto b = makeCard("A. Stone");
    const auto c = makeCard("Aves"), d = makeCard("D");
    QVERIFY(!link(a, a));
    QVERIFY(link(a, b));
    QVERIFY(link(a, c));
    QCOMPARE(s.request(unified).value("total").toInt(), 2);
    QCOMPARE(list(s).value("total").toInt(), 4);
    QCOMPARE(peers(b).size(), 2);
    QVERIFY(peers(b).contains(a.value("id")));
    QVERIFY(peers(b).contains(c.value("id")));
    auto searched = unified;
    searched.insert("query", "stone");
    QCOMPARE(
        s.request(searched).value("items").toList().first().toMap().value("id"),
        b.value("id"));
    b.insert("firstName", "Changed");
    b.insert("linkedIds", QVariantList{d.value("id")});
    b = save(s, b).value("card").toMap();
    QVERIFY(!peers(b).contains(d.value("id")));
    QCOMPARE(perform(s, "get", a)
                 .value("card")
                 .toMap()
                 .value("firstName")
                 .toString(),
             QStringLiteral("Avery"));
    QVERIFY(link(b, a, "unlink"));
    QVERIFY(peers(a).isEmpty());
    QVERIFY(link(a, d));
    QCOMPARE(peers(a), QVariantList{d.value("id")});
    QCOMPARE(peers(b), QVariantList{c.value("id")});
    auto removed = perform(s, "trash", b).value("card").toMap();
    QVERIFY(peers(c).isEmpty());
    QCOMPARE(s.request(unified).value("total").toInt(), 2);
    QVERIFY(!link(a, removed));
    b = perform(s, "restore", removed).value("card").toMap();
    QCOMPARE(peers(c), QVariantList{b.value("id")});
    QVERIFY(link(b, c, "unlink"));
    QCOMPARE(s.request(unified).value("total").toInt(), 3);
  }

  void linkGroupLimit() {
    QTemporaryDir dir;
    ContactStore s(dir.path());
    QVariantList ids;
    for (int i = 0; i < 8; ++i)
      ids.append(
          save(s, {{"firstName", "Test"}}).value("card").toMap().value("id"));
    for (int i = 1; i < 8; ++i)
      QCOMPARE(s.request({{"action", "link"},
                          {"id", ids.first()},
                          {"otherId", ids.at(i)}})
                   .value("ok")
                   .toBool(),
               i < 7);
    QCOMPARE(s.request({{"action", "list"}, {"unified", true}})
                 .value("total")
                 .toInt(),
             2);
    QCOMPARE(s.request({{"action", "get"}, {"id", ids.first()}})
                 .value("card")
                 .toMap()
                 .value("linkedIds")
                 .toList()
                 .size(),
             6);
  }
  void migrateLocalBooks() {
    QTemporaryDir dir;
    QVariantMap before;
    {
      ContactStore s(dir.path());
      before = save(s, {{"firstName", "Retained"}}).value("card").toMap();
    }
    sqlite3 *db = nullptr;
    QCOMPARE(sqlite3_open(
                 QFile::encodeName(dir.filePath("contacts.sqlite")).constData(),
                 &db),
             SQLITE_OK);
    QCOMPARE(
        sqlite3_exec(
            db,
            "DROP TABLE book_preferences; DROP TABLE book_grants; "
            "DROP TABLE records; DROP TABLE books; "
            "DROP TABLE email_grants; DROP TABLE smart_lists; DROP TABLE "
            "memberships; DROP TABLE "
            "personal; DROP TABLE links;"
            "UPDATE cards SET card=json_remove(card,'$.lists','$.details'); "
            "PRAGMA user_version=1;",
            nullptr, nullptr, nullptr),
        SQLITE_OK);
    QCOMPARE(sqlite3_close(db), SQLITE_OK);
    ContactStore migrated(dir.path());
    auto after = perform(migrated, "get", before).value("card").toMap();
    QCOMPARE(after.value("id"), before.value("id"));
    QCOMPARE(after.value("firstName"), before.value("firstName"));
    after.insert("lists", QStringList{"Saved"});
    QVERIFY(save(migrated, after).value("ok").toBool());
    QCOMPARE(list(migrated).value("lists").toList().size(), 1);
  }
  void conflictsTrashAndRestore() {
    QTemporaryDir dir;
    ContactStore s(dir.path()), other(dir.path());
    auto a = save(s, {{"firstName", "One"}}).value("card").toMap();
    auto b = perform(other, "get", a).value("card").toMap();
    QCOMPARE(a, b);
    b.insert("firstName", "Two");
    b = save(other, b).value("card").toMap();
    QCOMPARE(b.value("revision").toInt(), 2);
    QVERIFY(!save(s, a).value("ok").toBool());
    QVERIFY(!perform(s, "trash", a).value("ok").toBool());
    auto removed = perform(s, "trash", b).value("card").toMap();
    QVERIFY(removed.value("deleted").toBool());
    QVERIFY(!save(s, removed).value("ok").toBool());
    QVERIFY(!perform(s, "restore", b).value("ok").toBool());
    QCOMPARE(list(s).value("total").toInt(), 0);
    QCOMPARE(list(other, "", "trash").value("total").toInt(), 1);
    ContactStore reopened(dir.path());
    auto restored = perform(reopened, "restore", removed).value("card").toMap();
    QCOMPARE(restored.value("displayName").toString(), QStringLiteral("Two"));
    QCOMPARE(restored.value("revision").toInt(), 4);
    QVERIFY(!perform(s, "restore", removed).value("ok").toBool());
    QCOMPARE(list(s).value("total").toInt(), 1);
  }
  void boundedInputsAndPages() {
    QTemporaryDir dir;
    ContactStore s(dir.path());
    for (auto bad : QList<QVariantMap>{
             {},
             {{"notes", "nothing else"}},
             {{"firstName", "x"}, {"favorite", "false"}},
             {{"firstName", QString(257, 'z')}},
             {{"firstName", "x"}, {"phones", true}},
             {{"firstName", "x"},
              {"emails", QVariantList{channel("a", "not a mailbox")}}},
             {{"phones", QVariantList{channel("a", "no number")}}},
             {{"firstName", "x"}, {"revision", 1.5}},
             {{"firstName", "x"}, {"id", "bad"}},
             {{"firstName", "x"}, {"unrecognized", true}}})
      QVERIFY(!save(s, bad).value("ok").toBool());
    for (const auto *name : {"Y", "A", "C", "T"})
      QVERIFY(save(s, {{"firstName", name}}).value("ok").toBool());
    const auto page = list(s, "", "all", 1, 2);
    QCOMPARE(page.value("total").toInt(), 4);
    const auto entries = page.value("items").toList();
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries.first().toMap().value("firstName").toString(),
             QStringLiteral("C"));
    QCOMPARE(entries.last().toMap().value("firstName").toString(),
             QStringLiteral("T"));
    QVERIFY(!list(s, "", "all", -1).value("ok").toBool());
    QVERIFY(!list(s, "", "all", 0, 101).value("ok").toBool());
    QVERIFY(!list(s, "", "other").value("ok").toBool());
    QCOMPARE(list(s, "", "all", 4).value("items").toList().size(), 0);
    QVERIFY(save(s, {{"emails",
                      QVariantList{channel("Home", "solo@example.test")}}})
                .value("ok")
                .toBool());
  }
  void byteLimitedPages() {
    QTemporaryDir dir;
    ContactStore s(dir.path());
    const QString notes(8192, QChar(0x754c));
    for (int i = 0; i < 30; ++i)
      QVERIFY(save(s, {{"firstName", "Identical"}, {"notes", notes}})
                  .value("ok")
                  .toBool());
    const auto first = list(s).value("items").toList();
    QVERIFY(!first.isEmpty() && first.size() < 30);
    const auto second =
        list(s, "", "all", first.size()).value("items").toList();
    QCOMPARE(first.size() + second.size(), 30);
    QSet<QString> ids;
    for (const auto &row : first + second) {
      const auto card = row.toMap();
      QCOMPARE(card.value("notes").toString(), notes);
      ids.insert(card.value("id").toString());
    }
    QCOMPARE(ids.size(), 30);
  }
  void unsafeStorageAndFutureSchema() {
    QTemporaryDir dir;
    const auto root = dir.filePath("data");
    ContactStore s(root);
    QVERIFY(QFile::link(dir.path(), root));
    QVERIFY(!list(s).value("ok").toBool());
    QVERIFY(QFile::remove(root));
    QVERIFY(::mkdir(QFile::encodeName(root).constData(), 0700) == 0);
    const auto dbPath = root + "/contacts.sqlite";
    QVERIFY(QFile::link(dir.path(), dbPath));
    QVERIFY(!list(s).value("ok").toBool());
    QVERIFY(QFile::remove(dbPath));
    sqlite3 *db = nullptr;
    QCOMPARE(sqlite3_open(QFile::encodeName(dbPath).constData(), &db),
             SQLITE_OK);
    QCOMPARE(::chmod(QFile::encodeName(dbPath).constData(), 0600), 0);
    QCOMPARE(
        sqlite3_exec(db, "PRAGMA user_version=999", nullptr, nullptr, nullptr),
        SQLITE_OK);
    QCOMPARE(sqlite3_close(db), SQLITE_OK);
    QVERIFY(!save(s, {{"firstName", "x"}}).value("ok").toBool());
  }
  void reviewAndRestore() {
    QTemporaryDir dir;
    ContactStore s(dir.path());
    const auto a = save(s, {{"firstName", "Tess"},
                            {"privateNote", "Local secret"},
                            {"favorite", true},
                            {"lists", QStringList{"Team"}}})
                       .value("card")
                       .toMap();
    const auto b = save(s, {{"firstName", "Theresa"}}).value("card").toMap();
    const auto c = save(s, {{"firstName", "Cam"}}).value("card").toMap();
    QVERIFY(perform(s, "trash", c).value("ok").toBool());
    QVERIFY(s.request({{"action", "myCard"}, {"id", a.value("id")}})
                .value("ok")
                .toBool());
    QVERIFY(s.request({{"action", "link"},
                       {"id", a.value("id")},
                       {"otherId", b.value("id")}})
                .value("ok")
                .toBool());
    QVERIFY(s.request({{"action", "saveSmartList"},
                       {"name", "Test"},
                       {"query", "Theresa"}})
                .value("ok")
                .toBool());
    const auto backup =
        s.request({{"action", "backup"}}).value("backup").toMap();
    QCOMPARE(backup.value("cards").toList().size(), 3);
    QCOMPARE(backup.value("links").toList().size(), 1);
    QCOMPARE(backup.value("myCardId"), a.value("id"));
    QVERIFY(save(s, {{"firstName", "Extra"}}).value("ok").toBool());
    QVERIFY(s.request({{"action", "myCard"}, {"id", ""}}).value("ok").toBool());
    QVERIFY(s.request({{"action", "unlink"},
                       {"id", a.value("id")},
                       {"otherId", b.value("id")}})
                .value("ok")
                .toBool());
    auto preview =
        s.request({{"action", "previewRestore"}, {"backup", backup}});
    QVERIFY2(preview.value("ok").toBool(),
             qPrintable(preview.value("error").toString()));
    QCOMPARE(preview.value("total").toInt(), 3);
    QCOMPARE(list(s).value("total").toInt(), 3);
    QVariantMap confirm{{"action", "restoreBackup"},
                        {"backup", backup},
                        {"token", preview.value("token")}};
    auto restored = s.request(confirm);
    QVERIFY2(restored.value("ok").toBool(),
             qPrintable(restored.value("error").toString()));
    QVERIFY(!s.request(confirm).value("ok").toBool());
    ContactStore reopened(dir.path());
    const auto page = list(reopened);
    QCOMPARE(page.value("total").toInt(), 2);
    QCOMPARE(page.value("smartLists"), backup.value("smartLists"));
    QCOMPARE(page.value("myCardId"), a.value("id"));
    QCOMPARE(page.value("lists").toList(), QVariantList{"Team"});
    QCOMPARE(list(reopened, "", "trash").value("total").toInt(), 1);
    const auto personal =
        list(reopened, "", "me").value("items").toList().value(0).toMap();
    QCOMPARE(personal.value("privateNote"), a.value("privateNote"));
    QCOMPARE(personal.value("linkedIds").toList(), QVariantList{b.value("id")});
    QVERIFY(!save(s, a).value("ok").toBool());
  }

  void rejectStaleOrInvalidRestore() {
    QTemporaryDir dir;
    ContactStore s(dir.path()), peer(dir.path());
    const auto a = save(s, {{"firstName", "A"}}).value("card").toMap();
    const auto backup =
        s.request({{"action", "backup"}}).value("backup").toMap();
    const auto review = [&](const QVariantMap &data) {
      return s.request({{"action", "previewRestore"}, {"backup", data}});
    };
    const auto restore = [&](const QVariantMap &data, const QVariant &token) {
      return s.request(
          {{"action", "restoreBackup"}, {"backup", data}, {"token", token}});
    };
    const auto token = review(backup).value("token");
    QVERIFY(token.isValid());
    QVERIFY(save(peer, {{"firstName", "B"}}).value("ok").toBool());
    QVERIFY(!restore(backup, token).value("ok").toBool());
    auto different = backup;
    different.insert("myCardId", a.value("id"));
    QVERIFY(!restore(different, review(backup).value("token"))
                 .value("ok")
                 .toBool());
    different.insert("myCardId", "missing");
    QVERIFY(!review(different).value("ok").toBool());
    different = backup;
    different.insert("links",
                     QVariantList{QVariantList{a.value("id"), a.value("id")}});
    QVERIFY(!review(different).value("ok").toBool());
    different = backup;
    auto rows = backup.value("cards").toList();
    auto partial = rows.first().toMap();
    partial.remove("emails");
    different.insert("cards", QVariantList{partial});
    QVERIFY(!review(different).value("ok").toBool());
    rows.append(rows.first());
    different.insert("cards", rows);
    QVERIFY(!review(different).value("ok").toBool());
    QVERIFY(!review({}).value("ok").toBool());
    QCOMPARE(list(s).value("total").toInt(), 2);
  }

  void failureAfterReplacementBeginsRollsBack() {
    QTemporaryDir dir;
    ContactStore s(dir.path());
    QVERIFY(save(s, {{"firstName", "Backup"}}).value("ok").toBool());
    const auto data = s.request({{"action", "backup"}}).value("backup");
    QVERIFY(save(s, {{"firstName", "Current"}}).value("ok").toBool());
    sqlite3 *db = nullptr;
    QCOMPARE(sqlite3_open(
                 QFile::encodeName(dir.filePath("contacts.sqlite")).constData(),
                 &db),
             SQLITE_OK);
    QCOMPARE(sqlite3_exec(db,
                          "CREATE TRIGGER reject_insert BEFORE INSERT ON cards "
                          "BEGIN SELECT RAISE(ABORT,'failed write'); END;",
                          nullptr, nullptr, nullptr),
             SQLITE_OK);
    QCOMPARE(sqlite3_close(db), SQLITE_OK);
    const auto review =
        s.request({{"action", "previewRestore"}, {"backup", data}});
    QVERIFY(review.value("ok").toBool());
    QVERIFY(!s.request({{"action", "restoreBackup"},
                        {"token", review.value("token")},
                        {"backup", data}})
                 .value("ok")
                 .toBool());
    QCOMPARE(list(s).value("total").toInt(), 2);
    QCOMPARE(list(s, "Current").value("total").toInt(), 1);
  }

  void importReview() {
    QTemporaryDir dir;
    ContactStore s(dir.path());
    const auto original =
        save(s,
             {{"firstName", "A"},
              {"emails", QVariantList{channel("Work", "test@example.test")}}})
            .value("card")
            .toMap();
    const QVariantMap first{
        {"firstName", "Alicia"},
        {"emails", QVariantList{channel("Home", "TEST@example.test")}}};
    const QVariantMap second{
        {"firstName", "Bert"},
        {"phones", QVariantList{channel("Work", "123-456-7890")}},
        {"id", original.value("id")},
        {"privateNote", "hidden"},
        {"favorite", true},
        {"lists", QStringList{"Hidden"}},
        {"deleted", true}};
    const QVariantMap third{
        {"firstName", "B."},
        {"phones", QVariantList{channel("Desk", "(123) 456 7890")}}};
    const QVariantList cards{first, second, third};
    const QVariantMap request{{"action", "previewImport"}, {"cards", cards}};
    const auto review = s.request(request);
    QVERIFY(review.value("ok").toBool());
    QCOMPARE(review.value("duplicates").toList(),
             QVariantList({true, false, true}));
    QCOMPARE(list(s).value("total").toInt(), 1);
    QVariantMap confirm{{"action", "import"},
                        {"cards", cards},
                        {"token", review.value("token")},
                        {"skipDuplicates", true}};
    QCOMPARE(s.request(confirm).value("imported").toInt(), 1);
    QVERIFY(!s.request(confirm).value("ok").toBool());
    QCOMPARE(list(s).value("total").toInt(), 2);
    const auto added = list(s, "Bert").value("items").toList().value(0).toMap();
    QVERIFY(!added.isEmpty());
    QVERIFY(!added.contains("privateNote"));
    QVERIFY(!added.value("favorite").toBool());
    QVERIFY(added.value("lists").toList().isEmpty());
    QVERIFY(added.value("id") != original.value("id"));
    QCOMPARE(perform(s, "get", original).value("card").toMap(), original);
    confirm.insert("skipDuplicates", false);
    confirm.insert("token", s.request(request).value("token"));
    QCOMPARE(s.request(confirm).value("imported").toInt(), 3);
    QCOMPARE(list(s).value("total").toInt(), 5);
    confirm.insert("token", s.request(request).value("token"));
    QVERIFY(save(s, {{"firstName", "E"}}).value("ok").toBool());
    QVERIFY(!s.request(confirm).value("ok").toBool());
    confirm.insert("token", s.request(request).value("token"));
    confirm.insert("cards", QVariantList{second});
    QVERIFY(!s.request(confirm).value("ok").toBool());
    QVERIFY(!s.request({{"action", "previewImport"},
                        {"cards", QVariantList{first, QVariantMap{}}}})
                 .value("ok")
                 .toBool());
    QVERIFY(!s.request({{"action", "previewImport"},
                        {"cards", QVariantList(501, first)}})
                 .value("ok")
                 .toBool());
    QCOMPARE(list(s).value("total").toInt(), 6);
  }
  void profileBoundSuggestions() {
    QTemporaryDir dir;
    ContactStore s(dir.path());
    const QString profile(64, 'a'), other(64, 'b');
    const auto grant = QVariantMap{{"action", "shareEmail"},
                                   {"profile", profile},
                                   {"label", "Work"},
                                   {"allowed", true}};
    const auto grants = QVariantMap{{"action", "emailGrants"}};
    auto first =
        save(s, {{"firstName", "Avery, Jr."},
                 {"notes", "Hidden"},
                 {"privateNote", "Private"},
                 {"phones", QVariantList{channel("home", "123456789")}},
                 {"addresses", QVariantList{channel("work", "Not visible")}},
                 {"emails",
                  QVariantList{channel("work", "user@example.test"),
                               channel("alias", "user+test@example.test")}}})
            .value("card")
            .toMap();
    auto second =
        save(s, {{"firstName", "Person"},
                 {"emails", QVariantList{channel("a", "USER@example.test")}}})
            .value("card")
            .toMap();
    QVERIFY(s.request({{"action", "link"},
                       {"id", first.value("id")},
                       {"otherId", second.value("id")}})
                .value("ok")
                .toBool());
    QVERIFY(!s.emailSuggestions("unbound", false).value("ok").toBool());
    QVERIFY(!s.emailSuggestions(profile, false).value("granted").toBool());
    QVERIFY(s.request(grant).value("ok").toBool());
    QCOMPARE(s.request(grants).value("grants").toList().size(), 1);
    ContactStore reopened(dir.path());
    const auto projection = reopened.emailSuggestions(profile, false);
    QCOMPARE(projection.size(), 3);
    QVERIFY(projection.value("granted").toBool());
    QCOMPARE(projection.value("candidates").toStringList(),
             QStringList({"\"Avery, Jr.\" <user@example.test>",
                          "\"Avery, Jr.\" <user+test@example.test>"}));
    QVERIFY(reopened.emailSuggestions(other, false)
                .value("candidates")
                .toStringList()
                .isEmpty());
    QVERIFY(perform(s, "trash", first).value("ok").toBool());
    QCOMPARE(reopened.emailSuggestions(profile, false)
                 .value("candidates")
                 .toStringList(),
             QStringList{"Person <USER@example.test>"});
    QVERIFY(!s.emailSuggestions(profile, true).value("granted").toBool());
    QVERIFY(reopened.request(grants).value("grants").toList().isEmpty());
    QVERIFY(
        !reopened.emailSuggestions(profile, false).value("granted").toBool());
    QVERIFY(s.request(grant).value("ok").toBool());
    const auto backup = s.request({{"action", "backup"}}).value("backup");
    QVERIFY(!backup.toMap().contains("grants"));
    const auto token =
        s.request({{"action", "previewRestore"}, {"backup", backup}})
            .value("token");
    QVERIFY(s.request({{"action", "restoreBackup"},
                       {"backup", backup},
                       {"token", token}})
                .value("ok")
                .toBool());
    QVERIFY(reopened.request(grants).value("grants").toList().isEmpty());
  }

  void mixedPagesAndRevocation() {
    QTemporaryDir dir;
    ContactStore store(dir.path());
    const QString profile(64, 'a');
    QVERIFY(store
                .request({{"action", "shareEmail"},
                          {"profile", profile},
                          {"label", "Test"},
                          {"allowed", true}})
                .value("ok")
                .toBool());
    for (const auto *name : {"Ada", "Cora"})
      QVERIFY(save(store, {{"firstName", name}}).value("ok").toBool());
    sqlite3 *db = nullptr;
    QCOMPARE(sqlite3_open(
                 QFile::encodeName(dir.filePath("contacts.sqlite")).constData(),
                 &db),
             SQLITE_OK);
    const auto close = qScopeGuard([&] { sqlite3_close(db); });
    QCOMPARE(sqlite3_exec(db, R"SQL(
      INSERT INTO books VALUES('team','{"label":"Work","accountLabel":"Shared"}',1);
      INSERT INTO book_preferences VALUES(1,'team','Work');
      INSERT INTO book_grants SELECT profile,'team',label FROM email_grants;
      INSERT INTO records VALUES(
        'ceb5ad31-ee1f-4234-a033-92775787d2bd','team','remote','{}',
        '{"id":"ceb5ad31-ee1f-4234-a033-92775787d2bd","displayName":"Ben","revision":1,"deleted":false,"emails":[{"label":"Work","value":"ben@example.test"}]}',
        'ben','ben',0,0,0);
      CREATE TRIGGER deny_revoke BEFORE DELETE ON email_grants
      BEGIN SELECT RAISE(ABORT,'failed write'); END;
    )SQL",
                          nullptr, nullptr, nullptr),
             SQLITE_OK);
    store.setOnlineReady(true);
    const auto page = [&](int offset, const QString &query = {}) {
      return store
          .request({{"action", "list"},
                    {"unified", true},
                    {"offset", offset},
                    {"limit", 1},
                    {"query", query}})
          .value("items")
          .toList()
          .value(0)
          .toMap();
    };
    QCOMPARE(page(0).value("displayName"), "Ada");
    const auto remote = page(1);
    QCOMPARE(remote.value("displayName"), "Ben");
    QCOMPARE(remote.value("bookKey"), "team");
    QCOMPARE(remote.value("bookLabel"), "Work");
    QCOMPARE(remote.value("accountLabel"), "Shared");
    QCOMPARE(page(2).value("displayName"), "Cora");
    QVERIFY(page(3).isEmpty());
    QCOMPARE(page(0, "ben"), remote);
    QVERIFY(!store.emailSuggestions(profile, true).value("ok").toBool());
    QCOMPARE(store.emailSuggestions(profile, false)
                 .value("candidates")
                 .toStringList(),
             QStringList{"Ben <ben@example.test>"});
    QCOMPARE(
        sqlite3_exec(db, "DROP TRIGGER deny_revoke", nullptr, nullptr, nullptr),
        SQLITE_OK);
    QVERIFY(store.emailSuggestions(profile, true).value("ok").toBool());
    QVERIFY(!store.emailSuggestions(profile, false).value("granted").toBool());
    store.setOnlineReady(false);
    QCOMPARE(page(1).value("displayName"), "Cora");
    QVERIFY(page(0, "ben").isEmpty());
    const auto data = store.request({{"action", "backup"}}).value("backup");
    QCOMPARE(data.toMap().value("cards").toList().size(), 2);
    const auto review =
        store.request({{"action", "previewRestore"}, {"backup", data}});
    QVERIFY(store
                .request({{"action", "restoreBackup"},
                          {"backup", data},
                          {"token", review.value("token")}})
                .value("ok")
                .toBool());
    store.setOnlineReady(true);
    QCOMPARE(page(1), remote);
    Statement preserved(db, "SELECT default_key,default_label FROM book_preferences");
    QCOMPARE(preserved.step(), SQLITE_ROW);
    QCOMPARE(preserved.text(0), "team");
    QCOMPARE(preserved.text(1), "Work");
  }

  void simultaneousEditors() {
    QTemporaryDir dir;
    constexpr int count = 8;
    QVariantMap original;
    {
      ContactStore store(dir.path());
      original = save(store, {{"firstName", "One"}, {"notes", "Original"}})
                     .value("card")
                     .toMap();
    }
    QCOMPARE(original.value("revision").toInt(), 1);
    const auto path = dir.path();
    std::barrier ready(count);
    std::array<QVariantMap, count> replies;
    std::array<std::thread, count> editors;
    for (int i = 0; i < count; ++i) {
      editors[i] = std::thread([&, i] {
        ContactStore store(path);
        auto edit = perform(store, "get", original).value("card").toMap();
        ready.arrive_and_wait();
        if (edit.isEmpty())
          return;
        edit.insert("firstName", QString::number(i));
        replies[i] = save(store, edit);
      });
    }
    for (auto &editor : editors)
      editor.join();
    int successes = 0;
    QVariantMap winner;
    for (const auto &reply : replies) {
      if (reply.value("ok").toBool()) {
        winner = reply.value("card").toMap();
        ++successes;
      } else {
        QVERIFY(reply.value("error").toString().contains("changed"));
      }
    }
    QCOMPARE(successes, 1);
    QCOMPARE(winner.value("revision").toInt(), 2);
    ContactStore reopened(path);
    QCOMPARE(perform(reopened, "get", winner).value("card").toMap(), winner);
    QVERIFY(!save(reopened, original).value("ok").toBool());
    QCOMPARE(list(reopened).value("total").toInt(), 1);
  }

  void diskFullRecovery() {
    QTemporaryDir dir;
    QVariantMap original;
    {
      ContactStore store(dir.path());
      original = save(store, {{"firstName", "Before"},
                              {"lists", QStringList{"Saved"}}})
                     .value("card")
                     .toMap();
    }
    QVERIFY(!original.isEmpty());
    auto edited = original;
    edited["firstName"] = "After";
    edited["lists"] = QStringList{"Changed"};
    edited["notes"] = QString(8192, QChar(0x754c));
    edited["privateNote"] = QString(8192, QChar(0x754c));
    const auto child = ::fork();
    QVERIFY(child >= 0);
    if (!child) {
      // Constrain only this child's SQLite connection. Setting max_page_count
      // below the current size clamps it to the current size, so the large
      // edit must fail with SQLITE_FULL without filling the host filesystem.
      const auto limit =
          +[](sqlite3 *db, char **, const sqlite3_api_routines *) {
            return sqlite3_exec(db, "PRAGMA max_page_count=1", nullptr, nullptr,
                                nullptr);
          };
      if (sqlite3_auto_extension(reinterpret_cast<void (*)()>(limit)) !=
          SQLITE_OK)
        ::_exit(1);
      ContactStore store(dir.path());
      if (perform(store, "get", original).value("card").toMap() != original)
        ::_exit(2);
      if (save(store, edited).value("ok").toBool())
        ::_exit(3);
      if (perform(store, "get", original).value("card").toMap() != original)
        ::_exit(4);
      ::_exit(0);
    }
    int status;
    QCOMPARE(::waitpid(child, &status, 0), child);
    QVERIFY(WIFEXITED(status));
    QCOMPARE(WEXITSTATUS(status), 0);
    ContactStore reopened(dir.path());
    QCOMPARE(perform(reopened, "get", original).value("card").toMap(),
             original);
    QCOMPARE(list(reopened).value("lists").toStringList(),
             QStringList{"Saved"});
    const auto saved = save(reopened, edited);
    QVERIFY2(saved.value("ok").toBool(),
             qPrintable(saved.value("error").toString()));
    QCOMPARE(saved.value("card").toMap().value("revision").toInt(), 2);
    QCOMPARE(list(reopened).value("lists").toStringList(),
             QStringList{"Changed"});
  }

  void interruptedWriteRecovery() {
    QTemporaryDir dir;
    QVariantMap contact;
    {
      ContactStore s(dir.path());
      contact = save(s, {{"firstName", "One"}}).value("card").toMap();
      QVERIFY(!contact.isEmpty());
    }
    const auto path = QFile::encodeName(dir.filePath("contacts.sqlite"));
    const auto pid = ::fork();
    QVERIFY(pid >= 0);
    if (!pid) {
      sqlite3 *db = nullptr;
      const bool changed =
          sqlite3_open(path.constData(), &db) == SQLITE_OK &&
          sqlite3_exec(db, "BEGIN IMMEDIATE; DELETE FROM cards", nullptr,
                       nullptr, nullptr) == SQLITE_OK;
      ::_exit(changed ? 0 : 1);
    }
    int status;
    QCOMPARE(::waitpid(pid, &status, 0), pid);
    QVERIFY(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    ContactStore s(dir.path());
    QCOMPARE(perform(s, "get", contact).value("card").toMap(), contact);
  }
};
QTEST_GUILESS_MAIN(ContactStoreTest)
#include "contact_store_test.moc"
