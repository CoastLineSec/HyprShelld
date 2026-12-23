#include "world.h"

#include "configd/appearance_schedule.h"
#include "qml/HyprShelld/Client/time_zone_catalog.h"
#include "weatherd/places.h"
#include "weatherd/storage.h"

#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>
#include <QTimeZone>

namespace HyprShelld::Clock {
namespace {

constexpr int maxCities = 24;

QString worldFile()
{
    const auto state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    return state.isEmpty() ? QString{} : state + "/hyprshelld/clock/world.json";
}

const TimeZoneCatalog &catalog()
{
    static const TimeZoneCatalog zones = [] {
        QStringList ids{"UTC"};
        for (const auto &id : QTimeZone::availableTimeZoneIds())
            if (id.contains('/') && !id.startsWith("Etc/"))
                ids.append(QString::fromLatin1(id));
        return TimeZoneCatalog(ids, QLocale());
    }();
    return zones;
}

QVariantMap zonePlace(const QString &id)
{
    if (!catalog().contains(id))
        return {};
    const auto row = catalog().preview(id, QDateTime::currentDateTimeUtc());
    const auto name = row.value("city").toString();
    QVariantMap result{{"id", "zone:" + id}, {"label", id}, {"zone", id}, {"name", name}};
    if (row.value("hasCoordinates").toBool()) {
        result["lat"] = row.value("latitude");
        result["lon"] = row.value("longitude");
    }
    return result;
}

QVariantMap canonical(const QVariantMap &place)
{
    const auto id = place.value("id").toString();
    if (id.startsWith("zone:"))
        return zonePlace(id.mid(5));
    return id.startsWith("c-") ? Weather::canonicalPlace(place) : QVariantMap{};
}

} // namespace

WorldClock::WorldClock(QObject *parent) : WorldClock(worldFile(), parent) {}

WorldClock::WorldClock(QString file, QObject *parent) : QObject(parent), file_(std::move(file))
{
    if (file_.isEmpty() || !QFileInfo::exists(file_))
        return;
    const auto data = Weather::readFile(file_, 65536);
    const auto rows = data.value("cities").toList();
    if (data.value("version").toInt() != 1 || data.value("cities").typeId() != QMetaType::QVariantList
        || data.value("analog").typeId() != QMetaType::Bool || data.value("weather").typeId() != QMetaType::Bool
        || rows.size() > maxCities) {
        readOnly_ = true;
        error_ = tr("World Clock preferences could not be read. Changes are disabled to protect your saved clocks.");
        return;
    }
    QSet<QString> ids;
    for (const auto &item : rows) {
        const auto place = canonical(item.toMap());
        const auto id = place.value("id").toString();
        if (place.isEmpty() || ids.contains(id)) {
            readOnly_ = true;
            error_ = tr("Some saved clocks could not be loaded. Check the offline city catalog and reopen Clock to make changes.");
            continue;
        }
        ids.insert(id);
        cities_.append(place);
    }
    analog_ = data.value("analog").toBool();
    weather_ = data.value("weather").toBool() && !cities_.isEmpty();
}

QVariantList WorldClock::search(const QString &query) const
{
    const auto text = query.trimmed();
    if (text.isEmpty()) {
        QVariantList suggestions;
        for (const auto *id : {"America/New_York", "Europe/London", "Asia/Tokyo", "Australia/Sydney", "UTC"}) {
            auto city = zonePlace(id);
            if (city.isEmpty())
                continue;
            const auto name = city.value("name").toString();
            const auto places = Weather::searchPlaces(name);
            for (const auto &place : places) {
                const auto row = place.toMap();
                if (row.value("zone") == id && row.value("name") == name) {
                    city = row;
                    break;
                }
            }
            suggestions.append(city);
        }
        return suggestions;
    }
    if (text.size() < 2 || text.size() > 128)
        return {};
    auto results = Weather::searchPlaces(text);
    const auto matches = catalog().search(text, QDateTime::currentDateTimeUtc());
    for (const auto &item : matches) {
        const auto zone = item.toMap().value("id").toString();
        if (zone.compare(text, Qt::CaseInsensitive) == 0)
            results.prepend(zonePlace(zone));
        else if (results.size() < 12)
            results.append(zonePlace(zone));
    }
    return results.mid(0, 12);
}

QVariantMap WorldClock::reading(int index, const QDateTime &now) const
{
    if (index < 0 || index >= cities_.size() || !now.isValid())
        return {};
    const auto item = cities_.at(index).toMap();
    const QTimeZone zone(item.value("zone").toByteArray());
    const auto there = now.toTimeZone(zone);
    if (!there.isValid())
        return {};
    const int minutes = there.time().hour() * 60 + there.time().minute();
    QVariantMap result{{"minutes", minutes}, {"date", there.date().toString(Qt::ISODate)},
                       {"days", now.date().daysTo(there.date())},
                       {"offset", (there.offsetFromUtc() - now.offsetFromUtc()) / 60},
                       {"abbreviation", there.timeZoneAbbreviation()}};
    if (item.contains("lat") && item.contains("lon")) {
        const auto sun = AppearanceSchedule::evaluateLocation(there, item.value("lat").toDouble(),
                                                             item.value("lon").toDouble());
        if (sun.valid)
            result.insert("day", !sun.isDark);
    }
    return result;
}

bool WorldClock::fail(const QString &message)
{
    if (!readOnly_)
        error_ = message;
    emit changed();
    return false;
}

bool WorldClock::save(const QVariantList &cities, bool analog, bool weather)
{
    // A partial list is useful for viewing, but cannot replace the original.
    if (readOnly_)
        return false;
    const bool show = weather && !cities.isEmpty();
    if (file_.isEmpty() || !Weather::saveFile(file_, {{"version", 1}, {"cities", cities},
                                                     {"analog", analog}, {"weather", show}}))
        return fail(tr("Could not save your World Clock changes."));
    cities_ = cities;
    weather_ = show;
    analog_ = analog;
    error_.clear();
    emit changed();
    return true;
}

bool WorldClock::add(const QVariantMap &place)
{
    if (cities_.size() >= maxCities)
        return fail(tr("Remove a clock before adding another."));
    const auto value = canonical(place);
    if (value.isEmpty())
        return fail(tr("Choose a city or time zone from the list."));
    for (const auto &entry : std::as_const(cities_))
        if (entry.toMap().value("id") == value.value("id"))
            return fail(tr("This clock is already on your list."));
    auto next = cities_;
    next.append(value);
    return save(next, analog_, weather_);
}

bool WorldClock::remove(int index)
{
    if (index < 0 || index >= cities_.size())
        return false;
    auto next = cities_;
    next.removeAt(index);
    return save(next, analog_, weather_);
}

bool WorldClock::move(int index, int delta)
{
    if (index < 0 || index >= cities_.size() || (delta != -1 && delta != 1)
        || index + delta < 0 || index + delta >= cities_.size())
        return false;
    auto next = cities_;
    next.move(index, index + delta);
    return save(next, analog_, weather_);
}

bool WorldClock::setAnalog(bool enabled) { return save(cities_, enabled, weather_); }
bool WorldClock::setWeather(bool enabled) { return save(cities_, analog_, enabled); }

} // namespace HyprShelld::Clock
