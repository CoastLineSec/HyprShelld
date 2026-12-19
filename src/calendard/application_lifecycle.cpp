#include "application_lifecycle.h"
#include "application/mail_event.h"
#include "application/session_bus_peer.h"
#include <QJsonDocument>

#include <utility>

namespace HyprShelld {
CalendarApplicationLifecycle::CalendarApplicationLifecycle(ApplicationAvailabilityObserver *availability, QObject *parent)
    : FirstPartyApplicationLifecycle(FirstPartyApplication::Calendard,
          availability, parent)
{
    requestDeadline_.setSingleShot(true);
    connect(&requestDeadline_, &QTimer::timeout, this, [this] { finishRequest(false); });
    connect(this, &FirstPartyApplicationLifecycle::activationReady, this, [this](QObject *window) {
        if (pendingDate_.isEmpty())
            return;
        if (!pendingEvent_.isEmpty()) {
            if (window->property("mailEventPending").toBool()
                || !window->setProperty("requestedMailEvent", pendingEvent_)) {
                finishRequest(false);
                return;
            }
        } else {
            window->setProperty("requestedDate", pendingDate_);
        }
        finishRequest(true);
    });
    connect(availability, &ApplicationAvailabilityObserver::changed, this, [this, availability] {
        if (availability->state().available && !availability->state().enabled)
            finishRequest(false);
    });
}

bool CalendarApplicationLifecycle::OpenDate(const QString &date)
{
    if (!isCalendardDate(date) || !pendingEvent_.isEmpty())
        return false;
    return beginRequest(date, {});
}

bool CalendarApplicationLifecycle::ReviewMailEvent(const QByteArray &payload)
{
    if (!calledFromDBus() || !pendingDate_.isEmpty() || payload.size() > 16384
        || !isSessionBusPeer(connection(), message().service(),
              firstPartyApplicationDescriptor(FirstPartyApplication::Emaild).systemdUnit, HYPRSHELLD_EMAIL_PATH))
        return false;
    const auto event = QJsonDocument::fromJson(payload).toVariant().toMap();
    if (!validMailEvent(event))
        return false;
    return beginRequest(event.value(QStringLiteral("startDate"), QStringLiteral("change")).toString(), event);
}

bool CalendarApplicationLifecycle::beginRequest(const QString &date, const QVariantMap &event)
{
    finishRequest(false);
    pendingEvent_ = event;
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

void CalendarApplicationLifecycle::finishRequest(bool accepted)
{
    if (pendingDate_.isEmpty())
        return;
    pendingDate_.clear();
    pendingEvent_.clear();
    requestDeadline_.stop();
    if (!accepted)
        cancelPendingActivation();
    if (auto reply = std::exchange(reply_, {}))
        reply(accepted);
}
}
