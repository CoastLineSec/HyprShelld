#include "feed.h"
#include "astronomy.h"
#include "forecast.h"
#include "watch_request.h"

#include <QLocale>
#include <QRandomGenerator>
#include <QTimeZone>

namespace HyprShelld::Weather {
namespace {
constexpr int maximum = 2 * 1024 * 1024;
constexpr int day = 86400;

QTimeZone zoneFor(const QVariantMap &settings)
{
    return QTimeZone(settings.value("place").toMap().value("zone").toByteArray());
}

QString key(const QVariantMap &settings)
{
    return settings.value("provider").toString() + "-" + settings.value("place").toMap().value("id").toString();
}

void format(QVariantMap &row, const QTimeZone &zone)
{
    const auto dt = QDateTime::fromSecsSinceEpoch(row.value("time").toLongLong(), zone);
    row["date"] = dt.date().toString(Qt::ISODate);
    row["minutes"] = dt.time().hour() * 60 + dt.time().minute();
    row["timeLabel"] = dt.time().toString("HH:mm");
    row["abbreviation"] = dt.timeZoneAbbreviation();
}

QByteArray modifiedSince(const QByteArray &stamp)
{
    if (stamp.size() > 64 || stamp.contains('\r') || stamp.contains('\n') || !httpDate(stamp).isValid())
        return {};
    return stamp;
}

qint64 expiry(QNetworkReply *reply, qint64 now)
{
    auto expires = httpDate(reply->rawHeader("Expires")).toSecsSinceEpoch();
    const auto controls = reply->rawHeader("Cache-Control").toLower().split(',');
    for (const auto &field : controls) {
        const auto directive = field.trimmed();
        if (directive.startsWith("max-age=")) {
            const auto age = qMax(0, reply->rawHeader("Age").toInt());
            const auto seconds = qBound(0, directive.mid(8).toInt(), day);
            expires = qMax(expires, now + seconds - age);
        }
    }
    return expires;
}
} // namespace

Feed::Feed(QString path, QNetworkAccessManager &network, QObject *parent)
    : Feed(std::move(path), network, [] { return QDateTime::currentSecsSinceEpoch(); }, parent)
{
}

Feed::Feed(QString path, QNetworkAccessManager &network, Clock clock, QObject *parent)
    : QObject(parent), cachePath_(std::move(path)), network_(network), now_(std::move(clock))
{
    resume_.setSingleShot(true);
    resume_.setTimerType(Qt::PreciseTimer);
    connect(&resume_, &QTimer::timeout, this, [this] { update(false); });
}

Feed::~Feed() { cancel(true); }

void Feed::apply(const QVariantMap &settings, const SyncConditions &conditions, bool manual)
{
    const bool reset = key(settings_) != key(settings);
    conditions_ = conditions;
    authorized_ = settings.value("authorized", true).toBool();
    if (reset || !authorized_ || conditions.sleeping || settings.value("paused").toBool()
        || (!conditions.online && conditions.meteringKnown)) {
        resume_.stop();
        cancel(reset || !authorized_);
    }
    settings_ = settings;
    settings_.remove("authorized");
    if (reset) restore();
    else if (authorized_ && !conditions.sleeping) rollForward();
    update(manual);
}

void Feed::clearCache()
{
    // Erasing a forecast must not defeat the provider's refresh interval.
    if (reply_) retry_ = qMax(retry_,now_()+15);
    cancel(false);
    resume_.stop();
    data_.clear();
    modified_.clear();
    forecast_.clear();
    rendered_ = rollAt_ = updated_ = 0;
    publishedStale_ = false;
    error_.clear();
    if (next_ > now_())
        error_ = tr("Forecast cleared. Waiting for the next update.");
}

void Feed::cancel(bool throttle)
{
    if (!reply_) return;
    auto *old = reply_.data();
    reply_.clear();
    old->abort();
    if (throttle) {
        // An authorization refresh or rapid place switching can interrupt a
        // live request. Recreating the feed must not immediately resend it.
        retry_ = now_() + 15;
        save();
    }
}

int Feed::refreshInterval() const
{
    return provider() == "met" ? 10800 : 3600;
}

bool Feed::save() const
{
    QVariantMap cache{{"key", key(settings_)}, {"retry", retry_}, {"failures", failures_}};
    if (updated_ && !data_.isEmpty()) {
        cache["body"] = data_.toBase64();
        cache["updated"] = updated_;
        cache["modified"] = modified_;
        cache["next"] = next_;
    }
    return saveFile(cachePath_, cache);
}

void Feed::restore()
{
    data_.clear();
    modified_.clear();
    forecast_.clear();
    error_.clear();
    updated_ = next_ = retry_ = rendered_ = rollAt_ = 0;
    failures_ = 0;
    publishedStale_ = false;
    if (settings_.isEmpty()) return;
    const auto cache = readFile(cachePath_, maximum * 2);
    if (cache.value("key") != key(settings_)) return;

    const auto now = now_();
    retry_ = qBound<qint64>(0, cache.value("retry").toLongLong(), now + day);
    failures_ = qBound(0, cache.value("failures").toInt(), 6);
    if (retry_ > now)
        error_ = tr("Weather will try again shortly.");
    const auto updated = cache.value("updated").toLongLong();
    if (updated > now + 300 || updated < now - day * 3 || updated <= 0) return;
    updated_ = updated;
    next_ = qBound(updated + refreshInterval(), cache.value("next").toLongLong(), updated + day);
    data_ = QByteArray::fromBase64(cache.value("body").toByteArray());
    modified_ = modifiedSince(cache.value("modified").toByteArray());
    rollForward();
    if (forecast_.isEmpty()) {
        data_.clear();
        modified_.clear();
        updated_ = next_ = 0;
    }
}

bool Feed::rollForward()
{
    const auto now = now_();
    if (data_.isEmpty() || (now >= rendered_ && now < rollAt_)) return false;
    const auto zone = zoneFor(settings_);
    auto parsed = parseForecast(provider(), data_, zone, QDateTime::fromSecsSinceEpoch(now, QTimeZone::UTC));
    if (parsed.isEmpty() && updated_) {
        // Preserve the original timestamp when the forecast stops covering now.
        parsed = parseForecast(provider(), data_, zone, QDateTime::fromSecsSinceEpoch(updated_, QTimeZone::UTC));
        if (!parsed.isEmpty()) parsed["expired"] = true;
    }
    if (parsed.isEmpty()) return false;
    decorate(std::move(parsed), now);
    return true;
}

void Feed::decorate(QVariantMap data, qint64 now)
{
    const auto zone = zoneFor(settings_);
    const auto checked = QDateTime::fromSecsSinceEpoch(updated_, zone);
    data["updatedDate"] = checked.date().toString(Qt::ISODate);
    data["updatedTime"] = checked.time().toString("HH:mm");
    data["updatedLabel"] = QLocale().toString(checked, QLocale::ShortFormat);

    auto current = data.value("current").toMap();
    format(current, zone);
    data["current"] = current;
    // Keep formatted rows and sky calculations until the selected interval
    // or the location's civil day changes. The device clock may jump on wake.
    rendered_ = now;
    const auto start = current.value("periodStart", current.value("time")).toLongLong();
    const auto end = start + current.value("interval", 1).toInt() * 3600;
    const auto date = QDateTime::fromSecsSinceEpoch(now, zone).date();
    rollAt_ = qMin(end, date.endOfDay(zone).toSecsSinceEpoch() + 1);
    if (data.value("expired").toBool()) rollAt_ = now + 3600;
    auto list = data.value("hourly").toList();
    for (auto &value : list) {
        auto row = value.toMap();
        format(row, zone);
        if (row.value("time").toLongLong() > now)
            rollAt_ = qMin(rollAt_, row.value("time").toLongLong());
        value = row;
    }
    data["hourly"] = list;
    auto days = data.value("daily").toList();
    const auto place = settings_.value("place").toMap();
    for (auto &value : days) {
        auto row = value.toMap();
        row.insert(skyForDay(QDate::fromString(row.value("date").toString(), Qt::ISODate),
                             zone, place.value("lat").toDouble(), place.value("lon").toDouble()));
        value = row;
    }
    data["daily"] = days;
    forecast_ = std::move(data);
    publishedStale_ = stale();
}

bool Feed::stale() const
{
    return updated_ && (now_() >= next_ || forecast_.value("expired").toBool());
}

QVariantMap Feed::snapshot() const
{
    if (!authorized_) return {{"ok", false}};
    auto state = settings_;
    state.insert(forecast_);
    state["configured"] = !settings_.isEmpty();
    state["updated"] = updated_;
    state["offline"] = !conditions_.online;
    state["stale"] = stale();
    return {{"ok", true}, {"state", state}, {"busy", bool(reply_)}, {"error", error_}};
}

QVariantMap Feed::currentSummary() const
{
    const auto current = forecast_.value("current").toMap();
    if (!authorized_ || !current.contains("temp"))
        return {};
    QVariantMap reading;
    for (const auto *field : {"temp", "icon", "isDay", "condition"})
        if (current.contains(field))
            reading.insert(field, current.value(field));
    return {{"current", reading}, {"provider", provider()}, {"units", settings_.value("units")}, {"stale", stale()}};
}

QVariantMap Feed::savedSummary(const QString &path, QNetworkAccessManager &network, const QVariantMap &settings)
{
    // Reuse the normal cache validation and time rollover, without apply()
    // which also schedules network updates for active feeds.
    Feed saved(path, network, nullptr);
    saved.settings_ = settings;
    saved.restore();
    return saved.currentSummary();
}

void Feed::tick()
{
    if (!authorized_ || conditions_.sleeping) return;
    const bool rolled = rollForward();
    const bool changedAge = stale() != publishedStale_;
    publishedStale_ = stale();
    update(false);
    if (rolled || changedAge) emit changed();
}

void Feed::update(bool manual)
{
    const auto now = now_();
    if (!authorized_ || settings_.isEmpty() || reply_ || settings_.value("paused").toBool()
        || conditions_.sleeping) return;
    if (!conditions_.online && (conditions_.meteringKnown || !manual)) return;
    if (!manual && (conditions_.metered || conditions_.powerSaver || conditions_.lowBattery)) return;
    if (retry_ > now) {
        if (error_.isEmpty()) error_ = tr("Weather will try again shortly.");
        if (retry_ - now < 60 && !resume_.isActive())
            resume_.start(int(retry_ - now) * 1000);
        return;
    }
    resume_.stop();
    if (next_ > now) {
        if (manual && updated_) {
            error_ = tr("Using the latest cached forecast. Next check after %1.")
                .arg(QLocale().toString(QDateTime::fromSecsSinceEpoch(next_, zoneFor(settings_)).time(), QLocale::ShortFormat));
        }
        return;
    }
    const auto place = settings_.value("place").toMap();
    const auto url = forecastUrl(provider(), place.value("lat").toDouble(), place.value("lon").toDouble());
    auto *reply = requestWatch(network_, url, maximum, "application/geo+json, application/json", modified_);
    reply_ = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (reply_ != reply) return;
        reply_.clear();
        finish(reply);
        emit changed();
    });
    error_.clear();
    emit changed();
}

void Feed::finish(QNetworkReply *reply)
{
    const auto now = now_();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool unchanged = status == 304;
    const auto body = unchanged ? data_ : reply->isReadable() ? reply->read(maximum + 1) : QByteArray{};
    auto fresh = parseForecast(provider(), body, zoneFor(settings_), QDateTime::fromSecsSinceEpoch(now, QTimeZone::UTC));
    if (reply->error() || (status != 200 && !unchanged) || fresh.isEmpty()) {
        if (unchanged && fresh.isEmpty()) modified_.clear();
        error_ = status == 429 ? tr("The weather service is busy. Trying again later.")
                               : tr("Could not update the forecast. Check your connection.");
        failures_ = qMin(6, failures_ + 1);
        const auto until = now + (60 << failures_);
        retry_ = retryAfter(reply, now, until, until);
        save();
        return;
    }
    error_.clear();
    data_ = body;
    if (!unchanged) modified_ = modifiedSince(reply->rawHeader("Last-Modified"));
    updated_ = now;
    retry_ = failures_ = 0;
    const auto jitter = QRandomGenerator::global()->bounded(120);
    next_ = qMin(now + day, qMax(now + refreshInterval(), expiry(reply, now)) + jitter);
    decorate(std::move(fresh), now);
    if (!save())
        error_ = tr("Forecast updated, but it could not be saved for offline use.");
}

} // namespace HyprShelld::Weather
