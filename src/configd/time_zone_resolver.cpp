#include "time_zone_resolver.h"

#include <QDataStream>
#include <QFile>
#include <QTimeZone>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace HyprShelld {
namespace {

constexpr int scale = 128;
constexpr int width = 360 * scale;
constexpr int height = 180 * scale;

struct Span {
    quint16 start;
    quint16 end;
    quint16 zone;
};

struct Index {
    QList<QByteArray> names;
    QList<QList<Span>> rows;
};

Index readIndex()
{
    QFile file(QStringLiteral(":/timezones/land.bin"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const auto bytes = qUncompress(file.readAll());
    QDataStream input(bytes);
    quint32 magic;
    quint16 resolution, count;
    input >> magic >> resolution >> count;
    if (magic != 0x545a3031 || resolution != scale || !count)
        return {};
    Index index;
    for (int i = 0; i < count; ++i) {
        QByteArray name;
        input >> name;
        if (name.isEmpty())
            return {};
        index.names.append(name);
    }
    index.rows.resize(height);
    for (auto &row : index.rows) {
        quint16 size;
        input >> size;
        row.reserve(size);
        for (int i = 0; i < size; ++i) {
            Span span{};
            input >> span.start >> span.end >> span.zone;
            if (span.start >= span.end || span.end > width || span.zone >= count
                || (!row.isEmpty() && span.start < row.last().end))
                return {};
            row.append(span);
        }
    }
    if (input.status() != QDataStream::Ok || !input.atEnd())
        return {};
    return index;
}

} // namespace

QString resolveTimeZone(double latitude, double longitude, double accuracyMeters)
{
    if (!std::isfinite(latitude) || !std::isfinite(longitude) || !std::isfinite(accuracyMeters)
        || std::abs(latitude) >= 90 || std::abs(longitude) >= 180
        || accuracyMeters < 0 || accuracyMeters > 20000)
        return {};

    // Enclose the error circle in a rectangle, using the shortest parallel
    // it could reach. Reject polar and date-line crossings conservatively.
    const double deltaLat = accuracyMeters / 110000.0;
    const double poleward = std::abs(latitude) + deltaLat;
    if (poleward >= 90)
        return {};
    const double deltaLon = deltaLat / std::cos(qDegreesToRadians(poleward));
    if (std::abs(longitude) + deltaLon >= 180)
        return {};
    const int west = int((longitude - deltaLon + 180) * scale);
    const int east = int((longitude + deltaLon + 180) * scale);
    const int south = int((latitude - deltaLat + 90) * scale);
    const int north = int((latitude + deltaLat + 90) * scale);
    static const auto index = readIndex();
    if (north >= index.rows.size() || east >= width)
        return {};

    int zone = -1;
    for (int y = south; y <= north; ++y) {
        const auto &row = index.rows.at(y);
        auto it = std::lower_bound(row.cbegin(), row.cend(), west,
                                   [](const Span &span, int x) { return span.end <= x; });
        int x = west;
        while (x <= east) {
            if (it == row.cend() || it->start > x || (zone >= 0 && zone != it->zone))
                return {};
            zone = it->zone;
            x = it->end;
            ++it;
        }
    }
    if (zone < 0)
        return {};
    const auto &id = index.names.at(zone);
    return QTimeZone::isTimeZoneIdAvailable(id) ? QString::fromUtf8(id) : QString{};
}

} // namespace HyprShelld
