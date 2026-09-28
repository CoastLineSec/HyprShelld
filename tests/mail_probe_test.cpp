#include <gio/gio.h>

#include "accountsd/mail_probe.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QTest>

#include <atomic>
#include <functional>
#include <thread>

using namespace HyprShelld::Accounts;

namespace {

MailConnection connection(MailProtocol protocol = MailProtocol::Imap,
                          MailTransportSecurity security =
                              MailTransportSecurity::ImplicitTls)
{
    return {protocol, security, QStringLiteral("mail.example.test"),
            protocol == MailProtocol::Imap ? quint16(993) : quint16(465),
            QStringLiteral("person@example.test")};
}

class SyntheticBackend final : public MailProbeBackend {
public:
    using Handler = std::function<MailProbeResult(
        const MailConnection &, QByteArrayView, GCancellable *, int)>;

    explicit SyntheticBackend(Handler value = {}) : handler(std::move(value)) {}

    MailProbeResult probe(const MailConnection &value, QByteArrayView password,
                          GCancellable *cancel, int timeoutMs) override
    {
        ++calls;
        lastConnection = value;
        lastPassword = QByteArray(password.data(), password.size());
        lastTimeoutMs = timeoutMs;
        if (handler)
            return handler(value, password, cancel, timeoutMs);
        return {MailProbeStatus::Ready, QStringLiteral("PLAIN"), {}};
    }

    Handler handler;
    int calls = 0;
    int lastTimeoutMs = 0;
    MailConnection lastConnection;
    QByteArray lastPassword;
};

class MailServerFixture final {
public:
    explicit MailServerFixture(const QString &mode)
    {
        process_.setProgram(QStringLiteral(HYPRSHELLD_TEST_PYTHON));
        process_.setArguments({QStringLiteral(HYPRSHELLD_MAIL_FIXTURE), mode,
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
                const auto parsedPort = fields.size() == 3
                    ? fields[1].toUShort(&validPort) : quint16(0);
                const auto parsedDigest = fields.size() == 3
                    ? QByteArray::fromHex(fields[2]) : QByteArray{};
                if (fields.value(0) == QByteArrayLiteral("READY")
                    && validPort && parsedPort != 0 && parsedDigest.size() == 32) {
                    port_ = parsedPort;
                    certificateSha256_ = parsedDigest;
                    return;
                }
                diagnostic_ = QStringLiteral("invalid fixture preface");
                return;
            }
            if (process_.state() == QProcess::NotRunning) {
                diagnostic_ = QString::fromUtf8(process_.readAllStandardError()).trimmed();
                if (diagnostic_.isEmpty())
                    diagnostic_ = QStringLiteral("fixture exited before readiness");
                return;
            }
            process_.waitForReadyRead(100);
        }
        diagnostic_ = QStringLiteral("fixture readiness timed out");
    }

    ~MailServerFixture()
    {
        if (process_.state() == QProcess::NotRunning)
            return;
        process_.terminate();
        if (!process_.waitForFinished(1500)) {
            process_.kill();
            process_.waitForFinished(1500);
        }
    }

    [[nodiscard]] bool ready() const
    {
        return port_ != 0 && certificateSha256_.size() == 32;
    }
    [[nodiscard]] quint16 port() const { return port_; }
    [[nodiscard]] QByteArray certificateSha256() const
    {
        return certificateSha256_;
    }
    [[nodiscard]] QString diagnostic() const { return diagnostic_; }
    [[nodiscard]] QString transcript()
    {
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
    QString diagnostic_;
    QByteArray transcript_;
};

MailConnection loopbackConnection(const MailServerFixture &fixture,
                                  MailProtocol protocol,
                                  MailTransportSecurity security,
                                  bool pinCertificate = true)
{
    MailConnection value{protocol, security, QStringLiteral("127.0.0.1"),
                         fixture.port(), QStringLiteral("person@example.test")};
    if (pinCertificate) {
        value.certificateSha256 = fixture.certificateSha256();
        value.allowPinnedSelfSignedLoopback = true;
    }
    return value;
}

int auditCount(const QStringList &lines, const QString &protocol,
               const QString &event)
{
    return lines.count(QStringLiteral("AUDIT %1 %2").arg(protocol, event));
}

void verifyProtocolAudit(MailServerFixture &fixture, const QString &protocol,
                         bool startTls, bool expectAuthentication,
                         bool expectImapMetadata = false)
{
    const auto transcript = fixture.transcript();
    QVERIFY2(!transcript.contains(QStringLiteral("VIOLATION ")), qPrintable(transcript));
    QVERIFY2(!transcript.contains(QStringLiteral("synthetic-app-password")),
             qPrintable(transcript));
    QVERIFY2(!transcript.contains(QStringLiteral("person@example.test")),
             qPrintable(transcript));

    const auto lines = transcript.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    const QStringList allowed = protocol == QStringLiteral("imap")
        ? QStringList{QStringLiteral("CONNECT"), QStringLiteral("TLS"),
                      QStringLiteral("CAPABILITY"), QStringLiteral("STARTTLS"),
                      QStringLiteral("AUTH"), QStringLiteral("NAMESPACE"),
                      QStringLiteral("LIST"), QStringLiteral("LSUB"),
                      QStringLiteral("SELECT"), QStringLiteral("NOOP"),
                      QStringLiteral("LOGOUT")}
        : QStringList{QStringLiteral("CONNECT"), QStringLiteral("TLS"),
                      QStringLiteral("EHLO"), QStringLiteral("HELO"),
                      QStringLiteral("STARTTLS"), QStringLiteral("AUTH"),
                      QStringLiteral("QUIT")};
    for (const auto &line : lines) {
        if (!line.startsWith(QStringLiteral("AUDIT ")))
            continue;
        const auto fields = line.split(QLatin1Char(' '));
        QVERIFY2(fields.size() == 3 && fields[1] == protocol
                     && allowed.contains(fields[2]),
                 qPrintable(transcript));
    }

    const auto connections = auditCount(lines, protocol, QStringLiteral("CONNECT"));
    const auto tlsHandshakes = auditCount(lines, protocol, QStringLiteral("TLS"));
    const auto startTlsCommands = auditCount(lines, protocol, QStringLiteral("STARTTLS"));
    const auto authentication = auditCount(lines, protocol, QStringLiteral("AUTH"));
    QVERIFY2(connections >= 1 && connections <= 3, qPrintable(transcript));
    QVERIFY2(tlsHandshakes <= connections, qPrintable(transcript));
    QVERIFY2(startTlsCommands <= 3, qPrintable(transcript));
    QVERIFY2(authentication <= 1, qPrintable(transcript));
    if (!startTls)
        QCOMPARE(startTlsCommands, 0);
    if (expectAuthentication) {
        QCOMPARE(authentication, 1);
        QVERIFY2(tlsHandshakes >= 1, qPrintable(transcript));
        if (startTls)
            QCOMPARE(startTlsCommands, tlsHandshakes);
    } else {
        QCOMPARE(authentication, 0);
    }

    if (protocol == QStringLiteral("imap")) {
        const auto capabilities = auditCount(lines, protocol, QStringLiteral("CAPABILITY"));
        const auto namespaces = auditCount(lines, protocol, QStringLiteral("NAMESPACE"));
        const auto lists = auditCount(lines, protocol, QStringLiteral("LIST"));
        const auto subscriptions = auditCount(lines, protocol, QStringLiteral("LSUB"));
        const auto selections = auditCount(lines, protocol, QStringLiteral("SELECT"));
        const auto noops = auditCount(lines, protocol, QStringLiteral("NOOP"));
        QVERIFY2(capabilities <= 4 && namespaces <= 4 && lists <= 4
                     && subscriptions <= 4 && selections <= 2 && noops <= 2,
                 qPrintable(transcript));
        if (expectImapMetadata) {
            QVERIFY2(lists >= 1, qPrintable(transcript));
            QVERIFY2(subscriptions >= 1, qPrintable(transcript));
        } else {
            QCOMPARE(lists, 0);
            QCOMPARE(subscriptions, 0);
        }
    } else {
        const auto ehlo = auditCount(lines, protocol, QStringLiteral("EHLO"));
        const auto helo = auditCount(lines, protocol, QStringLiteral("HELO"));
        const auto quit = auditCount(lines, protocol, QStringLiteral("QUIT"));
        QVERIFY2(ehlo <= 6 && helo <= 3 && quit <= 3, qPrintable(transcript));
    }
}

} // namespace

class MailProbeTest final : public QObject {
    Q_OBJECT

private slots:
    void canonicalHost_data()
    {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QString>("expected");
        QTest::newRow("dns") << QStringLiteral("Mail.Example.TEST")
                             << QStringLiteral("mail.example.test");
        QTest::newRow("absolute-dns") << QStringLiteral("mail.example.test.")
                                      << QStringLiteral("mail.example.test");
        QTest::newRow("idna") << QStringLiteral("b\u00fccher.example")
                              << QStringLiteral("xn--bcher-kva.example");
        QTest::newRow("ipv4") << QStringLiteral("192.0.2.15")
                              << QStringLiteral("192.0.2.15");
        QTest::newRow("ipv6") << QStringLiteral("2001:db8::1")
                              << QStringLiteral("2001:db8::1");
        for (const auto &unsafe : {QString{}, QStringLiteral(" host.example"),
                                  QStringLiteral("host.example "),
                                  QStringLiteral("user@host.example"),
                                  QStringLiteral("[2001:db8::1]"),
                                  QStringLiteral("host..example"),
                                  QStringLiteral("-host.example"),
                                  QStringLiteral("host_.example"),
                                  QStringLiteral("fe80::1%eth0")}) {
            QTest::newRow(qPrintable(QStringLiteral("unsafe-%1").arg(unsafe)))
                << unsafe << QString{};
        }
    }

    void canonicalHost()
    {
        QFETCH(QString, input);
        QFETCH(QString, expected);
        QCOMPARE(canonicalMailHost(input), expected);
    }

    void canonicalAuthority()
    {
        auto value = connection();
        QCOMPARE(canonicalMailAuthority(value),
                 QStringLiteral("imaps://mail.example.test:993"));
        value.security = MailTransportSecurity::StartTlsRequired;
        value.port = 143;
        QCOMPARE(canonicalMailAuthority(value),
                 QStringLiteral("imap+starttls://mail.example.test:143"));
        value = connection(MailProtocol::Smtp);
        QCOMPARE(canonicalMailAuthority(value),
                 QStringLiteral("smtps://mail.example.test:465"));
        value.security = MailTransportSecurity::StartTlsRequired;
        value.port = 587;
        QCOMPARE(canonicalMailAuthority(value),
                 QStringLiteral("smtp+starttls://mail.example.test:587"));
        value.protocol = MailProtocol::Imap;
        value.security = MailTransportSecurity::ImplicitTls;
        value.host = QStringLiteral("2001:db8::1");
        value.port = 993;
        QCOMPARE(canonicalMailAuthority(value),
                 QStringLiteral("imaps://[2001:db8::1]:993"));
    }

    void connectionValidationIsCanonicalAndClosed()
    {
        auto value = connection();
        QVERIFY(validMailConnection(value));
        value.host = QStringLiteral("Mail.Example.TEST");
        QVERIFY(!validMailConnection(value));
        value = connection(); value.port = 0;
        QVERIFY(!validMailConnection(value));
        value = connection(); value.loginName = QStringLiteral("person\n@example.test");
        QVERIFY(!validMailConnection(value));
        value = connection(); value.protocol = static_cast<MailProtocol>(99);
        QVERIFY(!validMailConnection(value));
        value = connection(); value.security = static_cast<MailTransportSecurity>(99);
        QVERIFY(!validMailConnection(value));
    }

    void certificatePinIsLimitedToExplicitIpv4Loopback()
    {
        const QByteArray pin(32, '\x5a');
        auto value = connection();
        value.host = QStringLiteral("127.0.0.1");
        value.certificateSha256 = pin;
        value.allowPinnedSelfSignedLoopback = true;
        QVERIFY(validMailConnection(value));
        QCOMPARE(canonicalMailAuthority(value), QStringLiteral("imaps://127.0.0.1:993"));

        value.host = QStringLiteral("localhost");
        QVERIFY(!validMailConnection(value));
        value.host = QStringLiteral("127.0.0.1");
        value.certificateSha256.clear();
        QVERIFY(!validMailConnection(value));
        value.certificateSha256 = QByteArray(31, '\x5a');
        QVERIFY(!validMailConnection(value));
        value.certificateSha256 = pin;
        value.allowPinnedSelfSignedLoopback = false;
        QVERIFY(!validMailConnection(value));
    }

    void fixedProviderPresets()
    {
        const auto icloud = mailProviderPreset(QStringLiteral("icloud"));
        QVERIFY(icloud);
        QCOMPARE(icloud->incoming,
                 (MailEndpointPreset{MailProtocol::Imap,
                     MailTransportSecurity::ImplicitTls,
                     QStringLiteral("imap.mail.me.com"), 993}));
        QCOMPARE(icloud->outgoing,
                 (MailEndpointPreset{MailProtocol::Smtp,
                     MailTransportSecurity::StartTlsRequired,
                     QStringLiteral("smtp.mail.me.com"), 587}));
        QCOMPARE(mailProviderPreset(QStringLiteral("yahoo"))->outgoing.port,
                 quint16(465));
        QCOMPARE(mailProviderPreset(QStringLiteral("fastmail"))->incoming.host,
                 QStringLiteral("imap.fastmail.com"));
        QCOMPARE(mailProviderPreset(QStringLiteral("mailbox"))->id,
                 QStringLiteral("mailbox.org"));
        QVERIFY(!mailProviderPreset(QStringLiteral("nextcloud")));
        QVERIFY(!mailProviderPreset(QStringLiteral("synology")));
        QVERIFY(!mailProviderPreset(QStringLiteral("custom")));
        QVERIFY(!mailProviderPreset(QStringLiteral("Yahoo")));
    }

    void validProbeUsesInjectedBackend()
    {
        auto backend = std::make_shared<SyntheticBackend>();
        MailProbe probe(backend, MailProbe::Options{1234});
        const auto value = connection();
        const auto output = probe.probe(value, QByteArray("synthetic-app-password"));
        QCOMPARE(output.status, MailProbeStatus::Ready);
        QCOMPARE(output.authenticationMechanism, QStringLiteral("PLAIN"));
        QVERIFY(output.checkedUtc.isValid());
        QVERIFY(output.checkedUtc.timeSpec() == Qt::UTC);
        QCOMPARE(backend->calls, 1);
        QCOMPARE(backend->lastConnection, value);
        QCOMPARE(backend->lastPassword, QByteArray("synthetic-app-password"));
        QCOMPARE(backend->lastTimeoutMs, 1234);
    }

    void pinnedLoopbackProbeForwardsOnlyTheExpectedPinPolicy()
    {
        auto backend = std::make_shared<SyntheticBackend>();
        auto value = connection();
        value.host = QStringLiteral("127.0.0.1");
        value.certificateSha256 = QByteArray(32, '\x31');
        value.allowPinnedSelfSignedLoopback = true;

        const auto output = MailProbe(backend).probe(value, QByteArray("bridge-password"));
        QCOMPARE(output.status, MailProbeStatus::Ready);
        QCOMPARE(backend->calls, 1);
        QCOMPARE(backend->lastConnection, value);
        QCOMPARE(backend->lastConnection.certificateSha256, QByteArray(32, '\x31'));
        QVERIFY(backend->lastConnection.allowPinnedSelfSignedLoopback);
        QCOMPARE(output.authenticationMechanism, QStringLiteral("PLAIN"));
    }

    void productionCamelAuthenticatesOverPinnedImplicitTls()
    {
        MailServerFixture fixture(QStringLiteral("imap-implicit"));
        QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
        const auto output = MailProbe(makeCamelMailProbeBackend(),
                                      MailProbe::Options{10000})
                                .probe(loopbackConnection(
                                           fixture, MailProtocol::Imap,
                                           MailTransportSecurity::ImplicitTls),
                                       QByteArrayLiteral("synthetic-app-password"));
        QVERIFY2(output.status == MailProbeStatus::Ready,
                 qPrintable(fixture.transcript()));
        QCOMPARE(output.authenticationMechanism, QStringLiteral("PLAIN"));
        verifyProtocolAudit(fixture, QStringLiteral("imap"), false, true, true);
    }

    void productionCamelAuthenticatesImapOverMandatoryStartTls()
    {
        MailServerFixture fixture(QStringLiteral("imap-starttls"));
        QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
        const auto output = MailProbe(makeCamelMailProbeBackend(),
                                      MailProbe::Options{10000})
                                .probe(loopbackConnection(
                                           fixture, MailProtocol::Imap,
                                           MailTransportSecurity::StartTlsRequired),
                                       QByteArrayLiteral("synthetic-app-password"));
        QVERIFY2(output.status == MailProbeStatus::Ready,
                 qPrintable(fixture.transcript()));
        QCOMPARE(output.authenticationMechanism, QStringLiteral("PLAIN"));
        verifyProtocolAudit(fixture, QStringLiteral("imap"), true, true, true);
    }

    void productionCamelRejectsUntrustedImplicitTls()
    {
        MailServerFixture fixture(QStringLiteral("imap-implicit"));
        QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
        const auto output = MailProbe(makeCamelMailProbeBackend(),
                                      MailProbe::Options{10000})
                                .probe(loopbackConnection(
                                           fixture, MailProtocol::Imap,
                                           MailTransportSecurity::ImplicitTls,
                                           false),
                                       QByteArrayLiteral("synthetic-app-password"));
        QCOMPARE(output.status, MailProbeStatus::TlsFailed);
        QVERIFY(output.authenticationMechanism.isEmpty());
        verifyProtocolAudit(fixture, QStringLiteral("imap"), false, false);
    }

    void productionCamelDetectsPinnedCertificateChange()
    {
        MailServerFixture fixture(QStringLiteral("imap-implicit"));
        QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
        auto value = loopbackConnection(fixture, MailProtocol::Imap,
                                        MailTransportSecurity::ImplicitTls);
        value.certificateSha256[0] ^= char(0xff);
        const auto output = MailProbe(makeCamelMailProbeBackend(),
                                      MailProbe::Options{10000})
                                .probe(value,
                                       QByteArrayLiteral("synthetic-app-password"));
        QCOMPARE(output.status, MailProbeStatus::CertificateChanged);
        QVERIFY(output.authenticationMechanism.isEmpty());
        verifyProtocolAudit(fixture, QStringLiteral("imap"), false, false);
    }

    void productionCamelAuthenticatesOverMandatoryStartTls()
    {
        MailServerFixture fixture(QStringLiteral("smtp-starttls"));
        QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
        const auto output = MailProbe(makeCamelMailProbeBackend(),
                                      MailProbe::Options{10000})
                                .probe(loopbackConnection(
                                           fixture, MailProtocol::Smtp,
                                           MailTransportSecurity::StartTlsRequired),
                                       QByteArrayLiteral("synthetic-app-password"));
        QCOMPARE(output.status, MailProbeStatus::Ready);
        QCOMPARE(output.authenticationMechanism, QStringLiteral("PLAIN"));
        verifyProtocolAudit(fixture, QStringLiteral("smtp"), true, true);
    }

    void productionCamelAuthenticatesSmtpOverPinnedImplicitTls()
    {
        MailServerFixture fixture(QStringLiteral("smtp-implicit"));
        QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
        const auto output = MailProbe(makeCamelMailProbeBackend(),
                                      MailProbe::Options{10000})
                                .probe(loopbackConnection(
                                           fixture, MailProtocol::Smtp,
                                           MailTransportSecurity::ImplicitTls),
                                       QByteArrayLiteral("synthetic-app-password"));
        QVERIFY2(output.status == MailProbeStatus::Ready,
                 qPrintable(fixture.transcript()));
        QCOMPARE(output.authenticationMechanism, QStringLiteral("PLAIN"));
        verifyProtocolAudit(fixture, QStringLiteral("smtp"), false, true);
    }

    void productionCamelRefusesSmtpWithoutStartTls()
    {
        MailServerFixture fixture(QStringLiteral("smtp-no-starttls"));
        QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
        const auto output = MailProbe(makeCamelMailProbeBackend(),
                                      MailProbe::Options{10000})
                                .probe(loopbackConnection(
                                           fixture, MailProtocol::Smtp,
                                           MailTransportSecurity::StartTlsRequired,
                                           false),
                                       QByteArrayLiteral("synthetic-app-password"));
        QCOMPARE(output.status, MailProbeStatus::StartTlsUnavailable);
        QVERIFY(output.authenticationMechanism.isEmpty());
        verifyProtocolAudit(fixture, QStringLiteral("smtp"), false, false);
    }

    void productionCamelClosesAuthenticationRejection()
    {
        MailServerFixture fixture(QStringLiteral("smtp-starttls-reject"));
        QVERIFY2(fixture.ready(), qPrintable(fixture.diagnostic()));
        const auto output = MailProbe(makeCamelMailProbeBackend(),
                                      MailProbe::Options{10000})
                                .probe(loopbackConnection(
                                           fixture, MailProtocol::Smtp,
                                           MailTransportSecurity::StartTlsRequired),
                                       QByteArrayLiteral("synthetic-app-password"));
        QCOMPARE(output.status, MailProbeStatus::AuthenticationRejected);
        QVERIFY(output.authenticationMechanism.isEmpty());
        verifyProtocolAudit(fixture, QStringLiteral("smtp"), true, true);
    }

    void invalidInputNeverReachesBackend()
    {
        auto backend = std::make_shared<SyntheticBackend>();
        MailProbe probe(backend);
        auto value = connection();
        value.host = QStringLiteral("MAIL.EXAMPLE.TEST");
        QCOMPARE(probe.probe(value, QByteArray("secret")).status,
                 MailProbeStatus::Invalid);
        value = connection();
        QCOMPARE(probe.probe(value, QByteArray()).status, MailProbeStatus::Invalid);
        QCOMPARE(probe.probe(value, QByteArray("bad\0secret", 10)).status,
                 MailProbeStatus::Invalid);
        QCOMPARE(probe.probe(value, QByteArray("\xc3", 1)).status,
                 MailProbeStatus::Invalid);
        QCOMPARE(probe.probe(value, QStringLiteral("bad\u200dsecret").toUtf8()).status,
                 MailProbeStatus::Invalid);
        value = connection();
        value.certificateSha256 = QByteArray(32, '\x42');
        QCOMPARE(probe.probe(value, QByteArray("secret")).status,
                 MailProbeStatus::Invalid);
        QCOMPARE(backend->calls, 0);
    }

    void successfulMechanismIsClosed()
    {
        for (const auto &mechanism : {QStringLiteral("PLAIN"),
                                      QStringLiteral("LOGIN"),
                                      QStringLiteral("PASSWORD")}) {
            auto backend = std::make_shared<SyntheticBackend>(
                [mechanism](const MailConnection &, QByteArrayView,
                            GCancellable *, int) {
                    return MailProbeResult{MailProbeStatus::Ready, mechanism, {}};
                });
            QCOMPARE(MailProbe(backend).probe(connection(), QByteArray("secret"))
                         .authenticationMechanism, mechanism);
        }
        auto backend = std::make_shared<SyntheticBackend>(
            [](const MailConnection &, QByteArrayView, GCancellable *, int) {
                return MailProbeResult{MailProbeStatus::Ready,
                                       QStringLiteral("XOAUTH2\nraw"), {}};
            });
        const auto output = MailProbe(backend).probe(connection(), QByteArray("secret"));
        QCOMPARE(output.status, MailProbeStatus::ProtocolError);
        QVERIFY(output.authenticationMechanism.isEmpty());
    }

    void failedProbeCannotLeakMechanism()
    {
        auto backend = std::make_shared<SyntheticBackend>(
            [](const MailConnection &, QByteArrayView, GCancellable *, int) {
                return MailProbeResult{MailProbeStatus::AuthenticationRejected,
                                       QStringLiteral("server diagnostic"), {}};
            });
        const auto output = MailProbe(backend).probe(connection(), QByteArray("secret"));
        QCOMPARE(output.status, MailProbeStatus::AuthenticationRejected);
        QVERIFY(output.authenticationMechanism.isEmpty());
    }

    void timeoutCancelsCooperativeBackend()
    {
        auto backend = std::make_shared<SyntheticBackend>(
            [](const MailConnection &, QByteArrayView, GCancellable *cancel, int) {
                while (!g_cancellable_is_cancelled(cancel))
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                return MailProbeResult{MailProbeStatus::Cancelled, {}, {}};
            });
        QElapsedTimer elapsed;
        elapsed.start();
        const auto output = MailProbe(backend, MailProbe::Options{20})
                                .probe(connection(), QByteArray("secret"));
        QCOMPARE(output.status, MailProbeStatus::TimedOut);
        QVERIFY2(elapsed.elapsed() < 1000, "cooperative timeout was not bounded");
    }

    void callerCancellationWinsWithoutDispatch()
    {
        auto backend = std::make_shared<SyntheticBackend>();
        std::unique_ptr<GCancellable, decltype(&g_object_unref)>
            cancel(g_cancellable_new(), &g_object_unref);
        g_cancellable_cancel(cancel.get());
        const auto output = MailProbe(backend).probe(
            connection(), QByteArray("secret"), cancel.get());
        QCOMPARE(output.status, MailProbeStatus::Cancelled);
        QCOMPARE(backend->calls, 0);
    }

    void errorCodesAreClosed()
    {
        const QList<QPair<MailProbeStatus, QString>> expected{
            {MailProbeStatus::Ready, QStringLiteral("ready")},
            {MailProbeStatus::Invalid, QStringLiteral("invalid-request")},
            {MailProbeStatus::DependencyUnavailable, QStringLiteral("dependency-unavailable")},
            {MailProbeStatus::Offline, QStringLiteral("offline")},
            {MailProbeStatus::TlsFailed, QStringLiteral("tls-error")},
            {MailProbeStatus::CertificateChanged, QStringLiteral("certificate-changed")},
            {MailProbeStatus::StartTlsUnavailable, QStringLiteral("starttls-unavailable")},
            {MailProbeStatus::AuthenticationRejected, QStringLiteral("authentication-rejected")},
            {MailProbeStatus::AuthenticationUnavailable, QStringLiteral("authentication-method-unavailable")},
            {MailProbeStatus::ProtocolError, QStringLiteral("protocol-error")},
            {MailProbeStatus::TimedOut, QStringLiteral("timed-out")},
            {MailProbeStatus::Cancelled, QStringLiteral("cancelled")},
        };
        for (const auto &[status, code] : expected)
            QCOMPARE(mailProbeStatusCode(status), code);
    }
};

QTEST_GUILESS_MAIN(MailProbeTest)
#include "mail_probe_test.moc"
