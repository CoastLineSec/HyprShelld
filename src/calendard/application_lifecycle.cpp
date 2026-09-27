#include "application_lifecycle.h"
#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QQuickWindow>
#include <QTimer>

namespace HyprShelld {
CalendarApplicationLifecycle::CalendarApplicationLifecycle(ApplicationAvailabilityObserver *availability, QObject *parent)
    : QObject(parent), availability_(availability)
{
    connect(availability_, &ApplicationAvailabilityObserver::changed,
        this, &CalendarApplicationLifecycle::reconcileWindow);
}
void CalendarApplicationLifecycle::reconcileWindow()
{
    if (!window_ || !availability_->state().available) return;
    if (!availability_->state().enabled) {
        // Never discard a draft, even if a replaced authority bypassed the
        // cooperative disable protocol. The window can still be cancelled.
        if (!window_->property("unsavedChanges").toBool() && (!busy_ || !busy_())) {
            // The native window normally vetoes closure while lifecycleBlocked.
            // Persistence is now confirmed and there is no draft or work to lose.
            window_->setProperty("confirmedClose", true);
            QCoreApplication::quit();
        }
        return;
    }
    if (prepared_) { prepared_ = false; window_->setProperty("lifecycleBlocked", false); }
    if (activate_) {
        activate_ = false;
        if (auto *window = qobject_cast<QQuickWindow *>(window_.data())) {
            window->show(); window->raise(); window->requestActivate();
        }
    }
}
bool CalendarApplicationLifecycle::configCaller() const
{
    return calledFromDBus() && connection().interface()->serviceOwner(QStringLiteral("org.hyprshelld.Config1")).value() == message().service();
}
bool CalendarApplicationLifecycle::PrepareDisable()
{
    if (!configCaller() || !window_ || window_->property("unsavedChanges").toBool() || (busy_ && busy_())) return false;
    prepared_ = true;
    window_->setProperty("lifecycleBlocked", true);
    // Invalidate any pre-prepare query. This refresh reaches configd only after
    // it has handled our reply and committed or cancelled the disable request.
    availability_->refresh();
    // If configd crashes between preparation and persistence, re-read rather
    // than leaving a permanently frozen application behind.
    QTimer::singleShot(5000, availability_, &ApplicationAvailabilityObserver::refresh);
    return true;
}
void CalendarApplicationLifecycle::CancelDisable()
{
    if (!configCaller()) return;
    prepared_ = false;
    if (window_) window_->setProperty("lifecycleBlocked", false);
}
void CalendarApplicationLifecycle::Activate()
{
    activate_ = true;
    availability_->refresh();
}
}
