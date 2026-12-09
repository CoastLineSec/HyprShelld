#include <gio/gdesktopappinfo.h>
#include "calendar_app_handoff.h"
#include "application/first_party_application_gate.h"
#include "config/launcher_favorites.h"

#include <QFile>
#include <QDir>
#include <QFutureWatcher>
#include <QMap>
#include <QTimer>
#include <QtConcurrentRun>

#include <algorithm>

namespace HyprShelld {
namespace {
constexpr auto mimeType = "text/calendar";
const QString nativeId = QString::fromLatin1(firstPartyApplicationDescriptor(FirstPartyApplication::Calendard).desktopId);

struct Preference {
    QStringList ids;
    QString userDesktopFile;
};

Preference readPreference()
{
    // GIO also returns an arbitrary supporting app when no default has been set.
    // Read the explicit preference so a fresh desktop can use Calendard, and a
    // removed preferred app can be repaired without launching an unrelated app.
    QStringList fileNames;
    for (const auto &desktop : qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower().split(':', Qt::SkipEmptyParts)) {
        if (!desktop.contains('/') && desktop != "." && desktop != "..")
            fileNames.append(desktop + QStringLiteral("-mimeapps.list"));
    }
    fileNames.append(QStringLiteral("mimeapps.list"));
    const QString userConfig = QString::fromUtf8(g_get_user_config_dir());
    QStringList directories{userConfig};
    for (const char *const *dir = g_get_system_config_dirs(); *dir; ++dir)
        directories.append(QString::fromUtf8(*dir));
    directories.append(QDir(QString::fromUtf8(g_get_user_data_dir())).filePath(QStringLiteral("applications")));
    for (const char *const *dir = g_get_system_data_dirs(); *dir; ++dir)
        directories.append(QDir(QString::fromUtf8(*dir)).filePath(QStringLiteral("applications")));
    for (const auto &dir : directories) {
        for (const auto &file : fileNames) {
            g_autoptr(GKeyFile) keyFile = g_key_file_new();
            if (!g_key_file_load_from_file(keyFile, QFile::encodeName(QDir(dir).filePath(file)).constData(),
                                           G_KEY_FILE_NONE, nullptr))
                continue;
            g_auto(GStrv) defaults = g_key_file_get_string_list(keyFile, "Default Applications", mimeType, nullptr, nullptr);
            if (!defaults || !defaults[0])
                continue;
            Preference result;
            if (dir == userConfig && file != fileNames.last())
                result.userDesktopFile = QDir(dir).filePath(file);
            for (auto **id = defaults; *id; ++id)
                result.ids.append(QString::fromUtf8(*id));
            return result;
        }
    }
    return {};
}

bool updateDesktopPreference(const Preference &preference, const QString &id)
{
    g_autoptr(GFile) file = g_file_new_for_path(QFile::encodeName(preference.userDesktopFile).constData());
    g_autofree char *contents = nullptr;
    g_autofree char *etag = nullptr;
    gsize length = 0;
    if (!g_file_load_contents(file, nullptr, &contents, &length, &etag, nullptr) || !etag)
        return false;
    g_autoptr(GKeyFile) keyFile = g_key_file_new();
    const auto flags = static_cast<GKeyFileFlags>(G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS);
    if (!g_key_file_load_from_data(keyFile, contents, length, flags, nullptr))
        return false;
    g_auto(GStrv) current = g_key_file_get_string_list(keyFile, "Default Applications", mimeType, nullptr, nullptr);
    QStringList currentIds;
    for (auto **item = current; item && *item; ++item)
        currentIds.append(QString::fromUtf8(*item));
    if (currentIds != preference.ids)
        return false;
    currentIds.removeAll(id);
    currentIds.prepend(id);
    g_autoptr(GStrvBuilder) builder = g_strv_builder_new();
    for (const auto &item : currentIds)
        g_strv_builder_add(builder, item.toUtf8().constData());
    g_auto(GStrv) ids = g_strv_builder_end(builder);
    g_key_file_set_string_list(keyFile, "Default Applications", mimeType, ids, currentIds.size());
    g_autofree char *updated = g_key_file_to_data(keyFile, &length, nullptr);
    return updated && g_file_replace_contents(file, updated, length, etag, false,
                                               G_FILE_CREATE_NONE, nullptr, nullptr, nullptr);
}

bool validId(const QString &id)
{
    return LauncherFavorites::isValidDesktopId(id) && !id.contains('/') && id.endsWith(QStringLiteral(".desktop"));
}

GDesktopAppInfo *loadDesktop(const QString &id)
{
    return validId(id) ? g_desktop_app_info_new(id.toUtf8().constData()) : nullptr;
}

bool supportsCalendar(GAppInfo *app, const QMap<QString, QString> &recommended, const QString &id)
{
    if (recommended.contains(id))
        return true;
    const auto *types = g_app_info_get_supported_types(app);
    return types && g_strv_contains(types, mimeType);
}

QMap<QString, QString> calendarHandlers()
{
    QMap<QString, QString> handlers;
    auto *apps = g_app_info_get_recommended_for_type(mimeType);
    for (auto *node = apps; node; node = node->next) {
        auto *app = G_APP_INFO(node->data);
        const auto id = QString::fromUtf8(g_app_info_get_id(app));
        if (validId(id) && id != nativeId && G_IS_DESKTOP_APP_INFO(app) && g_app_info_should_show(app))
            handlers.insert(id, QString::fromUtf8(g_app_info_get_display_name(app)));
    }
    g_list_free_full(apps, g_object_unref);
    return handlers;
}

QString preferredApp(const Preference &preference, const QMap<QString, QString> &handlers, bool calendardEnabled)
{
    if (preference.ids.isEmpty())
        return calendardEnabled ? nativeId : QString{};
    for (const auto &id : preference.ids) {
        if (id == nativeId)
            return calendardEnabled ? nativeId : QString{};
        g_autoptr(GDesktopAppInfo) desktop = loadDesktop(id);
        if (desktop && supportsCalendar(G_APP_INFO(desktop), handlers, id))
            return id;
    }
    return {};
}

QString launch(const QString &id, const QString &day)
{
    if (id == nativeId) {
        QString error;
        if (!launchCalendardDate(QDBusConnection::sessionBus(), day, error))
            return error.isEmpty() ? CalendarAppHandoff::tr("Calendard could not open.") : error;
        return {};
    }
    g_autoptr(GDesktopAppInfo) app = loadDesktop(id);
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
    const auto handlers = active_ ? calendarHandlers() : QMap<QString, QString>{};
    desktopId_ = active_ ? preferredApp(readPreference(), handlers, calendardEnabled_) : QString{};
    route_ = desktopId_.isEmpty() ? QStringLiteral("choose")
        : desktopId_ == nativeId ? QStringLiteral("calendard") : QStringLiteral("external");
    choices_.clear();
    if (active_ && route_ == QStringLiteral("choose")) {
        for (auto i = handlers.cbegin(); i != handlers.cend(); ++i)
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
    const auto preference = readPreference();
    g_autoptr(GDesktopAppInfo) app = loadDesktop(id);
    if (!app || !calendarHandlers().contains(id)) {
        errorText_ = tr("This calendar application is no longer available.");
    } else if (preference.userDesktopFile.isEmpty()
               ? !g_app_info_set_as_default_for_type(G_APP_INFO(app), mimeType, nullptr)
               : !updateDesktopPreference(preference, id)) {
        errorText_ = tr("The default calendar could not be saved.");
    } else {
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
