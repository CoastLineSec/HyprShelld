#include <gio/gio.h>

#include "accountsd/mail_probe.h"

#include <QElapsedTimer>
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
