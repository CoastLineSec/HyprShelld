#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

typedef struct _GAppInfoMonitor GAppInfoMonitor;

namespace HyprShelld {

class CalendarAppHandoff : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed FINAL)
    Q_PROPERTY(bool calendardEnabled READ calendardEnabled WRITE setCalendardEnabled NOTIFY changed FINAL)
    Q_PROPERTY(QString selectedDay READ selectedDay WRITE setSelectedDay NOTIFY changed FINAL)
    Q_PROPERTY(QString route READ route NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList choices READ choices NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)

public:
    explicit CalendarAppHandoff(QObject *parent = nullptr);
    ~CalendarAppHandoff() override;
    bool active() const { return active_; }
    bool calendardEnabled() const { return calendardEnabled_; }
    QString selectedDay() const { return selectedDay_; }
    QString route() const { return route_; }
    QVariantList choices() const { return choices_; }
    bool busy() const { return busy_; }
    QString errorText() const { return errorText_; }

    void setActive(bool active);
    void setCalendardEnabled(bool enabled);
    void setSelectedDay(const QString &day);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void openDay(const QString &date);
    Q_INVOKABLE void choose(const QString &id);

signals:
    void changed();
    void opened();
    void choiceSaved();

private:
    void updateRoute();
    void clearRequest();

    bool active_ = false;
    bool calendardEnabled_ = false;
    bool busy_ = false;
    QString selectedDay_;
    QString route_ = QStringLiteral("choose");
    QString desktopId_;
    QVariantList choices_;
    QString errorText_;
    quint64 generation_ = 0;
    GAppInfoMonitor *monitor_ = nullptr;
};

} // namespace HyprShelld
