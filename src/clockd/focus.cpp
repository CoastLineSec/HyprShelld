#include "focus.h"
#include "state_file.h"

#include <QUuid>

#include <algorithm>
#include <utility>

namespace HyprShelld::Clock {
namespace {

constexpr auto fileName = "focus.json";
constexpr qint64 maxTimestamp = 253402300799999;

} // namespace

qint64 Focus::State::durationMs() const
{
    return (phase == "work" ? workMinutes : breakMinutes) * 60000LL;
}

bool Focus::State::configure(const QVariantMap &options)
{
    workMinutes = QJsonValue::fromVariant(options.value("workMinutes")).toInt();
    breakMinutes = QJsonValue::fromVariant(options.value("breakMinutes")).toInt();
    rounds = QJsonValue::fromVariant(options.value("rounds")).toInt();
    quiet = options.value("quiet").toBool();
    return workMinutes >= 1 && workMinutes <= 180 && breakMinutes >= 1 && breakMinutes <= 60 &&
           rounds >= 1 && rounds <= 12 && options.value("quiet").typeId() == QMetaType::Bool;
}

void Focus::State::advancePhase()
{
    if (phase == "work" && round == rounds) {
        remainingMs = 0;
        status = "finished";
        return;
    }
    if (phase == "work") {
        phase = "break";
    } else {
        phase = "work";
        ++round;
    }
    remainingMs = durationMs();
}

Focus::Focus(const QString &directory, Store::Now now)
    : directory_(QDir::cleanPath(directory)), now_(std::move(now)), checkpoint_(now_()), loaded_(load())
{
    if (!loaded_)
        error_ = QStringLiteral("Cannot read the focus session. Check Clock data and permissions, then restart Clock.");
}

bool Focus::load()
{
    QJsonObject data;
    if (!StateFile::read(directory_, fileName, data))
        return false;
    if (data.isEmpty())
        return true;
    State saved;
    saved.status = data.value("status").toString();
    saved.phase = data.value("phase").toString();
    saved.remainingMs = data.value("remainingMs").toInteger(-1);
    saved.round = data.value("round").toInt();
    saved.occurrence = data.value("occurrence").toString();
    const auto uuid = QUuid::fromString(saved.occurrence);
    const auto wall = data.value("utcMs").toInteger(-1);
    const auto boot = data.value("bootMs").toInteger(-1);
    const bool active = saved.status == "running" || saved.status == "paused";
    if (data.size() != 13 || data.value("version").toInt() != 1 || !saved.configure(data.toVariantMap()) ||
        !data.value("bootId").isString() || data.value("bootId").toString().size() > 128 ||
        wall < 0 || wall > maxTimestamp || boot < 0 || boot > maxTimestamp ||
        (!active && saved.status != "idle" && saved.status != "finished") ||
        (saved.phase != "work" && saved.phase != "break") ||
        saved.round < 1 || saved.round > saved.rounds ||
        (saved.phase == "break" && (!active || saved.round == saved.rounds)) ||
        (saved.status == "idle" && saved.round != 1) ||
        (saved.status == "finished" && saved.round != saved.rounds) ||
        saved.remainingMs < 0 || saved.remainingMs > saved.durationMs() ||
        active != (saved.remainingMs > 0) || !data.value("occurrence").isString() ||
        (!saved.occurrence.isEmpty() && (saved.status == "idle" || saved.status == "paused" ||
                                       uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != saved.occurrence)))
        return false;
    checkpoint_ = {wall, boot, data.value("bootId").toString()};
    state_ = saved;
    return true;
}

bool Focus::commit(const State &next, const Store::Time &time)
{
    const QJsonObject data{{"version", 1}, {"utcMs", time.utcMs}, {"bootMs", time.bootMs}, {"bootId", time.bootId},
                           {"workMinutes", next.workMinutes}, {"breakMinutes", next.breakMinutes},
                           {"rounds", next.rounds}, {"quiet", next.quiet}, {"round", next.round},
                           {"status", next.status}, {"phase", next.phase}, {"remainingMs", next.remainingMs},
                           {"occurrence", next.occurrence}};
    if (!StateFile::write(directory_, fileName, data)) {
        error_ = QStringLiteral("Could not save focus progress. Check available space and Clock data permissions.");
        return false;
    }
    checkpoint_ = time;
    state_ = next;
    error_.clear();
    return true;
}

qint64 Focus::elapsed(const Store::Time &time) const
{
    if (state_.status != "running")
        return 0;
    const auto delta = !time.bootId.isEmpty() && time.bootId == checkpoint_.bootId
                           ? time.bootMs - checkpoint_.bootMs
                           : time.utcMs - checkpoint_.utcMs;
    return std::max<qint64>(0, delta);
}

Focus::State Focus::advance(qint64 delta) const
{
    auto next = state_;
    bool transitioned = false;
    // Keep the original phase boundaries after a late wakeup, but report only the latest transition.
    while (next.status == "running" && delta >= next.remainingMs) {
        delta -= next.remainingMs;
        next.advancePhase();
        transitioned = true;
    }
    if (next.status == "running")
        next.remainingMs -= delta;
    if (transitioned)
        next.occurrence = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return next;
}

bool Focus::tick()
{
    if (state_.status != "running")
        return false;
    const auto time = now_();
    const auto delta = elapsed(time);
    const bool rebase = time.bootId != checkpoint_.bootId ||
                        qAbs((time.utcMs - checkpoint_.utcMs) - delta) > 2000;
    if (!rebase && delta < state_.remainingMs)
        return false;
    const auto priorError = error_;
    return commit(advance(delta), time) || error_ != priorError;
}

QVariantMap Focus::snapshot(const Store::Time &time, const QString &error) const
{
    const auto left = std::max<qint64>(0, state_.remainingMs - elapsed(time));
    const QVariantMap focus{{"workMinutes", state_.workMinutes}, {"breakMinutes", state_.breakMinutes},
                            {"rounds", state_.rounds}, {"quiet", state_.quiet}, {"round", state_.round},
                            {"status", state_.status}, {"phase", state_.phase}, {"remainingMs", left},
                            {"durationMs", state_.durationMs()}, {"pending", !state_.occurrence.isEmpty()},
                            {"occurrence", state_.occurrence}};
    QVariantMap result{{"focus", focus}};
    if (!error.isEmpty() || !error_.isEmpty())
        result["error"] = error.isEmpty() ? error_ : error;
    return result;
}

QVariantMap Focus::request(const QVariantMap &action)
{
    const auto time = now_();
    const auto name = action.value("action").toString();
    if (!loaded_ || name == "read")
        return snapshot(time);
    auto next = advance(elapsed(time));
    const bool active = next.status == "running" || next.status == "paused";
    if (name == "focusStart" && !active) {
        if (!next.configure(action))
            return snapshot(time, "Choose 1–180 minutes of focus, 1–60 minutes of rest and 1–12 rounds.");
        next.status = "running";
        next.phase = "work";
        next.round = 1;
        next.remainingMs = next.durationMs();
    } else if (name == "focusPause" && next.status == "running") {
        next.status = "paused";
    } else if (name == "focusResume" && next.status == "paused") {
        next.status = "running";
    } else if (name == "focusSkip" && active) {
        next.advancePhase();
    } else if ((name == "focusStop" && active) || (name == "focusDismiss" && next.status == "finished")) {
        next.status = "idle";
        next.phase = "work";
        next.round = 1;
        next.remainingMs = 0;
    } else if (name != "focusDelivered" || next.occurrence.isEmpty() ||
               action.value("occurrence").toString() != next.occurrence) {
        return snapshot(time, "That action is unavailable for this focus session.");
    }
    next.occurrence.clear();
    commit(next, time);
    return snapshot(time);
}

} // namespace HyprShelld::Clock
