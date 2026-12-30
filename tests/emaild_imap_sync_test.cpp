#include <gio/gio.h>

#include "emaild/camel_imap_adapter.h"
#include "emaild/imap_sync_coordinator.h"
#include "email/email_client.h"
#include "email/reply_message.h"
#include "email1_test_adaptor.h"

#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QUuid>
#include <QTest>

#include <algorithm>
#include <atomic>
#include <memory>
#include <thread>

using namespace HyprShelld::Emaild;

namespace {

constexpr auto password = "synthetic-emaild-password";

class ImapServerFixture final {
public:
  explicit ImapServerFixture(const QString &mode) {
    process_.setProgram(QStringLiteral(HYPRSHELLD_TEST_PYTHON));
    process_.setArguments({QStringLiteral(HYPRSHELLD_EMAILD_IMAP_FIXTURE), mode,
                           QStringLiteral(HYPRSHELLD_TEST_OPENSSL)});
    process_.start(QIODevice::ReadOnly);
    if (!process_.waitForStarted(5000)) {
      diagnostic_ = process_.errorString();
      return;
    }

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 15000) {
      if (process_.canReadLine()) {
        const auto fields = process_.readLine().trimmed().split(' ');
        bool validPort = false;
        const auto parsedPort =
            fields.size() == 4 ? fields[1].toUShort(&validPort) : quint16(0);
        const auto parsedDigest = fields.size() == 4
                                      ? QByteArray::fromHex(fields[2])
                                      : QByteArray{};
        if (fields.value(0) == QByteArrayLiteral("READY") && validPort &&
            parsedPort != 0 && parsedDigest.size() == 32 &&
            !fields[3].isEmpty()) {
          port_ = parsedPort;
          certificateSha256_ = parsedDigest;
          certificatePath_ = QString::fromUtf8(fields[3]);
          return;
        }
        diagnostic_ = QStringLiteral("invalid fixture preface");
        return;
      }
      if (process_.state() == QProcess::NotRunning) {
        diagnostic_ =
            QString::fromUtf8(process_.readAllStandardError()).trimmed();
        if (diagnostic_.isEmpty())
          diagnostic_ =
              QStringLiteral("fixture exited before readiness");
        return;
      }
      process_.waitForReadyRead(100);
    }
    diagnostic_ = QStringLiteral("fixture readiness timed out");
  }

  ~ImapServerFixture() {
    if (process_.state() == QProcess::NotRunning)
      return;
    process_.terminate();
    if (!process_.waitForFinished(1500)) {
      process_.kill();
      process_.waitForFinished(1500);
    }
  }

  [[nodiscard]] bool ready() const {
    return port_ != 0 && certificateSha256_.size() == 32 &&
           !certificatePath_.isEmpty();
  }
  [[nodiscard]] quint16 port() const { return port_; }
  [[nodiscard]] QByteArray certificateSha256() const {
    return certificateSha256_;
  }
  [[nodiscard]] QString certificatePath() const { return certificatePath_; }
  [[nodiscard]] QString diagnostic() const { return diagnostic_; }

  [[nodiscard]] QString transcript() {
    process_.waitForReadyRead(100);
    for (int quietPasses = 0; quietPasses < 2;) {
      transcript_.append(process_.readAllStandardError());
      quietPasses = process_.waitForReadyRead(25) ? 0 : quietPasses + 1;
    }
    transcript_.append(process_.readAllStandardError());
    return QString::fromUtf8(transcript_).trimmed();
  }

private:
  QProcess process_;
  quint16 port_ = 0;
  QByteArray certificateSha256_;
  QString certificatePath_;
  QString diagnostic_;
  QByteArray transcript_;
};

MailEndpoint pinnedEndpoint(const ImapServerFixture &fixture,
                            ImapTransportSecurity security =
                                ImapTransportSecurity::ImplicitTls) {
  return {QStringLiteral("imap"), QStringLiteral("127.0.0.1"), fixture.port(),
          security, QStringLiteral("person@example.test"),
          fixture.certificateSha256()};
}

MailEndpoint trustedEndpoint(const ImapServerFixture &fixture) {
  return {QStringLiteral("imap"), QStringLiteral("localhost"), fixture.port(),
          ImapTransportSecurity::ImplicitTls,
          QStringLiteral("person@example.test"), {}};
}

int auditCount(const QString &transcript, const QString &event) {
  int count = 0;
  const auto prefix = QStringLiteral("AUDIT imap %1").arg(event);
  for (const auto &line : transcript.split(QLatin1Char('\n'),
                                            Qt::SkipEmptyParts)) {
    if (line == prefix || line.startsWith(prefix + QLatin1Char(' ')))
      ++count;
  }
  return count;
}

void verifySafeAudit(ImapServerFixture &fixture, bool expectFetch = true, int logins = 1) {
  const auto transcript = fixture.transcript();
  QVERIFY2(!transcript.contains(QStringLiteral("VIOLATION")),
           qPrintable(transcript));
  QVERIFY2(!transcript.contains(QString::fromLatin1(password)),
           qPrintable(transcript));
  QVERIFY2(!transcript.contains(QStringLiteral("person@example.test")),
           qPrintable(transcript));
  QCOMPARE(auditCount(transcript, QStringLiteral("AUTH")), logins);
  QVERIFY(auditCount(transcript, QStringLiteral("CAPABILITY")) <= 4 * logins);
  QVERIFY(auditCount(transcript, QStringLiteral("LIST")) <= 3 * logins);
  QVERIFY(auditCount(transcript, QStringLiteral("SELECT")) <= 2 * logins);
  QVERIFY(auditCount(transcript, QStringLiteral("STATUS")) <= 16 * logins);
  if (expectFetch)
    QCOMPARE(auditCount(transcript, QStringLiteral("UID_FETCH")), 1);
  else
    QVERIFY(auditCount(transcript, QStringLiteral("UID_FETCH")) <= 1);
}

const ImapFolderMetadata *folder(const ImapSyncResult &result,
                                 const QString &identity) {
  const auto found = std::ranges::find(result.folders, identity,
                                       &ImapFolderMetadata::serverIdentity);
  return found == result.folders.end() ? nullptr : &*found;
}

ImapPageRequest sentRequest(const QString &messageId, int &claims) {
  ImapPageRequest page;
  page.role = QStringLiteral("sent");
  page.folderServerIdentity.clear();
  page.expectedUidValidity = 778;
  page.sent = SentRequest{
      messageId, QStringLiteral("person@example.test"),
      "Message-ID: " + messageId.toLatin1() +
          "\r\nFrom: person@example.test\r\nTo: undisclosed-recipients:;\r\n"
          "Subject: Sent test\r\n\r\nTest body\r\n",
      [&claims] { return ++claims == 1; }};
  return page;
}

} // namespace

class EmaildImapSyncTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    trustedFixture_ =
        std::make_unique<ImapServerFixture>(QStringLiteral("trusted-implicit"));
    QVERIFY2(trustedFixture_->ready(),
             qPrintable(trustedFixture_->diagnostic()));
    GError *error = nullptr;
    auto *database = g_tls_file_database_new(
        QFile::encodeName(trustedFixture_->certificatePath()).constData(), &error);
    QVERIFY2(database, error ? error->message : "Missing test CA");
    g_tls_backend_set_default_database(g_tls_backend_get_default(), database);
    g_object_unref(database);
  }

  void ordinaryHostnameValidatedPkiUsesImplicitTls() {
    const auto output = CamelImapAdapter().sync(
        trustedEndpoint(*trustedFixture_), QByteArray(password),
        ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::Newest, 1, 2});
    const auto diagnostic = output.diagnosticCode + QLatin1Char('\n') +
                            trustedFixture_->transcript();
    QVERIFY2(output.status == ImapSyncStatus::Ready, qPrintable(diagnostic));
    QCOMPARE(output.authenticationMechanism, QStringLiteral("PLAIN"));
    QCOMPARE(output.messages.size(), 2);
    verifySafeAudit(*trustedFixture_);
  }

  void pinnedLoopbackUsesImplicitTlsAndParsesFoldersAndEnvelopes() {
    ImapServerFixture fixture(QStringLiteral("implicit"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto output = CamelImapAdapter().sync(
        pinnedEndpoint(fixture), QByteArray(password),
        ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::Newest, 1, 3});
    const auto diagnostic = output.diagnosticCode + QLatin1Char('\n') +
                            fixture.transcript();
    QVERIFY2(output.status == ImapSyncStatus::Ready, qPrintable(diagnostic));
    QVERIFY(output.capabilities.contains(QStringLiteral("LIST-STATUS")));
    QVERIFY(output.capabilities.contains(QStringLiteral("SPECIAL-USE")));
    QCOMPARE(output.folders.size(), 8);

    const auto *inbox = folder(output, QStringLiteral("INBOX"));
    QVERIFY(inbox);
    QCOMPARE(inbox->delimiter, QStringLiteral("/"));
    QCOMPARE(inbox->specialUse, ImapSpecialUse::Inbox);
    QVERIFY(inbox->selectable);
    QVERIFY(inbox->subscribed);
    QCOMPARE(inbox->uidValidity, quint64(777));
    QCOMPARE(inbox->uidNext, quint64(16));
    QCOMPARE(inbox->highestModSequence, quint64(25));
    QCOMPARE(inbox->totalMessages, std::optional<quint64>(5));
    QCOMPARE(inbox->unreadMessages, std::optional<quint64>(2));
    const auto *projects = folder(output, QStringLiteral("Projects"));
    QVERIFY(projects);
    QVERIFY(!projects->selectable);
    QVERIFY(!projects->totalMessages);
    QVERIFY(!projects->unreadMessages);

    QCOMPARE(output.messages.size(), 2);
    QCOMPARE(output.messages[0].uid, quint64(14));
    QCOMPARE(output.messages[1].uid, quint64(15));
    // Numeric windows are strict; UID 13 is absent, so fewer than the three
    // requested records is expected without widening the command.
    QCOMPARE(output.nextFirstUid, quint64(16));
    QVERIFY(!output.pageComplete);
    QCOMPARE(output.messages[1].subject,
             QStringLiteral("Newest bounded message"));
    QCOMPARE(output.messages[1].rfcMessageId,
             QStringLiteral("<newest-15@example.test>"));
    QCOMPARE(output.messages[1].rfcSize, quint64(1440));
    const auto &newest = output.messages[1];
    QCOMPARE(newest.internalDateUtcMs,
             QDateTime::fromString("2025-09-24T17:05:00Z", Qt::ISODate)
                 .toMSecsSinceEpoch());
    QCOMPARE(newest.sender, "Casey <casey@example.test>");
    QCOMPARE(newest.to, QStringList{"Person <person@example.test>"});
    QCOMPARE(newest.cc, QStringList{"\"Lee, Ash\" <ash@example.test>"});
    QCOMPARE(newest.recipients, newest.to + newest.cc);
    QCOMPARE(newest.replyTo, QStringList({"\"Smith, Jo\" <jo@example.test>",
                                          "Help <help@example.test>"}));
    QCOMPARE(newest.references, QStringList({"<welcome-3@example.test>",
                                             "<review-14@example.test>"}));
    const auto &older = output.messages[0];
    QVERIFY(older.systemFlags & ImapMessageFlagged);
    QVERIFY(older.replyTo.isEmpty());
    QVERIFY(older.cc.isEmpty());
    QVERIFY(older.references.isEmpty());
    verifySafeAudit(fixture);
  }

  void pinnedLoopbackUsesMandatoryStartTls() {
    ImapServerFixture fixture(QStringLiteral("starttls"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto output = CamelImapAdapter().sync(
        pinnedEndpoint(fixture, ImapTransportSecurity::StartTlsRequired),
        QByteArray(password),
        ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::Newest, 1, 2});
    QVERIFY2(output.status == ImapSyncStatus::Ready,
             qPrintable(fixture.transcript()));
    const auto transcript = fixture.transcript();
    // Both the capability probe and the authenticated session require TLS.
    QCOMPARE(auditCount(transcript, QStringLiteral("CONNECT")), 2);
    QCOMPARE(auditCount(transcript, QStringLiteral("STARTTLS")), 2);
    QCOMPARE(auditCount(transcript, QStringLiteral("TLS")), 2);
    verifySafeAudit(fixture);
  }

  void sentSearchFindsOlderMessageOutsideNewestPage() {
    ImapServerFixture fixture(QStringLiteral("sent-append"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    int claims = 0;
    auto request = sentRequest(QStringLiteral("<sent-2@example.test>"), claims);
    request.maximumMessages = 1;
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture),
                                                QByteArray(password), request);
    QVERIFY2(output.status == ImapSyncStatus::Ready,
             qPrintable(output.diagnosticCode + fixture.transcript()));
    QCOMPARE(output.messages.size(), 1);
    QCOMPARE(output.messages.front().uid, quint64(2));
    QCOMPARE(output.firstFetchedUid, quint64(2));
    QCOMPARE(output.nextFirstUid, quint64(3));
    QCOMPARE(claims, 0);
    const auto transcript = fixture.transcript();
    QCOMPARE(auditCount(transcript, "SEARCH"), 1);
    QCOMPARE(auditCount(transcript, "APPEND"), 0);
    QCOMPARE(auditCount(transcript, "UID_FETCH 2:2"), 1);
    verifySafeAudit(fixture);
  }

  void sentAppendAndRecover_data() {
    QTest::addColumn<QString>("mode");
    QTest::newRow("implicit") << QStringLiteral("sent-append");
    QTest::newRow("starttls") << QStringLiteral("sent-append-starttls");
    QTest::newRow("response-lost") << QStringLiteral("sent-lost");
  }

  void sentAppendAndRecover() {
    QFETCH(QString, mode);
    ImapServerFixture fixture(mode);
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto endpoint =
        pinnedEndpoint(fixture, mode.endsWith(u"starttls")
                                    ? ImapTransportSecurity::StartTlsRequired
                                    : ImapTransportSecurity::ImplicitTls);
    int claims = 0;
    auto request = sentRequest(QStringLiteral("<new@example.test>"), claims);
    const auto mimeSize = request.sent->mime.size();
    const auto result =
        CamelImapAdapter().sync(endpoint, QByteArray(password), request);
    const bool lost = mode == u"sent-lost";
    QVERIFY2((result.status == ImapSyncStatus::Ready) == !lost,
             qPrintable(result.diagnosticCode + fixture.transcript()));
    QCOMPARE(claims, 1);
    if (!lost) {
      QVERIFY(result.selectedFolder);
      QCOMPARE(result.selectedFolder->specialUse, ImapSpecialUse::Sent);
      QCOMPARE(result.selectedFolder->uidNext, quint64(2002));
      QCOMPARE(result.messages.size(), 1);
      QCOMPARE(result.messages.front().uid, quint64(2001));
      QCOMPARE(result.messages.front().rfcSize, quint64(mimeSize));
      QCOMPARE(result.messages.front().systemFlags, quint32(ImapMessageSeen));
      QCOMPARE(result.messages.front().subject, QStringLiteral("Sent test"));
    }
    request.sent->mime.clear();
    request.sent->claimAppend = {};
    const auto recovered =
        CamelImapAdapter().sync(endpoint, QByteArray(password), request);
    QVERIFY2(recovered.status == ImapSyncStatus::Ready,
             qPrintable(recovered.diagnosticCode + fixture.transcript()));
    QCOMPARE(recovered.messages.size(), 1);
    QCOMPARE(recovered.messages.front().rfcMessageId, request.sent->messageId);
    QCOMPARE(recovered.messages.front().uid, quint64(2001));
    const auto transcript = fixture.transcript();
    QVERIFY2(!transcript.contains("VIOLATION"), qPrintable(transcript));
    QCOMPARE(auditCount(transcript, "SEARCH"), lost ? 2 : 3);
    QCOMPARE(auditCount(transcript, "APPEND"), 1);
    QCOMPARE(auditCount(transcript, "UID_FETCH 2001:2001"), lost ? 1 : 2);
  }

  void filingBoundary_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<bool>("cancel");
    QTest::addColumn<bool>("release");
    for (auto mode : {"sent-drop-before", "sent-bye-before", "sent-wait-before",
                      "sent-stalled-body"})
      QTest::newRow(mode) << QString::fromLatin1(mode) << false << true;
    for (auto mode : {"sent-drop-end", "sent-literal-plus", "sent-late-answer",
                      "sent-no-answer", "sent-search-wait"})
      QTest::newRow(mode) << QString::fromLatin1(mode) << false << false;
    QTest::newRow("cancel-before") << QStringLiteral("sent-wait-before") << true << true;
    QTest::newRow("cancel-after") << QStringLiteral("sent-no-answer") << true << false;
  }

  void filingBoundary() {
    QFETCH(QString, mode);
    QFETCH(bool, cancel);
    QFETCH(bool, release);
    ImapServerFixture fixture(mode);
    QVERIFY(fixture.ready());
    int claims = 0, returns = 0;
    auto request = sentRequest(QStringLiteral("<new@example.test>"), claims);
    const int blocks = mode == u"sent-stalled-body" ? 256 : 3;
    request.sent->mime += QByteArray(32768 * blocks, 'a') + "\r\n";
    request.sent->releaseIncomplete = [&] { ++returns; };
    auto *stop = g_cancellable_new();
    const auto cleanup = qScopeGuard([&] { g_object_unref(stop); });
    std::jthread interrupt;
    if (cancel)
      interrupt = std::jthread([stop] {
        std::this_thread::sleep_for(std::chrono::milliseconds(900));
        g_cancellable_cancel(stop);
      });
    QElapsedTimer elapsed;
    elapsed.start();
    const auto output = CamelImapAdapter({.timeoutMs = 1400})
        .sync(pinnedEndpoint(fixture), QByteArray(password), request, stop);
    const auto duration = elapsed.elapsed();
    QCOMPARE(claims, 1);
    QCOMPARE(returns, int(release));
    QCOMPARE(auditCount(fixture.transcript(), "APPEND"), 1);
    if (cancel) {
      QCOMPARE(output.status, ImapSyncStatus::Cancelled);
      QVERIFY(duration < 2000);
    } else if (mode == u"sent-late-answer") {
      QCOMPARE(output.status, ImapSyncStatus::Ready);
      QCOMPARE(output.messages.size(), 1);
    } else if (mode == u"sent-no-answer") {
      QCOMPARE(output.status, ImapSyncStatus::TimedOut);
      QVERIFY(duration >= 4300 && duration < 6000);
    } else if (mode == u"sent-stalled-body" || mode == u"sent-search-wait") {
      QCOMPARE(output.status, ImapSyncStatus::TimedOut);
      QVERIFY(duration < 3000);
    } else {
      QVERIFY(output.status != ImapSyncStatus::Ready);
    }
  }

  void filingQueue_data() {
    QTest::addColumn<QString>("mode");
    for (auto mode : {"file", "cancel", "expiry", "read"})
      QTest::newRow(mode) << QString::fromLatin1(mode);
  }

  void filingQueue() {
    QFETCH(QString, mode);
    ImapServerFixture blocker(QStringLiteral("stall"));
    ImapServerFixture fixture(QStringLiteral("sent-append"));
    QVERIFY(blocker.ready() && fixture.ready());
    const auto endpoint = pinnedEndpoint(blocker);
    auto *hold = g_cancellable_new();
    const auto stopHolder = qScopeGuard([&] { g_object_unref(hold); });
    std::jthread busy([&] {
      (void)CamelImapAdapter({.timeoutMs = 3400}).sync(endpoint, QByteArray(password), {}, hold);
    });
    const auto release = qScopeGuard([&] { g_cancellable_cancel(hold); });
    QTRY_VERIFY_WITH_TIMEOUT(auditCount(blocker.transcript(), "UID_FETCH") == 1, 2000);
    int claims = 0;
    auto request = sentRequest(QStringLiteral("<new@example.test>"), claims);
    if (mode == u"expiry")
      request.sent->expiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 1600;
    if (mode == u"read")
      request = {};
    auto *stop = g_cancellable_new();
    const auto cleanup = qScopeGuard([&] { g_object_unref(stop); });
    std::jthread interrupt;
    if (mode == u"cancel")
      interrupt = std::jthread([stop] {
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        g_cancellable_cancel(stop);
      });
    QElapsedTimer elapsed;
    elapsed.start();
    const auto output = CamelImapAdapter({.timeoutMs = 1200})
        .sync(pinnedEndpoint(fixture), QByteArray(password), request, stop);
    if (mode == u"file") {
      QCOMPARE(output.status, ImapSyncStatus::Ready);
      QCOMPARE(claims, 1);
    } else {
      QCOMPARE(output.status, mode == u"cancel" ? ImapSyncStatus::Cancelled
                                               : ImapSyncStatus::TimedOut);
      QVERIFY(elapsed.elapsed() < (mode == u"read" ? 2400 : 1200));
      QCOMPARE(claims, 0);
    }
    QCOMPARE(auditCount(fixture.transcript(), "APPEND"), claims);
  }

  void sentFailsClosed_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<QString>("failure");
    QTest::newRow("two folders")
        << QStringLiteral("sent-ambiguous") << QString{};
    QTest::newRow("name only") << QStringLiteral("sent-no-role") << QString{};
    for (const auto *mode :
         {"sent-wrong-sender", "sent-empty-headers", "sent-draft"})
      QTest::newRow(mode) << QString::fromLatin1(mode)
                          << QStringLiteral("headers");
    QTest::newRow("message ID") << QStringLiteral("sent-wrong-id") << QString{};
    QTest::newRow("two hits") << QStringLiteral("sent-multiple") << QString{};
    QTest::newRow("no response")
        << QStringLiteral("sent-missing-response") << QString{};
    for (const auto *failure : {"validity", "claim", "lookup", "bcc", "mixed"})
      QTest::newRow(failure)
          << QStringLiteral("sent-append") << QString::fromLatin1(failure);
  }

  void sentFailsClosed() {
    QFETCH(QString, mode);
    QFETCH(QString, failure);
    ImapServerFixture fixture(mode);
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    int claims = 0;
    auto request = sentRequest(failure == u"headers"
                                   ? QStringLiteral("<sent-2@example.test>")
                                   : QStringLiteral("<new@example.test>"),
                               claims);
    if (failure == u"validity")
      request.expectedUidValidity = 900;
    if (failure == u"claim")
      request.sent->claimAppend = [&] {
        ++claims;
        return false;
      };
    if (failure == u"lookup") {
      request.sent->claimAppend = {};
      request.sent->mime.clear();
    }
    if (failure == u"bcc")
      request.sent->mime.prepend("bCc: hidden@example.test\r\n");
    if (failure == u"mixed")
      request.role.clear();
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture),
                                                QByteArray(password), request);
    QVERIFY2(output.status != ImapSyncStatus::Ready,
             qPrintable(output.diagnosticCode + fixture.transcript()));
    QVERIFY(output.messages.isEmpty());
    QCOMPARE(claims, failure == u"claim" ? 1 : 0);
    const auto transcript = fixture.transcript();
    QVERIFY2(!transcript.contains("VIOLATION"), qPrintable(transcript));
    QCOMPARE(auditCount(transcript, "APPEND"), 0);
    if (failure == u"bcc" || failure == u"mixed")
      QCOMPARE(auditCount(transcript, "CONNECT"), 0);
    if (failure == u"lookup")
      QCOMPARE(auditCount(transcript, "SEARCH"), 1);
    if (failure == u"headers" || mode == u"sent-wrong-id")
      QCOMPARE(auditCount(transcript, "UID_FETCH 2:2"), 1);
  }

  void moveMessages_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<QString>("action");
    QTest::addColumn<QString>("destination");
    QTest::addColumn<quint64>("validity");
    QTest::addColumn<quint64>("firstUid");
    QTest::newRow("archive") << QStringLiteral("move") << QStringLiteral("archive")
                             << QStringLiteral("Archive") << 780ULL << 1ULL;
    QTest::newRow("localized") << QStringLiteral("move-localized") << QStringLiteral("archive")
                               << QStringLiteral("Archiv") << 780ULL << 1ULL;
    QTest::newRow("junk") << QStringLiteral("move") << QStringLiteral("junk")
                          << QStringLiteral("Junk") << 781ULL << 1ULL;
    QTest::newRow("spam-name") << QStringLiteral("move-spam") << QStringLiteral("junk")
                               << QStringLiteral("Spam") << 781ULL << 1ULL;
    QTest::newRow("trash") << QStringLiteral("move-tagged") << QStringLiteral("trash")
                           << QStringLiteral("Trash") << 782ULL << 1ULL;
    QTest::newRow("nested") << QStringLiteral("move-starttls") << QStringLiteral("move")
                            << QStringLiteral("Projects/Alpha") << 783ULL << 5ULL;
  }

  void moveMessages() {
    QFETCH(QString, mode);
    QFETCH(QString, action);
    QFETCH(QString, destination);
    QFETCH(quint64, validity);
    QFETCH(quint64, firstUid);
    ImapServerFixture fixture(mode);
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto endpoint = pinnedEndpoint(
        fixture, mode == u"move-starttls" ? ImapTransportSecurity::StartTlsRequired
                                        : ImapTransportSecurity::ImplicitTls);
    const CamelImapAdapter adapter;
    ImapPageRequest request;
    request.expectedUidValidity = 777;
    request.move = MoveRequest{destination, action == u"move" ? 0 : validity,
                               action, {{14}, {15}}};
    const auto output = adapter.sync(endpoint, QByteArray(password), request);
    QVERIFY2(output.status == ImapSyncStatus::Ready,
             qPrintable(output.diagnosticCode + fixture.transcript()));
    QVERIFY(!output.move.permissionDenied && !output.move.uncertain && !output.move.unsupported);
    QCOMPARE(output.move.destinationValidity, validity);
    QCOMPARE(output.move.confirmed.size(), 2);
    QCOMPARE(output.move.confirmed.first().uid, 14ULL);
    QCOMPARE(output.move.confirmed.first().newUid, firstUid);
    QCOMPARE(output.move.confirmed.last().uid, 15ULL);
    QCOMPARE(output.move.confirmed.last().newUid, firstUid + 1);
    QVERIFY(output.folders.isEmpty() && output.messages.isEmpty());

    // Reopen the destination over a separate TLS connection. The reverse
    // operation must target its new UIDs and preserve other flags.
    ImapPageRequest read;
    read.folderServerIdentity = destination;
    const auto moved = adapter.sync(endpoint, QByteArray(password), read);
    QVERIFY2(moved.status == ImapSyncStatus::Ready,
             qPrintable(moved.diagnosticCode + fixture.transcript()));
    if (action == u"archive") {
      QVERIFY(moved.selectedFolder);
      QCOMPARE(moved.selectedFolder->specialUse, ImapSpecialUse::Archive);
    }
    QCOMPARE(moved.messages.size(), 2);
    QCOMPARE(moved.messages.first().uid, firstUid);
    QCOMPARE(moved.messages.first().rfcMessageId, QStringLiteral("<review-14@example.test>"));
    QVERIFY(moved.messages.first().systemFlags & ImapMessageFlagged);
    QCOMPARE(moved.messages.last().uid, firstUid + 1);
    ImapPageRequest reverse;
    reverse.folderServerIdentity = destination;
    reverse.expectedUidValidity = validity;
    reverse.move = MoveRequest{"INBOX", 777, action == u"trash" ? "restore"
                                        : action == u"junk" ? "not-junk" : "undo",
                               {{firstUid}, {firstUid + 1}}};
    const auto restored = adapter.sync(endpoint, QByteArray(password), reverse);
    QVERIFY2(restored.status == ImapSyncStatus::Ready,
             qPrintable(restored.diagnosticCode + fixture.transcript()));
    QCOMPARE(restored.move.destinationValidity, 777ULL);
    QCOMPARE(restored.move.confirmed.size(), 2);
    QCOMPARE(restored.move.confirmed.first().newUid, 16ULL);
    QCOMPARE(restored.move.confirmed.last().newUid, 17ULL);
    const auto transcript = fixture.transcript();
    QVERIFY2(!transcript.contains("VIOLATION"), qPrintable(transcript));
    QCOMPARE(auditCount(transcript, "UID_MOVE"), 2);
    QCOMPARE(auditCount(transcript, "UID_MOVE 14,15"), 1);
    QCOMPARE(auditCount(transcript, QStringLiteral("UID_MOVE %1,%2")
                                       .arg(firstUid).arg(firstUid + 1)), 1);
    QCOMPARE(auditCount(transcript, "UID_FETCH"), 1);
  }

  void moveFailures_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<QString>("reason");
    QTest::addColumn<int>("writes");
    for (const auto *mode : {"move-disabled", "move-no-uidplus"})
      QTest::newRow(mode) << QString::fromLatin1(mode) << QStringLiteral("unsupported") << 0;
    QTest::newRow("readonly") << QStringLiteral("move-readonly") << QStringLiteral("denied") << 0;
    QTest::newRow("acl") << QStringLiteral("move-denied") << QStringLiteral("denied") << 1;
    QTest::newRow("stale-source") << QStringLiteral("move") << QStringLiteral("source") << 0;
    QTest::newRow("stale-target") << QStringLiteral("move") << QStringLiteral("target") << 0;
    QTest::newRow("wrong-role") << QStringLiteral("move") << QStringLiteral("role") << 0;
    QTest::newRow("partial") << QStringLiteral("move") << QStringLiteral("partial") << 1;
    for (const auto *mode : {"move-lost", "move-absent", "move-wrong-validity",
                             "move-foreign", "move-duplicate", "move-overflow", "move-conflict"})
      QTest::newRow(mode) << QString::fromLatin1(mode) << QStringLiteral("uncertain") << 1;
  }

  void moveFailures() {
    QFETCH(QString, mode);
    QFETCH(QString, reason);
    QFETCH(int, writes);
    ImapServerFixture fixture(mode);
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    ImapPageRequest page;
    page.expectedUidValidity = reason == u"source" ? 123 : 777;
    page.move = MoveRequest{"Archive", reason == u"target" ? 555ULL : 780ULL,
                            reason == u"role" ? "trash" : "archive", {{14}, {15}}};
    if (reason == u"partial")
      page.move->targets.first().uid = 13; // Absent from the source folder.
    const auto endpoint = pinnedEndpoint(fixture);
    const auto output = CamelImapAdapter().sync(endpoint, QByteArray(password), page);
    QVERIFY2(output.status != ImapSyncStatus::Ready,
             qPrintable(output.diagnosticCode + fixture.transcript()));
    QCOMPARE(output.move.permissionDenied, reason == u"denied");
    QCOMPARE(output.move.unsupported, reason == u"unsupported");
    QCOMPARE(output.move.uncertain, reason == u"uncertain");
    if (reason == u"source" || reason == u"target" || reason == u"role" ||
        reason == u"partial")
      QCOMPARE(output.status, ImapSyncStatus::FolderUnavailable);
    if (reason == u"partial") {
      QCOMPARE(output.move.confirmed.size(), 1);
      QCOMPARE(output.move.confirmed.first().uid, 15ULL);
      QCOMPARE(output.move.confirmed.first().newUid, 1ULL);
    } else {
      QVERIFY(output.move.confirmed.isEmpty());
    }
    if (mode == u"move-lost") {
      ImapPageRequest read;
      read.folderServerIdentity = QStringLiteral("Archive");
      const auto check = CamelImapAdapter().sync(endpoint, QByteArray(password), read);
      QCOMPARE(check.status, ImapSyncStatus::Ready);
      QCOMPARE(check.messages.size(), 2);
    }
    const auto transcript = fixture.transcript();
    QVERIFY2(!transcript.contains("VIOLATION"), qPrintable(transcript));
    QCOMPARE(auditCount(transcript, "UID_MOVE"), writes);
  }

  void noMovesInOrOutOfNotes() {
    ImapServerFixture fixture(QStringLiteral("move-notes"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto endpoint = pinnedEndpoint(fixture);
    const CamelImapAdapter adapter;
    ImapPageRequest page;
    page.expectedUidValidity = 777;
    page.move = MoveRequest{"Projects/Alpha", 783, "move", {{14}, {15}}};
    QCOMPARE(adapter.sync(endpoint, QByteArray(password), page).status, ImapSyncStatus::FolderUnavailable);
    page.expectedUidValidity = 783;
    page.folderServerIdentity = "Projects/Alpha";
    page.move = MoveRequest{"Trash", 782, "trash", {{2}}};
    QCOMPARE(adapter.sync(endpoint, QByteArray(password), page).status, ImapSyncStatus::FolderUnavailable);
    const auto transcript = fixture.transcript();
    QVERIFY2(!transcript.contains("VIOLATION"), qPrintable(transcript));
    QCOMPARE(auditCount(transcript, "UID_MOVE"), 0);
    // Camel may select INBOX during authentication, before LIST.
    QCOMPARE(auditCount(transcript, "SELECT"), auditCount(transcript, "SELECT INBOX"));
  }

  void invalidMovesNeverConnect() {
    ImapServerFixture fixture(QStringLiteral("move"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    ImapPageRequest valid;
    valid.expectedUidValidity = 777;
    valid.move = MoveRequest{"Archive", 780, "archive", {{15}}};
    const auto rejects = [&](auto change) {
      auto page = valid;
      change(page);
      QCOMPARE(CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), page).status,
               ImapSyncStatus::Invalid);
    };
    rejects([](auto &p) { p.move->targets.clear(); });
    rejects([](auto &p) { p.move->targets.append(MoveTarget{15}); });
    rejects([](auto &p) { p.move->targets.first().uid = 0; });
    rejects([](auto &p) { p.move->targets.first().nativeId = "foreign"; });
    rejects([](auto &p) { p.move->targets.first().expectedMembership = {"foreign"}; });
    rejects([](auto &p) { p.move->action = "delete"; });
    rejects([](auto &p) { p.move->destination = "INBOX"; });
    rejects([](auto &p) { p.move->destination = "Archive\n"; });
    rejects([](auto &p) { p.move->destinationValidity = 1ULL << 32; });
    rejects([](auto &p) { p.flags = FlagRequest{true, true, {{15, {}}}}; });
    rejects([](auto &p) { p.sent.emplace(); });
    rejects([](auto &p) { p.body.emplace(); });
    rejects([](auto &p) { p.inventoryOnly = true; });
    rejects([](auto &p) {
      for (quint64 i = 16; i <= 65; ++i)
        p.move->targets.append(MoveTarget{i});
    });
    QCOMPARE(auditCount(fixture.transcript(), "CONNECT"), 0);
  }

  void flagUpdates_data() {
    QTest::addColumn<bool>("seen");
    QTest::addColumn<bool>("value");
    QTest::addColumn<bool>("startTls");
    QTest::addColumn<QList<quint64>>("ids");
    QTest::newRow("mark-read")
        << true << true << false << QList<quint64>{14, 15};
    QTest::newRow("mark-unread")
        << true << false << true << QList<quint64>{7, 11};
    QTest::newRow("star") << false << true << false << QList<quint64>{7, 11};
    QTest::newRow("unstar") << false << false << true << QList<quint64>{14};
  }

  void flagUpdates() {
    QFETCH(bool, seen);
    QFETCH(bool, value);
    QFETCH(bool, startTls);
    ImapServerFixture fixture(startTls ? QStringLiteral("flags-starttls")
                                       : QStringLiteral("flags"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto endpoint = pinnedEndpoint(
        fixture, startTls ? ImapTransportSecurity::StartTlsRequired
                          : ImapTransportSecurity::ImplicitTls);
    ImapPageRequest request;
    request.expectedUidValidity = 777;
    request.flags = FlagRequest{seen, value, {}};
    QFETCH(QList<quint64>, ids);
    QStringList tokens;
    for (auto id : ids) {
      request.flags->targets.append(FlagTarget{id, {}});
      tokens.append(QString::number(id));
    }
    const auto output =
        CamelImapAdapter().sync(endpoint, QByteArray(password), request);
    QVERIFY2(output.status == ImapSyncStatus::Ready,
             qPrintable(output.diagnosticCode + fixture.transcript()));
    QCOMPARE(output.flags.confirmed, QSet<quint64>(ids.begin(), ids.end()));
    QVERIFY(!output.flags.permissionDenied);
    QVERIFY(output.messages.isEmpty() && output.folders.isEmpty());
    const auto transcript = fixture.transcript();
    QCOMPARE(auditCount(transcript, "FLAG_STORE"), 1);
    QCOMPARE(auditCount(transcript, "FLAG_VERIFY"), 1);
    QCOMPARE(auditCount(transcript, "UID_FETCH"), 0);
    QVERIFY(transcript.contains(QStringLiteral("FLAG_STORE %1 %2%3")
                                    .arg(tokens.join(u','), value ? "+" : "-",
                                         seen ? "\\Seen" : "\\Flagged")));
    // A new connection must see only the requested bit changed.
    const auto again =
        CamelImapAdapter().sync(endpoint, QByteArray(password), {});
    QVERIFY2(again.status == ImapSyncStatus::Ready,
             qPrintable(again.diagnosticCode + fixture.transcript()));
    QCOMPARE(again.messages.size(), 5);
    const auto bit = seen ? ImapMessageSeen : ImapMessageFlagged;
    for (const auto &message : again.messages) {
      quint32 flags = message.uid <= 11 ? ImapMessageSeen : 0;
      if (message.uid == 7)
        flags |= ImapMessageAnswered;
      if (message.uid == 14)
        flags |= ImapMessageFlagged;
      if (ids.contains(message.uid))
        flags = value ? flags | bit : flags & ~bit;
      QCOMPARE(message.systemFlags, flags);
      if (message.uid == 11)
        QVERIFY(message.keywords.contains(QStringLiteral("$project")));
    }
    verifySafeAudit(fixture, true, 2);
  }

  void flagFailures_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<bool>("denied");
    QTest::addColumn<int>("writes");
    QTest::addColumn<int>("reads");
    for (const auto *mode : {"flags-readonly", "flags-limited"})
      QTest::newRow(mode) << QString::fromLatin1(mode) << true << 0 << 0;
    QTest::newRow("acl") << QStringLiteral("flags-denied") << true << 1 << 0;
    QTest::newRow("stale") << QStringLiteral("flags-stale") << false << 0 << 0;
    QTest::newRow("changed")
        << QStringLiteral("flags-changed") << false << 1 << 0;
    QTest::newRow("missing") << QStringLiteral("flags") << false << 1 << 1;
    QTest::newRow("partial")
        << QStringLiteral("flags-partial") << false << 1 << 1;
    QTest::newRow("duplicate")
        << QStringLiteral("flags-duplicate") << false << 1 << 1;
    QTest::newRow("lost") << QStringLiteral("flags-lost") << false << 1 << 0;
  }

  void flagFailures() {
    QFETCH(QString, mode);
    QFETCH(bool, denied);
    QFETCH(int, writes);
    QFETCH(int, reads);
    ImapServerFixture fixture(mode);
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    ImapPageRequest request;
    request.expectedUidValidity = 777;
    request.flags = FlagRequest{false, true, {{7, {}}, {11, {}}}};
    if (mode == u"flags")
      request.flags->targets.last().uid = 12;
    const auto endpoint = pinnedEndpoint(fixture);
    const auto output =
        CamelImapAdapter().sync(endpoint, QByteArray(password), request);
    QVERIFY2(output.status != ImapSyncStatus::Ready,
             qPrintable(output.diagnosticCode + fixture.transcript()));
    QCOMPARE(output.flags.permissionDenied, denied);
    if (mode == u"flags-partial" || mode == u"flags")
      QCOMPARE(output.flags.confirmed, QSet<quint64>{7});
    else
      QVERIFY(output.flags.confirmed.isEmpty());
    if (mode == u"flags-lost") {
      const auto sync =
          CamelImapAdapter().sync(endpoint, QByteArray(password), {});
      QCOMPARE(sync.status, ImapSyncStatus::Ready);
      QCOMPARE(sync.messages.size(), 5);
      QVERIFY(sync.messages[1].systemFlags & ImapMessageFlagged);
    }
    const auto transcript = fixture.transcript();
    QVERIFY2(!transcript.contains("VIOLATION"), qPrintable(transcript));
    QCOMPARE(auditCount(transcript, "FLAG_STORE"), writes);
    QCOMPARE(auditCount(transcript, "FLAG_VERIFY"), reads);
  }

  void invalidFlagRequestsNeverConnect() {
    ImapServerFixture fixture(QStringLiteral("flags"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    ImapPageRequest valid;
    valid.expectedUidValidity = 777;
    valid.flags = FlagRequest{true, false, {{7, {}}}};
    const auto rejects = [&](auto change) {
      auto page = valid;
      change(page);
      QCOMPARE(CamelImapAdapter()
                   .sync(pinnedEndpoint(fixture), QByteArray(password), page)
                   .status,
               ImapSyncStatus::Invalid);
    };
    rejects([](auto &p) { p.flags->targets.clear(); });
    rejects([](auto &p) { p.flags->targets.append(FlagTarget{7, {}}); });
    rejects([](auto &p) { p.flags->targets.first().nativeId = "foreign"; });
    rejects([](auto &p) { p.flags->targets.first().uid = 0; });
    rejects([](auto &p) { p.flags->targets.first().uid = 1ULL << 32; });
    rejects([](auto &p) { p.expectedUidValidity = 0; });
    rejects([](auto &p) { p.discoverIdentities = true; });
    rejects([](auto &p) { p.role = "inbox"; });
    rejects([](auto &p) { p.body.emplace(); });
    rejects([](auto &p) {
      for (quint64 i = 8; i <= 57; ++i)
        p.flags->targets.append(FlagTarget{i, {}});
    });
    QCOMPARE(auditCount(fixture.transcript(), "CONNECT"), 0);
  }

  void exactBridgePinRejectsCertificateRotation() {
    ImapServerFixture oldFixture(QStringLiteral("implicit"));
    QVERIFY2(oldFixture.ready(), qPrintable(oldFixture.diagnostic()));
    const auto oldPin = oldFixture.certificateSha256();
    ImapServerFixture rotatedFixture(QStringLiteral("implicit"));
    QVERIFY2(rotatedFixture.ready(), qPrintable(rotatedFixture.diagnostic()));
    QVERIFY(oldPin != rotatedFixture.certificateSha256());
    auto endpoint = pinnedEndpoint(rotatedFixture);
    endpoint.certificateSha256 = oldPin;
    const auto output = CamelImapAdapter().sync(
        endpoint, QByteArray(password),
        ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::Newest, 1, 2});
    QCOMPARE(output.status, ImapSyncStatus::CertificateChanged);
    QVERIFY(output.folders.isEmpty());
    QVERIFY(output.messages.isEmpty());
    QVERIFY(!output.selectedFolder);
    QCOMPARE(auditCount(rotatedFixture.transcript(), QStringLiteral("AUTH")), 0);
  }

  void capabilityFallbackUsesListLsubAndStatusWithoutInventingCounts() {
    ImapServerFixture fixture(QStringLiteral("fallback"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto output = CamelImapAdapter().sync(
        pinnedEndpoint(fixture), QByteArray(password),
        ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::Newest, 1, 2});
    QVERIFY2(output.status == ImapSyncStatus::Ready,
             qPrintable(fixture.transcript()));
    QVERIFY(!output.capabilities.contains(QStringLiteral("LIST-STATUS")));
    const auto *inbox = folder(output, QStringLiteral("INBOX"));
    QVERIFY(inbox && inbox->totalMessages && inbox->unreadMessages);
    QCOMPARE(*inbox->totalMessages, quint64(5));
    QCOMPARE(*inbox->unreadMessages, quint64(2));
    const auto transcript = fixture.transcript();
    QVERIFY(auditCount(transcript, QStringLiteral("LSUB")) >= 1);
    QVERIFY(auditCount(transcript, QStringLiteral("STATUS")) >= 1);
    verifySafeAudit(fixture);
  }

  void selectedServerFoldersUseTheirOwnRoleAndHeaders() {
    for (const auto &role : {QStringLiteral("sent"), QStringLiteral("trash"), QStringLiteral("junk")}) {
      ImapServerFixture fixture(QStringLiteral("implicit"));
      QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
      ImapPageRequest request;
      request.role = role;
      const auto output = CamelImapAdapter().sync(
          pinnedEndpoint(fixture), QByteArray(password), request);
      QVERIFY2(output.status == ImapSyncStatus::Ready, qPrintable(output.diagnosticCode));
      QVERIFY(output.selectedFolder);
      QCOMPARE(imapSpecialUseCode(output.selectedFolder->specialUse), role);
      if (role == u"sent") {
        QCOMPARE(output.messages.size(), 1);
        QCOMPARE(output.messages.first().subject, QStringLiteral("Sent sample"));
        QVERIFY(output.messages.first().recipients.join(",").contains("avery@example.test"));
      } else {
        QVERIFY(output.messages.isEmpty());
      }
      verifySafeAudit(fixture, role == u"sent");
    }
  }

  void nestedFoldersAndRemovedTargetsReturnTheCompleteInventory() {
    for (const auto &name : {QStringLiteral("Projects/Alpha"), QStringLiteral("Removed")}) {
      ImapServerFixture fixture(QStringLiteral("implicit"));
      QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
      ImapPageRequest request;
      request.folderServerIdentity = name;
      const auto output = CamelImapAdapter().sync(
          pinnedEndpoint(fixture), QByteArray(password), request);
      QCOMPARE(output.folders.size(), 8);
      if (name == u"Removed") {
        QCOMPARE(output.status, ImapSyncStatus::FolderUnavailable);
        QVERIFY(!output.selectedFolder);
        QCOMPARE(auditCount(fixture.transcript(), "UID_FETCH"), 0);
      } else {
        QCOMPARE(output.status, ImapSyncStatus::Ready);
        QVERIFY(output.selectedFolder);
        QCOMPARE(output.selectedFolder->serverIdentity, name);
      }
      verifySafeAudit(fixture, false);
    }
  }

  void readerPeeksOnlyDisplayParts_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<int>("uid");
    QTest::addColumn<int>("state");
    QTest::addColumn<QString>("text");
    QTest::addColumn<QStringList>("sections");
    const auto plain = QStringLiteral("Café notes\nA quiet morning.");
    QTest::newRow("nested-alternatives") << QStringLiteral("body") << 15
        << int(BodyState::Html) << plain << QStringList{"1.2", "1.1"};
    QTest::newRow("base64-starttls") << QStringLiteral("body-starttls") << 14
        << int(BodyState::PlainText) << QStringLiteral("An update ✉") << QStringList{"1"};
    QTest::newRow("html-with-plain-attachment") << QStringLiteral("body-starttls") << 11
        << int(BodyState::Html) << QString{} << QStringList{"2"};
    QTest::newRow("oversized-part") << QStringLiteral("body") << 7
        << int(BodyState::TooLarge) << QString{} << QStringList{};
    QTest::newRow("empty-part") << QStringLiteral("body") << 3
        << int(BodyState::PlainText) << QString{} << QStringList{};
    QTest::newRow("named-files") << QStringLiteral("body-named") << 15
        << int(BodyState::NoPlainText) << QString{} << QStringList{};
    QTest::newRow("invalid-display-with-file")
        << QStringLiteral("body-bad-display") << 15
        << int(BodyState::NoPlainText) << QString{} << QStringList{"1"};
    QTest::newRow("related-only-root") << QStringLiteral("body-related") << 15
        << int(BodyState::Html) << QString{} << QStringList{"2"};
    QTest::newRow("html-size-known") << QStringLiteral("body-html-oversized") << 15
        << int(BodyState::PlainText) << plain << QStringList{"1.2"};
    for (const auto *mode : {"body-html-invalid", "body-html-limit"})
      QTest::newRow(mode) << QString::fromLatin1(mode) << 15
          << int(BodyState::PlainText) << plain << QStringList{"1.2", "1.1"};
  }

  void readerPeeksOnlyDisplayParts() {
    QFETCH(QString, mode);
    QFETCH(int, uid);
    QFETCH(int, state);
    QFETCH(QString, text);
    QFETCH(QStringList, sections);
    ImapServerFixture fixture(mode);
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    ImapPageRequest request;
    request.expectedUidValidity = 777;
    request.body = BodyRequest{.uid = quint64(uid)};
    const auto endpoint = pinnedEndpoint(
        fixture, mode == u"body-starttls" ? ImapTransportSecurity::StartTlsRequired
                                          : ImapTransportSecurity::ImplicitTls);
    const auto output = CamelImapAdapter().sync(endpoint, QByteArray(password), request);
    const auto transcript = fixture.transcript();
    QVERIFY2(output.status == ImapSyncStatus::Ready,
             qPrintable(output.diagnosticCode + QLatin1Char('\n') + transcript));
    QCOMPARE(output.body.state, BodyState(state));
    QCOMPARE(output.body.plainText, text);
    QVERIFY(!output.body.file);
    if (mode == u"body-named") {
      QCOMPARE(output.body.attachments.size(), 2);
      QCOMPARE(output.body.attachments[0].name, QStringLiteral("saved.html"));
      QCOMPARE(output.body.attachments[1].name, QStringLiteral("private.txt"));
    } else if (mode == u"body-bad-display") {
      QCOMPARE(output.body.attachments.size(), 1);
      QCOMPARE(output.body.attachments.first().name,
               QStringLiteral("private.txt"));
    } else if (mode == u"body-related") {
      QVERIFY(output.body.attachments.isEmpty());
    }
    if (output.body.state == BodyState::Html)
      QVERIFY(output.body.htmlText.startsWith(u"<p><strong>Café</strong> notes</p>"));
    else
      QVERIFY(output.body.htmlText.isEmpty());
    QVERIFY(output.messages.isEmpty());
    QCOMPARE(auditCount(transcript, "UID_FETCH"), 0);
    QCOMPARE(auditCount(transcript, "STRUCTURE"), 1);
    QCOMPARE(auditCount(transcript, "PEEK"), sections.size());
    for (const auto &section : sections)
      QVERIFY(transcript.contains("PEEK " + section));
    verifySafeAudit(fixture, false);
  }

  void inlineAttachmentsFetchedOnlyWhenSelected_data() {
    QTest::addColumn<bool>("contact");
    QTest::newRow("calendar") << false;
    QTest::newRow("contact") << true;
  }

  void inlineAttachmentsFetchedOnlyWhenSelected() {
    QFETCH(bool, contact);
    ImapServerFixture fixture(contact ? QStringLiteral("body-vcard") : QStringLiteral("body-calendar"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto endpoint = pinnedEndpoint(fixture);
    ImapPageRequest request;
    request.expectedUidValidity = 777;
    request.body = BodyRequest{.uid = 15};
    const CamelImapAdapter adapter;
    const auto listing = adapter.sync(endpoint, QByteArray(password), request);
    QCOMPARE(listing.status, ImapSyncStatus::Ready);
    QCOMPARE(listing.body.plainText, QStringLiteral("Meeting notice"));
    QVERIFY(!listing.body.file);
    QCOMPARE(listing.body.attachments.size(), 1);
    const auto &part = listing.body.attachments.first();
    QCOMPARE(part.name, contact ? QStringLiteral("contact.vcf") : QStringLiteral("invitation.ics"));
    QCOMPARE(part.mimeType, contact ? QStringLiteral("text/vcard") : QStringLiteral("text/calendar"));
    QVERIFY(part.downloadable && part.encodedSize);
    QCOMPARE(auditCount(fixture.transcript(), "PEEK"), 1);
    QCOMPARE(auditCount(fixture.transcript(), "PEEK 1.1"), 1);

    request.body->attachmentId = part.id;
    const auto result = adapter.sync(endpoint, QByteArray(password), request);
    QCOMPARE(result.status, ImapSyncStatus::Ready);
    QVERIFY(result.body.file);
    QCOMPARE(*result.body.file, contact ? QByteArray("BEGIN:VCARD\r\nVERSION:4.0\r\nFN:Alex\r\nEND:VCARD\r\n")
                                        : QByteArray("BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n"));
    QCOMPARE(auditCount(fixture.transcript(), "PEEK"), 2);
    QCOMPARE(auditCount(fixture.transcript(), "PEEK 1.2"), 1);
    verifySafeAudit(fixture, false, 2);
  }

  void attachmentDownloadCanBeCancelledAndRetried() {
    ImapServerFixture fixture(QStringLiteral("body-files"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto endpoint = pinnedEndpoint(fixture);
    ImapPageRequest request;
    request.expectedUidValidity = 777;
    request.body = BodyRequest{.uid = 15};
    const CamelImapAdapter adapter;
    const auto listing = adapter.sync(endpoint, QByteArray(password), request);
    QCOMPARE(listing.status, ImapSyncStatus::Ready);
    QCOMPARE(listing.body.state, BodyState::NoPlainText);
    QVERIFY(!listing.body.file);
    const auto &parts = listing.body.attachments;
    QCOMPARE(parts.size(), 10);
    QVERIFY(listing.body.moreAttachments);
    QCOMPARE(parts[0].name, QStringLiteral("Café.bin"));
    QCOMPARE(parts[0].name, parts[1].name);
    QCOMPARE(parts[0].mimeType, QStringLiteral("application/octet-stream"));
    QCOMPARE(parts[0].size, 262146);
    QVERIFY(parts[0].encodedSize && parts[0].downloadable);
    QVERIFY(!QUuid::fromString(parts[0].id).isNull());
    QVERIFY(parts[0].id != parts[1].id);
    QCOMPARE(parts[2].name, QStringLiteral("Attachment"));
    QVERIFY(parts[2].downloadable && !parts[2].encodedSize);
    QVERIFY(!parts[3].downloadable && !parts[4].downloadable &&
            !parts[5].downloadable);
    QCOMPARE(auditCount(fixture.transcript(), "PEEK"), 0);

    request.body->attachmentId = parts.first().id;
    auto *cancel = g_cancellable_new();
    QList<int> progress;
    request.body->progress = [&](int percent) {
      progress.append(percent);
      g_cancellable_cancel(cancel);
    };
    const auto stopped =
        adapter.sync(endpoint, QByteArray(password), request, cancel);
    g_object_unref(cancel);
    QCOMPARE(stopped.status, ImapSyncStatus::Cancelled);
    QVERIFY(!stopped.body.file && stopped.body.attachments.isEmpty());
    QCOMPARE(progress.size(), 1);
    QVERIFY(progress.first() > 0 && progress.first() < 100);

    progress.clear();
    request.body->progress = [&](int percent) { progress.append(percent); };
    const auto download = adapter.sync(endpoint, QByteArray(password), request);
    const auto transcript = fixture.transcript();
    QVERIFY2(download.status == ImapSyncStatus::Ready,
             qPrintable(download.diagnosticCode + u'\n' + transcript));
    QVERIFY(progress.size() > 2 && progress.size() <= 100);
    QVERIFY(std::ranges::is_sorted(progress));
    QCOMPARE(progress.last(), 100);
    QCOMPARE(download.body.attachments, QList{parts.first()});
    QVERIFY(!download.body.moreAttachments);
    QVERIFY(download.body.file);
    QByteArray expected;
    for (int i = 0; i < 256; ++i)
      expected += char(i);
    QCOMPARE(*download.body.file, expected.repeated(768));
    QCOMPARE(auditCount(transcript, "STRUCTURE"), 3);
    QCOMPARE(auditCount(transcript, "PEEK"), 2);
    QCOMPARE(auditCount(transcript, "PEEK 1.1"), 2);
    verifySafeAudit(fixture, false, 3);
  }

  void selectedAttachmentMustMatchTheCurrentStructure_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<int>("index");
    QTest::addColumn<bool>("peek");
    QTest::newRow("quoted-printable")
        << QStringLiteral("body-files-starttls") << 1 << true;
    QTest::newRow("malformed-escape")
        << QStringLiteral("body-files-bad-escape") << 1 << true;
    QTest::newRow("empty") << QStringLiteral("body-files") << 2 << false;
    QTest::newRow("unsupported") << QStringLiteral("body-files") << 4 << false;
    QTest::newRow("oversize") << QStringLiteral("body-files") << 5 << false;
    QTest::newRow("renamed")
        << QStringLiteral("body-files-renamed") << 0 << false;
    for (const auto *mode :
         {"body-files-wrong-uid", "body-files-wrong-part", "body-files-short",
          "body-files-invalid", "body-files-limit", "body-files-oversized"})
      QTest::newRow(mode) << QString::fromLatin1(mode) << 0 << true;
  }

  void selectedAttachmentMustMatchTheCurrentStructure() {
    QFETCH(QString, mode);
    QFETCH(int, index);
    QFETCH(bool, peek);
    ImapServerFixture fixture(mode);
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto endpoint =
        pinnedEndpoint(fixture, mode.endsWith(u"starttls")
                                    ? ImapTransportSecurity::StartTlsRequired
                                    : ImapTransportSecurity::ImplicitTls);
    ImapPageRequest request;
    request.expectedUidValidity = 777;
    request.body = BodyRequest{.uid = 15};
    const CamelImapAdapter adapter;
    const auto listing = adapter.sync(endpoint, QByteArray(password), request);
    QCOMPARE(listing.status, ImapSyncStatus::Ready);
    QVERIFY(listing.body.attachments.size() > index);
    request.body->attachmentId = listing.body.attachments[index].id;
    const auto result = adapter.sync(endpoint, QByteArray(password), request);
    if (mode.endsWith(u"starttls") || index == 2) {
      QCOMPARE(result.status, ImapSyncStatus::Ready);
      QVERIFY(result.body.file);
      QCOMPARE(*result.body.file,
               index == 1 ? QByteArray("ABC\0\xff\r\n", 7) : QByteArray{});
    } else {
      QVERIFY(result.status != ImapSyncStatus::Ready);
      QVERIFY(!result.body.file && result.body.attachments.isEmpty());
      if (mode == u"body-files-renamed")
        QCOMPARE(result.status, ImapSyncStatus::FolderUnavailable);
      if (index >= 4 || mode == u"body-files-limit")
        QCOMPARE(result.status, ImapSyncStatus::BoundsExceeded);
    }
    const auto transcript = fixture.transcript();
    QCOMPARE(auditCount(transcript, "STRUCTURE"), 2);
    QCOMPARE(auditCount(transcript, "PEEK"), peek ? 1 : 0);
    if (peek)
      QCOMPARE(auditCount(transcript, index == 1 ? "PEEK 1.2" : "PEEK 1.1"), 1);
    verifySafeAudit(fixture, false, 2);
  }

  void decodedBodyLimitRejectsTheWholePart() {
    ImapServerFixture fixture(QStringLiteral("body-limit"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    ImapPageRequest request;
    request.expectedUidValidity = 777;
    request.body = BodyRequest{.uid = 15, .rfcSize = 600000};
    const auto output = CamelImapAdapter().sync(
        pinnedEndpoint(fixture), QByteArray(password), request);
    QCOMPARE(output.status, ImapSyncStatus::Ready);
    QCOMPARE(output.body.state, BodyState::TooLarge);
    QVERIFY(output.body.plainText.isEmpty());
    QCOMPARE(auditCount(fixture.transcript(), "PEEK"), 1);
    verifySafeAudit(fixture, false);
  }

  void readerRejectsStaleAndMalformedResponses_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<int>("uid");
    QTest::newRow("uid-validity") << QStringLiteral("uidvalidity-change") << 15;
    QTest::newRow("missing-uid") << QStringLiteral("body") << 12;
    for (const auto *mode : {"body-wrong-uid", "body-wrong-part", "body-short",
                             "body-oversized", "body-stall", "body-html-wrong-uid"})
      QTest::newRow(mode) << QString::fromLatin1(mode) << 15;
  }

  void readerRejectsStaleAndMalformedResponses() {
    QFETCH(QString, mode);
    QFETCH(int, uid);
    ImapServerFixture fixture(mode);
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    ImapPageRequest request;
    request.expectedUidValidity = 777;
    request.body = BodyRequest{.uid = quint64(uid)};
    const auto output = CamelImapAdapter({mode == u"body-stall" ? 600 : 4000, 512}).sync(
        pinnedEndpoint(fixture), QByteArray(password), request);
    QVERIFY(output.status != ImapSyncStatus::Ready);
    if (mode == u"body-stall")
      QCOMPARE(output.status, ImapSyncStatus::TimedOut);
    else if (mode == u"uidvalidity-change" || uid == 12)
      QCOMPARE(output.status, ImapSyncStatus::FolderUnavailable);
    else
      QVERIFY(output.status != ImapSyncStatus::TimedOut);
    QVERIFY(output.body.plainText.isEmpty());
    QVERIFY(output.body.htmlText.isEmpty());
    QCOMPARE(output.body.state, BodyState::Unavailable);
    const auto transcript = fixture.transcript();
    QCOMPARE(auditCount(transcript, "STRUCTURE"), mode == u"uidvalidity-change" ? 0 : 1);
    const auto expectedPeeks = uid == 12 || mode == u"uidvalidity-change" ? 0
                             : mode == u"body-html-wrong-uid" ? 2 : 1;
    QCOMPARE(auditCount(transcript, "PEEK"), expectedPeeks);
    verifySafeAudit(fixture, false);
  }

  void forwardAtEndAvoidsAnotherHeaderRead() {
    ImapServerFixture fixture(QStringLiteral("implicit"));
    QVERIFY(fixture.ready());
    ImapPageRequest page{QStringLiteral("INBOX"), ImapPageMode::StartingAtUid, 16, 2, 777};
    page.forward = true;
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), page);
    QCOMPARE(output.status, ImapSyncStatus::Ready);
    QCOMPARE(output.firstFetchedUid, 16ULL);
    QCOMPARE(output.nextFirstUid, 16ULL);
    QVERIFY(output.pageComplete && output.messages.isEmpty());
    QVERIFY(output.selectedFolder && output.selectedFolder->uidValidity == 777);
    QCOMPARE(auditCount(fixture.transcript(), "PAGE_SEARCH"), 0);
    QCOMPARE(auditCount(fixture.transcript(), "UID_FETCH"), 0);
    verifySafeAudit(fixture, false);
  }

  void forwardPagesCrossUidGaps_data() {
    QTest::addColumn<quint64>("start");
    QTest::addColumn<quint64>("next");
    QTest::addColumn<QList<quint64>>("uids");
    QTest::newRow("more") << 8ULL << 800002ULL << QList<quint64>{1000, 800001};
    QTest::newRow("last") << 800002ULL << 900001ULL << QList<quint64>{800009};
    QTest::newRow("empty") << 800010ULL << 900001ULL << QList<quint64>{};
  }

  void forwardPagesCrossUidGaps() {
    QFETCH(quint64, start);
    QFETCH(quint64, next);
    QFETCH(QList<quint64>, uids);
    ImapServerFixture fixture(QStringLiteral("sparse"));
    QVERIFY(fixture.ready());
    ImapPageRequest page{QStringLiteral("INBOX"), ImapPageMode::StartingAtUid, start, 2, 777};
    page.forward = true;
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), page);
    QCOMPARE(output.status, ImapSyncStatus::Ready);
    QCOMPARE(output.firstFetchedUid, start);
    QCOMPARE(output.nextFirstUid, next);
    QCOMPARE(output.pageComplete, next == output.selectedFolder->uidNext);
    QCOMPARE(output.messages.size(), uids.size());
    for (qsizetype i = 0; i < uids.size(); ++i)
      QCOMPARE(output.messages[i].uid, uids[i]);
    QCOMPARE(auditCount(fixture.transcript(), "PAGE_SEARCH"), 1);
    verifySafeAudit(fixture, !uids.isEmpty());
  }

  void sparseContinuationRespectsFirstSelection() {
    ImapServerFixture fixture(QStringLiteral("sparse"));
    QVERIFY(fixture.ready());
    ImapPageRequest page{QStringLiteral("INBOX"), ImapPageMode::StartingAtUid, 8, 2, 777};
    page.forward = true;
    page.forwardLimit = 800001;
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), page);
    QCOMPARE(output.status, ImapSyncStatus::Ready);
    QCOMPARE(output.nextFirstUid, page.forwardLimit);
    QCOMPARE(output.messages.size(), 1);
    QCOMPARE(output.messages.first().uid, 1000ULL);
    QVERIFY(!output.pageComplete);
  }

  void incompleteForwardPagesFail_data() {
    QTest::addColumn<QString>("mode");
    for (const auto *kind : {"sparse-missing", "sparse-foreign", "sparse-duplicate",
                              "sparse-short", "sparse-stall", "sparse-refused", "sparse-fetch-refused"})
      QTest::newRow(kind) << QString::fromLatin1(kind);
  }

  void incompleteForwardPagesFail() {
    QFETCH(QString, mode);
    ImapServerFixture fixture(mode);
    QVERIFY(fixture.ready());
    ImapPageRequest page{QStringLiteral("INBOX"), ImapPageMode::StartingAtUid, 8, 2, 777};
    page.forward = true;
    page.budgetMs = mode == u"sparse-stall" ? 900 : 60000;
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), page);
    QVERIFY(output.status != ImapSyncStatus::Ready);
    QCOMPARE(output.status == ImapSyncStatus::TimedOut, mode == u"sparse-stall");
    QVERIFY(output.messages.isEmpty() && !output.nextFirstUid);
    verifySafeAudit(fixture, false);
  }

  void numericUidWindowNeverWidensAcrossGaps() {
    ImapServerFixture fixture(QStringLiteral("implicit"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto output = CamelImapAdapter().sync(
        pinnedEndpoint(fixture), QByteArray(password),
        ImapPageRequest{QStringLiteral("INBOX"),
                        ImapPageMode::StartingAtUid, 3, 5});
    QVERIFY2(output.status == ImapSyncStatus::Ready,
             qPrintable(fixture.transcript()));
    QCOMPARE(output.messages.size(), 2);
    QCOMPARE(output.messages[0].uid, quint64(3));
    QCOMPARE(output.messages[1].uid, quint64(7));
    QCOMPARE(output.messages[1].systemFlags,
             quint32(ImapMessageSeen | ImapMessageAnswered));
    QCOMPARE(output.nextFirstUid, quint64(8));
    QVERIFY(!output.pageComplete);
    QVERIFY(fixture.transcript().contains(QStringLiteral("UID_FETCH 3:7")));
    verifySafeAudit(fixture);
  }

  void changedValidityReplacesStaleCursorInTheSameConnection() {
    ImapServerFixture fixture(QStringLiteral("uidvalidity-change"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto output = CamelImapAdapter().sync(
        pinnedEndpoint(fixture), QByteArray(password),
        ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::StartingAtUid,
                        4, 3, 777});
    QCOMPARE(output.status, ImapSyncStatus::Ready);
    QVERIFY(output.selectedFolder);
    QCOMPARE(output.selectedFolder->uidValidity, quint64(900));
    QCOMPARE(output.firstFetchedUid, quint64(13));
    QCOMPARE(output.nextFirstUid, quint64(16));
    QCOMPARE(output.messages.size(), 2);
    verifySafeAudit(fixture);
  }

  void changedCertificateBetweenProbeAndLoginPreventsAuthentication() {
    ImapServerFixture fixture(QStringLiteral("rotate-before-login"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto output = CamelImapAdapter().sync(
        pinnedEndpoint(fixture), QByteArray(password), {});
    QCOMPARE(output.status, ImapSyncStatus::CertificateChanged);
    const auto transcript = fixture.transcript();
    QCOMPARE(auditCount(transcript, "CONNECT"), 2);
    QCOMPARE(auditCount(transcript, "AUTH"), 0);
    QVERIFY(output.messages.isEmpty());
  }

  void repeatedManualRefreshRechecksRecentFlags_data() {
    QTest::addColumn<bool>("startTls");
    QTest::newRow("implicit") << false;
    QTest::newRow("starttls") << true;
  }

  void repeatedManualRefreshRechecksRecentFlags() {
    QFETCH(bool, startTls);
    ImapServerFixture fixture(startTls ? QStringLiteral("refresh-starttls")
                                       : QStringLiteral("refresh"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto endpoint = pinnedEndpoint(
        fixture, startTls ? ImapTransportSecurity::StartTlsRequired
                          : ImapTransportSecurity::ImplicitTls);
    CamelImapAdapter adapter;
    const auto first = adapter.sync(endpoint, QByteArray(password), {});
    QCOMPARE(first.status, ImapSyncStatus::Ready);
    QCOMPARE(first.messages.size(), 5);
    QCOMPARE(first.messages[2].keywords, QStringList{"$project"});
    QVERIFY(!(first.messages.last().systemFlags & ImapMessageSeen));
    const auto next = adapter.sync(endpoint, QByteArray(password),
        ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::StartingAtUid,
                        first.nextFirstUid, 3, 777});
    QVERIFY2(next.status == ImapSyncStatus::Ready, qPrintable(next.diagnosticCode));
    QCOMPARE(next.firstFetchedUid, quint64(13));
    QCOMPARE(next.messages.size(), 2);
    QVERIFY(next.messages.first().systemFlags & ImapMessageFlagged);
    QVERIFY(next.messages.last().systemFlags & ImapMessageSeen);
    const auto transcript = fixture.transcript();
    QVERIFY(!transcript.contains("VIOLATION"));
    QCOMPARE(auditCount(transcript, "AUTH"), 2);
    QCOMPARE(auditCount(transcript, "UID_FETCH"), 2);
  }

  void atomFlags_data() {
    QTest::addColumn<QString>("mode");
    for (auto mode : {"header-atoms", "cached-atoms", "flags-atoms"})
      QTest::newRow(mode) << QString::fromLatin1(mode);
  }

  void atomFlags() {
    QFETCH(QString, mode);
    ImapServerFixture fixture(mode);
    QVERIFY(fixture.ready());
    ImapPageRequest request;
    request.expectedUidValidity = 777;
    if (mode == u"cached-atoms")
      request.refreshUids = {3, 5, 14};
    if (mode == u"flags-atoms")
      request.flags = FlagRequest{true, true, {FlagTarget{14, {}}}};
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), request);
    QCOMPARE(output.status, ImapSyncStatus::Ready);
    if (request.flags)
      QCOMPARE(output.flags.confirmed, QSet<quint64>{14});
    else if (!request.refreshUids.isEmpty())
      QVERIFY(output.refreshedFlags.value(3) & ImapMessageJunk);
    else {
      QCOMPARE(output.messages.size(), 5);
      for (const auto &message : output.messages) {
        QCOMPARE(message.systemFlags, quint32(ImapMessageSeen | ImapMessageFlagged));
        QVERIFY((message.keywords == QStringList{"+1", "[Junk]", "a+b", "a[b", "c++", "c]d"}));
      }
    }
  }

  void unencodedNamesPreserveAddresses() {
    ImapServerFixture fixture(QStringLiteral("header-8bit"));
    QVERIFY(fixture.ready());
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), {});
    QCOMPARE(output.status, ImapSyncStatus::Ready);
    QCOMPARE(output.messages.size(), 5);
    const auto &item = output.messages.front();
    QVERIFY(item.sender == u"S\ufffd <s@example.test>");
    QVERIFY(item.replyTo == QStringList{"J\ufffd <j@example.test>"});
    QVERIFY((item.to == QStringList{"T\ufffd <t@example.test>", "<>", "josé@example.test"}));
    QVERIFY(item.cc == QStringList{"C\ufffd <c@example.test>"});
    QVERIFY(output.messages[1].replyTo == QStringList{"<>"});
    QVERIFY(output.messages[2].to == QStringList{"<incomplete>"});
  }

  void repairedCommentsCannotHideRecipients() {
    ImapServerFixture fixture(QStringLiteral("header-comments"));
    QVERIFY(fixture.ready());
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), {});
    QCOMPARE(output.status, ImapSyncStatus::Ready);
    QCOMPARE(output.messages.size(), 5);
    for (const auto &item : output.messages) {
      QVERIFY(item.sender.contains(u"s@example.test"));
      using namespace HyprShelld::ReplyMessage;
      const Source source{.sender = item.sender, .to = item.to, .cc = item.cc, .replyTo = item.replyTo};
      const auto all = build("replyAll", source, {});
      const auto reply = build("reply", source, {});
      if (item.uid == 3 || item.uid == 7) {
        QVERIFY(item.to == QStringList{"<incomplete>"});
        QVERIFY(item.cc == QStringList{"<incomplete>"});
        QVERIFY(item.replyTo == QStringList{"<incomplete>"});
        QVERIFY(all.fields.isEmpty() && all.error.contains("recipient"));
        QVERIFY(reply.error.isEmpty() && reply.fields.value("to").toString().isEmpty());
      } else {
        QVERIFY(all.error.isEmpty());
        QVERIFY(reply.fields.value("to").toString().contains("r@example.test"));
        QCOMPARE(item.to.size(), item.uid == 14 ? 1 : 2);
        QCOMPARE(item.cc.size(), 2);
        QCOMPARE(item.replyTo.size(), item.uid == 14 ? 1 : 2);
        QVERIFY(item.to.first().contains(u"t@example.test"));
        QVERIFY(item.cc.first().contains(u"c@example.test"));
        QVERIFY(item.cc.last().contains(u"d@example.test"));
        if (item.uid != 14) {
          QVERIFY(item.to.last().contains(u"u@example.test"));
          QVERIFY(item.replyTo.last().contains(u"z@example.test"));
        }
      }
    }
  }

  void inboxSelectionOverridesList_data() {
    QTest::addColumn<QString>("mode");
    for (auto mode : {"inbox-empty", "inbox-lag", "inbox-missing", "inbox-unread", "body-lag"})
      QTest::newRow(mode) << QString::fromLatin1(mode);
  }

  void inboxSelectionOverridesList() {
    QFETCH(QString, mode);
    ImapServerFixture fixture(mode);
    QVERIFY(fixture.ready());
    ImapPageRequest request;
    request.expectedUidValidity = 777;
    if (mode == u"body-lag")
      request.body = BodyRequest{.uid = 15};
    else {
      request.forward = true;
      request.mode = ImapPageMode::StartingAtUid;
      request.firstUid = 14;
    }
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), request);
    QCOMPARE(output.status, ImapSyncStatus::Ready);
    QVERIFY(output.selectedFolder && output.selectedFolder->totalMessages == 5);
    QVERIFY(!output.selectedFolder->unreadMessages || *output.selectedFolder->unreadMessages <= 5);
    if (mode == u"inbox-missing") {
      QVERIFY(output.selectedFolder->unconfirmedRange);
      QVERIFY(output.nextFirstUid >= request.firstUid);
    } else {
      QCOMPARE(output.selectedFolder->uidNext, 16ULL);
      if (!request.body)
        QCOMPARE(output.messages.size(), 2);
    }
    if (mode != u"inbox-missing" && !request.body)
      verifySafeAudit(fixture);
  }

  void unusualHeadersRetainThePage() {
    ImapServerFixture fixture(QStringLiteral("header-unusual"));
    QVERIFY(fixture.ready());
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), {});
    QCOMPARE(output.status, ImapSyncStatus::Ready);
    QCOMPARE(output.messages.size(), 5);
    QCOMPARE(output.nextFirstUid, 16ULL);
    const auto &items = output.messages;
    QCOMPARE(items[0].uid, 3ULL);
    QCOMPARE(items[0].keywords.size(), 1);
    QVERIFY(items[0].replyTo == QStringList{"<incomplete>"});
    QCOMPARE(items[1].keywords.size(), 63); // Reserve space for $NotJunk.
    QVERIFY(items[1].systemFlags & ImapMessageNotJunk);
    QVERIFY(items[1].subject.isValidUtf16());
    QVERIFY(items[1].subject.size() >= 8191 && items[1].subject.size() <= 8192);
    QVERIFY(items[1].to == QStringList{"<incomplete>"});
    QCOMPARE(items[2].keywords.size(), 64);
    QVERIFY(items[2].systemFlags & ImapMessageFlagged);
    QVERIFY(items[2].systemFlags & ImapMessageSeen);
    QVERIFY(items[2].subject == u"Many fields");
    QVERIFY(items[3].subject == u"After large field");
    QVERIFY(items[3].sender == u"sender@example.test");
    QVERIFY(items[3].to == QStringList{"<incomplete>"});
    QVERIFY(items[3].systemFlags & ImapMessageFlagged);
    QCOMPARE(items[3].rfcSize, 1250ULL);
    QVERIFY(items[3].internalDateUtcMs > 0);
    QVERIFY(items[4].subject == u"Newest bounded message");
    QCOMPARE(items[4].uid, 15ULL);
    verifySafeAudit(fixture);
  }

  void oversizedReplyToNeverFallsBack() {
    ImapServerFixture fixture(QStringLiteral("header-oversized"));
    QVERIFY(fixture.ready());
    const auto output = CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), {});
    QCOMPARE(output.status, ImapSyncStatus::Ready);
    QCOMPARE(output.messages.size(), 5);
    QVERIFY(output.messages.last().replyTo == QStringList{"<incomplete>"});
    verifySafeAudit(fixture);
  }

  void malformedFetchRejectsTheWholeResult_data() {
    QTest::addColumn<QString>("mode");
    for (const auto *mode : {"malformed", "header-wrong-uid",
                             "header-duplicate"})
      QTest::newRow(mode) << QString::fromLatin1(mode);
  }

  void malformedFetchRejectsTheWholeResult() {
    QFETCH(QString, mode);
    ImapServerFixture fixture(mode);
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto output = CamelImapAdapter().sync(
        pinnedEndpoint(fixture), QByteArray(password),
        ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::Newest, 1, 2});
    QCOMPARE(output.status, ImapSyncStatus::MalformedResponse);
    QCOMPARE(output.diagnosticCode, QStringLiteral("malformed-response"));
    QVERIFY(output.folders.isEmpty());
    QVERIFY(output.messages.isEmpty());
    QVERIFY(!output.selectedFolder);
    verifySafeAudit(fixture, false);
  }

  void stalledFetchTimesOutAndLeavesNoPartialResult() {
    ImapServerFixture fixture(QStringLiteral("stall"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    QElapsedTimer elapsed;
    elapsed.start();
    const auto output =
        CamelImapAdapter(CamelImapAdapter::Options{250, 512}).sync(
            pinnedEndpoint(fixture), QByteArray(password),
            ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::Newest, 1,
                            2});
    QCOMPARE(output.status, ImapSyncStatus::TimedOut);
    QVERIFY2(elapsed.elapsed() < 3000, "timeout was not cancellation-bounded");
    QVERIFY(output.folders.isEmpty());
    QVERIFY(output.messages.isEmpty());
    verifySafeAudit(fixture, false);
  }

  void callerCancellationInterruptsAStalledFetch() {
    ImapServerFixture fixture(QStringLiteral("stall"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    std::unique_ptr<GCancellable, decltype(&g_object_unref)> cancellable(
        g_cancellable_new(), &g_object_unref);
    auto *cancelRef = G_CANCELLABLE(g_object_ref(cancellable.get()));
    std::thread cancelThread([cancelRef] {
      std::this_thread::sleep_for(std::chrono::milliseconds(150));
      g_cancellable_cancel(cancelRef);
      g_object_unref(cancelRef);
    });
    const auto output =
        CamelImapAdapter(CamelImapAdapter::Options{5000, 512}).sync(
            pinnedEndpoint(fixture), QByteArray(password),
            ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::Newest, 1,
                            2},
            cancellable.get());
    cancelThread.join();
    QCOMPARE(output.status, ImapSyncStatus::Cancelled);
    QVERIFY(output.folders.isEmpty());
    QVERIFY(output.messages.isEmpty());
    verifySafeAudit(fixture, false);
  }

  void authenticationIsAttemptedOnceAndDiagnosticsAreSecretFree() {
    ImapServerFixture fixture(QStringLiteral("reject"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    const auto output = CamelImapAdapter().sync(
        pinnedEndpoint(fixture), QByteArray(password),
        ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::Newest, 1, 2});
    QCOMPARE(output.status, ImapSyncStatus::AuthenticationRejected);
    QCOMPARE(output.diagnosticCode, QStringLiteral("authentication-rejected"));
    QVERIFY(!output.diagnosticCode.contains(QString::fromLatin1(password)));
    const auto transcript = fixture.transcript();
    QCOMPARE(auditCount(transcript, QStringLiteral("AUTH")), 1);
    QVERIFY(!transcript.contains(QString::fromLatin1(password)));
    QVERIFY(!transcript.contains(QStringLiteral("person@example.test")));
  }

  void readCachedFlags_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<QString>("variant");
    for (auto mode : {"cached-flags", "cached-none", "cached-failed", "cached-dropped",
                      "cached-changed", "cached-duplicate", "cached-unexpected", "cached-missing"})
      QTest::newRow(mode) << QString::fromLatin1(mode) << QString{};
    QTest::newRow("timeout") << QStringLiteral("cached-hang") << QStringLiteral("timeout");
    QTest::newRow("cancel") << QStringLiteral("cached-hang") << QStringLiteral("cancel");
    QTest::newRow("stale") << QStringLiteral("cached-flags") << QStringLiteral("stale");
  }

  void readCachedFlags() {
    QFETCH(QString, mode);
    QFETCH(QString, variant);
    ImapServerFixture fixture(mode);
    QVERIFY(fixture.ready());
    ImapPageRequest request;
    request.expectedUidValidity = variant == u"stale" ? 776 : 777;
    request.refreshUids = {3, 5, 14};
    auto *stop = g_cancellable_new();
    std::jthread cancel;
    if (variant == u"cancel")
      cancel = std::jthread([stop] {
        std::this_thread::sleep_for(std::chrono::milliseconds(1600));
        g_cancellable_cancel(stop);
      });
    const auto output = CamelImapAdapter({.timeoutMs = variant == u"timeout" ? 1600 : 10000})
                            .sync(pinnedEndpoint(fixture), QByteArray(password), request, stop);
    if (cancel.joinable())
      cancel.join();
    g_object_unref(stop);
    QVERIFY(output.messages.isEmpty());
    if (mode == u"cached-none" || (mode == u"cached-flags" && variant.isEmpty())) {
      QCOMPARE(output.status, ImapSyncStatus::Ready);
      QVERIFY(output.selectedFolder && output.selectedFolder->uidValidity == 777);
      if (mode == u"cached-none") {
        QVERIFY(output.refreshedFlags.isEmpty());
      } else {
        const auto all = ImapMessageSeen | ImapMessageFlagged | ImapMessageAnswered |
                         ImapMessageDeleted | ImapMessageJunk;
        QCOMPARE(output.refreshedFlags.size(), 2);
        QCOMPARE(output.refreshedFlags.value(3), quint32(all));
        QVERIFY(!output.refreshedFlags.contains(5));
        QVERIFY(output.refreshedFlags.contains(14) && !output.refreshedFlags.value(14));
      }
    } else {
      QVERIFY(output.status != ImapSyncStatus::Ready);
      QVERIFY(output.refreshedFlags.isEmpty() && !output.selectedFolder);
      if (mode == u"cached-dropped")
        QVERIFY(output.status == ImapSyncStatus::ProtocolError ||
                output.status == ImapSyncStatus::MalformedResponse);
      if (variant == u"timeout")
        QCOMPARE(output.status, ImapSyncStatus::TimedOut);
      if (variant == u"cancel")
        QCOMPARE(output.status, ImapSyncStatus::Cancelled);
    }
    verifySafeAudit(fixture, false);
    QCOMPARE(auditCount(fixture.transcript(), "UID_FETCH"), 0);
    QCOMPARE(auditCount(fixture.transcript(), "FLAG_REFRESH"), variant == u"stale" ? 0 : 1);
  }

  void rejectUnsafeFlagRefresh() {
    ImapServerFixture fixture(QStringLiteral("cached-flags"));
    QVERIFY(fixture.ready());
    ImapPageRequest request;
    const auto rejected = [&] {
      const auto result = CamelImapAdapter().sync(pinnedEndpoint(fixture), QByteArray(password), request);
      QVERIFY(result.status == ImapSyncStatus::Invalid && result.refreshedFlags.isEmpty());
    };
    request.refreshUids = {3};
    rejected();
    request.expectedUidValidity = 777;
    request.refreshUids = {0};
    rejected();
    request.refreshUids = {3, 3};
    rejected();
    request.refreshUids = {quint64(1) << 32};
    rejected();
    request.refreshUids.clear();
    for (int i = 1; i <= 201; ++i)
      request.refreshUids.append(i);
    rejected();
    request.refreshUids = {3};
    request.inventoryOnly = true;
    rejected();
    QCOMPARE(auditCount(fixture.transcript(), "AUTH"), 0);
  }

  void explicitRefreshReachesTheWindowThroughEmail1_data() {
    QTest::addColumn<QString>("mode");
    QTest::newRow("reader") << QStringLiteral("body");
    QTest::newRow("unusual") << QStringLiteral("flags-unusual");
    QTest::newRow("mark-read") << QStringLiteral("flags");
    QTest::newRow("read-only") << QStringLiteral("flags-readonly");
    QTest::newRow("archive-and-undo") << QStringLiteral("move");
    QTest::newRow("move-denied") << QStringLiteral("move-denied");
  }

  void explicitRefreshReachesTheWindowThroughEmail1() {
    QFETCH(QString, mode);
    ImapServerFixture fixture(mode);
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    EmailStorage storage(directory.filePath("mail"));
    QVERIFY(storage.open().ok());
    auto id = [] { return QUuid::createUuid().toString(QUuid::WithoutBraces); };
    const EmailProfileBinding binding{
        .profileId = id(), .accountId = id(), .serviceConnectionId = id(),
        .providerId = "proton", .displayName = "Test mailbox",
        .adapterKind = "proton-mail-bridge", .bindingReceipt = id(),
        .bindingGeneration = 2, .activationState = "active"};
    QVERIFY(storage.reconcileProfile(binding).ok());
    auto backend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, id());
    auto app = QDBusConnection::connectToBus(QDBusConnection::SessionBus, id());
    const auto disconnectBuses = qScopeGuard([&] {
      app.unregisterService("org.hyprshelld.EmailApp1");
      backend.unregisterService(emailBusName);
      QDBusConnection::disconnectFromBus(backend.name());
      QDBusConnection::disconnectFromBus(app.name());
    });
    std::atomic_int requests = 0;
    // Substitute only the installed process identities and the account lease.
    // The wire adaptor, sync worker, encrypted IMAP connection and store are real.
    ImapSyncCoordinator coordinator(storage, {
        .acquireLease = [&, endpoint = pinnedEndpoint(fixture)](
            HyprShelld::EmailCredentialLease::Request request, int) {
          EmailCredentialLeaseResult lease;
          ++requests;
          lease.granted = true;
          lease.requestId = request.requestId;
          lease.profileId = request.profileId;
          lease.bindingReceipt = request.bindingReceipt;
          lease.bindingGeneration = request.bindingGeneration;
          lease.role = request.role;
          lease.credentialGeneration = id();
          lease.endpoint = {"imap", endpoint.host, endpoint.port, "tls",
                            endpoint.certificateSha256};
          lease.audience = HyprShelld::EmailCredentialLease::canonicalEndpointAuthority(
              lease.endpoint, request.role);
          lease.loginName = endpoint.loginName;
          lease.secret = SecureLeaseBytes(QByteArray(password));
          lease.expiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 60000;
          return lease;
        },
        .sync = [](const MailEndpoint &endpoint, QByteArray secret,
                   const ImapPageRequest &request, GCancellable *cancel) {
          return CamelImapAdapter().sync(endpoint, std::move(secret), request, cancel);
        }}, {});
    EmailEngineService service(storage, nullptr, [&](const QString &peer) {
      return peer == app.baseService();
    });
    service.setSyncRuntime(
        [&](auto profile, auto target, auto done) {
          return coordinator.request(std::move(profile), std::move(done), std::move(target));
        },
        [&](auto profileId) { coordinator.cancel(profileId); });
    Email1Adaptor adaptor(&service);
    QVERIFY(backend.registerObject(emailObjectPath, &service, QDBusConnection::ExportAdaptors));
    QVERIFY(backend.registerService(emailBusName));
    QVERIFY(app.registerService("org.hyprshelld.EmailApp1"));
    QSignalSpy changes(&service, &EmailEngineService::MailboxChanged);
    QString attachmentId;
    QString replyId;
    QString changedId;
    const int completedRequests = mode == u"move" ? 3 : 2;
    for (bool cached : {false, true}) {
      if (cached) {
        storage.close();
        QVERIFY(storage.open().ok());
      }
      HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const QString &owner) {
        return owner == backend.baseService();
      });
      client.start();
      QTRY_VERIFY(client.available());
      client.selectProfile(binding.profileId);
      QTRY_VERIFY(!client.busy());
      QCOMPARE(requests.load(), cached ? completedRequests : 0);
      if (!cached) {
        QVERIFY(client.messages().isEmpty());
        client.synchronize(binding.profileId);
        QTRY_VERIFY_WITH_TIMEOUT(!client.errorMessage().isEmpty() ||
                                 (!changes.isEmpty() && changes.last().at(1).toString() == u"metadata-ready"),
                                 20000);
        QVERIFY2(client.errorMessage().isEmpty(), qPrintable(client.errorMessage()));
        QCOMPARE(changes.last().at(1).toString(), QStringLiteral("metadata-ready"));
      }
      QTRY_COMPARE(client.folders().size(), 8);
      QTRY_COMPARE(client.messages().size(), 5);
      QCOMPARE(client.messages().first().toMap().value("subject").toString(),
               QStringLiteral("Newest bounded message"));
      const auto header = client.messages().first().toMap();
      if (mode.startsWith(u"move")) {
        QTRY_VERIFY(!client.busy());
        const auto counts = [&](int unread, int archive) {
          int found = 0;
          for (const auto &entry : client.folders()) {
            const auto folder = entry.toMap();
            const auto role = folder.value("role").toString();
            if (role == u"inbox" || role == u"archive") {
              ++found;
              QVERIFY(folder.value("unreadKnown").toBool());
              QCOMPARE(folder.value("unread").toInt(), role == u"inbox" ? unread : archive);
              QCOMPARE(folder.value("total").toInt(), role == u"inbox" ? 5 - archive : archive);
            }
          }
          QCOMPARE(found, 2);
        };
        counts(2, 0);
        if (!cached) {
          const QStringList ids{header.value("messageId").toString(),
                                client.messages().at(1).toMap().value("messageId").toString()};
          QVERIFY(client.organizationActions(ids).contains(QStringLiteral("archive")));
          QSignalSpy finished(&client, &HyprShelld::EmailClient::organizationFinished);
          client.organizeMessages(ids, QStringLiteral("archive"), {});
          QVERIFY(client.organizing());
          QCOMPARE(client.messages().size(), 5);
          QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 15000);
          QTRY_VERIFY(!client.busy());
          QCOMPARE(finished.first().at(0).toString(), QStringLiteral("archive"));
          if (mode == u"move-denied") {
            QCOMPARE(finished.first().at(1).toStringList(), ids);
            QVERIFY(!finished.first().at(2).toString().isEmpty());
            QCOMPARE(finished.first().at(4).toInt(), 0);
            QVERIFY(!client.canUndoOrganization());
          } else {
            QVERIFY2(finished.first().at(1).toStringList().isEmpty(),
                     qPrintable(finished.first().at(2).toString() + fixture.transcript()));
            QCOMPARE(finished.first().at(4).toInt(), 2);
            QCOMPARE(client.messages().size(), 3);
            counts(0, 2);
            QVERIFY(client.canUndoOrganization());
            client.undoOrganization();
            QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, 15000);
            QTRY_VERIFY(!client.busy());
            QCOMPARE(finished.last().at(0).toString(), QStringLiteral("undo"));
            QVERIFY2(finished.last().at(1).toStringList().isEmpty(),
                     qPrintable(finished.last().at(2).toString() + fixture.transcript()));
            QCOMPARE(finished.last().at(4).toInt(), 2);
            QVERIFY(!client.canUndoOrganization());
          }
        }
        counts(2, 0);
        QCOMPARE(client.messages().size(), 5);
        QVERIFY(client.messages().at(1).toMap().value("flagged").toBool());
        QCOMPARE(requests.load(), completedRequests);
        continue;
      }
      if (mode != u"body") {
        const bool denied = mode == u"flags-readonly";
        QTRY_VERIFY(!client.busy());
        if (!cached) {
          QCOMPARE(requests.load(), 1);
          QVERIFY(header.value("unread").toBool());
          changedId = header.value("messageId").toString();
          QSignalSpy finished(&client, &HyprShelld::EmailClient::messageFlagsFinished);
          client.setMessageFlag({changedId}, QStringLiteral("read"));
          QVERIFY(client.changingFlags());
          QCOMPARE(client.messages().first().toMap(), header);
          QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 15000);
          QCOMPARE(finished.first().at(0).toString(), QStringLiteral("read"));
          const auto failed = finished.first().at(1).toStringList();
          const auto error = finished.first().at(2).toString();
          QCOMPARE(failed, denied ? QStringList{changedId} : QStringList{});
          QCOMPARE(!error.isEmpty(), denied);
          QTRY_VERIFY(!client.busy());
        }
        // Read the same row via a new client and reopened store on the
        // second pass. No implicit retry or extra sync can mask a lost write.
        QCOMPARE(requests.load(), 2);
        QCOMPARE(client.messages().size(), 5);
        const auto newest = client.messages().first().toMap();
        QCOMPARE(newest.value("messageId").toString(), changedId);
        QCOMPARE(newest.value("unread").toBool(), denied);
        const auto other = client.messages().at(1).toMap();
        QVERIFY(other.value("unread").toBool() && other.value("flagged").toBool());
        const auto folders = client.folders();
        const auto inbox = std::ranges::find_if(folders, [&](const auto &folder) {
          return folder.toMap().value("folderId").toString() == client.activeFolder();
        });
        QVERIFY(inbox != folders.end());
        QVERIFY(inbox->toMap().value("unreadKnown").toBool());
        QCOMPARE(inbox->toMap().value("unread").toInt(), denied ? 2 : 1);
        continue;
      }
      QVERIFY(header.value("unread").toBool());
      QVERIFY(!header.contains("body"));
      QVERIFY(!header.contains("plainText"));
      QVERIFY(!header.contains("htmlText"));
      QCOMPARE(requests.load(), cached ? 2 : 1);
      client.selectMessage(header.value("messageId").toString());
      QTRY_COMPARE_WITH_TIMEOUT(client.reading().value("state").toString(),
                                cached ? QStringLiteral("cached") : QStringLiteral("loaded"), 10000);
      QCOMPARE(client.reading().value("plainText").toString(),
               QStringLiteral("Café notes\nA quiet morning."));
      const auto html = client.reading().value("htmlText").toString();
      QVERIFY(html.contains(u"Café"));
      QVERIFY(!html.contains(u"script", Qt::CaseInsensitive));
      QVERIFY(!html.contains(u"example.test"));
      QCOMPARE(client.messages().first().toMap(), header);
      const auto files = client.reading().value("attachments").toList();
      QCOMPARE(files.size(), 1);
      const auto file = files.first().toMap();
      QCOMPARE(file.value("name").toString(), QStringLiteral("private.txt"));
      QVERIFY(file.value("downloadable").toBool());
      QVERIFY(!file.value("encodedSize").toBool());
      QCOMPARE(file.value("size").toLongLong(), 21);
      QVERIFY(!file.contains("data") && !file.contains("section"));
      QVERIFY(client.receivedStore()->property("items").toList().isEmpty());
      QCOMPARE(requests.load(), 2);
      QVERIFY(client.reading().value("replyReady").toBool());
      const auto scope = client.reading().value("sourceScope").toString();
      QVERIFY(!scope.isEmpty());
      QSignalSpy drafts(&client, &HyprShelld::EmailClient::draftFinished);
      if (!cached) {
        attachmentId = file.value("id").toString();
        QVERIFY(!QUuid::fromString(attachmentId).isNull());
        client.requestDraft("replyAll", scope, {{"messageId", header.value("messageId")},
                                                {"fileIds", QVariantList{}}});
        QTRY_COMPARE(drafts.size(), 1);
        QCOMPARE(drafts.last().at(3).toString(), "");
        const auto reply = drafts.last().at(2).toMap();
        replyId = reply.value("draftId").toString();
        QVERIFY(!QUuid(replyId).isNull());
        QVERIFY(reply.value("to").toString().contains("jo@example.test"));
        QVERIFY(reply.value("to").toString().contains("help@example.test"));
        QVERIFY(reply.value("cc").toString().contains("ash@example.test"));
        QVERIFY(reply.value("bcc").toString().isEmpty());
        QVERIFY(reply.value("plainBody").toString().contains("> Café notes\n> A quiet morning."));
        const auto stored = storage.readDraft({binding.profileId, binding.bindingReceipt, 2}, replyId);
        QVERIFY(stored.ok());
        QCOMPARE(stored.draft.inReplyTo, "<newest-15@example.test>");
        QCOMPARE(stored.draft.references, "<welcome-3@example.test> <review-14@example.test> <newest-15@example.test>");
      } else {
        client.requestDraft("get", scope, {{"draftId", replyId}});
        QTRY_COMPARE(drafts.size(), 1);
        QCOMPARE(drafts.last().at(3).toString(), "");
        QVERIFY(drafts.last().at(2).toMap().value("interrupted").toBool());
        QCOMPARE(file.value("id").toString(), attachmentId);
        QCOMPARE(auditCount(fixture.transcript(), "PEEK"), 2);
        client.downloadAttachment(attachmentId);
        QTRY_COMPARE_WITH_TIMEOUT(client.transfer().value("state").toString(),
                                  QStringLiteral("ready"), 10000);
        const auto saved = client.receivedStore()->property("items").toList();
        QCOMPARE(saved.size(), 1);
        QCOMPARE(saved.first().toMap().value("id").toString(), attachmentId);
        QCOMPARE(saved.first().toMap().value("size").toLongLong(), 21);
        QVERIFY(!saved.first().toMap().contains("data"));
        QCOMPARE(client.messages().first().toMap(), header);
        client.requestDraft("forward", scope, {{"messageId", header.value("messageId")},
                                               {"fileIds", QVariantList{attachmentId}}});
        QTRY_COMPARE(drafts.size(), 2);
        QCOMPARE(drafts.last().at(3).toString(), "");
        const auto forward = drafts.last().at(2).toMap();
        const auto stored = storage.readDraft({binding.profileId, binding.bindingReceipt, 2},
                                              forward.value("draftId").toString());
        QVERIFY(stored.ok() && stored.draft.interrupted && stored.draft.inReplyTo.isEmpty());
        QVERIFY(!stored.draft.plainBody.contains("private@example.test"));
        QVERIFY(stored.draft.attachments && stored.draft.attachments->size() == 1);
        QVERIFY(stored.draft.attachments->first().data);
        QCOMPARE(stored.draft.attachments->first().data->size(), 21);
        QVERIFY(stored.draft.attachments->first().id != attachmentId);
      }
      client.selectMessage({});
      QVERIFY(client.reading().isEmpty());
      QVERIFY(client.receivedStore()->property("items").toList().isEmpty());
    }
    if (mode.startsWith(u"move")) {
      const auto transcript = fixture.transcript();
      QVERIFY2(!transcript.contains("VIOLATION"), qPrintable(transcript));
      QCOMPARE(auditCount(transcript, "UID_MOVE"), completedRequests - 1);
      QCOMPARE(auditCount(transcript, "UID_FETCH"), 1);
      QCOMPARE(auditCount(transcript, "AUTH"), completedRequests);
      return;
    }
    if (mode != u"body") {
      verifySafeAudit(fixture, true, 2);
      const auto transcript = fixture.transcript();
      const int writes = mode == u"flags-readonly" ? 0 : 1;
      QCOMPARE(auditCount(transcript, "FLAG_STORE"), writes);
      QCOMPARE(auditCount(transcript, "FLAG_STORE 15 +\\Seen"), writes);
      QCOMPARE(auditCount(transcript, "FLAG_VERIFY"), writes);
      return;
    }
    QCOMPARE(requests.load(), 3);
    verifySafeAudit(fixture, true, 3);
    const auto transcript = fixture.transcript();
    QCOMPARE(auditCount(transcript, "STRUCTURE"), 2);
    QCOMPARE(auditCount(transcript, "PEEK"), 3);
    QCOMPARE(auditCount(transcript, "PEEK 2"), 1);
  }

  void invalidEndpointAndBoundsNeverReachTheNetwork() {
    ImapServerFixture fixture(QStringLiteral("implicit"));
    QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
    auto endpoint = pinnedEndpoint(fixture);
    ImapPageRequest request;
    request.body = BodyRequest{.uid = 15};
    QCOMPARE(CamelImapAdapter().sync(endpoint, QByteArray(password), request).status,
             ImapSyncStatus::Invalid);
    request.expectedUidValidity = 777;
    request.body->uid = 0;
    QCOMPARE(CamelImapAdapter().sync(endpoint, QByteArray(password), request).status,
             ImapSyncStatus::Invalid);
    endpoint.host = QStringLiteral("localhost");
    QCOMPARE(CamelImapAdapter().sync(
                 endpoint, QByteArray(password),
                 ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::Newest,
                                 1, 2})
                 .status,
             ImapSyncStatus::Invalid);
    QCOMPARE(CamelImapAdapter().sync(
                 pinnedEndpoint(fixture), QByteArray(password),
                 ImapPageRequest{QStringLiteral("INBOX"), ImapPageMode::Newest,
                                 1, 201})
                 .status,
             ImapSyncStatus::Invalid);
    QCOMPARE(auditCount(fixture.transcript(), QStringLiteral("AUTH")), 0);
  }

private:
  std::unique_ptr<ImapServerFixture> trustedFixture_;
};

QTEST_GUILESS_MAIN(EmaildImapSyncTest)

#include "emaild_imap_sync_test.moc"
