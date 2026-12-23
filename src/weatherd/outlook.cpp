#include "outlook.h"

#include "places.h"
#include "watch_request.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

namespace HyprShelld::Weather {
namespace {
constexpr int maximum = 128 * 1024;
constexpr int quarter = 900;
constexpr int hour = 3600;

struct Variable {
    const char *name;
    const char *field;
};

constexpr Variable airFields[] = {
    {"us_aqi", "us"}, {"european_aqi", "eu"}, {"pm2_5", "pm25"}, {"pm10", "pm10"},
    {"nitrogen_dioxide", "no2"}, {"ozone", "o3"}, {"sulphur_dioxide", "so2"}, {"carbon_monoxide", "co"},
};
constexpr Variable pollenFields[] = {
    {"alder_pollen", "alder"}, {"birch_pollen", "birch"}, {"grass_pollen", "grass"},
    {"mugwort_pollen", "mugwort"}, {"olive_pollen", "olive"}, {"ragweed_pollen", "ragweed"},
};

// Open-Meteo also offers 15-minute output outside its high-resolution model
// regions by subdividing hourly sums. Avoid making a timing forecast there.
bool precipitationRegion(const QVariantMap &place)
{
    if (place.isEmpty() || place.value("zone") == "UTC") return false;
    const auto lat = place.value("lat").toDouble();
    const auto lon = place.value("lon").toDouble();
    return (lat >= 25 && lat <= 60 && lon >= -130 && lon <= -52)
        || (lat >= 44 && lat <= 56 && lon >= 3 && lon <= 18);
}

QUrl outlookUrl(const QVariantMap &place, bool rain)
{
    QUrl url(rain ? "https://api.open-meteo.com/v1/forecast"
                  : "https://air-quality-api.open-meteo.com/v1/air-quality");
    QUrlQuery query;
    query.addQueryItem("latitude", QString::number(place.value("lat").toDouble(), 'f', 4));
    query.addQueryItem("longitude", QString::number(place.value("lon").toDouble(), 'f', 4));
    if (rain) {
        query.addQueryItem("minutely_15", "precipitation");
        query.addQueryItem("forecast_minutely_15", "12");
    } else {
        QStringList names;
        for (const auto &field : airFields) names.append(field.name);
        for (const auto &field : pollenFields) names.append(field.name);
        query.addQueryItem("hourly", names.join(','));
        query.addQueryItem("forecast_days", "3");
    }
    query.addQueryItem("timeformat", "unixtime");
    url.setQuery(query);
    return url;
}

QVariantList readings(const QByteArray &body, bool rain, qint64 now)
{
    if (body.size() > maximum) return {};
    const auto response = QJsonDocument::fromJson(body).object();
    const QString name = rain ? "minutely_15" : "hourly";
    const auto units = response.value(name + "_units").toObject();
    if (response.value("error").toBool() || units.value("time") != "unixtime"
        || (rain && units.value("precipitation") != "mm")) return {};
    const auto data = response.value(name).toObject();
    const auto times = data.value("time").toArray();
    if (times.size() > (rain ? 16 : 96)) return {};
    QVariantList rows;
    const int step = rain ? quarter : hour;
    qint64 previous = 0;
    for (qsizetype i = 0; i < times.size(); ++i) {
        const auto timestamp = times.at(i).toInteger();
        if (timestamp <= 0 || timestamp > 253402300799LL || timestamp % step
            || (previous && timestamp != previous + step)) return {};
        previous = timestamp;
        // Precipitation is a total over the PRECEDING quarter-hour.
        const auto time = rain ? timestamp - quarter : timestamp;
        if (time + step <= now) continue;
        QVariantMap row{{"time", time}};
        if (rain) {
            const double mm = data.value("precipitation").toArray().at(i).toDouble(-1);
            if (mm < 0 || mm > 1000) continue;
            row["mm"] = mm;
            row["end"] = timestamp;
        } else {
            auto add = [&](QVariantMap &target, Variable variable, QString expected) {
                const auto unit = units.value(variable.name).toString();
                if (unit != expected && !(expected == "μg/m³" && unit == "µg/m³")) return;
                const auto value = data.value(variable.name).toArray().at(i).toDouble(-1);
                if (value >= 0 && value <= 1000000)
                    target[variable.field] = value;
            };
            for (const auto &field : airFields) {
                const QString metric = field.field;
                add(row, field, metric == "us" ? "USAQI" : metric == "eu" ? "EAQI" : "μg/m³");
            }
            QVariantMap pollen;
            for (const auto &field : pollenFields)
                add(pollen, field, "grains/m³");
            if (!pollen.isEmpty()) row["pollen"] = pollen;
            if (row.size() == 1) continue;
        }
        rows.append(row);
    }
    if (rows.isEmpty() || rows.first().toMap().value("time").toLongLong() > now)
        return {};
    return rows;
}

bool precipitationSoon(const QVariantList &rows, qint64 now)
{
    // Require a dry current interval followed by measurable precipitation
    // within the next hour. A gap is unknown, never evidence of a dry spell.
    const auto current = now - now % quarter;
    qint64 expected = current;
    for (const auto &entry : rows) {
        const auto row = entry.toMap();
        const auto when = row.value("time").toLongLong();
        if (when < current) continue;
        if (when != expected || when + quarter > now + hour) return false;
        if (row.value("mm").toDouble() >= 0.1) return when > current;
        expected += quarter;
    }
    return false;
}
} // namespace

Outlook::Outlook(QString directory, QNetworkAccessManager &network, QObject *parent)
    : Outlook(std::move(directory), network, shellNotifier(),
              [] { return QDateTime::currentSecsSinceEpoch(); }, parent)
{
}

Outlook::Outlook(QString directory, QNetworkAccessManager &network, Notifier notifier,
                 Clock clock, QObject *parent)
    : QObject(parent), path_(directory + "/outlook.json"), network_(network),
      notifier_(std::move(notifier)), now_(std::move(clock))
{
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, &Outlook::tick);
}

Outlook::~Outlook()
{
    cancel();
}

bool Outlook::supportsRain(const QVariantMap &place)
{
    return precipitationRegion(canonicalPlace(place));
}

void Outlook::cancel()
{
    if (!reply_) return;
    auto *reply = reply_.data();
    reply_.clear();
    fetching_.clear();
    reply->abort();
}

bool Outlook::clearCache()
{
    cancel();
    ++generation_;
    initialized_ = true;
    timer_.stop();
    for (auto &watch : watches_) {
        watch.air = {};
        watch.rain = {};
        watch.pending = false;
        watch.notificationError.clear();
    }
    return removeWatchFile(path_);
}

void Outlook::setWatches(const QVariantList &places, bool enabled)
{
    QMap<QString, Watch> watches;
    for (const auto &entry : places) {
        const auto place = canonicalPlace(entry.toMap());
        if (place.isEmpty()) continue;
        const auto id = place.value("id").toString();
        auto &watch = watches[id];
        watch = watches_.value(id);
        watch.place = place;
        watch.rainSupported = precipitationRegion(place);
        const auto notify = entry.toMap().value("notify");
        watch.notify = watch.rainSupported && notify.typeId() == QMetaType::Bool && notify.toBool();
        if (!watch.notify) watch.notificationError.clear();
    }
    const auto before = watches_.keys();
    watches_ = std::move(watches);
    running_ = enabled && !watches_.isEmpty();
    if (!running_ || !watches_.contains(fetching_)) cancel();
    if (!initialized_) {
        initialized_ = true;
        restore(readFile(path_, 6 * 1024 * 1024));
    }
    if (watches_.isEmpty()) {
        clearCache();
    } else {
        if (!before.isEmpty() && before != watches_.keys()) save();
        tick();
    }
    emit changed();
}

void Outlook::restore(const QVariantMap &cache)
{
    const auto now = now_();
    notBefore_ = qBound(now, cache.value("notBefore").toLongLong(), now + 86400);
    for (auto [id, watch] : watches_.asKeyValueRange()) {
        const auto stored = cache.value(id).toMap();
        watch.quietUntil = qBound(now, stored.value("quietUntil").toLongLong(), now + 2 * hour);
        auto load = [&](Forecast &feed, bool rain) {
            const auto saved = stored.value(rain ? "rain" : "air").toMap();
            const auto updated = saved.value("updated").toLongLong();
            const auto next = saved.value("next").toLongLong();
            if (updated > now + 300) return;
            feed.next = qBound(now, next, now + 86400);
            if (!updated || updated < now - (rain ? 2 * hour : 86400)) return;
            const auto data = QByteArray::fromBase64(saved.value("body").toByteArray());
            auto rows = readings(data, rain, now);
            if (rows.isEmpty()) return;
            feed.rows = std::move(rows);
            feed.data = data;
            feed.updated = updated;
        };
        load(watch.air, false);
        if (watch.rainSupported) load(watch.rain, true);
    }
}

void Outlook::save()
{
    QVariantMap cache{{"notBefore", notBefore_}};
    auto stored = [](const Forecast &feed) {
        return QVariantMap{{"updated", feed.updated}, {"next", feed.next}, {"body", feed.data.toBase64()}};
    };
    for (const auto &[id, watch] : std::as_const(watches_).asKeyValueRange())
        cache[id] = QVariantMap{{"quietUntil", watch.quietUntil}, {"air", stored(watch.air)}, {"rain", stored(watch.rain)}};
    if (!saveFile(path_, cache))
        for (auto &watch : watches_)
            watch.air.error = tr("Weather details could not be saved for offline use.");
}

QVariantMap Outlook::snapshot(const QString &id) const
{
    const auto it = watches_.constFind(id);
    if (it == watches_.cend()) return {{"enabled", false}, {"notify", false}};
    const auto &watch = *it;
    const auto now = now_();
    auto summary = [&](const Forecast &feed, bool rain) {
        const int interval = rain ? quarter : hour;
        const auto current = now - now % interval;
        QVariantList rows;
        for (const auto &entry : feed.rows) {
            const auto time = entry.toMap().value("time").toLongLong();
            if (time >= current && time < current + (rain ? 2 : 48) * hour)
                rows.append(entry);
        }
        const bool present = !rows.isEmpty() && rows.first().toMap().value("time").toLongLong() == current;
        const bool stale = !running_ || !present || !feed.error.isEmpty() || now - feed.updated > interval + 120;
        QVariantMap result{{"updated", feed.updated}, {"error", feed.error}, {"stale", stale}};
        if (rain) {
            result["interval"] = quarter / 60;
            result["periods"] = rows;
            result["supported"] = watch.rainSupported;
        } else {
            if (present) result["current"] = rows.first();
            result["hourly"] = rows;
        }
        return result;
    };
    return {{"enabled", true}, {"notify", watch.notify}, {"busy", fetching_ == id},
            {"notificationError", watch.notificationError},
            {"air", summary(watch.air, false)}, {"rain", summary(watch.rain, true)}};
}

void Outlook::tick()
{
    if (watches_.isEmpty()) return;
    const auto now = now_();
    const auto period = now / quarter;
    qint64 wake = (period + 1) * quarter;
    if (running_ && !reply_) {
        qint64 due = now + 86401;
        QString id;
        bool rain = false;
        for (const auto &[key, watch] : std::as_const(watches_).asKeyValueRange()) {
            if (watch.air.next < due) {
                due = watch.air.next;
                id = key;
                rain = false;
            }
            if (watch.rainSupported && watch.rain.next < due) {
                due = watch.rain.next;
                id = key;
                rain = true;
            }
        }
        due = qMax(due, notBefore_);
        if (!id.isEmpty() && due <= now) fetch(id, rain);
        else wake = qMin(wake, due);
    }
    timer_.start(int(wake - now) * 1000);
    if (lastPeriod_ != period) {
        lastPeriod_ = period;
        emit changed();
    }
}

void Outlook::fetch(const QString &id, bool rain)
{
    notBefore_ = now_() + 2;
    fetching_ = id;
    auto *reply = requestWatch(network_, outlookUrl(watches_.value(id).place, rain), maximum, "application/json");
    reply_ = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, id, rain] {
        if (reply_ != reply) return;
        reply_.clear();
        fetching_.clear();
        finish(id, rain, reply);
        save();
        tick();
        emit changed();
    });
    emit changed();
}

void Outlook::finish(const QString &id, bool rain, QNetworkReply *reply)
{
    auto &watch = watches_[id];
    auto &feed = rain ? watch.rain : watch.air;
    const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto now = now_();
    if (!reply->error() && status == 200 && reply->isReadable()) {
        const auto body = reply->read(maximum + 1);
        auto rows = readings(body, rain, now);
        if (!rows.isEmpty()) {
            feed.rows = std::move(rows);
            feed.data = body;
            feed.updated = now;
            feed.next = now + (rain ? quarter : hour);
            feed.error.clear();
            feed.failures = 0;
            if (rain && watch.notify) notify(id);
            return;
        }
    }
    feed.error = rain ? tr("The short-range precipitation forecast is unavailable.")
                      : tr("Air quality is unavailable.");
    feed.next = now + (120 << qMin(5, feed.failures++));
    notBefore_ = retryAfter(reply, now, feed.next, notBefore_);
}

void Outlook::notify(const QString &id)
{
    auto &watch = watches_[id];
    watch.notificationError.clear();
    const auto now = now_();
    if (!notifier_ || watch.pending || watch.quietUntil > now || !precipitationSoon(watch.rain.rows, now))
        return;

    watch.pending = true;
    const Notice notice{"weather-showers", tr("Precipitation possible within an hour"),
                        tr("Model estimate for a saved place. Open Weather for details.")};
    notifier_(this, notice, [this, id, now, generation = generation_](bool delivered) {
        if (generation_ != generation) return;
        auto watch = watches_.find(id);
        if (watch == watches_.end()) return;
        watch->pending = false;
        if (!watch->notify) return;
        if (delivered) {
            watch->quietUntil = now + 2 * hour;
            save();
        } else {
            watch->notificationError = tr("Precipitation notifications are unavailable.");
            emit changed();
        }
    });
}

} // namespace HyprShelld::Weather
