#include "file_preferences.h"
#include "file_session.h"
#include "secret_paths.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <utility>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr int MaxFolders = 256;
constexpr int MaxBytes = 2 * 1024 * 1024;
const QVariantMap defaults{
    {"secretEnabled", false}, {"secretSidebar", false}, {"secretIdle", 10},
    {"startup", "home"}, {"startupFolder", ""}, {"split", false}, {"splitOrientation", "auto"},
    {"view", "list"}, {"sort", "name"}, {"descending", false}, {"foldersFirst", true}, {"zoom", 100},
    {"size", true}, {"modified", true}, {"type", false}, {"owner", false}, {"permissions", false},
    {"remember", false}, {"singleClick", false}, {"searchType", "any"}, {"searchDate", "any"},
    {"thumbnails", true}, {"images", true}, {"videos", true}, {"imageLimit", 96}, {"videoLimit", 65536}
};

bool valid(const QVariantMap &input, bool folder)
{
    static const QHash<QString, QStringList> choices{
        {"startup", {"home", "folder", "restore"}}, {"splitOrientation", {"auto", "horizontal", "vertical"}},
        {"view", {"list", "grid", "columns", "gallery"}}, {"sort", {"name", "modified", "size"}},
        {"searchType", {"any", "folder", "image", "video", "audio", "document", "archive"}},
        {"searchDate", {"any", "today", "week", "month", "year"}}
    };
    static const QStringList perFolder{"view", "sort", "descending", "zoom", "foldersFirst",
                                       "size", "modified", "type", "owner", "permissions"};
    for (auto it = input.cbegin(); it != input.cend(); ++it) {
        const auto &key = it.key();
        const auto &value = it.value();
        if (!defaults.contains(key) || (folder && !perFolder.contains(key)))
            return false;
        if (key == "startupFolder") {
            const auto path = value.toString();
            if (value.typeId() != QMetaType::QString || (!path.isEmpty() &&
                (!path.startsWith('/') || path.size() > 4096 || path.contains(QChar::Null))))
                return false;
        } else if (choices.contains(key)) {
            if (value.typeId() != QMetaType::QString || !choices.value(key).contains(value.toString()))
                return false;
        } else if (defaults.value(key).typeId() == QMetaType::Int) {
            const double number = QJsonValue::fromVariant(value).toDouble(-1);
            const int max = key == "zoom" ? 200 : key == "secretIdle" ? 120 : defaults.value(key).toInt();
            if (!(number >= 1 && number <= max) || int(number) != number
                || (key == "zoom" && (number < 75 || int(number) % 25)))
                return false;
        } else if (value.typeId() != QMetaType::Bool) {
            return false;
        }
    }
    return true;
}
}

FilePreferences::FilePreferences(QObject *parent, DocumentScope scope)
    : QObject(parent), scope_(std::move(scope)), values_(defaults)
{
    const auto base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (QDir::isAbsolutePath(base))
        directory_ = base + "/hyprshelld/files";
    auto reload = [this] {
        QVariantMap values, folders;
        if (read(values, folders))
            publish(values, folders);
    };
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, reload);
    reload();
}

bool FilePreferences::fail(const QString &message)
{
    if (error_ != message) {
        error_ = message;
        emit errorChanged();
    }
    return false;
}

void FilePreferences::clearError() { fail({}); }

bool FilePreferences::read(QVariantMap &values, QVariantMap &folders)
{
    values = defaults;
    folders.clear();
    const QFileInfo dir(directory_);
    if (directory_.isEmpty() || !QDir().mkpath(directory_, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)
        || dir.isSymLink() || !dir.isDir() || dir.ownerId() != ::geteuid()
        || (dir.permissions() & (QFile::WriteGroup | QFile::WriteOther)))
        return fail(tr("Files settings need a writable, private configuration folder."));
    if (!watcher_.directories().contains(directory_))
        watcher_.addPath(directory_);
    QFile file(directory_ + "/preferences.json");
    const QFileInfo info(file);
    if (!info.exists() && !info.isSymLink())
        return true;
    if (info.isSymLink() || !info.isFile() || info.ownerId() != ::geteuid()
        || !file.open(QIODevice::ReadOnly) || file.size() > MaxBytes)
        return fail(tr("Cannot read Files settings safely."));
    const auto root = QJsonDocument::fromJson(file.read(MaxBytes + 1)).object();
    const auto invalid = tr("Files settings are damaged or incompatible. Your changes have not been saved.");
    if (root.value("version").toInt() != 1 || !root.value("values").isObject() || !root.value("folders").isObject())
        return fail(invalid);
    values.insert(root.value("values").toObject().toVariantMap());
    folders = root.value("folders").toObject().toVariantMap();
    if (!valid(values, false) || folders.size() > MaxFolders)
        return fail(invalid);
    if (SecretPaths::protectedPath(values.value("startupFolder").toString())) {
        values["startup"] = "home";
        values["startupFolder"] = QString();
    }
    const SecretPaths::Snapshot privacy;
    folders.removeIf([&](auto entry) { return privacy.protects(entry.key()); });
    for (auto it = folders.cbegin(); it != folders.cend(); ++it) {
        if (!it.key().startsWith('/') || it.key().size() > 4096 || it.value().typeId() != QMetaType::QVariantMap
            || !valid(it.value().toMap(), true))
            return fail(invalid);
    }
    return true;
}

void FilePreferences::publish(const QVariantMap &values, const QVariantMap &folders)
{
    if (values_ != values || folders_ != folders) {
        values_ = values;
        folders_ = folders;
        emit changed();
    }
}

bool FilePreferences::update(Action action, const QVariantMap &changes, const QString &path)
{
    if (directory_.isEmpty())
        return fail(tr("Files settings are unavailable."));
    QLockFile lock(directory_ + "/preferences.lock");
    if (!lock.tryLock(100))
        return fail(tr("Files settings are busy. Try again."));
    QVariantMap values, folders;
    if (!read(values, folders))
        return false;
    const bool restoring = values.value("startup") == "restore";
    switch (action) {
    case Action::Defaults:
        if (!valid(changes, false))
            return fail(tr("This Files option is unavailable."));
        values.insert(changes);
        if ((changes.contains("startup") || changes.contains("startupFolder")) && values.value("startup") == "folder"
            && !FileSession::localFolder(values.value("startupFolder").toString()))
            return fail(tr("Choose an available local folder without hidden folders, links or extra mounts."));
        if (values.value("startup") != "folder")
            values["startupFolder"] = QString();
        break;
    case Action::Reset:
        values = defaults;
        break;
    case Action::Folder: {
        if (!values.value("remember").toBool() || !valid(changes, true) || SecretPaths::protectedPath(path)
            || !FileSession::localFolder(path))
            return fail(tr("Only local folders without hidden paths, links or extra mounts can remember a view."));
        if (folders.size() >= MaxFolders && !folders.contains(path))
            return fail(tr("The limit of 256 folder views has been reached. Reset unused views in Settings."));
        auto view = folders.value(path).toMap();
        view.insert(changes);
        folders.insert(path, view);
        break;
    }
    case Action::Remove: folders.remove(path); break;
    case Action::Clear: folders.clear(); break;
    }

    const auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"values", QJsonObject::fromVariantMap(values)},
                                                {"folders", QJsonObject::fromVariantMap(folders)}}).toJson(QJsonDocument::Compact);
    QSaveFile file(directory_ + "/preferences.json");
    if (bytes.size() > MaxBytes || !file.open(QIODevice::WriteOnly)
        || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) || file.write(bytes) != bytes.size()
        || !file.commit())
        return fail(tr("Cannot save Files settings."));
    const bool cleared = !restoring || values.value("startup") == "restore" || FileSession::clear();
    lock.unlock();
    clearError();
    publish(values, folders);
    if (!cleared)
        return fail(tr("Session restore is off, but the previous tab list could not be removed."));
    return true;
}

bool FilePreferences::apply(const QVariantMap &changes) { return update(Action::Defaults, changes); }
void FilePreferences::reset() { update(Action::Reset); }

bool FilePreferences::saveSession(const QVariantList &tabs, int current)
{
    // A Settings change can reach disk before the Files window gets its
    // filesystem notification. Recheck consent while holding the writer lock.
    if (directory_.isEmpty())
        return false;
    QLockFile lock(directory_ + "/preferences.lock");
    QVariantMap values, folders;
    if (!lock.tryLock(100) || !read(values, folders))
        return false;
    return values.value("startup") != "restore" || FileSession().save(values, tabs, current);
}

QVariantMap FilePreferences::forFolder(const QString &path) const
{
    auto result = values_;
    if (customized(path))
        result.insert(folders_.value(path).toMap());
    return result;
}

bool FilePreferences::customized(const QString &path) const
{
    return values_.value("remember").toBool() && folders_.contains(path);
}

bool FilePreferences::saveFolder(const QString &path, const QVariantMap &changes)
{
    return update(Action::Folder, changes, path);
}

void FilePreferences::resetFolder(const QString &path) { update(Action::Remove, {}, path); }
void FilePreferences::clearFolders() { update(Action::Clear); }

bool FilePreferences::chooseFolder(const QUrl &url)
{
    return apply({{"startup", "folder"}, {"startupFolder", url.toLocalFile()}});
}

void FilePreferences::openSecretFolder()
{
    if (!values_.value("secretEnabled").toBool()
        || !QProcess::startDetached(QStringLiteral(HYPRSHELLD_FILES_PATH), {"--secret-folder"}))
        fail(tr("Could not open Secret Folder. Check that Files is installed and enabled."));
}

void FilePreferences::openSettings()
{
    // Settings can own unapplied edits long after the last Files window closes.
    const auto arguments = DocumentScope::arguments("HyprShelld Settings", QStringLiteral(HYPRSHELLD_SETTINGS_PATH),
                                                    {"--route", "settings.components.files", "--anchor", "files"});
    if (!QProcess::startDetached(scope_.runner, arguments))
        fail(tr("Could not open Settings. Check the HyprShelld installation."));
}
} // namespace HyprShelld
