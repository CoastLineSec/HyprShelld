#include "contactsd/contact_store.h"

#include <QDir>
#include <QFile>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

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
