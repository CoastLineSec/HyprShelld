#include "application_preferences.h"
#include "application/mail_calendar_preferences.h"
#include <QProcess>

namespace HyprShelld {
CalendarApplicationPreferences::CalendarApplicationPreferences(ApplicationAvailabilityObserver *availability, QObject *parent)
    : QObject(parent), availability_(availability)
{
    connect(availability_, &ApplicationAvailabilityObserver::changed, this, &CalendarApplicationPreferences::changed);
    connect(&client_, &ComponentConfigClient::snapshotChanged, this, &CalendarApplicationPreferences::changed);
    connect(&client_, &ComponentConfigClient::availableChanged, this, &CalendarApplicationPreferences::changed);
    connect(&client_, &ComponentConfigClient::busyChanged, this, &CalendarApplicationPreferences::changed);
    connect(&client_, &ComponentConfigClient::lastErrorChanged, this, &CalendarApplicationPreferences::changed);
    // Observe the settled client state, not an intermediate signal while it is
    // clearing an old error or publishing the new snapshot and availability.
    connect(&client_, &ComponentConfigClient::busyChanged, this, &CalendarApplicationPreferences::checkSaved, Qt::QueuedConnection);
    connect(&client_, &ComponentConfigClient::snapshotChanged, this, &CalendarApplicationPreferences::checkSaved, Qt::QueuedConnection);
    connect(&client_, &ComponentConfigClient::availableChanged, this, &CalendarApplicationPreferences::checkSaved, Qt::QueuedConnection);
    connect(&client_, &ComponentConfigClient::lastErrorChanged, this, &CalendarApplicationPreferences::checkSaved, Qt::QueuedConnection);
    confirmationDeadline_.setSingleShot(true);
    confirmationDeadline_.setInterval(15000);
    connect(&confirmationDeadline_, &QTimer::timeout, this, [this] {
        failSave(tr("The preference save could not be confirmed. Reopen Preferences to check the saved values before retrying."));
    });
}
QString CalendarApplicationPreferences::weekStart() const
{ return availability_->state().settings.value(QStringLiteral("weekStart"), QStringLiteral("follow-region")).toString(); }
QString CalendarApplicationPreferences::defaultView() const
{ return availability_->state().settings.value(QStringLiteral("defaultView"), QStringLiteral("month")).toString(); }
int CalendarApplicationPreferences::defaultDurationMinutes() const
{ return availability_->state().settings.value(QStringLiteral("defaultDurationMinutes"), 60).toInt(); }
bool CalendarApplicationPreferences::available() const
{ return availability_->state().available && availability_->state().enabled && client_.available() && client_.catalogAvailable(); }
bool CalendarApplicationPreferences::busy() const { return client_.busy() || !pending_.isEmpty(); }
QString CalendarApplicationPreferences::errorMessage() const
{
    if (!error_.isEmpty()) return error_;
    if (!client_.lastErrorMessage().isEmpty()) return client_.lastErrorMessage();
    return availability_->state().error;
}
void CalendarApplicationPreferences::save(const QString &weekStart, int duration)
{
    save(weekStart, duration, defaultView());
}
void CalendarApplicationPreferences::save(const QString &weekStart, int duration, const QString &view)
{
    if (!available() || busy()) {
        error_ = tr("Preferences cannot be saved right now. Your choices have been kept.");
        emit changed();
        emit saveFailed();
        return;
    }
    if (!QStringList{QStringLiteral("follow-region"), QStringLiteral("monday"), QStringLiteral("sunday")}.contains(weekStart)
        || duration < 30 || duration > 120 || duration % 30 != 0
        || !QStringList{QStringLiteral("month"), QStringLiteral("week"), QStringLiteral("day"), QStringLiteral("agenda")}.contains(view)) {
        error_ = tr("Choose a valid calendar view, week start and event duration.");
        emit changed();
        emit saveFailed();
        return;
    }
    error_.clear();
    pending_ = {{QStringLiteral("weekStart"), weekStart}, {QStringLiteral("defaultDurationMinutes"), duration},
                {QStringLiteral("defaultView"), view}};
    confirmationDeadline_.start();
    client_.setComponentSettings(QString::fromLatin1(calendardId), availability_->state().packageDigest,
        pending_);
    checkSaved();
    emit changed();
}
QString CalendarApplicationPreferences::mailCalendarDestination() const
{
    return mailCalendarPreferences().value(QStringLiteral("destination")).toString();
}

void CalendarApplicationPreferences::openTimeSettings()
{
    if (!QProcess::startDetached(QStringLiteral(HYPRSHELLD_SETTINGS_EXECUTABLE_PATH), {QStringLiteral("--route"), QStringLiteral("settings.time")})) {
        error_ = tr("Could not open Time settings."); emit changed();
    }
}
void CalendarApplicationPreferences::openAccountsSettings()
{
    if (!QProcess::startDetached(QStringLiteral(HYPRSHELLD_SETTINGS_EXECUTABLE_PATH), {QStringLiteral("--route"), QStringLiteral("settings.online-accounts")})) {
        error_ = tr("Could not open Online Accounts settings."); emit changed();
    }
}
void CalendarApplicationPreferences::checkSaved()
{
    if (pending_.isEmpty() || client_.busy()) return;
    if (!client_.lastErrorMessage().isEmpty()) {
        failSave(client_.lastErrorMessage());
        return;
    }
    const auto settings = client_.snapshot().value(QStringLiteral("components")).toMap()
        .value(QString::fromLatin1(calendardId)).toMap().value(QStringLiteral("settings")).toMap();
    if (client_.available() && client_.lastErrorMessage().isEmpty() && settings == pending_) {
        pending_.clear();
        confirmationDeadline_.stop();
        emit changed();
        emit saved();
    }
}
void CalendarApplicationPreferences::failSave(const QString &message)
{
    if (pending_.isEmpty()) return;
    pending_.clear();
    confirmationDeadline_.stop();
    error_ = message;
    emit changed();
    emit saveFailed();
}
}
