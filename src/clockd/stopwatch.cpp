#include "stopwatch.h"
#include "state_file.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonObject>

#include <utility>

namespace HyprShelld::Clock {
namespace {

constexpr auto fileName = "stopwatch.json";
constexpr int maximumLaps = 200;
constexpr int maximumHistory = 20;
constexpr qint64 timeLimit = 253402300799999;

bool validTime(qint64 value)
{
    return value >= 0 && value <= timeLimit;
}

// Splits are cumulative. Lap lengths are derived, so a saved lap can never
// disagree with its split or the total time.
bool validRun(const QJsonObject &run)
{
    const auto total = run.value("elapsedMs").toInteger(-1);
    const auto laps = run.value("laps");
    if (!validTime(total) || !laps.isArray() || laps.toArray().size() > maximumLaps)
        return false;
    qint64 last = 0;
    for (const auto &value : laps.toArray()) {
        const auto split = value.toInteger(-1);
        if (split <= last || split > total)
            return false;
        last = split;
    }
    return true;
}

} // namespace

Stopwatch::Stopwatch(const QString &directory, Store::Now now)
    : directory_(QDir::cleanPath(directory)), now_(std::move(now)), checkpoint_(now_()), loaded_(load())
{
    if (!loaded_ || state_.status != "running")
        return;
    // Bridge a reboot once with UTC, then track the new boot's elapsed time.
    const auto current = now_();
    if (!current.bootId.isEmpty() && checkpoint_.bootId != current.bootId) {
        state_.elapsedMs = elapsed(current);
        checkpoint_ = current;
        checkpointUnsaved_ = !save(state_, checkpoint_);
    }
}

bool Stopwatch::load()
{
    QJsonObject data;
    if (!StateFile::read(directory_, fileName, data))
        return false;
    if (data.isEmpty())
        return true;
    const auto status = data.value("status").toString();
    const auto history = data.value("history");
    if (data.size() != 8 || data.value("version").toInteger() != 1 || !validRun(data) ||
        (status != "idle" && status != "running" && status != "paused") ||
        (status == "idle" && data.value("elapsedMs").toInteger() != 0) ||
        !data.value("bootId").isString() || data.value("bootId").toString().size() > 128 ||
        !validTime(data.value("utcMs").toInteger(-1)) || !validTime(data.value("bootMs").toInteger(-1)) ||
        !history.isArray() || history.toArray().size() > maximumHistory)
        return false;
    for (const auto &entry : history.toArray()) {
        const auto run = entry.toObject();
        if (run.size() != 3 || !validRun(run) || run.value("elapsedMs").toInteger() == 0 ||
            !validTime(run.value("endedAtMs").toInteger(-1)))
            return false;
    }
    checkpoint_ = {data.value("utcMs").toInteger(), data.value("bootMs").toInteger(),
                   data.value("bootId").toString()};
    state_ = {status, data.value("elapsedMs").toInteger(), data.value("laps").toArray().toVariantList(),
              history.toArray().toVariantList()};
    return true;
}

bool Stopwatch::save(const State &next, const Store::Time &time) const
{
    const QJsonObject data{{"version", 1}, {"status", next.status}, {"elapsedMs", next.elapsedMs},
                           {"laps", QJsonArray::fromVariantList(next.laps)},
                           {"history", QJsonArray::fromVariantList(next.history)},
                           {"utcMs", time.utcMs}, {"bootMs", time.bootMs}, {"bootId", time.bootId}};
    return StateFile::write(directory_, fileName, data);
}

qint64 Stopwatch::elapsed(const Store::Time &time) const
{
    if (state_.status != "running")
        return state_.elapsedMs;
    const auto delta = !time.bootId.isEmpty() && time.bootId == checkpoint_.bootId
                           ? time.bootMs - checkpoint_.bootMs
                           : time.utcMs - checkpoint_.utcMs;
    return qMin(timeLimit, state_.elapsedMs + qMax<qint64>(0, delta));
}

QVariantMap Stopwatch::snapshot(const Store::Time &time, const QString &error) const
{
    QVariantMap watch{{"status", state_.status}, {"elapsedMs", elapsed(time)},
                      {"laps", state_.laps}, {"lapLimit", maximumLaps}, {"history", state_.history}};
    if (!error.isEmpty()) {
        watch.insert("error", error);
        return {{"stopwatch", watch}, {"error", error}};
    }
    // Keep the controls available so a lap or pause can retry the failed write.
    if (checkpointUnsaved_)
        return {{"stopwatch", watch},
                {"error", QStringLiteral("Could not save the recovered stopwatch time. Check storage and permissions.")}};
    return {{"stopwatch", watch}};
}

QVariantMap Stopwatch::request(const QVariantMap &action)
{
    const auto time = now_();
    const auto name = action.value("action").toString();
    if (!loaded_)
        return snapshot(time, "Cannot read the saved stopwatch. Check the Clock data and permissions.");
    if (name == "read")
        return snapshot(time);

    auto next = state_;
    next.elapsedMs = elapsed(time);
    auto checkpoint = time;
    if (name == "stopwatchStart" && next.status == "idle") {
        next.status = "running";
    } else if (name == "stopwatchPause" && next.status == "running") {
        next.status = "paused";
    } else if (name == "stopwatchResume" && next.status == "paused") {
        next.status = "running";
    } else if (name == "stopwatchLap" && next.status == "running") {
        if (next.laps.size() >= maximumLaps)
            return snapshot(time, "The stopwatch has reached its lap limit.");
        if (next.elapsedMs <= next.laps.value(next.laps.size() - 1).toLongLong())
            return snapshot(time, "Wait for time to elapse before recording a lap.");
        next.laps.append(next.elapsedMs);
    } else if (name == "stopwatchReset" && next.status == "paused") {
        if (next.elapsedMs > 0) {
            next.history.prepend(QVariantMap{{"elapsedMs", next.elapsedMs},
                                             {"endedAtMs", checkpoint_.utcMs}, {"laps", next.laps}});
            if (next.history.size() > maximumHistory)
                next.history.removeLast();
        }
        next.status = "idle";
        next.elapsedMs = 0;
        next.laps.clear();
    } else if (name == "stopwatchClear") {
        next.history.clear();
        // Keep the pause timestamp used to date a subsequent reset.
        if (next.status == "paused")
            checkpoint = checkpoint_;
    } else {
        return snapshot(time, "That action is unavailable for the stopwatch.");
    }
    if (!save(next, checkpoint))
        return snapshot(time, "Could not save the stopwatch. Check available space and permissions.");
    state_ = std::move(next);
    checkpoint_ = checkpoint;
    checkpointUnsaved_ = false;
    return snapshot(time);
}

} // namespace HyprShelld::Clock
