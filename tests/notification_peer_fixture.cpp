#include "application/session_bus_peer.h"

#include <QDBusConnectionInterface>
#include <QDBusReply>

// Private-broker tests run outside the installed user units.
bool HyprShelld::isSessionBusPeer(const QDBusConnection &bus, const QString &owner,
                                 const char *unit, const char *)
{
    const auto pid = bus.interface()->servicePid(owner);
    if (!pid.isValid() || !pid.value())
        return false;
    if (qstrcmp(unit, "hyprshelld-bard.service") == 0)
        return pid.value() == qEnvironmentVariable("HYPRSHELLD_TEST_RENDERER_PID").toUInt();
    if (qstrcmp(unit, "hyprshelld-configd.service") == 0)
        return pid.value() == qEnvironmentVariable("HYPRSHELLD_TEST_CONFIG_PID").toUInt();
    if (qstrcmp(unit, "hyprshelld-lock.service") == 0)
        return pid.value() == qEnvironmentVariable("HYPRSHELLD_TEST_LOCK_PID").toUInt();
    if (qstrcmp(unit, "hyprshelld-clockd.service") == 0)
        return pid.value() == qEnvironmentVariable("HYPRSHELLD_TEST_CLOCK_PID").toUInt();
    if (qstrcmp(unit, "hyprshelld-emaild.service") == 0)
        return pid.value() == qEnvironmentVariable("HYPRSHELLD_TEST_EMAIL_PID").toUInt();
    return qstrcmp(unit, "hyprshelld-notificationd.service") == 0
        && pid.value() == qEnvironmentVariable("HYPRSHELLD_TEST_NOTIFICATION_PID").toUInt();
}
