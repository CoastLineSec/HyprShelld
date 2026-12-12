#pragma once
#include "network_sample_source.h"

#include <QDate>
#include <QVariantList>

namespace HyprShelld {
class NetworkUsageStore {
public:
    explicit NetworkUsageStore(QString directory = { });
    bool observe(qint64 timestamp, int interval, const NetworkCountersByName &interfaces);
    void interrupt();
    bool flush();
    bool clear();
    bool prune();
    QVariantList history(const QString &interface, int days) const;
    QStringList interfaces() const;
    QString error() const { return error_; }

private:
    struct Totals {
        qint64 rx = 0, tx = 0, ms = 0, start = 0, end = 0;
    };
    QString directory_;
    mutable QString error_;
    QMap<QPair<QString, QString>, Totals> pending_;
    NetworkCountersByName previous_;
    qint64 timestamp_ = 0;
    qint64 generation_ = -1;
};
}
