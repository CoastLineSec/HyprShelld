#include "qml/HyprShelld/Client/network_ip_client.h"

#include <QTemporaryDir>
#include <QFile>
#include <QtTest>

using HyprShelld::NetworkIpClient;

class NetworkIpClientTest : public QObject {
    Q_OBJECT

private slots:
    void validation();
    void applyKeepAndExpire();
};

static QVariantMap automatic()
{
    const QVariantMap family{{"method", "auto"}, {"addresses", QStringList{}}, {"gateway", ""},
                             {"dns", QStringList{}}, {"routes", QStringList{}}, {"autoDns", true}};
    return {{"ipv4", family}, {"ipv6", family}};
}

void NetworkIpClientTest::validation()
{
    NetworkIpClient client;
    auto config = automatic();
    QVERIFY(client.validate(config).isEmpty());
    auto family = config["ipv4"].toMap();
    family["method"] = "manual";
    config["ipv4"] = family;
    QVERIFY(!client.validate(config).isEmpty());
    family["addresses"] = QStringList{"192.0.2.8/24"};
    family["routes"] = QStringList{"198.51.100.0/24 via 192.0.2.1 metric 15"};
    config["ipv4"] = family;
    QVERIFY(client.validate(config).isEmpty());
    family["routes"] = QStringList{"198.51.100.0/33 via 192.0.2.1"};
    config["ipv4"] = family;
    QVERIFY(!client.validate(config).isEmpty());
    family["routes"] = QStringList{};
    family["dns"] = QStringList{"2001:db8::1"};
    config["ipv4"] = family;
    QVERIFY(!client.validate(config).isEmpty());
    client.load("unsupported", "eth0");
    QCOMPARE(client.phase(), "error");
}

void NetworkIpClientTest::applyKeepAndExpire()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile fixture(dir.filePath("provider"));
    QVERIFY(fixture.open(QIODevice::WriteOnly));
    fixture.write(R"(#!/usr/bin/python3 -I
import json, sys
req = json.load(sys.stdin)
verb = sys.argv[1]
family = dict(method="auto", gateway="", routes=[], addresses=[], dns=[], autoDns=True)
reply = dict(ok=True)
if verb == "inspect":
    reply.update(config=dict(ipv4=family, ipv6=family), revision="first-read", scope="Test link")
elif verb == "apply":
    assert req["revision"] == "first-read"
    reply.update(token="trial", timeout=2)
else:
    assert req["token"] == "trial"
print(json.dumps(reply))
)");
    fixture.close();
    QVERIFY(fixture.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    // env substitutes for pkexec in this isolated command-protocol test.
    NetworkIpClient client(fixture.fileName(), {}, QStringLiteral("/usr/bin/env"), nullptr);
    client.load("nm:/device/test", "eth0");
    QTRY_COMPARE(client.phase(), "ready");
    QVERIFY(client.validate(client.config()).isEmpty());
    client.apply(client.config());
    QTRY_COMPARE(client.phase(), "pending");
    client.load("nm:/another", "eth1");
    QCOMPARE(client.interfaceName(), "eth0");
    client.keep();
    QTRY_COMPARE(client.phase(), "kept");
    client.load("nm:/device/test", "eth0");
    QTRY_COMPARE(client.phase(), "ready");
    client.apply(client.config());
    QTRY_COMPARE(client.phase(), "pending");
    QTRY_COMPARE(client.phase(), "expired");
    client.keep();
    QCOMPARE(client.phase(), "expired");
}

QTEST_GUILESS_MAIN(NetworkIpClientTest)
#include "network_ip_client_test.moc"
