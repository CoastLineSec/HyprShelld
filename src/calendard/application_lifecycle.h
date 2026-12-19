#pragma once
#include "application/first_party_application_lifecycle.h"
#include <QTimer>

namespace HyprShelld {
class CalendarApplicationLifecycle final : public FirstPartyApplicationLifecycle {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Calendard1")
public:
    CalendarApplicationLifecycle(ApplicationAvailabilityObserver *availability, QObject *parent = nullptr);

public slots:
    bool ReviewMailEvent(const QByteArray &payload);
    bool OpenDate(const QString &date);

private:
    bool beginRequest(const QString &date, const QVariantMap &event);
    void finishRequest(bool accepted);
    QVariantMap pendingEvent_;
    QString pendingDate_;
    std::function<void(bool)> reply_;
    QTimer requestDeadline_;
};
}
