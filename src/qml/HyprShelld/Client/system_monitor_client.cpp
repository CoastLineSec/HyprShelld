#include "system_monitor_client.h"

#include <QRegularExpression>
#include <utility>

namespace HyprShelld {
namespace {
constexpr int maxLogicalCpus = 1024;

double percentage(const QJsonValue &value)
{
    const auto n = value.toDouble(-1);
    return n >= 0 && n <= 100 ? n : -1;
}

QVariantMap memoryDetails(const QJsonObject &memory, qint64 total, qint64 used)
{
    QVariantMap details;
    // These Linux counters overlap. Only used and available partition total RAM.
    if (memory.value("available").toInteger(-1) == total - used)
        details.insert("availableKiB", total - used);
    for (const auto *key : { "free", "cached", "buffers", "shared", "reclaimable" }) {
        const auto amount = memory.value(key).toInteger(-1);
        if (amount >= 0 && amount <= total)
            details.insert(QString::fromLatin1(key) + u"KiB", amount);
    }

    const auto swap = memory.value("swaptotal").toInteger(-1);
    const auto free = memory.value("swapfree").toInteger(-1);
    if (free >= 0 && free <= swap) {
        details.insert("swapTotalKiB", swap);
        details.insert("swapUsedKiB", swap - free);
        if (swap > 0)
            details.insert("swapPercent", 100.0 * (swap - free) / swap);
    }

    const auto pressure = memory.value("pressure").toObject();
    for (const auto *key : { "some", "full" }) {
        const auto row = pressure.value(key).toObject();
        const auto shortTerm = percentage(row.value("avg10"));
        const auto minute = percentage(row.value("avg60"));
        const auto fiveMinutes = percentage(row.value("avg300"));
        if (shortTerm >= 0 && minute >= 0 && fiveMinutes >= 0)
            details.insert(key, QVariantList { shortTerm, minute, fiveMinutes });
    }
    return details;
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

void SystemMonitorClient::appendSample(QVariantList &history, qint64 timestamp, QVariantMap sample)
{
    sample.insert("time", timestamp);
    history.append(sample);
    // One minute at the daemon's minimum interval of 500 ms, including both ends.
    while (history.size() > 121 || timestamp - history.first().toMap().value("time").toLongLong() > 60000)
        history.removeFirst();
}

SystemMonitorClient::SystemMonitorClient(QObject *parent, QString socketName)
    : HyprhwmonSource({ QStringLiteral("cpu"), QStringLiteral("memory") }, parent, std::move(socketName))
{
    applicationTimer_.setSingleShot(true);
    connect(&applicationTimer_, &QTimer::timeout, this, [this] {
        if (pendingApplicationId_)
            receiveApplications({});
        else
            pollApplications();
    });
    sensorTimer_.setSingleShot(true);
    connect(&sensorTimer_, &QTimer::timeout, this, [this] {
        if (pendingSensorId_)
            receiveSensors({}); // Report timed out. Keep the other metrics live.
        else
            pollSensors();
    });
    healthTimeout_.setSingleShot(true);
    connect(&healthTimeout_, &QTimer::timeout, this, [this] { receiveDriveHealth(pendingHealthId_, {}); });
    connect(this, &HyprhwmonSource::availabilityChanged, this, &SystemMonitorClient::readingChanged);
    connect(this, &HyprhwmonSource::interrupted, this, [this] {
        time_ = 0;
        samples_.clear();
        coreSamples_.clear();
        coreIds_.clear();
        watched_.clear();
        gpuHistory_.clear();
        driveHistory_.clear();
        clearDriveHealth();
        clearSensors();
        clearApplications();
        current_.clear();
        emit readingChanged();
    });
}

void SystemMonitorClient::receiveReport(qint64 id, const QJsonObject &result)
{
    if (id == pendingApplicationId_)
        receiveApplications(result);
    else if (id == pendingSensorId_)
        receiveSensors(result);
    else if (id == pendingHealthId_)
        receiveDriveHealth(id, result);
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
    updateModules();
    current_.remove("vms");
    emit monitorVMsChanged();
    emit readingChanged();
}

void SystemMonitorClient::updateModules()
{
    QStringList modules;
    if (monitorVMs_)
        modules.append(QStringLiteral("vms"));
    if (monitorGpus_)
        modules.append(QStringLiteral("gpu"));
    if (monitorDrives_ || monitorStorage_)
        modules.append(QStringLiteral("disk"));
    if (monitorStorage_)
        modules.append(QStringLiteral("diskmounts"));
    setOptionalModules(modules);
}

void SystemMonitorClient::setMonitorDrives(bool enabled)
{
    if (enabled == monitorDrives_)
        return;
    monitorDrives_ = enabled;
    if (!monitorStorage_)
        current_.remove("storage");
    updateModules();
    emit monitorDrivesChanged();
    emit readingChanged();
}

void SystemMonitorClient::setMonitorStorage(bool enabled)
{
    if (enabled == monitorStorage_)
        return;
    monitorStorage_ = enabled;
    clearDriveHealth();
    current_.remove("storage");
    driveHistory_.clear();
    updateModules();
    emit monitorStorageChanged();
    emit readingChanged();
}

void SystemMonitorClient::setMonitorGpus(bool enabled)
{
    if (monitorGpus_ == enabled)
        return;
    monitorGpus_ = enabled;
    current_.remove("gpus");
    gpuHistory_.clear();
    updateGpuDemand();
    updateModules();
    emit monitorGpusChanged();
    emit readingChanged();
}

void SystemMonitorClient::setGpuDevices(const QStringList &devices)
{
    if (gpuDevices_ == devices)
        return;
    gpuDevices_ = devices;
    updateGpuDemand();
    emit gpuDevicesChanged();
}

void SystemMonitorClient::updateGpuDemand()
{
    // Discovery alone (the Settings picker) needs no dynamic GPU sensors.
    QStringList ids;
    const auto cards = current_.value("gpus").toList();
    for (const auto &selection : gpuDevices_) {
        for (const auto &card : cards) {
            const auto row = card.toMap();
            if (selection != u"auto" && row.value("id").toString() != selection)
                continue;
            // Earlier daemons can watch only a model, shared by identical boards.
            const auto key = supports(QStringLiteral("gpuPciBus")) ? "id" : "pciId";
            ids.append(row.value(key).toString());
            break;
        }
    }
    ids.removeDuplicates();
    ids.sort();
    if (ids != watched_) {
        watched_ = ids;
        setGpuIds(ids);
    }
}

void SystemMonitorClient::updateGpus(const QJsonArray &rows)
{
    static const QRegularExpression bus(QStringLiteral(R"(^[0-9a-f]{4}:[0-9a-f]{2}:[01][0-9a-f]\.[0-7]$)"));
    static const QRegularExpression model(QStringLiteral("^[0-9a-f]{4}:[0-9a-f]{4}$"));
    QVariantList cards;
    QMap<QString, QVariantList> next;
    for (const auto &item : rows) {
        if (cards.size() >= 32)
            break;
        const auto raw = item.toObject();
        const auto id = raw.value("pciBus").toString().toLower();
        const auto pci = raw.value("pciId").toString().toLower();
        if (!bus.match(id).hasMatch() || !model.match(pci).hasMatch() || next.contains(id))
            continue;
        auto name = raw.value("displayName").toString().left(96).simplified();
        if (name.isEmpty())
            name = QStringLiteral("GPU ") + pci;
        const auto vendor = raw.value("vendor").toString().left(24);
        const bool clientActivity = raw.value("busySource").toString() == u"drm-clients";
        const double busy = percentage(raw.value("busyPercent"));
        QVariantMap row { { "id", id }, { "pciId", pci }, { "name", name }, { "vendor", vendor },
            { "busy", busy }, { "clientActivity", clientActivity } };
        const auto temperature = raw.value("temperature").toDouble();
        if (temperature > 0 && temperature <= 200)
            row.insert("temperature", temperature);
        const auto power = raw.value("powerWatts").toDouble(-1);
        if (power >= 0 && power <= 10000)
            row.insert("power", power);
        const auto total = raw.value("vramTotalMB").toDouble();
        const auto used = raw.value("vramUsedMB").toDouble(-1);
        if (total > 0 && total <= 16 * 1024 * 1024) {
            row.insert("totalMiB", total);
            if (used >= 0 && used <= total)
                row.insert("usedMiB", used);
        }

        // Drop the trace when utilization disappears. Reusing a bus for a
        // replacement board or changing data sources must start a new line.
        auto &history = next[id];
        if (busy >= 0) {
            const auto previous = gpuHistory_.value(id);
            if (!previous.isEmpty() && previous.last().toMap().value("pciId") == pci
                && previous.last().toMap().value("clients").toBool() == clientActivity)
                history = previous;
            appendSample(history, time_, { { "busy", busy }, { "pciId", pci }, { "clients", clientActivity } });
            row.insert("samples", history);
        }
        cards.append(row);
    }
    gpuHistory_ = std::move(next);
    current_.insert("gpus", cards);
    updateGpuDemand();
}

QVariantMap SystemMonitorClient::reading() const
{
    if (!available() || !time_)
        return { { "available", false }, { "status", status() } };
    QVariantMap result = current_;
    result.insert("samples", samples_);
    if (!applications_.isEmpty())
        result.insert("applications", applications_);
    if (!sensors_.isEmpty())
        result.insert("sensors", sensors_);
    if (!health_.isEmpty())
        result.insert("driveHealth", health_);
    if (!coreIds_.isEmpty()) {
        result.insert("coreIds", coreIds_);
        result.insert("coreSamples", coreSamples_);
    }
    if (monitorGpus_ && !result.contains("gpus") && !supports(QStringLiteral("gpu")))
        result.insert("gpus", QVariantList {});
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
        gpuHistory_.clear();
        driveHistory_.clear();
    }
    // The daemon reports zero during CPU counter warm-up. A subsequent
    // zero is a real idle interval, so preserve it in both views.
    const double usage = samples_.isEmpty() && cpu == 0 ? -1 : cpu;
    const double percent = 100.0 * used / total;
    time_ = timestamp;
    current_ = { { "available", true }, { "time", timestamp }, { "cpuPercent", usage },
        { "memoryPercent", percent }, { "usedKiB", used }, { "totalKiB", total } };
    const auto details = memoryDetails(memory, total, used);
    if (!details.isEmpty())
        current_.insert("memoryDetails", details);
    appendSample(samples_, timestamp, { { "cpu", usage }, { "memory", percent } });

    // hyprhwmon reports zero when a temperature or frequency sensor is absent.
    const double temperature = processor.value("temperature").toDouble();
    const double frequency = processor.value("frequency").toDouble();
    if (temperature > 0 && temperature <= 200)
        current_.insert("temperature", temperature);
    if (frequency > 0 && frequency <= 100000)
        current_.insert("frequency", frequency);
    updateCores(processor, usage < 0);
    if (monitorGpus_ && supports(QStringLiteral("gpu")))
        updateGpus(state.value("gpus").toArray());
    if (monitorDrives_ || monitorStorage_)
        updateStorage(state);
    if (!applicationPids_.isEmpty() && applications_.isEmpty())
        pollApplications();
    if (monitorSensors_ && sensors_.isEmpty())
        pollSensors();
    if (monitorVMs_ && supports(QStringLiteral("vms")) && state.contains("vms"))
        current_.insert("vms", virtualMachines(state.value("vms").toObject()));
    if (available())
        emit readingChanged();
    return true;
}
} // namespace HyprShelld
