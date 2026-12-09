#include "application_lifecycle.h"

#include <utility>

namespace HyprShelld {
CalendarApplicationLifecycle::CalendarApplicationLifecycle(ApplicationAvailabilityObserver *availability, QObject *parent)
    : FirstPartyApplicationLifecycle(FirstPartyApplication::Calendard,
          availability, parent)
{
    requestDeadline_.setSingleShot(true);
    connect(&requestDeadline_, &QTimer::timeout, this, [this] { finishDateRequest(false); });
    connect(this, &FirstPartyApplicationLifecycle::activationReady, this, [this](QObject *window) {
        if (pendingDate_.isEmpty())
            return;
        window->setProperty("requestedDate", pendingDate_);
        finishDateRequest(true);
    });
    connect(availability, &ApplicationAvailabilityObserver::changed, this, [this, availability] {
        if (availability->state().available && !availability->state().enabled)
            finishDateRequest(false);
    });
}

bool CalendarApplicationLifecycle::OpenDate(const QString &date)
{
    if (!isCalendardDate(date))
        return false;
    finishDateRequest(false);
    if (calledFromDBus()) {
        setDelayedReply(true);
        reply_ = [bus = connection(), call = message()](bool accepted) {
            bus.send(call.createReply(QVariant::fromValue(accepted)));
        };
    }
    pendingDate_ = date;
    requestDeadline_.start(3000);
    Activate();
    return true;
}

void CalendarApplicationLifecycle::finishDateRequest(bool accepted)
{
    if (pendingDate_.isEmpty())
        return;
    pendingDate_.clear();
    requestDeadline_.stop();
    if (!accepted)
        cancelPendingActivation();
    if (auto reply = std::exchange(reply_, {}))
        reply(accepted);
}
}
