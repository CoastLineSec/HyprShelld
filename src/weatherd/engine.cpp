#include "engine.h"
#include "places.h"
#include "storage.h"

#include <QDir>
#include <QLocale>

namespace HyprShelld::Weather
{
namespace
{
constexpr int maximumPlaces = 16;
QString idOf(const QVariant &place) { return place.toMap().value("id").toString(); }

int indexOf(const QVariantList &places, const QString &id)
{
    for (int i = 0; i < places.size(); ++i)
        if (idOf(places.at(i)) == id)
            return i;
    return -1;
}

QVariantMap watches(const QVariantMap &data, const QString &name, const QVariantList &places)
{
    QVariantMap saved;
    const auto choices = data.value(name).toMap();
    for (const auto &place : places) {
        const auto id = idOf(place);
        if (choices.value(id).typeId() == QMetaType::Bool)
            saved[id] = choices.value(id);
    }
    return saved;
}

QVariantList monitored(const QVariantMap &data, const QString &name)
{
    const auto choices = data.value(name).toMap();
    QVariantList list;
    for (const auto &item : data.value("places").toList()) {
        auto place = item.toMap();
        if (!choices.contains(idOf(item)))
            continue;
        place["notify"] = choices.value(idOf(item)).toBool();
        list.append(place);
    }
    return list;
}

QString regionalUnits()
{
    return QLocale().measurementSystem() == QLocale::ImperialUSSystem ? "imperial" : "metric";
}

bool knownProvider(const QString &provider) { return provider == "met" || provider == "openmeteo"; }
bool knownUnits(const QString &units) { return units == "metric" || units == "imperial"; }

QVariantMap loadPreferences(const QVariantMap &data, QString &issue)
{
    if (data.isEmpty() || !knownProvider(data.value("provider").toString()))
        return {};
    const auto selected = data.value("place");
    // The original single-city format has no list.
    const auto saved = data.contains("places") ? data.value("places").toList() : QVariantList{selected};
    QVariantList places;
    bool dropped = false;
    for (const auto &item : saved) {
        if (places.size() >= maximumPlaces) {
            dropped = true;
            break;
        }
        const auto candidate = savedPlace(item.toMap());
        if (candidate.isEmpty() || indexOf(places, idOf(candidate)) >= 0) {
            dropped = true;
            continue;
        }
        places.append(candidate);
    }
    if (places.isEmpty())
        return {};
    const auto index = indexOf(places, idOf(selected));
    auto units = data.value("units").toString();
    if (!knownUnits(units)) {
        units = regionalUnits();
        issue = Engine::tr("Saved weather units were unavailable. Using regional units.");
    }
    if (dropped || index < 0)
        issue = Engine::tr("A saved place was dropped. Check your places and watches.");
    return {{"alertWatches", watches(data, "alertWatches", places)},
            {"outlookWatches", watches(data, "outlookWatches", places)},
            {"place", places.at(qMax(index, 0))},
            {"places", places},
            {"provider", data.value("provider")},
            {"units", units},
            {"paused", data.value("paused").toBool()}};
}

QVariantMap failure(const QString &error) { return {{"ok", false}, {"error", error}}; }
} // namespace

Engine::Engine(QString directory, QNetworkAccessManager &network)
    : directory_(std::move(directory)), network_(network), alerts_(directory_, network),
      outlook_(directory_, network), explore_(network)
{
    connect(&explore_, &Explore::changed, this, &Engine::changed);
    connect(&outlook_, &Outlook::changed, this, &Engine::changed);
    connect(&alerts_, &Alerts::changed, this, &Engine::changed);
    bool damaged = false;
    const auto saved = readFile(directory_ + "/settings.json", 65536, &damaged);
    settings_ = loadPreferences(saved, settingsIssue_);
    if (damaged || (!saved.isEmpty() && settings_.isEmpty()))
        settingsIssue_ = tr("Saved weather settings could not be read. Choose a place to start again.");
    clock_.setInterval(60000);
    connect(&clock_, &QTimer::timeout, this, &Engine::tick);
}

bool Engine::background() const
{
    return !settings_.value("paused").toBool() && (!settings_.value("alertWatches").toMap().isEmpty() ||
                                                   !settings_.value("outlookWatches").toMap().isEmpty());
}

bool Engine::notifications() const
{
    return settings_.value("alertWatches").toMap().values().contains(true) ||
           settings_.value("outlookWatches").toMap().values().contains(true);
}

void Engine::setAllowed(bool enabled, bool visible)
{
    if (allowed_ == enabled && visible_ == visible)
        return;
    visible_ = visible;
    allowed_ = enabled;
    if (enabled)
        clock_.start();
    else
        clock_.stop();
    reconcile();
}

void Engine::setConditions(const SyncConditions &conditions)
{
    if (conditions_ == conditions)
        return;
    conditions_ = conditions;
    if (allowed_)
        reconcile();
}

void Engine::setPins(const QSet<QString> &pins)
{
    if (pins == pins_)
        return;
    pins_ = pins;
    if (allowed_)
        reconcile();
}

void Engine::reconcile(bool manual)
{
    // An unreadable list is not a request to forget watches or their
    // deduplication state. Leave all caches untouched until explicit setup.
    if (settings_.isEmpty() && !settingsIssue_.isEmpty()) {
        emit changed();
        return;
    }
    const bool running =
        allowed_ && !settings_.value("paused").toBool() && conditions_.online && !conditions_.sleeping;
    explore_.select(visible_ && allowed_ ? settings_.value("place").toMap() : QVariantMap{},
                    conditions_.sleeping || settings_.value("paused").toBool());
    outlook_.setWatches(monitored(settings_, "outlookWatches"), running && !conditions_.metered &&
                                                                    !conditions_.powerSaver &&
                                                                    !conditions_.lowBattery);
    alerts_.setWatches(monitored(settings_, "alertWatches"), running);
    const auto selected = idOf(settings_.value("place"));
    const auto places = settings_.value("places").toList();
    const auto provider = settings_.value("provider").toString();
    for (const auto &id : feeds_.keys()) {
        if (!visible_ || indexOf(places, id) < 0 || (id != selected && !pins_.contains(id)) ||
            feeds_[id]->provider() != provider)
            delete feeds_.take(id);
    }
    if (visible_) {
        for (const auto &item : places) {
            const auto id = idOf(item);
            if (id != selected && !pins_.contains(id))
                continue;
            if (!allowed_ && !feeds_.contains(id))
                continue;
            auto *&feed = feeds_[id];
            if (!feed) {
                feed = new Feed(directory_ + "/" + provider + "-" + id + ".json", network_, this);
                connect(feed, &Feed::changed, this, &Engine::changed);
            }
            feed->apply({{"authorized", allowed_},
                         {"provider", provider},
                         {"place", item},
                         {"units", settings_.value("units")},
                         {"paused", settings_.value("paused")}},
                        conditions_, manual && id == selected);
        }
    }
    emit changed();
}

bool Engine::clearFiles(const QString &id)
{
    if (QFileInfo(directory_).isSymLink())
        return false;
    bool ok = true;
    for (const auto &provider : {"met", "openmeteo"}) {
        const auto file = directory_ + "/" + provider + "-" + id + ".json";
        if (QFileInfo(file).isSymLink() || (QFileInfo::exists(file) && !QFile::remove(file)))
            ok = false;
    }
    return ok;
}

QVariantMap Engine::snapshot() const
{
    if (!allowed_)
        return failure(tr("Weather is disabled or unavailable."));
    const auto selected = idOf(settings_.value("place"));
    const auto *feed = feeds_.value(selected);
    auto result = feed ? feed->snapshot() : QVariantMap{{"ok", true}};
    auto state = result.value("state").toMap();
    state.insert(settings_);
    state["configured"] = !settings_.isEmpty();
    if (settings_.isEmpty()) {
        state["units"] = regionalUnits();
        state["provider"] = "met";
    }
    state["explore"] = explore_.snapshot();
    state.remove("outlookWatches");
    auto outlook = outlook_.snapshot(selected);
    auto rain = outlook.value("rain").toMap();
    rain["supported"] = Outlook::supportsRain(settings_.value("place").toMap());
    outlook["rain"] = rain;
    state["outlook"] = outlook;
    state.remove("alertWatches");
    auto alerts = alerts_.snapshot(selected);
    alerts["supported"] = Alerts::supports(settings_.value("place").toMap());
    state["alerts"] = alerts;
    QVariantMap pinned;
    for (const auto &id : pins_) {
        if (!feeds_.contains(id))
            continue;
        const auto summary = feeds_.value(id)->snapshot();
        auto card = summary.value("state").toMap();
        card["hourly"] = card.value("hourly").toList().mid(0, 24);
        card["busy"] = summary.value("busy");
        card["error"] = summary.value("error");
        auto warning = alerts_.snapshot(id);
        QVariantList items;
        for (const auto &value : warning.value("items").toList().mid(0, 32))
            items.append(QVariantMap{{"event", value.toMap().value("event").toString().left(160)}});
        warning["items"] = items;
        card["alerts"] = warning;
        pinned[id] = card;
    }
    state["pinned"] = pinned;
    result["state"] = state;
    if (!settingsIssue_.isEmpty())
        result["error"] = settingsIssue_;
    return result;
}

QVariantMap Engine::cached() const
{
    if (!allowed_ || settings_.value("paused").toBool())
        return {};
    const auto provider = settings_.value("provider").toString();
    const auto places = settings_.value("places").toList();
    QVariantMap result;
    for (const auto &place : places) {
        const auto id = idOf(place);
        // Only catalog cities can match a world clock. Exclude custom
        // coordinates and automatically located places entirely.
        if (!id.startsWith("c-"))
            continue;
        const auto *feed = feeds_.value(id);
        const auto summary = feed ? feed->currentSummary()
            : Feed::savedSummary(directory_ + "/" + provider + "-" + id + ".json", network_,
                                 {{"provider", provider}, {"units", settings_.value("units")}, {"place", place}});
        if (!summary.isEmpty())
            result[id] = summary;
    }
    return result;
}

QVariantMap Engine::request(const QVariantMap &op)
{
    if (!allowed_)
        return snapshot();
    const auto action = op.value("action").toString();
    if (action == "read")
        return snapshot();
    const auto selected = idOf(settings_.value("place"));
    const auto id = op.value("id", selected).toString();
    if (action == "explore") {
        if (selected.isEmpty() || selected != id || settings_.value("paused").toBool() ||
            conditions_.sleeping)
            return failure(tr("Select a place and resume Weather to explore."));
        explore_.load(op.value("kind").toString());
        return snapshot();
    }
    if (action == "refresh") {
        if (auto *feed = feeds_.value(id))
            feed->update(true);
        return snapshot();
    }
    auto prefs = settings_;
    auto places = prefs.value("places").toList();
    const int index = indexOf(places, id);
    bool manual = false;
    if (action == "configure") {
        const auto candidate = op.value("place");
        const auto existing = indexOf(places, idOf(candidate));
        const auto place = existing >= 0 ? places.at(existing).toMap() : canonicalPlace(candidate.toMap());
        if (place.isEmpty() || !knownProvider(op.value("provider").toString()) ||
            !knownUnits(op.value("units").toString()))
            return failure(tr("Choose a valid city and forecast source."));
        if (existing < 0) {
            if (places.size() >= maximumPlaces)
                return failure(tr("You can save up to %1 places. Remove a place first.").arg(maximumPlaces));
            places.append(place);
        }
        prefs["places"] = places;
        prefs["place"] = place;
        prefs["provider"] = op.value("provider");
        prefs["units"] = op.value("units");
        manual = selected != idOf(place) || prefs.value("provider") != settings_.value("provider");
    } else if ((action == "alerts" || action == "outlook") && index >= 0 &&
               op.value("enabled").typeId() == QMetaType::Bool &&
               op.value("notify").typeId() == QMetaType::Bool) {
        const bool alert = action == "alerts";
        const QString key = alert ? "alertWatches" : "outlookWatches";
        auto choices = prefs.value(key).toMap();
        if (op.value("enabled").toBool()) {
            if (!alert && op.value("notify").toBool() && !Outlook::supportsRain(places.at(index).toMap()))
                return failure(tr("Short-range precipitation is unavailable here."));
            if (alert && !Alerts::supports(places.at(index).toMap()))
                return failure(tr("U.S. alerts are unavailable here."));
            choices[id] = op.value("notify");
        } else
            choices.remove(id);
        prefs[key] = choices;
    } else if (action == "pause" && !settings_.isEmpty() && op.value("paused").typeId() == QMetaType::Bool) {
        prefs["paused"] = op.value("paused");
    } else if (action == "select" && index >= 0) {
        prefs["place"] = places.at(index);
        manual = true;
    } else if (action == "remove" && index >= 0) {
        places.removeAt(index);
        if (places.isEmpty())
            prefs.clear();
        else {
            prefs["places"] = places;
            prefs["outlookWatches"] = watches(prefs, "outlookWatches", places);
            prefs["alertWatches"] = watches(prefs, "alertWatches", places);
            if (id == selected)
                prefs["place"] = places.first();
        }
    } else if (action == "move" && index >= 0) {
        const int offset = op.value("offset").toInt();
        if ((offset != 1 && offset != -1) || index + offset < 0 || index + offset >= places.size())
            return failure(tr("Cannot move this place farther."));
        places.move(index, index + offset);
        prefs["places"] = places;
    } else if (action == "forget") {
        prefs.clear();
    } else if (action != "clearCache") {
        return failure(tr("Unknown place or weather setting."));
    }
    if (action != "clearCache") {
        if (!writeSettings(directory_, prefs, !settingsIssue_.isEmpty(), action == "remove" || action == "forget"))
            return failure(tr("Weather preferences could not be saved."));
        settingsIssue_.clear();
    }
    bool ok = true;
    if (action == "clearCache") {
        explore_.clear();
        if (!alerts_.clearCache())
            ok = false;
        if (!outlook_.clearCache())
            ok = false;
    }
    const auto retained = prefs.value("places").toList();
    for (const auto &old : settings_.value("places").toList()) {
        const auto oldId = idOf(old);
        if (action == "clearCache" || indexOf(retained, oldId) < 0) {
            if (action == "clearCache" && feeds_.contains(oldId))
                feeds_.value(oldId)->clearCache();
            else
                delete feeds_.take(oldId);
            if (!clearFiles(oldId))
                ok = false;
        }
    }
    if (prefs.isEmpty() && (action == "remove" || action == "forget") && !clearForecastFiles(directory_))
        ok = false;
    settings_ = prefs;
    reconcile(manual);
    if (!ok)
        return failure(tr("Some cached forecasts could not be removed."));
    return snapshot();
}

void Engine::tick()
{
    for (auto *feed : std::as_const(feeds_))
        feed->tick();
}
} // namespace HyprShelld::Weather
