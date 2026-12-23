#pragma once

#include "store.h"

#include <QTime>
#include <QTimeZone>

namespace HyprShelld::Clock {

class Alarms final {
public:
    using Zone = std::function<QTimeZone()>;
    explicit Alarms(const QString &directory, Store::Now now = Store::systemTime,
                    Zone zone = QTimeZone::systemTimeZone);

    QVariantMap request(const QVariantMap &action);
    bool tick();

private:
    struct Alarm {
        QString id;
        QString label;
        QTime time;
        QVariantList days;
        bool enabled = false;
        qint64 nextMs = 0;
        bool pending = false;
        qint64 deliveredAtMs = 0;
        QString occurrence;
        int snoozeMinutes = 0;
        qint64 snoozeBootMs = 0;
        QString snoozeBootId;

        bool configure(const QVariantMap &fields);
        QVariantMap fields() const;
        bool restore(const QJsonObject &row);
        qint64 nextAfter(qint64 utcMs, const QTimeZone &zone) const;
        void arm(bool active, qint64 utcMs, const QTimeZone &zone);
        bool advance(const Store::Time &now, const QTimeZone &zone, bool zoneChanged);
    };

    bool load();
    bool commit(QList<Alarm> rows, const QByteArray &zone);
    QVariantMap snapshot(const QString &error = {}) const;

    QString directory_;
    Store::Now now_;
    Zone zone_;
    QByteArray zoneId_;
    QList<Alarm> alarms_;
    QString error_;
    bool loaded_;
};

} // namespace HyprShelld::Clock
