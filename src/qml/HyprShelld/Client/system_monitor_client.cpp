#include "system_monitor_client.h"

#include <utility>

namespace HyprShelld {
namespace {
constexpr int maxLogicalCpus = 1024;

double percentage(const QJsonValue &value)
{
    const auto n = value.toDouble(-1);
    return n >= 0 && n <= 100 ? n : -1;
}

void appendSample(QVariantList &history, qint64 timestamp, QVariantMap sample)
{
    sample.insert("time", timestamp);
    history.append(sample);
    // One minute at the daemon's minimum interval of 500 ms, including both ends.
    while (history.size() > 121 || timestamp - history.first().toMap().value("time").toLongLong() > 60000)
        history.removeFirst();
}

QVariantMap virtualMachines(const QJsonObject &report)
{
    if (!report.value("supported").toBool() || !report.value("guests").isArray())
        return { { "status", QStringLiteral("unavailable") } };

    QVariantList guests;
    const auto rows = report.value("guests").toArray();
    if (rows.size() > 64)
        return { { "status", QStringLiteral("unavailable") } };
    for (const auto &item : rows) {
        const auto row = item.toObject();
        const auto name = row.value("name").toString().left(128).simplified();
        if (name.isEmpty())
            return { { "status", QStringLiteral("unavailable") } };
        const auto count = row.value("vcpus").toInt();
        guests.append(QVariantMap { { "name", name }, { "cpuPercent", percentage(row.value("cpuPercent")) },
            { "vcpus", count > 0 && count <= maxLogicalCpus ? count : 0 },
            { "vcpuPercent", percentage(row.value("vcpuPercent")) },
            { "memoryBytes", row.value("memoryBytes").toInteger(-1) } });
    }
    return { { "status", QStringLiteral("available") }, { "guests", guests },
        { "hostCpuPercent", percentage(report.value("hostCpuPercent")) } };
}
} // namespace

SystemMonitorClient::SystemMonitorClient(QObject *parent, QString socketName)
    : HyprhwmonSource({ QStringLiteral("cpu"), QStringLiteral("memory") }, parent, std::move(socketName))
{
    connect(this, &HyprhwmonSource::availabilityChanged, this, &SystemMonitorClient::readingChanged);
    connect(this, &HyprhwmonSource::interrupted, this, [this] {
        time_ = 0;
        samples_.clear();
        coreSamples_.clear();
        coreIds_.clear();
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

void SystemMonitorClient::setMonitorVMs(bool enabled)
{
    if (enabled == monitorVMs_)
        return;
    monitorVMs_ = enabled;
    setOptionalModules(enabled ? QStringList { QStringLiteral("vms") } : QStringList {});
    current_.remove("vms");
    emit monitorVMsChanged();
    emit readingChanged();
}

QVariantMap SystemMonitorClient::reading() const
{
    if (!available() || !time_)
        return { { "available", false }, { "status", status() } };
    QVariantMap result = current_;
    result.insert("samples", samples_);
    if (!coreIds_.isEmpty()) {
        result.insert("coreIds", coreIds_);
        result.insert("coreSamples", coreSamples_);
    }
    if (monitorVMs_ && !result.contains("vms")) {
        const auto status = supports(QStringLiteral("vms")) ? QStringLiteral("waiting") : QStringLiteral("unsupported");
        result.insert("vms", QVariantMap { { "status", status } });
    }
    return result;
}

void SystemMonitorClient::updateCores(const QJsonObject &cpu, bool warmingUp)
{
    const auto usage = cpu.value("coreUsage").toArray();
    const auto ids = cpu.value("coreIds").toArray();
    const bool numbered = cpu.contains("coreIds");
    // Older protocol 2 daemons supply a dense array without logical CPU IDs.
    if (usage.isEmpty() || usage.size() > maxLogicalCpus
        || (cpu.contains("count") && cpu.value("count").toInt() != usage.size())
        || (numbered && ids.size() != usage.size())) {
        coreIds_.clear();
        coreSamples_.clear();
        return;
    }

    QVariantList keys;
    QVariantList values;
    int previous = -1;
    for (int i = 0; i < usage.size(); ++i) {
        const int id = numbered ? ids.at(i).toInt(-1) : i;
        const double value = percentage(usage.at(i));
        if (id <= previous || value < 0) {
            coreIds_.clear();
            coreSamples_.clear();
            return;
        }
        previous = id;
        keys.append(id);
        values.append(warmingUp ? -1.0 : value);
    }
    // Never join one CPU's trace to another after a hotplug or ID change.
    if (keys != coreIds_)
        coreSamples_.clear();
    coreIds_ = keys;
    current_.insert("coreUsage", values);
    appendSample(coreSamples_, time_, { { "cores", values } });
}

bool SystemMonitorClient::consume(qint64 timestamp, int interval, const QJsonObject &state)
{
    const auto processor = state.value("cpu").toObject();
    const double cpu = percentage(processor.value("usage"));
    const auto memory = state.value("memory").toObject();
    const auto used = memory.value("used").toInteger(-1);
    const auto total = memory.value("total").toInteger(-1);
    if (cpu < 0 || total <= 0 || used < 0 || used > total)
        return false;

    if (timestamp <= time_ || timestamp - time_ > 2LL * interval + 3000) {
        samples_.clear();
        coreSamples_.clear();
    }
    // The daemon reports zero during CPU counter warm-up. A subsequent
    // zero is a real idle interval, so preserve it in both views.
    const double usage = samples_.isEmpty() && cpu == 0 ? -1 : cpu;
    const double percent = 100.0 * used / total;
    time_ = timestamp;
    current_ = { { "available", true }, { "time", timestamp }, { "cpuPercent", usage },
        { "memoryPercent", percent }, { "usedKiB", used }, { "totalKiB", total } };
    appendSample(samples_, timestamp, { { "cpu", usage }, { "memory", percent } });

    // hyprhwmon reports zero when a temperature or frequency sensor is absent.
    const double temperature = processor.value("temperature").toDouble();
    const double frequency = processor.value("frequency").toDouble();
    if (temperature > 0 && temperature <= 200)
        current_.insert("temperature", temperature);
    if (frequency > 0 && frequency <= 100000)
        current_.insert("frequency", frequency);
    updateCores(processor, usage < 0);
    if (monitorVMs_ && supports(QStringLiteral("vms")) && state.contains("vms"))
        current_.insert("vms", virtualMachines(state.value("vms").toObject()));
    if (available())
        emit readingChanged();
    return true;
}
} // namespace HyprShelld
