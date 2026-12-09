#include "first_party_application_lifecycle.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QTimer>
#include <QWindow>

namespace HyprShelld {

FirstPartyApplicationLifecycle::FirstPartyApplicationLifecycle(
    const FirstPartyApplication application,
    ApplicationAvailabilityObserver *availability,
    QObject *parent)
    : QObject(parent), application_(application), availability_(availability)
{
    Q_ASSERT(availability_);
    Q_ASSERT(availability_->application() == application_);
    connect(availability_, &ApplicationAvailabilityObserver::changed,
        this, &FirstPartyApplicationLifecycle::reconcileWindow);
}

void FirstPartyApplicationLifecycle::reconcileWindow()
{
    if (!window_ || !availability_->state().available) {
        return;
    }
    if (!availability_->state().enabled) {
        if (!window_->property("unsavedChanges").toBool()
            && (!busy_ || !busy_())) {
            window_->setProperty("confirmedClose", true);
            QCoreApplication::quit();
        }
        return;
    }
    if (prepared_) {
        prepared_ = false;
        window_->setProperty("lifecycleBlocked", false);
    }
    if (activate_) {
        activate_ = false;
        emit activationReady(window_);
        if (auto *window = qobject_cast<QWindow *>(window_.data())) {
            window->show();
            window->raise();
            window->requestActivate();
        }
    }
}

bool FirstPartyApplicationLifecycle::configCaller() const
{
    return calledFromDBus() && connection().interface()
        && connection().interface()->serviceOwner(QStringLiteral("org.hyprshelld.Config1")).value()
            == message().service();
}

bool FirstPartyApplicationLifecycle::PrepareDisable()
{
    if (!configCaller() || !window_
        || window_->property("unsavedChanges").toBool()
        || (busy_ && busy_())) {
        return false;
    }
    prepared_ = true;
    window_->setProperty("lifecycleBlocked", true);
    availability_->refresh();
    QTimer::singleShot(5000, availability_, &ApplicationAvailabilityObserver::refresh);
    return true;
}

void FirstPartyApplicationLifecycle::CancelDisable()
{
    if (!configCaller()) {
        return;
    }
    prepared_ = false;
    if (window_) {
        window_->setProperty("lifecycleBlocked", false);
    }
}

void FirstPartyApplicationLifecycle::Activate()
{
    activate_ = true;
    availability_->refresh();
}

} // namespace HyprShelld
