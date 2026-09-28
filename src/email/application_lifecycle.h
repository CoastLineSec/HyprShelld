#pragma once

#include "application/first_party_application_lifecycle.h"

namespace HyprShelld {

class EmailApplicationLifecycle final : public FirstPartyApplicationLifecycle {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.EmailApp1")

public:
    EmailApplicationLifecycle(ApplicationAvailabilityObserver *availability,
                              QObject *parent = nullptr);
};

} // namespace HyprShelld
