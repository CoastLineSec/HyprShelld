#include "time_zone_catalog.h"

#include "configd/time_zone_resolver.h"

#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace HyprShelld {
namespace {
QString tr(const char *text)
{
    return QCoreApplication::translate("SystemTimeZone", text);
}

QString offsetText(int seconds)
{
    const int minutes = std::abs(seconds) / 60;
    return QStringLiteral("UTC%1%2:%3").arg(seconds < 0 ? u'-' : u'+')
        .arg(minutes / 60, 2, 10, u'0').arg(minutes % 60, 2, 10, u'0');
}

struct Location {
    QString country;
    double latitude;
    double longitude;
};

// ISO 6709 in zone.tab is signed DDMM[SS] followed by signed DDDMM[SS].
double angle(QStringView value, int digits)
{
    const auto degrees = value.mid(1, digits).toInt();
    const auto minutes = value.mid(1 + digits, 2).toInt();
    const auto seconds = value.mid(3 + digits).toInt();
    if (minutes >= 60 || seconds >= 60)
        return 999;
    return (value.startsWith(u'-') ? -1 : 1) * (degrees + minutes / 60.0 + seconds / 3600.0);
}

QHash<QString, Location> locations()
{
    QFile table(QStringLiteral("/usr/share/zoneinfo/zone.tab"));
    if (!table.open(QIODevice::ReadOnly)) {
        table.setFileName(QStringLiteral("/usr/share/zoneinfo/zone1970.tab"));
        if (!table.open(QIODevice::ReadOnly))
            return {};
    }
    static const QRegularExpression position(QStringLiteral("^([+-][0-9]{4}(?:[0-9]{2})?)([+-][0-9]{5}(?:[0-9]{2})?)$"));
    QHash<QString, Location> result;
    while (!table.atEnd()) {
        const auto line = table.readLine(4096);
        if (line.startsWith('#')) continue;
        const auto fields = QString::fromUtf8(line).trimmed().split(u'\t');
        if (fields.size() < 3) continue;
        const auto match = position.match(fields.at(1));
        if (!match.hasMatch()) continue;
        const double lat = angle(match.capturedView(1), 2);
        const double lon = angle(match.capturedView(2), 3);
        if (std::abs(lat) > 90 || std::abs(lon) > 180) continue;
        const auto country = QLocale::codeToTerritory(fields.first().section(u',', 0, 0));
        result.insert(fields.at(2), {QLocale::territoryToString(country), lat, lon});
    }
    // Some distributions ship aliases as hard links instead of symlinks.
    QFile links(QStringLiteral("/usr/share/zoneinfo/tzdata.zi"));
    if (links.open(QIODevice::ReadOnly)) {
        while (!links.atEnd()) {
            const auto line = links.readLine(4096);
            if (!line.startsWith("L ")) continue;
            const auto fields = QString::fromUtf8(line).simplified().split(u' ');
            if (fields.size() == 3 && result.contains(fields.at(1)) && !result.contains(fields.at(2)))
                result.insert(fields.at(2), result.value(fields.at(1)));
        }
    }
    return result;
}

QString normalized(QString text)
{
    text = text.replace(u'_', u' ').normalized(QString::NormalizationForm_D).toCaseFolded();
    text.removeIf([](QChar c) { return c.category() == QChar::Mark_NonSpacing; });
    return text.simplified();
}

QVariantMap basicFields(const QString &id, const QTimeZone &zone, const QLocale &locale)
{
    QString city = id.section(u'/', -1).replace(u'_', u' ');
    auto name = zone.displayName(QTimeZone::GenericTime, QTimeZone::LongName, locale);
    if (name.isEmpty()) name = id;
    const auto country = zone.territory() == QLocale::AnyTerritory ? QString{} : QLocale::territoryToString(zone.territory());
    return {{QStringLiteral("id"), id}, {QStringLiteral("city"), city}, {QStringLiteral("country"), country},
            {QStringLiteral("name"), name}, {QStringLiteral("hasCoordinates"), false}};
}
} // namespace

TimeZoneCatalog::TimeZoneCatalog(const QStringList &ids, const QLocale &locale)
    : locale_(locale)
{
    const auto coordinates = locations();
    static const QRegularExpression safeId(QStringLiteral("^[a-zA-Z0-9_+-]+(?:/[a-zA-Z0-9_+-]+)*$"));
    for (const auto &id : ids) {
        if (id.size() > 255 || !safeId.match(id).hasMatch() || index_.contains(id)) continue;
        QTimeZone zone(id.toLatin1());
        if (!zone.isValid()) continue;
        auto fields = basicFields(id, zone, locale);
        const auto point = coordinates.constFind(id);
        if (point != coordinates.cend()) {
            fields.insert(QStringLiteral("country"), point->country);
            fields.insert(QStringLiteral("latitude"), point->latitude);
            fields.insert(QStringLiteral("longitude"), point->longitude);
            fields.insert(QStringLiteral("hasCoordinates"), true);
        }
        const auto text = normalized(id + u' ' + fields.value("country").toString() + u' ' + fields.value("name").toString());
        index_.insert(id, rows_.size());
        rows_.append({zone, fields, text});
    }
    std::sort(rows_.begin(), rows_.end(), [](const Entry &a, const Entry &b) {
        return a.fields.value("city").toString() < b.fields.value("city").toString();
    });
    for (qsizetype i = 0; i < rows_.size(); ++i)
        index_.insert(rows_.at(i).fields.value("id").toString(), i);
}

bool TimeZoneCatalog::contains(const QString &id) const
{
    return index_.contains(id);
}

QVariantMap TimeZoneCatalog::Entry::describe(const QDateTime &now) const
{
    auto result = fields;
    result.insert(QStringLiteral("offset"), offsetText(zone.offsetFromUtc(now)));
    return result;
}

QVariantList TimeZoneCatalog::search(const QString &text, const QDateTime &now) const
{
    const auto query = normalized(text.left(256));
    QVariantList matches;
    for (const auto &row : rows_) {
        if (query.isEmpty() || row.searchText.contains(query) || offsetText(row.zone.offsetFromUtc(now)).contains(query, Qt::CaseInsensitive))
            matches.append(row.describe(now));
    }
    return matches;
}

QVariantMap TimeZoneCatalog::preview(const QString &id, const QDateTime &now) const
{
    if (id.isEmpty() || id.size() > 255 || id.contains(QStringLiteral("..")) || id.startsWith(u'/'))
        return {};
    const auto index = index_.constFind(id);
    const QTimeZone zone = index == index_.cend() ? QTimeZone(id.toLatin1()) : rows_.at(index.value()).zone;
    if (!zone.isValid()) return {};
    auto fields = index == index_.cend() ? basicFields(id, zone, locale_) : rows_.at(index.value()).fields;
    const auto local = now.toTimeZone(zone);
    fields.insert(QStringLiteral("offset"), offsetText(zone.offsetFromUtc(now)));
    fields.insert(QStringLiteral("date"), locale_.toString(local.date(), QLocale::LongFormat));
    fields.insert(QStringLiteral("minuteOfDay"), local.time().hour() * 60 + local.time().minute());
    const auto next = zone.nextTransition(now);
    const bool seasonal = next.atUtc.isValid() && next.atUtc <= now.addYears(1)
        && next.daylightTimeOffset != zone.daylightTimeOffset(now);
    fields.insert(QStringLiteral("season"), zone.isDaylightTime(now) ? tr("Daylight saving is active")
        : seasonal ? tr("Standard time") : tr("No seasonal changes"));
    QString change;
    if (next.atUtc.isValid() && next.atUtc <= now.addYears(1) && next.offsetFromUtc != zone.offsetFromUtc(now))
        change = tr("Changes to %1 on %2").arg(offsetText(next.offsetFromUtc),
            locale_.toString(next.atUtc.toTimeZone(zone).date(), QLocale::ShortFormat));
    fields.insert(QStringLiteral("nextChange"), change);
    return fields;
}

QVariantMap TimeZoneCatalog::zoneAt(double latitude, double longitude) const
{
    if (rows_.isEmpty() || !std::isfinite(latitude) || !std::isfinite(longitude)
        || std::abs(latitude) > 90 || std::abs(longitude) > 180)
        return {};
    const auto exact = resolveTimeZone(latitude, longitude, 1.0);
    if (contains(exact))
        return {{"id", exact}, {"approximate", false}};

    // Only an explicit map click can suggest the closest representative city.
    // The largest spherical dot product is the shortest great-circle distance.
    constexpr double radians = std::numbers::pi / 180.0;
    double best = -2;
    QString result;
    for (const auto &row : rows_) {
        if (!row.fields.value("hasCoordinates").toBool()) continue;
        const double lat = row.fields.value("latitude").toDouble() * radians;
        const double delta = (row.fields.value("longitude").toDouble() - longitude) * radians;
        const double score = std::sin(latitude * radians) * std::sin(lat)
            + std::cos(latitude * radians) * std::cos(lat) * std::cos(delta);
        if (score > best) {
            best = score;
            result = row.fields.value("id").toString();
        }
    }
    return result.isEmpty() ? QVariantMap{} : QVariantMap{{"id", result}, {"approximate", true}};
}

} // namespace HyprShelld
