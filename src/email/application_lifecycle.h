#pragma once

#include "application/first_party_application_lifecycle.h"

namespace HyprShelld {

[[nodiscard]] QString messageFileArgument(const QString &argument);
[[nodiscard]] bool launchEmailMessage(const QDBusConnection &bus, const QString &path, QString &error);

class EmailApplicationLifecycle final : public FirstPartyApplicationLifecycle {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.EmailApp1")

public:
    EmailApplicationLifecycle(ApplicationAvailabilityObserver *availability,
                              QObject *parent = nullptr);
    bool registerMessageOpener(QDBusConnection &bus);
};

} // namespace HyprShelld
