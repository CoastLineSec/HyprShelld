#include "feed.h"
#include "astronomy.h"
#include "storage.h"
#include "forecast.h"
#include "places.h"
#include "protocol.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QSaveFile>

namespace HyprShelld::Weather {
namespace {
constexpr int maximum = 2 * 1024 * 1024;
qint64 now() { return QDateTime::currentSecsSinceEpoch(); }

QTimeZone zoneFor(const QVariantMap &settings)
{
    return QTimeZone(settings.value("place").toMap().value("zone").toByteArray());
}

QString key(const QVariantMap &settings)
{
    return settings.value("provider").toString() + "-" + settings.value("place").toMap().value("id").toString();
}

void format(QVariantMap &row, const QTimeZone &zone)
{
    if (row.isEmpty()) return;
    const auto dt = QDateTime::fromSecsSinceEpoch(row.value("time").toLongLong(), zone);
    row["date"] = dt.date().toString(Qt::ISODate);
    row["minutes"] = dt.time().hour()*60 + dt.time().minute();
    row["timeLabel"] = dt.time().toString("HH:mm");
    row["abbreviation"] = dt.timeZoneAbbreviation();
}
}

Feed::Feed(QString path, QNetworkAccessManager &network, QObject *parent)
    : QObject(parent), cachePath_(std::move(path)), network_(network)
{
}

Feed::~Feed() { cancel(); }

void Feed::apply(const QVariantMap &settings, const SyncConditions &conditions, bool manual)
{
    const bool reset = key(settings_) != key(settings);
    conditions_ = conditions;
    if (reset || conditions.sleeping || settings.value("paused").toBool()) cancel();
    settings_ = settings;
    if (reset) restore();
    update(manual);
}

void Feed::cancel()
{
    if (reply_) {
        auto *old = reply_.data();
        reply_.clear();
        old->abort();
    }
}

void Feed::restore()
{
    data_.clear();
    modified_.clear();
    forecast_.clear();
    error_.clear();
    updated_ = next_ = retry_ = failures_ = 0;
    if (settings_.isEmpty()) return;
    const auto cache = readFile(cachePath_, maximum*2);
    if (cache.value("key") != key(settings_)) return;
    updated_ = cache.value("updated").toLongLong();
    if (updated_ > now()+300 || updated_ < now()-86400*3) {
        updated_ = 0;
        return;
    }
    next_ = qBound(updated_, cache.value("next").toLongLong(), updated_ + 86400);
    data_ = QByteArray::fromBase64(cache.value("body").toByteArray());
    const auto stamp = cache.value("modified").toByteArray();
    if (httpDate(stamp).isValid()
        && !stamp.contains('\r') && !stamp.contains('\n')) modified_ = stamp;
    rollForward();
    if (forecast_.isEmpty()) {
        modified_.clear();
        updated_ = next_ = 0;
    }
}

void Feed::rollForward()
{
    if (data_.isEmpty()) return;
    auto parsed = parseForecast(settings_.value("provider").toString(), data_,
                                zoneFor(settings_), QDateTime::currentDateTimeUtc());
    if (parsed.isEmpty() && updated_) {
        // Keep a dated, visibly stale observation instead of relabelling it as current.
        parsed = parseForecast(settings_.value("provider").toString(), data_,
                               zoneFor(settings_), QDateTime::fromSecsSinceEpoch(updated_, QTimeZone::UTC));
        if (!parsed.isEmpty()) parsed["expired"] = true;
    }
    forecast_ = parsed;
}

QVariantMap Feed::snapshot() const
{
    auto state = settings_;
    state.insert(forecast_);
    state["configured"] = !settings_.isEmpty();
    state["updated"] = updated_;
    if (updated_) {
        const auto zone = zoneFor(settings_);
        auto checked = QDateTime::fromSecsSinceEpoch(updated_, zone);
        state["updatedDate"] = checked.date().toString(Qt::ISODate);
        state["updatedTime"] = checked.time().toString("HH:mm");
        state["updatedLabel"] = QLocale().toString(QDateTime::fromSecsSinceEpoch(updated_, zone), QLocale::ShortFormat);
        auto current = state.value("current").toMap();
        format(current, zone);
        state["current"] = current;
        auto list = state.value("hourly").toList();
        for (auto &value : list) {
            auto hour = value.toMap();
            format(hour, zone);
            value = hour;
        }
        state["hourly"] = list;
        auto days = state.value("daily").toList();
        const auto place = settings_.value("place").toMap();
        for (auto &value : days) {
            auto day = value.toMap();
            day.insert(skyForDay(QDate::fromString(day.value("date").toString(),Qt::ISODate),
                                 zone,place.value("lat").toDouble(),place.value("lon").toDouble()));
            value = day;
        }
        state["daily"] = days;
    }
    state["offline"] = !conditions_.online;
    state["stale"] = updated_ && (now() >= next_ || forecast_.value("expired").toBool());
    return {{"ok", true}, {"state", state}, {"busy", bool(reply_)}, {"error", error_}};
}

void Feed::tick()
{
    const auto previous = forecast_.value("current");
    rollForward();
    update(false);
    if (previous != forecast_.value("current") || (now() >= next_ && now()-next_ < 65))
        emit changed();
}

void Feed::update(bool manual)
{
    if (settings_.isEmpty() || reply_ || settings_.value("paused").toBool()
        || conditions_.sleeping || retry_ > now()) return;
    if (!manual && (!conditions_.online || conditions_.metered || conditions_.powerSaver || conditions_.lowBattery)) return;
    const auto provider = settings_.value("provider").toString();
    if (next_ > now() && (!manual || provider == "met" || now()-updated_ < 900)) {
        if (manual) {
            error_ = tr("Using the latest cached forecast. Next check after %1.")
                .arg(QLocale().toString(QDateTime::fromSecsSinceEpoch(next_,zoneFor(settings_)).time(),QLocale::ShortFormat));
        }
        return;
    }
    const auto place = settings_.value("place").toMap();
    QNetworkRequest request(forecastUrl(provider, place.value("lat").toDouble(), place.value("lon").toDouble()));
    request.setHeader(QNetworkRequest::UserAgentHeader, "HyprShelld/0.1 (https://github.com/CoastLineSec/HyprShelld)");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    if (!modified_.isEmpty()) request.setRawHeader("If-Modified-Since",modified_);
    request.setTransferTimeout(15000);
    auto *reply = network_.get(request);
    reply_ = reply;
    reply->setReadBufferSize(maximum+1);
    connect(reply,&QNetworkReply::readyRead,reply,[reply] {
        if (reply->bytesAvailable() > maximum) reply->abort();
    });
    QTimer::singleShot(25000,reply,[reply]{ if (!reply->isFinished()) reply->abort(); });
    connect(reply,&QNetworkReply::finished,this,[this,reply] {
        reply->deleteLater();
        if (reply_ != reply) return;
        reply_.clear();
        finish(reply);
        emit changed();
    });
    error_.clear();
    emit changed();
}

void Feed::finish(QNetworkReply *reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool unchanged = status == 304;
    const auto provider = settings_.value("provider").toString();
    const auto body = unchanged ? data_ : reply->isReadable() ? reply->read(maximum+1) : QByteArray{};
    const auto fresh = parseForecast(provider, body, zoneFor(settings_), QDateTime::currentDateTimeUtc());
    if (body.size() > maximum || reply->error() || (status != 200 && !unchanged) || fresh.isEmpty()) {
        error_ = status == 429 ? tr("The weather service is busy. Trying again later.")
                               : tr("Could not update the forecast. Check your connection.");
        const int wait = qBound(0,reply->rawHeader("Retry-After").toInt(),86400);
        ++failures_;
        retry_ = now() + qMax(wait,60 << qMin(6, failures_));
        return;
    }
    error_.clear();
    forecast_ = fresh;
    data_ = body;
    if (!unchanged) {
        modified_ = reply->rawHeader("Last-Modified");
        if (!httpDate(modified_).isValid()) modified_.clear();
    }
    updated_ = now();
    retry_ = failures_ = 0;
    const auto expires = httpDate(reply->rawHeader("Expires")).toSecsSinceEpoch();
    const int minimum = provider == "met" ? 10800 : 3600;
    next_ = qBound(updated_+minimum,expires,updated_+86400) + QRandomGenerator::global()->bounded(120);
    if (!saveFile(cachePath_, {{"key",key(settings_)}, {"body",data_.toBase64()},
            {"updated",updated_}, {"modified",modified_}, {"next",next_}}))
        error_ = tr("Forecast updated, but it could not be saved for offline use.");
}
} // namespace HyprShelld::Weather
