#include "hyprland-lock-notify-v1-server.h"
#include "lock_login/lock_admission.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <QTest>
#include <memory>
#include <unistd.h>

namespace {
constexpr auto loginName = "org.freedesktop.login1";
constexpr auto loginPath = "/org/freedesktop/login1";
constexpr auto compositorSession = "/org/freedesktop/login1/session/_32";
constexpr auto otherSession = "/org/freedesktop/login1/session/_31";

class Logind final : public QDBusVirtualObject {
public:
    QList<uint> lookups;
    QList<bool> writes;
    QStringList wrongPaths;
    bool reject = false;
    bool silent = false;
    bool unmapped = false;
    bool defer = false;
    QDBusMessage delayed;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        if (message.path() == loginPath && message.interface() == "org.freedesktop.login1.Manager"
            && message.member() == "GetSessionByPID" && message.signature() == "u") {
            const auto pid = message.arguments().first().toUInt();
            lookups.append(pid);
            if (unmapped)
                return bus.send(message.createErrorReply("org.freedesktop.login1.NoSessionForPID", "Unmapped"));
            const auto path = pid == uint(getpid()) ? compositorSession : otherSession;
            const auto response = message.createReply(QVariant::fromValue(QDBusObjectPath(path)));
            if (!defer)
                return bus.send(response);
            delayed = response;
            return true;
        }
        if (message.interface() != "org.freedesktop.login1.Session"
            || message.member() != "SetLockedHint" || message.signature() != "b")
            return false;
        if (message.path() != compositorSession)
            wrongPaths.append(message.path());
        writes.append(message.arguments().first().toBool());
        if (silent)
            return true;
        if (reject)
            return bus.send(message.createErrorReply(QDBusError::AccessDenied, "Denied"));
        return bus.send(message.createReply());
    }
};
}

class LockHintTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY(runtime_.isValid());
        QVERIFY(QDir(runtime_.path()).mkdir("hyprshelld-lock"));
        lease_.setFileName(runtime_.filePath("hyprshelld-lock/run.lock"));
        const auto address = qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS");
        QVERIFY(address.startsWith("unix:path=/tmp/") || address.startsWith("unix:abstract=/tmp/"));
        bus_ = QDBusConnection::connectToBus(address, "hint-fixture");
        QVERIFY(bus_.isConnected());
        QProcessEnvironment environment;
        environment.insert("DBUS_SYSTEM_BUS_ADDRESS", address);
        environment.insert("DBUS_SESSION_BUS_ADDRESS", "unix:path=" + runtime_.filePath("unused"));
        environment.insert("XDG_RUNTIME_DIR", runtime_.path());
        environment.insert("XDG_SESSION_ID", "1"); // Another session for the same user.
        environment.insert("WAYLAND_DISPLAY", "wayland-42");
        observer_.setProcessEnvironment(environment);
        observer_.setProgram(QStringLiteral(LOCK_HINT_EXECUTABLE));
    }

    void init()
    {
        QVERIFY(lease_.open(QIODevice::ReadWrite, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        QVERIFY(HyprShelld::markLockAdmission(lease_.handle(), getpid()));
        login_ = std::make_unique<Logind>();
        QVERIFY(bus_.registerVirtualObject(loginPath, login_.get(), QDBusConnection::SubPath));
        QVERIFY(bus_.registerService(loginName));
        server_ = wl_display_create();
        QVERIFY(server_);
        QCOMPARE(wl_display_add_socket(server_, runtime_.filePath("wayland-42").toUtf8()), 0);
        QVERIFY(wl_global_create(server_, &hyprland_lock_notifier_v1_interface, 1, this, bind));
        auto *loop = wl_display_get_event_loop(server_);
        notifier_ = std::make_unique<QSocketNotifier>(wl_event_loop_get_fd(loop), QSocketNotifier::Read);
        connect(notifier_.get(), &QSocketNotifier::activated, this, [this, loop] {
            QCOMPARE(wl_event_loop_dispatch(loop, 0), 0);
            wl_display_flush_clients(server_);
        });
        replay_ = false;
        errors_.clear();
    }

    void cleanup()
    {
        if (observer_.state() != QProcess::NotRunning) {
            observer_.kill();
            QVERIFY(observer_.waitForFinished());
        }
        lease_.close();
        notifier_.reset();
        wl_display_destroy_clients(server_);
        wl_display_destroy(server_);
        bus_.unregisterService(loginName);
        bus_.unregisterObject(loginPath);
        QVERIFY(login_->wrongPaths.isEmpty());
    }

    void reportsOnlyConfirmedTransitions()
    {
        start();
        // The compositor emits nothing for a refused lock or a competing
        // locker. In particular, registry sync is not an unlock.
        QTest::qWait(60);
        QVERIFY(login_->writes.isEmpty());
        publish(true);
        QTRY_COMPARE(login_->writes, QList<bool>{true});
        QCOMPARE(login_->lookups, QList<uint>{uint(getpid())});
        // Only the child holds the admission through exec, just as the
        // real locker does. Its death is not an unlock.
        QProcess locker;
        locker.setChildProcessModifier([fd = lease_.handle(), &locker] {
            if (fcntl(fd, F_SETFD, 0) < 0)
                locker.failChildProcessModifier("cannot inherit lease", errno);
        });
        locker.start("/usr/bin/sleep", {"30"});
        QVERIFY(locker.waitForStarted());
        lease_.close();
        QVERIFY(lease_.open(QIODevice::ReadOnly));
        QVERIFY(HyprShelld::hasLockAdmission(lease_.handle(), getpid()));
        locker.kill();
        QVERIFY(locker.waitForFinished());
        QVERIFY(!HyprShelld::hasLockAdmission(lease_.handle(), getpid()));
        QTest::qWait(60);
        QCOMPARE(login_->writes, QList<bool>{true});
        // A replacement locker can receive another confirmation.
        publish(true);
        QTest::qWait(60);
        QCOMPARE(login_->writes, QList<bool>{true});
        publish(false);
        QTRY_COMPARE(login_->writes, (QList<bool>{true, false}));
    }

    void refusedRequestWithExistingLock_data()
    {
        QTest::addColumn<bool>("otherDisplay");
        QTest::newRow("unrelated-lock") << false;
        QTest::newRow("different-compositor") << true;
    }

    void refusedRequestWithExistingLock()
    {
        QFETCH(bool, otherDisplay);
        lease_.close();
        QVERIFY(lease_.open(QIODevice::ReadWrite));
        if (otherDisplay)
            QVERIFY(HyprShelld::markLockAdmission(lease_.handle(), getpid() + 1));
        replay_ = true;
        start();
        publish(false);
        QTest::qWait(100);
        QVERIFY(login_->writes.isEmpty());
        QVERIFY(login_->lookups.isEmpty());
        // A fresh invocation gets a fresh open file description. Reusing
        // it would merge adjacent byte-range locks across both attempts.
        lease_.close();
        QVERIFY(lease_.open(QIODevice::ReadWrite));
        QVERIFY(HyprShelld::markLockAdmission(lease_.handle(), getpid()));
        publish(true);
        QTRY_COMPARE(login_->writes, QList<bool>{true});
    }

    void failedAttemptHasNoConfirmation()
    {
        start();
        lease_.close();
        publish(false); // A stray unlock must not clear a pre-existing hint.
        QTest::qWait(100);
        QVERIFY(login_->writes.isEmpty());
        QVERIFY(login_->lookups.isEmpty());
    }

    void unlockDuringLookup()
    {
        login_->defer = true;
        start();
        publish(true);
        QTRY_COMPARE(login_->lookups, QList<uint>{uint(getpid())});
        publish(false);
        QTest::qWait(50);
        QVERIFY(login_->writes.isEmpty());
        login_->defer = false;
        QVERIFY(bus_.send(login_->delayed));
        QTRY_COMPARE(login_->writes, (QList<bool>{true, false}));
    }

    void lockedAtSubscription()
    {
        replay_ = true;
        start();
        QTRY_COMPARE(login_->writes, QList<bool>{true});
        publish(false);
        QTRY_COMPARE(login_->writes, (QList<bool>{true, false}));
    }

    void disconnectIsNotUnlock()
    {
        start();
        publish(true);
        QTRY_COMPARE(login_->writes, QList<bool>{true});
        wl_display_destroy_clients(server_);
        QTest::qWait(100);
        QCOMPARE(login_->writes, QList<bool>{true});
    }

    void unknownSessionDoesNotGuess()
    {
        login_->unmapped = true;
        start();
        publish(true);
        QTRY_COMPARE(warnings(), 1);
        QVERIFY(login_->writes.isEmpty());
    }

    void unavailable_data()
    {
        QTest::addColumn<bool>("missing");
        QTest::addColumn<bool>("silent");
        QTest::newRow("missing") << true << false;
        QTest::newRow("denied") << false << false;
        QTest::newRow("no-reply") << false << true;
    }

    void unavailable()
    {
        QFETCH(bool, missing);
        QFETCH(bool, silent);
        if (missing)
            QVERIFY(bus_.unregisterService(loginName));
        login_->silent = silent;
        login_->reject = !silent;
        start();
        publish(true);
        if (!missing)
            QTRY_COMPARE(login_->writes, QList<bool>{true});
        publish(false);
        if (!missing)
            QTRY_COMPARE(login_->writes, (QList<bool>{true, false}));
        QTRY_COMPARE(warnings(), 1);
        QTest::qWait(silent ? 1200 : 100);
        QCOMPARE(warnings(), 1);
    }

private:
    void start()
    {
        observer_.start();
        QVERIFY(observer_.waitForStarted());
        QTRY_VERIFY(subscriber_);
    }

    void publish(bool locked)
    {
        QVERIFY(subscriber_);
        if (locked)
            hyprland_lock_notification_v1_send_locked(subscriber_);
        else
            hyprland_lock_notification_v1_send_unlocked(subscriber_);
        wl_display_flush_clients(server_);
    }

    int warnings()
    {
        errors_ += observer_.readAllStandardError();
        return errors_.count("LockedHint");
    }

    static void destroy(wl_client *, wl_resource *resource) { wl_resource_destroy(resource); }
    static void bind(wl_client *client, void *data, uint32_t, uint32_t id)
    {
        auto *manager = wl_resource_create(client, &hyprland_lock_notifier_v1_interface, 1, id);
        static const struct hyprland_lock_notifier_v1_interface requests{
            .destroy = destroy,
            .get_lock_notification = [](wl_client *client, wl_resource *manager, uint32_t id) {
                auto *test = static_cast<LockHintTest *>(wl_resource_get_user_data(manager));
                test->subscriber_ = wl_resource_create(client, &hyprland_lock_notification_v1_interface, 1, id);
                static const struct hyprland_lock_notification_v1_interface events{.destroy = destroy};
                wl_resource_set_implementation(test->subscriber_, &events, test, [](wl_resource *resource) {
                    auto *owner = static_cast<LockHintTest *>(wl_resource_get_user_data(resource));
                    if (resource == owner->subscriber_)
                        owner->subscriber_ = nullptr;
                });
                if (test->replay_)
                    hyprland_lock_notification_v1_send_locked(test->subscriber_);
            },
        };
        wl_resource_set_implementation(manager, &requests, data, nullptr);
    }

    QTemporaryDir runtime_{"/tmp/hsd-hint-XXXXXX"};
    QDBusConnection bus_{"unconnected"};
    std::unique_ptr<Logind> login_;
    QProcess observer_;
    QFile lease_;
    QByteArray errors_;
    std::unique_ptr<QSocketNotifier> notifier_;
    wl_display *server_ = nullptr;
    wl_resource *subscriber_ = nullptr;
    bool replay_ = false;
};

QTEST_GUILESS_MAIN(LockHintTest)
#include "lock_hint_test.moc"
