#pragma once

#include "application/first_party_application_lifecycle.h"

namespace HyprShelld {

[[nodiscard]] QString emailLaunchArgument(const QString &argument);
[[nodiscard]] bool launchEmailItem(const QDBusConnection &bus, const QString &item, QString &error);

class EmailApplicationLifecycle final : public FirstPartyApplicationLifecycle {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.EmailApp1")

public:
    EmailApplicationLifecycle(ApplicationAvailabilityObserver *availability,
                              QObject *parent = nullptr);
    bool registerMessageOpener(QDBusConnection &bus);
};

} // namespace HyprShelld
