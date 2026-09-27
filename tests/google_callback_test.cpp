#include "accountsd/google_callback.h"

#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

using HyprShelld::GoogleCallback;

namespace {
const QByteArray state(43, 's');
QByteArray request(const QUrl &url, const QByteArray &query = "state=" + state + "&code=synthetic-code") {
  return "GET " + url.path().toLatin1() + '?' + query + " HTTP/1.1\r\nHost: " + url.host().toLatin1() + ':' +
         QByteArray::number(url.port()) + "\r\n\r\n";
}
quint16 availableLoopbackPort() {
  QTcpServer reservation;
  if (!reservation.listen(QHostAddress::LocalHost, 0)) return 0;
  return reservation.serverPort();
}
} // namespace

class GoogleCallbackTest final : public QObject {
  Q_OBJECT
private slots:
  void successIsSingleUseAndPrivate() {
    GoogleCallback callback;
    QSignalSpy received(&callback, &GoogleCallback::received);
    QSignalSpy failed(&callback, &GoogleCallback::failed);
    const auto url = callback.start(state);
    QCOMPARE(url.host(), QStringLiteral("127.0.0.1"));
    QVERIFY(url.port() > 0);
    QTcpSocket browser;
    browser.connectToHost(url.host(), quint16(url.port()));
    QTRY_COMPARE(browser.state(), QAbstractSocket::ConnectedState);
    browser.write(request(url, "state=" + state + "&code=private%2B%2Fcode&scope=openid+email&authuser=0"));
    QTRY_COMPARE(received.size(), 1);
    QCOMPARE(received.front().front().toByteArray(), QByteArray("private+/code"));
    QVERIFY(!callback.listening());
    QCOMPARE(failed.size(), 0);
    QTRY_VERIFY(browser.bytesAvailable() > 0);
    const auto response = browser.readAll();
    QVERIFY(response.contains("Cache-Control: no-store"));
    QVERIFY(response.contains("Content-Security-Policy:"));
    QVERIFY(!response.contains(state));
    QVERIFY(!response.contains("private"));
    QTcpSocket replay;
    replay.connectToHost(url.host(), quint16(url.port()));
    QTRY_COMPARE(replay.state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(received.size(), 1);
  }

  void malformedRequestDoesNotConsumeState_data() {
    QTest::addColumn<QByteArray>("kind");
    for (const auto *kind : {"state", "duplicate-state", "duplicate-code", "host", "duplicate-host",
                             "method", "path", "absolute", "fragment", "bad-escape", "body",
                             "transfer", "fold", "oversized", "issuer", "bare-lf", "bare-cr"})
      QTest::newRow(kind) << QByteArray(kind);
  }

  void malformedRequestDoesNotConsumeState() {
    QFETCH(QByteArray, kind);
    GoogleCallback callback;
    QSignalSpy received(&callback, &GoogleCallback::received);
    QSignalSpy failed(&callback, &GoogleCallback::failed);
    const auto url = callback.start(state);
    QVERIFY(!url.isEmpty());
    auto malformed = request(url);
    if (kind == "state") malformed.replace(state, QByteArray(43, 't'));
    if (kind == "duplicate-state") malformed = request(url, "state=" + state + "&state=" + state + "&code=x");
    if (kind == "duplicate-code") malformed = request(url, "state=" + state + "&code=x&code=y");
    if (kind == "host") malformed.replace("Host: 127.0.0.1:", "Host: attacker.example:");
    if (kind == "duplicate-host") malformed.replace("\r\n\r\n", "\r\nHost: 127.0.0.1:" + QByteArray::number(url.port()) + "\r\n\r\n");
    if (kind == "method") malformed.replace("GET ", "POST ");
    if (kind == "path") malformed.replace("/oauth2/callback?", "/other?");
    if (kind == "absolute") malformed.replace("GET /", "GET http://127.0.0.1/");
    if (kind == "fragment") malformed = request(url, "state=" + state + "&code=x#ignored");
    if (kind == "bad-escape") malformed = request(url, "state=" + state + "&code=%XZ");
    if (kind == "body") malformed.append("body");
    if (kind == "transfer") malformed.replace("\r\n\r\n", "\r\nTransfer-Encoding: chunked\r\n\r\n");
    if (kind == "fold") malformed.replace("\r\n\r\n", "\r\n Host: another\r\n\r\n");
    if (kind == "oversized") malformed = QByteArray(16385, 'x');
    if (kind == "issuer") malformed = request(url, "state=" + state + "&code=x&iss=https%3A%2F%2Fevil.example");
    if (kind == "bare-lf") malformed.replace("HTTP/1.1\r\n", "HTTP/1.1\n");
    if (kind == "bare-cr") malformed.replace("HTTP/1.1\r\n", "HTTP/1.1\r");
    QTcpSocket bad;
    bad.connectToHost(url.host(), quint16(url.port()));
    QTRY_COMPARE(bad.state(), QAbstractSocket::ConnectedState);
    bad.write(malformed);
    QTRY_COMPARE(bad.state(), QAbstractSocket::UnconnectedState);
    QCOMPARE(received.size(), 0);
    QCOMPARE(failed.size(), 0);
    QVERIFY(callback.listening());
    QTcpSocket good;
    good.connectToHost(url.host(), quint16(url.port()));
    QTRY_COMPARE(good.state(), QAbstractSocket::ConnectedState);
    good.write(request(url));
    QTRY_COMPARE(received.size(), 1);
  }

  void deniedNeedsState() {
    GoogleCallback callback;
    QSignalSpy received(&callback, &GoogleCallback::received);
    QSignalSpy failed(&callback, &GoogleCallback::failed);
    const auto url = callback.start(state);
    QTcpSocket browser;
    browser.connectToHost(url.host(), quint16(url.port()));
    QTRY_COMPARE(browser.state(), QAbstractSocket::ConnectedState);
    browser.write(request(url, "state=" + state + "&error=access_denied&error_description=PRIVATE"));
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("authorization-denied"));
    QCOMPARE(received.size(), 0);
    QVERIFY(!callback.listening());
  }

  void cancellationAndDeadlines() {
    GoogleCallback callback;
    QSignalSpy failed(&callback, &GoogleCallback::failed);
    auto url = callback.start(state, 500, 20);
    QTcpSocket slow;
    slow.connectToHost(url.host(), quint16(url.port()));
    QTRY_COMPARE(slow.state(), QAbstractSocket::ConnectedState);
    slow.write("GET /oauth2/callback");
    QTRY_COMPARE(slow.state(), QAbstractSocket::UnconnectedState);
    QVERIFY(callback.listening());
    callback.cancel();
    QVERIFY(!callback.listening());
    QCOMPARE(failed.size(), 0);
    QVERIFY(!callback.start(state, 20).isEmpty());
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("timed-out"));
    QVERIFY(!callback.listening());
    QVERIFY(callback.start("short").isEmpty());
  }

  void cumulativeRequestLimitAndNewAttempt() {
    GoogleCallback callback;
    QSignalSpy failed(&callback, &GoogleCallback::failed);
    QSignalSpy received(&callback, &GoogleCallback::received);
    const auto url = callback.start(state);
    for (int count = 0; count < 128; ++count) {
      QTcpSocket peer;
      peer.connectToHost(url.host(), quint16(url.port()));
      QTRY_COMPARE(peer.state(), QAbstractSocket::ConnectedState);
      peer.write(request(url, "state=wrong&code=ignored"));
      QTRY_COMPARE(peer.state(), QAbstractSocket::UnconnectedState);
      QVERIFY(callback.listening());
    }
    QTcpSocket excess;
    excess.connectToHost(url.host(), quint16(url.port()));
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), QStringLiteral("invalid-response"));
    QCOMPARE(received.size(), 0);
    QVERIFY(!callback.listening());
    const auto retry = callback.start(state);
    QVERIFY(!retry.isEmpty());
    QTcpSocket good;
    good.connectToHost(retry.host(), quint16(retry.port()));
    QTRY_COMPARE(good.state(), QAbstractSocket::ConnectedState);
    good.write(request(retry));
    QTRY_COMPARE(received.size(), 1);
  }

  void microsoftRedirectIsProviderSpecific() {
    GoogleCallback callback;
    QSignalSpy received(&callback, &GoogleCallback::received);
    const auto url = callback.start(state, 5000, 2000, GoogleCallback::Provider::Microsoft);
    QCOMPARE(url.host(), QStringLiteral("localhost"));
    QCOMPARE(url.path(), QStringLiteral("/hyprshelld/microsoft"));
    for (const auto *kind : {"google-path", "numeric-host", "issuer", "wrong-state"}) {
      auto bytes = request(url);
      if (QByteArray(kind) == "google-path") bytes.replace("/hyprshelld/microsoft", "/oauth2/callback");
      if (QByteArray(kind) == "numeric-host") bytes.replace("Host: localhost:", "Host: 127.0.0.1:");
      if (QByteArray(kind) == "issuer") bytes = request(url, "state=" + state + "&code=x&iss=https%3A%2F%2Faccounts.google.com");
      if (QByteArray(kind) == "wrong-state") bytes.replace(state, QByteArray(43, 't'));
      QTcpSocket bad;
      bad.connectToHost(QHostAddress::LocalHost, quint16(url.port()));
      QTRY_COMPARE(bad.state(), QAbstractSocket::ConnectedState);
      bad.write(bytes);
      QTRY_COMPARE(bad.state(), QAbstractSocket::UnconnectedState);
      QCOMPARE(received.size(), 0); QVERIFY(callback.listening());
    }
    QTcpSocket good;
    good.connectToHost(QHostAddress::LocalHost, quint16(url.port()));
    QTRY_COMPARE(good.state(), QAbstractSocket::ConnectedState);
    good.write(request(url));
    QTRY_COMPARE(received.size(), 1);
  }

  void fastmailRedirectRejectsOtherProviders() {
    GoogleCallback callback;
    QSignalSpy received(&callback, &GoogleCallback::received);
    const auto url = callback.start(state, 5000, 2000, GoogleCallback::Provider::Fastmail);
    QCOMPARE(url.host(), QStringLiteral("127.0.0.1"));
    QCOMPARE(url.path(), QStringLiteral("/hyprshelld/fastmail"));
    for (const auto *kind : {"google-path", "microsoft-path", "localhost-host", "issuer"}) {
      auto bytes = request(url);
      if (QByteArray(kind) == "google-path") bytes.replace("/hyprshelld/fastmail", "/oauth2/callback");
      if (QByteArray(kind) == "microsoft-path") bytes.replace("/hyprshelld/fastmail", "/hyprshelld/microsoft");
      if (QByteArray(kind) == "localhost-host") bytes.replace("Host: 127.0.0.1:", "Host: localhost:");
      if (QByteArray(kind) == "issuer") bytes = request(url, "state=" + state + "&code=x&iss=https%3A%2F%2Fapi.fastmail.com");
      QTcpSocket bad;
      bad.connectToHost(QHostAddress::LocalHost, quint16(url.port()));
      QTRY_COMPARE(bad.state(), QAbstractSocket::ConnectedState);
      bad.write(bytes); QTRY_COMPARE(bad.state(), QAbstractSocket::UnconnectedState);
      QCOMPARE(received.size(), 0); QVERIFY(callback.listening());
    }
    QTcpSocket good;
    good.connectToHost(QHostAddress::LocalHost, quint16(url.port()));
    QTRY_COMPARE(good.state(), QAbstractSocket::ConnectedState);
    good.write(request(url)); QTRY_COMPARE(received.size(), 1);
  }

  void fastmailErrorsStayPrivate_data() {
    QTest::addColumn<QByteArray>("error"); QTest::addColumn<QString>("failure");
    QTest::newRow("cancelled") << QByteArray("access_denied") << QStringLiteral("authorization-denied");
    QTest::newRow("registration") << QByteArray("invalid_client") << QStringLiteral("provider-unavailable");
    QTest::newRow("scope") << QByteArray("invalid_scope") << QStringLiteral("insufficient-scope");
    QTest::newRow("server") << QByteArray("temporarily_unavailable") << QStringLiteral("server-unavailable");
  }
  void fastmailErrorsStayPrivate() {
    QFETCH(QByteArray, error); QFETCH(QString, failure);
    GoogleCallback callback;
    QSignalSpy failed(&callback, &GoogleCallback::failed);
    const auto url = callback.start(state, 5000, 2000, GoogleCallback::Provider::Fastmail);
    QTcpSocket browser;
    browser.connectToHost(QHostAddress::LocalHost, quint16(url.port()));
    QTRY_COMPARE(browser.state(), QAbstractSocket::ConnectedState);
    browser.write(request(url, "state=" + state + "&error=" + error + "&error_description=PRIVATE%0D%0A%E2%82%AC"));
    QTRY_COMPARE(failed.size(), 1); QCOMPARE(failed.front().front().toString(), failure);
    QTRY_VERIFY(browser.bytesAvailable() > 0); QVERIFY(!browser.readAll().contains("PRIVATE"));
  }

  void dropboxRedirectRejectsOtherProviders() {
    GoogleCallback callback;
    QSignalSpy received(&callback, &GoogleCallback::received);
    const auto port = availableLoopbackPort();
    QVERIFY(port >= 1024);
    const auto url = callback.start(state, 5000, 2000, GoogleCallback::Provider::Dropbox, port);
    QCOMPARE(url.host(), QStringLiteral("127.0.0.1"));
    QCOMPARE(url.port(), int(port));
    QCOMPARE(url.path(), QStringLiteral("/hyprshelld/dropbox"));
    for (const auto *kind : {"google-path", "fastmail-path", "localhost-host", "issuer"}) {
      auto bytes = request(url);
      if (QByteArray(kind) == "google-path") bytes.replace("/hyprshelld/dropbox", "/oauth2/callback");
      if (QByteArray(kind) == "fastmail-path") bytes.replace("/hyprshelld/dropbox", "/hyprshelld/fastmail");
      if (QByteArray(kind) == "localhost-host") bytes.replace("Host: 127.0.0.1:", "Host: localhost:");
      if (QByteArray(kind) == "issuer") bytes = request(url, "state=" + state + "&code=x&iss=https%3A%2F%2Fdropbox.com");
      QTcpSocket bad;
      bad.connectToHost(QHostAddress::LocalHost, quint16(url.port()));
      QTRY_COMPARE(bad.state(), QAbstractSocket::ConnectedState);
      bad.write(bytes); QTRY_COMPARE(bad.state(), QAbstractSocket::UnconnectedState);
      QCOMPARE(received.size(), 0); QVERIFY(callback.listening());
    }
    QTcpSocket good;
    good.connectToHost(QHostAddress::LocalHost, quint16(url.port()));
    QTRY_COMPARE(good.state(), QAbstractSocket::ConnectedState);
    good.write(request(url)); QTRY_COMPARE(received.size(), 1);
  }

  void dropboxErrorsStayPrivate_data() {
    QTest::addColumn<QByteArray>("error"); QTest::addColumn<QString>("failure");
    QTest::newRow("cancelled") << QByteArray("access_denied") << QStringLiteral("authorization-denied");
    QTest::newRow("registration") << QByteArray("invalid_client") << QStringLiteral("provider-unavailable");
    QTest::newRow("scope") << QByteArray("invalid_scope") << QStringLiteral("insufficient-scope");
    QTest::newRow("server") << QByteArray("temporarily_unavailable") << QStringLiteral("server-unavailable");
  }
  void dropboxErrorsStayPrivate() {
    QFETCH(QByteArray, error); QFETCH(QString, failure);
    GoogleCallback callback;
    QSignalSpy failed(&callback, &GoogleCallback::failed);
    const auto port = availableLoopbackPort();
    QVERIFY(port >= 1024);
    const auto url = callback.start(state, 5000, 2000, GoogleCallback::Provider::Dropbox, port);
    QTcpSocket browser;
    browser.connectToHost(QHostAddress::LocalHost, quint16(url.port()));
    QTRY_COMPARE(browser.state(), QAbstractSocket::ConnectedState);
    browser.write(request(url, "state=" + state + "&error=" + error + "&error_description=PRIVATE%0D%0A%E2%82%AC"));
    QTRY_COMPARE(failed.size(), 1); QCOMPARE(failed.front().front().toString(), failure);
    QTRY_VERIFY(browser.bytesAvailable() > 0); QVERIFY(!browser.readAll().contains("PRIVATE"));
  }

  void fixedRedirectPortCannotFallBackToAnotherPort() {
    QTcpServer occupied;
    QVERIFY(occupied.listen(QHostAddress::LocalHost, 0));
    const auto port = occupied.serverPort();
    GoogleCallback callback;
    QVERIFY(callback.start(state, 5000, 2000, GoogleCallback::Provider::Dropbox, port).isEmpty());
    QVERIFY(!callback.listening());
  }

  void microsoftErrorsStayPrivate_data() {
    QTest::addColumn<QByteArray>("error"); QTest::addColumn<QString>("failure");
    QTest::newRow("cancelled") << QByteArray("access_denied") << QStringLiteral("authorization-denied");
    QTest::newRow("policy") << QByteArray("unauthorized_client") << QStringLiteral("microsoft-policy-blocked");
    QTest::newRow("interaction") << QByteArray("interaction_required") << QStringLiteral("microsoft-interaction-required");
    QTest::newRow("registration") << QByteArray("invalid_client") << QStringLiteral("provider-unavailable");
    QTest::newRow("server") << QByteArray("temporarily_unavailable") << QStringLiteral("server-unavailable");
  }
  void microsoftErrorsStayPrivate() {
    QFETCH(QByteArray, error); QFETCH(QString, failure);
    GoogleCallback callback;
    QSignalSpy failed(&callback, &GoogleCallback::failed);
    QSignalSpy received(&callback, &GoogleCallback::received);
    const auto url = callback.start(state, 5000, 2000, GoogleCallback::Provider::Microsoft);
    QTcpSocket browser;
    browser.connectToHost(QHostAddress::LocalHost, quint16(url.port()));
    QTRY_COMPARE(browser.state(), QAbstractSocket::ConnectedState);
    browser.write(request(url, "state=" + state + "&error=" + error + "&error_description=PRIVATE%0D%0A%E2%82%AC+diagnostic"));
    QTRY_COMPARE(failed.size(), 1);
    QCOMPARE(failed.front().front().toString(), failure);
    QCOMPARE(received.size(), 0); QVERIFY(!callback.listening());
    QTRY_VERIFY(browser.bytesAvailable() > 0);
    QVERIFY(!browser.readAll().contains("PRIVATE"));
  }
};

QTEST_GUILESS_MAIN(GoogleCallbackTest)
#include "google_callback_test.moc"
