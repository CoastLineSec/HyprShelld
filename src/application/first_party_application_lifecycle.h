#pragma once

#include "first_party_application_gate.h"

#include <QDBusContext>
#include <QPointer>

#include <functional>

namespace HyprShelld {

class FirstPartyApplicationLifecycle : public QObject, protected QDBusContext {
    Q_OBJECT
public:
    FirstPartyApplicationLifecycle(FirstPartyApplication application,
        ApplicationAvailabilityObserver *availability, QObject *parent = nullptr);

    void setWindow(QObject *window)
    {
        window_ = window;
        reconcileWindow();
    }
    void setBusyProbe(std::function<bool()> probe) { busy_ = std::move(probe); }
    void reconcileWindow();

signals:
    void activationReady(QObject *window);

public slots:
    bool PrepareDisable();
    void CancelDisable();
    void Activate();

protected:
    void cancelPendingActivation() { activate_ = false; }

private:
    [[nodiscard]] bool configCaller() const;

    FirstPartyApplication application_;
    ApplicationAvailabilityObserver *availability_;
    QPointer<QObject> window_;
    std::function<bool()> busy_;
    bool prepared_ = false;
    bool activate_ = false;
};

} // namespace HyprShelld
