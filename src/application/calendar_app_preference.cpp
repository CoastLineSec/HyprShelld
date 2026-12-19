#include <gio/gdesktopappinfo.h>
#include "calendar_app_preference.h"
#include "mail_event.h"
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>
#include "first_party_application_gate.h"
#include "config/launcher_favorites.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>

#include <utility>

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

} // namespace

CalendarAppPreference resolveCalendarApp(bool calendardEnabled)
{
    auto handlers = calendarHandlers();
    const auto id = preferredApp(readPreference(), handlers, calendardEnabled);
    return {id, std::move(handlers)};
}

bool calendardIsDefault()
{
    return resolveCalendarApp(true).desktopId == nativeId;
}

QString reviewMailEvent(const QDBusConnection &bus, const QVariantMap &event, bool external)
{
    const auto id = resolveCalendarApp(true).desktopId;
    if (id.isEmpty() || (id == nativeId) == external)
        return QStringLiteral("Check your default calendar and reopen the message.");
    if (!external) {
        QString error;
        launchMailEvent(bus, event, error);
        return error;
    }

    // Hand the selected application a personal copy, never the original
    // invitation, meeting participants, alarms or untrusted attachments.
    const auto bytes = personalCalendarFile(event);
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    g_autoptr(GDesktopAppInfo) desktop = loadDesktop(id);
    if (!desktop || bytes.isEmpty() || runtime.isEmpty()
        || (!g_app_info_supports_files(G_APP_INFO(desktop)) && !g_app_info_supports_uris(G_APP_INFO(desktop))))
        return QStringLiteral("This calendar cannot open the event. Save the invitation instead.");
    QTemporaryFile file(QDir(runtime).filePath(QStringLiteral("hyprshelld-event-XXXXXX.ics")));
    if (!file.open() || file.write(bytes) != bytes.size() || !file.flush())
        return QStringLiteral("Cannot prepare a temporary calendar file.");
    file.close();
    g_autoptr(GFile) entry = g_file_new_for_path(QFile::encodeName(file.fileName()).constData());
    GList files{entry, nullptr, nullptr};
    if (!g_app_info_launch(G_APP_INFO(desktop), &files, nullptr, nullptr))
        return QStringLiteral("Cannot open this event in your default calendar.");
    file.setAutoRemove(false);
    QTimer::singleShot(120000, QCoreApplication::instance(), [path = file.fileName()] { QFile::remove(path); });
    return {};
}

QString saveCalendarAppPreference(const QString &id)
{
    const auto preference = readPreference();
    g_autoptr(GDesktopAppInfo) app = loadDesktop(id);
    if (!app || !calendarHandlers().contains(id))
        return QCoreApplication::translate("CalendarAppHandoff", "This calendar application is no longer available.");
    const bool saved = preference.userDesktopFile.isEmpty()
        ? g_app_info_set_as_default_for_type(G_APP_INFO(app), mimeType, nullptr)
        : updateDesktopPreference(preference, id);
    if (!saved)
        return QCoreApplication::translate("CalendarAppHandoff", "The default calendar could not be saved.");
    return {};
}
} // namespace HyprShelld
