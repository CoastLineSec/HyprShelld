#include "network_sample_source.h"

#include <QJsonArray>
#include <QNetworkInterface>
#include <cmath>
#include <utility>

namespace HyprShelld {
NetworkSampleSource::NetworkSampleSource(QObject *parent, QString socketName)
    : HyprhwmonSource({ QStringLiteral("network") }, parent, std::move(socketName))
{
}

bool NetworkSampleSource::consume(qint64 timestamp, int interval, const QJsonObject &state)
{
    const auto interfaces = state.value("network").toObject().value("interfaces");
    if (!interfaces.isArray())
        return false;
    NetworkCountersByName rows;
    for (const auto &item : interfaces.toArray()) {
        const auto object = item.toObject();
        const auto name = object.value("name").toString();
        const qint64 rx = object.value("rx").toInteger(-1), tx = object.value("tx").toInteger(-1);
        const auto down = object.value("rxRate").toDouble(-1), up = object.value("txRate").toDouble(-1);
        if (name.isEmpty() || name.size() > 64 || name.contains(u'/') || rx < 0 || tx < 0
            || !std::isfinite(down) || !std::isfinite(up) || down < 0 || up < 0 || rows.size() >= 256)
            continue;
        rows.insert(name, { rx, tx, down, up, QNetworkInterface::interfaceIndexFromName(name) });
    }
    emit sample(timestamp, interval, rows);
    return true;
}
}
