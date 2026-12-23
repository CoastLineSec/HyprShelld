#include "weather_client.h"
#include "application/session_bus_peer.h"
#include "configd/geoclue_client.h"
#include "weatherd/places.h"
#include "weatherd/protocol.h"
#include <cmath>

#include <QDBusConnectionInterface>
#include <QDesktopServices>
#include <QJsonObject>
#include <QProcess>
#include <QUrl>
#include <QtConcurrentRun>

namespace HyprShelld
{
namespace
{
QVariantMap invoke(const QVariantMap &op)
{
    const auto bus = QDBusConnection::sessionBus();
    auto *registry = bus.interface();
    if (!registry)
        return {};
    QString owner = registry->serviceOwner(Weather::busName).value();
    if (owner.isEmpty()) {
        const auto action = op.value("action").toString();
        if (action == "leave" || action == "cached" || !registry->startService(Weather::busName).isValid())
            return {};
        owner = registry->serviceOwner(Weather::busName).value();
    }
    if (!isSessionBusPeer(bus, owner, "hyprshelld-weatherd.service",
                          WEATHER_INSTALL_DIR "/hyprshelld-weatherd"))
        return {};
    auto call = QDBusMessage::createMethodCall(owner, Weather::busPath, Weather::busName, "Request");
    call << Weather::encode(op);
    const QDBusReply<QByteArray> reply = bus.call(call, QDBus::Block, 7000);
    if (!reply.isValid() || reply.value().size() > 3 * 1024 * 1024)
        return {};
    return QJsonDocument::fromJson(reply.value()).object().toVariantMap();
}
} // namespace

WeatherClient::WeatherClient(QObject *parent)
    : QObject(parent),
      watcher_(Weather::busName, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange)
{
    resume_.setSingleShot(true);
    connect(&resume_, &QTimer::timeout, this, &WeatherClient::dispatch);
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, &WeatherClient::read);
    connect(&worker_, &QFutureWatcher<QVariantMap>::finished, this, &WeatherClient::finished);
    // Unselected cities have no active feed to announce interval changes.
    // Recheck their saved data only while the clock displays it.
    cacheTimer_.setInterval(60000);
    connect(&cacheTimer_, &QTimer::timeout, this, &WeatherClient::readCached);
    connect(&cacheWorker_, &QFutureWatcher<QVariantMap>::finished, this, [this] {
        cachePending_ = false;
        if (cacheAgain_)
            readCached();
        else if (cacheSubscribers_)
            setCached(cacheWorker_.result());
    });
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &previous, const QString &owner) {
                if (cacheSubscribers_) {
                    setCached({});
                    readCached();
                }
                if (!previous.isEmpty())
                    ++generation_;
                if (!subscribers_)
                    return;
                available_ = false;
                busy_ = false;
                if (owner.isEmpty()) {
                    state_.clear();
                    retry_.start(2500);
                    emit changed();
                } else
                    read();
            });
    QDBusConnection::sessionBus().connect(Weather::busName, Weather::busPath, Weather::busName, "Changed",
                                          this, SLOT(read()));
}

void WeatherClient::subscribe()
{
    if (++subscribers_ == 1)
        read();
}

void WeatherClient::unsubscribe()
{
    if (subscribers_ && --subscribers_ == 0) {
        ++generation_;
        resume_.stop();
        authorityRetries_ = 0;
        while (requests_.size() > (pending_ ? 1 : 0))
            requests_.removeLast();
        retry_.stop();
        reading_ = available_ = busy_ = false;
        state_.clear();
        error_.clear();
        emit changed();
        send({{"action", "leave"}});
    }
}

void WeatherClient::read()
{
    readCached();
    if (!subscribers_)
        return;
    reading_ = true;
    dispatch();
}

void WeatherClient::subscribeCached()
{
    if (++cacheSubscribers_ == 1)
        readCached();
}

void WeatherClient::unsubscribeCached()
{
    if (cacheSubscribers_ && --cacheSubscribers_ == 0)
        setCached({});
}

void WeatherClient::readCached()
{
    if (!cacheSubscribers_)
        return;
    cacheAgain_ = cachePending_;
    if (cachePending_)
        return;
    cachePending_ = true;
    cacheWorker_.setFuture(QtConcurrent::run(invoke, QVariantMap{{"action", "cached"}}));
}

void WeatherClient::setCached(const QVariantMap &data)
{
    if (cached_ == data)
        return;
    cached_ = data;
    if (cached_.isEmpty())
        cacheTimer_.stop();
    else
        cacheTimer_.start();
    emit cachedChanged();
}

void WeatherClient::send(const QVariantMap &op)
{
    requests_.enqueue(op);
    dispatch();
}

void WeatherClient::dispatch()
{
    if (pending_ || resume_.isActive())
        return;
    if (requests_.isEmpty()) {
        if (!reading_)
            return;
        requests_.enqueue({{"action", "read"}, {"pins", pins_.keys()}});
        reading_ = false;
    }
    pending_ = true;
    sentGeneration_ = generation_;
    worker_.setFuture(QtConcurrent::run(invoke, requests_.head()));
}

void WeatherClient::finished()
{
    const auto op = requests_.head().value("action").toString();
    const auto result = worker_.result();
    pending_ = false;
    const bool current = sentGeneration_ == generation_;
    // Only the explicit pre-execution refusal can safely be retried. A
    // timeout or a lost owner may have already applied the operation.
    if (current && subscribers_ && result.value("retry").toBool() && op != "leave" && op != "read" &&
        authorityRetries_ < 5) {
        resume_.start(200 << authorityRetries_++);
        return;
    }
    requests_.dequeue();
    authorityRetries_ = 0;
    if (!current && op == "configure" && subscribers_)
        emit configurationFinished(false);
    if (current && op != "leave" && subscribers_) {
        const bool ok = result.value("ok").toBool();
        const bool config = op != "read" && op != "refresh";
        if (!ok) {
            if (result.isEmpty() || result.value("retry").toBool() || !config) {
                available_ = false;
                busy_ = false;
                state_.clear();
                if (result.isEmpty() || result.value("retry").toBool())
                    retry_.start(result.isEmpty() ? 30000 : 1500);
            }
            error_ = result.value("error", tr("Weather service unavailable.")).toString();
        } else {
            retry_.stop();
            state_ = result.value("state").toMap();
            error_ = result.value("error").toString();
            busy_ = result.value("busy").toBool();
            available_ = true;
        }
        emit changed();
        if (op == "configure")
            emit configurationFinished(ok);
    }
    dispatch();
}

QVariantList WeatherClient::search(const QString &query) const { return Weather::searchPlaces(query); }
QVariantMap WeatherClient::place(double lat, double lon) const { return Weather::coordinates(lat, lon); }
void WeatherClient::refresh()
{
    if (!busy_)
        send({{"action", "refresh"}});
}
void WeatherClient::setPaused(bool paused) { send({{"action", "pause"}, {"paused", paused}}); }
void WeatherClient::forget() { send({{"action", "forget"}}); }
void WeatherClient::configure(const QVariantMap &place, const QString &provider, const QString &units)
{
    send({{"action", "configure"}, {"place", place}, {"provider", provider}, {"units", units}});
}
void WeatherClient::removePlace(const QString &id) { send({{"action", "remove"}, {"id", id}}); }
void WeatherClient::movePlace(const QString &id, int offset)
{
    send({{"action", "move"}, {"id", id}, {"offset", offset}});
}
void WeatherClient::explore(const QString &kind)
{
    send({{"action", "explore"}, {"id", state_.value("place").toMap().value("id")}, {"kind", kind}});
}
void WeatherClient::watchOutlook(bool enabled, bool notify)
{
    send({{"action", "outlook"},
          {"id", state_.value("place").toMap().value("id")},
          {"enabled", enabled},
          {"notify", notify}});
}
void WeatherClient::watchAlerts(bool enabled, bool notify)
{
    send({{"action", "alerts"},
          {"id", state_.value("place").toMap().value("id")},
          {"enabled", enabled},
          {"notify", notify}});
}
void WeatherClient::clearCache() { send({{"action", "clearCache"}}); }
void WeatherClient::selectPlace(const QString &id) { send({{"action", "select"}, {"id", id}}); }
void WeatherClient::pin(const QString &id)
{
    if (!id.isEmpty() && ++pins_[id] == 1)
        read();
}
void WeatherClient::unpin(const QString &id)
{
    if (pins_.contains(id) && --pins_[id] == 0) {
        pins_.remove(id);
        read();
    }
}
void WeatherClient::refreshPlace(const QString &id) { send({{"action", "refresh"}, {"id", id}}); }
void WeatherClient::openPlace(const QString &id, qint64 hour)
{
    QProcess::startDetached(WEATHER_INSTALL_DIR "/hyprshelld-weather",
                            {"--place", id, QString::number(hour)});
}
void WeatherClient::locate()
{
    if (locating_)
        return;
    locating_ = true;
    GeoClueClient::Options options;
    options.desktopId = "io.github.CoastLineSec.HyprShelld.Weather";
    options.maximumAttempts = 1;
    auto *client = new GeoClueClient(QDBusConnection::systemBus(), options, this);
    auto finish = [this, client](bool timeout) {
        if (!locating_)
            return;
        QVariantMap place;
        if (client->available()) {
            place = Weather::coordinates(std::round(client->latitude() * 10) / 10,
                                         std::round(client->longitude() * 10) / 10);
        } else if (!timeout && (client->status() == "locating" || client->status() == "idle"))
            return;
        locating_ = false;
        client->disconnect(this);
        client->stop();
        client->deleteLater();
        emit located(
            place,
            place.isEmpty()
                ? tr("Could not get an approximate location. Choose a city or check location permissions.")
                : QString{});
    };
    connect(client, &GeoClueClient::changed, this, [finish] { finish(false); }, Qt::QueuedConnection);
    QTimer::singleShot(30000, client, [finish] { finish(true); });
    client->start();
}
void WeatherClient::openApp(qint64 hour)
{
    QProcess::startDetached(WEATHER_INSTALL_DIR "/hyprshelld-weather", {"--hour", QString::number(hour)});
}
void WeatherClient::openSettings()
{
    QProcess::startDetached(WEATHER_INSTALL_DIR "/hyprshelld-weather", {"--settings"});
}
void WeatherClient::openSource()
{
    QDesktopServices::openUrl(
        QUrl(state_.value("provider") == "openmeteo" ? "https://open-meteo.com/" : "https://www.met.no/en"));
}
} // namespace HyprShelld
