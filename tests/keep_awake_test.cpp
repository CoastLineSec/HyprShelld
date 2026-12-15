#include "keep_awake.h"

#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QtTest>
#include <fcntl.h>
#include <unistd.h>

using namespace HyprShelld;

namespace {
const QString service = QStringLiteral("org.freedesktop.login1");
const QString path = QStringLiteral("/org/freedesktop/login1");

class LoginFixture final : public QDBusVirtualObject {
public:
    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(const QDBusMessage &request, const QDBusConnection &bus) override
    {
        ++calls;
        last = request;
        if (reject)
            return bus.send(request.createErrorReply("org.freedesktop.DBus.Error.AccessDenied", "Unavailable"));
        if (delay) {
            request.setDelayedReply(true);
            return true;
        }
        return grant(bus);
    }

    bool grant(const QDBusConnection &bus)
    {
        int pipe[2];
        if (::pipe2(pipe, O_CLOEXEC | O_NONBLOCK) != 0)
            return false;
        reader.giveFileDescriptor(pipe[0]);
        QDBusUnixFileDescriptor writer;
        writer.giveFileDescriptor(pipe[1]);
        return bus.send(last.createReply(QVariant::fromValue(writer)));
    }

    bool held() const
    {
        char byte;
        return reader.isValid() && ::read(reader.fileDescriptor(), &byte, 1) == -1 && errno == EAGAIN;
    }

    int calls = 0;
    bool delay = false;
    bool reject = false;
    QDBusMessage last;
    QDBusUnixFileDescriptor reader;
};
} // namespace

class KeepAwakeTest final : public QObject {
    Q_OBJECT
    QDBusConnection fixtureBus_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "awake-fixture");
    QDBusConnection clientBus_ = QDBusConnection::sessionBus();
    LoginFixture login_;
    qint64 now_ = 120000;

private slots:
    void initTestCase()
    {
        QVERIFY(fixtureBus_.registerVirtualObject(path, &login_));
        QVERIFY(fixtureBus_.registerService(service));
    }

    void init()
    {
        login_.calls = 0;
        login_.delay = login_.reject = false;
        now_ = 120000;
    }

    void validateScopeAndDuration()
    {
        KeepAwake session(clientBus_, [this] { return now_; }, true);
        session.start("60", "both");
        QVERIFY(!session.active() && !session.busy());
        session.setPermitted(true);
        for (auto input : {"", "-1", "0", "01", "15m", "999999999"}) {
            session.start(input, "both");
            QVERIFY(!session.errorMessage().isEmpty());
        }
        session.start("15", "sleep");
        QVERIFY(!session.active() && !session.busy());
        QCOMPARE(login_.calls, 0);
        for (const QString &duration : {QString("15"), QString("30"), QString("60"), QString("120")}) {
            session.start(duration, "display");
            QVERIFY(session.displayRequested());
            QCOMPARE(session.remainingSeconds(), duration.toInt() * 60);
            QCOMPARE(session.duration(), duration);
            QCOMPARE(session.scope(), "display");
            QVERIFY(session.errorMessage().isEmpty());
        }
        session.start("indefinite", "display");
        QCOMPARE(session.remainingSeconds(), -1);
        session.stop();
        QVERIFY(!session.active() && !session.displayRequested());
        QCOMPARE(session.remainingSeconds(), 0);
        QCOMPARE(login_.calls, 0);
    }

    void logindOnlyBlocksIdleAndReleasesOnScopeChange()
    {
        KeepAwake session(clientBus_, [this] { return now_; }, true);
        session.setPermitted(true);
        session.start("60", "both");
        QVERIFY(session.busy() && !session.active() && !session.displayRequested());
        QTRY_VERIFY(!session.busy());
        QVERIFY2(session.active(), qPrintable(session.errorMessage()));
        QVERIFY(session.displayRequested());
        QVERIFY(login_.held());
        QCOMPARE(login_.calls, 1);
        QCOMPARE(login_.last.interface(), "org.freedesktop.login1.Manager");
        QCOMPARE(login_.last.member(), "Inhibit");
        const auto args = login_.last.arguments();
        QCOMPARE(args.size(), 4);
        QCOMPARE(args[0].toString(), "idle");
        QCOMPARE(args[1].toString(), "HyprShelld");
        QVERIFY(!args[2].toString().isEmpty());
        QCOMPARE(args[3].toString(), "block");
        session.start("indefinite", "suspend");
        QVERIFY(session.active() && !session.displayRequested());
        QCOMPARE(session.remainingSeconds(), -1);
        QVERIFY(login_.held());
        QCOMPARE(login_.calls, 1);
        session.start("15", "display");
        QVERIFY(session.displayRequested());
        QTRY_VERIFY(!login_.held());
        session.setPermitted(false);
        QVERIFY(!session.active());
        session.setPermitted(true);
        QVERIFY(!session.active());
    }

    void expiresAcrossSuspend()
    {
        KeepAwake session(clientBus_, [this] { return now_; }, true);
        session.setPermitted(true);
        session.start("15", "both");
        QTRY_VERIFY(session.active());
        QCOMPARE(session.remainingSeconds(), 900);
        now_ += 899500;
        QTRY_COMPARE_WITH_TIMEOUT(session.remainingSeconds(), 1, 2500);
        now_ += 180000;
        QTRY_VERIFY_WITH_TIMEOUT(!session.active(), 2000);
        QCOMPARE(session.remainingSeconds(), 0);
        QVERIFY(!session.displayRequested());
        QTRY_VERIFY(!login_.held());
    }

    void refusePartialActivationAndKeepTheOldSession()
    {
        KeepAwake session(clientBus_, [this] { return now_; }, true);
        login_.reject = true;
        session.setPermitted(true);
        session.start("30", "both");
        QTRY_VERIFY(!session.busy());
        QVERIFY(!session.active() && !session.displayRequested());
        QVERIFY(!session.errorMessage().isEmpty());
        session.start("15", "display");
        session.start("30", "both");
        QTRY_VERIFY(!session.busy());
        QCOMPARE(session.scope(), "display");
        QCOMPARE(session.duration(), "15");
        QVERIFY(!session.errorMessage().isEmpty());
    }

    void noDisplayProtocolAndProcessExit()
    {
        {
            KeepAwake session(clientBus_, [this] { return now_; }, false);
            session.setPermitted(true);
            session.start("15", "both");
            QVERIFY(!session.active() && !session.busy());
            QCOMPARE(login_.calls, 0);
            session.start("indefinite", "suspend");
            QTRY_VERIFY(session.active());
            QVERIFY(login_.held());
            QVERIFY(!session.displayRequested());
        }
        QTRY_VERIFY(!login_.held());
    }

    void lateGrantAfterLockOrRemoval()
    {
        KeepAwake session(clientBus_, [this] { return now_; }, true);
        login_.delay = true;
        session.setPermitted(true);
        session.start("15", "both");
        session.start("120", "both");
        QTRY_COMPARE(login_.calls, 1);
        session.setPermitted(false);
        QVERIFY(!session.busy());
        session.setPermitted(true);
        session.start("30", "display");
        QVERIFY(login_.grant(fixtureBus_));
        QTRY_VERIFY(!login_.held());
        QVERIFY(session.displayRequested());
        QCOMPARE(session.duration(), "30");
        QCOMPARE(session.scope(), "display");
    }

    void stopAndOwnerLoss()
    {
        KeepAwake session(clientBus_, [this] { return now_; }, true);
        session.setPermitted(true);
        session.start("indefinite", "both");
        QTRY_VERIFY(session.active());
        session.stop();
        QTRY_VERIFY(!login_.held());
        QVERIFY(!session.active() && !session.displayRequested());
        session.start("30", "both");
        QTRY_VERIFY(session.active());
        QVERIFY(fixtureBus_.unregisterService(service));
        QTRY_VERIFY(!session.active());
        QVERIFY(!session.errorMessage().isEmpty());
        QTRY_VERIFY(!login_.held());
        QVERIFY(fixtureBus_.registerService(service));
    }
};

QTEST_GUILESS_MAIN(KeepAwakeTest)
#include "keep_awake_test.moc"
