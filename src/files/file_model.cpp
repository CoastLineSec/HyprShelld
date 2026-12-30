#include "file_model.h"
#include "secret_paths.h"
#include "file_preferences.h"
#include "file_session.h"
#include <QPointer>
#include <pwd.h>
#include "drive_client.h"
#include "storage_locations.h"
#include "file_archive.h"
#include "media_preview.h"
#include "transfer_engine.h"

#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QMimeDatabase>
#include <QSet>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrentRun>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <optional>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <limits>
#include <unistd.h>

namespace HyprShelld {
namespace {

enum Role {
    FileName = Qt::UserRole + 1,
    IsFolder, IsLink, SizeText, Owner, Permissions, Type, Bytes, Modified, Kind, CanRename, CanOpenWith,
};

struct Identity {
    dev_t device;
    ino_t inode;
    timespec changed;
    mode_t mode;
    off_t size;

    QString key() const
    {
        struct stat info{};
        info.st_dev = device;
        info.st_ino = inode;
        info.st_ctim = changed;
        info.st_mode = mode;
        info.st_size = size;
        return Transfers::identity(info);
    }
};

struct Item {
    QString name;
    Identity id{};
    QString owner;
    qint64 modified = 0;
    qint64 size = -1;
    bool directory = false;
    bool link = false;
    bool usable = false;
};

struct Folder {
    dev_t device = 0;
    ino_t inode = 0;
    QList<Item> items;
    QString availableSpace;
    QString error;

    std::shared_ptr<DIR> reopen(const QString &path) const
    {
        auto *dir = ::opendir(QFile::encodeName(path).constData());
        if (!dir)
            return {};
        std::shared_ptr<DIR> stream(dir, ::closedir);
        struct stat info{};
        if (::fstat(::dirfd(dir), &info) != 0 || info.st_dev != device || info.st_ino != inode)
            return {};
        return stream;
    }
};

struct Edit {
    std::shared_ptr<DIR> stream;
    Item source;
};

struct Location {
    QString path;
    QString selected;
    QString identity;

    int selectedRow(const QList<Item> &items) const
    {
        if (!identity.isEmpty()) {
            for (int row = 0; row < items.size(); ++row) {
                const auto &item = items.at(row);
                if (item.name == selected && item.usable && item.id.key() == identity)
                    return row;
            }
        }
        return -1;
    }
};

QString kind(const Item &item)
{
    if (item.directory)
        return "folder";
    const auto mime = QMimeDatabase().mimeTypeForFile(item.name, QMimeDatabase::MatchExtension).name();
    for (const auto *type : {"image", "audio", "video", "text"})
        if (mime.startsWith(QString::fromLatin1(type) + u'/'))
            return type;
    if (mime == "application/pdf")
        return "pdf";
    if (mime == "application/zip" || mime.endsWith("-tar") || mime.endsWith("zip")
        || mime.endsWith("archive") || mime == "application/x-xz" || mime == "application/zstd")
        return "archive";
    return "file";
}

QString folderError(const QString &path, int reason)
{
    if (reason == EACCES || reason == EPERM)
        return FileModel::tr("You don’t have permission to open “%1”.").arg(path);
    if (reason == ENOENT || reason == ENOTDIR)
        return FileModel::tr("Folder “%1” is unavailable. Check its location or choose another folder.").arg(path);
    return FileModel::tr("Couldn’t read “%1”. Try again or choose another folder.").arg(path);
}

QString changed()
{
    return FileModel::tr("The folder or item changed. Refresh and try again.");
}

bool sameFolder(const QString &path, int fd)
{
    struct stat current{}, original{};
    return ::stat(QFile::encodeName(path).constData(), &current) == 0 && ::fstat(fd, &original) == 0
        && current.st_dev == original.st_dev && current.st_ino == original.st_ino;
}

bool sameItem(int fd, const Item &item, bool requireUnchanged, struct stat *verified = nullptr)
{
    struct stat current{};
    if (::fstatat(fd, QFile::encodeName(item.name).constData(), &current, AT_SYMLINK_NOFOLLOW) != 0
        || current.st_dev != item.id.device || current.st_ino != item.id.inode)
        return false;
    if (verified)
        *verified = current;
    // A download into a subfolder changes its ctime without notifying the parent.
    // Destructive edits also check the revision the user reviewed.
    return !requireUnchanged || (current.st_ctim.tv_sec == item.id.changed.tv_sec
                                 && current.st_ctim.tv_nsec == item.id.changed.tv_nsec);
}

struct ListingOptions {
    QString key = "name";
    bool descending = false;
    bool foldersFirst = true;
    bool owners = false;
    bool operator==(const ListingOptions &) const = default;
};

QList<Item> filtered(const QList<Item> &all, const QString &text)
{
    if (text.isEmpty())
        return all;
    QList<Item> result;
    for (const Item &item : all)
        if (item.name.contains(text, Qt::CaseInsensitive))
            result.append(item);
    return result;
}

void scan(QPromise<Folder> &promise, const QString &path, bool hidden, const ListingOptions &options)
{
    if (promise.isCanceled())
        return;
    auto fail = [&](int reason) { promise.addResult(Folder{.error = folderError(path, reason)}); };
    Folder folder;
    const SecretPaths::Snapshot privatePaths;
    if (privatePaths.protects(path)) {
        promise.addResult(Folder{.error = FileModel::tr("Open this location from Secret Folder.")});
        return;
    }
    const QDir resolved(QDir(path).canonicalPath());
    DIR *dir = ::opendir(QFile::encodeName(path).constData());
    if (!dir)
        return fail(errno);
    // An open descriptor delays IN_DELETE_SELF, so only retain one during an edit.
    auto close = qScopeGuard([dir] { ::closedir(dir); });
    const int fd = ::dirfd(dir);
    const auto &[key, descending, foldersFirst, owners] = options;
    QHash<uid_t, QString> names;
    struct stat parent{};
    if (::faccessat(fd, ".", X_OK, AT_EACCESS) != 0 || ::fstat(fd, &parent) != 0)
        return fail(errno);
    folder.device = parent.st_dev;
    folder.inode = parent.st_ino;
    struct statvfs volume{};
    if (::fstatvfs(fd, &volume) == 0 && volume.f_frsize
        && volume.f_bavail <= std::numeric_limits<qint64>::max() / volume.f_frsize) {
        folder.availableSpace = QLocale().formattedDataSize(volume.f_bavail * volume.f_frsize, 0, QLocale::DataSizeSIFormat);
    }

    while (!promise.isCanceled()) {
        errno = 0;
        auto *record = ::readdir(dir);
        if (!record) {
            if (errno)
                return fail(errno);
            break;
        }
        const QByteArray bytes(record->d_name);
        if (bytes == "." || bytes == ".." || (!hidden && bytes.startsWith('.')))
            continue;
        Item item;
        item.name = QFile::decodeName(bytes);
        struct stat info{};
        if (::fstatat(fd, bytes.constData(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
            if (errno != ENOENT)
                folder.items.append(item);
            continue;
        }
        if ((S_ISDIR(info.st_mode) && privatePaths.excludes(resolved.filePath(item.name)))
            || (S_ISLNK(info.st_mode) && privatePaths.protects(resolved.filePath(item.name))))
            continue;
        item.id = {info.st_dev, info.st_ino, info.st_ctim, info.st_mode, info.st_size};
        if (owners) {
            if (!names.contains(info.st_uid)) {
                struct passwd entry{}, *found = nullptr;
                char buffer[16384];
                ::getpwuid_r(info.st_uid, &entry, buffer, sizeof(buffer), &found);
                names.insert(info.st_uid, found ? QString::fromLocal8Bit(found->pw_name) : QString::number(info.st_uid));
            }
            item.owner = names.value(info.st_uid);
        }
        item.modified = info.st_mtim.tv_sec * 1000 + info.st_mtim.tv_nsec / 1000000;
        item.link = S_ISLNK(info.st_mode);
        // Unrepresentable names must never address a different entry after UTF-8 conversion.
        item.usable = QFile::encodeName(item.name) == bytes;
        if (!item.link || ::fstatat(fd, bytes.constData(), &info, 0) == 0) {
            item.directory = S_ISDIR(info.st_mode);
            if (S_ISREG(info.st_mode))
                item.size = info.st_size;
        }
        folder.items.append(std::move(item));
    }
    if (promise.isCanceled())
        return;

    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    std::sort(folder.items.begin(), folder.items.end(), [&](const Item &a, const Item &b) {
        if (foldersFirst && a.directory != b.directory)
            return a.directory;
        if (key == "size" && a.size != b.size)
            return descending ? a.size > b.size : a.size < b.size;
        if (key == "modified" && a.modified != b.modified)
            return descending ? a.modified > b.modified : a.modified < b.modified;
        int compare = collator.compare(a.name, b.name);
        if (compare == 0)
            compare = a.name.compare(b.name);
        return descending ? compare > 0 : compare < 0;
    });
    if (!sameFolder(path, fd))
        return fail(ENOENT);
    promise.addResult(std::move(folder));
}

QString writeItem(const QString &path, const std::shared_ptr<DIR> &stream, const Item &source, const QString &name)
{
    const int fd = ::dirfd(stream.get());
    if (!sameFolder(path, fd) || SecretPaths::protectedPath(QDir(path).filePath(name))
        || (!source.name.isEmpty() && SecretPaths::protectedTree(QDir(path).filePath(source.name))))
        return changed();
    const auto to = QFile::encodeName(name);
    int error;
    if (source.name.isEmpty()) {
        if (::mkdirat(fd, to.constData(), 0777) == 0)
            return {};
        error = errno;
    } else {
        struct stat verified{};
        if (!sameItem(fd, source, true, &verified))
            return changed();
        if (source.name == name)
            return {};
        error = Transfers::moveExclusive(fd, QFile::encodeName(source.name), verified, fd, to);
        if (!error)
            return {};
    }
    if (error == Transfers::Unconfirmed)
        return Transfers::unconfirmedMessage(source.name, name, S_ISDIR(source.id.mode));
    switch (error) {
    case EOPNOTSUPP:
        return FileModel::tr("This location does not support renaming without replacing another item.");
    case EEXIST:
    case ENOTEMPTY:
        return FileModel::tr("That name is already taken. Choose another name.");
    case EACCES:
    case EPERM:
    case EROFS:
        return FileModel::tr("You don’t have permission to make changes here.");
    case ENAMETOOLONG:
        return FileModel::tr("Choose a shorter name.");
    case ENOSPC:
    case EDQUOT:
        return FileModel::tr("There isn’t enough free space for this change.");
    case ENOENT:
        return changed();
    default:
        return FileModel::tr("Couldn’t save the change. Check the folder and try again.");
    }
}

} // namespace

struct FileModel::State {
    bool enabled = false;
    bool started = false;
    bool hidden = false;
    ListingOptions options;
    QPointer<FilePreferences> preferences;
    QString filter;
    QList<Item> complete;

    // A hidden or mounted folder may have its own view while this pane is open.
    QVariantMap temporary;
    QVariantMap view(const QString &path) const
    {
        if (!preferences)
            return {};
        auto values = preferences->forFolder(path);
        if (current >= 0 && history.at(current).path == path && values.value("remember").toBool())
            values.insert(temporary);
        return values;
    }

    ListingOptions listing(const QString &path) const
    {
        if (!preferences)
            return options;
        const auto values = view(path);
        return {values.value("sort").toString(), values.value("descending").toBool(),
                values.value("foldersFirst").toBool(), values.value("owner").toBool()};
    }
    QString error;
    QList<Location> history;
    int current = -1;
    Folder folder;
    QFutureWatcher<Folder> *read = nullptr;
    QFutureWatcher<QString> *write = nullptr;
    QFileSystemWatcher watch;
    QTimer debounce;
    std::optional<Edit> edit;
};

FileModel::FileModel(QObject *parent) : QAbstractListModel(parent), d(std::make_unique<State>())
{
    connect(this, &FileModel::pathChanged, this, &FileModel::viewOptionsChanged);
    connect(this, &FileModel::viewOptionsChanged, this, [this] {
        if (valid() && !busy() && !d->edit && d->listing(path()) != d->options)
            refresh();
    });
    d->debounce.setSingleShot(true);
    d->debounce.setInterval(120);
    connect(&d->watch, &QFileSystemWatcher::directoryChanged, this, [this](const QString &name) {
        if (name == path() && !d->edit)
            d->debounce.start();
    });
    connect(&d->debounce, &QTimer::timeout, this, [this] {
        if (busy() && !d->edit)
            d->debounce.start();
        else if (!d->edit)
            refresh();
    });
}

FileModel::~FileModel()
{
    if (d->read)
        d->read->cancel();
}

QHash<int, QByteArray> FileModel::roleNames() const
{
    return {{FileName, "fileName"}, {IsFolder, "isFolder"}, {IsLink, "isLink"}, {SizeText, "sizeText"},
            {Owner, "ownerName"}, {Permissions, "permissions"}, {Type, "typeName"}, {Bytes, "byteSize"},
            {Modified, "modified"}, {Kind, "kind"}, {CanRename, "canRename"}, {CanOpenWith, "canOpenWith"}};
}

int FileModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant FileModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= count() || index.column() != 0 || index.model() != this)
        return {};
    const Item &item = d->folder.items.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case FileName: return item.name;
    case IsFolder: return item.directory;
    case IsLink: return item.link;
    case SizeText: return item.size < 0 ? QString() : QLocale().formattedDataSize(item.size);
    case Modified: return QDateTime::fromMSecsSinceEpoch(item.modified);
    case Kind: return kind(item);
    case Bytes: return item.size;
    case Owner: return item.owner;
    case Permissions: return item.usable ? QString("%1").arg(item.id.mode & 07777, 4, 8, QChar('0')) : QString();
    case Type:
        if (item.link)
            return tr("Link");
        if (item.directory)
            return tr("Folder");
        return QMimeDatabase().mimeTypeForFile(item.name, QMimeDatabase::MatchExtension).comment();
    case CanRename: return item.usable;
    case CanOpenWith: return item.usable && item.size >= 0;
    default: return {};
    }
}

QString FileModel::previewText(int row) const
{
    const auto rows = snapshot({row});
    return rows.isEmpty() ? QString{} : MediaPreview::text(rows.first().toMap().value("path").toString());
}

QVariantMap FileModel::entry(int row) const
{
    QVariantMap result;
    if (row >= 0 && row < count()) {
        const auto roles = roleNames();
        for (auto it = roles.begin(); it != roles.end(); ++it)
            result.insert(QString::fromLatin1(it.value()), data(index(row), it.key()));
    }
    return result;
}

QVariantList FileModel::snapshot(const QVariantList &rows) const
{
    QVariantList saved;
    if (!d->enabled || !valid())
        return saved;
    const QDir current(path());
    for (const auto &value : rows) {
        bool ok = false;
        const int row = value.toInt(&ok);
        if (ok && row >= 0 && row < count()) {
            const auto &item = d->folder.items.at(row);
            if (item.usable)
                saved.append(QVariantMap{{"path", current.filePath(item.name)}, {"identity", item.id.key()}});
        }
    }
    return saved;
}

QVariantList FileModel::reselect(const QVariantList &saved) const
{
    if (!d->enabled || !valid() || saved.isEmpty())
        return {};
    QHash<QString, QString> byName;
    const QString prefix = path() == "/" ? path() : path() + '/';
    for (const auto &value : saved) {
        const auto source = value.toMap();
        const auto from = source.value("path").toString();
        if (from.startsWith(prefix))
            byName.insert(from.mid(prefix.size()), source.value("identity").toString());
    }
    QVariantList rows;
    for (int i = 0; !byName.isEmpty() && i < count(); ++i) {
        const auto &item = d->folder.items.at(i);
        if (!item.usable)
            continue;
        const auto key = byName.take(item.name);
        if (!key.isEmpty() && item.id.key() == key)
            rows.append(i);
    }
    return rows;
}

QVariantList FileModel::sources(const QVariantList &rows)
{
    if (!d->enabled || !valid() || busy() || d->edit || rows.isEmpty())
        return {};
    if (rows.size() > Transfers::MaxItems) {
        setError(tr("Select at most %1 items at a time.").arg(Transfers::MaxItems));
        return {};
    }
    const auto stream = d->folder.reopen(path());
    QVariantList result;
    QSet<int> seen;
    for (const auto &value : rows) {
        bool ok = false;
        const int row = value.toInt(&ok);
        if (!stream || !ok || row != value.toDouble() || row < 0 || row >= count() || seen.contains(row)) {
            setError(changed());
            return {};
        }
        seen.insert(row);
        const auto &item = d->folder.items.at(row);
        const auto source = Transfers::describe(QDir(path()).filePath(item.name));
        if (!item.usable || source.value("identity").toString() != item.id.key()) {
            setError(tr("A selected item changed or cannot be transferred. Refresh and try again."));
            return {};
        }
        result.append(source);
    }
    if (!sameFolder(path(), ::dirfd(stream.get()))) {
        setError(changed());
        return {};
    }
    clearError();
    return result;
}

QVariantMap FileModel::destination(int row)
{
    if (!d->enabled || !valid() || busy() || d->edit)
        return {};
    const auto stream = d->folder.reopen(path());
    if (!stream || row < -1 || row >= count()) {
        setError(changed());
        return {};
    }
    const auto *item = row < 0 ? nullptr : &d->folder.items.at(row);
    if (item && (!item->usable || !item->directory)) {
        setError(tr("Choose a folder for this operation."));
        return {};
    }
    // Preserve links as sources, but bind work on a linked folder to its target.
    const auto target = item ? QDir(path()).filePath(item->name) : path();
    const auto folder = Transfers::describe(QFileInfo(target).canonicalFilePath());
    const int fd = ::dirfd(stream.get());
    if (!folder.value("folder").toBool() || !sameFolder(path(), fd)
        || (item && !sameItem(fd, *item, item->link))) {
        setError(changed());
        return {};
    }
    clearError();
    return folder;
}

int FileModel::count() const { return d->folder.items.size(); }
QString FileModel::path() const { return d->current < 0 ? QString() : d->history.at(d->current).path; }
bool FileModel::valid() const { return d->current >= 0 && d->folder.error.isEmpty(); }
bool FileModel::canBack() const { return d->current > 0; }
bool FileModel::canForward() const { return d->current + 1 < d->history.size(); }
bool FileModel::canUp() const { return d->current >= 0 && path() != "/"; }
bool FileModel::busy() const { return d->read || mutating(); }
bool FileModel::mutating() const { return d->write; }
bool FileModel::showHidden() const { return d->hidden; }
QString FileModel::sortKey() const { return d->options.key; }
bool FileModel::descending() const { return d->options.descending; }
QString FileModel::error() const { return d->error; }

QVariantList FileModel::places() const
{
    using P = QStandardPaths;
    QVariantList result;
    QStringList paths;
    auto add = [&](const QString &label, const QString &path, const QString &icon) {
        if (!path.isEmpty() && !paths.contains(path) && (icon == "home" || QDir(path).exists())) {
            result.append(QVariantMap{{"label", label}, {"path", path}, {"icon", icon}});
            paths.append(path);
        }
    };
    add(tr("Home"), QDir::homePath(), "home");
    add(tr("Desktop"), P::writableLocation(P::DesktopLocation), "desktop");
    add(tr("Downloads"), P::writableLocation(P::DownloadLocation), "downloads");
    add(tr("Documents"), P::writableLocation(P::DocumentsLocation), "documents");
    add(tr("Pictures"), P::writableLocation(P::PicturesLocation), "pictures");
    add(tr("Music"), P::writableLocation(P::MusicLocation), "music");
    add(tr("Videos"), P::writableLocation(P::MoviesLocation), "videos");
    add(tr("File System"), "/", "drive");
    return result;
}

QVariantList FileModel::breadcrumbs() const
{
    const auto location = path();
    if (location.isEmpty())
        return {};
    const auto home = QDir::homePath();
    const bool inHome = location == home || location.startsWith(home + '/');
    QString current = inHome ? home : QStringLiteral("/");
    QVariantList result{QVariantMap{{"label", inHome ? tr("Home") : tr("File System")}, {"path", current}}};
    for (const auto &part : location.mid(current.size()).split('/', Qt::SkipEmptyParts)) {
        current = QDir(current).filePath(part);
        result.append(QVariantMap{{"label", part}, {"path", current}});
    }
    return result;
}

void FileModel::setError(const QString &message)
{
    if (d->error != message) {
        d->error = message;
        emit errorChanged();
    }
}

void FileModel::clearError()
{
    setError({});
}

void FileModel::setEnabled(bool enabled)
{
    if (d->enabled == enabled)
        return;
    d->enabled = enabled;
    emit enabledChanged(enabled);
    if (enabled) {
        if (d->started)
            start();
        return;
    }

    if (d->read)
        d->read->cancel();
    if (d->write)
        d->write->cancel();
    d->read = nullptr;
    d->write = nullptr;
    d->debounce.stop();
    if (!d->watch.directories().isEmpty())
        d->watch.removePaths(d->watch.directories());
    beginResetModel();
    d->history.clear();
    d->current = -1;
    d->folder = {};
    d->complete.clear();
    d->temporary.clear();
    if (!d->filter.isEmpty()) {
        d->filter.clear();
        emit filterChanged();
    }
    d->edit.reset();
    endResetModel();
    clearError();
    emit countChanged();
    emit pathChanged();
    emit stateChanged();
}

QObject *FileModel::archive(QObject *owner)
{
    auto *service = new FileArchive(owner);
    connect(this, &FileModel::enabledChanged, service, &FileArchive::setEnabled);
    service->setEnabled(d->enabled);
    return service;
}

QObject *FileModel::storage(QObject *owner)
{
    auto *service = new StorageLocations(owner);
    connect(this, &FileModel::enabledChanged, service, &StorageLocations::setEnabled);
    service->setEnabled(d->enabled);
    return service;
}

QObject *FileModel::drives(QObject *owner)
{
    auto *service = new DriveClient(owner);
    connect(this, &FileModel::enabledChanged, service, &DriveClient::setEnabled);
    service->setEnabled(d->enabled);
    return service;
}

QObject *FileModel::createPane(QObject *owner, const QString &location)
{
    auto *pane = new FileModel(owner);
    pane->setPreferences(d->preferences);
    connect(this, &FileModel::enabledChanged, pane, &FileModel::setEnabled);
    connect(pane, &FileModel::itemChanged, this, &FileModel::itemChanged);
    pane->setEnabled(d->enabled);
    if (!location.isEmpty())
        pane->navigate(location);
    return pane;
}

QVariantList FileModel::rowsNamed(const QStringList &names) const
{
    QVariantList rows;
    QSet<QString> requested(names.begin(), names.end());
    for (int i = 0; i < count() && !requested.isEmpty(); ++i)
        if (requested.remove(d->folder.items.at(i).name))
            rows.append(i);
    return rows;
}

void FileModel::start()
{
    d->started = true;
    if (d->enabled && path().isEmpty() && !busy())
        navigate(QDir::homePath());
}

void FileModel::navigate(const QString &location)
{
    if (!d->enabled || mutating() || d->edit)
        return;
    if (location.isEmpty() || location.contains(QChar::Null) || !location.isValidUtf16()
        || location.contains("://")) {
        setError(tr("Enter a local folder path."));
        return;
    }
    QString target = location;
    if (target == "~" || target.startsWith("~/"))
        target.replace(0, 1, QDir::homePath());
    if (!target.startsWith('/'))
        target = QDir(path().isEmpty() ? QDir::homePath() : path()).filePath(target);
    target = QDir::cleanPath(target);
    load(target, target == path() ? d->current : -1);
}

void FileModel::back()
{
    if (canBack())
        load(d->history.at(d->current - 1).path, d->current - 1);
}

void FileModel::forward()
{
    if (canForward())
        load(d->history.at(d->current + 1).path, d->current + 1);
}

void FileModel::up()
{
    if (canUp())
        navigate("..");
}

void FileModel::refresh()
{
    if (d->current >= 0)
        load(path(), d->current);
    else
        start();
}

void FileModel::setShowHidden(bool show)
{
    if (show == d->hidden || busy() || d->edit || !d->enabled)
        return;
    d->hidden = show;
    emit showHiddenChanged();
    refresh();
}

void FileModel::setPreferences(FilePreferences *preferences)
{
    if (d->preferences)
        disconnect(d->preferences, nullptr, this, nullptr);
    d->preferences = preferences;
    d->temporary.clear();
    if (preferences) {
        connect(preferences, &FilePreferences::changed, this, [this] {
            if (!d->preferences->values().value("remember").toBool())
                d->temporary.clear();
            emit viewOptionsChanged();
        });
    }
    emit viewOptionsChanged();
}

QVariantMap FileModel::viewOptions() const
{
    auto values = d->view(path());
    if (d->preferences && values.value("remember").toBool()) {
        values["temporary"] = !FileSession::localFolder(path());
        values["customized"] = !d->temporary.isEmpty() || d->preferences->customized(path());
    }
    return values;
}

void FileModel::modifyView(const QVariantMap &changes)
{
    if (!d->preferences || !d->enabled || !valid())
        return;
    if (!d->preferences->values().value("remember").toBool()) {
        d->preferences->apply(changes);
    } else if (FileSession::localFolder(path())) {
        d->preferences->saveFolder(path(), changes);
    } else {
        d->temporary.insert(changes);
        emit viewOptionsChanged();
    }
}

void FileModel::resetView()
{
    if (!d->preferences)
        return;
    if (d->preferences->customized(path()))
        d->preferences->resetFolder(path());
    if (!d->temporary.isEmpty()) {
        d->temporary.clear();
        emit viewOptionsChanged();
    }
}

QString FileModel::folderIdentity() const
{
    return valid() ? QString("%1:%2").arg(d->folder.device).arg(d->folder.inode) : QString();
}

QString FileModel::availableSpace() const
{
    return valid() ? d->folder.availableSpace : QString();
}

QString FileModel::filter() const { return d->filter; }

void FileModel::setFilter(const QString &text)
{
    if (!d->enabled || d->edit || d->filter == text || text.size() > 256)
        return;
    const auto location = valid() ? d->history.at(d->current) : Location{};
    beginResetModel();
    d->filter = text;
    d->folder.items = filtered(d->complete, text);
    endResetModel();
    emit filterChanged();
    emit countChanged();
    emit selectRow(location.selectedRow(d->folder.items));
}

void FileModel::sortBy(const QString &key)
{
    if (busy() || d->edit || !d->enabled || (key != "name" && key != "size" && key != "modified"))
        return;
    const bool descending = key == d->options.key ? !d->options.descending : key != "name";
    if (d->preferences) {
        modifyView({{"sort", key}, {"descending", descending}});
        return;
    }
    d->options.descending = descending;
    d->options.key = key;
    emit sortChanged();
    refresh();
}

void FileModel::rememberSelection(int row)
{
    if (d->current < 0 || busy())
        return;
    auto &location = d->history[d->current];
    const auto *item = row >= 0 && row < count() ? &d->folder.items.at(row) : nullptr;
    location.selected = item ? item->name : QString();
    location.identity = item && item->usable ? item->id.key() : QString();
}

void FileModel::load(const QString &location, int historyIndex)
{
    if (!d->enabled || mutating() || d->edit)
        return;
    if (d->read)
        d->read->cancel();
    // Keep changes to the current directory pending until navigation succeeds.
    if (location == path())
        d->debounce.stop();
    auto *job = new QFutureWatcher<Folder>(this);
    d->read = job;
    clearError();
    emit stateChanged();
    const auto options = d->listing(location);
    connect(job, &QFutureWatcher<Folder>::finished, this, [this, job, location, historyIndex, options] {
        job->deleteLater();
        if (job != d->read)
            return;
        auto folder = job->future().takeResult();
        if (d->listing(location) != options) {
            load(location, historyIndex);
            return;
        }
        const auto message = folder.error;
        const bool moved = path() != location;
        // A failed navigation must not discard the current directory or create
        // a history entry. A failed refresh must clear obsolete actions.
        if (!message.isEmpty() && moved && d->current >= 0) {
            if (historyIndex >= 0) {
                d->history.removeAt(historyIndex);
                if (historyIndex < d->current)
                    --d->current;
            }
            d->read = nullptr;
            setError(message);
            emit stateChanged();
            return;
        }

        beginResetModel();
        if (historyIndex < 0) {
            d->history.resize(d->current + 1);
            if (d->history.size() == 128)
                d->history.removeFirst();
            d->history.append(Location{location, {}, {}});
            d->current = d->history.size() - 1;
        } else {
            d->current = historyIndex;
        }
        const bool sortingChanged = d->options != options;
        d->options = options;
        if (moved) {
            d->debounce.stop();
            d->temporary.clear();
        }
        const bool clearFilter = moved && !d->filter.isEmpty();
        if (clearFilter)
            d->filter.clear();
        d->complete = std::move(folder.items);
        folder.items = filtered(d->complete, d->filter);
        d->folder = std::move(folder);
        endResetModel();
        if (clearFilter)
            emit filterChanged();
        if (sortingChanged)
            emit sortChanged();

        if (moved && !d->watch.directories().isEmpty())
            d->watch.removePaths(d->watch.directories());
        if (valid() && d->watch.directories().isEmpty())
            d->watch.addPath(location);

        const int row = d->history.at(d->current).selectedRow(d->folder.items);
        d->read = nullptr;
        setError(message);
        emit countChanged();
        if (moved)
            emit pathChanged();
        emit stateChanged();
        emit selectRow(row);
    });
    job->setFuture(QtConcurrent::run(scan, location, d->hidden, options));
}

void FileModel::activate(int row)
{
    open(row, false);
}

void FileModel::openWith(int row)
{
    open(row, true);
}

void FileModel::open(int row, bool choose)
{
    if (!valid() || busy() || d->edit || row < 0 || row >= count())
        return;
    const auto &item = d->folder.items.at(row);
    const auto stream = d->folder.reopen(path());
    if (!item.usable || !stream || !sameItem(::dirfd(stream.get()), item, false)) {
        setError(changed());
        return;
    }
    const auto target = QDir(path()).filePath(item.name);
    if (item.directory && !choose) {
        rememberSelection(row);
        navigate(target);
    } else if (item.size < 0) {
        setError(tr("This item can’t be opened as a document."));
    } else {
        clearError();
        if (choose)
            emit chooseApplication(target);
        else
            emit documentRequested(target);
    }
}

bool FileModel::beginEdit(int row)
{
    if (!valid() || busy() || d->edit || row < -1 || row >= count())
        return false;
    auto stream = d->folder.reopen(path());
    if (!stream || (row >= 0 && !d->folder.items.at(row).usable)) {
        setError(changed());
        return false;
    }
    clearError();
    d->edit = Edit{std::move(stream), row == -1 ? Item{} : d->folder.items.at(row)};
    return true;
}

void FileModel::cancelEdit()
{
    if (d->edit && !mutating()) {
        d->edit.reset();
        refresh();
    }
}

void FileModel::createFolder(const QString &name)
{
    submitNameChange({}, name);
}

void FileModel::renameItem(const QString &oldName, const QString &newName)
{
    if (oldName.isEmpty()) {
        emit mutationFinished(changed());
        return;
    }
    submitNameChange(oldName, newName);
}

void FileModel::submitNameChange(const QString &oldName, const QString &newName)
{
    if (!valid() || busy() || !d->edit || d->edit->source.name != oldName) {
        emit mutationFinished(changed());
        return;
    }
    if (newName.trimmed().isEmpty() || newName == "." || newName == ".." || newName.contains('/')
        || newName.contains(QChar::Null) || !newName.isValidUtf16()) {
        emit mutationFinished(tr("Enter a single name without a slash, other than “.” or “..”."));
        return;
    }

    auto *job = new QFutureWatcher<QString>(this);
    d->write = job;
    emit stateChanged();
    connect(job, &QFutureWatcher<QString>::finished, this, [this, job, newName] {
        job->deleteLater();
        if (job != d->write)
            return;
        d->write = nullptr;
        const auto message = job->result();
        if (message.isEmpty()) {
            const auto old = d->edit->source.name;
            d->edit.reset();
            const auto output = Transfers::describeForUndo(QDir(path()).filePath(newName));
            d->history[d->current].selected = newName;
            d->history[d->current].identity = output.value("identity").toString();
            if (old != newName)
                emit itemChanged(output, old);
            if (!d->filter.isEmpty() && !newName.contains(d->filter, Qt::CaseInsensitive)) {
                d->filter.clear();
                emit filterChanged();
            }
            if (newName.startsWith('.') && !d->hidden) {
                d->hidden = true;
                emit showHiddenChanged();
            }
            refresh();
        } else {
            emit stateChanged();
        }
        emit mutationFinished(message);
    });
    job->setFuture(QtConcurrent::run([location = path(), edit = *d->edit, newName](QPromise<QString> &promise) {
        if (!promise.isCanceled())
            promise.addResult(writeItem(location, edit.stream, edit.source, newName));
    }));
}

} // namespace HyprShelld
