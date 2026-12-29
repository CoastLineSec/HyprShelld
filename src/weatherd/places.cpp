#include "places.h"

#include "configd/time_zone_resolver.h"

#include <QCryptographicHash>
#include <QFile>
#include <QTimeZone>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
#include <libintl.h>
#include <sys/stat.h>

namespace HyprShelld::Weather {
namespace {

struct Name {
    QString original;
    QString local;
};

struct City {
    QString id;
    QString name;
    QString label;
    QString zone;
    QString localKey;
    QString originalKey;
    double latitude;
    double longitude;
};

bool valid(double latitude, double longitude)
{
    return std::isfinite(latitude) && std::abs(latitude) <= 90
        && std::isfinite(longitude) && std::abs(longitude) <= 180;
}

double rounded(double degrees)
{
    return std::round(degrees * 10000) / 10000;
}

QString position(double latitude, double longitude)
{
    return QString::number(latitude, 'f', 4) + ", " + QString::number(longitude, 'f', 4);
}

QString placeId(const QString &text)
{
    return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256)
                                   .left(10).toHex());
}

QVariantMap makePlace(const QString &id, const QString &name, const QString &label,
                      double latitude, double longitude, QString zone = {})
{
    if (zone.isEmpty() || !QTimeZone::isTimeZoneIdAvailable(zone.toUtf8()))
        zone = resolveTimeZone(latitude, longitude, 0);
    if (zone.isEmpty())
        zone = "UTC";
    return {{"id", id}, {"name", name}, {"label", label}, {"lat", latitude},
            {"lon", longitude}, {"zone", zone}};
}

QVariantMap placeFor(const City &city)
{
    return makePlace(city.id, city.name, city.label, city.latitude, city.longitude, city.zone);
}

QString searchKey(const QString &text)
{
    QString key;
    for (QChar c : text.toCaseFolded().normalized(QString::NormalizationForm_D)) {
        if (c.isLetterOrNumber())
            key += c;
        else if (c.category() != QChar::Mark_NonSpacing && !key.isEmpty() && !key.endsWith(' '))
            key += ' ';
    }
    return key.trimmed();
}

Name readName(QXmlStreamReader &xml)
{
    const auto context = xml.attributes().value(u"msgctxt").toString();
    const auto original = xml.readElementText().simplified();
    const auto key = (context.isEmpty() ? original : context + QChar(4) + original).toUtf8();
    const auto local = dgettext("gweather-locations", key.constData());
    return {original, local == key.constData() ? original : QString::fromUtf8(local)};
}

QString locationLabel(const QString &city, const QString &state, const QString &country)
{
    QStringList names{city};
    if (!state.isEmpty() && state != city)
        names.append(state);
    if (!country.isEmpty() && country != names.last())
        names.append(country);
    return names.join(", ");
}

// Locations.xml stores time zone hints on countries, states or cities.
// Only descend through geographic containers, never weather stations.
void readArea(QXmlStreamReader &xml, QList<City> &cities, const Name &country = {},
              const Name &state = {}, QString zone = {})
{
    const QString area = xml.name().toString();
    Name name;
    QString point;
    while (xml.readNextStartElement()) {
        const auto tag = xml.name();
        if (tag == u"_name" || (tag == u"name" && !xml.attributes().hasAttribute(u"xml:lang"))) {
            name = readName(xml);
        } else if (tag == u"tz-hint") {
            zone = xml.readElementText().trimmed();
        } else if (tag == u"coordinates") {
            point = xml.readElementText().simplified();
        } else if ((area == "gweather" && tag == u"region")
                   || (area == "region" && tag == u"country")) {
            readArea(xml, cities);
        } else if (area == "country" && (tag == u"state" || tag == u"city")) {
            readArea(xml, cities, name, {}, zone);
        } else if (area == "state" && tag == u"city") {
            readArea(xml, cities, country, name, zone);
        } else {
            xml.skipCurrentElement();
        }
    }
    if (area != "city" || name.original.isEmpty() || point.count(' ') != 1)
        return;
    bool latValid = false;
    bool lonValid = false;
    const auto lat = point.section(' ', 0, 0).toDouble(&latValid);
    const auto lon = point.section(' ', 1).toDouble(&lonValid);
    if (!latValid || !lonValid || !valid(lat, lon))
        return;
    const auto original = locationLabel(name.original, state.original, country.original);
    const auto label = locationLabel(name.local, state.local, country.local);
    // Some distinct cities share the same coordinates in the source.
    const auto id = "c-" + placeId(original + "/" + position(lat, lon));
    const auto key = searchKey(label);
    cities.append({id, name.local, label, zone, key, label == original ? key : searchKey(original),
                   rounded(lat), rounded(lon)});
}

constexpr auto catalogPath = "/usr/share/gweather-locations/Locations.xml";

QList<City> readCatalog()
{
    QFile file(catalogPath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024)
        return {};
    QXmlStreamReader xml(&file);
    if (!xml.readNextStartElement() || xml.name() != u"gweather"
        || xml.attributes().value(u"format") != u"1.0")
        return {};
    QList<City> cities;
    readArea(xml, cities);
    return xml.hasError() ? QList<City>{} : cities;
}

const QList<City> &catalog()
{
    // Reload after a package replacement, retaining the last good catalog
    // across missing files and interrupted updates.
    static thread_local QList<City> cities;
    static thread_local struct stat last {};
    struct stat info {};
    if (::stat(catalogPath, &info) == 0 && S_ISREG(info.st_mode)
        && (info.st_dev != last.st_dev || info.st_ino != last.st_ino || info.st_size != last.st_size
            || info.st_ctim.tv_sec != last.st_ctim.tv_sec || info.st_ctim.tv_nsec != last.st_ctim.tv_nsec)) {
        auto updated = readCatalog();
        if (!updated.isEmpty())
            cities.swap(updated);
        last = info;
    }
    return cities;
}

} // namespace

QVariantList searchPlaces(const QString &query)
{
    if (query.size() > 128)
        return {};
    const auto needle = searchKey(query);
    if (needle.size() < 2)
        return {};
    // Put matching city names before matches inside a longer place name.
    QList<const City *> prefixes, fragments;
    for (const auto &city : catalog()) {
        if (city.localKey.startsWith(needle) || city.originalKey.startsWith(needle))
            prefixes.append(&city);
        else if (city.localKey.contains(needle) || city.originalKey.contains(needle))
            fragments.append(&city);
    }
    prefixes.append(fragments);
    QVariantList places;
    for (const auto *city : std::as_const(prefixes)) {
        places.append(placeFor(*city));
        if (places.size() == 12)
            break;
    }
    return places;
}

QVariantMap coordinates(double latitude, double longitude)
{
    if (!valid(latitude, longitude))
        return {};
    latitude = rounded(latitude);
    longitude = rounded(longitude);
    const auto label = position(latitude, longitude);
    return makePlace("p-" + placeId(label), label, label, latitude, longitude);
}

static QVariantMap resolvePlace(const QVariantMap &place, bool saved)
{
    const auto id = place.value("id").toString();
    const auto number = [](const QVariant &n) {
        return n.typeId() == QMetaType::Double || n.typeId() == QMetaType::LongLong
            || n.typeId() == QMetaType::Int;
    };
    if (!number(place.value("lat")) || !number(place.value("lon")))
        return {};
    const auto lat = place.value("lat").toDouble();
    const auto lon = place.value("lon").toDouble();
    if (!valid(lat, lon))
        return {};
    if (id.startsWith("p-")) {
        const auto result = coordinates(lat, lon);
        return result.value("id") == id ? result : QVariantMap{};
    }
    if (!id.startsWith("c-") || id.size() != 22)
        return {};
    for (const auto &city : catalog())
        if (city.id == id && (saved || (city.latitude == lat && city.longitude == lon)))
            return placeFor(city);
    if (!saved || std::ranges::any_of(id.sliced(2), [](QChar c) {
            return !(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f');
        }))
        return {};
    const auto plain = [](const QVariant &value) {
        const auto text = value.toString();
        return value.typeId() == QMetaType::QString && text.size() <= 256 && !text.trimmed().isEmpty()
            && std::ranges::none_of(text, [](QChar c) { return c.category() == QChar::Other_Control; });
    };
    if (!plain(place.value("name")) || !plain(place.value("label")))
        return {};
    return makePlace(id, place.value("name").toString(), place.value("label").toString(),
                     lat, lon, place.value("zone").toString());
}

QVariantMap canonicalPlace(const QVariantMap &place)
{
    return resolvePlace(place, false);
}

QVariantMap savedPlace(const QVariantMap &place)
{
    return resolvePlace(place, true);
}

} // namespace HyprShelld::Weather
