#include "engine.h"
#include "places.h"
#include "storage.h"

#include <QDir>
#include <QLocale>

namespace HyprShelld::Weather {
namespace {
constexpr int maximumPlaces = 16;
QString idOf(const QVariant &place) { return place.toMap().value("id").toString(); }

int indexOf(const QVariantList &places, const QString &id)
{
    for (int i = 0; i < places.size(); ++i)
        if (idOf(places.at(i)) == id) return i;
    return -1;
}

QVariantMap validated(const QVariantMap &data)
{
    const auto place = canonicalPlace(data.value("place").toMap());
    const auto provider = data.value("provider").toString();
    const auto units = data.value("units").toString();
    if (place.isEmpty() || (provider != "met" && provider != "openmeteo")
        || (units != "metric" && units != "imperial"))
        return {};
    QVariantList places;
    for (const auto &item : data.value("places").toList()) {
        const auto candidate = canonicalPlace(item.toMap());
        if (candidate.isEmpty() || indexOf(places,idOf(candidate)) >= 0 || places.size() >= maximumPlaces)
            return {};
        places.append(candidate);
    }
    if (indexOf(places,idOf(place)) < 0) places.append(place);
    if (places.size() > maximumPlaces) return {};
    return {{"place", place}, {"places", places}, {"provider", provider}, {"units", units},
            {"paused", data.value("paused").toBool()}};
}

QVariantMap failure(const QString &error) { return {{"ok",false},{"error",error}}; }
}

Engine::Engine(QString directory, QNetworkAccessManager &network)
    : directory_(std::move(directory)), network_(network)
{
    settings_ = validated(readFile(directory_ + "/settings.json", 65536));
    clock_.setInterval(60000);
    connect(&clock_, &QTimer::timeout, this, &Engine::tick);
}

void Engine::setAllowed(bool enabled)
{
    if (allowed_ == enabled) return;
    allowed_ = enabled;
    if (enabled) clock_.start();
    else clock_.stop();
    reconcile();
}

void Engine::setConditions(const SyncConditions &conditions)
{
    if (conditions_ == conditions) return;
    conditions_ = conditions;
    if (allowed_) reconcile();
}

void Engine::setPins(const QSet<QString> &pins)
{
    if (pins == pins_) return;
    pins_ = pins;
    if (allowed_) reconcile();
}

void Engine::reconcile(bool manual)
{
    const auto selected = idOf(settings_.value("place"));
    const auto places = settings_.value("places").toList();
    const auto provider = settings_.value("provider").toString();
    for (const auto &id : feeds_.keys()) {
        if (!allowed_ || indexOf(places,id) < 0 || (id != selected && !pins_.contains(id))
            || feeds_[id]->provider() != provider)
            delete feeds_.take(id);
    }
    if (allowed_) {
        for (const auto &item : places) {
            const auto id = idOf(item);
            if (id != selected && !pins_.contains(id)) continue;
            auto *&feed = feeds_[id];
            if (!feed) {
                feed = new Feed(directory_ + "/" + provider + "-" + id + ".json", network_, this);
                connect(feed,&Feed::changed,this,&Engine::changed);
            }
            feed->apply({{"provider",provider},{"place",item},{"units",settings_.value("units")},
                         {"paused",settings_.value("paused")}}, conditions_, manual && id == selected);
        }
    }
    emit changed();
}

bool Engine::clearFiles(const QString &id)
{
    if (QFileInfo(directory_).isSymLink()) return false;
    bool ok = true;
    for (const auto &provider : {"met", "openmeteo"}) {
        const auto file = directory_ + "/" + provider + "-" + id + ".json";
        if (QFileInfo::exists(file) && !QFile::remove(file)) ok = false;
    }
    return ok;
}

QVariantMap Engine::snapshot() const
{
    if (!allowed_) return failure(tr("Weather is disabled or unavailable."));
    const auto selected = idOf(settings_.value("place"));
    const auto *feed = feeds_.value(selected);
    auto result = feed ? feed->snapshot() : QVariantMap{{"ok",true}};
    auto state = result.value("state").toMap();
    state.insert(settings_);
    state["configured"] = !settings_.isEmpty();
    if (settings_.isEmpty()) {
        state["units"] = QLocale().measurementSystem() == QLocale::ImperialUSSystem ? "imperial" : "metric";
        state["provider"] = "met";
    }
    QVariantMap pinned;
    for (const auto &id : pins_) {
        if (!feeds_.contains(id)) continue;
        const auto summary = feeds_.value(id)->snapshot();
        auto card = summary.value("state").toMap();
        card["hourly"] = card.value("hourly").toList().mid(0,24);
        card["busy"] = summary.value("busy");
        card["error"] = summary.value("error");
        pinned[id] = card;
    }
    state["pinned"] = pinned;
    result["state"] = state;
    return result;
}

QVariantMap Engine::request(const QVariantMap &op)
{
    if (!allowed_) return snapshot();
    const auto action = op.value("action").toString();
    if (action == "read") return snapshot();
    const auto selected = idOf(settings_.value("place"));
    const auto id = op.value("id", selected).toString();
    if (action == "refresh") {
        if (auto *feed = feeds_.value(id)) feed->update(true);
        return snapshot();
    }
    auto prefs = settings_;
    auto places = prefs.value("places").toList();
    const int index = indexOf(places,id);
    bool manual = false;
    if (action == "configure") {
        const auto place = canonicalPlace(op.value("place").toMap());
        if (places.size() >= maximumPlaces && indexOf(places,idOf(place)) < 0)
            return failure(tr("You can save up to %1 places. Remove a place first.").arg(maximumPlaces));
        prefs["place"] = place;
        prefs["provider"] = op.value("provider");
        prefs["units"] = op.value("units");
        prefs = validated(prefs);
        if (prefs.isEmpty()) return failure(tr("Choose a valid city and forecast source."));
        manual = selected != idOf(place) || prefs.value("provider") != settings_.value("provider");
    } else if (action == "pause" && !settings_.isEmpty() && op.value("paused").typeId() == QMetaType::Bool) {
        prefs["paused"] = op.value("paused");
    } else if (action == "select" && index >= 0) {
        prefs["place"] = places.at(index);
        manual = true;
    } else if (action == "remove" && index >= 0) {
        places.removeAt(index);
        if (places.isEmpty()) prefs.clear();
        else {
            prefs["places"] = places;
            if (id == selected) prefs["place"] = places.first();
        }
    } else if (action == "move" && index >= 0) {
        const int offset = op.value("offset").toInt();
        if ((offset != 1 && offset != -1) || index+offset < 0 || index+offset >= places.size())
            return failure(tr("Cannot move this place farther."));
        places.move(index,index+offset);
        prefs["places"] = places;
    } else if (action == "forget") {
        prefs.clear();
    } else if (action != "clearCache") {
        return failure(tr("Unknown place or weather setting."));
    }
    if (!saveFile(directory_ + "/settings.json",prefs))
        return failure(tr("Weather preferences could not be saved."));
    bool ok = true;
    const auto retained = prefs.value("places").toList();
    for (const auto &old : settings_.value("places").toList()) {
        const auto oldId = idOf(old);
        if (action == "clearCache" || indexOf(retained,oldId) < 0) {
            delete feeds_.take(oldId);
            if (!clearFiles(oldId)) ok = false;
        }
    }
    settings_ = prefs;
    reconcile(manual);
    if (!ok) return failure(tr("Some cached forecasts could not be removed."));
    return snapshot();
}

void Engine::tick()
{
    for (auto *feed : std::as_const(feeds_)) feed->tick();
}
} // namespace HyprShelld::Weather
