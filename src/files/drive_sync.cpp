#include "drive_sync.h"
#include "secret_paths.h"
#include "drive_local.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QLockFile>
#include <QObject>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <dirent.h>
#include <linux/openat2.h>
#include <sys/syscall.h>

namespace HyprShelld::Drives {
namespace {
using Map = QVariantMap;
using Run = std::function<Map(const Map &)>;
using Current = std::function<bool()>;
constexpr int maxEntries = 1024;
constexpr int maxFolders = 128;
constexpr int maxPins = 64;
constexpr qint64 maxJournal = 4 * 1024 * 1024;
constexpr qint64 mib = 1024 * 1024;

QString tr(const char *s) { return QObject::tr(s); }
QString journalError() { return tr("Offline records are unavailable. Check permissions and free space."); }
QString changed() { return tr("The drive or local folder changed. Check both locations before continuing."); }
QString unsupported() { return tr("This drive or selection does not support guarded offline updates. Save a copy instead."); }
QString limits() { return tr("Check the offline storage limit, file sizes and number of items."); }
QString conflict() { return tr("Both copies changed. Review conflicts to choose a version for each file."); }
QString uncertain() { return tr("Upload unconfirmed. Check the drive and sync again to compare both copies."); }
QString digest(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

struct Descriptor {
    explicit Descriptor(int fd) : fd(fd) {}
    ~Descriptor() { if (fd >= 0) ::close(fd); }
    Q_DISABLE_COPY(Descriptor)
    int fd;
};

int openLocal(const QString &path, bool directory)
{
    if (!QDir::isAbsolutePath(path) || QDir::cleanPath(path) != path || path.contains(QChar::Null))
        return -1;
    struct open_how how{};
    how.flags = O_CLOEXEC | O_RDONLY | O_NONBLOCK | (directory ? O_DIRECTORY : 0);
    how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
    return ::syscall(SYS_openat2, AT_FDCWD, QFile::encodeName(path).constData(), &how, sizeof how);
}

QString inode(const struct stat &st)
{
    return QString::number(st.st_dev) + ':' + QString::number(st.st_ino);
}

QString folderId(const QString &path)
{
    const Descriptor fd(openLocal(path, true));
    struct stat st{};
    return ::fstat(fd.fd, &st) ? QString() : inode(st);
}

bool privateFolder(const QString &path)
{
    const auto perms = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;
    if (!QDir().mkpath(path, perms))
        return false;
    const Descriptor fd(openLocal(path, true));
    struct stat st{};
    return !::fstat(fd.fd, &st) && st.st_uid == ::geteuid() && !(st.st_mode & 0077);
}

QString keyFor(const Map &drive)
{
    QStringList fields;
    for (const auto *key : {"provider", "adapter", "id", "accountId", "generation"}) {
        const auto value = drive.value(key).toString();
        if (value.isEmpty() || value.contains(QChar::Null))
            return {};
        fields.append(value);
    }
    return digest(fields.join(QChar::Null).toUtf8());
}

QString nameOf(const QString &path) { return path.section('/', -1); }
QString parentOf(const QString &path) { return QFileInfo(path).absolutePath(); }
bool strongRevision(const QString &tag)
{
    static const QRegularExpression pattern(QStringLiteral(R"(\A"[!#-~]{0,1022}"\z)"));
    return pattern.match(tag).hasMatch();
}

bool validRoot(const QString &path)
{
    return safePath(path) && path != "/" && !path.contains("/.") && path.size() <= 1024;
}

QString managedPath(const QString &root, const QString &remote)
{
    return root + "/copies/" + digest(remote.toUtf8()) + '/' + nameOf(remote);
}

bool validPin(const Map &pin, const QString &root)
{
    const auto remote = pin.value("path").toString();
    const auto local = pin.value("local").toString();
    const auto limit = pin.value("limitMiB").toLongLong();
    return validRoot(remote) && QDir::isAbsolutePath(local) && QDir::cleanPath(local) == local
        && !local.contains(QChar::Null) && nameOf(local) == nameOf(remote)
        && (!pin.value("managed").toBool() || local == managedPath(root, remote))
        && !pin.value("parentId").toString().isEmpty() && limit >= 1 && limit <= 16384
        && pin.value("files").toMap().size() <= maxEntries;
}

// A damaged baseline must not turn a deletion into a new upload. Check
// persisted snapshots before listing the provider or rewriting the journal.
bool validBaseline(const Map &pin)
{
    const auto root = pin.value("path").toString();
    const auto entries = pin.value("files").toMap();
    if (pin.value("files").typeId() != QMetaType::QVariantMap
        || pin.value("count", -1).toInt() != entries.size()
        || ((!entries.isEmpty() || pin.value("initialized").toBool()) && !entries.contains(root)))
        return false;

    qint64 bytes = 0;
    static const QRegularExpression hash("^[a-f0-9]{64}$");
    for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
        const auto entry = it.value().toMap();
        const auto size = entry.value("size", -1).toLongLong();
        const auto folder = entry.value("folder");
        if (!validRoot(it.key()) || (it.key() != root && !it.key().startsWith(root + '/'))
            || folder.typeId() != QMetaType::Bool || size < 0 || size > fileLimit
            || (it.key() == root && folder != pin.value("folder")))
            return false;
        if (folder.toBool()) {
            if (size != 0 || !entry.value("hash").toString().isEmpty())
                return false;
        } else if (!hash.match(entry.value("hash").toString()).hasMatch()
                   || !strongRevision(entry.value("revision").toString())) {
            return false;
        }
        bytes += size;
    }
    return bytes == pin.value("bytes", -1).toLongLong();
}

struct Records {
    QString root;
    Map pins;
    Map retained{};

    bool read()
    {
        const Descriptor fd(openLocal(root + "/pins.json", false));
        if (fd.fd < 0)
            return errno == ENOENT;
        struct stat st{};
        QFile input;
        if (::fstat(fd.fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_uid != ::geteuid()
            || (st.st_mode & 0077) || st.st_size <= 0 || st.st_size > maxJournal || !input.open(fd.fd, QFile::ReadOnly))
            return false;
        const auto data = QJsonDocument::fromJson(input.read(maxJournal + 1)).toVariant().toMap();
        if (data.value("version").toInt() != 1 || data.value("binding") != nameOf(root)
            || data.value("pins").typeId() != QMetaType::QVariantMap
            || (data.contains("retained") && data.value("retained").typeId() != QMetaType::QVariantMap))
            return false;
        pins = data.value("pins").toMap();
        retained = data.value("retained").toMap();
        for (auto it = retained.cbegin(); it != retained.cend(); ++it)
            if (!validRoot(it.key()) || it.value().typeId() != QMetaType::QString)
                return false;
        for (auto it = pins.cbegin(); it != pins.cend(); ++it) {
            const auto pin = it.value().toMap();
            if (!validPin(pin, root) || !validBaseline(pin) || pin.value("path").toString() != it.key())
                return false;
        }
        return pins.size() <= maxPins;
    }

    bool write()
    {
        const Map data{{"version", 1}, {"binding", nameOf(root)}, {"pins", pins}, {"retained", retained}};
        const auto bytes = QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact);
        const Descriptor parent(openLocal(root, true));
        if (bytes.isEmpty() || bytes.size() > maxJournal || parent.fd < 0)
            return false;
        QSaveFile output(QString("/proc/self/fd/%1/pins.json").arg(parent.fd));
        output.setDirectWriteFallback(false);
        return output.open(QFile::WriteOnly) && output.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
            && output.write(bytes) == bytes.size() && output.flush() && !::fsync(output.handle())
            && output.commit() && !::fsync(parent.fd);
    }

    QVariantList rows() const
    {
        QVariantList result;
        for (const auto &value : pins) {
            auto pin = value.toMap();
            if (SecretPaths::Snapshot{}.excludes(pin.value("local").toString()))
                continue;
            for (const auto *key : {"files", "parentId", "rootId", "intent"})
                pin.remove(key);
            if (pin.contains("savedCopy"))
                pin["savedFolder"] = parentOf(pin.value("savedCopy").toString());
            result.append(pin);
        }
        return result;
    }
};

struct Item {
    bool folder = false;
    qint64 size = 0;
    QString revision;
    QString hash;
    QString id;
    QString modified;
};

using Tree = QMap<QString, Item>;

bool fingerprint(int fd, Item &item)
{
    struct stat before{}, after{};
    if (::fstat(fd, &before) || !S_ISREG(before.st_mode) || before.st_nlink != 1
        || before.st_size < 0 || before.st_size > fileLimit)
        return false;
    QFile file;
    if (!file.open(fd, QFile::ReadOnly))
        return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 left = before.st_size;
    while (left) {
        const auto chunk = file.read(qMin<qint64>(left, 256 * 1024));
        if (chunk.isEmpty())
            return false;
        hash.addData(chunk);
        left -= chunk.size();
    }
    if (::fstat(fd, &after) || before.st_size != after.st_size
        || before.st_ctim.tv_sec != after.st_ctim.tv_sec || before.st_ctim.tv_nsec != after.st_ctim.tv_nsec)
        return false;
    item.id = inode(after);
    item.modified = QDateTime::fromSecsSinceEpoch(after.st_mtim.tv_sec, QTimeZone::UTC).toString(Qt::ISODate);
    item.size = after.st_size;
    item.hash = QString::fromLatin1(hash.result().toHex());
    return true;
}

bool fingerprint(const QString &path, Item &item)
{
    const Descriptor file(openLocal(path, false));
    return fingerprint(file.fd, item);
}

struct Inventory {
    Tree tree;
    qint64 bytes = 0;
    int folders = 0;
    qint64 limit;

    bool add(const QString &path, const Item &item)
    {
        if (!validRoot(path) || path.count('/') > 32 || tree.contains(path) || tree.size() >= maxEntries
            || item.size < 0 || item.size > fileLimit || bytes + item.size > limit || (item.folder && ++folders > maxFolders))
            return false;
        tree.insert(path, item);
        bytes += item.size;
        return true;
    }

    QString scanLocal(const QString &local, const QString &path)
    {
        struct stat st{};
        if (::lstat(QFile::encodeName(local).constData(), &st))
            return changed();
        Item item;
        item.folder = S_ISDIR(st.st_mode);
        if (!item.folder) {
            if (!S_ISREG(st.st_mode) || !fingerprint(local, item))
                return tr("Offline folders require regular files without links, each up to 256 MiB.");
            return add(path, item) ? QString() : limits();
        }
        if (SecretPaths::Snapshot{}.excludes(local))
            return tr("Choose a sync location outside Secret Folder.");
        item.id = folderId(local);
        if (item.id.isEmpty() || !add(path, item))
            return limits();
        Descriptor fd(openLocal(local, true));
        DIR *dir = fd.fd < 0 ? nullptr : ::fdopendir(fd.fd);
        if (!dir)
            return changed();
        fd.fd = -1;
        const auto close = qScopeGuard([&] { ::closedir(dir); });
        for (;;) {
            errno = 0;
            const auto *entry = ::readdir(dir);
            if (!entry)
                return errno ? changed() : QString{};
            const QByteArray bytes(entry->d_name);
            if (bytes == "." || bytes == "..")
                continue;
            if (!bytes.isValidUtf8() || bytes.startsWith('.'))
                return tr("Move hidden or unsupported items outside the offline folder before syncing.");
            const auto suffix = "/" + QString::fromUtf8(bytes);
            if (auto error = scanLocal(local + suffix, path + suffix); !error.isEmpty())
                return error;
        }
    }

    QString scanRemote(const QString &path, bool folder, const Run &run)
    {
        const auto directory = folder ? path : parentOf(path);
        if (folder) {
            Item item;
            item.folder = true;
            if (!add(path, item))
                return limits();
        }
        const auto result = run({{"operation", "list"}, {"path", directory}});
        if (!result.value("ok").toBool())
            return result.value("error").toString().isEmpty() ? changed() : result.value("error").toString();
        if (result.value("items").typeId() != QMetaType::QVariantList)
            return changed();
        QStringList children;
        for (const auto &value : result.value("items").toList()) {
            const auto row = value.toMap();
            const auto child = row.value("path").toString();
            if (!safePath(child) || parentOf(child) != directory || row.value("name").toString() != nameOf(child)
                || row.value("folder").typeId() != QMetaType::Bool)
                return changed();
            if (!folder && child != path)
                continue;
            if (row.value("folder").toBool()) {
                if (!folder || children.contains(child))
                    return changed();
                children.append(child);
                if (children.size() > maxFolders)
                    return limits();
            } else {
                Item item;
                item.revision = row.value("revision").toString();
                item.modified = row.value("modified").toString();
                item.size = row.value("size", -1).toLongLong();
                if (!strongRevision(item.revision))
                    return unsupported();
                if (!add(child, item))
                    return limits();
            }
        }
        for (const auto &subdir : children) {
            if (auto error = scanRemote(subdir, true, run); !error.isEmpty())
                return error;
        }
        return {};
    }
};

Map baseline(const Item &item)
{
    return {{"folder", item.folder}, {"hash", item.hash}, {"revision", item.revision}, {"size", item.size}};
}

bool safeParent(const Map &pin)
{
    const auto local = pin.value("local").toString();
    return !SecretPaths::protectedTree(local) && folderId(parentOf(local)) == pin.value("parentId").toString()
        && (pin.value("rootId").toString().isEmpty() || folderId(local) == pin.value("rootId").toString());
}

bool absent(const QString &path)
{
    struct stat st{};
    return ::lstat(QFile::encodeName(path).constData(), &st) != 0 && errno == ENOENT;
}

QString freeCopy(const Map &pin)
{
    if (!pin.value("managed").toBool() || !safeParent(pin) || pin.contains("intent"))
        return tr("Only clean managed copies can be removed here.");
    const auto local = pin.value("local").toString(), path = pin.value("path").toString();
    const auto base = pin.value("files").toMap();
    Inventory tree{{}, 0, 0, pin.value("limitMiB").toLongLong() * mib};
    const auto dirty = tr("Save your local changes before freeing space.");
    if (!tree.scanLocal(local, path).isEmpty() || tree.tree.size() != base.size())
        return dirty;
    for (auto it = tree.tree.cbegin(); it != tree.tree.cend(); ++it) {
        const auto row = base.value(it.key()).toMap();
        if (row.isEmpty() || it->folder != row.value("folder").toBool() || it->hash != row.value("hash").toString())
            return dirty;
    }
    // Only remove previously verified entries. A new file prevents rmdir
    // from removing its parent and never becomes part of the deletion.
    for (auto it = tree.tree.cend(); it != tree.tree.cbegin();) {
        --it;
        const auto file = local + it.key().sliced(path.size());
        const Descriptor dir(openLocal(parentOf(file), true));
        const auto leaf = QFile::encodeName(nameOf(file));
        struct stat st{};
        if (dir.fd < 0 || ::fstatat(dir.fd, leaf.constData(), &st, AT_SYMLINK_NOFOLLOW) || inode(st) != it->id)
            return dirty;
        if (!it->folder) {
            Item verify;
            if (!fingerprint(file, verify) || verify.id != it->id || verify.hash != it->hash)
                return dirty;
        }
        if (::unlinkat(dir.fd, leaf.constData(), it->folder ? AT_REMOVEDIR : 0))
            return dirty;
    }
    return {};
}

struct Sync {
    Records &records;
    const Run &run;
    const Current &current;
    Map &pin;
    const QString path = pin.value("path").toString();
    const QString local = pin.value("local").toString();
    Map base = pin.value("files").toMap();
    const qint64 limit = pin.value("limitMiB").toLongLong() * mib;
    Inventory remote{{}, 0, 0, limit};
    Inventory disk{{}, 0, 0, limit};
    QString status = "attention";

    bool save(const QString &state, const QString &error = {})
    {
        pin["status"] = state;
        pin["canKeepBoth"] = state == "conflict" && error == conflict();
        pin["error"] = error;
        pin["files"] = base;
        pin["count"] = base.size();
        qint64 size = 0;
        for (const auto &v : std::as_const(base))
            size += v.toMap().value("size").toLongLong();
        pin["bytes"] = size;
        records.pins[path] = pin;
        return records.write();
    }

    bool valid() const { return safeParent(pin) && current(); }
    QString localPath(const QString &item) const { return local + item.sliced(path.size()); }

    // A provider operation with an uncertain outcome is never replayed by
    // the background scheduler. Explicit sync compares the current bytes.
    QString upload(const QString &key, const Item &item, const QString &revision)
    {
        LocalTransfer localFile;
        QTemporaryFile copy(records.root + "/upload-XXXXXX");
        Item check;
        struct stat before{};
        if (!item.folder && (!localFile.open(localPath(key), false) || ::fstat(localFile.file.handle(), &before)
            || inode(before) != item.id || !snapshot(localFile.file, copy) || !fingerprint(copy.fileName(), check) || check.hash != item.hash))
            return changed();
        pin["intent"] = Map{{"path", key}, {"hash", item.hash}, {"revision", revision}, {"folder", item.folder}};
        if (!save("attention", uncertain()))
            return journalError();
        if (!valid())
            return changed();
        Map request{{"operation", item.folder ? "mkdir" : "upload"}, {"path", key}};
        if (!item.folder) {
            request["local"] = copy.fileName();
            request["revision"] = revision;
        }
        const auto response = run(request);
        const auto tag = response.value("revision").toString();
        if (!valid() || !response.value("ok").toBool() || (!item.folder && (!strongRevision(tag) || tag == revision)))
            return uncertain();
        auto published = item;
        published.revision = tag;
        // Record the confirmed server revision even when an editor saved
        // again during the request. The next sync can send that newer edit.
        base[key] = baseline(published);
        pin.remove("intent");
        const Descriptor source(openLocal(localPath(key), item.folder));
        struct stat after{};
        if (::fstat(source.fd, &after) || (item.folder ? inode(after) != item.id
            : Transfers::identity(after) != Transfers::identity(before)))
            return tr("The local item changed during upload. Sync again to check for newer edits.");
        return {};
    }

    // Recovery copies are durable and discoverable before either live version
    // is replaced. A failed write may leave a copy, but cannot authorize a write.
    QString archiveVersion(const QString &source, const Item &version, const QString &name)
    {
        QString folder;
        if (pin.contains("savedCopy")) {
            folder = parentOf(pin.value("savedCopy").toString());
            if (folder == local || (folder != parentOf(local) && parentOf(folder) != parentOf(local)))
                return changed();
        }
        if (folder.isEmpty() || absent(folder)) {
            QTemporaryDir backups(parentOf(local) + "/Earlier copies-XXXXXX");
            if (!backups.isValid())
                return tr("Cannot create a folder for earlier copies.");
            folder = backups.path();
            backups.setAutoRemove(false);
        }
        const auto target = QDir(folder).filePath(name);
        const Descriptor dest(openLocal(folder, true));
        const Descriptor parent(openLocal(parentOf(folder), true));
        const Descriptor in(openLocal(source, false));
        QFile file;
        LocalTransfer copy;
        const auto failed = tr("Cannot save the earlier version. Check permissions and free space.");
        if (!valid() || dest.fd < 0 || parent.fd < 0 || in.fd < 0 || !file.open(in.fd, QFile::ReadOnly)
            || !copy.open(target, true))
            return failed;
        qint64 left = version.size;
        while (left > 0) {
            const auto chunk = file.read(qMin<qint64>(left, 256 * 1024));
            if (chunk.isEmpty() || copy.file.write(chunk) != chunk.size())
                return failed;
            left -= chunk.size();
        }
        Item written;
        if (!valid() || !copy.publish() || ::fsync(dest.fd) || ::fsync(parent.fd)
            || !fingerprint(target, written) || written.hash != version.hash)
            return failed;
        pin["savedCopy"] = target;
        return {};
    }

    QString download(const QString &key, Item incoming, const Item &existing, bool preserve, bool compare,
                     const QString &choice = {})
    {
        const auto output = localPath(key);
        const auto parent = parentOf(output);
        const auto filename = QFile::encodeName(nameOf(output));
        const Descriptor dir(openLocal(parent, true));
        if (dir.fd < 0 || !valid())
            return changed();
        if (incoming.folder) {
            if (::mkdirat(dir.fd, filename.constData(), 0700))
                return changed();
            if (key == path)
                pin["rootId"] = folderId(local);
            base[key] = baseline(incoming);
            return {};
        }

        QTemporaryDir staging(parent + "/.hyprshelld-sync-XXXXXX");
        if (!staging.isValid())
            return tr("Cannot stage a download in the selected folder.");
        const auto staged = staging.filePath("incoming");
        const auto revision = incoming.revision;
        const auto result = run({{"operation", "download"}, {"path", key}, {"local", staged}, {"revision", revision}});
        const auto tag = result.value("revision").toString();
        if (!result.value("ok").toBool() || (!tag.isEmpty() && tag != revision))
            return result.value("error").toString().isEmpty() ? changed() : result.value("error").toString();
        Item received;
        if (!valid() || !fingerprint(staged, received) || received.size != incoming.size)
            return changed();
        incoming.hash = received.hash;
        if (compare) {
            Item verify;
            if (!fingerprint(output, verify) || existing.id != verify.id || existing.hash != verify.hash)
                return changed();
            if (incoming.hash == existing.hash) {
                base[key] = baseline(incoming);
                pin.remove("intent");
                return {};
            }
            if (!preserve) {
                status = "conflict";
                return conflict();
            }
        }
        if (preserve) {
            const auto suffix = QUuid::createUuid().toString(QUuid::WithoutBraces) + "-" + nameOf(output).left(48);
            if (choice == "local" || choice == "both") {
                const auto error = archiveVersion(staged, incoming, "Drive-" + suffix);
                if (!error.isEmpty())
                    return error;
            }
            if (choice != "local") {
                const auto error = archiveVersion(output, existing, "Local-" + suffix);
                if (!error.isEmpty())
                    return error;
            }
            if (!save("conflict", conflict()))
                return journalError();
            if (choice == "local")
                return upload(key, existing, revision);
        }
        const Descriptor temp(openLocal(staging.path(), true));
        if (temp.fd < 0 || !valid())
            return changed();
        if (existing.hash.isEmpty()) {
            if (::renameat2(temp.fd, "incoming", dir.fd, filename.constData(), RENAME_NOREPLACE))
                return changed();
        } else {
            Item verify;
            if (!fingerprint(output, verify) || existing.id != verify.id || existing.hash != verify.hash || !valid())
                return changed();
            if (::renameat2(temp.fd, "incoming", dir.fd, filename.constData(), RENAME_EXCHANGE))
                return changed();
            // Never clean up data we cannot prove belonged to the previous
            // revision, including a racing editor's replacement.
            staging.setAutoRemove(false);
            Item displaced;
            if (!fingerprint(staged, displaced) || displaced.id != existing.id || displaced.hash != existing.hash) {
                status = "conflict";
                return tr("The local copy changed during sync. Review the displaced file at %1.").arg(staged);
            }
            staging.setAutoRemove(true);
        }
        if (::fsync(dir.fd))
            return changed();
        pin.remove("intent");
        base[key] = baseline(incoming);
        return {};
    }

    QString scan(QStringList &keys, bool reviewing)
    {
        if (!valid())
            return changed();
        const bool folder = pin.value("folder").toBool();
        if (auto error = remote.scanRemote(path, folder, run); !error.isEmpty())
            return error;
        if (!absent(local)) {
            if (auto error = disk.scanLocal(local, path); !error.isEmpty())
                return error;
        }
        if (!valid())
            return changed();
        QSet<QString> all;
        int missing = 0;
        for (auto it = base.cbegin(); it != base.cend(); ++it) {
            if (!remote.tree.contains(it.key()) || !disk.tree.contains(it.key()))
                ++missing;
        }
        if (!reviewing && (missing || !remote.tree.contains(path))) {
            status = "conflict";
            return missing >= 3 ? tr("Several items disappeared. Sync stopped before changing any files. Review both locations.")
                                : tr("An item disappeared. Restore it or stop syncing. No deletions were propagated.");
        }
        for (const auto &key : remote.tree.keys())
            all.insert(key);
        for (const auto &key : disk.tree.keys())
            all.insert(key);
        if (reviewing) {
            for (auto it = base.cbegin(); it != base.cend(); ++it)
                all.insert(it.key());
        }
        if (all.size() > maxEntries)
            return limits();
        keys = all.values();
        std::sort(keys.begin(), keys.end());
        qint64 budget = 0;
        int folders = 0;
        QSet<QString> folded;
        for (const auto &key : std::as_const(keys)) {
            const auto normalized = key.normalized(QString::NormalizationForm_C).toCaseFolded();
            if (folded.contains(normalized))
                return changed();
            folded.insert(normalized);
            const auto a = remote.tree.value(key), b = disk.tree.value(key);
            budget += qMax(a.size, b.size);
            if (budget > limit || ((a.folder || b.folder) && ++folders > maxFolders))
                return limits();
            if ((remote.tree.contains(key) && disk.tree.contains(key) && a.folder != b.folder)
                || (base.contains(key) && (remote.tree.contains(key) || disk.tree.contains(key))
                    && (remote.tree.contains(key) ? a : b).folder != base.value(key).toMap().value("folder").toBool()))
                return changed();
        }
        return {};
    }

    // A decision is bound to the reviewed version on both sides, the pin and
    // the account generation. Never take a local filename from the request.
    QString decisionToken(const QString &key, const Item &src, const Item &dst) const
    {
        const QVariantList values{nameOf(records.root), path, local, key, base.value(key), pin.value("intent"),
                                  dst.id, dst.hash, dst.modified, src.revision, src.size};
        return digest(QJsonDocument::fromVariant(values).toJson(QJsonDocument::Compact));
    }

    QString review(const Map &request, QVariantList &rows)
    {
        QStringList keys;
        if (auto error = scan(keys, true); !error.isEmpty())
            return error;
        const auto uncertainKey = pin.value("intent").toMap().value("path").toString();
        bool pending = false;
        for (const auto &key : std::as_const(keys)) {
            const auto prior = base.value(key).toMap();
            const bool hasLocal = disk.tree.contains(key), hasServer = remote.tree.contains(key);
            const auto src = remote.tree.value(key), dst = disk.tree.value(key);
            QString kind;
            if (!hasLocal || !hasServer) {
                if (prior.isEmpty()) {
                    pending = true;
                    continue;
                }
                kind = !hasLocal && !hasServer ? "missingBoth" : !hasLocal ? "missingLocal" : "missingServer";
            } else {
                const bool edited = !dst.folder && dst.hash != prior.value("hash").toString();
                const bool incoming = !src.folder && src.revision != prior.value("revision").toString();
                if (!(edited && incoming) && (key != uncertainKey || src.folder)) {
                    pending |= edited || incoming || prior.isEmpty();
                    continue;
                }
                kind = "edited";
            }
            Map row{{"path", key}, {"kind", kind}, {"folder", prior.value("folder", false)}, {"localSize", dst.size}, {"serverSize", src.size},
                    {"localModified", dst.modified}, {"serverModified", src.modified}};
            if (kind == "edited")
                row["token"] = decisionToken(key, src, dst);
            rows.append(row);
        }
        if (request.value("operation") == "review")
            return valid() ? QString{} : changed();

        const auto choice = request.value("choice").toString();
        const auto entry = request.value("entry").toString();
        const auto token = request.value("token").toString();
        if (!valid() || (choice != "local" && choice != "server" && choice != "both")
            || token.isEmpty() || std::none_of(rows.cbegin(), rows.cend(), [&](const auto &value) {
                const auto row = value.toMap();
                return row.value("path") == entry && row.value("token") == token;
            }))
            return tr("The conflict changed. Review both versions again.");
        if (!uncertainKey.isEmpty() && uncertainKey != entry)
            return tr("Review the unconfirmed upload first or sync again.");

        // Never run a whole sync as a side effect of choosing one file.
        const auto before = base.value(entry);
        const auto error = download(entry, remote.tree.value(entry), disk.tree.value(entry), true, true, choice);
        if (!error.isEmpty()) {
            // An editor may save again while the confirmed upload is in flight.
            // Keep the receipt so the next manual sync sees a local edit.
            if (base.value(entry) != before && !save("attention", error))
                return journalError();
            return error;
        }
        const bool more = rows.size() > 1;
        const auto state = more ? "conflict" : pending ? "attention" : "offline";
        const auto message = more ? tr("More items need review.")
                           : pending ? tr("Choose Sync now to check the remaining changes.") : QString{};
        return save(state, message) ? QString{} : journalError();
    }

    QString apply(bool keepBoth)
    {
        QStringList keys;
        if (auto error = scan(keys, false); !error.isEmpty())
            return error;
        const auto intent = pin.value("intent").toMap();
        const auto uncertainKey = intent.value("path").toString();
        if (!intent.isEmpty()) {
            if (!keys.contains(uncertainKey))
                return uncertain();
            keys.move(keys.indexOf(uncertainKey), 0);
        }
        if (!save(intent.isEmpty() ? "pending" : "attention"))
            return journalError();
        for (const auto &key : std::as_const(keys)) {
            const auto prior = base.value(key).toMap();
            const auto src = remote.tree.value(key), dst = disk.tree.value(key);
            const bool localOnly = !remote.tree.contains(key);
            const bool remoteOnly = !disk.tree.contains(key);
            const bool edited = !dst.folder && dst.hash != prior.value("hash").toString();
            const bool incoming = !src.folder && src.revision != prior.value("revision").toString();
            if (!localOnly && !remoteOnly && !edited && !incoming && !prior.isEmpty() && key != uncertainKey)
                continue;
            QString error;
            if (key == uncertainKey && !remoteOnly && !localOnly
                && (dst.folder || !edited || src.revision != intent.value("revision"))) {
                if (src.folder) {
                    base[key] = baseline(src);
                    pin.remove("intent");
                } else {
                    error = download(key, src, dst, keepBoth, true);
                }
            } else if (localOnly || (!remoteOnly && edited && !incoming)) {
                if (prior.isEmpty() && !pin.value("initialized").toBool())
                    return changed();
                error = upload(key, dst, prior.value("revision").toString());
            } else if (remoteOnly || incoming) {
                error = download(key, src, dst, keepBoth && edited, edited);
            } else {
                base[key] = baseline(src);
            }
            if (!error.isEmpty())
                return error;
            if (!save("pending"))
                return journalError();
        }
        if (!valid())
            return changed();
        pin["initialized"] = true;
        return {};
    }
};

QString inventory(const QString &parent, QVariantList &rows, bool includeRetained = false)
{
    const auto roots = QDir(parent).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    static const QRegularExpression digestName("^[a-f0-9]{64}$");
    for (const auto &name : roots) {
        if (!digestName.match(name).hasMatch())
            continue;
        Records records{parent + '/' + name, {}};
        if (!records.read() || rows.size() + records.pins.size() > maxEntries)
            return journalError();
        for (auto row : records.rows()) {
            auto item = row.toMap();
            item["status"] = "stopped";
            rows.append(item);
        }
        if (includeRetained) {
            for (auto it = records.retained.cbegin(); it != records.retained.cend(); ++it) {
                const auto folder = parentOf(managedPath(records.root, it.key()));
                if (folderId(folder).isEmpty() || QDir(folder).isEmpty())
                    continue;
                if (rows.size() >= maxEntries)
                    return journalError();
                rows.append(Map{{"name", tr("Saved files from %1").arg(it.value().toString())},
                                {"path", it.key()}, {"local", folder}, {"folder", true}, {"status", "stopped"}});
            }
        }
    }
    return {};
}

Map reply(const QString &error, const QVariantList &items = {}, qint64 bytes = 0, int count = 0)
{
    return {{"ok", error.isEmpty()}, {"error", error}, {"items", items}, {"bytes", bytes}, {"count", count}};
}

} // namespace

QVariantMap syncDrive(const QVariantMap &drive, const QVariantMap &request, const Run &run, const Current &current)
{
    const auto op = request.value("operation").toString();
    const auto path = request.value("path").toString();
    const auto state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    const auto parent = state + "/hyprshelld/files/offline";
    if (!QDir::isAbsolutePath(state) || !privateFolder(parent))
        return reply(journalError());
    if (request.value("automatic").toBool() && op != "sync")
        return reply(unsupported());
    if (op == "recoveries") {
        // Local recovery never grants access to a provider.
        QVariantList rows;
        const auto error = inventory(parent, rows, true);
        return reply(error, rows);
    }
    const auto key = keyFor(drive);
    if (key.isEmpty())
        return reply(unsupported());
    Records records{parent + '/' + key, {}};
    if (!privateFolder(records.root))
        return reply(journalError());
    QLockFile lock(records.root + "/sync.lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock())
        return reply(tr("This drive already has a sync in progress."));
    if (!records.read())
        return reply(journalError());
    const auto report = [&](const QString &problem = {}) { return reply(problem, records.rows()); };
    if (op == "offline")
        return report();
    if (!validRoot(path))
        return report(unsupported());
    auto pin = records.pins.value(path).toMap();
    const auto status = pin.value("status").toString();
    if (op == "pause" || op == "stop" || op == "free" || op == "forget") {
        if (pin.isEmpty() || (status == "stopped" && op == "pause") || (op == "forget" && status != "stopped"))
            return report(unsupported());
        if (op == "free" || op == "forget") {
            if (op == "free") {
                if (auto error = freeCopy(pin); !error.isEmpty())
                    return report(error);
            }
            // Private storage still holding edits or earlier versions must
            // remain discoverable even after the selection is released.
            if (pin.value("managed").toBool() && !QDir(parentOf(managedPath(records.root, path))).isEmpty())
                records.retained[path] = pin.value("name").toString();
            records.pins.remove(path);
        } else {
            pin["status"] = op == "pause" ? "paused" : "stopped";
            records.pins[path] = pin;
        }
        return report(records.write() ? QString() : journalError());
    }
    const bool reviewing = op == "review" || op == "resolve";
    if (!reviewing && op != "pin" && op != "sync" && op != "resume" && op != "keepBoth" && op != "estimate")
        return report(unsupported());
    if (drive.value("adapter") != "webdav" || !run || !current || !current())
        return report(unsupported());

    QLockFile selectionLock(parent + "/selection.lock");
    if (op == "pin" && !selectionLock.tryLock())
        return report(tr("Another drive is setting up an offline copy."));
    if (op == "estimate" || op == "pin") {
        const bool folder = request.value("folder").toBool();
        const auto limit = request.value("limitMiB", 1024).toLongLong();
        if (limit < 1 || limit > 16384)
            return report(limits());
        if (op == "estimate") {
            Inventory remote{{}, 0, 0, 16384 * mib};
            if (auto problem = remote.scanRemote(path, folder, run); !problem.isEmpty())
                return report(problem);
            if (!remote.tree.contains(path) || !current())
                return report(changed());
            return reply({}, records.rows(), remote.bytes, remote.tree.size());
        }
        if (records.pins.size() >= maxPins)
            return report(limits());
        for (auto it = records.pins.cbegin(); it != records.pins.cend(); ++it) {
            if (path == it.key() || path.startsWith(it.key() + "/") || it.key().startsWith(path + "/"))
                return report(tr("This item already overlaps an offline selection."));
        }
        const auto target = request.value("local").toString();
        const bool managed = target.isEmpty();
        const auto local = managed ? managedPath(records.root, path) : QDir(target).filePath(nameOf(path));
        if (SecretPaths::protectedTree(local))
            return report(tr("Choose a sync location outside Secret Folder."));
        if ((managed && !privateFolder(parentOf(local))) || (!managed && (!QDir::isAbsolutePath(target)
            || QDir::cleanPath(target) != target || target == parent || target.startsWith(parent + "/"))))
            return report(changed());
        if (!managed) {
            // A nested selection would silently include another account's
            // copies in the outer selection's next upload.
            QVariantList others;
            if (auto error = inventory(parent, others); !error.isEmpty())
                return report(error);
            for (const auto &value : std::as_const(others)) {
                const auto existing = value.toMap().value("local").toString();
                if (local == existing || local.startsWith(existing + "/") || existing.startsWith(local + "/"))
                    return report(tr("Choose a location outside other synced folders."));
            }
        }
        if (!absent(local))
            return report(tr("Choose another folder. An item already exists at this location."));
        pin = {{"path", path}, {"local", local}, {"managed", managed}, {"folder", folder},
               {"parentId", folderId(parentOf(local))}, {"limitMiB", limit}, {"name", drive.value("name")}};
        if (!validPin(pin, records.root))
            return report(changed());
    } else if (pin.isEmpty() || status == "stopped" || (op == "resume" && status != "paused")
               || (status == "paused" && op != "resume") || (op == "keepBoth" && !pin.value("canKeepBoth").toBool())
               || (request.value("automatic").toBool() && (pin.contains("intent") || (status != "pending" && status != "offline")))) {
        return report(tr("Review this offline copy before continuing."));
    }

    Sync session{records, run, current, pin};
    if (reviewing) {
        if (status != "conflict")
            return report(tr("Sync again to check for conflicts."));
        QVariantList rows;
        const auto error = session.review(request, rows);
        auto response = report(error);
        if (op == "review" && error.isEmpty())
            response["conflicts"] = rows;
        return response;
    }
    const auto result = session.apply(op == "keepBoth");
    if (op == "pin" && !result.isEmpty() && !records.pins.contains(path))
        return report(result);
    if (!session.save(result.isEmpty() ? QStringLiteral("offline") : session.status, result))
        return report(journalError());
    return report(result);
}

} // namespace HyprShelld::Drives
