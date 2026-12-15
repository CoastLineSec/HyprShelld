#include "qml/HyprShelld/Client/system_monitor_client.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;

class SystemMonitorTest : public QObject {
    Q_OBJECT

    static QByteArray frame(qint64 seq, qint64 time, double cpu = 27.5, int used = 600)
    {
        const QJsonObject state { { "seq", seq }, { "tsMs", time }, { "intervalMs", 500 },
            { "cpu", QJsonObject { { "usage", cpu } } },
            { "memory", QJsonObject { { "used", used }, { "total", 800 } } },
            { "processes", QJsonArray { "private" } } };
        return QJsonDocument(QJsonObject { { "id", 3 }, { "result", state } }).toJson(QJsonDocument::Compact) + '\n';
    }

private slots:
    void subscription()
    {
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        SystemMonitorClient client(nullptr, daemon.fullServerName());
        QVERIFY(!client.active());
        QVERIFY(!daemon.hasPendingConnections());
        client.setActive(true);
        client.setActive(true);
        QTRY_VERIFY(daemon.hasPendingConnections());
        auto *peer = daemon.nextPendingConnection();
        peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"cpu\",\"memory\",\"subscribe\"]}}\n");
        for (const auto &method : { "setModules", "acquire", "subscribe" }) {
            QTRY_VERIFY(peer->canReadLine());
            const auto message = QJsonDocument::fromJson(peer->readLine()).object();
            QCOMPARE(message["method"].toString(), QString::fromLatin1(method));
            if (message["id"].toInt() == 1)
                QCOMPARE(message["params"].toObject()["modules"].toArray(), QJsonArray({ "cpu", "memory" }));
        }
        QVERIFY(!peer->canReadLine());
        QVERIFY(!daemon.hasPendingConnections());
        const auto now = QDateTime::currentMSecsSinceEpoch();
        auto history = [&] { return client.reading()["samples"].toList(); };
        peer->write(frame(1, now - 9000) + frame(2, now, 101) + frame(3, now, 10, 900) + frame(4, now, 0));
        QTRY_COMPARE(history().size(), 1);
        QCOMPARE(client.reading()["cpuPercent"].toDouble(), -1.0);
        QCOMPARE(client.reading()["memoryPercent"].toDouble(), 75.0);
        QCOMPARE(client.reading()["usedKiB"].toInt(), 600);
        QCOMPARE(client.reading()["totalKiB"].toInt(), 800);
        QVERIFY(!client.reading().contains("processes"));
        peer->write(frame(4, now + 1) + frame(5, now + 500, 0));
        QTRY_COMPARE(history().size(), 2);
        QCOMPARE(client.reading()["cpuPercent"].toDouble(), 0.0);
        peer->write(frame(6, now + 1000));
        QTRY_COMPARE(history().size(), 3);
        QCOMPARE(history().last().toMap()["cpu"].toDouble(), 27.5);
        QCOMPARE(history().last().toMap()["memory"].toDouble(), 75.0);
        peer->write(frame(7, now + 100));
        QTRY_COMPARE(history().size(), 1);
        for (int i = 1; i <= 130; ++i)
            peer->write(frame(7 + i, now + 100 + i));
        QTRY_COMPARE(history().size(), 121);
        peer->write(frame(1, now + 500));
        QTRY_COMPARE(history().size(), 1);
        client.setActive(false);
        QTRY_COMPARE(peer->state(), QLocalSocket::UnconnectedState);
        QVERIFY(history().isEmpty());
        QVERIFY(!client.reading()["available"].toBool());
    }

    void sensorAndCoreHistory()
    {
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        SystemMonitorClient client(nullptr, daemon.fullServerName());
        client.setMonitorVMs(true);
        client.setActive(true);
        QTRY_VERIFY(daemon.hasPendingConnections());
        auto *peer = daemon.nextPendingConnection();
        peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"cpu\",\"memory\",\"subscribe\"]}}\n");
        QTRY_VERIFY(peer->canReadLine());
        const auto request = QJsonDocument::fromJson(peer->readLine()).object();
        QCOMPARE(request["params"].toObject()["modules"].toArray(), QJsonArray({ "cpu", "memory" }));

        const auto now = QDateTime::currentMSecsSinceEpoch();
        auto tick = [&](int seq, QJsonObject cpu) {
            auto response = QJsonDocument::fromJson(frame(seq, now + seq)).object();
            auto state = response["result"].toObject();
            cpu.insert("usage", seq == 1 ? 0 : 40);
            state.insert("cpu", cpu);
            response.insert("result", state);
            peer->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
        };
        auto history = [&] { return client.reading()["coreSamples"].toList(); };
        QJsonObject cpu { { "temperature", 52.5 }, { "frequency", 4125 }, { "count", 2 },
            { "coreUsage", QJsonArray { 0, 0 } } };
        tick(1, cpu);
        QTRY_COMPARE(history().size(), 1);
        QCOMPARE(client.reading()["vms"].toMap()["status"].toString(), "unsupported");
        QCOMPARE(client.reading()["coreIds"].toList(), QVariantList({ 0, 1 }));
        QCOMPARE(client.reading()["coreUsage"].toList().first().toDouble(), -1.0);
        QCOMPARE(client.reading()["temperature"].toDouble(), 52.5);
        QCOMPARE(client.reading()["frequency"].toDouble(), 4125);
        cpu.insert("coreUsage", QJsonArray { 0, 80 });
        cpu.insert("frequency", -1);
        cpu.insert("temperature", 0);
        tick(2, cpu);
        QTRY_COMPARE(history().size(), 2);
        QVERIFY(!client.reading().contains("temperature"));
        QVERIFY(!client.reading().contains("frequency"));
        QCOMPARE(history().last().toMap()["cores"].toList(), QVariantList({ 0.0, 80.0 }));
        cpu.insert("coreIds", QJsonArray { 0, 3 });
        tick(3, cpu);
        QTRY_COMPARE(history().size(), 1);
        QCOMPARE(client.reading()["coreIds"].toList(), QVariantList({ 0, 3 }));
        QCOMPARE(client.reading()["samples"].toList().size(), 3);
        cpu.insert("coreIds", QJsonArray { 3, 3 });
        tick(4, cpu);
        QTRY_VERIFY(history().isEmpty());
        cpu.remove("coreIds");
        cpu.insert("coreUsage", QJsonArray { 13, 119 });
        tick(5, cpu);
        QTRY_COMPARE(client.reading()["time"].toLongLong(), now + 5);
        QVERIFY(!client.reading().contains("coreUsage"));
        QVERIFY(client.reading()["available"].toBool());
        cpu.insert("coreUsage", QJsonArray { 0, 80 });
        for (int i = 6; i < 140; ++i)
            tick(i, cpu);
        QTRY_COMPARE(history().size(), 121);
        client.setActive(false);
        QVERIFY(history().isEmpty());
    }

    void virtualMachineSubscription()
    {
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        SystemMonitorClient client(nullptr, daemon.fullServerName());
        client.setActive(true);
        QTRY_VERIFY(daemon.hasPendingConnections());
        auto *peer = daemon.nextPendingConnection();
        peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"cpu\",\"memory\",\"subscribe\",\"vms\"]}}\n");
        auto checkModules = [&](const QJsonArray &expected) {
            QTRY_VERIFY(peer->canReadLine());
            const auto request = QJsonDocument::fromJson(peer->readLine()).object();
            QCOMPARE(request["method"].toString(), "setModules");
            QCOMPARE(request["params"].toObject()["modules"].toArray(), expected);
        };
        checkModules({ "cpu", "memory" });
        for (int i = 0; i < 2; ++i) {
            QTRY_VERIFY(peer->canReadLine());
            peer->readLine();
        }
        const auto now = QDateTime::currentMSecsSinceEpoch();
        auto tick = [&](int seq, const QJsonObject &report) {
            auto response = QJsonDocument::fromJson(frame(seq, now + seq, 30)).object();
            auto state = response["result"].toObject();
            state.insert("vms", report);
            response.insert("result", state);
            peer->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
        };
        const QJsonObject vm { { "name", "Desktop" }, { "cpuPercent", 20.5 }, { "vcpus", 4 },
            { "vcpuPercent", 40 }, { "memoryBytes", 5368709120LL }, { "ignored", "private" } };
        const QJsonObject report { { "supported", true }, { "hostCpuPercent", 9.5 }, { "guests", QJsonArray { vm } } };
        tick(1, report);
        QTRY_VERIFY(client.reading()["available"].toBool());
        QVERIFY(!client.reading().contains("vms"));
        client.setMonitorVMs(true);
        checkModules({ "cpu", "memory", "vms" });
        QCOMPARE(client.reading()["vms"].toMap()["status"].toString(), "waiting");
        tick(2, report);
        QTRY_COMPARE(client.reading()["vms"].toMap()["status"].toString(), "available");
        const auto vms = client.reading()["vms"].toMap();
        QCOMPARE(vms["hostCpuPercent"].toDouble(), 9.5);
        const auto row = vms["guests"].toList().first().toMap();
        QCOMPARE(row["name"].toString(), "Desktop");
        QCOMPARE(row["cpuPercent"].toDouble(), 20.5);
        QCOMPARE(row["vcpuPercent"].toDouble(), 40);
        QCOMPARE(row["memoryBytes"].toLongLong(), 5368709120LL);
        QVERIFY(!row.contains("ignored"));
        tick(3, { { "supported", false } });
        QTRY_COMPARE(client.reading()["vms"].toMap()["status"].toString(), "unavailable");
        client.setMonitorVMs(false);
        checkModules({ "cpu", "memory" });
        QVERIFY(!client.reading().contains("vms"));
        tick(4, report);
        QTRY_COMPARE(client.reading()["samples"].toList().size(), 4);
        QVERIFY(!client.reading().contains("vms"));
        QVERIFY(!daemon.hasPendingConnections());
    }

    void teardownWhileConnected()
    {
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        QLocalSocket *peer = nullptr;
        int interrupts = 0;
        {
            SystemMonitorClient client(nullptr, daemon.fullServerName());
            connect(&client, &HyprhwmonSource::interrupted, this, [&] { ++interrupts; });
            client.setActive(true);
            QTRY_VERIFY(daemon.hasPendingConnections());
            peer = daemon.nextPendingConnection();
            peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"cpu\",\"memory\",\"subscribe\"]}}\n");
            QTRY_VERIFY(peer->canReadLine());
            peer->write(frame(1, QDateTime::currentMSecsSinceEpoch()));
            QTRY_VERIFY(client.reading()["available"].toBool());
        }
        QTRY_COMPARE(peer->state(), QLocalSocket::UnconnectedState);
        QCOMPARE(interrupts, 0);
    }

    void unavailableAndRecovery()
    {
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        SystemMonitorClient client(nullptr, daemon.fullServerName());
        client.setActive(true);
        QTRY_VERIFY(daemon.hasPendingConnections());
        auto *peer = daemon.nextPendingConnection();
        peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"cpu\",\"subscribe\"]}}\n");
        QTRY_COMPARE(peer->state(), QLocalSocket::UnconnectedState);
        QVERIFY(!client.reading()["available"].toBool());
        QVERIFY(!client.reading()["status"].toString().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(daemon.hasPendingConnections(), 8000);
        peer = daemon.nextPendingConnection();
        peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"cpu\",\"memory\",\"subscribe\"]}}\n");
        QTRY_VERIFY(peer->canReadLine());
        peer->write(frame(1, QDateTime::currentMSecsSinceEpoch()));
        QTRY_VERIFY(client.reading()["available"].toBool());
        peer->disconnectFromServer();
        QTRY_VERIFY(!client.reading()["available"].toBool());
        QVERIFY(!client.reading().contains("samples"));
    }
};

QTEST_GUILESS_MAIN(SystemMonitorTest)
#include "system_monitor_test.moc"
