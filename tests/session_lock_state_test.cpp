#include "session_lock_state.h"
#include "hyprland-lock-notify-v1-server.h"

#include <QSignalSpy>
#include <QTest>
#include <memory>
#include <poll.h>
#include <sys/socket.h>
#include <utility>
#include <wayland-client.h>

namespace HyprShelld {

// Exercise the actual wire ordering against a private in-process compositor.
class SessionLockStateTest : public QObject {
    Q_OBJECT

private slots:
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
        state_ = std::make_unique<SessionLockState>();
        static const wl_registry_listener globals{
            .global = [](void *data, wl_registry *registry, uint32_t id, const char *interface, uint32_t) {
                if (qstrcmp(interface, hyprland_lock_notifier_v1_interface.name) == 0) {
                    auto *test = static_cast<SessionLockStateTest *>(data);
                    test->globalId_ = id;
                    test->state_->subscribe(test->client_, registry, id);
                }
            },
            .global_remove = [](void *data, wl_registry *, uint32_t id) {
                auto *test = static_cast<SessionLockStateTest *>(data);
                if (id == test->globalId_)
                    test->state_->resetSubscription();
            },
        };
        wl_registry_add_listener(registry_, &globals, this);
        locked_ = false;
    }

    void cleanup()
    {
        state_.reset();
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
        QSignalSpy changes(state_.get(), &SessionLockState::desktopVisibleChanged);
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
        QSignalSpy changes(state_.get(), &SessionLockState::desktopVisibleChanged);
        locked_ = true;
        publish();
        exchangeMessages();
        exchangeMessages();
        QVERIFY(subscriber_);
        QVERIFY(!state_->desktopVisible());
        QCOMPARE(changes.count(), 0); // No brief exposure before the initial locked event.

        withdraw();
        exchangeMessages();
        hyprland_lock_notification_v1_send_unlocked(subscriber_); // Stale subscription.
        exchangeMessages();
        QCOMPARE(changes.count(), 0);

        locked_ = false;
        publish();
        exchangeMessages();
        QVERIFY(!state_->desktopVisible());
        exchangeMessages();
        QVERIFY(state_->desktopVisible());
        QCOMPARE(changes.count(), 1);
    }

    void removedBeforeInitialSync()
    {
        QSignalSpy changes(state_.get(), &SessionLockState::desktopVisibleChanged);
        publish();
        exchangeMessages();
        withdraw();
        exchangeMessages(); // Removal precedes the pending response from the old subscription.
        exchangeMessages();
        QVERIFY(!state_->desktopVisible());
        QCOMPARE(changes.count(), 0);
    }

private:
    static void destroy(wl_client *, wl_resource *resource) { wl_resource_destroy(resource); }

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

    std::unique_ptr<SessionLockState> state_;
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
