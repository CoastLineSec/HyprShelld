#include "alerts.h"

#include "application/session_bus_peer.h"
#include "notificationd/banner_protocol.h"
#include "places.h"
#include "protocol.h"
#include "storage.h"

#include <QCryptographicHash>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkReply>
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
    : Alerts(std::move(directory), network, QDBusConnection::sessionBus(),
             [](const QDBusConnection &bus, const QString &owner) {
                 return isSessionBusPeer(bus, owner, "hyprshelld-notificationd.service",
                                         WEATHER_NOTIFICATIOND_EXECUTABLE);
             }, [] { return QDateTime::currentSecsSinceEpoch(); }, parent)
{
}

Alerts::Alerts(QString directory, QNetworkAccessManager &network, QDBusConnection bus,
               PeerCheck trusted, Clock clock, QObject *parent)
    : QObject(parent), path_(directory + "/alerts.json"), network_(network), bus_(std::move(bus)),
      trusted_(std::move(trusted)), now_(std::move(clock))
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
    return covered(canonicalPlace(place));
}

void Alerts::cancel()
{
    if (!reply_) return;
    auto *reply = reply_.data();
    reply_.clear();
    fetching_.clear();
    reply->abort();
}

void Alerts::setWatches(const QVariantList &places, bool enabled)
{
    QMap<QString, Watch> watches;
    for (const auto &value : places) {
        const auto source = value.toMap();
        const auto place = canonicalPlace(source);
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
        timer_.stop();
        delivered_.clear();
        if (!QFileInfo(QFileInfo(path_).absolutePath()).isSymLink())
            QFile::remove(path_);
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
    QNetworkRequest request(pointUrl(watches_.value(id).place));
    request.setHeader(QNetworkRequest::UserAgentHeader, "HyprShelld/0.1 (https://github.com/CoastLineSec/HyprShelld)");
    request.setRawHeader("Accept", "application/geo+json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    // NWS asks clients to wait at least 30 seconds between requests, even
    // when several locations or displays are in use.
    notBefore_ = now_() + requestSpacing;
    fetching_ = id;
    auto *reply = network_.get(request);
    reply_ = reply;
    reply->setReadBufferSize(maximum + 1);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > maximum) reply->abort();
    });
    QTimer::singleShot(25000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, id] {
        reply->deleteLater();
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
    const auto retry = reply->rawHeader("Retry-After");
    if (status == 429 || !retry.isEmpty()) {
        const auto until = qMax(now + retry.toInt(), httpDate(retry).toSecsSinceEpoch());
        notBefore_ = qBound(qMax(notBefore_, watch.next), until, now + 86400);
    }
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
    const auto owner = bus_.interface() ? bus_.interface()->serviceOwner(BannerProtocol::shellServer).value() : QString{};
    if (owner.isEmpty() || !trusted_ || !trusted_(bus_, owner)) {
        watch.notificationError = failed;
        return;
    }
    // Only the managed notification service enforces Hyprlock's preview
    // preference. Keep private place names, instructions and coordinates out.
    auto call = QDBusMessage::createMethodCall(owner, "/org/freedesktop/Notifications", BannerProtocol::server, "Notify");
    call.setAutoStartService(false);
    const auto title = fresh.size() == 1 ? event : tr("%1 new or updated weather alerts").arg(fresh.size());
    const QVariantMap hints{{"transient", true}, {"urgency", QVariant::fromValue(quint8(urgent ? 2 : 1))}};
    call << tr("Weather") << quint32(0) << QString("weather-severe-alert") << title
         << tr("National Weather Service · Open Weather for details.") << QStringList{} << hints
         << int(qMax<qint64>(1, lifetime) * 1000);
    for (const auto &key : fresh.keys()) pending_.insert(key);
    auto *pending = new QDBusPendingCallWatcher(bus_.asyncCall(call, 5000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending, id, fresh, failed] {
        const QDBusPendingReply<quint32> reply = *pending;
        pending->deleteLater();
        for (const auto &key : fresh.keys()) pending_.remove(key);
        auto watch = watches_.find(id);
        if (watch == watches_.end() || !watch->notify) return;
        if (reply.isError() || !reply.value()) {
            watch->notificationError = failed;
            emit changed();
            return;
        }
        delivered_.insert(fresh);
        save();
    });
}

} // namespace HyprShelld::Weather
