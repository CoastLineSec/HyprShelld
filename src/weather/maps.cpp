#include "maps.h"

#include <QDateTime>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QUrlQuery>
#include <QTimeZone>
#include <QXmlStreamReader>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace HyprShelld::Weather {
namespace {
constexpr int maxMetadata = 512 * 1024;
constexpr int maxImage = 2 * 1024 * 1024;
constexpr int width = 800;
constexpr int height = 480;
const QString radarRoot = QStringLiteral("https://mapservices.weather.noaa.gov/eventdriven/rest/services/radar/radar_base_reflectivity_time/ImageServer/");
const QString geoMet = QStringLiteral("https://geo.weather.gc.ca/geomet");

struct Layer {
    QString name;
    QString style;
};

const QHash<QString, Layer> layers{
    {"temperature", {"GDPS_15km_AirTemp_2m", "TEMPERATURE-LINEAR"}},
    {"wind", {"GDPS_15km_WindSpeed_10m", "WINDSPEEDKMH-LINEAR"}},
    {"precipitation", {"GDPS_15km_Precip-Accum1h", "PRECIPMM-LINEAR"}},
    {"particles", {"RAQDPS.SFC_PM2.5", "PM2.5_0to100ugm3_Dis"}},
};

QUrl endpoint(const QString &base, const QUrlQuery &query)
{
    QUrl url(base);
    url.setQuery(query);
    return url;
}

struct Bounds {
    double south, west, north, east;

    bool valid() const
    {
        return south >= -90 && north <= 90 && north - south >= 1 && west >= -180
            && east <= 180 && east - west >= 1;
    }

    QString radarRegion() const
    {
        const double lat = (north + south) / 2;
        const double lon = (west + east) / 2;
        if (lat >= 18 && lat <= 23 && lon >= -161 && lon <= -154) return "HAWAII";
        if (lat >= 50 && lat <= 72 && lon <= -129) return "ALASKA";
        if (lat >= 13 && lat <= 22 && lon >= -69 && lon <= -62) return "CARIB";
        if (lat >= 11 && lat <= 17 && lon >= 142 && lon <= 147) return "GUAM";
        if (lat >= 23 && lat <= 51 && lon >= -126 && lon <= -65) return "CONUS";
        return {};
    }

    QString bbox(bool radar) const
    {
        const auto coord = [](double n) { return QString::number(n, 'f', 5); };
        // ArcGIS uses longitude first, WMS 1.3.0 with EPSG:4326 uses latitude first.
        return (radar ? QStringList{coord(west), coord(south), coord(east), coord(north)}
                      : QStringList{coord(south), coord(west), coord(north), coord(east)}).join(',');
    }
};

Bounds bounds(const QVariantMap &area)
{
    auto number = [&](const QString &key) {
        bool ok = false;
        const auto value = area.value(key).toDouble(&ok);
        return ok ? value : qQNaN();
    };
    return {number("south"), number("west"), number("north"), number("east")};
}

struct Timeline {
    QList<qint64> frames;
    qint64 issue = 0;
};

Timeline radarTimeline(const QByteArray &data, const QString &region)
{
    Timeline result;
    const auto features = QJsonDocument::fromJson(data).object().value("features").toArray();
    for (const auto &feature : features) {
        const auto row = feature.toObject().value("attributes").toObject();
        if (row.value("idp_subset").toString() == region)
            result.frames.append(row.value("idp_validtime").toInteger() / 1000);
    }
    return result;
}

qint64 timestamp(const QString &iso)
{
    const auto date = QDateTime::fromString(iso, Qt::ISODate);
    return date.isValid() && date.timeSpec() == Qt::UTC ? date.toSecsSinceEpoch() : 0;
}

Timeline modelTimeline(const QByteArray &data, const QString &layer)
{
    Timeline result;
    QXmlStreamReader xml(data);
    bool selected = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isEndElement() && xml.name() == u"Layer")
            selected = false;
        if (!xml.isStartElement()) continue;
        if (xml.name() == u"Name" && xml.readElementText() == layer)
            selected = true;
        if (!selected || xml.name() != u"Dimension") continue;
        const auto name = xml.attributes().value("name").toString();
        if (name == "reference_time")
            result.issue = timestamp(xml.attributes().value("default").toString());
        if (name != "time") continue;
        const auto entries = xml.readElementText().split(',');
        for (const auto &entry : entries) {
            const auto parts = entry.trimmed().split('/');
            if (parts.size() == 1) {
                result.frames.append(timestamp(parts.first()));
            } else if (parts.size() == 3 && (parts[2] == "PT1H" || parts[2] == "PT3H")) {
                const auto begin = timestamp(parts[0]);
                const auto end = timestamp(parts[1]);
                if (!begin || end < begin || end - begin > 14 * 86400) continue;
                for (auto t = begin; t <= end; t += parts[2] == "PT1H" ? 3600 : 10800)
                    result.frames.append(t);
            }
            if (result.frames.size() > 512) return {};
        }
    }
    return xml.hasError() ? Timeline{} : result;
}

QUrl imageUrl(const Layer &layer, const Bounds &area, qint64 frame, qint64 issue)
{
    if (layer.name.isEmpty()) {
        return endpoint(radarRoot + "exportImage", {
            {"f", "image"}, {"bbox", area.bbox(true)}, {"bboxSR", "4326"}, {"imageSR", "4326"},
            {"size", QString::number(width) + "," + QString::number(height)},
            {"format", "png32"}, {"adjustAspectRatio", "false"}, {"time", QString::number(frame * 1000)}});
    }
    const auto iso = [](qint64 t) { return QDateTime::fromSecsSinceEpoch(t, QTimeZone::UTC).toString(Qt::ISODate); };
    QUrlQuery query{{"SERVICE", "WMS"}, {"VERSION", "1.3.0"}, {"REQUEST", "GetMap"},
        {"LAYERS", layer.name}, {"STYLES", layer.style}, {"WIDTH", QString::number(width)},
        {"HEIGHT", QString::number(height)}, {"BBOX", area.bbox(false)}, {"FORMAT", "image/png"},
        {"CRS", "EPSG:4326"}, {"TRANSPARENT", "TRUE"}, {"TIME", iso(frame)}};
    if (issue) query.addQueryItem("DIM_REFERENCE_TIME", iso(issue));
    return endpoint(geoMet, query);
}

QString png(const QByteArray &bytes, bool legend)
{
    if (bytes.size() < 24 || !bytes.startsWith("\211PNG\r\n\032\n")) return {};
    // Inspect IHDR before allocating pixels. Services can also send XML/JSON errors with HTTP 200.
    const auto w = qFromBigEndian<quint32>(bytes.constData() + 16);
    const auto h = qFromBigEndian<quint32>(bytes.constData() + 20);
    if (!w || !h || (legend ? w > 512 || h > 1024 : w != width || h != height))
        return {};
    if (QImage::fromData(bytes, "PNG").isNull())
        return {};
    return "data:image/png;base64," + QString::fromLatin1(bytes.toBase64());
}
} // namespace

MapEngine::MapEngine(QObject *parent) : QObject(parent), network_(new QNetworkAccessManager(this))
{
    wait_.setSingleShot(true);
    connect(&wait_, &QTimer::timeout, this, &MapEngine::advance);
}

MapEngine::MapEngine(QNetworkAccessManager &network) : network_(&network)
{
    wait_.setSingleShot(true);
    connect(&wait_, &QTimer::timeout, this, &MapEngine::advance);
}

MapEngine::~MapEngine() { cancel(); }

void MapEngine::cancel()
{
    wait_.stop();
    if (reply_) {
        auto *old = reply_.data();
        reply_.clear();
        old->abort();
    }
}

void MapEngine::clear()
{
    cancel();
    cache_.clear();
    state_.clear();
    area_.clear();
    emit changed();
}

void MapEngine::fail(const QString &message)
{
    state_["busy"] = false;
    state_["error"] = message;
    emit changed();
}

void MapEngine::request(const QString &layer, const QVariantMap &area, qint64 requestedTime)
{
    cancel();
    if (area != area_ || layer != layer_) state_.clear();
    area_ = area;
    layer_ = layer;
    time_ = requestedTime;
    state_["busy"] = true;
    state_.remove("error");
    emit changed();
    advance();
}

void MapEngine::advance()
{
    const auto area = bounds(area_);
    const bool radar = layer_ == "radar";
    if (!area.valid() || (!radar && !layers.contains(layer_)))
        return fail(tr("This map selection is unavailable."));
    if (radar && area.radarRegion().isEmpty())
        return fail(tr("NOAA radar is available in selected US regions. Move the map or choose a forecast layer."));
    if (layer_ == "particles" && (area.north < 16 || area.south > 81 || area.east < -177 || area.west > -18))
        return fail(tr("This particle forecast covers North America."));

    const auto layer = layers.value(layer_);
    const auto catalog = radar
        ? endpoint(radarRoot + "query", {{"where", "1=1"}, {"outFields", "idp_subset,idp_validtime,idp_validendtime"},
            {"returnGeometry", "false"}, {"f", "json"}})
        : endpoint(geoMet, {{"SERVICE", "WMS"}, {"VERSION", "1.3.0"}, {"REQUEST", "GetCapabilities"}, {"LAYERS", layer.name}});
    const auto metadata = fetch(catalog, maxMetadata, radar ? 180 : 1200);
    if (metadata.isEmpty()) return;
    auto timeline = radar ? radarTimeline(metadata, area.radarRegion()) : modelTimeline(metadata, layer.name);
    const auto now = QDateTime::currentSecsSinceEpoch();
    auto &frames = timeline.frames;
    frames.removeIf([=](qint64 t) {
        return radar ? t < now - 4 * 3600 || t > now + 60 : t < now - 3600 || t > now + 10 * 86400;
    });
    std::sort(frames.begin(), frames.end());
    frames.erase(std::unique(frames.begin(), frames.end()), frames.end());
    if (frames.isEmpty() || (radar && now - frames.last() > 3600)) {
        cache_.remove(catalog);
        return fail(tr("No recent map times are available. Try again later."));
    }
    const auto target = time_ > 0 ? time_ : now;
    const auto frame = *std::min_element(frames.begin(), frames.end(), [target](qint64 a, qint64 b) {
        return std::abs(a - target) < std::abs(b - target);
    });
    QVariantList times;
    for (auto t : frames) times.append(t);
    state_["times"] = times;
    state_["issue"] = timeline.issue;

    if (!radar) {
        const auto legendUrl = endpoint(geoMet, {{"SERVICE", "WMS"}, {"VERSION", "1.3.0"},
            {"REQUEST", "GetLegendGraphic"}, {"LAYER", layer.name}, {"FORMAT", "image/png"},
            {"STYLE", layer.style}, {"SLD_VERSION", "1.1.0"}});
        const auto bytes = fetch(legendUrl, maxMetadata, 3600);
        if (bytes.isEmpty()) return;
        const auto legend = png(bytes, true);
        if (legend.isEmpty()) {
            cache_.remove(legendUrl);
            return fail(tr("The provider did not return a readable map legend."));
        }
        state_["legend"] = legend;
    }
    const auto url = imageUrl(layer, area, frame, timeline.issue);
    const auto bytes = fetch(url, maxImage, 1800);
    if (bytes.isEmpty()) return;
    const auto image = png(bytes, false);
    if (image.isEmpty()) {
        cache_.remove(url);
        return fail(tr("No readable map was returned for this area and time."));
    }
    state_["image"] = image;
    state_["frame"] = frame;
    state_["busy"] = false;
    emit changed();
}

QByteArray MapEngine::fetch(const QUrl &url, int limit, int lifetime)
{
    if (auto *entry = cache_.object(url); entry && !entry->expiry.hasExpired())
        return entry->data;

    // GeoMet requests are interactive and serialized. Never prefetch a grid
    // of tiles or a timeline. Playback loads just the next visible frame.
    if (lastRequest_.isValid() && lastRequest_.elapsed() < 1250) {
        wait_.start(1250 - int(lastRequest_.elapsed()));
        return {};
    }
    lastRequest_.start();
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "HyprShelld/0.1 (https://github.com/CoastLineSec/HyprShelld)");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    auto *reply = network_->get(request);
    reply_ = reply;
    reply->setReadBufferSize(limit + 1);
    connect(reply, &QIODevice::readyRead, reply, [reply, limit] {
        if (reply->bytesAvailable() > limit) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, limit, lifetime, url] {
        reply->deleteLater();
        if (reply_ != reply) return;
        reply_.clear();
        if (reply->error() != QNetworkReply::NoError
            || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200
            || reply->bytesAvailable() < 1 || reply->bytesAvailable() > limit)
            return fail(tr("Map service unavailable. Check your connection and try again."));
        const auto bytes = reply->readAll();
        cache_.insert(url, new Cached{bytes, QDeadlineTimer(lifetime * 1000)}, int(bytes.size()));
        advance();
    });
    return {};
}

} // namespace HyprShelld::Weather
