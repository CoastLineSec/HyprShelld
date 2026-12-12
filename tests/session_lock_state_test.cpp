#include "session_lock_state.h"
#include "sleep_transition.h"
#include "hyprland-lock-notify-v1-server.h"

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVirtualObject>
#include <QPointer>
#include <QSignalSpy>
#include <QTest>
#include <poll.h>
#include <sys/socket.h>
#include <utility>
#include <wayland-client.h>

namespace HyprShelld {

class SleepServices final : public QDBusVirtualObject {
public:
    int startRequests = 0;
    int lockStatusChecks = 0;
    bool rejectStart = false;
    QList<QDBusMessage> sleepCalls;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        if (message.path() == u"/org/freedesktop/login1") {
            sleepCalls.append(message);
            return bus.send(message.createReply());
        }
        if (message.member() == u"StartUnit"
            && message.arguments() == QVariantList({"hyprshelld-lock.service", "fail"})) {
            ++startRequests;
            if (rejectStart)
                return bus.send(message.createErrorReply(QDBusError::Failed, "Locker failed"));
            return bus.send(message.createReply(QVariant::fromValue(QDBusObjectPath("/org/freedesktop/systemd1/job/1"))));
        }
        if (message.member() == u"LoadUnit")
            ++lockStatusChecks;
        return bus.send(message.createErrorReply(QDBusError::UnknownMethod, "No unit information"));
    }
};

// Exercise the actual wire ordering against a private in-process compositor.
class SessionLockStateTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(fixture_.registerVirtualObject("/org/freedesktop/systemd1", &services_));
        QVERIFY(fixture_.registerVirtualObject("/org/freedesktop/login1", &services_));
        QVERIFY(fixture_.registerService("org.freedesktop.systemd1"));
        QVERIFY(fixture_.registerService("org.freedesktop.login1"));
    }

    void init()
    {
        server_ = wl_display_create();
        QVERIFY(server_);
        int fd[2];
        QCOMPARE(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fd), 0);
        QVERIFY(wl_client_create(server_, fd[0]));
        client_ = wl_display_connect_to_fd(fd[1]);
        QVERIFY(client_);
        registry_ = wl_display_get_registry(client_);
        QVERIFY(registry_);
        state_ = new SessionLockState(this);
        static const wl_registry_listener globals{
            .global = [](void *data, wl_registry *registry, uint32_t id, const char *interface, uint32_t) {
                if (qstrcmp(interface, hyprland_lock_notifier_v1_interface.name) == 0) {
                    auto *test = static_cast<SessionLockStateTest *>(data);
                    test->globalId_ = id;
                    if (test->state_)
                        test->state_->subscribe(test->client_, registry, id);
                }
            },
            .global_remove = [](void *data, wl_registry *, uint32_t id) {
                auto *test = static_cast<SessionLockStateTest *>(data);
                if (id == test->globalId_ && test->state_)
                    test->state_->resetSubscription();
            },
        };
        wl_registry_add_listener(registry_, &globals, this);
        locked_ = false;
        services_.startRequests = 0;
        services_.lockStatusChecks = 0;
        services_.rejectStart = false;
        services_.sleepCalls.clear();
    }

    void cleanup()
    {
        delete state_.data();
        if (registry_)
            wl_registry_destroy(std::exchange(registry_, nullptr));
        if (client_)
            wl_display_disconnect(std::exchange(client_, nullptr));
        if (server_) {
            wl_display_destroy_clients(server_);
            wl_display_destroy(std::exchange(server_, nullptr));
        }
        global_ = nullptr;
        subscriber_ = nullptr;
    }

    void unlockedStartupAndLiveTransitions()
    {
        QSignalSpy changes(state_.data(), &SessionLockState::desktopVisibleChanged);
        QVERIFY(!state_->desktopVisible());
        exchangeMessages();
        QVERIFY(!state_->desktopVisible()); // No protocol advertised.

        publish();
        exchangeMessages(); // First learn the global and request a subscription.
        QVERIFY(!state_->desktopVisible());
        exchangeMessages(); // The compositor has processed subscription and sync.
        QVERIFY(state_->desktopVisible());
        QCOMPARE(changes.count(), 1);

        QVERIFY(subscriber_);
        hyprland_lock_notification_v1_send_locked(subscriber_);
        exchangeMessages();
        QVERIFY(!state_->desktopVisible());
        hyprland_lock_notification_v1_send_unlocked(subscriber_);
        exchangeMessages();
        QVERIFY(state_->desktopVisible());
        QCOMPARE(changes.count(), 3);

        withdraw();
        exchangeMessages();
        QVERIFY(!state_->desktopVisible());
        QCOMPARE(changes.count(), 4);
    }

    void alreadyLockedAndRebound()
    {
        QSignalSpy changes(state_.data(), &SessionLockState::desktopVisibleChanged);
        QSignalSpy stateChanges(state_.data(), &SessionLockState::stateChanged);
        QCOMPARE(state_->state(), SessionLockState::State::Unknown);
        locked_ = true;
        publish();
        exchangeMessages();
        exchangeMessages();
        QVERIFY(subscriber_);
        QVERIFY(!state_->desktopVisible());
        QCOMPARE(state_->state(), SessionLockState::State::Locked);
        QCOMPARE(stateChanges.count(), 1);
        QCOMPARE(changes.count(), 0); // No brief exposure before the initial locked event.

        withdraw();
        exchangeMessages();
        hyprland_lock_notification_v1_send_unlocked(subscriber_); // Stale subscription.
        exchangeMessages();
        QCOMPARE(changes.count(), 0);
        QCOMPARE(state_->state(), SessionLockState::State::Unknown);
        QCOMPARE(stateChanges.count(), 2);

        locked_ = false;
        publish();
        exchangeMessages();
        QVERIFY(!state_->desktopVisible());
        exchangeMessages();
        QVERIFY(state_->desktopVisible());
        QCOMPARE(changes.count(), 1);
        QCOMPARE(state_->state(), SessionLockState::State::Unlocked);
        QCOMPARE(stateChanges.count(), 3);
    }

    void removedBeforeInitialSync()
    {
        QSignalSpy changes(state_.data(), &SessionLockState::desktopVisibleChanged);
        publish();
        exchangeMessages();
        withdraw();
        exchangeMessages(); // Removal precedes the pending response from the old subscription.
        exchangeMessages();
        QVERIFY(!state_->desktopVisible());
        QCOMPARE(changes.count(), 0);
    }

    void sleepWaitsForCompositor_data()
    {
        QTest::addColumn<bool>("hibernate");
        QTest::addColumn<bool>("alreadyLocked");
        QTest::newRow("suspend") << false << false;
        QTest::newRow("hibernate") << true << false;
        QTest::newRow("suspend-while-locked") << false << true;
        QTest::newRow("hibernate-while-locked") << true << true;
    }

    void sleepWaitsForCompositor()
    {
        QFETCH(bool, hibernate);
        QFETCH(bool, alreadyLocked);
        QObject owner;
        auto *transition = new SleepTransition(bus_, bus_, &owner);
        QSignalSpy finished(transition, &SleepTransition::finished);
        locked_ = alreadyLocked;
        startGuarded(transition, hibernate);

        if (!alreadyLocked) {
            // The subsequent LoadUnit confirms LockRequest has processed the successful StartUnit reply.
            QTRY_COMPARE(services_.lockStatusChecks, 1);
            QCOMPARE(services_.startRequests, 1);
            QVERIFY(services_.sleepCalls.isEmpty());
            QVERIFY(finished.isEmpty());

            auto *duplicate = new SleepTransition(bus_, bus_, &owner);
            QSignalSpy rejected(duplicate, &SleepTransition::finished);
            duplicate->start(!hibernate, true);
            QCOMPARE(rejected.size(), 1);
            QVERIFY(!rejected.first().first().toString().isEmpty());
            QVERIFY(subscriber_);
            hyprland_lock_notification_v1_send_locked(subscriber_);
            exchangeMessages();
        }

        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(finished.first().first().toString().isEmpty());
        QCOMPARE(services_.startRequests, alreadyLocked ? 0 : 1);
        QCOMPARE(services_.sleepCalls.size(), 1);
        const auto &call = services_.sleepCalls.first();
        QCOMPARE(call.interface(), "org.freedesktop.login1.Manager");
        QCOMPARE(call.member(), hibernate ? "HibernateWithFlags" : "SuspendWithFlags");
        QCOMPARE(call.signature(), "t");
        QCOMPARE(call.arguments().first().toULongLong(), 1ULL);
        QVERIFY(!call.isInteractiveAuthorizationAllowed());
    }

    void failedLockCancelsSleep_data()
    {
        QTest::addColumn<bool>("rejectStart");
        QTest::newRow("locker-rejects-start") << true;
        QTest::newRow("observer-lost") << false;
    }

    void failedLockCancelsSleep()
    {
        QFETCH(bool, rejectStart);
        services_.rejectStart = rejectStart;
        QObject owner;
        auto *transition = new SleepTransition(bus_, bus_, &owner);
        QSignalSpy finished(transition, &SleepTransition::finished);
        startGuarded(transition, true);
        if (!rejectStart) {
            QTRY_COMPARE(services_.lockStatusChecks, 1);
            withdraw();
            exchangeMessages();
        }
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!finished.first().first().toString().isEmpty());
        QCOMPARE(services_.startRequests, 1);
        QVERIFY(services_.sleepCalls.isEmpty());
    }

private:
    static void destroy(wl_client *, wl_resource *resource) { wl_resource_destroy(resource); }

    void startGuarded(SleepTransition *transition, bool hibernate)
    {
        transition->start(hibernate, true);
        delete state_.data();
        state_ = transition->findChild<SessionLockState *>();
        QVERIFY(state_);
        publish();
        exchangeMessages();
        exchangeMessages();
    }

    void publish()
    {
        global_ = wl_global_create(server_, &hyprland_lock_notifier_v1_interface, 1, this,
            [](wl_client *client, void *data, uint32_t, uint32_t id) {
                auto *manager = wl_resource_create(client, &hyprland_lock_notifier_v1_interface, 1, id);
                static const struct hyprland_lock_notifier_v1_interface requests{
                    .destroy = destroy,
                    .get_lock_notification = [](wl_client *client, wl_resource *manager, uint32_t id) {
                        auto *test = static_cast<SessionLockStateTest *>(wl_resource_get_user_data(manager));
                        test->subscriber_ = wl_resource_create(client, &hyprland_lock_notification_v1_interface, 1, id);
                        static const struct hyprland_lock_notification_v1_interface subscription{.destroy = destroy};
                        wl_resource_set_implementation(test->subscriber_, &subscription, test, [](wl_resource *resource) {
                            auto *owner = static_cast<SessionLockStateTest *>(wl_resource_get_user_data(resource));
                            if (resource == owner->subscriber_)
                                owner->subscriber_ = nullptr;
                        });
                        if (test->locked_)
                            hyprland_lock_notification_v1_send_locked(test->subscriber_);
                    },
                };
                wl_resource_set_implementation(manager, &requests, data, nullptr);
            });
        QVERIFY(global_);
    }

    void withdraw() { wl_global_remove(std::exchange(global_, nullptr)); }

    void exchangeMessages()
    {
        QVERIFY(wl_display_flush(client_) >= 0);
        QCOMPARE(wl_event_loop_dispatch(wl_display_get_event_loop(server_), 0), 0);
        wl_display_flush_clients(server_);
        pollfd watch{.fd = wl_display_get_fd(client_), .events = POLLIN, .revents = 0};
        if (poll(&watch, 1, 0) == 1)
            QVERIFY(wl_display_dispatch(client_) >= 0);
        QCOMPARE(wl_display_get_error(client_), 0);
    }

    SleepServices services_;
    QDBusConnection fixture_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "lock-sleep-fixture");
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QPointer<SessionLockState> state_;
    wl_display *server_ = nullptr;
    wl_display *client_ = nullptr;
    wl_registry *registry_ = nullptr;
    wl_resource *subscriber_ = nullptr;
    wl_global *global_ = nullptr;
    uint32_t globalId_ = 0;
    bool locked_ = false;
};

} // namespace HyprShelld

QTEST_GUILESS_MAIN(HyprShelld::SessionLockStateTest)
#include "session_lock_state_test.moc"
