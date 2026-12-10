#include "system_time_zone.h"

#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QFutureWatcher>
#include <QtConcurrentRun>

#include <cmath>

namespace HyprShelld {
namespace {
const QString timeService = QStringLiteral("org.freedesktop.timedate1");
const QString timePath = QStringLiteral("/org/freedesktop/timedate1");
const QString configService = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString localtime = QStringLiteral("/etc/localtime");

QDBusMessage configRequest(const QString &method)
{
    auto request = QDBusMessage::createMethodCall(configService, configPath, configService, method);
    request.setAutoStartService(false);
    return request;
}

template<typename Result, typename Callback>
void request(QObject *context, const QDBusConnection &bus, const QDBusMessage &message,
             Callback callback, int timeout = 5000)
{
    auto *pending = new QDBusPendingCallWatcher(bus.asyncCall(message, timeout), context);
    QObject::connect(pending, &QDBusPendingCallWatcher::finished, context, [pending, callback] {
        pending->deleteLater();
        callback(QDBusPendingReply<Result>(*pending));
    });
}

bool validPolicy(const QVariantMap &data)
{
    static const QStringList states{"off", "locating", "unavailable", "denied", "stale", "inaccurate",
        "ambiguous", "checking", "applying", "current", "confirmation-required", "failed"};
    const auto state = data.value("status").toString();
    const auto enabled = data.value("enabled");
    const auto hasLocation = data.value("hasLocation");
    const auto zone = data.value("zone");
    if (enabled.metaType().id() != QMetaType::Bool || hasLocation.metaType().id() != QMetaType::Bool
        || zone.metaType().id() != QMetaType::QString || !states.contains(state)
        || enabled.toBool() == (state == "off") || (!enabled.toBool() && hasLocation.toBool()))
        return false;
    const bool resolved = state == "confirmation-required" || state == "current";
    if (resolved != !zone.toString().isEmpty() || (resolved && !hasLocation.toBool()) || zone.toString().size() > 255)
        return false;
    const auto latitude = data.value("latitude");
    const auto longitude = data.value("longitude");
    if (!hasLocation.toBool())
        return !latitude.isValid() && !longitude.isValid();
    return latitude.metaType().id() == QMetaType::Double && longitude.metaType().id() == QMetaType::Double
        && std::isfinite(latitude.toDouble()) && std::abs(latitude.toDouble()) <= 90
        && std::isfinite(longitude.toDouble()) && std::abs(longitude.toDouble()) <= 180;
}

QString writeError(const QDBusError &error)
{
    if (error.type() == QDBusError::AccessDenied || error.name().endsWith(".NotAuthorized")
        || error.name().endsWith(".Cancelled") || error.name().endsWith(".Canceled"))
        return SystemTimeZone::tr("Permission was denied or canceled. Check that a desktop authentication agent is running.");
    if (error.name().endsWith(".InteractiveAuthorizationRequired") || error.name().endsWith(".NoAgent"))
        return SystemTimeZone::tr("An authentication agent is required to change the system time zone.");
    if (error.type() == QDBusError::InvalidArgs)
        return SystemTimeZone::tr("This time zone is no longer available. Refresh and select another zone.");
    return SystemTimeZone::tr("Could not confirm the system time zone change. Check the current zone before trying again.");
}
} // namespace

SystemTimeZone::SystemTimeZone(QObject *parent)
    : SystemTimeZone(QDBusConnection::systemBus(), QDBusConnection::sessionBus(), parent)
{
}

SystemTimeZone::SystemTimeZone(QDBusConnection system, QDBusConnection session, QObject *parent)
    : QObject(parent), system_(std::move(system)), session_(std::move(session))
{
    system_.connect(timeService, timePath, properties, QStringLiteral("PropertiesChanged"), this,
                    SLOT(timeChanged(QString,QVariantMap,QStringList)));
    session_.connect(configService, configPath, configService, QStringLiteral("TimeZoneStatusChanged"),
                     this, SLOT(policyChanged()));
    auto *config = new QDBusServiceWatcher(configService, session_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(config, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        if (!active_) return;
        ++policyGeneration_;
        policy_.clear();
        if (busy_ && !writingZone_)
            finish(tr("Time zone settings changed. Review the current settings and try again."));
        else
            emit changed();
        if (!owner.isEmpty() && !busy_) readPolicy();
    });
    auto *time = new QDBusServiceWatcher(timeService, system_, QDBusServiceWatcher::WatchForRegistration, this);
    connect(time, &QDBusServiceWatcher::serviceRegistered, this, [this] {
        // timedated exits when idle. Watch for a new instance without restarting
        // the daemon each time it exits.
        if (active_ && !busy_) {
            readTime();
            if (!listAvailable_) loadCatalog();
        }
    });
    connect(&files_, &QFileSystemWatcher::fileChanged, this, &SystemTimeZone::invalidateTime);
    connect(&files_, &QFileSystemWatcher::directoryChanged, this, [this] {
        // /etc/localtime can briefly disappear during an atomic replacement.
        if (files_.files().isEmpty() && files_.addPath(localtime)) invalidateTime();
    });
}

void SystemTimeZone::setActive(bool active)
{
    if (active_ == active) return;
    active_ = active;
    if (!active) {
        ++policyGeneration_;
        ++timeGeneration_;
        ++listGeneration_;
        ++catalogGeneration_;
        ++requestGeneration_;
        policy_.clear();
        requestedZone_.clear();
        previousZone_.clear();
        action_ = Action::Browse;
        busy_ = writingZone_ = false;
        timeAvailable_ = listAvailable_ = false;
        if (!files_.files().isEmpty()) files_.removePaths(files_.files());
        if (!files_.directories().isEmpty()) files_.removePaths(files_.directories());
    }
    emit changed();
    if (active) refresh();
}

void SystemTimeZone::setLocaleName(const QString &localeName)
{
    if (localeName_ == localeName) return;
    localeName_ = localeName;
    emit changed();
    if (active_) rebuildCatalog();
}

void SystemTimeZone::refresh()
{
    if (!active_ || busy_) return;
    errorText_.clear();
    readTime();
    readPolicy();
    loadCatalog();
    emit changed();
}

void SystemTimeZone::loadCatalog()
{
    const auto generation = ++listGeneration_;
    const auto list = QDBusMessage::createMethodCall(timeService, timePath, timeService, QStringLiteral("ListTimezones"));
    request<QStringList>(this, system_, list, [this, generation](const auto &reply) {
        if (generation != listGeneration_) return;
        listAvailable_ = !reply.isError() && !reply.value().isEmpty() && reply.value().size() <= 4096;
        zoneIds_ = listAvailable_ ? reply.value() : QStringList{};
        rebuildCatalog();
        emit changed();
    });
}

void SystemTimeZone::rebuildCatalog()
{
    const auto generation = ++catalogGeneration_;
    auto *worker = new QFutureWatcher<TimeZoneCatalog>(this);
    connect(worker, &QFutureWatcher<TimeZoneCatalog>::finished, this, [this, worker, generation] {
        worker->deleteLater();
        if (generation != catalogGeneration_) return;
        catalog_ = worker->result();
        ++revision_;
        emit catalogChanged();
        emit changed();
    });
    worker->setFuture(QtConcurrent::run([ids = zoneIds_, name = localeName_]() mutable {
        // Keep browsing possible with installed tzdata during a service outage.
        if (ids.isEmpty()) {
            for (const auto &id : QTimeZone::availableTimeZoneIds())
                ids.append(QString::fromLatin1(id));
        }
        return TimeZoneCatalog(ids, name.isEmpty() ? QLocale::system() : QLocale(name));
    }));
}

QVariantList SystemTimeZone::search(const QString &text) const
{
    return catalog_.search(text, QDateTime::currentDateTimeUtc());
}

QVariantMap SystemTimeZone::preview(const QString &id) const
{
    return catalog_.preview(id, QDateTime::currentDateTimeUtc());
}

QVariantMap SystemTimeZone::zoneAt(double latitude, double longitude) const
{
    return catalog_.zoneAt(latitude, longitude);
}

void SystemTimeZone::invalidateTime()
{
    if (!active_) return;
    if (busy_)
        timeInvalidated_ = true;
    else
        readTime();
}

void SystemTimeZone::timeChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated)
{
    if (interface == timeService
        && (changed.contains(QStringLiteral("Timezone")) || invalidated.contains(QStringLiteral("Timezone"))))
        invalidateTime();
}

void SystemTimeZone::policyChanged()
{
    if (!active_) return;
    if (busy_ && !writingZone_)
        policyInvalidated_ = true;
    else
        readPolicy();
}

void SystemTimeZone::readTime(bool verifyWrite)
{
    timeInvalidated_ = false;
    if (files_.directories().isEmpty()) files_.addPath(QStringLiteral("/etc"));
    if (files_.files().isEmpty()) files_.addPath(localtime);
    const auto generation = ++timeGeneration_;
    auto get = QDBusMessage::createMethodCall(timeService, timePath, properties, QStringLiteral("Get"));
    get << timeService << QStringLiteral("Timezone");
    request<QDBusVariant>(this, system_, get, [this, generation, verifyWrite](const auto &reply) {
        if (generation != timeGeneration_) return;
        const auto value = reply.isError() ? QVariant{} : reply.value().variant();
        timeAvailable_ = value.metaType().id() == QMetaType::QString && !value.toString().isEmpty()
            && value.toString().size() <= 255;
        currentZone_ = timeAvailable_ ? value.toString() : QString::fromUtf8(QTimeZone::systemTimeZoneId());
        if (!busy_) {
            emit changed();
            return;
        }
        if (verifyWrite) {
            const auto zone = requestedZone_;
            if (!timeInvalidated_ && timeAvailable_ && currentZone_ == zone) {
                finish();
                emit applied(zone);
            } else {
                finish(errorText_.isEmpty() ? tr("The system did not confirm the selected time zone.") : errorText_);
            }
        } else if (timeInvalidated_ || !timeAvailable_ || previousZone_ != currentZone_) {
            finish(tr("The current time zone changed or is unavailable. Check it before applying."));
        } else {
            readPolicy();
        }
    });
}

void SystemTimeZone::readPolicy()
{
    policyInvalidated_ = false;
    const auto generation = ++policyGeneration_;
    request<QVariantMap>(this, session_, configRequest(QStringLiteral("GetTimeZoneStatus")), [this, generation](const auto &reply) {
        if (generation != policyGeneration_) return;
        policy_ = !reply.isError() && validPolicy(reply.value()) ? reply.value() : QVariantMap{};
        if (!busy_ || writingZone_) {
            emit changed();
            return;
        }
        if (!automaticAvailable()) {
            finish(tr("Could not verify automatic time zone settings. Reconnect and try again."));
            return;
        }
        if ((action_ == Action::Manual || action_ == Action::Confirm)
            && (timeInvalidated_ || policyInvalidated_ || (!policyWritten_ && automatic() != automaticAtRequest_))) {
            finish(tr("Time zone settings changed. Review the current settings and try again."));
            return;
        }
        if (action_ == Action::Manual) {
            if (automatic() && !policyWritten_)
                changePolicy(false);
            else if (automatic())
                finish(tr("Turn off automatic time zones before choosing a zone manually."));
            else
                writeTimeZone();
        } else if (action_ == Action::Confirm) {
            if (automatic() && hasLocation() && automaticStatus() == "confirmation-required" && proposedZone() == requestedZone_)
                writeTimeZone();
            else
                finish(tr("The detected time zone changed. Review the new location before confirming."));
        } else if (action_ == Action::Retry || automatic() == (action_ == Action::Enable)) {
            finish();
        } else {
            finish(tr("The automatic time zone setting was not saved."));
        }
    });
}

void SystemTimeZone::setAutomatic(bool enabled)
{
    if (enabled != automatic()) begin(enabled ? Action::Enable : Action::Disable);
}

void SystemTimeZone::retryLocation()
{
    if (automatic()) begin(Action::Retry);
}

void SystemTimeZone::applyZone(const QString &id)
{
    begin(Action::Manual, id);
}

void SystemTimeZone::confirmDetectedZone()
{
    if (automatic() && automaticStatus() == "confirmation-required" && hasLocation())
        begin(Action::Confirm, proposedZone());
}

void SystemTimeZone::begin(Action action, const QString &id)
{
    if (!active_ || busy_ || !automaticAvailable()) return;
    const bool changeZone = action == Action::Manual || action == Action::Confirm;
    if (changeZone && (!systemAvailable() || !catalog_.contains(id))) {
        errorText_ = tr("Select an installed time zone before applying.");
        emit changed();
        return;
    }
    ++requestGeneration_;
    ++timeGeneration_;
    ++policyGeneration_;
    action_ = action;
    requestedZone_ = id;
    previousZone_ = currentZone_;
    automaticAtRequest_ = automatic();
    errorText_.clear();
    busy_ = true;
    policyWritten_ = false;
    if (changeZone)
        readTime();
    else
        changePolicy(action == Action::Enable);
    emit changed();
}

void SystemTimeZone::changePolicy(bool enabled)
{
    auto message = configRequest(action_ == Action::Retry ? QStringLiteral("RetryAutomaticTimeZone")
                                                         : QStringLiteral("SetAutomaticTimeZone"));
    if (action_ != Action::Retry) message << enabled;
    policyWritten_ = true;
    const auto generation = requestGeneration_;
    request<qulonglong>(this, session_, message, [this, generation](const auto &reply) {
        if (generation != requestGeneration_) return;
        if (reply.isError()) {
            finish(reply.error().name().endsWith(".TimeZoneBusy")
                ? tr("An automatic change is in progress. Wait for it to finish and try again.")
                : tr("Could not update automatic time zone settings."));
        } else {
            readPolicy();
        }
    });
}

void SystemTimeZone::writeTimeZone()
{
    if (requestedZone_ == currentZone_) {
        const auto zone = currentZone_;
        finish();
        emit applied(zone);
        return;
    }
    writingZone_ = true;
    auto message = QDBusMessage::createMethodCall(timeService, timePath, timeService, QStringLiteral("SetTimezone"));
    message.setInteractiveAuthorizationAllowed(true);
    message << requestedZone_ << true;
    const auto generation = requestGeneration_;
    request<void>(this, system_, message, [this, generation](const auto &reply) {
        if (generation != requestGeneration_) return;
        if (reply.isError()) errorText_ = writeError(reply.error());
        // A timeout does not tell us whether timedated made the change.
        // Verify the effective zone for every reply and never replay a write.
        readTime(true);
    }, 120000);
    emit changed();
}

void SystemTimeZone::finish(const QString &error)
{
    ++requestGeneration_;
    busy_ = false;
    writingZone_ = false;
    action_ = Action::Browse;
    errorText_ = error;
    if (timeInvalidated_) readTime();
    readPolicy();
    emit changed();
}

} // namespace HyprShelld
