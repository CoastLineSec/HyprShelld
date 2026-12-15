#include "system_monitor_client.h"

#include <QDateTime>
#include <QRegularExpression>
#include <cmath>

namespace HyprShelld {
namespace {
constexpr int maxChannels = 128;
constexpr int pollInterval = 2000;
constexpr int reportTimeout = 5000;

QString sensorLabel(const QJsonValue &value)
{
    const auto text = value.toString().simplified();
    static const QRegularExpression unsafe(QStringLiteral("[\\p{Cc}\\p{Cf}]"));
    return text.size() <= 80 && !text.contains(unsafe) ? text : QString();
}
} // namespace

void SystemMonitorClient::setMonitorSensors(bool enabled)
{
    if (enabled == monitorSensors_)
        return;
    monitorSensors_ = enabled;
    clearSensors();
    if (enabled && time_)
        pollSensors();
    emit monitorSensorsChanged();
    emit readingChanged();
}

void SystemMonitorClient::clearSensors()
{
    sensorTimer_.stop();
    pendingSensorId_ = 0;
    sensors_.clear();
    sensorHistory_.clear();
}

void SystemMonitorClient::pollSensors()
{
    // Never fall back to the full sensors scan. It can query sleeping disks.
    pendingSensorId_ = requestReport(Report::BoardSensors);
    if (!pendingSensorId_) {
        sensors_ = { { "status", QStringLiteral("unsupported") } };
        return;
    }
    if (sensors_.isEmpty())
        sensors_.insert("status", QStringLiteral("waiting"));
    sensorTimer_.start(reportTimeout);
}

void SystemMonitorClient::receiveSensors(const QJsonObject &result)
{
    pendingSensorId_ = 0;
    sensorTimer_.start(pollInterval);
    if (!result.value("chips").isArray()) {
        sensorHistory_.clear();
        sensors_ = { { "status", QStringLiteral("unavailable") } };
        emit readingChanged();
        return;
    }

    // Only stable, unique identities can carry saved preferences. Channels
    // without one are still useful for live readings in this panel.
    static const QRegularExpression stableId(QStringLiteral(R"(\A[a-f0-9]{32}\z)"));
    const auto chips = result.value("chips").toArray();
    const auto timestamp = QDateTime::currentMSecsSinceEpoch();
    QVariantList channels;
    QMap<QString, QVariantList> next;
    QMap<QString, int> idCounts;
    QMap<QString, int> labelCounts;
    for (bool fan : {false, true}) {
        const auto kind = fan ? QStringLiteral("fan") : QStringLiteral("temp");
        for (int i = 0; i < chips.size() && i < maxChannels && channels.size() < maxChannels; ++i) {
            const auto chip = chips.at(i).toObject();
            const auto name = sensorLabel(chip.value("name"));
            if (name.isEmpty())
                continue;
            const auto rows = chip.value(fan ? "fans" : "temps").toArray();
            for (int j = 0; j < rows.size() && j < maxChannels && channels.size() < maxChannels; ++j) {
                const auto row = rows.at(j).toObject();
                const auto label = sensorLabel(row.value("label"));
                const double value = row.value("value").toDouble(-1000);
                if (label.isEmpty() || !std::isfinite(value)
                    || (fan ? value < 0 || value > 200000 || std::floor(value) != value
                            : value < -100 || value > 200))
                    continue;
                const auto id = row.value("id").toString();
                if (stableId.match(id).hasMatch())
                    ++idCounts[id];
                ++labelCounts[kind + ':' + name + ':' + label];
                const auto local = QStringLiteral("live-%1-%2-%3").arg(kind).arg(i).arg(j);
                channels.append(QVariantMap { { "id", id }, { "local", local }, { "kind", kind },
                    { "chip", name }, { "label", label }, { "value", value } });
            }
        }
    }
    for (auto &item : channels) {
        auto row = item.toMap();
        const auto name = row.value("chip").toString();
        const auto kind = row.value("kind").toString();
        const auto key = kind + ':' + name + ':' + row.value("label").toString();
        const auto local = row.take("local").toString();
        const auto original = row.value("id").toString();
        const bool stable = idCounts.value(original) == 1;
        const auto id = stable ? original : local;
        row.insert("id", id);
        row.insert("stable", stable);
        // Identical chips (for example, memory modules) may both expose "temp1".
        if (labelCounts.value(key) > 1)
            row.insert("chip", name + " · " + id.right(6));
        const auto historyKey = stable ? kind + id : local + ':' + key;
        auto &history = next[historyKey];
        history = sensorHistory_.value(historyKey);
        if (!history.isEmpty()) {
            const auto gap = timestamp - history.last().toMap().value("time").toLongLong();
            if (gap <= 0 || gap > reportTimeout + pollInterval)
                history.clear();
        }
        appendSample(history, timestamp, { { "value", row.value("value") } });
        row.insert("samples", history);
        item = row;
    }
    sensorHistory_.swap(next);
    sensors_ = { { "status", QStringLiteral("available") }, { "channels", channels } };
    emit readingChanged();
}
} // namespace HyprShelld
