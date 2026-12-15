#pragma once
#include "metrics/hyprhwmon_source.h"
#include <QMap>

namespace HyprShelld {
struct NetworkCounters {
    qint64 received = 0;
    qint64 sent = 0;
    double receiveRate = 0;
    double sendRate = 0;
    int ifindex = 0;
};
using NetworkCountersByName = QMap<QString, NetworkCounters>;

class NetworkSampleSource : public HyprhwmonSource {
    Q_OBJECT
public:
    explicit NetworkSampleSource(QObject *parent = nullptr, QString socketName = { });
signals:
    void sample(qint64 timestamp, int interval, const HyprShelld::NetworkCountersByName &interfaces);

private:
    bool consume(qint64 timestamp, int interval, const QJsonObject &state) override;
};
}
