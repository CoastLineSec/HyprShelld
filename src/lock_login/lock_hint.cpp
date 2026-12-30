#include "hyprland-lock-notify-v1-client.h"
#include "lock_admission.h"

#include <systemd/sd-bus.h>
#include <wayland-client.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <poll.h>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
constexpr auto login = "org.freedesktop.login1";
constexpr auto manager = "/org/freedesktop/login1";
constexpr auto sessionPrefix = "/org/freedesktop/login1/session/";

bool admitted(pid_t compositor)
{
    const char *runtime = std::getenv("XDG_RUNTIME_DIR");
    if (!runtime || runtime[0] != '/')
        return false;
    const std::string directory = std::string(runtime) + "/hyprshelld-lock";
    const int root = open(directory.c_str(), O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if (root < 0)
        return false;
    const int lease = openat(root, "run.lock", O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    close(root);
    if (lease < 0)
        return false;
    struct stat st{};
    const bool result = fstat(lease, &st) == 0 && S_ISREG(st.st_mode)
        && st.st_uid == geteuid() && st.st_nlink == 1 && (st.st_mode & 0077) == 0
        && HyprShelld::hasLockAdmission(lease, compositor);
    close(lease);
    return result;
}

struct Observer {
    pid_t compositor;
    hyprland_lock_notification_v1 *notification = nullptr;
    uint32_t global = 0;
    bool locked = false;
    bool warned = false;
    std::string session;

    void warn(const char *reason)
    {
        if (!warned)
            std::fprintf(stderr, "Cannot report LockedHint to logind: %s.\n", reason);
        warned = true;
    }

    bool resolve(sd_bus *bus)
    {
        // The locker and this observer belong to the user manager. Only the
        // compositor's login scope identifies the session on this display.
        sd_bus_message *raw = nullptr;
        const int result = sd_bus_call_method(bus, login, manager, "org.freedesktop.login1.Manager",
            "GetSessionByPID", nullptr, &raw, "u", static_cast<uint32_t>(compositor));
        const std::unique_ptr<sd_bus_message, decltype(&sd_bus_message_unref)> reply(raw, sd_bus_message_unref);
        const char *path = nullptr;
        if (result < 0 || sd_bus_message_read(reply.get(), "o", &path) <= 0)
            return false;
        const std::string_view value(path);
        if (!value.starts_with(sessionPrefix))
            return false;
        const auto id = value.substr(std::strlen(sessionPrefix));
        if (id.empty() || id == "auto" || id == "self" || id.contains('/'))
            return false;
        session = value;
        return true;
    }

    void transition(bool next)
    {
        // Ignore another locker's replay on a refused request. Once
        // confirmed, the locker can die without ending this subscription.
        if (locked == next || (next && !admitted(compositor)))
            return;
        locked = next;

        // This independent process serializes transitions, even if unlock
        // arrives during lookup. Neither Hyprlock nor sleep waits for it.
        sd_bus *raw = nullptr;
        const int result = sd_bus_open_system(&raw);
        const std::unique_ptr<sd_bus, decltype(&sd_bus_unref)> bus(raw, sd_bus_unref);
        if (result < 0 || sd_bus_set_method_call_timeout(bus.get(), 1000000) < 0)
            return warn("system bus unavailable");
        if (session.empty() && !resolve(bus.get()))
            return warn("cannot identify the compositor's login session");
        if (sd_bus_call_method(bus.get(), login, session.c_str(), "org.freedesktop.login1.Session",
                "SetLockedHint", nullptr, nullptr, "b", int(locked)) < 0)
            warn("session update failed");
    }
};

const hyprland_lock_notification_v1_listener events{
    .locked = [](void *data, auto *) { static_cast<Observer *>(data)->transition(true); },
    .unlocked = [](void *data, auto *) { static_cast<Observer *>(data)->transition(false); },
};

const wl_registry_listener globals{
    .global = [](void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t) {
        auto &observer = *static_cast<Observer *>(data);
        if (observer.notification || std::strcmp(interface, hyprland_lock_notifier_v1_interface.name) != 0)
            return;
        auto *notifier = static_cast<hyprland_lock_notifier_v1 *>(
            wl_registry_bind(registry, name, &hyprland_lock_notifier_v1_interface, 1));
        if (!notifier)
            return;
        observer.global = name;
        observer.notification = hyprland_lock_notifier_v1_get_lock_notification(notifier);
        hyprland_lock_notifier_v1_destroy(notifier);
        if (observer.notification)
            hyprland_lock_notification_v1_add_listener(observer.notification, &events, &observer);
    },
    .global_remove = [](void *data, wl_registry *, uint32_t name) {
        auto &observer = *static_cast<Observer *>(data);
        if (observer.notification && observer.global == name) {
            hyprland_lock_notification_v1_destroy(observer.notification);
            observer.notification = nullptr;
        }
    },
};
}

int main()
{
    const std::unique_ptr<wl_display, decltype(&wl_display_disconnect)> display(
        wl_display_connect(nullptr), wl_display_disconnect);
    if (!display)
        return EXIT_FAILURE;
    const int fd = wl_display_get_fd(display.get());
    ucred peer{};
    socklen_t size = sizeof(peer);
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) < 0 || size != sizeof(peer)
        || peer.pid <= 0 || peer.uid != geteuid())
        return EXIT_FAILURE;

    Observer observer{.compositor = peer.pid};
    const std::unique_ptr<wl_registry, decltype(&wl_registry_destroy)> registry(
        wl_display_get_registry(display.get()), wl_registry_destroy);
    if (!registry || wl_registry_add_listener(registry.get(), &globals, &observer) < 0
        || wl_display_roundtrip(display.get()) < 0 || !observer.notification) {
        observer.warn("Hyprland lock notifications unavailable");
        return EXIT_SUCCESS;
    }

    // Hyprland sends this protocol's locked event with ext_session_lock_v1.locked
    // and replays a confirmed lock on subscription. No event on rejection or
    // locker death. Only an explicit unlocked event may clear the hint.
    while (observer.notification) {
        if (wl_display_flush(display.get()) < 0 && errno != EAGAIN)
            break;
        pollfd input{fd, POLLIN, 0};
        // Retire after an unsuccessful request or a completed cycle. Never
        // time out while locked, including during replacement of a dead client.
        const int result = poll(&input, 1, observer.locked ? -1 : 30000);
        if (result < 0 && errno == EINTR)
            continue;
        if (!result && admitted(peer.pid))
            continue;
        if (!result) {
            hyprland_lock_notification_v1_destroy(observer.notification);
            return EXIT_SUCCESS;
        }
        if (result < 0 || wl_display_dispatch(display.get()) < 0)
            break;
    }
    return EXIT_FAILURE;
}
