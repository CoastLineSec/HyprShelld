#include "engine.h"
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

QDateTime httpDate(QByteArray header)
{
    if (header.endsWith(" GMT")) header.replace(header.size()-3, 3, "+0000");
    return QDateTime::fromString(QString::fromLatin1(header), Qt::RFC2822Date);
}

QVariantMap readFile(const QString &path, int size)
{
    QFile file(path);
    const QFileInfo info(path);
    if (QFileInfo(info.absolutePath()).isSymLink() || !info.isFile() || info.isSymLink() || info.size() > size || !file.open(QFile::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.read(size + 1)).object().toVariantMap();
}

bool saveFile(const QString &path, const QVariantMap &data)
{
    const auto name = QFileInfo(path).absolutePath();
    if (QFileInfo(path).isSymLink() || QFileInfo(name).isSymLink() || !QDir().mkpath(name)
        || !QFile::setPermissions(name, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return false;
    QSaveFile file(path);
    const auto bytes = encode(data);
    return file.open(QFile::WriteOnly)
        && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}

QVariantMap validated(const QVariantMap &data)
{
    const auto place = canonicalPlace(data.value("place").toMap());
    const auto provider = data.value("provider").toString();
    const auto units = data.value("units").toString();
    if (place.isEmpty() || (provider != "met" && provider != "openmeteo")
        || (units != "metric" && units != "imperial"))
        return {};
    return {{"place", place}, {"provider", provider}, {"units", units},
            {"paused", data.value("paused").toBool()}};
}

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

Engine::Engine(QString directory, QNetworkAccessManager &network)
    : directory_(std::move(directory)), network_(network)
{
    settings_ = validated(readFile(directory_ + "/settings.json", 16384));
    restore();
    clock_.setInterval(60000);
    connect(&clock_, &QTimer::timeout, this, &Engine::tick);
}

void Engine::setAllowed(bool enabled)
{
    if (allowed_ == enabled) return;
    allowed_ = enabled;
    if (enabled) {
        clock_.start();
        tick();
    } else {
        clock_.stop();
        cancel();
    }
    emit changed();
}

void Engine::setConditions(const SyncConditions &conditions)
{
    const auto previous = conditions_;
    conditions_ = conditions;
    if (conditions.sleeping) cancel();
    else if (allowed_) tick();
    if (previous != conditions_) emit changed();
}

void Engine::cancel()
{
    if (reply_) {
        auto *old = reply_.data();
        reply_.clear();
        old->abort();
    }
}

void Engine::restore()
{
    data_.clear();
    modified_.clear();
    forecast_.clear();
    error_.clear();
    updated_ = next_ = retry_ = failures_ = 0;
    if (settings_.isEmpty()) return;
    const auto cache = readFile(directory_ + "/forecast.json", maximum*2);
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

void Engine::rollForward()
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

bool Engine::commit(const QVariantMap &preferences)
{
    if (!saveFile(directory_ + "/settings.json", preferences)) return false;
    const bool reset = key(settings_) != key(preferences);
    settings_ = preferences;
    if (reset || settings_.value("paused").toBool()) cancel();
    if (reset) {
        QFile::remove(directory_ + "/forecast.json");
        restore();
    }
    if (settings_.isEmpty()) QFile::remove(directory_ + "/forecast.json");
    update(reset);
    emit changed();
    return true;
}

QVariantMap Engine::snapshot() const
{
    if (!allowed_) return {{"ok", false}, {"error", tr("Weather is disabled or unavailable.")}};
    auto state = settings_;
    state.insert(forecast_);
    state["configured"] = !settings_.isEmpty();
    if (settings_.isEmpty()) {
        state["units"] = QLocale().measurementSystem() == QLocale::ImperialUSSystem ? "imperial" : "metric";
        state["provider"] = "met";
    }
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
    }
    state["offline"] = !conditions_.online;
    state["stale"] = updated_ && (now() >= next_ || forecast_.value("expired").toBool());
    return {{"ok", true}, {"state", state}, {"busy", bool(reply_)}, {"error", error_}};
}

QVariantMap Engine::request(const QVariantMap &op)
{
    if (!allowed_) return snapshot();
    const auto action = op.value("action").toString();
    if (action == "read") return snapshot();
    if (action == "refresh") {
        update(true);
        return snapshot();
    }
    QVariantMap prefs;
    if (action == "configure") {
        prefs = validated(op);
        if (prefs.isEmpty()) return {{"ok",false},{"error",tr("Choose a valid city and forecast source.")}};
        prefs["paused"] = settings_.value("paused",false);
    } else if (action == "pause" && !settings_.isEmpty() && op.value("paused").typeId() == QMetaType::Bool) {
        prefs = settings_;
        prefs["paused"] = op.value("paused");
    } else if (action != "forget") {
        return {{"ok",false},{"error",tr("Unknown weather setting.")}};
    }
    if (!commit(prefs)) return {{"ok",false},{"error",tr("Weather preferences could not be saved.")}};
    return snapshot();
}

void Engine::tick()
{
    if (!allowed_ || settings_.isEmpty()) return;
    const auto previous = forecast_.value("current");
    rollForward();
    update(false);
    if (previous != forecast_.value("current") || (now() >= next_ && now()-next_ < 65))
        emit changed();
}

void Engine::update(bool manual)
{
    if (settings_.isEmpty() || reply_ || !allowed_ || settings_.value("paused").toBool()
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

void Engine::finish(QNetworkReply *reply)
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
    if (!saveFile(directory_ + "/forecast.json", {{"key",key(settings_)}, {"body",data_.toBase64()},
            {"updated",updated_}, {"modified",modified_}, {"next",next_}}))
        error_ = tr("Forecast updated, but it could not be saved for offline use.");
}
} // namespace HyprShelld::Weather
