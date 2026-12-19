#pragma once
#include "application/first_party_application_gate.h"
#include "qml/HyprShelld/Client/component_config_client.h"
#include <QTimer>

namespace HyprShelld {
class CalendarApplicationPreferences final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString weekStart READ weekStart NOTIFY changed)
    Q_PROPERTY(QString defaultView READ defaultView NOTIFY changed)
    Q_PROPERTY(int defaultDurationMinutes READ defaultDurationMinutes NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
public:
    CalendarApplicationPreferences(ApplicationAvailabilityObserver *availability, QObject *parent = nullptr);
    QString weekStart() const;
    QString defaultView() const;
    int defaultDurationMinutes() const;
    bool available() const;
    bool busy() const;
    QString errorMessage() const;
    Q_INVOKABLE void save(const QString &weekStart, int defaultDurationMinutes);
    Q_INVOKABLE void save(const QString &weekStart, int defaultDurationMinutes, const QString &defaultView);
    Q_INVOKABLE QString mailCalendarDestination() const;
    Q_INVOKABLE void openTimeSettings();
    Q_INVOKABLE void openAccountsSettings();
signals:
    void changed();
    void saved();
    void saveFailed();
private:
    ApplicationAvailabilityObserver *availability_;
    ComponentConfigClient client_;
    QString error_;
    QVariantMap pending_;
    QTimer confirmationDeadline_;
    void checkSaved();
    void failSave(const QString &message);
};
}
