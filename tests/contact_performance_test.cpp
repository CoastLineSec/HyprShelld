#include "contactsd/contact_store.h"
#include "contactsd/protocol.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <sqlite3.h>
#include <sys/resource.h>

using namespace HyprShelld::Contacts;

namespace {
constexpr int count = 100000;
const QString profile(64, 'a');
using Map = QVariantMap;
using List = QVariantList;

// Create actual normalized cards. One transaction and prepared inserts keep
// fixture creation separate from the cost of reading a large address book.
bool seed(const QString &dir) {
  {
    ContactStore store(dir);
    if (!store
             .request({{"action", "shareEmail"},
                       {"profile", profile},
                       {"allowed", true},
                       {"label", "Work"}})
             .value("ok")
             .toBool())
      return false;
  }
  sqlite3 *db = nullptr;
  const auto close = qScopeGuard([&] { sqlite3_close(db); });
  const auto path = QFile::encodeName(dir + "/contacts.sqlite");
  if (sqlite3_open_v2(path.constData(), &db, SQLITE_OPEN_READWRITE, nullptr) ||
      sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr))
    return false;
  sqlite3_stmt *insert = nullptr;
  const auto finish = qScopeGuard([&] { sqlite3_finalize(insert); });
  if (sqlite3_prepare_v2(db,
                         "INSERT INTO cards(id,revision,deleted,favorite,"
                         "sort_key,search_key,card) VALUES(?1,1,0,?2,?3,?4,?5)",
                         -1, &insert, nullptr))
    return false;
  const auto bind = [&](int index, const QByteArray &bytes) {
    return sqlite3_bind_text(insert, index, bytes.constData(), bytes.size(),
                             SQLITE_TRANSIENT) == SQLITE_OK;
  };
  for (int i = 0; i < count; ++i) {
    // Shuffle insertions to exercise the sort index.
    const int n = (i * 7919) % count;
    const auto serial = QStringLiteral("%1").arg(n, 5, 10, QChar('0'));
    const auto address = "contact" + serial + "@example.test";
    const Map fields{
        {"firstName", n % 2 ? "Alex" : "José"},
        {"lastName", "Sample " + serial},
        {"organization", n % 10 ? "North Studio" : "Lake Press"},
        {"emails", List{Map{{"label", "Work"}, {"value", address}}}},
        {"phones",
         List{Map{{"label", "Mobile"}, {"value", "+1 555 01" + serial}}}},
        {"addresses",
         List{Map{{"label", "Work"}, {"value", serial + " Sample Lane"}}}},
        {"notes", "Private text excluded from search"}};
    QString search;
    auto card = ContactStore::onlineFields(fields, &search);
    if (card.isEmpty())
      return false;
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    card["id"] = id;
    card["revision"] = 1;
    card["deleted"] = false;
    card["favorite"] = n % 20 == 0;
    card["lists"] = n % 5 == 0 ? List{"Team"} : List{};
    if (!bind(1, id.toUtf8()) || sqlite3_bind_int(insert, 2, n % 20 == 0) ||
        !bind(3, ContactStore::searchKey(card.value("displayName").toString())
                     .toUtf8()) ||
        !bind(4, search.toUtf8()) || !bind(5, encode(card)) ||
        sqlite3_step(insert) != SQLITE_DONE || sqlite3_reset(insert))
      return false;
  }
  return sqlite3_exec(db,
                      "INSERT INTO memberships SELECT id,'team','Team' "
                      "FROM cards WHERE json_array_length(card,'$.lists')>0;"
                      "COMMIT",
                      nullptr, nullptr, nullptr) == SQLITE_OK;
}

long peakKiB() {
  struct rusage usage{};
  return ::getrusage(RUSAGE_SELF, &usage) == 0 ? usage.ru_maxrss : -1;
}
} // namespace

class ContactPerformanceTest final : public QObject {
  Q_OBJECT
private slots:
  void largeBook() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QProcess writer;
    writer.setWorkingDirectory(dir.path());
    writer.start(QCoreApplication::applicationFilePath(), {"--seed"});
    QVERIFY(writer.waitForFinished(120000));
    QCOMPARE(writer.exitStatus(), QProcess::NormalExit);
    QCOMPARE(writer.exitCode(), 0);
    const auto bytes = QFileInfo(dir.filePath("contacts.sqlite")).size();
    qInfo() << count << "cards, SQLite bytes" << bytes;

    QElapsedTimer timer;
    timer.start();
    ContactStore store(dir.path());
    store.setOnlineReady(true);
    const auto page = [&](const QString &query, int expected, int offset = 0) {
      const auto result = store.request({{"action", "list"},
                                         {"unified", true},
                                         {"query", query},
                                         {"offset", offset}});
      const auto elapsed = timer.elapsed();
      QVERIFY2(result.value("ok").toBool(),
               qPrintable(result.value("error").toString()));
      QCOMPARE(result.value("total").toInt(), expected);
      QCOMPARE(result.value("items").toList().size(),
               qMin(100, expected - offset));
      QCOMPARE(result.value("lists").toStringList(), QStringList{"Team"});
      qInfo() << "page" << query << "offset" << offset << "ms" << elapsed;
    };
    page({}, count);
    timer.restart();
    page({}, count, count - 100);
    timer.restart();
    page("lake press", count / 10);
    timer.restart();
    page("contact92351@example.test", 1);
    timer.restart();
    page("15550192351", 1);
    timer.restart();
    page("private text", 0);
    timer.restart();
    const auto result = store.emailSuggestions(profile, false);
    const auto elapsed = timer.elapsed();
    QCOMPARE(result.value("candidates").toStringList().size(),
             maximumEmailCandidates);
    qInfo() << "Email suggestions ms" << elapsed << "peak KiB" << peakKiB();
    timer.restart();
    const auto backup = store.request({{"action", "backup"}});
    QVERIFY(!backup.value("ok").toBool());
    QVERIFY(!backup.contains("backup"));
    QVERIFY(backup.value("error").toString().contains("16 MiB"));
    qInfo() << "oversize backup rejection ms" << timer.elapsed() << "peak KiB"
            << peakKiB();
  }
};

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  if (argc == 2 && QByteArray(argv[1]) == "--seed") {
    if (!QDir::current().isEmpty())
      return 1;
    return seed(QDir::currentPath()) ? 0 : 1;
  }
  ContactPerformanceTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "contact_performance_test.moc"
