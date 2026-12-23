#pragma once

#include "store.h"

namespace HyprShelld::Clock {

class Focus final {
public:
    explicit Focus(const QString &directory, Store::Now now = Store::systemTime);
    bool tick();
    QVariantMap request(const QVariantMap &action);

private:
    struct State {
        int workMinutes = 25;
        int breakMinutes = 5;
        int rounds = 4;
        bool quiet = false;

        QString status = "idle";
        QString phase = "work";
        int round = 1;
        qint64 remainingMs = 0;
        QString occurrence;

        qint64 durationMs() const;
        bool configure(const QVariantMap &options);
        void advancePhase();
    };

    bool load();
    bool commit(const State &next, const Store::Time &time);
    qint64 elapsed(const Store::Time &time) const;
    State advance(qint64 elapsed) const;
    QVariantMap snapshot(const Store::Time &time, const QString &error = {}) const;

    QString directory_;
    Store::Now now_;
    Store::Time checkpoint_;
    State state_;
    QString error_;
    bool loaded_;
};

} // namespace HyprShelld::Clock
