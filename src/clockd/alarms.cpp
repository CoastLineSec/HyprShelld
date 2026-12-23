#include "alarms.h"
#include "state_file.h"

#include <QDateTime>
#include <QJsonArray>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace HyprShelld::Clock {
namespace {

constexpr auto fileName = "alarms.json";
constexpr int maxAlarms = 64;
constexpr qint64 maxTimestamp = 253402300799999;

QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool validId(const QString &id)
{
    const auto uuid = QUuid::fromString(id);
    return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id;
}

int number(const QVariant &value)
{
    return QJsonValue::fromVariant(value).toInt(-1);
}

} // namespace

bool Alarms::Alarm::configure(const QVariantMap &fields)
{
    const auto inputLabel = fields.value("label", QString());
    const auto inputDays = fields.value("days", QVariantList{});
    const auto inputEnabled = fields.value("enabled", true);
    time = QTime(number(fields.value("hour")), number(fields.value("minute")));
    if (!time.isValid() || inputLabel.typeId() != QMetaType::QString ||
        !StateFile::validLabel(inputLabel.toString()) || inputEnabled.typeId() != QMetaType::Bool ||
        inputDays.typeId() != QMetaType::QVariantList || inputDays.toList().size() > 7)
        return false;
    label = inputLabel.toString().trimmed();
    enabled = inputEnabled.toBool();
    days.clear();
    for (const auto &entry : inputDays.toList()) {
        const int day = number(entry);
        if (day < 1 || day > 7 || days.contains(day))
            return false;
        days.append(day);
    }
    std::sort(days.begin(), days.end(), [](const auto &a, const auto &b) { return a.toInt() < b.toInt(); });
    return true;
}

QVariantMap Alarms::Alarm::fields() const
{
    return {{"id", id}, {"label", label}, {"hour", time.hour()}, {"minute", time.minute()},
            {"days", days}, {"enabled", enabled}, {"nextMs", nextMs}, {"pending", pending},
            {"ringing", !occurrence.isEmpty()}, {"snoozed", snoozeMinutes > 0}, {"occurrence", occurrence}};
}

bool Alarms::Alarm::restore(const QJsonObject &row)
{
    id = row.value("id").toString();
    nextMs = row.value("nextMs").toInteger(-1);
    pending = row.value("pending").toBool();
    deliveredAtMs = row.contains("deliveredAtMs") ? row.value("deliveredAtMs").toInteger(-1) : 0;
    occurrence = row.value("occurrence").toString();
    snoozeMinutes = row.value("snoozeMinutes").toInt(-1);
    snoozeBootMs = row.value("snoozeBootMs").toInteger(-1);
    snoozeBootId = row.value("snoozeBootId").toString();
    if (!validId(id) || !row.contains("label") || !row.contains("days") || !row.contains("enabled") ||
        !configure(row.toVariantMap()) || !row.value("pending").isBool() ||
        !row.value("occurrence").isString() || (!occurrence.isEmpty() && !validId(occurrence)) ||
        snoozeMinutes < 0 || snoozeMinutes > 60 || snoozeBootMs < 0 || snoozeBootMs > maxTimestamp ||
        !row.value("snoozeBootId").isString() || snoozeBootId.size() > 128 ||
        nextMs < 0 || nextMs > maxTimestamp || (pending && occurrence.isEmpty()))
        return false;
    if (deliveredAtMs < 0 || deliveredAtMs > maxTimestamp || (deliveredAtMs && (pending || occurrence.isEmpty())))
        return false;
    if (snoozeMinutes > 0 && (!enabled || !occurrence.isEmpty()))
        return false;
    if (!snoozeMinutes && (snoozeBootMs || !snoozeBootId.isEmpty()))
        return false;
    if (!enabled && !occurrence.isEmpty())
        return false;
    const bool waiting = enabled && (occurrence.isEmpty() || !days.isEmpty());
    return waiting == (nextMs > 0) && row.size() == (row.contains("deliveredAtMs") ? 15 : 14) &&
           row.value("ringing") == !occurrence.isEmpty() && row.value("snoozed") == (snoozeMinutes > 0);
}

qint64 Alarms::Alarm::nextAfter(qint64 utcMs, const QTimeZone &zone) const
{
    const auto today = QDateTime::fromMSecsSinceEpoch(utcMs, zone).date();
    for (int offset = 0; offset <= 7; ++offset) {
        const auto day = today.addDays(offset);
        if (!days.isEmpty() && !days.contains(day.dayOfWeek()))
            continue;
        // A missing local time moves through the spring gap. A repeated time rings only on its first pass.
        const QDateTime candidate(day, time, zone, QDateTime::TransitionResolution::RelativeToBefore);
        if (candidate.isValid() && candidate.toMSecsSinceEpoch() > utcMs)
            return candidate.toMSecsSinceEpoch();
    }
    return 0;
}

void Alarms::Alarm::arm(bool active, qint64 utcMs, const QTimeZone &zone)
{
    enabled = active;
    nextMs = active ? nextAfter(utcMs, zone) : 0;
    occurrence.clear();
    deliveredAtMs = 0;
    pending = false;
    snoozeMinutes = 0;
    snoozeBootMs = 0;
    snoozeBootId.clear();
}

bool Alarms::Alarm::advance(const Store::Time &now, const QTimeZone &zone, bool zoneChanged)
{
    if (!enabled || !nextMs)
        return false;
    bool changed = false;
    if (snoozeMinutes) {
        // Snooze is elapsed time, unlike alarms which follow the local wall clock.
        if (snoozeBootId != now.bootId) {
            snoozeBootId = now.bootId;
            const auto left = std::clamp<qint64>(nextMs - now.utcMs, 0, snoozeMinutes * 60000);
            snoozeBootMs = now.bootMs + left;
            nextMs = now.utcMs + left;
            changed = true;
        }
        if (!now.bootId.isEmpty() && snoozeBootMs > now.bootMs) {
            const qint64 corrected = now.utcMs + (snoozeBootMs - now.bootMs);
            if (qAbs(corrected - nextMs) > 1000) {
                nextMs = corrected;
                changed = true;
            }
            return changed;
        }
        if (now.bootId.isEmpty() && nextMs > now.utcMs)
            return changed;
    } else {
        if (zoneChanged) {
            nextMs = nextAfter(now.utcMs - 1, zone);
            changed = true;
        }
        if (nextMs > now.utcMs)
            return changed;
    }
    // A long suspend or shutdown results in one outstanding occurrence, never an alert per missed day.
    occurrence = newId();
    deliveredAtMs = 0;
    pending = true;
    snoozeMinutes = 0;
    snoozeBootMs = 0;
    snoozeBootId.clear();
    nextMs = days.isEmpty() ? 0 : nextAfter(now.utcMs, zone);
    return true;
}

Alarms::Alarms(const QString &directory, Store::Now now, Zone zone)
    : directory_(QDir::cleanPath(directory)), now_(std::move(now)), zone_(std::move(zone)), loaded_(load())
{
    if (!loaded_) {
        alarms_.clear();
        error_ = QStringLiteral("Cannot read saved alarms. Check Clock data and permissions, then restart Clock.");
    }
}

bool Alarms::load()
{
    QJsonObject data;
    if (!StateFile::read(directory_, fileName, data))
        return false;
    if (data.isEmpty())
        return true;
    zoneId_ = data.value("zone").toString().toUtf8();
    if (data.size() != 3 || data.value("version").toInt() != 1 || zoneId_.isEmpty() ||
        zoneId_.size() > 256 || !data.value("alarms").isArray() ||
        data.value("alarms").toArray().size() > maxAlarms)
        return false;
    QSet<QString> seen;
    for (const auto &entry : data.value("alarms").toArray()) {
        Alarm alarm;
        if (!alarm.restore(entry.toObject()) || seen.contains(alarm.id))
            return false;
        seen.insert(alarm.id);
        alarms_.append(alarm);
    }
    return true;
}

bool Alarms::commit(QList<Alarm> rows, const QByteArray &zone)
{
    QJsonArray entries;
    for (const Alarm &alarm : std::as_const(rows)) {
        auto row = QJsonObject::fromVariantMap(alarm.fields());
        row["deliveredAtMs"] = alarm.deliveredAtMs;
        row["snoozeMinutes"] = alarm.snoozeMinutes;
        row["snoozeBootMs"] = alarm.snoozeBootMs;
        row["snoozeBootId"] = alarm.snoozeBootId;
        entries.append(row);
    }
    if (!StateFile::write(directory_, fileName, {{"version", 1}, {"zone", QString::fromUtf8(zone)},
                                                   {"alarms", entries}})) {
        error_ = QStringLiteral("Could not save alarms. Check available space and Clock data permissions.");
        return false;
    }
    zoneId_ = zone;
    alarms_ = std::move(rows);
    error_.clear();
    return true;
}

bool Alarms::tick()
{
    if (alarms_.isEmpty())
        return false;
    const auto now = now_();
    const auto zone = zone_();
    const bool moved = zoneId_ != zone.id();
    auto next = alarms_;
    bool changed = moved;
    for (auto &row : next)
        changed |= row.advance(now, zone, moved);
    if (!changed)
        return false;
    const auto priorError = error_;
    return commit(std::move(next), zone.id()) || error_ != priorError;
}

QVariantMap Alarms::snapshot(const QString &error) const
{
    QVariantList list;
    const auto now = now_().utcMs;
    for (const auto &alarm : alarms_) {
        auto row = alarm.fields();
        const auto elapsed = now - alarm.deliveredAtMs;
        if (alarm.deliveredAtMs && elapsed >= 0 && elapsed < 60000)
            row.insert("bannerMs", 60000 - elapsed);
        list.append(row);
    }
    QVariantMap result{{"alarms", list}};
    if (!error.isEmpty() || !error_.isEmpty())
        result["error"] = error.isEmpty() ? error_ : error;
    return result;
}

QVariantMap Alarms::request(const QVariantMap &action)
{
    const auto name = action.value("action").toString();
    if (!loaded_ || name == "read")
        return snapshot();
    const auto id = action.value("id", QString());
    if (id.typeId() != QMetaType::QString)
        return snapshot("Invalid alarm.");
    const auto now = now_();
    const auto zone = zone_();
    const bool moved = zone.id() != zoneId_;
    auto next = alarms_;
    for (auto &row : next)
        row.advance(now, zone, moved);
    auto row = std::find_if(next.begin(), next.end(), [&](const Alarm &alarm) { return alarm.id == id.toString(); });
    if (name == "alarmSave" && id.toString().isEmpty()) {
        if (next.size() >= maxAlarms)
            return snapshot("Remove an existing alarm before adding another.");
        next.append(Alarm{});
        row = std::prev(next.end());
        row->id = newId();
    }
    if (row == next.end())
        return snapshot("This alarm no longer exists.");
    if (action.contains("occurrence") && action.value("occurrence").toString() != row->occurrence)
        return snapshot("This alarm has changed.");
    if (name == "alarmSave") {
        if (!row->configure(action))
            return snapshot("Choose a valid time, repeat days and a single-line label up to 80 characters.");
        row->arm(row->enabled, now.utcMs, zone);
    } else if (name == "alarmEnable" && action.value("enabled").typeId() == QMetaType::Bool) {
        const bool active = action.value("enabled").toBool();
        if (row->enabled != active)
            row->arm(active, now.utcMs, zone);
    } else if (name == "alarmRemove") {
        next.erase(row);
    } else if (name == "alarmDismiss" && (!row->occurrence.isEmpty() || row->snoozeMinutes)) {
        row->arm(!row->days.isEmpty(), now.utcMs, zone);
    } else if (name == "alarmSnooze" && !row->occurrence.isEmpty()) {
        const int minutes = number(action.value("minutes", 9));
        if (minutes < 1 || minutes > 60)
            return snapshot("Snooze for 1 to 60 minutes.");
        row->arm(false, now.utcMs, zone);
        row->enabled = true;
        row->snoozeMinutes = minutes;
        row->snoozeBootMs = now.bootMs + minutes * 60000;
        row->snoozeBootId = now.bootId;
        row->nextMs = now.utcMs + minutes * 60000;
    } else if (name == "alarmDelivered" && !row->occurrence.isEmpty() && action.contains("occurrence")) {
        if (row->pending)
            row->deliveredAtMs = now.utcMs;
        row->pending = false;
    } else if (name == "alarmBannerClosed" && !row->occurrence.isEmpty() && action.contains("occurrence")) {
        row->deliveredAtMs = 0;
    } else {
        return snapshot("That action is unavailable for this alarm.");
    }
    commit(std::move(next), zone.id());
    return snapshot();
}

} // namespace HyprShelld::Clock
