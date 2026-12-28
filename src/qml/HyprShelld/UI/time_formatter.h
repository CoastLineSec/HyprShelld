#pragma once

#include <QDateTime>
#include <QLocale>
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class TimeFormatter : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString hourCycle READ hourCycle WRITE setHourCycle NOTIFY changed)
    Q_PROPERTY(QString localeName READ localeName WRITE setLocaleName NOTIFY changed)
    Q_PROPERTY(bool leadingZero READ leadingZero WRITE setLeadingZero NOTIFY changed)
    Q_PROPERTY(bool showPeriod READ showPeriod WRITE setShowPeriod NOTIFY changed)
    Q_PROPERTY(QString canonicalLocaleName READ canonicalLocaleName NOTIFY changed)
    Q_PROPERTY(QStringList dayPeriods READ dayPeriods NOTIFY changed)
    Q_PROPERTY(bool periodBeforeHour READ periodBeforeHour NOTIFY changed)
    Q_PROPERTY(QString timeSeparator READ timeSeparator NOTIFY changed)
    Q_PROPERTY(QVariantList localeOptions READ localeOptions CONSTANT)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
public:
    explicit TimeFormatter(QObject *parent = nullptr);

    QString hourCycle() const { return hourCycle_; }
    QString localeName() const { return localeName_; }
    bool leadingZero() const { return leadingZero_; }
    bool showPeriod() const { return showPeriod_; }
    QString canonicalLocaleName() const;
    QStringList dayPeriods() const;
    bool periodBeforeHour() const;
    QString timeSeparator() const;
    QVariantList localeOptions() const;
    int revision() const { return revision_; }
    void setHourCycle(const QString &value);
    void setLocaleName(const QString &value);
    void setLeadingZero(bool value);
    void setShowPeriod(bool value);

    Q_INVOKABLE QString formatTime(const QDateTime &value,
                                  bool showSeconds = false) const;
    Q_INVOKABLE QString formatAccessibleTime(const QDateTime &value,
                                            bool showSeconds = false) const;
    Q_INVOKABLE QString formatDate(const QDateTime &value, const QString &style,
                                   const QString &customFormat = {}) const;
    Q_INVOKABLE QString stackedDate(const QDateTime &value) const;
    Q_INVOKABLE QString formatMinutes(int minuteOfDay) const;
    Q_INVOKABLE QString formatTimeZone(const QString &id, const QDateTime &instant = {}) const;
    Q_INVOKABLE QString formatDateTime(const QDateTime &value,
                                      bool showSeconds = true,
                                      bool includeZone = false) const;
    Q_INVOKABLE QString localizedNumber(int value, int width = 1) const;

signals:
    void changed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QLocale locale() const;
    QString timeText(const QTime &time, bool showSeconds, bool showPeriod) const;
    void invalidate();

    QString hourCycle_;
    QString localeName_;
    bool leadingZero_ = false;
    bool showPeriod_ = true;
    int revision_ = 0;
};

} // namespace HyprShelld
