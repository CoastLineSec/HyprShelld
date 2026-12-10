#include "manual_clock.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QTimeZone>
#include <QUuid>

#include <ctime>
#include <utility>

namespace HyprShelld {
namespace {

const QString timedate = QStringLiteral("org.freedesktop.timedate1");
const QString timePath = QStringLiteral("/org/freedesktop/timedate1");
constexpr qint64 draftLifetime = 5 * 60 * 1000;
constexpr qint64 observationTolerance = 2000;

qint64 bootTimeMs()
{
    // Include time spent asleep, even if the wall clock is reset on resume.
    timespec value{};
    if (clock_gettime(CLOCK_BOOTTIME, &value) != 0) return -1;
    return value.tv_sec * 1000 + value.tv_nsec / 1000000;
}

QDBusMessage policyRequest(const QString &method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.PolicyKit1"),
        QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
        QStringLiteral("org.freedesktop.PolicyKit1.Authority"), method);
}

bool authorized(const QDBusMessage &reply)
{
    if (reply.type() != QDBusMessage::ReplyMessage || reply.signature() != "(bba{ss})") return false;
    const auto result = reply.arguments().value(0).value<QDBusArgument>();
    bool allowed = false, challenge = false;
    QMap<QString, QString> details;
    result.beginStructure();
    result >> allowed >> challenge >> details;
    result.endStructure();
    return allowed && !challenge;
}

QString offsetLabel(const QDateTime &time)
{
    const int seconds = time.offsetFromUtc();
    const int minutes = qAbs(seconds) / 60;
    return QStringLiteral("UTC%1%2:%3").arg(seconds < 0 ? u'-' : u'+')
        .arg(minutes / 60, 2, 10, u'0').arg(minutes % 60, 2, 10, u'0');
}

QString staleMessage()
{
    return ManualClock::tr("The clock, date or time settings changed. Reopen the editor to review the current time.");
}

QString unconfirmedMessage()
{
    return ManualClock::tr("Couldn’t confirm the clock change. Check the current date and time before trying again.");
}

} // namespace

ManualClock::ManualClock(QObject *parent)
    : ManualClock(QDBusConnection::systemBus(), bootTimeMs, parent)
{
}

ManualClock::ManualClock(QDBusConnection bus, std::function<qint64()> elapsedMs, QObject *parent)
    : QObject(parent), bus_(std::move(bus)), elapsedMs_(std::move(elapsedMs))
{
    qDBusRegisterMetaType<QMap<QString, QString>>();
    expiry_.setSingleShot(true);
    connect(&expiry_, &QTimer::timeout, this, [this] {
        close(tr("This edit expired. Reopen the editor to start from the current time."));
    });
    bus_.connect(timedate, timePath, QStringLiteral("org.freedesktop.DBus.Properties"),
                 QStringLiteral("PropertiesChanged"), this, SLOT(systemChanged(QString,QVariantMap,QStringList)));
}

ManualClock::~ManualClock()
{
    cancelAuthorization();
}

void ManualClock::setActive(bool active)
{
    if (active_ == active) return;
    active_ = active;
    if (!active_) cancel();
    emit activeChanged();
}

void ManualClock::systemChanged(const QString &interface, const QVariantMap &values, const QStringList &invalidated)
{
    if (interface != timedate || phase_ == Phase::Closed || phase_ == Phase::Writing || phase_ == Phase::Verifying)
        return;
    for (const auto &key : {"Timezone", "NTP"}) {
        if (values.contains(key) || invalidated.contains(key)) {
            close(staleMessage());
            return;
        }
    }
}

void ManualClock::begin()
{
    if (!active_ || phase_ != Phase::Closed) return;
    error_.clear();
    read(Phase::Opening);
    emit changed();
}

void ManualClock::cancel()
{
    // A dispatched write cannot be recalled. Always finish its readback.
    if (phase_ != Phase::Writing && phase_ != Phase::Verifying) close();
}

void ManualClock::close(const QString &message)
{
    ++generation_;
    expiry_.stop();
    cancelAuthorization();
    phase_ = Phase::Closed;
    error_ = message;
    validation_.clear();
    offsets_.clear();
    occurrence_ = -1;
    target_ = {};
    emit changed();
}

void ManualClock::setDate(int year, int month, int day)
{
    if (phase_ != Phase::Editing) return;
    year_ = year;
    month_ = month;
    day_ = day;
    occurrence_ = -1;
    validate();
    emit changed();
}

void ManualClock::setTime(int hour, int minute, int second)
{
    if (phase_ != Phase::Editing) return;
    hour_ = hour;
    minute_ = minute;
    second_ = second;
    occurrence_ = -1;
    validate();
    emit changed();
}

void ManualClock::selectOccurrence(int index)
{
    if (phase_ != Phase::Editing || offsets_.size() != 2 || index < -1 || index > 1) return;
    occurrence_ = index;
    validate();
    emit changed();
}

void ManualClock::validate()
{
    target_ = {};
    validation_.clear();
    offsets_.clear();
    const QDate date(year_, month_, day_);
    const QTime time(hour_, minute_, second_);
    if (!date.isValid() || year_ < 1970 || year_ > 9999 || !time.isValid()) {
        validation_ = tr("Choose a valid date and time.");
        return;
    }
    const QTimeZone zone(zoneId_.toUtf8());
    using Resolution = QDateTime::TransitionResolution;
    const QDateTime first(date, time, zone, Resolution::PreferBefore);
    const QDateTime second(date, time, zone, Resolution::PreferAfter);
    if (!first.isValid() || !second.isValid() || first.date() != date || second.date() != date
        || first.time() != time || second.time() != time) {
        validation_ = tr("The clock skips this local time in %1. Choose another time.").arg(zoneId_);
        return;
    }
    if (first != second) {
        offsets_ = {offsetLabel(first), offsetLabel(second)};
        if (occurrence_ < 0) {
            validation_ = tr("This time occurs twice. Choose which occurrence to use.");
            return;
        }
    }
    target_ = occurrence_ == 1 ? second : first;
    if (target_.toSecsSinceEpoch() <= 0) {
        target_ = {};
        validation_ = tr("Choose a later date and time.");
    }
}

bool ManualClock::canApply() const
{
    return phase_ == Phase::Editing && target_.isValid()
        && target_.toSecsSinceEpoch() != original_.toSecsSinceEpoch();
}

void ManualClock::apply()
{
    if (!canApply()) return;
    requestedMs_ = target_.toMSecsSinceEpoch();
    read(Phase::Checking);
    emit changed();
}

void ManualClock::read(Phase phase)
{
    phase_ = phase;
    const auto generation = ++generation_;
    const auto started = elapsedMs_();
    auto message = QDBusMessage::createMethodCall(timedate, timePath,
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    message << timedate;
    auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(message, 5000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation, started] {
        const QDBusPendingReply<QVariantMap> reply = *call;
        call->deleteLater();
        if (generation != generation_) return;
        const auto now = elapsedMs_();
        if (reply.isError() || started < 0 || now < started || now - started > observationTolerance) {
            close(phase_ == Phase::Verifying ? unconfirmedMessage()
                  : tr("Couldn’t read the current clock settings. Try again."));
            return;
        }
        observe(reply.value(), now);
    });
}

void ManualClock::observe(const QVariantMap &snapshot, qint64 now)
{
    const auto ntp = snapshot.value("NTP");
    const auto zone = snapshot.value("Timezone");
    const auto timestamp = snapshot.value("TimeUSec");
    if (ntp.metaType().id() != QMetaType::Bool || zone.metaType().id() != QMetaType::QString
        || timestamp.metaType().id() != QMetaType::ULongLong || zone.toString().size() > 255
        || !QTimeZone::isTimeZoneIdAvailable(zone.toString().toUtf8())) {
        close(phase_ == Phase::Verifying ? unconfirmedMessage() : tr("The system returned incomplete clock information."));
        return;
    }
    const auto local = QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(timestamp.toULongLong() / 1000),
                                                     QTimeZone(zone.toString().toUtf8()));
    if (phase_ == Phase::Verifying) {
        const auto delta = local.toMSecsSinceEpoch() - requestedMs_;
        if (!error_.isEmpty() || ntp.toBool() || zone.toString() != zoneId_
            || sentAt_ < 0 || now < sentAt_ || now - sentAt_ > 5000
            || delta < 0 || delta > now - sentAt_ + 100) {
            close(error_.isEmpty() ? unconfirmedMessage() : error_);
        } else {
            close();
            emit applied();
        }
        return;
    }
    if (ntp.toBool()) {
        close(tr("Turn off automatic time before setting the clock manually."));
        return;
    }
    if (!local.isValid() || local.date().year() < 1970 || local.date().year() > 9999) {
        close(tr("The current date is outside the supported range."));
        return;
    }
    if (phase_ == Phase::Opening) {
        zoneId_ = zone.toString();
        original_ = local;
        openedAt_ = now;
        year_ = local.date().year();
        month_ = local.date().month();
        day_ = local.date().day();
        hour_ = local.time().hour();
        minute_ = local.time().minute();
        second_ = local.time().second();
        occurrence_ = -1;
        phase_ = Phase::Editing;
        expiry_.start(draftLifetime);
        validate();
        emit changed();
        return;
    }
    const auto age = now - openedAt_;
    const auto originalOffsets = offsets_;
    validate();
    if (age < 0 || age >= draftLifetime || zone.toString() != zoneId_
        || local.date() != original_.date() || local.offsetFromUtc() != original_.offsetFromUtc()
        || qAbs(original_.msecsTo(local) - age) > observationTolerance
        || !target_.isValid() || target_.toMSecsSinceEpoch() != requestedMs_ || offsets_ != originalOffsets) {
        close(staleMessage());
        return;
    }
    if (phase_ == Phase::Checking) authorize();
    else write();
}

void ManualClock::authorize()
{
    // SetTime applies an absolute value after authentication. Obtain permission
    // first so we can still abandon a stale edit after a slow desktop prompt.
    phase_ = Phase::Authorizing;
    cancellationId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QDBusArgument subject;
    subject.beginStructure();
    subject << QStringLiteral("system-bus-name") << QVariantMap{{"name", bus_.baseService()}};
    subject.endStructure();
    auto message = policyRequest(QStringLiteral("CheckAuthorization"));
    message.setInteractiveAuthorizationAllowed(true);
    message << QVariant::fromValue(subject) << QStringLiteral("org.freedesktop.timedate1.set-time")
            << QVariant::fromValue(QMap<QString, QString>{}) << uint(1) << cancellationId_;
    const auto generation = ++generation_;
    auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(message, 120000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation] {
        const auto reply = call->reply();
        call->deleteLater();
        if (generation != generation_) return;
        if (reply.type() != QDBusMessage::ErrorMessage) cancellationId_.clear();
        if (!authorized(reply)) {
            close(tr("The clock change wasn’t authorized. Check your desktop authentication agent and try again."));
            return;
        }
        read(Phase::Rechecking);
    });
}

void ManualClock::cancelAuthorization()
{
    if (cancellationId_.isEmpty()) return;
    auto message = policyRequest(QStringLiteral("CancelCheckAuthorization"));
    message.setAutoStartService(false);
    message << std::exchange(cancellationId_, QString{});
    bus_.send(message);
}

void ManualClock::write()
{
    expiry_.stop();
    phase_ = Phase::Writing;
    sentAt_ = elapsedMs_();
    auto message = QDBusMessage::createMethodCall(timedate, timePath, timedate, QStringLiteral("SetTime"));
    message.setInteractiveAuthorizationAllowed(false);
    message << (requestedMs_ * 1000) << false << false;
    auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(message, 5000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call] {
        const QDBusPendingReply<> reply = *call;
        call->deleteLater();
        if (reply.isError()) {
            const auto error = reply.error();
            if (error.type() == QDBusError::AccessDenied || error.name().endsWith(".InteractiveAuthorizationRequired"))
                error_ = tr("The system denied the clock change. Check your authorization before trying again.");
            else if (error.type() == QDBusError::InvalidArgs)
                error_ = tr("The system rejected that date and time. Check that the date is supported.");
            else
                error_ = unconfirmedMessage();
        }
        read(Phase::Verifying);
    });
}

} // namespace HyprShelld
