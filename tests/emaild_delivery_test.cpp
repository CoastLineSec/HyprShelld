#include "emaild/email_storage.h"
#include "emaild/outbound_message.h"

#include <QByteArrayList>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <optional>

using namespace HyprShelld::Emaild;
using namespace Qt::StringLiterals;

namespace {

QString id() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

constexpr int drop = -1;
constexpr int silence = 0;

// A synchronous, loopback-only peer. The script changes the second RCPT,
// the reply to DATA, or the acknowledgement after the final dot.
struct Exchange {
  QByteArrayList commands;
  QByteArray received;
  std::optional<SubmissionOutcome> outcome;

  static QByteArray transfer(QTcpSocket &from, QTcpSocket &to,
                             const QByteArray &bytes) {
    if (from.write(bytes) != bytes.size())
      return {};
    while (from.bytesToWrite())
      if (!from.waitForBytesWritten(2000))
        return {};
    while (to.bytesAvailable() < bytes.size())
      if (!to.waitForReadyRead(2000))
        return {};
    return to.readAll();
  }

  void submit(const OutboundMessage &message, int recipient = 250,
              int data = 354, int final = 250) {
    QTcpServer server;
    QTcpSocket client;
    server.setProxy(QNetworkProxy::NoProxy);
    client.setProxy(QNetworkProxy::NoProxy);
    QVERIFY(server.listen(QHostAddress::LocalHost));
    client.connectToHost(QHostAddress::LocalHost, server.serverPort());
    QVERIFY(client.waitForConnected(2000));
    QVERIFY(server.hasPendingConnections() || server.waitForNewConnection(2000));
    auto *peer = server.nextPendingConnection();
    QVERIFY(peer && peer->peerAddress().isLoopback());
    server.close();

    const auto reply = [&](int code) -> std::optional<int> {
      if (code == drop || code == silence) {
        if (code == drop)
          peer->abort();
        if (client.waitForReadyRead(code == drop ? 2000 : 25))
          return {};
        if (client.error() != (code == drop ? QAbstractSocket::RemoteHostClosedError
                                            : QAbstractSocket::SocketTimeoutError))
          return {};
        return 0;
      }
      const auto line = transfer(*peer, client, QByteArray::number(code) + " fixture\r\n");
      if (!line.endsWith("\r\n"))
        return {};
      return line.left(3).toInt();
    };
    const auto command = [&](const QByteArray &line, int code) -> std::optional<int> {
      const auto request = transfer(client, *peer, line + "\r\n");
      if (!request.endsWith("\r\n") || request.count('\n') != 1)
        return {};
      commands.append(request.chopped(2));
      return reply(code);
    };

    QVERIFY(reply(220) == 220);
    QVERIFY(command("EHLO client.test", 250) == 250);
    QVERIFY(command("MAIL FROM:<" + message.sender.toUtf8() + ">", 250) == 250);
    for (qsizetype i = 0; i < message.recipients.size(); ++i) {
      const auto code = command("RCPT TO:<" + message.recipients[i].toUtf8() + ">",
                                i == 1 ? recipient : 250);
      QVERIFY(code);
      if (*code != 250) {
        outcome = smtpOutcome(SubmissionPhase::BeforeData, *code);
        return;
      }
    }
    const auto ready = command("DATA", data);
    QVERIFY(ready);
    if (*ready != 354) {
      outcome = smtpOutcome(SubmissionPhase::BeforeData, *ready);
      return;
    }

    QVERIFY(message.mime.endsWith("\r\n"));
    auto payload = message.mime;
    payload.replace("\r\n.", "\r\n..");
    received = transfer(client, *peer, payload + ".\r\n");
    QVERIFY(received.endsWith("\r\n.\r\n"));
    received.chop(3);
    QVERIFY(!received.contains("\r\n.\r\n"));
    received.replace("\r\n..", "\r\n.");
    const auto result = reply(final);
    QVERIFY(result);
    outcome = smtpOutcome(SubmissionPhase::AwaitingAcceptance, *result);
  }
};

} // namespace

class EmaildDeliveryTest final : public QObject {
  Q_OBJECT

private slots:
  void scriptedSubmission_data() {
    QTest::addColumn<int>("recipient");
    QTest::addColumn<int>("dataReply");
    QTest::addColumn<int>("finalReply");
    QTest::addColumn<SubmissionOutcome>("expected");
    using enum SubmissionOutcome;
    QTest::newRow("accepted") << 250 << 354 << 250 << Accepted;
    QTest::newRow("partial-temporary") << 450 << 354 << 250 << TemporaryFailure;
    QTest::newRow("partial-permanent") << 550 << 354 << 250 << Rejected;
    QTest::newRow("drop-before-data") << 250 << drop << 250 << TemporaryFailure;
    QTest::newRow("timeout-before-data") << 250 << silence << 250 << TemporaryFailure;
    QTest::newRow("temporary-after-data") << 250 << 354 << 451 << TemporaryFailure;
    QTest::newRow("permanent-after-data") << 250 << 354 << 554 << Rejected;
    QTest::newRow("drop-after-data") << 250 << 354 << drop << Unknown;
    QTest::newRow("timeout-after-data") << 250 << 354 << silence << Unknown;
    QTest::newRow("unexpected-after-data") << 250 << 354 << 354 << Unknown;
  }

  void scriptedSubmission() {
    QFETCH(int, recipient);
    QFETCH(int, dataReply);
    QFETCH(int, finalReply);
    QFETCH(SubmissionOutcome, expected);
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    const EmailProfileBinding profile{.profileId = id(),
                                      .accountId = id(),
                                      .serviceConnectionId = id(),
                                      .providerId = u"fixture"_s,
                                      .displayName = u"Studio"_s,
                                      .adapterKind = u"fastmail-jmap-mail"_s,
                                      .bindingReceipt = id(),
                                      .bindingGeneration = 1,
                                      .activationState = u"active"_s};
    const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    const auto sender = HyprShelld::EmailIdentity::make(u"studio", u"studio@example.test");
    QVERIFY(sender);
    QVERIFY(storage.replaceIdentities(scope, {*sender}, true).ok());
    const LocalDraft draft{.draftId = id(),
                           .to = u"Avery <avery@example.test>"_s,
                           .cc = u"morgan@example.test"_s,
                           .bcc = u"Records <records@example.test>"_s,
                           .subject = u"Re: Print workshop"_s,
                           .plainBody = u"See the attached proof."_s,
                           .attachments = QVector<DraftAttachment>{
                               {id(), u"proof.bin"_s, QByteArray("proof\0", 6)}},
                           .inReplyTo = u"<parent@example.test>"_s,
                           .references = u"<root@example.test> <parent@example.test>"_s,
                           .identityId = sender->id,
                           .identitySpecified = true};
    QVERIFY(storage.saveDraft(scope, draft).ok());
    const DraftSelection selection{draft.draftId, 1};
    const auto key = storage.queueDraft(scope, selection).entry.outboxId;
    QVERIFY(!key.isEmpty());
    const auto attempt = storage.beginSubmission(scope, key);
    QVERIFY2(attempt.ok(), qPrintable(attempt.detail));
    QVERIFY(!attempt.attemptId.isEmpty());
    QCOMPARE(storage.snapshot().profiles.first().unknownOutbox, 1ULL);
    QVERIFY(!storage.beginSubmission(scope, key).ok());
    QVERIFY(!storage.cancelOutbox(scope, key).ok());
    QVERIFY(!storage.retryOutbox(scope, key).ok());

    Exchange exchange;
    exchange.submit(attempt.message, recipient, dataReply, finalReply);
    QVERIFY(exchange.outcome);
    QCOMPARE(*exchange.outcome, expected);
    QByteArrayList commands{"EHLO client.test", "MAIL FROM:<studio@example.test>",
                            "RCPT TO:<avery@example.test>", "RCPT TO:<morgan@example.test>"};
    if (recipient == 250)
      commands << "RCPT TO:<records@example.test>" << "DATA";
    QCOMPARE(exchange.commands, commands);
    if (recipient == 250 && dataReply == 354) {
      QCOMPARE(exchange.received, attempt.message.mime);
      QVERIFY(!exchange.received.contains("records@example.test"));
      QVERIFY(!exchange.received.contains("Records"));
      QVERIFY(!exchange.received.toLower().contains("\r\nbcc:"));
      QVERIFY(exchange.received.contains("In-Reply-To: <parent@example.test>"));
      QVERIFY(exchange.received.contains(QByteArray("proof\0", 6).toBase64()));
    } else {
      QVERIFY(exchange.received.isEmpty());
    }

    QVERIFY(storage.finishSubmission(scope, key, attempt.attemptId, *exchange.outcome).ok());
    storage.close();
    QVERIFY(storage.open().ok());
    QVERIFY(!storage.beginSubmission(scope, key).ok());
    QVERIFY(!storage.finishSubmission(scope, key, attempt.attemptId,
                                      SubmissionOutcome::TemporaryFailure).ok());
    if (expected == SubmissionOutcome::Rejected) {
      const auto pending = storage.listOutbox(scope, 0);
      QCOMPARE(pending.entries.size(), 1);
      QCOMPARE(pending.entries.first().state, u"user-action");
      QVERIFY(!storage.retryOutbox(scope, key).ok());
      QVERIFY(storage.cancelOutbox(scope, key).ok());
      QVERIFY(!storage.queueDraft(scope, selection).ok());
      const auto restored = storage.readDraft(scope, draft.draftId);
      QVERIFY(restored.ok());
      QCOMPARE(restored.draft.bcc, draft.bcc);
      QCOMPARE(restored.draft.attachmentCount, 1U);
      return;
    }
    if (expected == SubmissionOutcome::TemporaryFailure) {
      const auto pending = storage.listOutbox(scope, 0);
      QCOMPARE(pending.entries.size(), 1);
      QCOMPARE(pending.entries.first().state, u"retryable");
      QCOMPARE(storage.retryOutbox(scope, key).entry.state, u"queued");
      const auto next = storage.beginSubmission(scope, key);
      QVERIFY(next.ok());
      QVERIFY(next.attemptId != attempt.attemptId);
      QCOMPARE(next.message.messageId, attempt.message.messageId);
      QCOMPARE(next.message.mime, attempt.message.mime);
      QCOMPARE(next.message.recipients, attempt.message.recipients);
      // A delayed response for the first connection cannot complete the second.
      QVERIFY(!storage.finishSubmission(scope, key, attempt.attemptId,
                                        SubmissionOutcome::Accepted).ok());
      Exchange retry;
      retry.submit(next.message);
      QVERIFY(retry.outcome);
      QCOMPARE(*retry.outcome, SubmissionOutcome::Accepted);
      QCOMPARE(retry.received, attempt.message.mime);
      QVERIFY(storage.finishSubmission(scope, key, next.attemptId, *retry.outcome).ok());
      storage.close();
      QVERIFY(storage.open().ok());
    }
    // Once the server may have accepted DATA, no action may reissue the message.
    const auto snapshot = storage.snapshot();
    QCOMPARE(snapshot.profiles.size(), 1);
    QCOMPARE(snapshot.profiles.first().unknownOutbox,
             expected == SubmissionOutcome::Unknown ? 1ULL : 0ULL);
    QVERIFY(!storage.beginSubmission(scope, key).ok());
    QVERIFY(!storage.retryOutbox(scope, key).ok());
    QVERIFY(!storage.cancelOutbox(scope, key).ok());
    QVERIFY(!storage.queueDraft(scope, selection).ok());
  }
};

QTEST_GUILESS_MAIN(EmaildDeliveryTest)
#include "emaild_delivery_test.moc"
