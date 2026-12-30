#include "file_recovery.h"
#include "secret_paths.h"
#include "transfer_engine.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QScopeGuard>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QUuid>
#include <QtConcurrentRun>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

using Stat = struct stat;

struct Handle {
    explicit Handle(int fd = -1) : fd(fd) {}
    ~Handle() { if (fd >= 0) ::close(fd); }
    Q_DISABLE_COPY(Handle)
    int fd;
};

int directory(int parent, const QByteArray &name, bool sameMount = false)
{
    open_how how{};
    how.flags = O_RDONLY | O_CLOEXEC | O_DIRECTORY;
    how.resolve = RESOLVE_NO_SYMLINKS | (sameMount ? RESOLVE_NO_XDEV : 0);
    return int(::syscall(SYS_openat2, parent, name.constData(), &how, sizeof(how)));
}

bool inspect(int parent, const QByteArray &name, Stat &stat)
{
    return ::fstatat(parent, name.constData(), &stat, AT_SYMLINK_NOFOLLOW) == 0;
}

bool sameObject(const Stat &a, const Stat &b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

QString revision(const Stat &s)
{
    return Transfers::identity(s) + QStringLiteral(":%1:%2").arg(s.st_ctim.tv_sec).arg(s.st_ctim.tv_nsec);
}

bool validPath(const QString &path)
{
    return path.size() > 1 && path.startsWith('/') && path == QDir::cleanPath(path)
        && !path.contains(QChar::Null) && QFile::decodeName(QFile::encodeName(path)) == path;
}

bool contains(const QString &dir, const QString &path)
{
    return !dir.isEmpty() && (path == dir || path.startsWith(dir + '/'));
}

QString homeTrash()
{
    const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return validPath(data) ? data + "/Trash" : QString();
}

QString issue()
{
    return FileRecovery::tr("The item or its location changed. Refresh and review the selection.");
}

QString unavailable()
{
    return FileRecovery::tr("Trash is unavailable on this volume. Check its permissions and free space.");
}

QString eraseFailure()
{
    return FileRecovery::tr("Could not finish deleting. Check the remaining items, permissions and mounted folders.");
}

QString localTrash(const QString &volume)
{
    return QDir(volume).filePath(".Trash-" + QString::number(::geteuid()));
}

QString sharedTrash(const QString &volume)
{
    const auto base = QDir(volume).filePath(".Trash");
    Stat s{};
    if (::lstat(QFile::encodeName(base).constData(), &s) == 0
        && S_ISDIR(s.st_mode) && (s.st_mode & S_ISVTX))
        return base + '/' + QString::number(::geteuid());
    return {};
}

// Pin all three directories. A link in the Trash hierarchy must never
// redirect an operation into another location.
struct Bin {
    Handle root;
    Handle info;
    Handle files;
    // Both children are pinned on this mount by RESOLVE_NO_XDEV.
    Transfers::UndoMount mount;

    bool open(const QString &path, bool create)
    {
        if (!validPath(path))
            return false;
        const QFileInfo file(path);
        const auto parent = file.absolutePath();
        if (create && path == homeTrash() && !QDir().mkpath(parent))
            return false;
        const Handle container(directory(AT_FDCWD, QFile::encodeName(parent)));
        auto openPrivate = [create](int parentFd, const QByteArray &name, Handle &child) {
            if (create && ::mkdirat(parentFd, name.constData(), 0700) != 0 && errno != EEXIST)
                return false;
            child.fd = directory(parentFd, name, true);
            Stat s{};
            return child.fd >= 0 && ::fstat(child.fd, &s) == 0 && s.st_uid == ::geteuid()
                && !(s.st_mode & (S_IWGRP | S_IWOTH));
        };
        return container.fd >= 0 && openPrivate(container.fd, file.fileName().toUtf8(), root)
            && openPrivate(root.fd, "files", files) && openPrivate(root.fd, "info", info);
    }
};

QString binFor(const QString &parent, const Stat &source, QString &volume)
{
    const auto home = homeTrash();
    Stat data{};
    if (!home.isEmpty() && QDir().mkpath(QFileInfo(home).path())
        && ::stat(QFile::encodeName(QFileInfo(home).path()).constData(), &data) == 0
        && source.st_dev == data.st_dev)
        return home;

    volume = QStorageInfo(parent).rootPath();
    Stat top{};
    if (!QDir::isAbsolutePath(volume)
        || ::stat(QFile::encodeName(volume).constData(), &top) != 0 || top.st_dev != source.st_dev)
        return {};
    const auto shared = sharedTrash(volume);
    Bin bin;
    if (!shared.isEmpty() && bin.open(shared, true))
        return shared;
    return localTrash(volume);
}

void bindPayload(QVariantMap &record, const Stat &data)
{
    const auto payload = revision(data);
    record["payload"] = payload;
    record["id"] = record.value("root").toString() + '/' + record.value("key").toString() + '/'
        + record.value("metadata").toString() + '/' + payload;
}

// Match both the data and its trashinfo file. A new object using an old
// name never inherits a pending restore or permanent deletion.
QVariantMap readRecord(Bin &bin, const QString &root, const QString &volume, const QByteArray &key)
{
    const auto name = QFile::decodeName(key);
    const auto metadata = key + ".trashinfo";
    if (key.isEmpty() || key == "." || key == ".." || key.contains('/') || QFile::encodeName(name) != key)
        return {};
    Stat data{}, info{};
    if (!bin.mount.read(bin.files.fd, key, data) || !bin.mount.read(bin.info.fd, metadata, info)
        || !S_ISREG(info.st_mode) || info.st_uid != ::geteuid() || info.st_size > 16384)
        return {};
    const Handle fd(::openat(bin.info.fd, metadata.constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    Stat opened{};
    QFile file;
    if (fd.fd < 0 || ::fstat(fd.fd, &opened) != 0 || !sameObject(info, opened)
        || !file.open(fd.fd, QIODevice::ReadOnly) || file.readLine(128).trimmed() != "[Trash Info]")
        return {};
    QString relative, parent, deleted;
    const auto contents = file.read(16385);
    if (contents.size() > 16384)
        return {};
    for (auto line : contents.split('\n')) {
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.startsWith("Path=")) {
            const auto raw = QByteArray::fromPercentEncoding(line.mid(5));
            relative = QFile::decodeName(raw);
            if (QFile::encodeName(relative) != raw)
                return {};
        } else if (line.startsWith("DeletionDate=")) {
            deleted = QString::fromLatin1(line.mid(13)).trimmed();
        } else if (line.startsWith("X-HyprShelld-Parent=")) {
            parent = QString::fromLatin1(line.mid(20)).trimmed();
        }
    }
    if (relative.isEmpty() || (volume.isEmpty() && !relative.startsWith('/')))
        return {};
    const auto path = volume.isEmpty() ? relative : QDir(volume).filePath(relative);
    if (!validPath(path) || SecretPaths::Snapshot{}.excludes(path) || contains(root, path) || contains(path, root)
        || (!volume.isEmpty() && QDir(volume).relativeFilePath(path).startsWith("../"))
        || !QDateTime::fromString(deleted, Qt::ISODate).isValid())
        return {};
    QVariantMap record{{"path", path}, {"name", QFileInfo(path).fileName()}, {"folder", bool(S_ISDIR(data.st_mode))},
                       {"deleted", deleted}, {"root", root}, {"volume", volume}, {"key", name},
                       {"parent", parent}, {"metadata", revision(info)}};
    bindPayload(record, data);
    return record;
}

struct Result {
    QStringList volumes;
    QVariantList items;
    QVariantList undo;
    QHash<QString, Stat> links;
    QString error;

    void list(const QString &root, const QString &volume)
    {
        Bin bin;
        if (root.isEmpty() || SecretPaths::protectedPath(root) || !QFileInfo::exists(root))
            return;
        if (!bin.open(root, false)) {
            if (error.isEmpty())
                error = unavailable();
            return;
        }
        const int fd = ::dup(bin.info.fd);
        DIR *stream = ::fdopendir(fd);
        if (!stream) {
            if (fd >= 0)
                ::close(fd);
            if (error.isEmpty())
                error = unavailable();
            return;
        }
        auto close = qScopeGuard([&] { ::closedir(stream); });
        while (const auto *entry = ::readdir(stream)) {
            const QByteArray name(entry->d_name);
            if (!name.endsWith(".trashinfo"))
                continue;
            const auto record = readRecord(bin, root, volume, name.chopped(10));
            if (!record.isEmpty())
                items.append(record);
        }
    }

    void scan()
    {
        list(homeTrash(), {});
        for (const auto &volume : std::as_const(volumes)) {
            list(sharedTrash(volume), volume);
            list(localTrash(volume), volume);
        }
        std::sort(items.begin(), items.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value("deleted").toString() > b.toMap().value("deleted").toString();
        });
    }
};

// Open each child relative to the verified parent, refuse mount crossings
// and remove links themselves. Never descend through a symbolic link.
bool removeItem(int parent, const QByteArray &name, const Stat &expected, int depth = 0)
{
    Stat current{};
    if (depth > 256 || !inspect(parent, name, current) || revision(current) != revision(expected))
        return false;
    if (!S_ISDIR(current.st_mode))
        return ::unlinkat(parent, name.constData(), 0) == 0;
    const Handle child(directory(parent, name, true));
    if (child.fd < 0 || ::fstat(child.fd, &current) != 0 || !sameObject(current, expected))
        return false;
    const int fd = ::dup(child.fd);
    DIR *stream = ::fdopendir(fd);
    if (!stream) {
        if (fd >= 0)
            ::close(fd);
        return false;
    }
    auto close = qScopeGuard([&] { ::closedir(stream); });
    while (const auto *entry = ::readdir(stream)) {
        const QByteArray nested(entry->d_name);
        if (nested == "." || nested == "..")
            continue;
        Stat inside{};
        if (!inspect(child.fd, nested, inside) || !removeItem(child.fd, nested, inside, depth + 1))
            return false;
    }
    return inspect(parent, name, current) && sameObject(current, expected)
        && ::unlinkat(parent, name.constData(), AT_REMOVEDIR) == 0;
}

bool removeMetadata(int dir, const QByteArray &key, const QString &expected)
{
    const auto name = key + ".trashinfo";
    Stat current{};
    return inspect(dir, name, current) && revision(current) == expected
        && ::unlinkat(dir, name.constData(), 0) == 0;
}

// Renaming or unlinking one hard link changes the ctime of all its siblings.
// Carry forward only the exact revision produced by this operation.
bool rememberLinks(const Stat &before, const Stat &after, Stat &remaining, bool removed = false)
{
    if (S_ISDIR(before.st_mode) || before.st_nlink <= 1)
        return true;
    if (!sameObject(before, after) || before.st_mode != after.st_mode || before.st_size != after.st_size
        || before.st_nlink != after.st_nlink + removed || before.st_mtim.tv_sec != after.st_mtim.tv_sec
        || before.st_mtim.tv_nsec != after.st_mtim.tv_nsec)
        return false;
    remaining = after;
    return true;
}

QString eraseSelected(int dir, const QByteArray &name, const Stat &before, Stat &remaining)
{
    if (S_ISDIR(before.st_mode) || before.st_nlink <= 1)
        return removeItem(dir, name, before) ? QString() : eraseFailure();
    const Handle pinned(::openat(dir, name.constData(), O_PATH | O_CLOEXEC | O_NOFOLLOW));
    if (pinned.fd < 0 || !removeItem(dir, name, before))
        return eraseFailure();
    Stat after{};
    if (::fstat(pinned.fd, &after) || !rememberLinks(before, after, remaining, true))
        return issue();
    return {};
}

struct RestoreTarget {
    QString folder;
    QString identity;
    QByteArray name;
};

// Reserve incoming names before assigning numbered copies so a renamed
// duplicate cannot take the name of another selected item.
QString planRestore(const QVariantList &selected, const QString &folder, bool keepBoth, QList<RestoreTarget> &plan)
{
    QSet<QString> reserved, assigned;
    QHash<QString, int> nextNumber;
    for (const auto &item : selected) {
        const auto record = item.toMap();
        reserved.insert(folder.isEmpty() ? record.value("path").toString()
                                         : QDir(folder).filePath(record.value("name").toString()));
    }
    for (const auto &item : selected) {
        const auto record = item.toMap();
        const auto root = record.value("root").toString();
        const auto volume = record.value("volume").toString();
        const auto key = QFile::encodeName(record.value("key").toString());
        Bin bin;
        Stat source{};
        if (!bin.open(root, false) || readRecord(bin, root, volume, key) != record
            || !inspect(bin.files.fd, key, source))
            return issue();

        const QFileInfo original(record.value("path").toString());
        const auto dir = folder.isEmpty() ? original.path() : folder;
        if (SecretPaths::protectedPath(dir))
            return FileRecovery::tr("Use Secret Folder to import files.");
        if (contains(homeTrash(), dir) || contains(root, dir)
            || (!volume.isEmpty() && (contains(localTrash(volume), dir) || contains(sharedTrash(volume), dir))))
            return FileRecovery::tr("Choose a destination outside Trash.");
        const Handle to(directory(AT_FDCWD, QFile::encodeName(dir)));
        Stat target{};
        const auto parent = record.value("parent").toString();
        if (to.fd < 0 || ::fstat(to.fd, &target) != 0
            || (folder.isEmpty() && !parent.isEmpty() && Transfers::identity(target) != parent))
            return folder.isEmpty()
                ? FileRecovery::tr("An original folder is missing or changed. Use Restore to… to choose another folder.")
                : FileRecovery::tr("Choose an existing folder without symbolic links.");
        if (target.st_dev != source.st_dev)
            return FileRecovery::tr("Restore to a folder on the original volume, then move the restored items.");

        const auto name = original.fileName();
        const auto base = QDir(dir).filePath(name);
        if (SecretPaths::protectedPath(base))
            return FileRecovery::tr("Choose a location outside Secret Folder.");
        auto path = base;
        auto output = QFile::encodeName(name);
        Stat existing{};
        while ((path != base && reserved.contains(path)) || assigned.contains(path) || inspect(to.fd, output, existing)) {
            if (!keepBoth)
                return FileRecovery::tr("“%1” is already in use. Choose Restore to… and Keep both.").arg(name);
            auto &counter = nextNumber[base];
            if (++counter > 9999)
                return FileRecovery::tr("No unused name was found. Choose another folder.");
            const auto dot = S_ISDIR(source.st_mode) ? -1 : name.lastIndexOf('.');
            const auto suffix = dot > 0 ? name.mid(dot) : QString();
            auto stem = name.left(name.size() - suffix.size());
            const auto ending = QStringLiteral(" (%1)").arg(counter + 1) + suffix;
            while (!stem.isEmpty() && (stem + ending).toUtf8().size() > 255)
                stem.chop(stem.back().isLowSurrogate() ? 2 : 1);
            if (stem.isEmpty())
                return FileRecovery::tr("The new name is too long. Choose another folder.");
            output = QFile::encodeName(stem + ending);
            path = QDir(dir).filePath(stem + ending);
        }
        if (errno != ENOENT)
            return FileRecovery::tr("Cannot check the destination. Check the folder permissions.");
        assigned.insert(path);
        plan.append({dir, Transfers::identity(target), output});
    }
    return {};
}

QString handleRecord(const QVariantMap &record, const RestoreTarget *destination, Stat &remaining)
{
    const auto root = record.value("root").toString();
    const auto volume = record.value("volume").toString();
    const auto key = QFile::encodeName(record.value("key").toString());
    Bin bin;
    if (!bin.open(root, false) || readRecord(bin, root, volume, key) != record)
        return issue();
    Stat s{};
    if (!inspect(bin.files.fd, key, s) || revision(s) != record.value("payload").toString())
        return issue();
    if (!destination) {
        if (const auto error = eraseSelected(bin.files.fd, key, s, remaining); !error.isEmpty())
            return error;
    } else {
        const Handle to(directory(AT_FDCWD, QFile::encodeName(destination->folder)));
        Stat folder{};
        if (to.fd < 0 || ::fstat(to.fd, &folder) != 0 || Transfers::identity(folder) != destination->identity)
            return issue();
        const auto &name = destination->name;
        if (const int error = Transfers::moveExclusive(bin.files.fd, key, s, to.fd, name)) {
            if (error == Transfers::Unconfirmed)
                return Transfers::unconfirmedMessage(QDir(root).filePath("files/" + QFile::decodeName(key)),
                    QDir(destination->folder).filePath(QFile::decodeName(name)), S_ISDIR(s.st_mode));
            if (error == EOPNOTSUPP)
                return FileRecovery::tr("This location does not support restoring without replacing another item.");
            if (error == EEXIST || error == ENOTEMPTY)
                return FileRecovery::tr("The name is now in use. Review the destination and try again.");
            return FileRecovery::tr("Could not restore the item. Check the destination and its permissions.");
        }
        Stat restored{};
        if (!inspect(to.fd, name, restored) || !sameObject(restored, s) || !rememberLinks(s, restored, remaining)
            || ::fsync(to.fd) != 0)
            return FileRecovery::tr("Check the destination. The restore could not be verified.");
    }
    if (!removeMetadata(bin.info.fd, key, record.value("metadata").toString()))
        return FileRecovery::tr("The item was processed but its Trash record could not be removed.");
    return {};
}

QString handleSource(const QVariantMap &source, bool erase, Result &result, Stat &remaining)
{
    const auto path = source.value("path").toString();
    if (!validPath(path) || SecretPaths::protectedTree(path))
        return issue();
    const QFileInfo file(path);
    const auto parent = file.dir().canonicalPath();
    const auto name = QFile::encodeName(file.fileName());
    const auto original = QDir(parent).filePath(file.fileName());
    if (parent.isEmpty() || contains(original, QDir::homePath()) || contains(original, homeTrash())
        || contains(homeTrash(), original))
        return issue();
    const Handle from(directory(AT_FDCWD, QFile::encodeName(parent)));
    Stat s{}, folder{};
    if (from.fd < 0 || ::fstat(from.fd, &folder) != 0 || !inspect(from.fd, name, s)
        || (!S_ISREG(s.st_mode) && !S_ISDIR(s.st_mode) && !S_ISLNK(s.st_mode))
        || Transfers::identity(s) != source.value("identity").toString()
        || (S_ISDIR(s.st_mode) && source.contains("modified")
            && qint64(s.st_mtim.tv_sec) * 1000 + s.st_mtim.tv_nsec / 1000000 != source.value("modified").toLongLong()))
        return issue();
    if (erase)
        return eraseSelected(from.fd, name, s, remaining);

    QString volume;
    const auto root = binFor(parent, folder, volume);
    Bin bin;
    if (root.isEmpty() || contains(root, original) || contains(original, root)
        || !bin.open(root, true))
        return unavailable();
    if (!volume.isEmpty() && !result.volumes.contains(volume))
        result.volumes.append(volume);

    // Reserve the metadata first. Publish the item with a no-replace
    // rename only after its recovery information has reached storage.
    auto key = name;
    Stat existing{};
    if (key.size() > 245 || inspect(bin.files.fd, key, existing)
        || inspect(bin.info.fd, key + ".trashinfo", existing))
        key = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    const auto meta = key + ".trashinfo";
    const Handle fd(::openat(bin.info.fd, meta.constData(),
                             O_WRONLY | O_CREAT | O_CLOEXEC | O_EXCL | O_NOFOLLOW, 0600));
    if (fd.fd < 0)
        return unavailable();
    auto rollback = qScopeGuard([&] {
        Stat created{};
        if (::fstat(fd.fd, &created) == 0)
            removeMetadata(bin.info.fd, key, revision(created));
    });
    const auto relative = volume.isEmpty() ? original : QDir(volume).relativeFilePath(original);
    const auto payload = "[Trash Info]\nPath=" + QUrl::toPercentEncoding(relative, "/")
        + "\nDeletionDate=" + QDateTime::currentDateTime().toString(Qt::ISODate).toLatin1()
        + "\nX-HyprShelld-Parent=" + Transfers::identity(folder).toLatin1() + '\n';
    if (::write(fd.fd, payload.constData(), payload.size()) != payload.size()
        || ::fsync(fd.fd) != 0 || ::fsync(bin.info.fd) != 0)
        return unavailable();
    Stat current{};
    if (!inspect(from.fd, name, current) || revision(current) != revision(s))
        return issue();
    if (const int error = Transfers::moveExclusive(from.fd, name, current, bin.files.fd, key)) {
        // A lost reply can mean the move succeeded. Keep the recovery
        // record unless the server confirms nothing arrived.
        Stat location{};
        if (error == Transfers::Unconfirmed || Transfers::refreshStat(bin.files.fd, key, location) || errno != ENOENT
            || !Transfers::refreshStat(from.fd, name, location) || !sameObject(current, location)) {
            rollback.dismiss();
            return Transfers::unconfirmedMessage(original,
                QDir(root).filePath("files/" + QFile::decodeName(key)), S_ISDIR(current.st_mode));
        }
        if (error == EOPNOTSUPP)
            return FileRecovery::tr("This location does not support moving this item to Trash.");
        return unavailable();
    }
    rollback.dismiss();
    const auto record = readRecord(bin, root, volume, key);
    if (record.isEmpty() || !inspect(bin.files.fd, key, current) || !sameObject(s, current)
        || !rememberLinks(s, current, remaining) || ::fsync(bin.files.fd) != 0 || ::fsync(from.fd) != 0)
        return FileRecovery::tr("Check the source and Trash. The move could not be verified.");
    result.undo.append(record);
    return {};
}

} // namespace

FileRecovery::FileRecovery(QObject *parent) : QObject(parent) {}

void FileRecovery::setEnabled(bool enabled)
{
    if (enabled == enabled_)
        return;
    enabled_ = enabled;
    if (!enabled_) {
        undo_.clear();
        items_.clear();
        volumes_.clear();
        error_.clear();
    }
    emit changed();
}

void FileRecovery::clearUndo()
{
    if (!undo_.isEmpty()) {
        undo_.clear();
        emit changed();
    }
}

void FileRecovery::clearError()
{
    if (!error_.isEmpty()) {
        error_.clear();
        emit changed();
    }
}

QVariantList FileRecovery::selection(const QStringList &ids) const
{
    QSet<QString> wanted(ids.cbegin(), ids.cend());
    if (wanted.size() != ids.size())
        return {};
    QVariantList selected;
    for (const auto &row : items_) {
        if (wanted.remove(row.toMap().value("id").toString()))
            selected.append(row);
    }
    return wanted.isEmpty() ? selected : QVariantList{};
}

void FileRecovery::refresh() { submit(Action::Refresh, {}); }
void FileRecovery::trash(const QVariantList &sources) { submit(Action::Trash, sources); }
void FileRecovery::restore(const QString &id) { restoreSelected({id}); }
void FileRecovery::restoreSelected(const QStringList &ids) { submit(Action::Restore, selection(ids)); }

QString FileRecovery::localFolder(const QUrl &url) const
{
    if (!url.isLocalFile() || !url.authority().isEmpty() || url.hasQuery() || url.hasFragment())
        return {};
    return url.toLocalFile();
}

void FileRecovery::restoreTo(const QStringList &ids, const QString &folder, bool keepBoth)
{
    if (!enabled_ || busy_)
        return;
    if (!validPath(folder)) {
        error_ = tr("Choose an existing local folder with an absolute path.");
        emit changed();
        return;
    }
    submit(Action::Restore, selection(ids), folder, keepBoth);
}

void FileRecovery::undo() { submit(Action::Restore, undo_); }
void FileRecovery::erase(const QVariantList &sources, bool confirmed)
{
    if (confirmed)
        submit(Action::Erase, sources);
}

void FileRecovery::purge(const QString &id, bool confirmed)
{
    if (confirmed)
        submit(Action::Purge, selection({id}));
}

void FileRecovery::empty(bool confirmed)
{
    if (confirmed)
        submit(Action::Purge, items_);
}

void FileRecovery::submit(Action action, const QVariantList &selected, const QString &folder, bool keepBoth)
{
    if (!enabled_ || busy_)
        return;
    const bool refresh = action == Action::Refresh;
    if (!refresh && (selected.isEmpty() || ((action == Action::Trash || action == Action::Erase)
            && selected.size() > Transfers::MaxItems))) {
        error_ = issue();
        emit changed();
        return;
    }
    auto *job = new QFutureWatcher<Result>(this);
    busy_ = true;
    error_.clear();
    emit changed();
    connect(job, &QFutureWatcher<Result>::finished, this, [this, job, action, refresh] {
        const auto result = job->result();
        job->deleteLater();
        busy_ = false;
        if (enabled_) {
            error_ = result.error;
            volumes_ = result.volumes;
            items_ = result.items;
            if (action == Action::Trash && !result.undo.isEmpty())
                undo_ = result.undo;
            if (!undo_.isEmpty()) {
                QSet<QString> pending;
                for (const auto &row : std::as_const(items_))
                    pending.insert(row.toMap().value("id").toString());
                // Restoring one name of a hard link also changes the other
                // names still in Trash. Only retain revisions we produced.
                if (action == Action::Restore || action == Action::Purge) {
                    for (auto &item : undo_) {
                        auto record = item.toMap();
                        const auto link = result.links.constFind(record.value("payload").toString());
                        if (link != result.links.cend()) {
                            bindPayload(record, link.value());
                            item = record;
                        }
                    }
                }
                undo_.removeIf([&](const auto &record) {
                    return !pending.contains(record.toMap().value("id").toString());
                });
            }
        }
        emit changed();
        if (!refresh)
            emit mutationFinished();
    });
    job->setFuture(QtConcurrent::run([action, selected, folder, keepBoth, volumes = volumes_] {
        Result result;
        result.volumes = volumes;
        if (action == Action::Refresh) {
            // Restrict automatic discovery to normal desktop mount points.
            for (const auto &storage : QStorageInfo::mountedVolumes()) {
                const auto path = storage.rootPath();
                if (!SecretPaths::protectedPath(path)
                    && (path.startsWith("/run/media/") || path.startsWith("/media/") || path.startsWith("/mnt/"))
                    && !result.volumes.contains(path))
                    result.volumes.append(path);
            }
        }
        QList<RestoreTarget> plan;
        if (action == Action::Restore) {
            result.error = planRestore(selected, folder, keepBoth, plan);
            if (!result.error.isEmpty()) {
                result.scan();
                return result;
            }
        }
        const bool fromFolder = action == Action::Trash || action == Action::Erase;
        qsizetype completed = 0;
        auto &links = result.links;
        QHash<qsizetype, QString> linkedUndo;
        for (const auto &item : selected) {
            auto target = item.toMap();
            const auto original = target.value(fromFolder ? "identity" : "payload").toString();
            if (const auto it = links.constFind(original); it != links.cend()) {
                if (fromFolder)
                    target["identity"] = Transfers::identity(it.value());
                else
                    bindPayload(target, it.value());
            }
            Stat remaining{};
            if (fromFolder)
                result.error = handleSource(target, action == Action::Erase, result, remaining);
            else
                result.error = handleRecord(target, action == Action::Restore ? &plan.at(completed) : nullptr, remaining);
            if (!result.error.isEmpty()) {
                if (action == Action::Restore && completed)
                    result.error = tr("Restored %1 of %2. %3").arg(completed).arg(selected.size()).arg(result.error);
                break;
            }
            ++completed;
            if (remaining.st_nlink) {
                links.insert(original, remaining);
                if (action == Action::Trash)
                    linkedUndo.insert(result.undo.size() - 1, original);
            }
        }
        for (auto it = linkedUndo.cbegin(); it != linkedUndo.cend(); ++it) {
            auto record = result.undo.at(it.key()).toMap();
            bindPayload(record, links.value(it.value()));
            result.undo[it.key()] = record;
        }
        result.scan();
        return result;
    }));
}

} // namespace HyprShelld
