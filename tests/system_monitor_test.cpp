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

    void memoryDetails()
    {
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        SystemMonitorClient client(nullptr, daemon.fullServerName());
        client.setActive(true);
        QTRY_VERIFY(daemon.hasPendingConnections());
        auto *peer = daemon.nextPendingConnection();
        peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"cpu\",\"memory\",\"subscribe\"]}}\n");
        QTRY_VERIFY(peer->canReadLine());
        const auto now = QDateTime::currentMSecsSinceEpoch();
        auto tick = [&](int seq, QJsonObject memory) {
            auto response = QJsonDocument::fromJson(frame(seq, now + seq)).object();
            auto state = response["result"].toObject();
            memory.insert("used", 600);
            memory.insert("total", 800);
            state.insert("memory", memory);
            response.insert("result", state);
            peer->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
            QTRY_COMPARE(client.reading()["time"].toLongLong(), now + seq);
        };
        auto details = [&] { return client.reading()["memoryDetails"].toMap(); };

        const QJsonObject some { { "avg10", 100 }, { "avg60", 2.25 }, { "avg300", 0.01 } };
        const QJsonObject full { { "avg10", 0 }, { "avg60", 0 }, { "avg300", 0 } };
        tick(1, { { "available", 200 }, { "free", 25 }, { "cached", 300 }, { "shared", 150 },
            { "buffers", 0 }, { "reclaimable", 14 }, { "swaptotal", 1000 }, { "swapfree", 875 },
            { "pressure", QJsonObject { { "some", some }, { "full", full } } } });
        QCOMPARE(details()["availableKiB"].toInt(), 200);
        QCOMPARE(details()["freeKiB"].toInt(), 25);
        QCOMPARE(details()["cachedKiB"].toInt(), 300);
        QCOMPARE(details()["sharedKiB"].toInt(), 150);
        QVERIFY(details().contains("buffersKiB"));
        QCOMPARE(details()["buffersKiB"].toInt(), 0);
        QCOMPARE(details()["reclaimableKiB"].toInt(), 14);
        QCOMPARE(details()["swapTotalKiB"].toInt(), 1000);
        QCOMPARE(details()["swapUsedKiB"].toInt(), 125);
        QCOMPARE(details()["swapPercent"].toDouble(), 12.5);
        QCOMPARE(details()["some"].toList(), QVariantList({ 100.0, 2.25, 0.01 }));
        QCOMPARE(details()["full"].toList(), QVariantList({ 0.0, 0.0, 0.0 }));

        auto invalid = some;
        invalid.insert("avg60", 101);
        tick(2, { { "cached", 801 }, { "free", -1 }, { "buffers", 1.5 }, { "shared", "50" },
            { "available", 12 }, { "swaptotal", 30 }, { "swapfree", 31 },
            { "pressure", QJsonObject { { "some", invalid }, { "full", full } } } });
        QCOMPARE(details().keys(), QStringList { "full" });
        QCOMPARE(client.reading()["memoryPercent"].toDouble(), 75.0);
        tick(3, { { "swaptotal", 0 }, { "swapfree", 0 }, { "free", 0 } });
        QVERIFY(details().contains("swapTotalKiB"));
        QCOMPARE(details()["swapTotalKiB"].toInt(), 0);
        QVERIFY(!details().contains("swapPercent"));
        QVERIFY(!details().contains("full"));
        tick(4, { { "swaptotal", 40 } });
        QVERIFY(!client.reading().contains("memoryDetails"));
        QCOMPARE(client.reading()["samples"].toList().size(), 4);
    }

    void storageSubscription()
    {
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        SystemMonitorClient client(nullptr, daemon.fullServerName());
        client.setActive(true);
        QTRY_VERIFY(daemon.hasPendingConnections());
        auto *peer = daemon.nextPendingConnection();
        peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"cpu\",\"memory\",\"disk\",\"diskmounts\",\"subscribe\"]}}\n");
        auto modules = [&] {
            return QJsonDocument::fromJson(peer->readLine()).object()["params"].toObject()["modules"].toArray();
        };
        QTRY_VERIFY(peer->canReadLine());
        QCOMPARE(modules(), QJsonArray({ "cpu", "memory" }));
        for (int i = 0; i < 2; ++i) {
            QTRY_VERIFY(peer->canReadLine());
            peer->readLine();
        }
        const auto now = QDateTime::currentMSecsSinceEpoch();
        QJsonObject mount { { "device", "/dev/mapper/private" }, { "mountpoint", "/" }, { "fstype", "ext4" },
            { "sizeBytes", 800 }, { "usedBytes", 500 }, { "availBytes", 280 }, { "drives", QJsonArray { "sda" } } };
        auto tick = [&](int seq, const QJsonArray &rows) {
            auto response = QJsonDocument::fromJson(frame(seq, now + seq)).object();
            auto state = response["result"].toObject();
            state.insert("disk", QJsonObject { { "devices", rows } });
            state.insert("diskmounts", QJsonArray { mount, mount, QJsonObject { { "mountpoint", "/bad" } } });
            response.insert("result", state);
            peer->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
            QTRY_COMPARE(client.reading()["time"].toLongLong(), now + seq);
        };
        auto report = [&] { return client.reading()["storage"].toMap(); };
        auto first = [&] { return report()["devices"].toList().value(0).toMap(); };
        auto aggregate = [&] { return report()["all"].toMap(); };
        QJsonObject a { { "name", "sda" }, { "model", "Example" }, { "diskSeq", 1 }, { "sizeBytes", 1000 },
            { "readRate", 128 }, { "writeRate", 256 }, { "rateValid", true }, { "serial", "private" } };
        QJsonObject b { { "name", "vda" }, { "readRate", 0 }, { "writeRate", 0 } };
        tick(1, { a });
        QVERIFY(!client.reading().contains("storage"));
        client.setMonitorDrives(true);
        QTRY_VERIFY(peer->canReadLine());
        QCOMPARE(modules(), QJsonArray({ "cpu", "memory", "disk" }));
        tick(2, { b, a });
        QCOMPARE(first()["name"].toString(), QStringLiteral("sda"));
        QCOMPARE(first()["sizeBytes"].toInt(), 1000);
        QVERIFY(!first().contains("read") && !first().contains("serial"));
        QVERIFY(!report().contains("mounts"));
        client.setMonitorStorage(true);
        client.setMonitorDrives(false);
        QTRY_VERIFY(peer->canReadLine());
        QCOMPARE(modules(), QJsonArray({ "cpu", "memory", "disk", "diskmounts" }));
        client.setMonitorDriveHealth(true);
        client.setMonitorSensors(true);
        client.setApplicationPids({ 19 });
        tick(3, { b, a });
        QCOMPARE(client.reading()["applications"].toMap()["status"].toString(), QStringLiteral("unsupported"));
        QCOMPARE(client.reading()["sensors"].toMap()["status"].toString(), QStringLiteral("unsupported"));
        QCOMPARE(client.reading()["driveHealth"].toMap()["status"].toString(), QStringLiteral("unsupported"));
        QVERIFY(!aggregate().contains("read")); // Legacy zero during warm-up.
        QCOMPARE(report()["mounts"].toList().size(), 1);
        const auto fs = report()["mounts"].toList().first().toMap();
        QCOMPARE(fs["drives"].toStringList(), QStringList { "sda" });
        QCOMPARE(fs["available"].toInt(), 280);
        QVERIFY(!fs.contains("device"));
        tick(4, { a, b });
        QCOMPARE(first()["samples"].toList().size(), 2);
        QCOMPARE(aggregate()["read"].toDouble(), 128.0);
        b.insert("writeRate", 512);
        tick(5, { b, a });
        QCOMPARE(aggregate()["write"].toDouble(), 768.0);
        QCOMPARE(aggregate()["samples"].toList().size(), 2);
        a.insert("diskSeq", 2);
        tick(6, { a, b });
        QCOMPARE(first()["samples"].toList().size(), 1);
        QCOMPARE(aggregate()["samples"].toList().size(), 1);
        a.insert("rateValid", false);
        tick(7, { a });
        QVERIFY(!first().contains("samples") && !aggregate().contains("write"));
        a.insert("rateValid", true);
        a.insert("writeRate", -1);
        mount.insert("availBytes", 301);
        tick(8, { a, QJsonObject { { "name", "sda1" } } });
        QVERIFY(report()["mounts"].toList().isEmpty());
        QCOMPARE(report()["devices"].toList().size(), 1);
        QVERIFY(!first().contains("samples"));
        tick(9, { b });
        QCOMPARE(aggregate()["samples"].toList().size(), 1);
        client.setMonitorStorage(false);
        QVERIFY(!client.reading().contains("storage"));
        QTRY_VERIFY(peer->canReadLine());
        QCOMPARE(modules(), QJsonArray({ "cpu", "memory" }));
        tick(10, { b });
        QVERIFY(!client.reading().contains("storage"));
        QCOMPARE(client.reading()["samples"].toList().size(), 10);
    }

    void applicationUsage()
    {
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        SystemMonitorClient client(nullptr, daemon.fullServerName());
        client.setActive(true);
        QTRY_VERIFY(daemon.hasPendingConnections());
        auto *peer = daemon.nextPendingConnection();
        peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"cpu\",\"memory\",\"processes\",\"applicationUsage\",\"subscribe\"]}}\n");
        for (int i = 0; i < 3; ++i) {
            QTRY_VERIFY(peer->canReadLine());
            QVERIFY(!peer->readLine().contains("processes"));
        }
        peer->write(frame(1, QDateTime::currentMSecsSinceEpoch()));
        QTRY_VERIFY(client.reading()["available"].toBool());
        auto report = [&] { return client.reading()["applications"].toMap(); };
        auto owners = [&] { return report()["owners"].toMap(); };
        auto request = [&](int id, const QJsonArray &pids) {
            QTRY_VERIFY(peer->canReadLine());
            const auto msg = QJsonDocument::fromJson(peer->readLine()).object();
            QCOMPARE(msg["id"].toInt(), id);
            QCOMPARE(msg["method"].toString(), QStringLiteral("applicationUsage"));
            QCOMPARE(msg["params"].toObject()["pids"].toArray(), pids);
        };
        auto reply = [&](int id, const QJsonArray &rows) {
            const QJsonObject report { { "id", id }, { "result", QJsonObject { { "applications", rows } } } };
            peer->write(QJsonDocument(report).toJson(QJsonDocument::Compact) + '\n');
        };
        QVERIFY(!peer->canReadLine() && report().isEmpty());
        client.setApplicationPids({ 9, 1, -1, 5, 9 });
        request(5, { 5, 9 });
        client.setApplicationPids({ 5, 9 });
        QJsonObject row { { "pid", 5 }, { "startTicks", 123 }, { "processCount", 3 },
            { "rssKiB", 22500 }, { "cmdline", "private" }, { "user", "private" } };
        reply(5, { row });
        QTRY_COMPARE(owners().size(), 1);
        const auto owner = owners()["5"].toMap();
        QCOMPARE(owner["start"].toString(), QStringLiteral("123"));
        QCOMPARE(owner["count"].toInt(), 3);
        QCOMPARE(owner["rssKiB"].toInt(), 22500);
        QVERIFY(!owner.contains("cpu") && !owner.contains("cmdline") && !owner.contains("user"));
        request(6, { 5, 9 });
        row.insert("cpuPercent", 0);
        reply(6, { row });
        QTRY_VERIFY(owners()["5"].toMap().contains("cpu"));
        QCOMPARE(owners()["5"].toMap()["cpu"].toDouble(), 0.0);

        client.setApplicationPids({ 6 });
        request(7, { 6 });
        client.setApplicationPids({ 5, 6 });
        request(8, { 5, 6 });
        reply(7, { row });
        peer->write(frame(2, QDateTime::currentMSecsSinceEpoch()));
        QTRY_COMPARE(client.reading()["samples"].toList().size(), 2);
        QCOMPARE(report()["status"].toString(), QStringLiteral("waiting"));
        reply(8, { row, row });
        QTRY_COMPARE(report()["status"].toString(), QStringLiteral("unavailable"));
        client.setApplicationPids({ 9 });
        request(9, { 9 });
        reply(9, { row }); // Unrequested PID.
        QTRY_COMPARE(report()["status"].toString(), QStringLiteral("unavailable"));
        client.setApplicationPids({ 5 });
        request(10, { 5 });
        peer->write("{\"id\":10,\"error\":\"busy\"}\n");
        QTRY_COMPARE(report()["status"].toString(), QStringLiteral("unavailable"));
        QVERIFY(client.reading()["available"].toBool());
        client.setApplicationPids({});
        request(11, {});
        reply(11, {});
        peer->write(frame(3, QDateTime::currentMSecsSinceEpoch() + 1));
        QTRY_COMPARE(client.reading()["samples"].toList().size(), 3);
        QVERIFY(report().isEmpty() && !peer->canReadLine());
        QList<int> many;
        for (int i = 2; i <= 258; ++i)
            many.append(i);
        client.setApplicationPids(many);
        QCOMPARE(report()["status"].toString(), QStringLiteral("limit"));
        QVERIFY(!peer->canReadLine());
    }

    void boardSensors()
    {
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        SystemMonitorClient client(nullptr, daemon.fullServerName());
        client.setActive(true);
        QTRY_VERIFY(daemon.hasPendingConnections());
        auto *peer = daemon.nextPendingConnection();
        peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"cpu\",\"memory\",\"disk\",\"smartCached\",\"boardSensors\",\"sensors\",\"subscribe\"]}}\n");
        for (int i = 0; i < 3; ++i) {
            QTRY_VERIFY(peer->canReadLine());
            peer->readLine();
        }
        auto poll = [&](int id, const QString &method) {
            QTRY_VERIFY(peer->canReadLine());
            const auto request = QJsonDocument::fromJson(peer->readLine()).object();
            QCOMPARE(request["method"].toString(), method);
            QCOMPARE(request["id"].toInt(), id);
            QCOMPARE(request["params"], QJsonValue(QJsonObject {}));
        };
        auto reply = [&](int id, const QJsonArray &chips) {
            const QJsonObject report { { "id", id }, { "result", QJsonObject { { "chips", chips } } } };
            peer->write(QJsonDocument(report).toJson(QJsonDocument::Compact) + '\n');
        };
        auto sensors = [&] { return client.reading()["sensors"].toMap(); };
        auto channels = [&] { return sensors()["channels"].toList(); };
        auto first = [&] { return channels().value(0).toMap(); };
        peer->write(frame(1, QDateTime::currentMSecsSinceEpoch()));
        QTRY_VERIFY(client.reading()["available"].toBool());
        QVERIFY(sensors().isEmpty() && !peer->canReadLine());
        client.setMonitorSensors(true);
        poll(5, QStringLiteral("boardSensors"));
        QCOMPARE(sensors()["status"].toString(), QStringLiteral("waiting"));

        const QString id(32, 'a');
        QJsonObject temp { { "id", id }, { "label", "VRM" }, { "value", -2.5 } };
        QJsonObject fan { { "id", QString(32, 'b') }, { "label", "Pump" }, { "value", 0 } };
        QJsonObject chip { { "name", "board" }, { "hwmon", "hwmon11" }, { "path", "/private" },
            { "temps", QJsonArray { temp, QJsonObject { { "label", "absent" } } } },
            { "fans", QJsonArray { fan, QJsonObject { { "label", "bad" }, { "value", -1 } } } },
            { "voltages", QJsonArray { temp } } };
        reply(5, { chip });
        QTRY_COMPARE(channels().size(), 2);
        QCOMPARE(first()["id"].toString(), id);
        QVERIFY(first()["stable"].toBool());
        QCOMPARE(first()["value"].toDouble(), -2.5);
        const auto second = channels().at(1).toMap();
        QCOMPARE(second["kind"].toString(), QStringLiteral("fan"));
        QCOMPARE(second["value"].toInt(), 0);
        QVERIFY(!first().contains("path") && !first().contains("hwmon") && !first().contains("voltages"));

        poll(6, QStringLiteral("boardSensors"));
        chip.insert("hwmon", "hwmon2");
        chip.remove("fans");
        reply(6, { chip });
        QTRY_COMPARE(channels().size(), 1);
        QCOMPARE(first()["samples"].toList().size(), 2);
        client.setMonitorSensors(false);
        QVERIFY(sensors().isEmpty());
        client.setMonitorSensors(true);
        poll(7, QStringLiteral("boardSensors"));
        client.setMonitorSensors(false);
        client.setMonitorSensors(true);
        poll(8, QStringLiteral("boardSensors"));
        reply(7, { chip });
        peer->write(frame(2, QDateTime::currentMSecsSinceEpoch()));
        QTRY_COMPARE(client.reading()["samples"].toList().size(), 2);
        QCOMPARE(sensors()["status"].toString(), QStringLiteral("waiting"));
        reply(8, { chip, chip }); // Duplicate IDs cannot inherit a saved alias.
        QTRY_COMPARE(channels().size(), 2);
        QVERIFY(!first()["stable"].toBool() && !channels().last().toMap()["stable"].toBool());
        QVERIFY(first()["id"] != channels().last().toMap()["id"]);
        QCOMPARE(first()["samples"].toList().size(), 1);

        // Cached disk requests and sensor failures must remain independent.
        client.setMonitorStorage(true);
        client.setMonitorDriveHealth(true);
        QTRY_VERIFY(peer->canReadLine());
        peer->readLine(); // setModules
        auto response = QJsonDocument::fromJson(frame(3, QDateTime::currentMSecsSinceEpoch() + 1)).object();
        auto state = response["result"].toObject();
        const QJsonArray disks { QJsonObject { { "name", "sda" } } };
        state.insert("disk", QJsonObject { { "devices", disks } });
        response.insert("result", state);
        peer->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
        poll(9, QStringLiteral("smartCached"));
        poll(10, QStringLiteral("boardSensors"));
        peer->write("{\"id\":10,\"error\":\"unavailable\"}\n{\"id\":9,\"result\":{\"drives\":[]}}\n");
        QTRY_COMPARE(sensors()["status"].toString(), QStringLiteral("unavailable"));
        QCOMPARE(client.reading()["driveHealth"].toMap()["status"].toString(), QStringLiteral("available"));
        QVERIFY(channels().isEmpty() && client.reading()["available"].toBool());
        client.setActive(false);
        QVERIFY(sensors().isEmpty());
    }

    void cachedDriveHealth()
    {
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        SystemMonitorClient client(nullptr, daemon.fullServerName());
        client.setMonitorStorage(true);
        client.setActive(true);
        QTRY_VERIFY(daemon.hasPendingConnections());
        auto *peer = daemon.nextPendingConnection();
        peer->write("{\"hyprhwmon\":{\"protocol\":2,\"capabilities\":[\"cpu\",\"memory\",\"disk\",\"smartCached\",\"subscribe\"]}}\n");
        for (int i = 0; i < 3; ++i) {
            QTRY_VERIFY(peer->canReadLine());
            peer->readLine();
        }
        const auto now = QDateTime::currentMSecsSinceEpoch();
        auto tick = [&](int seq, int generation) {
            auto response = QJsonDocument::fromJson(frame(seq, now + seq)).object();
            auto state = response["result"].toObject();
            QJsonArray rows;
            if (generation)
                rows.append(QJsonObject { { "name", "sda" }, { "diskSeq", generation } });
            state.insert("disk", QJsonObject { { "devices", rows } });
            response.insert("result", state);
            peer->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
            QTRY_COMPARE(client.reading()["time"].toLongLong(), now + seq);
        };
        auto request = [&](int id) {
            QTRY_VERIFY(peer->canReadLine());
            const auto message = QJsonDocument::fromJson(peer->readLine()).object();
            QCOMPARE(message["method"].toString(), QStringLiteral("smartCached"));
            QCOMPARE(message["id"].toInt(), id);
            QCOMPARE(message["params"], QJsonValue(QJsonObject {}));
        };
        auto reply = [&](int id, const QJsonArray &drives) {
            const QJsonObject result { { "drives", drives } };
            const QJsonObject message { { "id", id }, { "result", result } };
            peer->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
        };
        auto report = [&] { return client.reading()["driveHealth"].toMap(); };
        auto rows = [&] { return report()["drives"].toMap(); };
        tick(1, 1);
        QVERIFY(!peer->canReadLine() && report().isEmpty());
        client.setMonitorDriveHealth(true);
        request(5);
        tick(2, 1);
        QVERIFY(!peer->canReadLine());
        QJsonObject drive { { "device", "/dev/sda" }, { "diskSeq", 1 }, { "source", "udisks" },
            { "updatedUnix", now / 1000 }, { "healthy", true }, { "tempC", 0 }, { "wearPercent", 0 },
            { "mediaErrors", 0 }, { "badSectors", -1 }, { "powerOnHours", "bad" }, { "serial", "private" } };
        reply(5, { drive, QJsonObject { { "device", "/dev/sdb" } } });
        QTRY_COMPARE(rows().size(), 1);
        const auto first = rows()["sda"].toMap();
        QVERIFY(first["healthy"].toBool());
        QCOMPARE(first["tempC"].toDouble(), 0.0);
        QVERIFY(first.contains("tempC") && first.contains("wearPercent") && first.contains("mediaErrors"));
        QVERIFY(!first.contains("serial") && !first.contains("badSectors") && !first.contains("powerOnHours"));

        tick(3, 2);
        request(6);
        QVERIFY(rows().isEmpty());
        tick(4, 3);
        request(7);
        reply(6, { drive });
        tick(5, 3);
        QCOMPARE(report()["status"].toString(), QStringLiteral("waiting"));
        reply(7, { drive }); // Wrong generation, even though the request matches.
        QTRY_COMPARE(report()["status"].toString(), QStringLiteral("available"));
        QVERIFY(rows()["sda"].toMap().isEmpty());

        client.setMonitorDriveHealth(false);
        QVERIFY(report().isEmpty());
        client.setMonitorDriveHealth(true);
        request(8);
        peer->write("{\"id\":8,\"error\":\"unavailable\"}\n");
        QTRY_COMPARE(report()["status"].toString(), QStringLiteral("unavailable"));
        QVERIFY(client.reading()["available"].toBool());
        tick(6, 4);
        request(9);
        tick(7, 0);
        reply(9, { drive });
        tick(8, 0);
        QVERIFY(!peer->canReadLine() && report().isEmpty());
        QCOMPARE(client.reading()["samples"].toList().size(), 8);
    }

    void gpuSubscription_data()
    {
        QTest::addColumn<bool>("byBus");
        QTest::newRow("board") << true;
        QTest::newRow("legacy-model") << false;
    }

    void gpuSubscription()
    {
        QFETCH(bool, byBus);
        QTemporaryDir dir;
        QLocalServer daemon;
        QVERIFY(daemon.listen(dir.filePath(QStringLiteral("hwmon"))));
        SystemMonitorClient client(nullptr, daemon.fullServerName());
        client.setMonitorGpus(true);
        client.setActive(true);
        QTRY_VERIFY(daemon.hasPendingConnections());
        auto *peer = daemon.nextPendingConnection();
        QJsonArray caps { "cpu", "memory", "gpu", "subscribe", "vms" };
        if (byBus)
            caps.append("gpuPciBus");
        QJsonObject hello { { "protocol", 2 }, { "capabilities", caps } };
        peer->write(QJsonDocument(QJsonObject { { "hyprhwmon", hello } }).toJson(QJsonDocument::Compact) + '\n');
        auto message = [&] { return QJsonDocument::fromJson(peer->readLine()).object(); };
        QTRY_VERIFY(peer->canReadLine());
        QCOMPARE(message()["params"].toObject()["modules"].toArray(), QJsonArray({ "cpu", "memory", "gpu" }));
        QCOMPARE(message()["method"].toString(), "acquire");
        QCOMPARE(message()["method"].toString(), "subscribe");

        const auto now = QDateTime::currentMSecsSinceEpoch();
        int seq = 0;
        auto tick = [&](QJsonArray cards) {
            ++seq;
            auto response = QJsonDocument::fromJson(frame(seq, now + seq)).object();
            auto state = response["result"].toObject();
            state.insert("gpus", cards);
            response.insert("result", state);
            peer->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
            QTRY_COMPARE(client.reading()["time"].toLongLong(), now + seq);
        };
        auto watch = [&](QJsonArray expected) {
            QTRY_VERIFY(peer->canReadLine());
            const auto request = message();
            QCOMPARE(request["method"].toString(), "setGpuIds");
            QCOMPARE(request["params"].toObject()["pciIds"].toArray(), expected);
        };
        auto cards = [&] { return client.reading()["gpus"].toList(); };
        const QString bus1 = "0000:03:00.0", bus2 = "0000:04:00.0", model = "8086:56a0";
        QJsonObject first { { "pciBus", bus1 }, { "pciId", model }, { "displayName", "Intel Arc" },
            { "vendor", "Intel" }, { "temperature", 0 }, { "coreClockMHz", 2400 } };
        auto second = first;
        second.insert("pciBus", bus2);
        tick({ first, second });
        QCOMPARE(cards().size(), 2);
        QVERIFY(!peer->canReadLine()); // Settings discovery, no sensor watch
        QCOMPARE(cards()[0].toMap()["busy"].toDouble(), -1.0);
        QVERIFY(!cards()[0].toMap().contains("temperature"));

        client.setGpuDevices({ "auto", bus1, bus2 });
        watch(byBus ? QJsonArray { bus1, bus2 } : QJsonArray { model });
        first.insert("busyPercent", 0);
        first.insert("busySource", "drm-clients");
        first.insert("powerWatts", 0);
        first.insert("temperature", 41);
        first.insert("vramTotalMB", 8192);
        first.insert("vramUsedMB", 1536);
        second.insert("busyPercent", 100);
        tick({ first, second });
        const auto idle = cards()[0].toMap();
        QCOMPARE(idle["busy"].toDouble(), 0.0);
        QVERIFY(idle["clientActivity"].toBool());
        QVERIFY(idle.contains("power"));
        QCOMPARE(idle["power"].toDouble(), 0.0);
        QCOMPARE(idle["temperature"].toDouble(), 41);
        QCOMPARE(idle["usedMiB"].toDouble(), 1536);
        QCOMPARE(cards()[1].toMap()["busy"].toDouble(), 100.0);

        first.insert("busyPercent", 7);
        tick({ second, first });
        const auto history = cards()[1].toMap()["samples"].toList();
        QCOMPARE(history.size(), 2);
        QCOMPARE(history.first().toMap()["busy"].toDouble(), 0.0);
        QCOMPARE(history.last().toMap()["busy"].toDouble(), 7.0);
        QVERIFY(!peer->canReadLine());

        first.insert("busyPercent", 101);
        first.insert("vramUsedMB", 9000);
        first.insert("powerWatts", -10);
        tick({ first, first, QJsonObject { { "pciBus", "invalid" } } });
        if (byBus)
            watch({ bus1 });
        QCOMPARE(cards().size(), 1);
        const auto invalid = cards()[0].toMap();
        QCOMPARE(invalid["busy"].toDouble(), -1.0);
        QVERIFY(!invalid.contains("power") && !invalid.contains("samples") && !invalid.contains("usedMiB"));
        QCOMPARE(invalid["totalMiB"].toDouble(), 8192);
        client.setGpuDevices({ bus2 });
        watch({});
        tick({ second });
        watch({ byBus ? bus2 : model });
        QCOMPARE(cards()[0].toMap()["samples"].toList().size(), 1);
        client.setMonitorVMs(true);
        QTRY_VERIFY(peer->canReadLine());
        QCOMPARE(message()["params"].toObject()["modules"].toArray(), QJsonArray({ "cpu", "memory", "vms", "gpu" }));
        client.setMonitorGpus(false);
        watch({});
        QCOMPARE(message()["params"].toObject()["modules"].toArray(), QJsonArray({ "cpu", "memory", "vms" }));
        tick({ second });
        QVERIFY(!client.reading().contains("gpus"));
        QVERIFY(client.reading()["samples"].toList().size() >= 5);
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
