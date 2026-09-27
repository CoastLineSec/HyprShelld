#pragma once
#include "application/first_party_application_gate.h"
#include <QDBusContext>
#include <QPointer>

namespace HyprShelld {
class CalendarApplicationLifecycle final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Calendard1")
public:
    CalendarApplicationLifecycle(ApplicationAvailabilityObserver *availability, QObject *parent = nullptr);
    void setWindow(QObject *window) { window_ = window; }
    void setBusyProbe(std::function<bool()> probe) { busy_ = std::move(probe); }
    void reconcileWindow();
public slots:
    bool PrepareDisable();
    void CancelDisable();
    void Activate();
private:
    bool configCaller() const;
    ApplicationAvailabilityObserver *availability_;
    QPointer<QObject> window_;
    std::function<bool()> busy_;
    bool prepared_ = false;
    bool activate_ = false;
};
}
