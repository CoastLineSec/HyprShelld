#include "system_monitor_client.h"

#include <QDateTime>
#include <QSet>

namespace HyprShelld {
namespace {
QVariantMap healthFields(const QJsonObject &row, qint64 seq)
{
    // A cached reply can arrive after /dev/sdX has been reused.
    if (row.value("diskSeq").toInteger() != seq)
        return {};
    const auto source = row.value("source").toString();
    if (source == "unsupported")
        return { { "unsupported", true } };
    const auto updated = row.value("updatedUnix").toInteger();
    if ((source != "udisks" && source != "udisks-basic") || updated <= 0
        || updated > QDateTime::currentSecsSinceEpoch())
        return {};

    QVariantMap fields { { "updatedUnix", updated } };
    if (row.value("healthy").isBool())
        fields.insert("healthy", row.value("healthy").toBool());
    const double temperature = row.value("tempC").toDouble(-1000);
    if (temperature >= -80 && temperature <= 200)
        fields.insert("tempC", temperature);
    for (const auto &key : {"powerOnHours", "mediaErrors", "badSectors", "wearPercent"}) {
        const auto count = row.value(key).toInteger(-1);
        if (count >= 0 && (QLatin1String(key) != "wearPercent" || count <= 255))
            fields.insert(key, count);
    }
    // Keep vendor strings and identifiers out of the shell.
    if (!row.value("criticalWarnings").toArray().isEmpty())
        fields.insert("critical", true);
    return fields;
}
} // namespace

void SystemMonitorClient::setMonitorDriveHealth(bool enabled)
{
    if (enabled == monitorDriveHealth_)
        return;
    monitorDriveHealth_ = enabled;
    clearDriveHealth();
    if (enabled && monitorStorage_)
        pollDriveHealth(current_.value("storage").toMap().value("inventory").toString());
    emit monitorDriveHealthChanged();
    emit readingChanged();
}

void SystemMonitorClient::clearDriveHealth()
{
    healthTimeout_.stop();
    pendingHealthId_ = 0;
    lastHealthRequest_.invalidate();
    healthInventory_.clear();
    health_.clear();
}

void SystemMonitorClient::pollDriveHealth(const QString &inventory)
{
    if (inventory != healthInventory_) {
        clearDriveHealth();
        healthInventory_ = inventory;
    }
    if (inventory.isEmpty() || (lastHealthRequest_.isValid() && !lastHealthRequest_.hasExpired(60000)))
        return;
    if (!supports(QStringLiteral("smartCached"))) {
        health_.insert("status", QStringLiteral("unsupported"));
        return;
    }
    if (health_.isEmpty())
        health_.insert("status", QStringLiteral("waiting"));
    pendingHealthId_ = nextHealthId_++;
    lastHealthRequest_.start();
    healthTimeout_.start(5000);
    requestCachedDriveHealth(pendingHealthId_);
}

void SystemMonitorClient::receiveDriveHealth(qint64 id, const QJsonObject &result)
{
    if (!pendingHealthId_ || id != pendingHealthId_)
        return;
    healthTimeout_.stop();
    pendingHealthId_ = 0;
    const auto rows = result.value("drives");
    if (!rows.isArray()) {
        health_ = { { "status", QStringLiteral("unavailable") } };
        emit readingChanged();
        return;
    }

    QMap<QString, qint64> devices;
    const auto visible = current_.value("storage").toMap().value("devices").toList();
    for (const auto &item : visible) {
        const auto device = item.toMap();
        devices.insert("/dev/" + device.value("name").toString(), device.value("diskSeq").toLongLong());
    }
    QVariantMap drives;
    QSet<QString> seen;
    for (const auto &item : rows.toArray()) {
        const auto row = item.toObject();
        const auto path = row.value("device").toString();
        if (!devices.contains(path))
            continue;
        const auto name = path.mid(5);
        if (seen.contains(path)) {
            drives.remove(name);
            continue;
        }
        seen.insert(path);
        drives.insert(name, healthFields(row, devices.value(path)));
    }
    health_ = { { "status", QStringLiteral("available") }, { "drives", drives } };
    emit readingChanged();
}
} // namespace HyprShelld
