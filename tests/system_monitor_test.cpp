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
