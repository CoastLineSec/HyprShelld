#include <gio/gio.h>

#include "emaild/smtp_adapter.h"

#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QScopeGuard>
#include <QSslConfiguration>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

using namespace HyprShelld::Emaild;
using namespace Qt::StringLiterals;

namespace {

constexpr auto password = "synthetic-emaild-password";
using Outcome = SubmissionOutcome;

class Server final {
public:
  explicit Server(const QString &mode) {
    if (!directory_.isValid())
      return;
    process_.start(QStringLiteral(HYPRSHELLD_TEST_PYTHON),
                   {QStringLiteral(HYPRSHELLD_EMAILD_SMTP_FIXTURE), mode,
                    QStringLiteral(HYPRSHELLD_TEST_OPENSSL), path()},
                   QIODevice::ReadOnly);
    if (!process_.waitForStarted() || !process_.waitForReadyRead(15000))
      return;
    const auto fields = process_.readLine().trimmed().split(' ');
    if (fields.size() != 4 || fields.first() != "READY")
      return;
    endpoint.protocol = u"smtp"_s;
    endpoint.loginName = u"person@example.test"_s;
    endpoint.host = u"127.0.0.1"_s;
    endpoint.port = fields[1].toUShort();
    endpoint.certificateSha256 = QByteArray::fromHex(fields[2]);
    if (mode == u"starttls" || mode == u"no-tls" || mode == u"no-auth-after")
      endpoint.security = ImapTransportSecurity::StartTlsRequired;
    certificate = QString::fromUtf8(fields[3]);
  }

  ~Server() { stop(); }

  void stop() {
    if (process_.state() == QProcess::NotRunning)
      return;
    process_.terminate();
    if (!process_.waitForFinished(1500)) {
      process_.kill();
      process_.waitForFinished(1500);
    }
  }

  bool ready() const {
    return validSmtpEndpoint(endpoint) && endpoint.certificateSha256.size() == 32;
  }

  QByteArray delivered() const {
    QFile file(path());
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
  }

  QByteArray audit() {
    stop();
    return process_.readAllStandardError();
  }

  MailEndpoint endpoint;
  QString certificate;

private:
  QString path() const { return directory_.filePath(u"message.eml"_s); }
  QTemporaryDir directory_;
  QProcess process_;
};

OutboundMessage sample() {
  OutboundMessage message;
  message.sender = u"person@example.test"_s;
  message.messageId = u"<wire@example.test>"_s;
  message.recipients = {u"visible@example.test"_s, u"blind@example.test"_s};
  message.toCount = 1;
  message.blindCount = 1;
  message.mime = "From: person@example.test\r\nMessage-ID: <wire@example.test>\r\n"
                 "To: visible@example.test\r\nSubject: Test\r\n\r\n"
                 ".leading\r\n.\r\n..two\r\n";
  return message;
}

} // namespace

class EmaildSmtpTest final : public QObject {
  Q_OBJECT

private slots:
  void authenticate_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<bool>("expectAuth");
    QTest::addColumn<bool>("verified");
    QTest::newRow("implicit") << u"implicit"_s << true << true;
    QTest::newRow("starttls") << u"starttls"_s << true << true;
    QTest::newRow("login") << u"login"_s << true << true;
    QTest::newRow("refused") << u"auth-reject"_s << true << false;
    QTest::newRow("stripped-starttls") << u"no-tls"_s << false << false;
    QTest::newRow("auth-only-before-tls") << u"no-auth-after"_s << false << false;
    QTest::newRow("mixed-ehlo-codes") << u"malformed"_s << false << false;
  }

  void authenticate() {
    QFETCH(QString, mode);
    QFETCH(bool, expectAuth);
    QFETCH(bool, verified);
    Server server(mode);
    QVERIFY(server.ready());
    QCOMPARE(SmtpAdapter::verify(server.endpoint, password, nullptr), verified);
    const auto audit = server.audit();
    QCOMPARE(audit.contains("smtp AUTH"), expectAuth);
    if (expectAuth) {
      QVERIFY(audit.indexOf("smtp TLS") >= 0);
      QVERIFY(audit.indexOf("smtp AUTH") > audit.indexOf("smtp TLS"));
    }
    QVERIFY(!audit.contains("CLEARTEXT"));
    QVERIFY(!audit.contains("smtp MAIL"));
    QCOMPARE(audit.contains("smtp QUIT"), verified);
    QVERIFY(!audit.contains(password));
    QVERIFY(!audit.contains("@"));
  }

  void certificatePolicy() {
    Server server(u"implicit"_s);
    QVERIFY(server.ready());
    auto endpoint = server.endpoint;
    endpoint.certificateSha256[0] ^= 1;
    QVERIFY(!SmtpAdapter::verify(endpoint, password, nullptr));
    endpoint.certificateSha256.clear();
    QVERIFY(!SmtpAdapter::verify(endpoint, password, nullptr));
    const auto defaults = QSslConfiguration::defaultConfiguration();
    const auto reset = qScopeGuard([&] { QSslConfiguration::setDefaultConfiguration(defaults); });
    auto trusted = defaults;
    trusted.addCaCertificates(QSslCertificate::fromPath(server.certificate));
    QSslConfiguration::setDefaultConfiguration(trusted);
    QVERIFY(SmtpAdapter::verify(endpoint, password, nullptr));
    // Even when this certificate is trusted, a stored pin must still match.
    endpoint.certificateSha256 = QByteArray(32, 'x');
    QVERIFY(!SmtpAdapter::verify(endpoint, password, nullptr));
    endpoint.host = u"localhost"_s;
    QVERIFY(!validSmtpEndpoint(endpoint));
    QCOMPARE(server.audit().count("smtp AUTH"), 1);
  }

  void trustedWrongHostname() {
    Server server(u"trusted-implicit"_s);
    QVERIFY(server.ready());
    const auto defaults = QSslConfiguration::defaultConfiguration();
    const auto reset = qScopeGuard([&] { QSslConfiguration::setDefaultConfiguration(defaults); });
    auto trusted = defaults;
    trusted.addCaCertificates(QSslCertificate::fromPath(server.certificate));
    QSslConfiguration::setDefaultConfiguration(trusted);
    auto endpoint = server.endpoint;
    endpoint.certificateSha256.clear();
    QVERIFY(!SmtpAdapter::verify(endpoint, password, nullptr));
    QVERIFY(!server.audit().contains("smtp AUTH"));
  }

  void submission_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<Outcome>("outcome");
    QTest::addColumn<bool>("checkpoint");
    QTest::addColumn<bool>("accepted");
    QTest::newRow("mixed") << u"mixed"_s << Outcome::Accepted << true << true;
    QTest::newRow("blind-only") << u"blind"_s << Outcome::Accepted << true << true;
    QTest::newRow("starttls") << u"starttls"_s << Outcome::Accepted << true << true;
    QTest::newRow("smtp-utf8") << u"utf8"_s << Outcome::Accepted << true << true;
    QTest::newRow("size-limit") << u"small"_s << Outcome::Rejected << false << false;
    QTest::newRow("no-utf8") << u"no-utf8"_s << Outcome::Rejected << false << false;
    QTest::newRow("no-8bit") << u"no-8bit"_s << Outcome::Rejected << false << false;
    QTest::newRow("partial-rcpt") << u"partial"_s << Outcome::Rejected << false << false;
    QTest::newRow("before-354") << u"data-temp"_s << Outcome::TemporaryFailure << false << false;
    QTest::newRow("malformed-354") << u"bad-data"_s << Outcome::TemporaryFailure << false << false;
    QTest::newRow("temporary") << u"final-temp"_s << Outcome::TemporaryFailure << true << false;
    QTest::newRow("permanent") << u"final-reject"_s << Outcome::Rejected << true << false;
    QTest::newRow("lost-response") << u"drop-final"_s << Outcome::Unknown << true << true;
    QTest::newRow("lost-quit") << u"drop-quit"_s << Outcome::Accepted << true << true;
  }

  void submission() {
    QFETCH(QString, mode);
    QFETCH(Outcome, outcome);
    QFETCH(bool, checkpoint);
    QFETCH(bool, accepted);
    Server server(mode);
    QVERIFY(server.ready());
    auto message = sample();
    if (mode == u"blind") {
      message.recipients.removeFirst();
      message.toCount = 0;
      message.mime.replace("To: visible@example.test\r\n", "");
    } else if (mode == u"mixed") {
      // Put a dot exactly on the next write boundary.
      while (message.mime.size() + 502 < 65536)
        message.mime += QByteArray(498, 'x') + "\r\n";
      message.mime += QByteArray(65536 - message.mime.size() - 2, 'x') + "\r\n";
      message.mime += ".after-block\r\n";
    } else if (mode.endsWith(u"utf8") || mode == u"no-8bit") {
      message.recipients.last() = u"équipe@example.test"_s;
      message.requiresSmtpUtf8 = true;
    }
    int count = 0;
    QCOMPARE(SmtpAdapter::submit(server.endpoint, password, message,
                                 [&] { return ++count == 1; }, nullptr), outcome);
    QCOMPARE(count, int(checkpoint));
    QCOMPARE(server.delivered(), accepted ? message.mime : QByteArray{});
    const auto audit = server.audit();
    QCOMPARE(audit.count("smtp ACCEPT"), int(accepted));
    QCOMPARE(audit.count("smtp CONNECT"), 1);
    QVERIFY(!audit.contains("smtp BCC"));
    QCOMPARE(audit.contains("smtp QUIT"), !mode.startsWith(u"drop-") && mode != u"bad-data");
    QCOMPARE(audit.contains("smtp CONTENT"), checkpoint);
    if (mode == u"partial") {
      QCOMPARE(audit.count("smtp RCPT"), 2);
      QVERIFY(!audit.contains("smtp DATA"));
    }
  }

  void uploadBoundary_data() {
    QTest::addColumn<QString>("mode");
    QTest::addColumn<Outcome>("expected");
    QTest::addColumn<bool>("marker");
    QTest::newRow("silent-before-data") << u"stall"_s << Outcome::TemporaryFailure << false;
    QTest::newRow("burst-progress") << u"burst-body"_s << Outcome::Accepted << true;
    QTest::newRow("queue-progress") << u"slow-queue"_s << Outcome::Accepted << true;
    QTest::newRow("progress") << u"slow-body"_s << Outcome::Accepted << true;
    QTest::newRow("drop-before") << u"drop-body"_s << Outcome::TemporaryFailure << false;
    QTest::newRow("stall-before") << u"stall-body"_s << Outcome::TemporaryFailure << false;
    QTest::newRow("cancel-before") << u"cancel"_s << Outcome::TemporaryFailure << false;
    QTest::newRow("early-452") << u"early-452"_s << Outcome::TemporaryFailure << false;
    QTest::newRow("early-552") << u"early-552"_s << Outcome::Rejected << false;
    QTest::newRow("early-positive") << u"early-250"_s << Outcome::Unknown << false;
    QTest::newRow("late-positive") << u"late-final"_s << Outcome::Accepted << true;
    QTest::newRow("drop-after") << u"drop-final"_s << Outcome::Unknown << true;
    QTest::newRow("stall-after") << u"no-final"_s << Outcome::Unknown << true;
  }

  void uploadBoundary() {
    QFETCH(QString, mode);
    QFETCH(Outcome, expected);
    QFETCH(bool, marker);
    Server server(mode == u"cancel" ? u"slow-body"_s : mode);
    QVERIFY(server.ready());
    auto message = sample();
    message.mime += (QByteArray(510, 'x') + "\r\n").repeated(16384);
    auto *cancel = g_cancellable_new();
    const auto cleanup = qScopeGuard([&] { g_object_unref(cancel); });
    int calls = 0;
    QTimer stop;
    stop.setSingleShot(true);
    connect(&stop, &QTimer::timeout, [cancel] { g_cancellable_cancel(cancel); });
    auto checkpoint = [&] {
      if (mode == u"cancel")
        stop.start(120);
      return ++calls == 1;
    };
    QElapsedTimer elapsed;
    elapsed.start();
    QCOMPARE(SmtpAdapter::Timeouts{}.uploadInactivityMs, 45000);
    const auto outcome = SmtpAdapter::submitWithTimeouts(
        server.endpoint, password, message, checkpoint, cancel, {600, 2000, 1800});
    const auto duration = elapsed.elapsed();
    QCOMPARE(calls, mode == u"stall" ? 0 : 1);
    QCOMPARE(outcome, expected);
    if (mode == u"stall")
      QVERIFY(duration >= 500 && duration < 1500);
    if (mode == u"stall-body") {
      // The server closes after 4 s. We must stop on our own upload timer.
      QVERIFY(duration >= 1500 && duration < 3300);
    }
    if (mode == u"slow-body" || mode == u"late-final")
      QVERIFY(elapsed.elapsed() > 600);
    const auto audit = server.audit();
    QCOMPARE(audit.count("smtp MARKER"), int(marker));
    QCOMPARE(audit.count("smtp ACCEPT"), int(marker));
    QVERIFY(!audit.contains("QUIT_IN_DATA"));
    if (marker)
      QVERIFY(server.delivered() == message.mime);
    else {
      QVERIFY(server.delivered().isEmpty());
      QVERIFY(!audit.contains("smtp QUIT"));
    }
    if (expected == Outcome::TemporaryFailure || expected == Outcome::Rejected) {
      // A separate, expressly approved retry gets through exactly once.
      Server retry(u"implicit"_s);
      QVERIFY(retry.ready());
      QCOMPARE(SmtpAdapter::submit(retry.endpoint, password, message,
                                   [] { return true; }, nullptr), Outcome::Accepted);
      QCOMPARE(retry.audit().count("smtp ACCEPT"), 1);
      QVERIFY(retry.delivered() == message.mime);
    }
  }

  void failedCheckpoint() {
    Server server(u"implicit"_s);
    QVERIFY(server.ready());
    int calls = 0;
    QCOMPARE(SmtpAdapter::submit(server.endpoint, password, sample(),
                                 [&] { ++calls; return false; }, nullptr),
             Outcome::TemporaryFailure);
    QCOMPARE(calls, 1);
    const auto audit = server.audit();
    QVERIFY(audit.contains("smtp DATA"));
    QVERIFY(!audit.contains("smtp CONTENT"));
    QVERIFY(!audit.contains("smtp ACCEPT"));
  }

  void rejectInvalidBeforeConnecting() {
    Server server(u"implicit"_s);
    QVERIFY(server.ready());
    const auto submit = [&](const OutboundMessage &message) {
      return SmtpAdapter::submit(server.endpoint, password, message, [] { return true; }, nullptr);
    };
    auto forged = sample();
    forged.sender = u"other@example.test"_s;
    forged.mime.replace("person@", "other@");
    QCOMPARE(submit(forged), Outcome::Rejected);
    forged = sample();
    forged.mime.prepend("bCc: blind@example.test\r\n");
    QCOMPARE(submit(forged), Outcome::Rejected);
    forged = sample();
    forged.recipients.last() = u"VISIBLE@example.test"_s;
    QCOMPARE(submit(forged), Outcome::Rejected);
    forged.recipients.last() = u"invalid\r\n@example.test"_s;
    QCOMPARE(submit(forged), Outcome::Rejected);
    forged = sample();
    forged.mime += "invalid\n.\r\n";
    QCOMPARE(submit(forged), Outcome::Rejected);
    forged = sample();
    forged.mime += QByteArray(999, 'x') + "\r\n";
    QCOMPARE(submit(forged), Outcome::Rejected);
    QVERIFY(!server.audit().contains("smtp CONNECT"));
  }

  void cancelledBeforeGreeting() {
    Server server(u"stall"_s);
    QVERIFY(server.ready());
    auto *cancel = g_cancellable_new();
    const auto cleanup = qScopeGuard([&] { g_object_unref(cancel); });
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, [&] { g_cancellable_cancel(cancel); });
    timer.start(500);
    QElapsedTimer elapsed;
    elapsed.start();
    QVERIFY(!SmtpAdapter::verify(server.endpoint, password, cancel));
    QVERIFY(g_cancellable_is_cancelled(cancel));
    QVERIFY(elapsed.elapsed() < 3000);
    QVERIFY(!SmtpAdapter::verify(server.endpoint, password, cancel));
    const auto audit = server.audit();
    QCOMPARE(audit.count("smtp CONNECT"), 1);
    QVERIFY(!audit.contains("smtp AUTH"));
  }
};

QTEST_GUILESS_MAIN(EmaildSmtpTest)
#include "emaild_smtp_test.moc"
