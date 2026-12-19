#include "emaild/email_storage.h"

#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <sqlite3.h>

#include <algorithm>
#include <memory>

using namespace HyprShelld::Emaild;

namespace {

constexpr quint64 messageCount = 50'000;
constexpr quint64 cachedCount = 128;
constexpr qsizetype pageSize = 100;

QString id() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

qint64 received(quint64 uid) {
  return 1'700'000'000'000LL + static_cast<qint64>(uid) * 60'000;
}

// Populate the large, uncached tail in one transaction. Reopening the store
// for hundreds of sync windows would measure ingestion rather than search.
void addHeaders(const QString &path) {
  sqlite3 *db = nullptr;
  const int opened = sqlite3_open_v2(QFile::encodeName(path).constData(), &db,
                                     SQLITE_OPEN_READWRITE, nullptr);
  const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> close(db, sqlite3_close);
  QCOMPARE(opened, SQLITE_OK);
  constexpr auto sql = R"SQL(
PRAGMA foreign_keys=ON;
BEGIN;
WITH RECURSIVE series(n) AS (
  SELECT max(imap_uid)+1 FROM messages
  UNION ALL SELECT n+1 FROM series WHERE n<(SELECT sum(message_count) FROM folders)
)
INSERT INTO messages(message_id,provider_id,folder_id,thread_id,rfc_message_id,
                     sender,recipients,subject,received_utc_ms,flags,binding_generation,
                     imap_uid,internal_date_utc_ms,rfc_size,native_id)
SELECT substr(folder_id,1,24)||printf('%012x',n), provider_id, folder_id,
       'thread-'||((n-1)/2), '<notice-'||n||'@example.test>', sender, recipients,
       'Status update '||n||CASE WHEN n%10000=1000 THEN ' · Reykjavík' ELSE '' END,
       internal_date_utc_ms+(n-1)*60000, flags, binding_generation,
       n, internal_date_utc_ms+(n-1)*60000, rfc_size,
       CASE WHEN native_id='' THEN '' ELSE 'email-'||n END
FROM series CROSS JOIN (SELECT * FROM messages WHERE imap_uid=1 LIMIT 1);
UPDATE messages SET folder_id=(SELECT folder_id FROM folders WHERE special_use='archive')
WHERE imap_uid>(SELECT message_count FROM folders WHERE special_use='inbox');
INSERT INTO message_reply_headers(message_id,recipients_to,recipients_cc,reply_to,thread_refs)
SELECT message_id,recipients,'[]','[]',
       CASE WHEN imap_uid%2=0 THEN json_array('<notice-'||(imap_uid-1)||'@example.test>')
            ELSE '[]' END FROM messages;
COMMIT;
)SQL";
  QVERIFY2(sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK, sqlite3_errmsg(db));
  QCOMPARE(sqlite3_changes(db), int(messageCount));
}

void seed(EmailStorage &store, const ProfileScope &scope, bool native) {
  const EmailProfileBinding binding{
      .profileId = scope.profileId,
      .accountId = id(),
      .serviceConnectionId = id(),
      .providerId = QStringLiteral("fixture"),
      .displayName = QStringLiteral("Operations"),
      .adapterKind = native ? QStringLiteral("fastmail-jmap-mail") : QStringLiteral("imap-smtp"),
      .bindingReceipt = scope.bindingReceipt,
      .bindingGeneration = scope.generation,
      .activationState = QStringLiteral("active"),
      .backgroundEnabled = true};
  QVERIFY(store.reconcileProfile(binding).ok());
  const ImapFolderInventoryEntry inbox{
      .folderId = id(), .serverIdentity = QStringLiteral("INBOX"),
      .delimiter = QStringLiteral("/"), .subscribed = true, .specialUse = QStringLiteral("inbox"),
      .uidValidity = 41, .uidNext = messageCount + 1, .totalMessages = messageCount / 2};
  auto archive = inbox;
  archive.folderId = id();
  archive.serverIdentity = QStringLiteral("Archive");
  archive.specialUse = QStringLiteral("archive");
  ImapEnvelopeBatch batch{.folderId = inbox.folderId, .uidValidity = inbox.uidValidity,
                          .uidNext = inbox.uidNext, .firstUid = 1, .endUid = cachedCount + 1};
  for (quint64 uid = 1; uid <= cachedCount; ++uid) {
    batch.messages.append(ImapMessageEnvelope{
        .messageId = id(), .uid = uid, .internalDateUtcMs = received(uid),
        .rfcSize = 16384, .rfcMessageId = QStringLiteral("<notice-%1@example.test>").arg(uid),
        .sender = QStringLiteral("Dispatch <dispatch@example.test>"),
        .recipients = {QStringLiteral("operations@example.test")},
        .subject = QStringLiteral("Status update %1").arg(uid),
        .systemFlags = (uid % 3 ? imapMessageFlagSeen : 0) |
                       (uid % 4 ? 0 : imapMessageFlagFlagged),
        .nativeId = native ? QStringLiteral("email-%1").arg(uid) : QString{}});
  }
  const auto synced = store.applyImapSync(scope.profileId, scope.bindingReceipt, scope.generation,
                                          {inbox, archive}, batch);
  QVERIFY2(synced.ok(), qPrintable(synced.detail));
  const auto text = QStringLiteral("Inspection completed. Next shift at noon.\n").repeated(200);
  for (const auto &row : batch.messages) {
    const MessageSource source{row.messageId, inbox.folderId, inbox.serverIdentity, inbox.uidValidity,
                               row.uid, row.rfcSize, row.nativeId};
    QList<ReceivedPart> parts;
    if (row.uid % 10 == 0)
      parts.append(receivedPart(u"1", u"Plan.pdf", u"application/pdf", 1024));
    const auto body = row.uid == 1 ? text + QStringLiteral("Blueprint approved.") : text;
    const auto cached = store.cacheMessageText(scope, source, body, {}, parts);
    QVERIFY2(cached.ok(), qPrintable(cached.detail));
  }
  addHeaders(store.rootPath() + QStringLiteral("/profiles/%1/mail.sqlite").arg(scope.profileId));
}

} // namespace

class EmaildSearchPerformanceTest final : public QObject {
  Q_OBJECT

  QTemporaryDir temporary;
  EmailStorage store{temporary.filePath(QStringLiteral("emaild"))};
  const QList<ProfileScope> scopes{{id(), id(), 1}, {id(), id(), 1}};

  template <typename Run> void measure(const char *name, Run run) {
    QVector<qint64> samples;
    for (int iteration = 0; iteration < 5; ++iteration) {
      QElapsedTimer timer;
      timer.start();
      for (const auto &scope : scopes) {
        run(scope);
        if (QTest::currentTestFailed())
          return;
      }
      samples.append(timer.nsecsElapsed() / 1000);
    }
    std::sort(samples.begin(), samples.end());
    qInfo("operation=%s profiles=2 samples=5 median_us=%lld max_us=%lld",
          name, samples.at(2), samples.last());
  }

private slots:
  void initTestCase() {
    QVERIFY(temporary.isValid());
    QVERIFY(store.open().ok());
    QElapsedTimer timer;
    timer.start();
    seed(store, scopes.first(), false);
    seed(store, scopes.last(), true);
    qInfo("profiles=2 headers=%llu bodies=%llu setup_ms=%lld",
          2 * messageCount, 2 * cachedCount, timer.elapsed());
  }

  void conversationPage() {
    QHash<QString, QStringList> anchors;
    for (const auto &scope : scopes) {
      const auto page = store.searchMessages(scope, {.text = QStringLiteral("status")}, 2 * pageSize);
      QVERIFY(page.ok());
      QCOMPARE(page.hits.size(), 2 * pageSize);
      // Each of these 100 messages has one matching reply outside the selection.
      for (int i = 0; i < page.hits.size(); i += 2)
        anchors[scope.profileId].append(page.hits[i].message.messageId);
    }
    measure("conversation-page", [&](const ProfileScope &scope) {
      const auto page = store.conversations(scope, anchors.value(scope.profileId));
      QVERIFY2(page.ok(), qPrintable(page.detail));
      QCOMPARE(page.groups.size(), pageSize);
      for (const auto &group : page.groups) {
        QCOMPARE(group.messages.size(), 2);
        QVERIFY(!group.truncated);
        QCOMPARE(group.messages.first().uid, group.messages.last().uid + 1);
      }
    });
  }

  void pagedResults() {
    const MessageSearch query{.text = QStringLiteral("status")};
    QHash<QString, ImapMessageEnvelope> cursors;
    measure("first-page", [&](const ProfileScope &scope) {
      const auto page = store.searchMessages(scope, query, pageSize);
      QVERIFY2(page.ok(), qPrintable(page.detail));
      QCOMPARE(page.folders.size(), 2);
      QCOMPARE(page.hits.size(), pageSize);
      QCOMPARE(page.hits.first().message.uid, messageCount);
      QCOMPARE(page.hits.last().message.uid, messageCount - pageSize + 1);
      cursors.insert(scope.profileId, page.hits.last().message);
    });
    measure("next-page", [&](const ProfileScope &scope) {
      const auto cursor = cursors.value(scope.profileId);
      const auto page = store.searchMessages(scope, query, pageSize,
                                             cursor.internalDateUtcMs, cursor.messageId);
      QVERIFY2(page.ok(), qPrintable(page.detail));
      QCOMPARE(page.hits.size(), pageSize);
      for (qsizetype i = 0; i < pageSize; ++i)
        QCOMPARE(page.hits.at(i).message.uid, messageCount - pageSize - i);
    });
  }

  void selectiveFilters() {
    const MessageSearch sparse{.text = QStringLiteral("REYKJAVÍK"), .includeBody = false};
    measure("sparse-header", [&](const ProfileScope &scope) {
      const auto page = store.searchMessages(scope, sparse, pageSize);
      QVERIFY2(page.ok(), qPrintable(page.detail));
      QCOMPARE(page.hits.size(), 5);
      for (int i = 0; i < 5; ++i)
        QCOMPARE(page.hits.at(i).message.uid, quint64(41'000 - 10'000 * i));
    });
    const MessageSearch excluded{.exclude = QStringLiteral("STATUS UPDATE 50000")};
    measure("exclude-phrase", [&](const ProfileScope &scope) {
      const auto page = store.searchMessages(scope, excluded, pageSize);
      QVERIFY2(page.ok(), qPrintable(page.detail));
      QCOMPARE(page.hits.size(), pageSize);
      QCOMPARE(page.hits.first().message.uid, messageCount - 1);
      QCOMPARE(page.hits.last().message.uid, messageCount - pageSize);
      QVERIFY(page.hits.first().snippet.isEmpty());
    });
    const MessageSearch advanced{.sender = QStringLiteral("dispatch"),
                                 .recipient = QStringLiteral("operations"),
                                 .subject = QStringLiteral("status"),
                                 .fromUtcMs = received(30), .untilUtcMs = received(120),
                                 .unread = true, .starred = true, .attachments = true};
    measure("advanced", [&](const ProfileScope &scope) {
      const auto page = store.searchMessages(scope, advanced, pageSize);
      QVERIFY2(page.ok(), qPrintable(page.detail));
      QCOMPARE(page.hits.size(), 1);
      QCOMPARE(page.hits.first().message.uid, quint64(60));
      QVERIFY(page.hits.first().hasAttachments);
    });
  }

  void cachedBodyAndCancellation() {
    const MessageSearch absent{.text = QStringLiteral("unmatched term")};
    measure("cancel", [&](const ProfileScope &scope) {
      int checks = 0;
      const auto page = store.searchMessages(scope, absent, pageSize, 0, {},
                                              [&] { return ++checks >= 8; });
      QCOMPARE(page.error, StorageError::Conflict);
      QVERIFY(page.hits.isEmpty());
    });
    measure("absent", [&](const ProfileScope &scope) {
      const auto page = store.searchMessages(scope, absent, pageSize);
      QVERIFY2(page.ok(), qPrintable(page.detail));
      QVERIFY(page.hits.isEmpty());
    });
    const MessageSearch body{.text = QStringLiteral("blueprint")};
    measure("cached-body", [&](const ProfileScope &scope) {
      const auto page = store.searchMessages(scope, body, pageSize);
      QVERIFY2(page.ok(), qPrintable(page.detail));
      QCOMPARE(page.hits.size(), 1);
      QCOMPARE(page.hits.first().message.uid, quint64(1));
      QVERIFY(page.hits.first().snippet.contains(u"Blueprint approved."));
    });
  }
};

QTEST_GUILESS_MAIN(EmaildSearchPerformanceTest)
#include "emaild_search_performance_test.moc"
