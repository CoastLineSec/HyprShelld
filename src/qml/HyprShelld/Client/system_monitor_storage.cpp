#include "system_monitor_client.h"

#include <QRegularExpression>
#include <QSet>
#include <cmath>

namespace HyprShelld {
namespace {
constexpr int maxDrives = 64;
constexpr int maxMounts = 256;

bool validDriveName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral(
        R"(\A(?:sd[a-z]+|vd[a-z]+|xvd[a-z]+|nvme[0-9]+n[0-9]+|mmcblk[0-9]+)\z)"));
    return name.size() <= 31 && pattern.match(name).hasMatch();
}

QVariantList filesystems(const QJsonArray &rows)
{
    QVariantList mounts;
    QSet<QString> paths;
    for (const auto &entry : rows) {
        if (mounts.size() >= maxMounts)
            break;
        const auto row = entry.toObject();
        const auto path = row.value("mountpoint").toString(row.value("mount").toString());
        const auto total = row.value("sizeBytes").toInteger(-1);
        const auto used = row.value("usedBytes").toInteger(-1);
        const auto available = row.value("availBytes").toInteger(-1);
        if (!path.startsWith('/') || path.size() > 4096 || paths.contains(path)
            || total <= 0 || used < 0 || used > total || available < 0 || available > total - used)
            continue;
        paths.insert(path);

        // Only the collector can resolve a mount through dm-crypt or multiple disks.
        QStringList drives;
        const auto owners = row.value("drives").toArray();
        if (owners.size() <= maxDrives) {
            for (const auto &owner : owners) {
                const auto name = owner.toString();
                if (!validDriveName(name)) {
                    drives.clear();
                    break;
                }
                if (!drives.contains(name))
                    drives.append(name);
            }
        }
        mounts.append(QVariantMap { { "path", path }, { "type", row.value("fstype").toString().left(48) },
            { "total", total }, { "used", used }, { "available", available }, { "drives", drives } });
    }
    return mounts;
}
} // namespace

void SystemMonitorClient::updateStorage(const QJsonObject &state)
{
    const bool disk = supports(QStringLiteral("disk"));
    const bool mounts = monitorStorage_ && supports(QStringLiteral("diskmounts"));
    const auto rows = disk ? state.value("disk").toObject().value("devices").toArray() : QJsonArray();
    QMap<QString, QJsonObject> disks;
    for (const auto &entry : rows) {
        const auto row = entry.toObject();
        const auto name = row.value("name").toString();
        if (disks.size() >= maxDrives)
            break;
        if (validDriveName(name))
            disks.insert(name, row);
    }

    QMap<QString, DriveHistory> next;
    auto record = [&](QVariantMap &result, const QString &name, const QString &identity,
                      double read, double write, bool valid) {
        auto &stream = next[name];
        stream.identity = identity;
        if (!valid)
            return;
        const auto previous = driveHistory_.constFind(name);
        if (previous != driveHistory_.cend() && previous->identity == identity)
            stream.samples = previous->samples;
        appendSample(stream.samples, time_, { { "read", read }, { "write", write } });
        result.insert("read", read);
        result.insert("write", write);
        result.insert("samples", stream.samples);
    };

    QVariantList devices;
    QStringList inventory;
    double totalRead = 0, totalWrite = 0;
    bool complete = !disks.isEmpty() && disks.size() == rows.size();
    for (auto it = disks.cbegin(); it != disks.cend(); ++it) {
        const auto &name = it.key();
        const auto &row = it.value();
        const auto size = row.value("sizeBytes").toInteger();
        const auto model = row.value("model").toString().left(96).simplified();
        const auto seq = row.value("diskSeq").toInteger();
        const auto identity = name + ':' + QString::number(seq) + ':' + QString::number(size) + ':' + model;
        inventory.append(identity);
        QVariantMap device { { "name", name }, { "model", model } };
        if (seq > 0)
            device.insert("diskSeq", seq);
        if (size > 0)
            device.insert("sizeBytes", size);
        if (monitorStorage_) {
            const double read = row.value("readRate").toDouble(-1);
            const double write = row.value("writeRate").toDouble(-1);
            // Older daemons send zero while warming up. A later zero is real idle time.
            const bool ready = row.contains("rateValid") ? row.value("rateValid").toBool()
                : read > 0 || write > 0 || driveHistory_.value(name).identity == identity;
            const bool valid = ready && read >= 0 && write >= 0 && std::isfinite(read) && std::isfinite(write);
            record(device, name, identity, read, write, valid);
            complete &= valid;
            totalRead += read;
            totalWrite += write;
        }
        devices.append(device);
    }
    const auto key = inventory.join('\n');
    QVariantMap report { { "devices", devices }, { "inventory", key }, { "diskSupported", disk } };
    if (monitorStorage_) {
        // A partial total would silently understate activity. Restart the aggregate on hotplug.
        QVariantMap aggregate;
        record(aggregate, QStringLiteral("all"), key, totalRead, totalWrite,
            complete && std::isfinite(totalRead) && std::isfinite(totalWrite));
        report.insert("all", aggregate);
        report.insert("mountsSupported", mounts);
        if (mounts)
            report.insert("mounts", filesystems(state.value("diskmounts").toArray()));
    }
    driveHistory_.swap(next);
    current_.insert("storage", report);
    if (monitorStorage_ && monitorDriveHealth_)
        pollDriveHealth(key);
}
} // namespace HyprShelld
