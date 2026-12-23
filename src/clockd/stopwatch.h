#pragma once

#include "store.h"

namespace HyprShelld::Clock {

class Stopwatch final {
public:
    explicit Stopwatch(const QString &directory, Store::Now now = Store::systemTime);
    QVariantMap request(const QVariantMap &action);

private:
    struct State {
        QString status = "idle";
        qint64 elapsedMs = 0;
        QVariantList laps;
        QVariantList history;
    };

    bool load();
    bool save(const State &next, const Store::Time &time) const;
    qint64 elapsed(const Store::Time &time) const;
    QVariantMap snapshot(const Store::Time &time, const QString &error = {}) const;

    QString directory_;
    Store::Now now_;
    Store::Time checkpoint_;
    State state_;
    bool loaded_;
    bool checkpointUnsaved_ = false;
};

} // namespace HyprShelld::Clock
