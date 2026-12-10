#pragma once

#include <QDBusConnection>
#include <QDateTime>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <functional>

namespace HyprShelld {

class ManualClock : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool editing READ editing NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(bool canApply READ canApply NOTIFY changed FINAL)
    Q_PROPERTY(QString zoneId READ zoneId NOTIFY changed FINAL)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)
    Q_PROPERTY(QString validationText READ validationText NOTIFY changed FINAL)
    Q_PROPERTY(int year READ year NOTIFY changed FINAL)
    Q_PROPERTY(int month READ month NOTIFY changed FINAL)
    Q_PROPERTY(int day READ day NOTIFY changed FINAL)
    Q_PROPERTY(int hour READ hour NOTIFY changed FINAL)
    Q_PROPERTY(int minute READ minute NOTIFY changed FINAL)
    Q_PROPERTY(int second READ second NOTIFY changed FINAL)
    Q_PROPERTY(int occurrence READ occurrence NOTIFY changed FINAL)
    Q_PROPERTY(QStringList offsets READ offsets NOTIFY changed FINAL)

public:
    explicit ManualClock(QObject *parent = nullptr);
    ManualClock(QDBusConnection bus, std::function<qint64()> elapsedMs, QObject *parent = nullptr);
    ~ManualClock() override;

    bool active() const { return active_; }
    void setActive(bool active);
    bool editing() const { return phase_ != Phase::Closed && phase_ != Phase::Opening; }
    bool busy() const { return phase_ != Phase::Closed && phase_ != Phase::Editing; }
    bool canApply() const;
    QString zoneId() const { return zoneId_; }
    QString errorText() const { return error_; }
    QString validationText() const { return validation_; }
    int year() const { return year_; }
    int month() const { return month_; }
    int day() const { return day_; }
    int hour() const { return hour_; }
    int minute() const { return minute_; }
    int second() const { return second_; }
    int occurrence() const { return occurrence_; }
    QStringList offsets() const { return offsets_; }

    Q_INVOKABLE void begin();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void setDate(int year, int month, int day);
    Q_INVOKABLE void setTime(int hour, int minute, int second);
    Q_INVOKABLE void selectOccurrence(int index);
    Q_INVOKABLE void apply();

signals:
    void activeChanged();
    void changed();
    void applied();

private slots:
    void systemChanged(const QString &interface, const QVariantMap &values, const QStringList &invalidated);

private:
    enum class Phase { Closed, Opening, Editing, Checking, Authorizing, Rechecking, Writing, Verifying };
    void read(Phase phase);
    void observe(const QVariantMap &snapshot, qint64 now);
    void validate();
    void authorize();
    void cancelAuthorization();
    void write();
    void close(const QString &message = {});

    QDBusConnection bus_;
    std::function<qint64()> elapsedMs_;
    QTimer expiry_{this};
    Phase phase_ = Phase::Closed;
    quint64 generation_ = 0;
    bool active_ = false;
    QString cancellationId_;
    QString error_;
    QString validation_;
    QString zoneId_;
    QDateTime original_;
    qint64 openedAt_ = 0;
    qint64 requestedMs_ = 0;
    qint64 sentAt_ = 0;
    int year_ = 1970, month_ = 1, day_ = 1;
    int hour_ = 0, minute_ = 0, second_ = 0;
    int occurrence_ = -1;
    QStringList offsets_;
    QDateTime target_;
};

} // namespace HyprShelld
