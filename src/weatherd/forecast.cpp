#include "forecast.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace HyprShelld::Weather {
namespace {

constexpr int hour = 3600;

struct Condition {
    const char *description;
    const char *icon;
};

Condition wmoCondition(int code)
{
    switch (code) {
    case 0: return {"Clear", "clear"};
    case 1: return {"Mainly clear", "partly-cloudy"};
    case 2: return {"Partly cloudy", "partly-cloudy"};
    case 3: return {"Overcast", "cloudy"};
    case 45: case 48: return {"Fog", "fog"};
    case 51: case 53: case 55: return {"Drizzle", "rain"};
    case 56: case 57: return {"Freezing drizzle", "sleet"};
    case 61: return {"Light rain", "rain"};
    case 63: return {"Rain", "rain"};
    case 65: return {"Heavy rain", "rain"};
    case 66: case 67: return {"Freezing rain", "sleet"};
    case 71: return {"Light snow", "snow"};
    case 73: return {"Snow", "snow"};
    case 75: return {"Heavy snow", "snow"};
    case 77: return {"Snow grains", "snow"};
    case 80: case 81: return {"Rain showers", "rain"};
    case 82: return {"Heavy showers", "rain"};
    case 85: case 86: return {"Snow showers", "snow"};
    case 95: return {"Thunderstorm", "storm"};
    case 96: case 99: return {"Thunderstorm with hail", "storm"};
    default: return {};
    }
}

Condition metCondition(QStringView code)
{
    if (code == u"clearsky") return {"Clear", "clear"};
    if (code == u"fair") return {"Mainly clear", "partly-cloudy"};
    if (code == u"partlycloudy") return {"Partly cloudy", "partly-cloudy"};
    if (code == u"cloudy") return {"Cloudy", "cloudy"};
    if (code == u"fog") return {"Fog", "fog"};
    if (code.endsWith(u"andthunder")) return {"Thunderstorm", "storm"};
    if (code.endsWith(u"sleetshowers")) return {"Sleet showers", "sleet"};
    if (code.endsWith(u"snowshowers")) return {"Snow showers", "snow"};
    if (code.endsWith(u"rainshowers")) return {"Rain showers", "rain"};
    if (code.endsWith(u"sleet")) return {"Sleet", "sleet"};
    if (code == u"heavysnow") return {"Heavy snow", "snow"};
    if (code == u"lightsnow") return {"Light snow", "snow"};
    if (code == u"snow") return {"Snow", "snow"};
    if (code == u"heavyrain") return {"Heavy rain", "rain"};
    if (code == u"lightrain") return {"Light rain", "rain"};
    if (code == u"rain") return {"Rain", "rain"};
    return {};
}

void describe(QVariantMap &row, Condition condition)
{
    if (condition.description) {
        row["condition"] = QString::fromLatin1(condition.description);
        row["icon"] = QString::fromLatin1(condition.icon);
    }
}

void measure(QVariantMap &row, const QString &name, const QJsonValue &value,
             double minimum, double maximum, double factor = 1)
{
    if (!value.isDouble())
        return;
    const double n = value.toDouble() * factor;
    if (n >= minimum && n <= maximum)
        row.insert(name, n);
}

qint64 isoTime(const QJsonValue &raw)
{
    const auto text = raw.toString();
    if (!text.endsWith(u'Z'))
        return 0;
    const auto at = QDateTime::fromString(text, Qt::ISODate);
    return at.isValid() ? at.toSecsSinceEpoch() : 0;
}

QVariantMap metRow(const QJsonObject &item)
{
    const auto data = item.value("data").toObject();
    const auto instant = data.value("instant").toObject().value("details").toObject();
    QVariantMap row{{"time", isoTime(item.value("time"))}};
    measure(row, "temp", instant.value("air_temperature"), -110, 75);
    measure(row, "feels", instant.value("apparent_air_temperature"), -150, 100);
    measure(row, "dew", instant.value("dew_point_temperature"), -120, 75);
    measure(row, "humidity", instant.value("relative_humidity"), 0, 100);
    measure(row, "clouds", instant.value("cloud_area_fraction"), 0, 100);
    measure(row, "pressure", instant.value("air_pressure_at_sea_level"), 800, 1150);
    measure(row, "wind", instant.value("wind_speed"), 0, 500, 3.6);
    measure(row, "gust", instant.value("wind_speed_of_gust"), 0, 600, 3.6);
    measure(row, "direction", instant.value("wind_from_direction"), 0, 360);
    measure(row, "uvClearSky", instant.value("ultraviolet_index_clear_sky"), 0, 50);

    // MET switches to six-hour periods further out. Keep the provider's
    // duration attached to the summary, amount and probability together.
    const auto one = data.value("next_1_hours").toObject();
    const auto six = data.value("next_6_hours").toObject();
    const auto period = one.isEmpty() ? six : one;
    if (!period.isEmpty()) {
        row["interval"] = one.isEmpty() ? 6 : 1;
        const auto details = period.value("details").toObject();
        measure(row, "precip", details.value("precipitation_amount"), 0, 2000);
        measure(row, "probability", details.value("probability_of_precipitation"), 0, 100);
        measure(row, "periodHigh", details.value("air_temperature_max"), -110, 75);
        measure(row, "periodLow", details.value("air_temperature_min"), -110, 75);
        const auto symbol = period.value("summary").toObject().value("symbol_code").toString();
        if (symbol.endsWith("_day") || symbol.endsWith("_night"))
            row["isDay"] = symbol.endsWith("_day");
        describe(row, metCondition(symbol.section('_', 0, 0)));
    }
    return row;
}

// Open-Meteo's precipitation, snowfall and peak gust are reported at the
// *end* of the preceding hour. MET labels the start of the forecast period.
struct OpenField {
    const char *source;
    const char *target;
    double minimum;
    double maximum;
    double factor = 1;
    bool endOfPeriod = false;
};

constexpr OpenField openFields[] = {
    {"temperature_2m", "temp", -110, 75},
    {"apparent_temperature", "feels", -150, 100},
    {"relative_humidity_2m", "humidity", 0, 100},
    {"dew_point_2m", "dew", -120, 75},
    {"pressure_msl", "pressure", 800, 1150},
    {"wind_speed_10m", "wind", 0, 500},
    {"wind_gusts_10m", "gust", 0, 600, 1, true},
    {"wind_direction_10m", "direction", 0, 360},
    {"precipitation_probability", "probability", 0, 100, 1, true},
    {"precipitation", "precip", 0, 2000, 1, true},
    {"snowfall", "snow", 0, 500, 1, true},
    {"cloud_cover", "clouds", 0, 100},
    {"visibility", "visibility", 0, 1000, 0.001},
    {"uv_index", "uv", 0, 50},
};

QVariantMap openRow(const QJsonObject &data, qsizetype i)
{
    auto at = [&](const char *key, int offset = 0) {
        const auto column = data.value(key);
        return i < 0 ? column : column.toArray().at(i + offset);
    };
    const auto time = at("time").toInteger();
    const bool next = i >= 0 && time > 0 && time <= 253402300799LL
        && at("time", 1).toInteger() == time + hour;
    QVariantMap row{{"time", time}, {"interval", 1}};
    for (const auto &field : openFields) {
        if (!field.endOfPeriod || next)
            measure(row, field.target, at(field.source, field.endOfPeriod ? 1 : 0),
                    field.minimum, field.maximum, field.factor);
    }
    const int day = at("is_day").toInt(-1);
    if (day == 0 || day == 1)
        row["isDay"] = day == 1;
    describe(row, wmoCondition(at("weather_code").toInt(-1)));
    return row;
}

QVariantMap summarize(const QDate &date, const QTimeZone &zone, const QList<QVariantMap> &rows)
{
    QVariantMap day{{"date", date.toString(Qt::ISODate)}};
    double low = rows.first().value("temp").toDouble();
    double high = low;
    double precip = 0;
    double probability = -1;
    bool allAmounts = true;
    bool partial = false;
    qint64 expected = date.startOfDay(zone).toSecsSinceEpoch();
    const auto end = date.endOfDay(zone).toSecsSinceEpoch() + 1;
    const auto noon = QDateTime(date, QTime(12, 0), zone).toSecsSinceEpoch();
    qint64 distance = 24 * hour;
    for (const auto &row : rows) {
        const auto time = row.value("time").toLongLong();
        const auto interval = row.value("interval").toInt();
        partial |= time != expected || interval == 0;
        expected = time + interval * hour;
        const double temperature = row.value("temp").toDouble();
        low = std::min(low, temperature);
        high = std::max(high, temperature);
        if (expected <= end) {
            low = std::min(low, row.value("periodLow", temperature).toDouble());
            high = std::max(high, row.value("periodHigh", temperature).toDouble());
        }
        if (row.contains("precip"))
            precip += row.value("precip").toDouble();
        else
            allAmounts = false;
        if (row.contains("probability"))
            probability = std::max(probability, row.value("probability").toDouble());
        // The condition represents a sample near local noon.
        if (row.contains("condition") && std::abs(time - noon) < distance) {
            distance = std::abs(time - noon);
            day["icon"] = row.value("icon");
            day["condition"] = row.value("condition");
        }
    }
    // A local day can have 23 or 25 hours. Never present an incomplete
    // sum (including an interval straddling midnight) as the day's total.
    partial |= expected != end;
    day["partial"] = partial;
    day["low"] = low;
    day["high"] = high;
    if (!partial && allAmounts)
        day["precip"] = precip;
    if (probability >= 0)
        day["probability"] = probability;
    return day;
}

} // namespace

QUrl forecastUrl(const QString &provider, double latitude, double longitude)
{
    if (!std::isfinite(latitude) || !std::isfinite(longitude)
        || std::abs(latitude) > 90 || std::abs(longitude) > 180)
        return {};
    const auto lat = QString::number(latitude, 'f', 4);
    const auto lon = QString::number(longitude, 'f', 4);
    QUrl url;
    QUrlQuery query;
    if (provider == "met") {
        url.setUrl("https://api.met.no/weatherapi/locationforecast/2.0/complete");
        query.addQueryItem("lat", lat);
        query.addQueryItem("lon", lon);
    } else if (provider == "openmeteo") {
        url.setUrl("https://api.open-meteo.com/v1/forecast");
        query.addQueryItem("latitude", lat);
        query.addQueryItem("longitude", lon);
        query.addQueryItem("timeformat", "unixtime");
        // Include enough UTC padding for yesterday through day ten even
        // when the chosen city is on the other side of the date line.
        query.addQueryItem("past_days", "2");
        query.addQueryItem("forecast_days", "11");
        query.addQueryItem("current", "temperature_2m,apparent_temperature,relative_humidity_2m,"
                                      "weather_code,is_day,wind_speed_10m,wind_direction_10m");
        QStringList hourly;
        for (const auto &field : openFields)
            hourly.append(QString::fromLatin1(field.source));
        hourly << "is_day" << "weather_code";
        query.addQueryItem("hourly", hourly.join(','));
    } else {
        return {};
    }
    url.setQuery(query);
    return url;
}

QVariantMap parseForecast(const QString &provider, const QByteArray &json,
                          const QTimeZone &zone, const QDateTime &now)
{
    const bool met = provider == "met";
    if ((!met && provider != "openmeteo") || !zone.isValid() || !now.isValid()
        || json.isEmpty() || json.size() > 2 * 1024 * 1024)
        return {};
    const auto root = QJsonDocument::fromJson(json).object();
    if (root.value("error").toBool())
        return {};
    const auto properties = root.value("properties").toObject();
    const auto open = root.value("hourly").toObject();
    const auto items = met ? properties.value("timeseries").toArray() : open.value("time").toArray();
    if (items.isEmpty() || items.size() > 384)
        return {};

    const auto instant = now.toSecsSinceEpoch();
    const auto today = now.toTimeZone(zone).date();
    QMap<QDate, QList<QVariantMap>> byDate;
    QVariantMap current;
    QVariantList hourly;
    qint64 previous = 0;
    for (qsizetype i = 0; i < items.size(); ++i) {
        auto row = met ? metRow(items.at(i).toObject()) : openRow(open, i);
        const auto time = row.value("time").toLongLong();
        if (time <= previous || time > 253402300799LL)
            return {};
        previous = time;
        if (!row.contains("temp"))
            continue;
        const auto date = QDateTime::fromSecsSinceEpoch(time, zone).date();
        if (date < today.addDays(-1) || date > today.addDays(9))
            continue;
        byDate[date].append(row);
        if (time <= instant && instant < time + hour * row.value("interval", 1).toInt())
            current = row;
        if (!current.isEmpty())
            hourly.append(row);
    }
    if (current.isEmpty())
        return {};

    QVariantMap result;
    if (met) {
        const auto issued = isoTime(properties.value("meta").toObject().value("updated_at"));
        if (issued > 0)
            result["issued"] = issued;
    } else {
        const auto latest = openRow(root.value("current").toObject(), -1);
        const auto time = latest.value("time").toLongLong();
        if (latest.contains("temp") && time >= current.value("time").toLongLong() && time <= instant) {
            current["periodStart"] = current.value("time");
            current.insert(latest);
        }
    }
    QVariantList daily;
    for (auto it = byDate.cbegin(); it != byDate.cend(); ++it) {
        const auto summary = summarize(it.key(), zone, it.value());
        if (it.key() < today)
            result["yesterday"] = summary;
        else
            daily.append(summary);
    }
    result["current"] = current;
    result["hourly"] = hourly;
    result["daily"] = daily;
    return result;
}

} // namespace HyprShelld::Weather
