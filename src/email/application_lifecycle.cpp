#include "application_lifecycle.h"

namespace HyprShelld {

EmailApplicationLifecycle::EmailApplicationLifecycle(
    ApplicationAvailabilityObserver *availability, QObject *parent)
    : FirstPartyApplicationLifecycle(FirstPartyApplication::Emaild,
          availability, parent)
{
}

} // namespace HyprShelld
