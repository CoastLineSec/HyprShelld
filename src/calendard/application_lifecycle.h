#pragma once
#include "application/first_party_application_lifecycle.h"

namespace HyprShelld {
class CalendarApplicationLifecycle final : public FirstPartyApplicationLifecycle {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Calendard1")
public:
    CalendarApplicationLifecycle(ApplicationAvailabilityObserver *availability, QObject *parent = nullptr);
};
}
