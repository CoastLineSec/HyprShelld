#include "screen_portal.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusUnixFileDescriptor>
#include <QDBusVirtualObject>
#include <QTemporaryFile>
#include <QtTest>
#include <unistd.h>

using namespace HyprShelld;

struct Stream {
    uint id;
    QVariantMap properties;
};
Q_DECLARE_METATYPE(Stream)

QDBusArgument &operator<<(QDBusArgument &argument, const Stream &stream)
{
    argument.beginStructure();
    argument << stream.id << stream.properties;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, Stream &stream)
{
    argument.beginStructure();
    argument >> stream.id >> stream.properties;
    argument.endStructure();
    return argument;
}

namespace {
const QString name = QStringLiteral("org.freedesktop.portal.Desktop");
const QString backend = QStringLiteral("org.freedesktop.impl.portal.desktop.hyprland");
const QString desktop = QStringLiteral("/org/freedesktop/portal/desktop");

class Portal final : public QDBusVirtualObject {
public:
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &call, const QDBusConnection &bus) override
    {
        const auto method = call.member();
        if (method == "GetAll") {
            ++checks;
            const auto interface = call.arguments().first().toString();
            QVariantMap value{{"version", 2u}};
            if (interface.endsWith(".ScreenCast"))
                value.insert("AvailableSourceTypes", sources);
            if (interface.endsWith(".Screenshot"))
                value.insert("version", screenshotVersion);
            return bus.send(call.createReply(value));
        }
        if (method == "Close") {
            if (call.path() == session)
                ++sessionClosures;
            if (call.path() == lastRequest)
                ++requestClosures;
            return bus.send(call.createReply());
        }
        methods << method;
        if (method == "OpenPipeWireRemote") {
            if (denyRemote)
                return bus.send(call.createErrorReply(QDBusError::AccessDenied, "Unavailable"));
            QDBusUnixFileDescriptor fd;
            int fds[2];
            if (::pipe(fds) != 0)
                return false;
            fd.giveFileDescriptor(fds[0]);
            ::close(fds[1]);
            return bus.send(call.createReply(QVariant::fromValue(fd)));
        }

        const auto opts = qdbus_cast<QVariantMap>(call.arguments().last());
        const auto suffix = call.service().sliced(1).replace(u'.', u'_') + u'/';
        lastRequest = desktop + "/request/" + suffix + opts.value("handle_token").toString();
        QVariantMap result;
        if (method == "CreateSession") {
            session = desktop + "/session/" + suffix + opts.value("session_handle_token").toString();
            result.insert("session_handle", session);
        } else if (method == "SelectSources") {
            selected = opts;
        } else if (method == "Start") {
            QList<Stream> streams;
            if (!emptyStreams)
                streams.append(Stream{42, {}});
            result.insert("streams", QVariant::fromValue(streams));
        } else if (method == "Screenshot") {
            interactive = opts.value("interactive").toBool();
            result.insert("uri", uri);
        } else {
            return false;
        }
        // Cover a fast response racing the request path reply.
        if (method != hold)
            respond(bus, lastRequest, method == deny ? 1u : 0u, result);
        return bus.send(call.createReply(QVariant::fromValue(QDBusObjectPath(
            mismatch ? lastRequest + "_different" : lastRequest))));
    }

    void respond(const QDBusConnection &bus, const QString &path, uint code, const QVariantMap &result)
    {
        auto signal = QDBusMessage::createSignal(path, "org.freedesktop.portal.Request", "Response");
        signal << code << result;
        bus.send(signal);
    }

    QStringList methods;
    QString lastRequest, session, hold, deny, uri;
    QVariantMap selected;
    int sessionClosures = 0, requestClosures = 0, checks = 0;
    uint sources = 7, screenshotVersion = 2;
    bool interactive = false, emptyStreams = false, denyRemote = false, mismatch = false;
};
} // namespace

class ScreenPortalTest final : public QObject {
    Q_OBJECT
    QDBusConnection service = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "portal-fixture");
    Portal fixture;

private slots:
    void initTestCase()
    {
        qDBusRegisterMetaType<Stream>();
        qDBusRegisterMetaType<QList<Stream>>();
        QVERIFY(service.registerVirtualObject(desktop, &fixture, QDBusConnection::SubPath));
        QVERIFY(service.registerService(name));
    }

    void init()
    {
        fixture.methods.clear();
        fixture.checks = fixture.requestClosures = fixture.sessionClosures = 0;
        fixture.deny.clear();
        fixture.hold.clear();
        fixture.uri.clear();
        fixture.sources = 7;
        fixture.screenshotVersion = 2;
        fixture.interactive = fixture.emptyStreams = fixture.denyRemote = fixture.mismatch = false;
    }

    void passiveAvailabilityAndBackendDetection()
    {
        ScreenPortal client;
        client.testSharing();
        client.testCapture();
        client.setActive(true);
        client.testSharing();
        QTRY_VERIFY(!client.checking());
        QCOMPARE(fixture.checks, 3);
        QVERIFY(client.connected() && client.sharingAvailable() && client.captureAvailable());
        QVERIFY(client.fileChooserAvailable());
        QVERIFY(!client.hyprlandRunning());
        QVERIFY(service.registerService(backend));
        QTRY_VERIFY(client.hyprlandRunning());
        QVERIFY(service.unregisterService(backend));
        QTRY_VERIFY(!client.hyprlandRunning());
        fixture.sources = 4;
        fixture.screenshotVersion = 1;
        client.refresh();
        QTRY_VERIFY(!client.checking());
        QVERIFY(!client.sharingAvailable() && !client.captureAvailable());
        client.testSharing();
        client.testCapture();
        QVERIFY(fixture.methods.isEmpty());
    }

    void sharesOnceAndReleases()
    {
        ScreenPortal client;
        client.setActive(true);
        QTRY_VERIFY(!client.checking());
        client.testSharing();
        QVERIFY(client.busy());
        client.testSharing();
        client.testCapture();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(fixture.methods, QStringList({"CreateSession", "SelectSources", "Start", "OpenPipeWireRemote"}));
        QCOMPARE(fixture.selected.value("types").toUInt(), 3u);
        QVERIFY(!fixture.selected.value("multiple").toBool());
        QVERIFY(!fixture.selected.contains("restore_token"));
        QVERIFY(client.status().contains("connection received"));
        QTRY_COMPARE(fixture.sessionClosures, 1);
    }

    void failedHandoffsReleaseSession_data()
    {
        QTest::addColumn<QString>("failure");
        for (auto error : {"cancel", "empty", "denied", "mismatch"})
            QTest::newRow(error) << QString::fromLatin1(error);
    }

    void failedHandoffsReleaseSession()
    {
        QFETCH(QString, failure);
        fixture.deny = failure == "cancel" ? "SelectSources" : "";
        fixture.emptyStreams = failure == "empty";
        fixture.denyRemote = failure == "denied";
        fixture.mismatch = failure == "mismatch";
        ScreenPortal client;
        client.setActive(true);
        QTRY_VERIFY(!client.checking());
        client.testSharing();
        QTRY_VERIFY(!client.busy());
        QTRY_COMPARE(fixture.sessionClosures, 1);
        QVERIFY(client.status().contains(failure == "cancel" ? "cancelled" : "failed"));
        QCOMPARE(fixture.methods.contains("OpenPipeWireRemote"), fixture.denyRemote);
    }

    void cancelAndLockDiscardLateSignals()
    {
        ScreenPortal client;
        client.setActive(true);
        QTRY_VERIFY(!client.checking());
        fixture.hold = "SelectSources";
        client.testSharing();
        QTRY_COMPARE(fixture.methods.size(), 2);
        const auto stale = fixture.lastRequest;
        client.cancel();
        QVERIFY(client.status().contains("Dismiss any picker"));
        QTRY_COMPARE(fixture.requestClosures, 1);
        QTRY_COMPARE(fixture.sessionClosures, 1);
        client.testSharing();
        QTRY_COMPARE(fixture.methods.size(), 4);
        fixture.respond(service, stale, 0, {});
        fixture.respond(QDBusConnection::sessionBus(), fixture.lastRequest, 0, {});
        QTest::qWait(40);
        QVERIFY(client.busy());
        QCOMPARE(fixture.methods.size(), 4);
        client.setActive(false);
        QTRY_COMPARE(fixture.requestClosures, 2);
        QTRY_COMPARE(fixture.sessionClosures, 2);
        QVERIFY(!client.busy() && !client.connected() && client.status().isEmpty());
    }

    void screenshotNeedsExplicitActionAndLocalResult()
    {
        QTemporaryFile file;
        QVERIFY(file.open());
        QVERIFY(file.write("mock") > 0);
        QVERIFY(file.flush());
        ScreenPortal client;
        client.setActive(true);
        QTRY_VERIFY(!client.checking());
        fixture.uri = "https://invalid.test/example.png";
        client.testCapture();
        QTRY_VERIFY(!client.busy());
        QVERIFY(fixture.interactive);
        QVERIFY(client.capturePath().isEmpty());
        fixture.uri = QUrl::fromLocalFile(file.fileName()).toString();
        client.testCapture();
        QTRY_COMPARE(client.capturePath(), file.fileName());
        client.setActive(false);
        QVERIFY(client.capturePath().isEmpty());
    }

    void absentCaptureHelpersNeverFallBackToFullScreen()
    {
        ScreenPortal client;
        client.setActive(true);
        QTRY_VERIFY(!client.checking());
        const auto original = qgetenv("PATH");
        qputenv("PATH", "/nonexistent");
        client.testCapture();
        qputenv("PATH", original);
        QVERIFY(!client.busy());
        QVERIFY(client.status().contains("slurp"));
        QVERIFY(fixture.methods.isEmpty());
    }

    void closingPageCancelsCapture()
    {
        fixture.hold = "Screenshot";
        {
            ScreenPortal client;
            client.setActive(true);
            QTRY_VERIFY(!client.checking());
            client.testCapture();
            QTRY_VERIFY(fixture.interactive);
        }
        QTRY_COMPARE(fixture.requestClosures, 1);
        QCOMPARE(fixture.sessionClosures, 0);
    }

    void serviceLossInvalidatesCapabilities()
    {
        ScreenPortal client;
        client.setActive(true);
        QTRY_VERIFY(!client.checking());
        fixture.hold = "SelectSources";
        client.testSharing();
        QTRY_COMPARE(fixture.methods.size(), 2);
        QVERIFY(service.unregisterService(name));
        QTRY_VERIFY(!client.connected() && !client.busy());
        QVERIFY(!client.sharingAvailable() && !client.captureAvailable());
        QVERIFY(service.registerService(name));
        QTRY_VERIFY(client.connected() && !client.checking());
        QCOMPARE(fixture.methods.size(), 2);
    }
};

QTEST_GUILESS_MAIN(ScreenPortalTest)
#include "screen_portal_test.moc"
