#include "application_lifecycle.h"

namespace HyprShelld {
CalendarApplicationLifecycle::CalendarApplicationLifecycle(ApplicationAvailabilityObserver *availability, QObject *parent)
    : FirstPartyApplicationLifecycle(FirstPartyApplication::Calendard,
          availability, parent) {}
}
