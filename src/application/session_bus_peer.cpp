#include "session_bus_peer.h"

#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QVariantMap>

#include <cstdlib>
#include <poll.h>
#include <sys/stat.h>
#include <systemd/sd-login.h>

namespace HyprShelld {
namespace {

bool sameExecutable(uint pid, const char *path)
{
    const auto peer = QByteArray("/proc/") + QByteArray::number(pid) + "/exe";
    struct stat expected{}, actual{};
    return ::stat(path, &expected) == 0 && S_ISREG(expected.st_mode)
        && expected.st_uid == 0 && (expected.st_mode & (S_IWGRP | S_IWOTH)) == 0
        && ::stat(peer.constData(), &actual) == 0
        && expected.st_dev == actual.st_dev && expected.st_ino == actual.st_ino;
}

} // namespace

bool isSessionBusPeer(const QDBusConnection &bus, const QString &owner, const char *userUnit, const char *executable)
{
    if (!owner.startsWith(u':') || (!userUnit && !executable)) return false;
    auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("GetConnectionCredentials"));
    call << owner;
    const QDBusReply<QVariantMap> reply = bus.call(call, QDBus::Block, 1000);
    if (!reply.isValid()) return false;
    const auto credentials = reply.value();
    const auto pid = credentials.value(QStringLiteral("ProcessID")).toUInt();
    const auto lifetime = credentials.value(QStringLiteral("ProcessFD")).value<QDBusUnixFileDescriptor>();
    if (pid == 0 || !lifetime.isValid()) return false;
    if (userUnit) {
        char *unit = nullptr;
        const bool matches = sd_pidfd_get_user_unit(lifetime.fileDescriptor(), &unit) >= 0
            && qstrcmp(unit, userUnit) == 0;
        std::free(unit);
        if (!matches) return false;
    }
    if (executable && !sameExecutable(pid, executable)) return false;
    // The numeric /proc result is valid only while the bus peer's original process is alive.
    pollfd process{lifetime.fileDescriptor(), POLLIN, 0};
    return ::poll(&process, 1, 0) == 0;
}

} // namespace HyprShelld
