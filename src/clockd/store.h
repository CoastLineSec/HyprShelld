#pragma once

#include <QVariantMap>
#include <functional>

namespace HyprShelld::Clock {

class Store final {
public:
    struct Time {
        qint64 utcMs;
        qint64 bootMs;
        QString bootId;
    };
    using Now = std::function<Time()>;

    explicit Store(const QString &directory, Now now = systemTime);
    static Time systemTime();

    QVariantMap request(const QVariantMap &action);
    bool tick();

private:
    struct Timer {
        QString id;
        QString label;
        qint64 durationMs;
        qint64 remainingMs;
        QString status;
        bool pending;

        QVariantMap fields(qint64 elapsed) const;
    };

    bool load();
    bool save(const QList<Timer> &timers, const Time &time) const;
    bool commit(QList<Timer> timers, const Time &time);
    qint64 elapsed(const Time &time) const;
    QList<Timer> advance(qint64 elapsed) const;
    QVariantMap snapshot(const Time &time, const QString &error = {}) const;

    QString directory_;
    Now now_;
    Time checkpoint_;
    QList<Timer> timers_;
    QString error_;
    bool loaded_;
};

} // namespace HyprShelld::Clock
