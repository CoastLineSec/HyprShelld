#include "session_lock_state.h"
#include "hyprland-lock-notify-v1-client.h"

#include <QGuiApplication>
#include <QWaylandClientExtension>
#include <utility>

namespace HyprShelld {

static wl_display *qtWaylandDisplay()
{
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        if (auto *wayland = app->nativeInterface<QNativeInterface::QWaylandApplication>())
            return wayland->display();
    }
    return nullptr;
}

// Qt reports removal on both protocol withdrawal and a display reconnect.
class SessionLockState::Extension final : public QWaylandClientExtension {
public:
    explicit Extension(SessionLockState *state)
        : QWaylandClientExtension(1), state_(state)
    {
        setParent(state);
        connect(this, &QWaylandClientExtension::activeChanged, this, [this] {
            if (!isActive())
                state_->resetSubscription();
        });
    }

    const wl_interface *extensionInterface() const override
    {
        return &hyprland_lock_notifier_v1_interface;
    }

    void bind(wl_registry *registry, int id, int) override
    {
        state_->subscribe(qtWaylandDisplay(), registry, id);
    }

private:
    SessionLockState *const state_;
};

SessionLockState::SessionLockState(QObject *parent) : QObject(parent)
{
    if (qtWaylandDisplay())
        new Extension(this);
}

SessionLockState::~SessionLockState()
{
    blockSignals(true);
    resetSubscription();
}

void SessionLockState::subscribe(wl_display *display, wl_registry *registry, uint32_t global)
{
    resetSubscription();
    if (!display)
        return;
    auto *manager = static_cast<hyprland_lock_notifier_v1 *>(
        wl_registry_bind(registry, global, &hyprland_lock_notifier_v1_interface, 1));
    if (!manager)
        return;
    notification_ = hyprland_lock_notifier_v1_get_lock_notification(manager);
    hyprland_lock_notifier_v1_destroy(manager);
    if (!notification_)
        return;

    static const hyprland_lock_notification_v1_listener events{
        .locked = [](void *data, hyprland_lock_notification_v1 *) {
            auto *state = static_cast<SessionLockState *>(data);
            state->setState(State::Locked);
        },
        .unlocked = [](void *data, hyprland_lock_notification_v1 *) {
            auto *state = static_cast<SessionLockState *>(data);
            state->setState(state->initialSync_ ? State::Unknown : State::Unlocked);
        },
    };
    hyprland_lock_notification_v1_add_listener(notification_, &events, this);

    // Only an already-locked session sends an initial event. This barrier on
    // the same display and queue proves the compositor processed our request.
    initialSync_ = wl_display_sync(display);
    if (!initialSync_) {
        resetSubscription();
        return;
    }
    static const wl_callback_listener synced{
        .done = [](void *data, wl_callback *callback, uint32_t) {
            auto *state = static_cast<SessionLockState *>(data);
            wl_callback_destroy(callback);
            state->initialSync_ = nullptr;
            if (state->state_ != State::Locked)
                state->setState(State::Unlocked);
        },
    };
    wl_callback_add_listener(initialSync_, &synced, this);
}

void SessionLockState::resetSubscription()
{
    if (initialSync_)
        wl_callback_destroy(std::exchange(initialSync_, nullptr));
    if (notification_)
        hyprland_lock_notification_v1_destroy(std::exchange(notification_, nullptr));
    setState(State::Unknown);
}

void SessionLockState::setState(State state)
{
    if (state_ == state)
        return;
    const bool wasVisible = desktopVisible();
    state_ = state;
    if (wasVisible != desktopVisible())
        emit desktopVisibleChanged();
    emit stateChanged();
}

} // namespace HyprShelld
