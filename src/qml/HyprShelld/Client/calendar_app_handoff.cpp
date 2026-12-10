#include <gio/gdesktopappinfo.h>
#include "calendar_app_handoff.h"
#include "application/first_party_application_gate.h"
#include "application/calendar_app_preference.h"

#include <QFutureWatcher>
#include <QTimer>
#include <QtConcurrentRun>

#include <algorithm>

namespace HyprShelld {
namespace {
const QString nativeId = QString::fromLatin1(firstPartyApplicationDescriptor(FirstPartyApplication::Calendard).desktopId);

QString launch(const QString &id, const QString &day)
{
    if (id == nativeId) {
        QString error;
        if (!launchCalendardDate(QDBusConnection::sessionBus(), day, error))
            return error.isEmpty() ? CalendarAppHandoff::tr("Calendard could not open.") : error;
        return {};
    }
    g_autoptr(GDesktopAppInfo) app = g_desktop_app_info_new(id.toUtf8().constData());
    if (!app || !g_app_info_launch(G_APP_INFO(app), nullptr, nullptr, nullptr))
        return CalendarAppHandoff::tr("The default calendar could not open.");
    return {};
}
} // namespace

CalendarAppHandoff::CalendarAppHandoff(QObject *parent) : QObject(parent)
{
    monitor_ = g_app_info_monitor_get();
    g_signal_connect(monitor_, "changed", G_CALLBACK(+[](GAppInfoMonitor *, gpointer data) {
        auto *self = static_cast<CalendarAppHandoff *>(data);
        QTimer::singleShot(0, self, &CalendarAppHandoff::refresh);
    }), this);
}

CalendarAppHandoff::~CalendarAppHandoff()
{
    g_signal_handlers_disconnect_by_data(monitor_, this);
    g_object_unref(monitor_);
}

void CalendarAppHandoff::clearRequest()
{
    ++generation_;
    busy_ = false;
    errorText_.clear();
}

void CalendarAppHandoff::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    clearRequest();
    updateRoute();
    emit changed();
}

void CalendarAppHandoff::setCalendardEnabled(bool enabled)
{
    if (calendardEnabled_ == enabled)
        return;
    calendardEnabled_ = enabled;
    updateRoute();
    emit changed();
}

void CalendarAppHandoff::setSelectedDay(const QString &day)
{
    if (selectedDay_ == day)
        return;
    selectedDay_ = day;
    clearRequest();
    emit changed();
}

void CalendarAppHandoff::updateRoute()
{
    const auto preference = active_ ? resolveCalendarApp(calendardEnabled_) : CalendarAppPreference{};
    desktopId_ = preference.desktopId;
    route_ = desktopId_.isEmpty() ? QStringLiteral("choose")
        : desktopId_ == nativeId ? QStringLiteral("calendard") : QStringLiteral("external");
    choices_.clear();
    if (active_ && route_ == QStringLiteral("choose")) {
        for (auto i = preference.handlers.cbegin(); i != preference.handlers.cend(); ++i)
            choices_.append(QVariantMap{{QStringLiteral("id"), i.key()}, {QStringLiteral("name"), i.value()}});
        std::stable_sort(choices_.begin(), choices_.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value(QStringLiteral("name")).toString()
                .localeAwareCompare(b.toMap().value(QStringLiteral("name")).toString()) < 0;
        });
    }
}

void CalendarAppHandoff::refresh()
{
    if (!active_)
        return;
    updateRoute();
    emit changed();
}

void CalendarAppHandoff::openDay(const QString &date)
{
    if (!active_ || busy_ || date != selectedDay_ || !isCalendardDate(date))
        return;
    const QString displayedId = desktopId_;
    updateRoute();
    errorText_.clear();
    if (desktopId_.isEmpty() || desktopId_ != displayedId) {
        if (desktopId_ != displayedId)
            errorText_ = tr("Your default calendar changed. Review it and try again.");
        emit changed();
        return;
    }
    busy_ = true;
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, generation = generation_] {
        const auto error = watcher->result();
        watcher->deleteLater();
        if (generation != generation_)
            return;
        busy_ = false;
        errorText_ = error;
        updateRoute();
        emit changed();
        if (error.isEmpty())
            emit opened();
    });
    watcher->setFuture(QtConcurrent::run(launch, desktopId_, date));
    emit changed();
}

void CalendarAppHandoff::choose(const QString &id)
{
    if (!active_ || busy_)
        return;
    updateRoute();
    if (route_ != QStringLiteral("choose")) {
        emit changed();
        return;
    }
    errorText_ = saveCalendarAppPreference(id);
    if (errorText_.isEmpty()) {
        updateRoute();
        if (desktopId_ == id) {
            errorText_.clear();
            emit changed();
            emit choiceSaved();
            return;
        }
        errorText_ = tr("Another desktop preference still selects the default calendar.");
    }
    emit changed();
}
} // namespace HyprShelld
