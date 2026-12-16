#include "authentication_readiness.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QLocalServer>
#include <QTemporaryDir>
#include <QtTest>

using namespace HyprShelld;

namespace {
const QString name = QStringLiteral("org.freedesktop.PolicyKit1");
const QString path = QStringLiteral("/org/freedesktop/PolicyKit1/Authority");

class Authority final : public QDBusVirtualObject {
public:
    int checks = 0;
    bool unexpected = false;
    bool deny = false;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &call, const QDBusConnection &bus) override
    {
        const QVariantList expected{name + ".Authority", "BackendName"};
        if (call.interface() != "org.freedesktop.DBus.Properties" || call.member() != "Get"
            || call.arguments() != expected || call.isInteractiveAuthorizationAllowed()) {
            unexpected = true;
            return false;
        }
        ++checks;
        if (deny)
            return bus.send(call.createErrorReply(QDBusError::AccessDenied, "PRIVATE_SENTINEL"));
        return bus.send(call.createReply(QVariant::fromValue(QDBusVariant(QStringLiteral("local")))));
    }
};
} // namespace

class AuthenticationReadinessTest final : public QObject {
    Q_OBJECT
    QDBusConnection service_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "auth-fixture");
    Authority authority_;
    QTemporaryDir directory_;
    const QString program_ = directory_.filePath("probe");
    const QString socket_ = directory_.filePath("agent-helper.socket");
    const QString binary_ = directory_.filePath("helper");

    void writeProgram(const QByteArray &body)
    {
        QFile file(program_);
        QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
        QVERIFY(file.write("#!/bin/sh\n[ \"$#\" = 1 ] && [ \"$1\" = --status ] || exit 2\n") > 0);
        QCOMPARE(file.write(body), body.size());
        QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(directory_.isValid());
        const auto names = service_.interface()->activatableServiceNames();
        QVERIFY(names.isValid());
        QCOMPARE(names.value(), QStringList{"org.freedesktop.DBus"});
        QVERIFY(service_.registerVirtualObject(path, &authority_));
    }

    void init()
    {
        authority_.checks = 0;
        authority_.deny = false;
        authority_.unexpected = false;
        QVERIFY(service_.registerService(name));
        writeProgram("echo hyprland\n");
    }

    void cleanup()
    {
        service_.unregisterService(name);
        QVERIFY(!authority_.unexpected);
    }

    void checksOnlyWhenActiveAndNeverConnectsToHelper()
    {
        QLocalServer socket;
        QVERIFY(socket.listen(socket_));
        AuthenticationReadiness client(QDBusConnection::sessionBus(), program_, socket_, binary_);
        client.refresh();
        QVERIFY(!client.checking());
        client.setActive(true);
        client.refresh();
        QTRY_VERIFY(!client.checking());
        QCOMPARE(authority_.checks, 1);
        QCOMPARE(client.authority(), "available");
        QCOMPARE(client.agent(), "hyprland");
        QCOMPARE(client.helper(), "socket");
        QVERIFY(!socket.hasPendingConnections());
        socket.close();

        QFile binary(binary_);
        QVERIFY(binary.open(QFile::WriteOnly));
        QVERIFY(binary.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
        binary.close();
        writeProgram("echo other\n");
        client.refresh();
        QTRY_VERIFY(!client.checking());
        QCOMPARE(client.agent(), "other");
        QCOMPARE(client.helper(), "missing");
        QVERIFY(binary.remove());
    }

    void inactiveAndUnverifiableAreDifferent()
    {
        QVERIFY(service_.unregisterService(name));
        AuthenticationReadiness client(QDBusConnection::sessionBus(), program_, socket_, binary_);
        writeProgram("echo masked\n");
        client.setActive(true);
        QTRY_VERIFY(!client.checking());
        QCOMPARE(client.authority(), "inactive");
        QCOMPARE(client.agent(), "masked");
        QVERIFY(service_.registerService(name));
        authority_.deny = true;
        writeProgram("echo hyprland; exit 1\n");
        client.refresh();
        QTRY_VERIFY(!client.checking());
        QCOMPARE(client.authority(), "unknown");
        QCOMPARE(client.agent(), "unknown");
    }

    void unknownOutputAndMissingProbeNeverClaimSuccess()
    {
        writeProgram("echo 'hyprland PRIVATE_SENTINEL'\n");
        AuthenticationReadiness client(QDBusConnection::sessionBus(), program_, socket_, binary_);
        client.setActive(true);
        QTRY_VERIFY(!client.checking());
        QCOMPARE(client.agent(), "unknown");
        QVERIFY(QFile::remove(program_));
        client.refresh();
        QTRY_VERIFY(!client.checking());
        QCOMPARE(client.agent(), "unknown");
        QCOMPARE(client.authority(), "available");
    }

    void deactivationDiscardsPendingResults()
    {
        AuthenticationReadiness client(QDBusConnection::sessionBus(), program_, socket_, binary_);
        client.setActive(true);
        client.setActive(false);
        QVERIFY(!client.checking());
        QTRY_COMPARE(authority_.checks, 1);
        client.setActive(true);
        QTRY_VERIFY(!client.checking());
        QCOMPARE(authority_.checks, 2);
        QCOMPARE(client.agent(), "hyprland");
        client.setActive(false);
        QVERIFY(client.agent().isEmpty());
        QVERIFY(client.helper().isEmpty());
        QVERIFY(client.authority().isEmpty());
    }
};

QTEST_GUILESS_MAIN(AuthenticationReadinessTest)
#include "authentication_readiness_test.moc"
