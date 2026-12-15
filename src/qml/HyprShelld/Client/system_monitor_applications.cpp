#include "system_monitor_client.h"

#include <algorithm>

namespace HyprShelld {
namespace {
constexpr int maxOwners = 256;
constexpr int sampleInterval = 2000;
constexpr int requestTimeout = 5000;
} // namespace

void SystemMonitorClient::setApplicationPids(QList<int> pids)
{
    pids.removeIf([](int pid) { return pid <= 1; });
    std::sort(pids.begin(), pids.end());
    pids.erase(std::unique(pids.begin(), pids.end()), pids.end());
    if (applicationPids_ == pids)
        return;
    // An empty request discards CPU baselines for this connection without a scan.
    if (time_ && !applicationPids_.isEmpty() && applicationPids_.size() <= maxOwners
        && (pids.isEmpty() || pids.size() > maxOwners))
        requestReport(Report::ApplicationUsage, { { "pids", QJsonArray {} } });
    applicationPids_ = std::move(pids);
    clearApplications();
    if (time_ && !applicationPids_.isEmpty())
        pollApplications();
    emit applicationPidsChanged();
    emit readingChanged();
}

void SystemMonitorClient::clearApplications()
{
    applicationTimer_.stop();
    pendingApplicationId_ = 0;
    applications_.clear();
}

void SystemMonitorClient::pollApplications()
{
    if (applicationPids_.size() > maxOwners) {
        applications_ = { { "status", QStringLiteral("limit") } };
        return;
    }
    QJsonArray pids;
    for (int pid : std::as_const(applicationPids_))
        pids.append(pid);
    pendingApplicationId_ = requestReport(Report::ApplicationUsage, { { "pids", pids } });
    if (!pendingApplicationId_) {
        applications_ = { { "status", QStringLiteral("unsupported") } };
        return;
    }
    if (applications_.isEmpty())
        applications_.insert("status", QStringLiteral("waiting"));
    applicationTimer_.start(requestTimeout);
}

void SystemMonitorClient::receiveApplications(const QJsonObject &result)
{
    pendingApplicationId_ = 0;
    applicationTimer_.start(sampleInterval);
    const auto rows = result.value("applications").toArray();
    bool valid = result.value("applications").isArray() && rows.size() <= applicationPids_.size();
    QVariantMap owners;
    for (int i = 0; valid && i < rows.size(); ++i) {
        const auto row = rows.at(i).toObject();
        const int pid = row.value("pid").toInt();
        const auto id = QString::number(pid);
        const auto start = row.value("startTicks").toInteger(-1);
        const auto count = row.value("processCount").toInt();
        const auto memory = row.value("rssKiB").toInteger(-1);
        if (!applicationPids_.contains(pid) || owners.contains(id) || start <= 0
            || count < 1 || memory < 0 || memory > (1LL << 44)) {
            valid = false;
            break;
        }
        QVariantMap owner { { "start", QString::number(start) }, { "count", count }, { "rssKiB", memory } };
        const double cpu = row.value("cpuPercent").toDouble(-1);
        if (cpu >= 0 && cpu <= 100)
            owner.insert("cpu", cpu);
        owners.insert(id, owner);
    }
    if (valid)
        applications_ = { { "status", QStringLiteral("available") }, { "owners", owners } };
    else
        applications_ = { { "status", QStringLiteral("unavailable") } };
    emit readingChanged();
}
} // namespace HyprShelld
