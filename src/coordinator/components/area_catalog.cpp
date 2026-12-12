#include "area_catalog.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace HyprShelld {
namespace {

constexpr double radians = std::numbers::pi / 180.0;
constexpr double earthRadiusMetres = 6371000.0;
constexpr double maximumAreaRadiusMetres = 50000.0;

bool validPosition(double latitude, double longitude)
{
    return std::isfinite(latitude) && std::abs(latitude) <= 90
        && std::isfinite(longitude) && std::abs(longitude) <= 180;
}

bool validCityName(const QString &name)
{
    return !name.isEmpty() && name.size() <= 100 && name == name.trimmed()
        && std::all_of(name.cbegin(), name.cend(), [](QChar ch) {
               return ch.isPrint() && ch.category() != QChar::Separator_Line
                   && ch.category() != QChar::Separator_Paragraph;
           });
}

const AreaCatalog &systemCatalog()
{
    // Read only the distribution's city list. A plugin or user data directory
    // must never be able to substitute addresses or scripts for area labels.
    const QString path = QStringLiteral("/usr/share/gweather-locations/Locations.xml");
    const QFileInfo info(path);
    static AreaCatalog catalog;
    static QDateTime loadedTime;
    static qint64 loadedSize = -1;
    const auto mtime = info.lastModified();
    const auto size = info.size();
    if (mtime != loadedTime || size != loadedSize) {
        QFile file(path);
        catalog = size > 0 && size <= 8 * 1024 * 1024 && file.open(QIODevice::ReadOnly)
            ? AreaCatalog::read(file) : AreaCatalog{};
        loadedTime = mtime;
        loadedSize = size;
    }
    return catalog;
}

} // namespace

AreaCatalog AreaCatalog::read(QIODevice &source)
{
    AreaCatalog catalog;
    QXmlStreamReader xml(&source);
    if (!xml.readNextStartElement() || xml.name() != u"gweather"
        || xml.attributes().value(u"format") != u"1.0")
        return {};

    // Cities, regions and weather stations are distinct in Locations.xml.
    // Descend only through its geographic containers and consume city records.
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement)
            continue;
        if (xml.name() == u"region" || xml.name() == u"country" || xml.name() == u"state")
            continue;
        if (xml.name() != u"city") {
            xml.skipCurrentElement();
            continue;
        }
        QString name;
        QString coordinates;
        while (xml.readNextStartElement()) {
            if ((xml.name() == u"_name" || xml.name() == u"name")
                && !xml.attributes().hasAttribute(u"xml:lang") && name.isEmpty())
                name = xml.readElementText();
            else if (xml.name() == u"coordinates")
                coordinates = xml.readElementText();
            else
                xml.skipCurrentElement();
        }
        const auto parts = coordinates.simplified().split(u' ');
        if (parts.size() != 2 || !validCityName(name))
            continue;
        bool latOk = false;
        bool lonOk = false;
        const double lat = parts[0].toDouble(&latOk);
        const double lon = parts[1].toDouble(&lonOk);
        if (latOk && lonOk && validPosition(lat, lon))
            catalog.cities_.append({std::move(name), lat * radians, lon * radians});
    }
    return xml.hasError() ? AreaCatalog{} : catalog;
}

QString AreaCatalog::labelFor(double latitude, double longitude, double accuracyMetres) const
{
    if (!validPosition(latitude, longitude) || !std::isfinite(accuracyMetres)
        || accuracyMetres < 0 || accuracyMetres >= maximumAreaRadiusMetres)
        return {};

    // Discard sub-grid precision before choosing a name, even if a portal
    // supplies an exact fix in response to the city-accuracy request.
    const double lat = std::round(latitude * 10.0) / 10.0 * radians;
    const double lon = std::round(longitude * 10.0) / 10.0 * radians;
    const double sinLat = std::sin(lat);
    const double cosLat = std::cos(lat);
    const City *closest = nullptr;
    double best = -2.0;
    for (const auto &city : cities_) {
        const double score = sinLat * std::sin(city.latitude)
            + cosLat * std::cos(city.latitude) * std::cos(lon - city.longitude);
        if (score > best) {
            best = score;
            closest = &city;
        }
    }
    if (!closest)
        return {};
    const double distance = earthRadiusMetres * std::acos(std::clamp(best, -1.0, 1.0));
    if (distance + accuracyMetres > maximumAreaRadiusMetres)
        return {};
    return QCoreApplication::translate("AreaCatalog", "%1 area").arg(closest->name);
}

bool hasOfflineAreaCatalog()
{
    return !systemCatalog().isEmpty();
}

QString approximateAreaLabel(double latitude, double longitude, double accuracyMetres)
{
    return systemCatalog().labelFor(latitude, longitude, accuracyMetres);
}

} // namespace HyprShelld
