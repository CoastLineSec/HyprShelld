#include "system_monitor_client.h"

#include <cmath>
#include <utility>

namespace HyprShelld {
SystemMonitorClient::SystemMonitorClient(QObject *parent, QString socketName)
    : HyprhwmonSource({ QStringLiteral("cpu"), QStringLiteral("memory") }, parent, std::move(socketName))
{
    connect(this, &HyprhwmonSource::availabilityChanged, this, &SystemMonitorClient::readingChanged);
    connect(this, &HyprhwmonSource::interrupted, this, [this] {
        time_ = 0;
        samples_.clear();
        current_.clear();
        emit readingChanged();
    });
}

void SystemMonitorClient::setActive(bool enabled)
{
    if (enabled == active())
        return;
    setDemand(enabled);
    emit activeChanged();
}

QVariantMap SystemMonitorClient::reading() const
{
    if (!available() || !time_)
        return { { "available", false }, { "status", status() } };
    QVariantMap result = current_;
    result.insert("samples", samples_);
    return result;
}

bool SystemMonitorClient::consume(qint64 timestamp, int interval, const QJsonObject &state)
{
    const double cpu = state.value("cpu").toObject().value("usage").toDouble(-1);
    const auto memory = state.value("memory").toObject();
    const auto used = memory.value("used").toInteger(-1);
    const auto total = memory.value("total").toInteger(-1);
    if (!std::isfinite(cpu) || cpu < 0 || cpu > 100 || total <= 0 || used < 0 || used > total)
        return false;

    if (timestamp <= time_ || timestamp - time_ > 2LL * interval + 3000)
        samples_.clear();
    // The daemon reports zero during CPU counter warm-up. A subsequent
    // zero is a real idle interval, so preserve it in both views.
    const double usage = samples_.isEmpty() && cpu == 0 ? -1 : cpu;
    const double percent = 100.0 * used / total;
    time_ = timestamp;
    current_ = { { "available", true }, { "time", timestamp }, { "cpuPercent", usage },
        { "memoryPercent", percent }, { "usedKiB", used }, { "totalKiB", total } };
    samples_.append(QVariantMap { { "time", timestamp }, { "cpu", usage }, { "memory", percent } });
    // One minute at the daemon's minimum interval of 500 ms, including both ends.
    while (samples_.size() > 121 || timestamp - samples_.first().toMap().value("time").toLongLong() > 60000)
        samples_.removeFirst();
    if (available())
        emit readingChanged();
    return true;
}
} // namespace HyprShelld
