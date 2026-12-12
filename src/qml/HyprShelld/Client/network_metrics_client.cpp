#include "network_metrics_client.h"
#include <QCoreApplication>
#include <QProcess>
#include <QSet>
#include <algorithm>

namespace HyprShelld {
NetworkMetricsClient::NetworkMetricsClient(QObject *parent)
    : QObject(parent)
{
    connect(&source_, &NetworkSampleSource::sample, this, &NetworkMetricsClient::receive);
    connect(&source_, &NetworkSampleSource::availabilityChanged, this, &NetworkMetricsClient::changed);
    connect(&source_, &NetworkSampleSource::interrupted, this, [this] {
        currentNames_.clear();
        resetLive();
        emit changed();
    });
    timer_.setInterval(10000);
    connect(&timer_, &QTimer::timeout, this, &NetworkMetricsClient::refreshHistory);
}
void NetworkMetricsClient::resetLive()
{
    time_ = 0;
    down_ = 0;
    up_ = 0;
    ready_ = false;
    samples_.clear();
}
void NetworkMetricsClient::setActive(bool value)
{
    if (active_ == value)
        return;
    active_ = value;
    source_.setDemand(value);
    emit demandChanged();
}
void NetworkMetricsClient::setHistoryActive(bool value)
{
    if (historyActive_ == value)
        return;
    historyActive_ = value;
    if (value) {
        if (!store_.prune())
            error_ = store_.error();
        timer_.start();
        refreshHistory();
    } else
        timer_.stop();
    emit demandChanged();
}
void NetworkMetricsClient::setInterfaceName(const QString &value)
{
    if (interface_ == value)
        return;
    interface_ = value;
    resetLive();
    if (historyActive_)
        refreshHistory();
    emit selectionChanged();
    emit changed();
}
void NetworkMetricsClient::setDays(int value)
{
    value = qBound(1, value, 30);
    if (days_ == value)
        return;
    days_ = value;
    if (historyActive_)
        refreshHistory();
    emit selectionChanged();
}
QStringList NetworkMetricsClient::interfaces() const
{
    QStringList names = currentNames_ + historyNames_;
    names.removeDuplicates();
    names.sort();
    return names;
}
QString NetworkMetricsClient::status() const
{
    if (!source_.available())
        return source_.status();
    if (!currentNames_.contains(interface_))
        return tr("This interface has no hyprhwmon measurements.");
    return ready_ ? QString { } : tr("Waiting for a second sample.");
}
void NetworkMetricsClient::receive(qint64 when, int interval, const NetworkCountersByName &rows)
{
    currentNames_ = rows.keys();
    const auto it = rows.constFind(interface_);
    if (it == rows.cend()) {
        resetLive();
        emit changed();
        return;
    }
    if (time_
        && (when <= time_ || when - time_ > 2LL * interval + 3000 || it->ifindex != previous_.ifindex
            || it->received < previous_.received || it->sent < previous_.sent))
        resetLive();
    if (time_) {
        down_ = it->receiveRate;
        up_ = it->sendRate;
        ready_ = true;
        samples_.append(QVariantMap { { "time", when }, { "down", down_ }, { "up", up_ } });
        while (!samples_.isEmpty()
            && (samples_.size() > 602
                || when - samples_.first().toMap().value("time").toLongLong() > 300000))
            samples_.removeFirst();
    }
    time_ = when;
    previous_ = *it;
    emit changed();
}
void NetworkMetricsClient::refreshHistory()
{
    historyNames_ = store_.interfaces();
    historyError_ = store_.error();
    history_ = store_.history(interface_, days_);
    if (!store_.error().isEmpty())
        historyError_ = store_.error();
    emit changed();
    if (!querying_ && !busy_)
        unitCommand(
            { "show", "--property=UnitFileState,ActiveState", "hyprshelld-network-usage.service" }, true);
}
void NetworkMetricsClient::setRecording(bool value)
{
    if (!historyActive_ || busy_)
        return;
    error_.clear();
    busy_ = true;
    emit changed();
    unitCommand({ value ? "enable" : "disable", "--now", "hyprshelld-network-usage.service" }, false);
}
void NetworkMetricsClient::clearHistory()
{
    if (!historyActive_ || busy_)
        return;
    error_.clear();
    if (!store_.clear())
        error_ = store_.error();
    refreshHistory();
}
void NetworkMetricsClient::unitCommand(const QStringList &args, bool query)
{
    // Finish an accepted preference change even if its Settings surface closes.
    auto *process = new QProcess(query ? static_cast<QObject *>(this) : QCoreApplication::instance());
    if (query)
        querying_ = true;
    auto finish = [this, process, query](int code) {
        if (process->property("handled").toBool())
            return;
        process->setProperty("handled", true);
        if (query) {
            querying_ = false;
            const auto state = process->readAllStandardOutput();
            if (!busy_) {
                recordingEnabled_ = state.contains("UnitFileState=enabled\n");
                recordingRunning_ = state.contains("ActiveState=active\n");
            }
            managerError_ = code == 0 ? QString{} : tr("The user service manager is unavailable for usage recording.");
        } else {
            busy_ = false;
            if (code != 0)
                error_ = tr("Could not change network usage recording. Check the hyprshelld-network-usage "
                            "user service.");
            if (historyActive_)
                refreshHistory();
        }
        emit changed();
    };
    connect(process, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit ? code : -1);
    });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(-1);
    });
    connect(process, &QProcess::finished, process, &QObject::deleteLater);
    connect(process, &QProcess::errorOccurred, process, [process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            process->deleteLater();
    });
    QTimer::singleShot(15000, process, [process] {
        if (process->state() != QProcess::NotRunning)
            process->kill();
    });
    process->start(QStringLiteral("/usr/bin/systemctl"),
        QStringList { "--user", "--no-ask-password", "--no-pager" } + args);
}
}
