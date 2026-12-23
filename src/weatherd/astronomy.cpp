#include "astronomy.h"
#include "configd/appearance_schedule.h"
#include <QCoreApplication>
#include <cmath>
#include <numbers>

namespace HyprShelld::Weather
{
namespace
{
constexpr auto rad = std::numbers::pi / 180.0;
double days(qint64 instant) { return instant / 86400.0 - 10957.5; }
int minute(QDateTime dt) { return dt.time().hour() * 60 + dt.time().minute(); }

// Leading lunar longitude and latitude terms, relative to J2000. These
// are approximate geocentric positions for the daily sky summary.
double moonLongitude(double d)
{
    const auto m = (134.963 + 13.064993 * d) * rad;
    const auto e = (297.85 + 12.190749 * d) * rad;
    const auto s = (357.529 + 0.98560028 * d) * rad;
    return (218.316 + 13.176396 * d + 6.289 * std::sin(m) + 1.274 * std::sin(2 * e - m) +
            0.658 * std::sin(2 * e) + 0.214 * std::sin(2 * m) - 0.186 * std::sin(s)) *
           rad;
}

double aboveHorizon(qint64 stamp, double phi, double lon)
{
    const auto d = days(stamp);
    const auto l = moonLongitude(d);
    const auto f = (93.272 + 13.22935 * d) * rad;
    const auto b = 5.128 * rad * std::sin(f);
    const auto e = 23.439 * rad;
    const auto ra = std::atan2(std::sin(l) * std::cos(e) - std::tan(b) * std::sin(e), std::cos(l));
    const auto dec = std::asin(std::sin(b) * std::cos(e) + std::cos(b) * std::sin(e) * std::sin(l));
    const auto h = (280.46061837 + 360.98564736629 * d + lon) * rad - ra;
    return std::sin(phi) * std::sin(dec) + std::cos(phi) * std::cos(dec) * std::cos(h) -
           std::sin(0.125 * rad);
}
} // namespace

QVariantMap skyForDay(QDate date, const QTimeZone &zone, double lat, double lon)
{
    const auto noon = QDateTime(date, QTime(12, 0), zone);
    if (!noon.isValid())
        return {};
    const auto sky = AppearanceSchedule::evaluateLocation(noon, lat, lon);
    QVariantMap result;
    using Solar = AppearanceSchedule::SolarCondition;
    if (sky.solarCondition == Solar::PolarDay)
        result["polarDay"] = true;
    if (sky.solarCondition == Solar::PolarNight)
        result["polarNight"] = true;
    if (sky.sunrise.isValid() && sky.sunrise.date() == date)
        result["sunrise"] = minute(sky.sunrise);
    if (sky.sunset.isValid() && sky.sunset.date() == date)
        result["sunset"] = minute(sky.sunset);
    const auto d = days(noon.toSecsSinceEpoch());
    const auto m = (357.529 + 0.98560028 * d) * rad;
    const auto sun = (280.459 + 0.98564736 * d + 1.915 * std::sin(m) + 0.020 * std::sin(2 * m)) * rad;
    const auto delta = moonLongitude(d) - sun;
    result["illumination"] = qRound(50 * (1 - std::cos(delta)));
    const char *names[] = {"New moon",  "Waxing crescent", "First quarter", "Waxing gibbous",
                           "Full moon", "Waning gibbous",  "Last quarter",  "Waning crescent"};
    const auto phase = (qRound(std::remainder(delta, 2 * std::numbers::pi) / (45 * rad)) + 8) % 8;
    result["moonPhase"] = QCoreApplication::translate("Weather", names[phase]);

    // Walk instants in this local day, including 23 and 25 hour days.
    const auto first = date.startOfDay(zone).toSecsSinceEpoch();
    const auto end = date.endOfDay(zone).toSecsSinceEpoch();
    bool up = aboveHorizon(first, lat * rad, lon) >= 0;
    for (auto start = first; start < end; start += 900) {
        auto lo = start, hi = qMin(start + 900, end);
        if ((aboveHorizon(hi, lat * rad, lon) >= 0) == up)
            continue;
        while (hi - lo > 30) {
            const auto middle = (hi + lo) / 2;
            if ((aboveHorizon(middle, lat * rad, lon) >= 0) == up)
                lo = middle;
            else
                hi = middle;
        }
        result[up ? "moonset" : "moonrise"] = minute(QDateTime::fromSecsSinceEpoch(hi, zone));
        up = !up;
    }
    return result;
}
} // namespace HyprShelld::Weather
