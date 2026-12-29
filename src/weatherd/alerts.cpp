#include "alerts.h"

#include "places.h"
#include "protocol.h"
#include "watch_request.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QTimeZone>
#include <QUrlQuery>

#include <algorithm>
#include <optional>

namespace HyprShelld::Weather {
namespace {
constexpr int maximum = 512 * 1024;
constexpr int maximumCache = 12 * 1024 * 1024;
constexpr int requestSpacing = 30;
constexpr int refreshInterval = 120;

qint64 timestamp(const QJsonValue &value)
{
    const auto date = QDateTime::fromString(value.toString(), Qt::ISODate);
    if (!date.isValid() || date.timeSpec() == Qt::LocalTime)
        return 0;
    return date.toSecsSinceEpoch();
}

int rank(const QVariant &item)
{
    const auto severity = item.toMap().value("severity").toString();
    if (severity == "Extreme") return 4;
    if (severity == "Severe") return 3;
    if (severity == "Moderate") return 2;
    if (severity == "Minor") return 1;
    return 0;
}

// A successful /active snapshot replaces the entire previous list for one
// point. Reject incomplete snapshots rather than interpreting them as empty.
std::optional<QVariantList> activeAlerts(const QByteArray &body, qint64 now)
{
    if (body.size() > maximum)
        return {};
    const auto doc = QJsonDocument::fromJson(body).object();
    const auto features = doc.value("features");
    if (doc.value("type") != "FeatureCollection" || !features.isArray()
        || features.toArray().size() > 128 || doc.value("pagination").toObject().contains("next"))
        return {};

    QSet<QString> withdrawn;
    QMap<QString, QVariantMap> unique;
    for (const auto &feature : features.toArray()) {
        const auto p = feature.toObject().value("properties").toObject();
        const auto status = p.value("status").toString();
        if (status == "Test" || status == "Exercise" || status == "Draft" || status == "System")
            continue;
        const auto type = p.value("messageType").toString();
        const auto id = p.value("id").toString();
        if (status != "Actual" || id.isEmpty() || id.size() > 512
            || (type != "Alert" && type != "Update" && type != "Cancel"))
            return {};

        QStringList previous;
        for (const auto &reference : p.value("references").toArray()) {
            const auto prior = reference.toObject().value("identifier").toString();
            if (prior.isEmpty() || prior.size() > 512 || previous.size() >= 128)
                return {};
            if (prior != id) {
                previous.append(prior);
                withdrawn.insert(prior);
            }
        }
        if (type == "Cancel") {
            withdrawn.insert(id);
            continue;
        }
        auto expires = timestamp(p.value("expires"));
        const auto ends = timestamp(p.value("ends"));
        const auto event = p.value("event").toString().simplified();
        const auto sent = timestamp(p.value("sent"));
        if (!expires || !sent || sent > now + 300 || event.isEmpty() || event.size() > 256)
            return {};
        if (ends)
            expires = qMin(expires, ends);
        if (expires <= now)
            continue;
        const auto onset = timestamp(p.value("onset"));
        const auto effective = timestamp(p.value("effective"));
        unique[id] = {{"id", id}, {"previous", previous}, {"event", event},
                      {"severity", p.value("severity").toString("Unknown")},
                      {"urgency", p.value("urgency").toString()},
                      {"certainty", p.value("certainty").toString()},
                      {"sender", p.value("senderName").toString()},
                      {"area", p.value("areaDesc").toString()},
                      {"headline", p.value("headline").toString()},
                      {"description", p.value("description").toString()},
                      {"instruction", p.value("instruction").toString()},
                      {"onset", onset ? onset : (effective ? effective : sent)},
                      {"sent", sent}, {"expires", expires}, {"ends", ends}};
    }
    QVariantList items;
    for (const auto &[id, item] : std::as_const(unique).asKeyValueRange())
        if (!withdrawn.contains(id))
            items.append(item);
    std::stable_sort(items.begin(), items.end(), [](const QVariant &a, const QVariant &b) {
        if (rank(a) != rank(b))
            return rank(a) > rank(b);
        return a.toMap().value("sent").toLongLong() > b.toMap().value("sent").toLongLong();
    });
    return items;
}

QString marker(const QString &id, const QVariantMap &item)
{
    // CAP updates often change only the identifier, issuance time, or headline.
    // Alert again for a material change in danger, location, timing or advice.
    QVariantMap fields{{"id", id}};
    for (const auto *name : {"event", "severity", "certainty", "urgency", "area", "instruction"})
        fields[name] = item.value(name).toString().simplified();
    fields["until"] = item.value("ends").toLongLong() ? item.value("ends") : item.value("expires");
    return QString::fromLatin1(QCryptographicHash::hash(encode(fields), QCryptographicHash::Sha256).toHex());
}

bool covered(const QVariantMap &place)
{
    if (place.isEmpty()) return false;
    switch (QTimeZone(place.value("zone").toByteArray()).territory()) {
    case QLocale::UnitedStates:
    case QLocale::PuertoRico:
    case QLocale::UnitedStatesVirginIslands:
    case QLocale::Guam:
    case QLocale::NorthernMarianaIslands:
    case QLocale::AmericanSamoa: return true;
    default: return false;
    }
}

QUrl pointUrl(const QVariantMap &place)
{
    QUrl url("https://api.weather.gov/alerts/active");
    QUrlQuery query;
    const auto lat = QString::number(place.value("lat").toDouble(), 'f', 4);
    const auto lon = QString::number(place.value("lon").toDouble(), 'f', 4);
    query.addQueryItem("point", lat + "," + lon);
    url.setQuery(query);
    return url;
}
} // namespace

Alerts::Alerts(QString directory, QNetworkAccessManager &network, QObject *parent)
    : Alerts(std::move(directory), network, shellNotifier(),
             [] { return QDateTime::currentSecsSinceEpoch(); }, parent)
{
}

Alerts::Alerts(QString directory, QNetworkAccessManager &network, Notifier notifier,
               Clock clock, QObject *parent)
    : QObject(parent), path_(directory + "/alerts.json"), network_(network),
      notifier_(std::move(notifier)), now_(std::move(clock))
{
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, &Alerts::tick);
}

Alerts::~Alerts()
{
    cancel();
}

bool Alerts::supports(const QVariantMap &place)
{
    return covered(savedPlace(place));
}

void Alerts::cancel()
{
    if (!reply_) return;
    auto *reply = reply_.data();
    reply_.clear();
    fetching_.clear();
    reply->abort();
}

bool Alerts::clearCache()
{
    cancel();
    ++generation_;
    initialized_ = true;
    timer_.stop();
    pending_.clear();
    for (auto &watch : watches_) {
        // Keep only consent and anonymous deduplication markers until
        // the next successful fetch, even if a notification is in flight.
        const auto place = watch.place;
        const auto notify = watch.notify;
        watch = {};
        watch.place = place;
        watch.notify = notify;
    }
    return removeWatchFile(path_);
}

void Alerts::setWatches(const QVariantList &places, bool enabled)
{
    QMap<QString, Watch> watches;
    for (const auto &value : places) {
        const auto source = value.toMap();
        const auto place = savedPlace(source);
        if (!covered(place)) continue;
        const auto id = place.value("id").toString();
        auto &watch = watches[id];
        watch = watches_.value(id);
        watch.place = place;
        const auto notify = source.value("notify");
        watch.notify = notify.typeId() == QMetaType::Bool && notify.toBool();
        if (!watch.notify) watch.notificationError.clear();
    }
    const bool removed = std::ranges::any_of(watches_.keyBegin(), watches_.keyEnd(),
        [&](const QString &id) { return !watches.contains(id); });
    watches_ = std::move(watches);
    running_ = enabled && !watches_.isEmpty();
    if (!running_ || !watches_.contains(fetching_)) cancel();
    if (!initialized_) {
        initialized_ = true;
        restore(readFile(path_, maximumCache));
    }
    if (watches_.isEmpty()) {
        delivered_.clear();
        clearCache();
    } else {
        if (removed) save();
        tick();
    }
    emit changed();
}

void Alerts::restore(const QVariantMap &cache)
{
    const auto now = now_();
    notBefore_ = qBound(now, cache.value("notBefore").toLongLong(), now + 86400);
    delivered_ = cache.value("delivered").toMap();
    const auto feeds = cache.value("feeds").toMap();
    for (auto [id, watch] : watches_.asKeyValueRange()) {
        const auto feed = feeds.value(id).toMap();
        const auto updated = feed.value("updated").toLongLong();
        watch.next = qBound(now, feed.value("next").toLongLong(), now + 86400);
        if (!updated || updated > now + 300 || updated < now - 86400) continue;
        const auto body = QByteArray::fromBase64(feed.value("body").toByteArray());
        if (const auto items = activeAlerts(body, now)) {
            watch.body = body;
            watch.items = *items;
            watch.updated = updated;
        }
    }
}

void Alerts::save()
{
    QVariantMap feeds;
    for (const auto &[id, watch] : std::as_const(watches_).asKeyValueRange())
        feeds[id] = QVariantMap{{"updated", watch.updated}, {"next", watch.next},
                                {"body", watch.body.toBase64()}};
    if (!saveFile(path_, {{"feeds", feeds}, {"delivered", delivered_}, {"notBefore", notBefore_}}))
        for (auto &watch : watches_)
            watch.error = tr("Weather alerts could not be saved for offline use.");
}

QVariantMap Alerts::snapshot(const QString &id) const
{
    const auto it = watches_.constFind(id);
    if (it == watches_.cend()) return {{"enabled", false}, {"notify", false}};
    const auto &watch = *it;
    QVariantList items;
    const auto now = now_();
    for (const auto &entry : watch.items) {
        auto item = entry.toMap();
        if (item.value("expires").toLongLong() <= now) continue;
        item.remove("previous");
        const auto identifier = item.value("id").toString();
        item["link"] = "https://api.weather.gov/alerts/" + QString::fromLatin1(QUrl::toPercentEncoding(identifier, ":"));
        items.append(item);
    }
    const auto overdue = now - watch.updated > qMax<qint64>(refreshInterval, requestSpacing * watches_.size()) + 30;
    return {{"enabled", true}, {"supported", true}, {"notify", watch.notify},
            {"updated", watch.updated}, {"busy", fetching_ == id},
            {"stale", !running_ || !watch.updated || overdue || !watch.error.isEmpty()},
            {"error", watch.error}, {"notificationError", watch.notificationError}, {"items", items}};
}

void Alerts::tick()
{
    if (watches_.isEmpty()) return;
    const auto now = now_();
    delivered_.removeIf([now](QVariantMap::iterator it) { return it.value().toLongLong() <= now; });
    QString nextId;
    qint64 due = now + 86401;
    qint64 wake = now + 60;
    bool expired = false;
    for (auto [id, watch] : watches_.asKeyValueRange()) {
        expired |= watch.items.removeIf([&](const QVariant &item) {
            const auto expires = item.toMap().value("expires").toLongLong();
            if (expires <= now) return true;
            wake = qMin(wake, expires);
            return false;
        }) > 0;
        if (watch.next < due) {
            due = watch.next;
            nextId = id;
        }
    }
    if (running_ && !reply_ && !nextId.isEmpty()) {
        due = qMax(due, notBefore_);
        if (due <= now) fetch(nextId);
        else wake = qMin(wake, due);
    }
    timer_.start(int(wake - now) * 1000);
    if (expired) emit changed();
}

void Alerts::fetch(const QString &id)
{
    // NWS asks clients to wait at least 30 seconds between requests, even
    // when several locations or displays are in use.
    notBefore_ = now_() + requestSpacing;
    fetching_ = id;
    auto *reply = requestWatch(network_, pointUrl(watches_.value(id).place), maximum, "application/geo+json");
    reply_ = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, id] {
        if (reply_ != reply) return;
        reply_.clear();
        fetching_.clear();
        finish(id, reply);
        save();
        tick();
        emit changed();
    });
    emit changed();
}

void Alerts::finish(const QString &id, QNetworkReply *reply)
{
    auto &watch = watches_[id];
    const auto now = now_();
    const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!reply->error() && status == 200 && reply->isReadable()) {
        const auto body = reply->read(maximum + 1);
        if (const auto items = activeAlerts(body, now)) {
            watch.body = body;
            watch.items = *items;
            watch.updated = now;
            watch.next = qBound(now + refreshInterval, httpDate(reply->rawHeader("Expires")).toSecsSinceEpoch(), now + 86400);
            watch.error.clear();
            watch.failures = 0;
            if (watch.notify) notify(id);
            return;
        }
    }
    watch.error = tr("Alerts unavailable. Check the National Weather Service for current warnings.");
    watch.next = now + (60 << qMin(5, watch.failures++));
    notBefore_ = retryAfter(reply, now, watch.next, notBefore_);
}

void Alerts::notify(const QString &id)
{
    auto &watch = watches_[id];
    watch.notificationError.clear();
    QVariantMap fresh;
    QString event;
    bool urgent = false;
    qint64 lifetime = 15;
    for (const auto &entry : std::as_const(watch.items)) {
        const auto item = entry.toMap();
        const auto key = marker(item.value("id").toString(), item);
        const auto expires = item.value("expires").toLongLong();
        if (delivered_.contains(key) || pending_.contains(key)) continue;
        const auto refs = item.value("previous").toStringList();
        if (std::ranges::any_of(refs, [&](const QString &ref) { return pending_.contains(marker(ref, item)); }))
            continue;
        if (std::ranges::any_of(refs, [&](const QString &ref) { return delivered_.contains(marker(ref, item)); })) {
            delivered_[key] = expires + 86400;
            continue;
        }
        fresh[key] = expires + 86400;
        event = item.value("event").toString();
        urgent |= rank(item) >= 3;
        lifetime = qMin(lifetime, expires - now_());
    }
    if (fresh.isEmpty()) return;

    const auto failed = tr("Weather notifications are unavailable. Read the alerts here.");
    if (!notifier_) {
        watch.notificationError = failed;
        return;
    }
    const auto title = fresh.size() == 1 ? event : tr("%1 new or updated weather alerts").arg(fresh.size());
    const Notice notice{"weather-severe-alert", title, tr("National Weather Service · Open Weather for details."),
                        urgent, int(qMax<qint64>(1, lifetime))};
    for (const auto &key : fresh.keys()) pending_.insert(key);
    notifier_(this, notice, [this, id, fresh, failed, generation = generation_](bool delivered) {
        if (generation_ != generation) return;
        for (const auto &key : fresh.keys()) pending_.remove(key);
        auto watch = watches_.find(id);
        if (watch == watches_.end() || !watch->notify) return;
        if (!delivered) {
            watch->notificationError = failed;
            emit changed();
            return;
        }
        delivered_.insert(fresh);
        save();
    });
}

} // namespace HyprShelld::Weather
