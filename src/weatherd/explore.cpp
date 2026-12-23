#include "explore.h"
#include "watch_request.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>
#include <QUrlQuery>
#include <cmath>
#include <numbers>
#include <utility>

namespace HyprShelld::Weather
{
namespace
{
constexpr int maximum = 4 * 1024 * 1024;
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QDate localDate(const QVariantMap &place)
{
    return QDateTime::currentDateTimeUtc().toTimeZone(QTimeZone(place.value("zone").toByteArray())).date();
}

QUrl urlFor(const QString &kind, const QVariantMap &place)
{
    if (kind == "storms")
        return QUrl("https://www.nhc.noaa.gov/CurrentStorms.json");
    if (kind == "tides")
        return QUrl("https://api.tidesandcurrents.noaa.gov/mdapi/prod/webapi/"
                    "stations.json?type=tidepredictions");
    QUrl url;
    QUrlQuery query;
    query.addQueryItem("latitude", QString::number(place.value("lat").toDouble(), 'f', 4));
    query.addQueryItem("longitude", QString::number(place.value("lon").toDouble(), 'f', 4));
    if (kind == "marine") {
        url = QUrl("https://marine-api.open-meteo.com/v1/marine");
        query.addQueryItem("hourly", "wave_height,wave_direction,wave_period,swell_"
                                     "wave_height,sea_surface_temperature");
        query.addQueryItem("forecast_days", "2");
        query.addQueryItem("timeformat", "unixtime");
    } else if (kind == "history") {
        url = QUrl("https://archive-api.open-meteo.com/v1/archive");
        const auto day = localDate(place);
        query.addQueryItem("start_date", day.addYears(-5).toString(Qt::ISODate));
        query.addQueryItem("end_date", day.addYears(-1).toString(Qt::ISODate));
        query.addQueryItem("models", "era5");
        query.addQueryItem("daily", "temperature_2m_max,temperature_2m_min,precipitation_sum");
        query.addQueryItem("timezone", place.value("zone").toString());
    } else
        return {};
    url.setQuery(query);
    return url;
}

double distance(const QVariantMap &place, double lat, double lon)
{
    constexpr auto rad = std::numbers::pi / 180.;
    if (!std::isfinite(lat) || !std::isfinite(lon) || std::abs(lat) > 90 || std::abs(lon) > 180)
        return INFINITY;
    const auto phi = place.value("lat").toDouble() * rad;
    const auto lambda = place.value("lon").toDouble() * rad;
    const auto dot = std::sin(phi) * std::sin(lat * rad) +
                     std::cos(phi) * std::cos(lat * rad) * std::cos(lon * rad - lambda);
    return 6371. * std::acos(qBound(-1., dot, 1.));
}

void field(QVariantMap &out, const QString &key, const QJsonObject &obj, const char *name, int i, double low,
           double high)
{
    const auto entry = obj.value(name).toArray().at(i);
    if (entry.isDouble() && entry.toDouble() >= low && entry.toDouble() <= high)
        out[key] = entry.toDouble();
}

QVariantMap history(const QJsonObject &data, const QDate &date)
{
    const auto days = data.value("daily").toObject();
    const auto times = days.value("time").toArray();
    QVariantList list;
    QSet<int> years;
    if (times.size() > 1500)
        return {};
    for (int i = 0; i < times.size(); ++i) {
        const auto day = QDate::fromString(times.at(i).toString(), Qt::ISODate);
        if (!day.isValid() || day.year() < date.year() - 5 || day.year() >= date.year() ||
            years.contains(day.year()) || day.month() != date.month() || day.day() != date.day())
            continue;
        QVariantMap item;
        field(item, "high", days, "temperature_2m_max", i, -110, 75);
        field(item, "low", days, "temperature_2m_min", i, -110, 75);
        field(item, "precip", days, "precipitation_sum", i, 0, 5000);
        if (item.isEmpty())
            continue;
        item["year"] = day.year();
        years.insert(day.year());
        list.append(item);
    }
    if (list.isEmpty())
        return {};
    return {{"items", list}, {"period", QLocale().toString(date, "MMMM d") + " · ERA5"}};
}

QVariantMap marine(const QJsonObject &data, const QVariantMap &place)
{
    if (distance(place, data.value("latitude").toDouble(NAN), data.value("longitude").toDouble(NAN)) > 35)
        return {};
    const auto rows = data.value("hourly").toObject();
    const auto times = rows.value("time").toArray();
    if (times.size() > 72)
        return {};
    for (int i = 0; i < times.size(); ++i) {
        const auto stamp = times.at(i).toInteger();
        if (stamp > now() || stamp <= now() - 3600)
            continue;
        QVariantMap item;
        field(item, "waveHeight", rows, "wave_height", i, 0, 60);
        field(item, "wavePeriod", rows, "wave_period", i, 0, 100);
        field(item, "waveDirection", rows, "wave_direction", i, 0, 360);
        field(item, "swellHeight", rows, "swell_wave_height", i, 0, 60);
        field(item, "seaTemperature", rows, "sea_surface_temperature", i, -5, 50);
        if (item.isEmpty())
            return {};
        item["time"] = stamp;
        return item;
    }
    return {};
}

QVariantMap predictions(const QJsonObject &data, const QVariantMap &station)
{
    QVariantList list;
    qint64 previous = now() - 1;
    for (const auto &row : data.value("predictions").toArray()) {
        const auto obj = row.toObject();
        auto instant =
            QDateTime::fromString(obj.value("t").toString().replace(10, 1, "T") + "Z", Qt::ISODate);
        const auto stamp = instant.toSecsSinceEpoch();
        const auto type = obj.value("type").toString();
        bool valid = false;
        const auto height = obj.value("v").toString().toDouble(&valid);
        if (!instant.isValid() || stamp <= previous || stamp > now() + 48 * 3600 || !valid ||
            !std::isfinite(height) || std::abs(height) > 40 || (type != "H" && type != "L"))
            continue;
        list.append(QVariantMap{{"time", stamp}, {"high", type == "H"}, {"height", height}});
        previous = stamp;
        if (list.size() >= 12)
            break;
    }
    if (list.isEmpty())
        return {};
    return {{"station", station.value("name")},
            {"distance", station.value("distance")},
            {"datum", "MLLW"},
            {"items", list}};
}

QVariantMap storms(const QJsonObject &data)
{
    const auto entries = data.value("activeStorms");
    if (!entries.isArray() || entries.toArray().size() > 64)
        return {};
    QMap<QString, QVariantMap> latest;
    for (const auto &row : entries.toArray()) {
        const auto obj = row.toObject();
        const auto id = obj.value("id").toString().left(24);
        const auto name = obj.value("name").toString().left(80);
        const auto time =
            QDateTime::fromString(obj.value("lastUpdate").toString(), Qt::ISODate).toSecsSinceEpoch();
        if (name.isEmpty() || id.isEmpty() || time < now() - 12 * 3600 || time > now() + 3600)
            continue;
        const auto advisory = obj.value("publicAdvisory").toObject();
        const auto link = QUrl(advisory.value("url").toString());
        QVariantMap item{{"name", name},
                         {"time", time},
                         {"classification", obj.value("classification").toString().left(20)},
                         {"advisory", advisory.value("advNum").toVariant().toString().left(16)}};
        if (link.scheme() == "https" && link.host() == "www.nhc.noaa.gov" && link.userInfo().isEmpty() &&
            link.port() == -1)
            item["url"] = link.toString();
        auto number = [&](const char *key, const char *field, double low, double high, double scale = 1.) {
            bool valid = false;
            const auto v = obj.value(field).toVariant().toDouble(&valid);
            if (valid && v >= low && v <= high)
                item[key] = v * scale;
        };
        number("wind", "intensity", 0, 250, 1.852);
        number("pressure", "pressure", 800, 1100);
        number("latitude", "latitudeNumeric", -90, 90);
        number("longitude", "longitudeNumeric", -180, 180);
        if (latest.value(id).value("time").toLongLong() <= time)
            latest[id] = item;
    }
    if (latest.isEmpty() && !entries.toArray().isEmpty())
        return {};
    QVariantList list;
    for (const auto &value : std::as_const(latest))
        list.append(value);
    return {{"items", list}};
}
} // namespace

Explore::Explore(QNetworkAccessManager &network) : network_(network) {}
Explore::~Explore() { cancel(); }

void Explore::cancel()
{
    const auto old = std::exchange(replies_, decltype(replies_){});
    for (const auto &reply : old)
        if (reply)
            reply->abort();
}

void Explore::clear()
{
    cancel();
    station_.clear();
    stations_ = QJsonArray{};
    cards_.clear();
    emit changed();
}

void Explore::select(const QVariantMap &place, bool paused)
{
    if (place != place_ || (paused && !paused_))
        clear();
    place_ = place;
    paused_ = paused;
}

void Explore::fail(const QString &kind, const QString &message)
{
    cards_[kind] = QVariantMap{{"error", message}};
    emit changed();
}

void Explore::load(const QString &kind)
{
    if (paused_ || place_.isEmpty() || replies_.contains(kind))
        return;
    const auto url = urlFor(kind, place_);
    if (!url.isValid())
        return;
    const auto key = kind + (kind == "storms" ? QString{} : place_.value("id").toString());
    if (next_.value(key) > now()) {
        auto card = cards_.value(kind).toMap();
        card["error"] = tr("Please wait before refreshing this source.");
        cards_[kind] = card;
        emit changed();
        return;
    }
    next_[key] = now() + 60;
    cards_[kind] = QVariantMap{{"busy", true}};
    if (kind == "tides" && !stations_.isEmpty())
        tides();
    else
        fetch(kind, url, kind == "tides");
    emit changed();
}

void Explore::tides()
{
    station_.clear();
    double best = 60;
    static const QRegularExpression stationId("^[0-9]{7}$");
    for (const auto &entry : std::as_const(stations_)) {
        const auto obj = entry.toObject();
        const auto id = obj.value("id").toString();
        if (!stationId.match(id).hasMatch())
            continue;
        const auto d = distance(place_, obj.value("lat").toDouble(NAN), obj.value("lng").toDouble(NAN));
        if (d >= best || obj.value("name").toString().isEmpty())
            continue;
        best = d;
        station_ = {{"name", obj.value("name").toString().left(150)}, {"id", id}, {"distance", d}};
    }
    if (station_.isEmpty())
        return fail("tides", tr("No nearby NOAA tide station was found."));
    QUrl url("https://api.tidesandcurrents.noaa.gov/api/prod/datagetter");
    QUrlQuery query;
    query.addQueryItem("station", station_.value("id").toString());
    query.addQueryItem("product", "predictions");
    query.addQueryItem("application", "HyprShelld");
    query.addQueryItem("begin_date", QDateTime::currentDateTimeUtc().date().toString("yyyyMMdd"));
    query.addQueryItem("range", "48");
    query.addQueryItem("datum", "MLLW");
    query.addQueryItem("time_zone", "gmt");
    query.addQueryItem("units", "metric");
    query.addQueryItem("interval", "hilo");
    query.addQueryItem("format", "json");
    url.setQuery(query);
    fetch("tides", url);
}

void Explore::fetch(const QString &kind, const QUrl &url, bool directory)
{
    auto *reply = requestWatch(network_, url, maximum, "application/json");
    replies_[kind] = reply;
    connect(reply, &QNetworkReply::finished, this, [=, this] {
        if (replies_.value(kind) != reply)
            return;
        replies_.remove(kind);
        const auto body = reply->isReadable() ? reply->read(maximum + 1) : QByteArray{};
        if (reply->error() || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200 ||
            body.size() > maximum) {
            const auto key = kind + (kind == "storms" ? QString{} : place_.value("id").toString());
            next_[key] = retryAfter(reply, now(), now() + 60, next_.value(key));
            return fail(kind, tr("Source unavailable. Try again later."));
        }
        const auto data = QJsonDocument::fromJson(body).object();
        if (directory) {
            stations_ = data.value("stations").toArray();
            if (stations_.isEmpty() || stations_.size() > 10000) {
                stations_ = QJsonArray{};
                return fail(kind, tr("The tide station list is unavailable."));
            }
            return tides();
        }
        auto card = kind == "tides"     ? predictions(data, station_)
                    : kind == "history" ? history(data, localDate(place_))
                    : kind == "storms"  ? storms(data)
                                        : marine(data, place_);
        if (card.isEmpty())
            return fail(kind, kind == "marine" ? tr("No nearby marine forecast available.")
                                               : tr("No usable data from this source."));
        card["updated"] = now();
        cards_[kind] = card;
        emit changed();
    });
}

} // namespace HyprShelld::Weather
