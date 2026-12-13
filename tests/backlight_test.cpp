#include "backlight.h"

#include <QDBusConnectionInterface>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <limits>

using namespace HyprShelld;

namespace {
const QString service = QStringLiteral("org.freedesktop.login1");
const QString session = QStringLiteral("/org/freedesktop/login1/session/auto");

void writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(data), data.size());
}

void panel(const QString &root, const QString &name, QByteArray type, uint maximum, uint requested, uint actual)
{
    const QString path = root + '/' + name;
    QVERIFY(QDir().mkpath(path));
    writeFile(path + "/type", type);
    writeFile(path + "/max_brightness", QByteArray::number(maximum));
    writeFile(path + "/brightness", QByteArray::number(requested));
    writeFile(path + "/actual_brightness", QByteArray::number(actual));
}

class Session final : public QDBusVirtualObject {
public:
    QString directory;
    QList<QVariantList> writes;
    bool denied = false;
    bool hold = false;
    QDBusMessage delayed;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.interface() != "org.freedesktop.login1.Session" || message.member() != "SetBrightness"
            || message.signature() != "ssu" || message.path() != session)
            return false;
        const auto args = message.arguments();
        writes.append(args);
        if (denied || hold) {
            auto error = message.createErrorReply(QDBusError::AccessDenied, "Session is not in foreground");
            if (hold) {
                delayed = error;
                return true;
            }
            return connection.send(error);
        }
        if (args[0].toString() != "backlight")
            return false;
        const auto target = directory + '/' + args[1].toString();
        writeFile(target + "/brightness", QByteArray::number(args[2].toUInt()));
        writeFile(target + "/actual_brightness", QByteArray::number(args[2].toUInt()));
        return connection.send(message.createReply());
    }
};
}

class BacklightTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY(clientBus.isConnected() && providerBus.isConnected());
        QVERIFY(providerBus.registerVirtualObject(session, &login));
    }

    void init()
    {
        login.writes.clear();
        login.hold = login.denied = false;
        login.delayed = {};
        QCOMPARE(providerBus.interface()->registerService(service, QDBusConnectionInterface::DontQueueService,
                QDBusConnectionInterface::AllowReplacement).value(), QDBusConnectionInterface::ServiceRegistered);
    }

    void cleanup() { providerBus.unregisterService(service); }

    void choosesAndFollowsPhysicalPanel()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        login.directory = root.path();
        panel(root.path(), "gpu0", "raw", 100, 80, 75);
        panel(root.path(), "platform0", "platform", 60, 24, 24);
        panel(root.path(), "firmware0", "firmware", 10, 6, 5);
        Backlight client(clientBus, root.path());
        QVERIFY(!client.available());
        client.setActive(true);
        QCOMPARE(client.percent(), 50);
        QCOMPARE(client.stepPercent(), 10);
        writeFile(root.filePath("firmware0/actual_brightness"), "4\n");
        QTRY_COMPARE(client.percent(), 40);
        QCOMPARE(login.writes.size(), 0);
        QVERIFY(QDir(root.filePath("firmware0")).removeRecursively());
        QTRY_COMPARE(client.stepPercent(), 2);
        QCOMPARE(client.percent(), 40);
        QVERIFY(QFile::remove(root.filePath("platform0/actual_brightness")));
        writeFile(root.filePath("platform0/brightness"), "6");
        QTRY_COMPARE(client.percent(), 10);
        writeFile(root.filePath("platform0/brightness"), "61");
        QTRY_COMPARE(client.percent(), 75);
        writeFile(root.filePath("gpu0/max_brightness"), "0");
        QTRY_VERIFY(!client.available());
        panel(root.path(), "new-panel", "firmware", 8, 2, 2);
        QTRY_VERIFY(client.available());
        QCOMPARE(client.percent(), 25);
        client.setActive(false);
        QVERIFY(!client.available());
        client.setPercent(15);
        QVERIFY(login.writes.isEmpty());
    }

    void writesThroughSessionAndReadsBack()
    {
        QTemporaryDir root;
        login.directory = root.path();
        panel(root.path(), "panel0", "raw", 7, 2, 2);
        Backlight widget(clientBus, root.path());
        Backlight settings(clientBus, root.path());
        widget.setActive(true);
        settings.setActive(true);
        QCOMPARE(widget.percent(), 29);
        QCOMPARE(widget.stepPercent(), 14);
        widget.setPercent(101);
        widget.setPercent(-1);
        widget.setPercent(29);
        QVERIFY(login.writes.isEmpty());
        widget.setPercent(80);
        QVERIFY(widget.busy());
        QCOMPARE(widget.percent(), 29);
        widget.setPercent(40);
        QTRY_VERIFY(!widget.busy());
        QCOMPARE(login.writes, (QList<QVariantList>{{"backlight", "panel0", 6U}}));
        QCOMPARE(widget.percent(), 86);
        QTRY_COMPARE(settings.percent(), 86);
        login.denied = true;
        settings.setPercent(15);
        QTRY_VERIFY(!settings.busy());
        QCOMPARE(settings.percent(), 86);
        QVERIFY(settings.errorText().contains("foreground"));
        login.denied = false;
        settings.setPercent(1);
        QTRY_COMPARE(settings.percent(), 14);
        QVERIFY(settings.errorText().isEmpty());
        settings.setPercent(0);
        QTRY_COMPARE(settings.percent(), 0);
        QCOMPARE(login.writes.last().last().toUInt(), 0U);
        writeFile(root.filePath("panel0/max_brightness"), "4294967295");
        QTRY_COMPARE(settings.stepPercent(), 1);
        writeFile(root.filePath("panel0/actual_brightness"), "1");
        QTRY_COMPARE(settings.percent(), 1);
        settings.setPercent(0);
        QTRY_COMPARE(settings.percent(), 0);
        writeFile(root.filePath("panel0/actual_brightness"), "4294967294");
        QTRY_COMPARE(settings.percent(), 99);
        settings.setPercent(100);
        QTRY_COMPARE(settings.percent(), 100);
        QCOMPARE(login.writes.last().last().toUInt(), std::numeric_limits<uint>::max());
    }

    void ownerReplacementNotifiesWithTheSamePanel()
    {
        QTemporaryDir root;
        login.directory = root.path();
        panel(root.path(), "panel0", "raw", 100, 60, 60);
        Backlight view(clientBus, root.path());
        view.setActive(true);
        login.hold = true;
        view.setPercent(70);
        QTRY_COMPARE(login.delayed.type(), QDBusMessage::ErrorMessage);
        QSignalSpy changes(&view, &Backlight::changed);
        const auto previousRevision = view.deviceRevision();
        auto replacement = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "backlight-replacement");
        QVERIFY(replacement.registerVirtualObject(session, &login));
        QCOMPARE(replacement.interface()->registerService(service, QDBusConnectionInterface::ReplaceExistingService)
                 .value(), QDBusConnectionInterface::ServiceRegistered);
        QTRY_VERIFY(!changes.isEmpty());
        QVERIFY(view.available() && !view.busy());
        QVERIFY(view.deviceRevision() != previousRevision);
        QCOMPARE(view.percent(), 60);
        QVERIFY(providerBus.send(login.delayed));
        login.hold = false;
        view.setPercent(65);
        QTRY_COMPARE(view.percent(), 65);
        QVERIFY(view.errorText().isEmpty());
        QVERIFY(replacement.unregisterService(service));
        replacement.unregisterObject(session);
    }

    void staleWriteCannotAffectReplacement()
    {
        QTemporaryDir root;
        login.directory = root.path();
        panel(root.path(), "panel0", "raw", 100, 20, 20);
        Backlight view(clientBus, root.path());
        view.setActive(true);
        login.hold = true;
        view.setPercent(10);
        QTRY_COMPARE(login.delayed.type(), QDBusMessage::ErrorMessage);
        const auto oldRevision = view.deviceRevision();
        panel(root.path(), "panel1", "firmware", 100, 75, 75);
        QTRY_COMPARE(view.percent(), 75);
        QVERIFY(view.deviceRevision() != oldRevision && !view.busy());
        QVERIFY(providerBus.send(login.delayed));
        login.hold = false;
        view.setPercent(77);
        QTRY_COMPARE(view.percent(), 77);
        QVERIFY(view.errorText().isEmpty());
        QCOMPARE(login.writes.last()[1].toString(), "panel1");
        QVERIFY(providerBus.unregisterService(service));
        QTRY_VERIFY(!view.available());
        view.setPercent(40);
        QVERIFY(providerBus.registerService(service));
        QTRY_VERIFY(view.available());
        QCOMPARE(view.percent(), 77);
        QCOMPARE(login.writes.size(), 2);
    }

private:
    Session login;
    QDBusConnection clientBus = QDBusConnection::sessionBus();
    QDBusConnection providerBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "backlight-provider");
};

QTEST_GUILESS_MAIN(BacklightTest)
#include "backlight_test.moc"
