#include "transfer_engine.h"
#include "secret_paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSet>
#include <QUuid>
#include <QtEndian>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <limits>
#include <linux/limits.h>
#include <linux/magic.h>
#include <linux/posix_acl.h>
#include <linux/posix_acl_xattr.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/vfs.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace HyprShelld::Transfers {
namespace {

using Stat = struct stat;

struct Descriptor {
    explicit Descriptor(int fd) : fd(fd) {}
    ~Descriptor() { if (fd >= 0) ::close(fd); }
    Q_DISABLE_COPY(Descriptor)
    int fd;
};

QString tr(const char *message)
{
    return QCoreApplication::translate("FileTransfer", message);
}

QVariantMap failure(int reason)
{
    QString message;
    switch (reason) {
    case 0:
        return {{"status", "cancelled"}, {"message", tr("Transfer cancelled.")}};
    case EACCES:
    case EPERM:
    case EROFS:
        message = tr("Check permissions to read the source and write to the destination.");
        break;
    case EDQUOT:
    case EFBIG:
    case ENOSPC:
        message = tr("There’s not enough space, or this file exceeds a storage limit.");
        break;
    case ENAMETOOLONG:
        message = tr("Choose a shorter name or path.");
        break;
    case EINVAL:
        message = tr("Choose a local item and a valid destination.");
        break;
    case ELOOP:
        message = tr("This folder is too deep or contains its destination.");
        break;
    case EEXIST:
    case ENOENT:
    case ESTALE:
    case ENOTDIR:
        message = tr("The item or destination changed. Review both locations before retrying.");
        break;
    case EXDEV:
    case EOPNOTSUPP:
        message = tr("This item or file system does not support the requested operation.");
        break;
    default:
        message = tr("The transfer failed. Check the storage device and try again.");
    }
    return {{"status", "error"}, {"message", message}};
}

bool validPath(const QString &path)
{
    return path.startsWith('/') && !path.contains(QChar::Null) && path.isValidUtf16()
        && path == QDir::cleanPath(path) && QFile::decodeName(QFile::encodeName(path)) == path;
}

bool same(const Stat &a, const Stat &b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

bool equalTime(const timespec &a, const timespec &b)
{
    return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec;
}

enum class Check { Exact, Renamed, NetworkStage };

bool kernelSmb(const struct statfs &fs)
{
    return fs.f_type == CIFS_SUPER_MAGIC || fs.f_type == SMB2_SUPER_MAGIC;
}

// On NFS and kernel SMB both timestamps can settle after close.
// Only Files' own staged copies and probes
// can use this exception. Never relax the source or conflict revision.
Check stagingCheck(int fd)
{
    struct statfs fs{};
    if (!::fstatfs(fd, &fs) && (kernelSmb(fs) || fs.f_type == NFS_SUPER_MAGIC))
        return Check::NetworkStage;
    return Check::Exact;
}

Check afterRename(Check check)
{
    return check == Check::NetworkStage ? check : Check::Renamed;
}

bool sameMetadata(const Stat &a, const Stat &b, Check check = Check::Exact)
{
    if (a.st_size != b.st_size || a.st_mode != b.st_mode)
        return false;
    return check == Check::NetworkStage || (equalTime(a.st_mtim, b.st_mtim)
        && (check == Check::Renamed || equalTime(a.st_ctim, b.st_ctim)));
}

bool unchanged(const Stat &a, const Stat &b, Check check = Check::Exact)
{
    return same(a, b) && sameMetadata(a, b, check);
}

bool matches(int parent, const QByteArray &name, const Stat &expected, Check check = Check::Exact)
{
    Stat info{};
    return ::fstatat(parent, name.constData(), &info, AT_SYMLINK_NOFOLLOW) == 0
        && unchanged(expected, info, check);
}

bool supported(const Stat &info)
{
    return S_ISREG(info.st_mode) || S_ISDIR(info.st_mode) || S_ISLNK(info.st_mode);
}

QVariantMap description(const QString &path, const Stat &info)
{
    return {{"path", path}, {"identity", identity(info)},
            {"folder", bool(S_ISDIR(info.st_mode))}, {"link", bool(S_ISLNK(info.st_mode))},
            {"size", qint64(info.st_size)},
            {"modified", qint64(info.st_mtim.tv_sec) * 1000 + info.st_mtim.tv_nsec / 1000000}};
}

int openFolder(int parent, const QByteArray &name)
{
    return ::openat(parent, name.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
}

bool currentFolder(const QString &path, const Stat &expected)
{
    Stat now{};
    return ::stat(QFile::encodeName(path).constData(), &now) == 0 && same(now, expected);
}

bool inside(int destination, const Stat &source)
{
    Descriptor dir(::dup(destination));
    while (dir.fd >= 0) {
        Stat here{}, up{};
        if (::fstat(dir.fd, &here) != 0 || same(here, source))
            break;
        const int parent = ::openat(dir.fd, "..", O_PATH | O_DIRECTORY | O_CLOEXEC);
        ::close(dir.fd);
        dir.fd = parent;
        if (parent < 0 || ::fstat(parent, &up) != 0)
            break;
        if (same(here, up))
            return false;
    }
    return true;
}

QString numberedName(int dir, const QString &name, bool folder, const QSet<QString> &reserved)
{
    const auto dot = folder ? -1 : name.lastIndexOf('.');
    auto suffix = dot > 0 ? name.mid(dot) : QString();
    if (suffix.toUtf8().size() > 240)
        suffix.clear();
    auto stem = name.left(name.size() - suffix.size());
    for (int i = 2; i <= 10000; ++i) {
        const auto ending = QStringLiteral(" (%1)").arg(i) + suffix;
        while (stem.toUtf8().size() + ending.toUtf8().size() > 255)
            stem.chop(stem.back().isLowSurrogate() ? 2 : 1);
        const auto candidate = stem + ending;
        if (reserved.contains(candidate.toCaseFolded()))
            continue;
        Stat found{};
        if (::fstatat(dir, QFile::encodeName(candidate).constData(), &found, AT_SYMLINK_NOFOLLOW) != 0)
            return errno == ENOENT ? candidate : QString();
    }
    return {};
}

struct Item {
    QByteArray name;
    Stat original{};
    Stat staged{};
    std::vector<Item> children;
    // Set during copying, after the scan has stopped growing the child vectors.
    const Item *parent = nullptr;
    const Item *linked = nullptr;

    const Stat &stagedRevision() const { return linked ? linked->staged : staged; }
};

// A link changes ctime for the whole group, but cached attributes on
// previously staged names can still describe the previous link count.
bool stagedLinkMatches(int dir, const QByteArray &name, const Stat &expected, Check check)
{
    Stat current{};
    return refreshStat(dir, name, current) && unchanged(expected, current, check);
}

bool sameTree(int dir, const QByteArray &name, const Item &item, bool copy, Check check = Check::Exact)
{
    const auto &expected = copy ? item.stagedRevision() : item.original;
    if (copy && item.parent && S_ISREG(expected.st_mode) && item.original.st_nlink > 1)
        return stagedLinkMatches(dir, name, expected, check);
    if (!matches(dir, name, expected, check))
        return false;
    if (!S_ISDIR(expected.st_mode))
        return true;
    const Descriptor child(openFolder(dir, name));
    if (child.fd < 0)
        return false;
    for (const auto &entry : item.children)
        if (!sameTree(child.fd, entry.name, entry, copy, check == Check::Renamed ? Check::Exact : check))
            return false;
    return matches(dir, name, expected, check);
}

// A directory may gain new entries after it was scanned. Remove only
// explicitly recorded children and let rmdir refuse a nonempty folder.
bool removeTree(int dir, const QByteArray &name, const Item &item, bool staging,
                QHash<ino_t, Stat> &links)
{
    const auto expected = staging ? item.staged : links.value(item.original.st_ino, item.original);
    if (!expected.st_mode)
        return true;
    Stat info{};
    if (::fstatat(dir, name.constData(), &info, AT_SYMLINK_NOFOLLOW) != 0 || !same(expected, info)
        || (!staging && !unchanged(expected, info)))
        return false;
    if (!S_ISDIR(info.st_mode)) {
        if (staging || info.st_nlink == 1)
            return ::unlinkat(dir, name.constData(), 0) == 0;

        // Unlinking one name changes ctime on every remaining hard link.
        // Track our own revision through the open inode, keeping the usual
        // stale-file checks for subsequent entries on this source device.
        const Descriptor file(::openat(dir, name.constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC));
        Stat after{};
        if (file.fd < 0 || ::fstat(file.fd, &after) || !unchanged(info, after)
            || ::unlinkat(dir, name.constData(), 0) || ::fstat(file.fd, &after)
            || after.st_nlink + 1 != info.st_nlink || !unchanged(info, after, Check::Renamed))
            return false;
        links.insert(info.st_ino, after);
        return true;
    }
    const Descriptor child(openFolder(dir, name));
    if (child.fd < 0 || ::fstat(child.fd, &info) != 0 || !same(expected, info))
        return false;
    if (staging)
        ::fchmod(child.fd, 0700); // A share may refuse chmod yet allow removal.
    for (const auto &entry : item.children)
        if (!removeTree(child.fd, entry.name, entry, staging, links))
            return false;
    return ::fstatat(dir, name.constData(), &info, AT_SYMLINK_NOFOLLOW) == 0
        && same(expected, info) && ::unlinkat(dir, name.constData(), AT_REMOVEDIR) == 0;
}

bool metadataRefused(int error)
{
    return error == EOPNOTSUPP || error == ENOSYS || error == EPERM || error == EACCES;
}

bool attributeRefused(int error)
{
    return metadataRefused(error) || error == ENOSPC || error == EDQUOT
        || error == E2BIG || error == EFBIG || error == ERANGE || error == ENODATA || error == EINVAL;
}

// In an extended access ACL the group mode bits describe the mask, not
// the owning group. Removing a named entry must not give its subject more
// access through either the owning group or "other".
mode_t withoutAcl(const char *bytes, ssize_t size, mode_t mode)
{
    const auto owner = mode & 0700;
    using Entry = posix_acl_xattr_entry;
    constexpr auto header = sizeof(posix_acl_xattr_header);
    if (size < ssize_t(header) || (size - header) % sizeof(Entry)
        || qFromLittleEndian<quint32>(bytes) != POSIX_ACL_XATTR_VERSION)
        return owner;
    unsigned group = 0, mask = 7, named = 7, other = 0;
    bool hasNames = false;
    for (size_t i = header; i < size_t(size); i += sizeof(Entry)) {
        const unsigned rights = qFromLittleEndian<quint16>(bytes + i + offsetof(Entry, e_perm)) & 7;
        switch (qFromLittleEndian<quint16>(bytes + i + offsetof(Entry, e_tag))) {
        case ACL_GROUP_OBJ: group = rights; break;
        case ACL_OTHER: other = rights; break;
        case ACL_MASK: mask = rights; break;
        case ACL_GROUP:
        case ACL_USER: hasNames = true; named &= rights; break;
        case ACL_USER_OBJ: break;
        default: return owner;
        }
    }
    if (hasNames)
        named &= mask;
    return owner | ((group & mask & named) << 3) | (other & named);
}

bool supportsHoles(int fd)
{
    // An ordinary SEEK_SET succeeds even on fully allocated file systems.
    // Use bounded writes on unknown mounts instead of one large extension.
    struct statfs fs{};
    if (::fstatfs(fd, &fs))
        return false;
    switch (fs.f_type) {
    case EXT4_SUPER_MAGIC:
    case TMPFS_MAGIC:
    case XFS_SUPER_MAGIC:
    case BTRFS_SUPER_MAGIC:
    case F2FS_SUPER_MAGIC:
        return true;
    default:
        return false;
    }
}

bool hole(int fd, off_t offset, const char *bytes, ssize_t length)
{
    if (!std::all_of(bytes, bytes + length, [](char byte) { return byte == 0; }))
        return false;
    const auto next = ::lseek(fd, offset, SEEK_DATA);
    return next >= offset + length || (next == -1 && errno == ENXIO);
}

// Each top-level copy is published as one object. Scan first so progress
// covers whole folders and a failed copy never turns into a partial move.
struct Copy {
    const Progress &progress;
    const Stat &destination;
    dev_t sourceDevice;
    bool verify;
    Check stagedCheck;
    qint64 total = 0;
    qint64 done = 0;
    QByteArray buffer = QByteArray(256 * 1024, Qt::Uninitialized);
    QByteArray readback = QByteArray(verify ? buffer.size() : 0, Qt::Uninitialized);
    int stagedRoot = -1;
    QHash<ino_t, Item *> firstByInode{};
    bool splitLinks = false;
    bool lostTags = false;
    QByteArray names = QByteArray(XATTR_LIST_MAX, Qt::Uninitialized);

    bool proceed() const { return !progress || progress(done, total); }

    // Return a positive errno on failure, -1 for cancellation, or zero.
    int scan(int parent, Item &item, int depth = 0)
    {
        if (progress && !progress(0, 0))
            return -1;
        if (depth > 120 || same(item.original, destination))
            return ELOOP;
        if (item.original.st_dev != sourceDevice || !supported(item.original))
            return EOPNOTSUPP;
        if (S_ISREG(item.original.st_mode)) {
            if (item.original.st_size < 0 || item.original.st_size > std::numeric_limits<qint64>::max() - total)
                return EFBIG;
            total += item.original.st_size;
        }
        if (!S_ISDIR(item.original.st_mode))
            return 0;

        const int fd = openFolder(parent, item.name);
        if (fd < 0)
            return errno;
        auto *dir = ::fdopendir(fd);
        if (!dir) {
            const int error = errno;
            ::close(fd);
            return error;
        }
        auto close = qScopeGuard([dir] { ::closedir(dir); });
        Stat info{};
        if (::fstat(fd, &info) != 0 || !unchanged(info, item.original))
            return ESTALE;
        while (true) {
            errno = 0;
            const auto *entry = ::readdir(dir);
            if (!entry)
                return errno;
            const QByteArray name(entry->d_name);
            if (name == "." || name == "..")
                continue;
            auto &child = item.children.emplace_back();
            child.name = name;
            if (::fstatat(fd, entry->d_name, &child.original, AT_SYMLINK_NOFOLLOW) != 0)
                return errno;
            if (const int error = scan(fd, child, depth + 1))
                return error;
        }
    }

    int file(int parent, int target, const QByteArray &name, Item &item)
    {
        const Descriptor input(::openat(parent, item.name.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
        if (input.fd < 0)
            return errno;
        Stat check{};
        if (::fstat(input.fd, &check) != 0 || !unchanged(item.original, check))
            return ESTALE;
        const Descriptor output(::openat(target, name.constData(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
        if (output.fd < 0 || ::fstat(output.fd, &item.staged) != 0)
            return errno;

        const bool sparse = item.original.st_blocks < (item.original.st_size / 512) && supportsHoles(output.fd);
        qint64 offset = 0;
        while (true) {
            if (!proceed())
                return -1;
            const auto n = ::pread(input.fd, buffer.data(), buffer.size(), offset);
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                return errno;
            }
            if (n == 0)
                break;
            if (n > item.original.st_size - offset)
                return ESTALE;
            if (sparse && hole(input.fd, offset, buffer.constData(), n)) {
                if (offset + n == item.original.st_size && ::ftruncate(output.fd, offset + n))
                    return errno;
            } else {
                for (ssize_t sent = 0; sent < n;) {
                    const auto written = ::pwrite(output.fd, buffer.constData() + sent, n - sent, offset + sent);
                    if (written < 0 && errno == EINTR)
                        continue;
                    if (written <= 0)
                        return written < 0 ? errno : EIO;
                    sent += written;
                }
            }
            offset += n;
            done += n;
        }
        if (offset != item.original.st_size || ::fstat(input.fd, &check) != 0 || !unchanged(item.original, check))
            return ESTALE;
        if (::fsync(output.fd) != 0)
            return errno;
        if (verify) {
            for (offset = 0; offset < item.original.st_size;) {
                if (!proceed())
                    return -1;
                const auto n = std::min<qint64>(buffer.size(), item.original.st_size - offset);
                if (::pread(input.fd, buffer.data(), n, offset) != n
                    || ::pread(output.fd, readback.data(), n, offset) != n
                    || std::memcmp(buffer.constData(), readback.constData(), n) != 0)
                    return EIO;
                offset += n;
            }
        }
        if (const int error = finish(input.fd, output.fd, item))
            return error;
        return item.staged.st_size == item.original.st_size ? 0 : ESTALE;
    }

    // Reopen the staged parent one component at a time. This avoids keeping
    // a descriptor per inode or following symlinks through an earlier branch.
    int reopen(const Item &folder) const
    {
        if (!folder.parent)
            return ::fcntl(stagedRoot, F_DUPFD_CLOEXEC, 0);
        const Descriptor parent(reopen(*folder.parent));
        if (parent.fd < 0)
            return -1;
        return openFolder(parent.fd, folder.name);
    }

    int linkedFile(int parent, int target, const QByteArray &name, Item &item)
    {
        // The scan already confines the entire tree to one source device.
        auto &first = firstByInode[item.original.st_ino];
        if (!first) {
            first = &item;
            return file(parent, target, name, item);
        }
        const Descriptor from(reopen(*first->parent));
        if (from.fd < 0 || !stagedLinkMatches(from.fd, first->name, first->staged, stagedCheck))
            return ESTALE;
        if (::linkat(from.fd, first->name.constData(), target, name.constData(), 0) != 0) {
            const int error = errno;
            if (error != EOPNOTSUPP && error != ENOSYS && error != EPERM && error != EMLINK)
                return error;
            splitLinks = true;
            return file(parent, target, name, item);
        }
        if (::fstatat(target, name.constData(), &item.staged, AT_SYMLINK_NOFOLLOW) != 0)
            return errno;
        // linkat changes ctime on every name. Keep one verified revision for
        // the whole group so later edits still invalidate publication.
        if (!sameMetadata(first->staged, item.staged, afterRename(stagedCheck)))
            return ESTALE;
        if (item.staged.st_nlink != first->staged.st_nlink + 1 || !same(first->staged, item.staged)) {
            // Some mounts hide link counts or give each name its own inode.
            // Discard only our unconfirmed link in the private staging tree.
            Stat remaining{};
            if (!stagedLinkMatches(from.fd, first->name, first->staged, afterRename(stagedCheck))
                || !stagedLinkMatches(target, name, item.staged, stagedCheck))
                return ESTALE;
            if (::unlinkat(target, name.constData(), 0))
                return errno;
            item.staged = {};
            if (!refreshStat(from.fd, first->name, remaining)
                || !unchanged(first->staged, remaining, afterRename(stagedCheck)))
                return ESTALE;
            first->staged = remaining;
            splitLinks = true;
            return file(parent, target, name, item);
        }
        first->staged = item.staged;
        item.linked = first;
        done += item.original.st_size;
        return 0;
    }

    int copyTags(int input, int fd)
    {
        const auto count = ::flistxattr(input, names.data(), names.size());
        if (count < 0) {
            if (errno == EOPNOTSUPP || errno == ENOSYS)
                return 0;
            if (!attributeRefused(errno))
                return errno;
            lostTags = true;
            return 0;
        }
        for (const char *name = names.constData(); name < names.constData() + count; name += strlen(name) + 1) {
            const QByteArrayView key(name);
            if (!key.startsWith("user."))
                continue;
            const auto length = ::fgetxattr(input, name, buffer.data(), buffer.size());
            if (length >= 0 && !::fsetxattr(fd, name, buffer.constData(), length, 0))
                continue;
            if (!attributeRefused(errno))
                return errno;
            if (key != "user.xdg.origin.url" && key != "user.xdg.referrer.url")
                lostTags = true;
        }
        return 0;
    }

    int copyAcl(int input, int fd, mode_t &mode, bool defaults)
    {
        const char *key = defaults ? "system.posix_acl_default" : "system.posix_acl_access";
        const auto length = ::fgetxattr(input, key, buffer.data(), buffer.size());
        if (length < 0 && (errno == ENODATA || errno == EOPNOTSUPP || errno == ENOSYS))
            return 0; // Keep the destination's inheritance when the source has no ACL.
        if (length >= 0 && !::fsetxattr(fd, key, buffer.constData(), length, 0))
            return 0;
        if (!attributeRefused(errno))
            return errno;
        if (!defaults) {
            mode = withoutAcl(buffer.constData(), length, mode);
            // An inherited named entry could otherwise acquire the group
            // bits when chmod adjusts the mask.
            if (::fremovexattr(fd, key) && errno != ENODATA && errno != EOPNOTSUPP && errno != ENOSYS) {
                if (!attributeRefused(errno))
                    return errno;
                mode &= 0700;
            }
        }
        return 0;
    }

    int finish(int input, int fd, Item &item)
    {
        mode_t mode = item.original.st_mode & 0777;
        if (const int error = copyTags(input, fd))
            return error;
        if (const int error = copyAcl(input, fd, mode, false))
            return error;
        if (S_ISDIR(item.original.st_mode)) {
            if (const int error = copyAcl(input, fd, mode, true))
                return error;
        }
        const timespec times[]{item.original.st_atim, item.original.st_mtim};
        if (::fchmod(fd, mode) && !metadataRefused(errno))
            return errno;
        if (::futimens(fd, times) && !metadataRefused(errno))
            return errno;
        if (::fsync(fd) != 0 || ::fstat(fd, &item.staged) != 0)
            return errno;
        return 0;
    }

    int copy(int parent, int target, const QByteArray &name, Item &item)
    {
        if (!proceed())
            return -1;
        if (!matches(parent, item.name, item.original))
            return ESTALE;
        if (S_ISREG(item.original.st_mode))
            return item.parent && item.original.st_nlink > 1 ? linkedFile(parent, target, name, item)
                                                           : file(parent, target, name, item);
        if (S_ISLNK(item.original.st_mode)) {
            QByteArray text(4096, Qt::Uninitialized);
            const auto n = ::readlinkat(parent, item.name.constData(), text.data(), text.size());
            if (n <= 0 || n == text.size())
                return n < 0 ? errno : ENAMETOOLONG;
            text.resize(n);
            if (::symlinkat(text.constData(), target, name.constData()) != 0
                || ::fstatat(target, name.constData(), &item.staged, AT_SYMLINK_NOFOLLOW) != 0)
                return errno;
            QByteArray check(4096, Qt::Uninitialized);
            if (::readlinkat(target, name.constData(), check.data(), check.size()) != n
                || std::memcmp(text.constData(), check.constData(), n) != 0)
                return EIO;
            return 0;
        }

        if (::mkdirat(target, name.constData(), 0700) != 0
            || ::fstatat(target, name.constData(), &item.staged, AT_SYMLINK_NOFOLLOW) != 0)
            return errno;
        const Descriptor from(openFolder(parent, item.name));
        if (from.fd < 0)
            return errno;
        const Descriptor to(openFolder(target, name));
        if (to.fd < 0)
            return errno;
        Stat check{};
        if (::fstat(from.fd, &check) != 0 || !unchanged(item.original, check)
            || ::fstat(to.fd, &check) != 0 || !same(item.staged, check))
            return ESTALE;
        if (!item.parent)
            stagedRoot = to.fd;
        for (auto &child : item.children) {
            child.parent = &item;
            if (const int error = copy(from.fd, to.fd, child.name, child))
                return error;
        }
        return finish(from.fd, to.fd, item);
    }
};

QVariantMap done(const QString &path, const QString &warning = {})
{
    return {{"status", warning.isEmpty() ? "done" : "retained"},
            {"output", path}, {"message", warning}};
}

QVariantMap conflict(const QString &path, const Stat &existing, bool replace)
{
    return {{"status", "conflict"}, {"output", path}, {"canReplace", replace},
            {"message", tr("An item with this name already exists.")},
            {"conflictIdentity", identity(existing)}, {"existing", description(path, existing)}};
}

// The checkpoint records this sibling before any publication. A same-drive
// move needs it only if atomic exchange is unavailable. Never recursively
// remove this directory: it may hold the user's displaced document.
struct Stage : Descriptor {
    Stage(int parent, QByteArray name) : Descriptor(-1), parent(parent), name(std::move(name)) {}
    int parent;
    QByteArray name;
    Stat created{};
    bool reserved = false;

    enum class Cleanup { Pending, Removed, Previous, Folder };
    Cleanup cleanup = Cleanup::Pending;

    bool current() const
    {
        Stat info{};
        return fd >= 0 && !::fstatat(parent, name.constData(), &info, AT_SYMLINK_NOFOLLOW)
            && same(info, created);
    }

    int ensure()
    {
        if (fd < 0) {
            if (::mkdirat(parent, name.constData(), 0700))
                return errno;
            reserved = true;
            fd = openFolder(parent, name);
            if (fd < 0 || ::fstat(fd, &created))
                return errno;
        }
        return current() ? 0 : ESTALE;
    }

    void removeIfEmpty()
    {
        if (!reserved || cleanup != Cleanup::Pending)
            return;
        if (current() && !::unlinkat(parent, name.constData(), AT_REMOVEDIR)) {
            cleanup = Cleanup::Removed;
            return;
        }
        Stat info{};
        cleanup = ::fstatat(parent, name.constData(), &info, AT_SYMLINK_NOFOLLOW) && errno == ENOENT
            ? Cleanup::Removed : Cleanup::Folder;
    }

    ~Stage()
    {
        if (cleanup == Cleanup::Pending)
            removeIfEmpty();
    }
};

// A timeout (including ENOENT on replay) cannot establish that a queued
// mutation will never execute. Only explicit refusals permit cleanup.
bool removalRefused(int error)
{
    return error == EACCES || error == EPERM || error == EROFS || error == EBUSY;
}

bool creationRefused(int error)
{
    return removalRefused(error) || error == ENOSPC || error == EDQUOT || error == EXDEV
        || error == EINVAL || error == ENOSYS || error == EOPNOTSUPP || error == ENAMETOOLONG
        || error == ELOOP || error == EMLINK || error == ENOTEMPTY || error == EEXIST;
}

constexpr int recoveryRequired = -2;

bool flagUnsupported(int error)
{
    return error == ENOSYS || error == EOPNOTSUPP || error == EINVAL;
}

// A fresh private reservation makes a concurrent creator lose with
// EEXIST, even when the filesystem has no native no-replace operation.
// Only this exact empty directory may be replaced or cleaned up.
int moveDirectory(int from, const QByteArray &name, const Stat &expected, int to, const QByteArray &target, Check check)
{
    if (inside(to, expected))
        return ELOOP;
    if (::mkdirat(to, target.constData(), 0700))
        return errno == EEXIST ? ENOTEMPTY : errno;
    const Descriptor reservation(::openat(to, target.constData(), O_PATH | O_NOFOLLOW | O_DIRECTORY | O_CLOEXEC));
    Stat created{};
    if (reservation.fd < 0 || ::fstat(reservation.fd, &created))
        return errno;
    const auto ours = [&] {
        Stat current{};
        return !::fstatat(to, target.constData(), &current, AT_SYMLINK_NOFOLLOW) && same(current, created);
    };
    if (!matches(from, name, expected, check) || !ours()) {
        if (ours())
            ::unlinkat(to, target.constData(), AT_REMOVEDIR);
        return ESTALE;
    }
    if (!::renameat(from, name.constData(), to, target.constData()))
        return 0;
    const int error = errno;
    if (!creationRefused(error))
        return Unconfirmed;
    if (ours())
        ::unlinkat(to, target.constData(), AT_REMOVEDIR);
    return error;
}

int moveByLink(int from, const QByteArray &name, const Stat &expected, int to, const QByteArray &target, Check check)
{
    // Flags zero links a symlink itself. Never use a replacing rename for
    // a non-directory, even when the mount cannot create hard links.
    if (::linkat(from, name.constData(), to, target.constData(), 0)) {
        if (!creationRefused(errno))
            return Unconfirmed;
        if (errno == EEXIST)
            return ENOTEMPTY; // As for a lost directory reservation, ask about the new conflict.
        if (metadataRefused(errno) || errno == EMLINK)
            return EOPNOTSUPP;
        return errno;
    }
    Stat linked{};
    if (::fstatat(to, target.constData(), &linked, AT_SYMLINK_NOFOLLOW))
        return Unconfirmed;
    const auto rollback = [&](int error, bool unlinkAttempted = false) {
        Stat source{};
        // A lost REMOVE reply can leave a stale dentry pointing at the
        // still-live inode. Only the server can confirm both links remain.
        if (unlinkAttempted && !removalRefused(error))
            return Unconfirmed;
        if (!refreshStat(from, name, source)
            || (unlinkAttempted && (!same(source, linked) || source.st_nlink != linked.st_nlink)))
            return unlinkAttempted ? Unconfirmed : ESTALE;
        // Before the unlink, path-numbering mounts may show the original
        // with its pre-link ctime and assign each name a distinct inode.
        if (!unchanged(expected, source, afterRename(check)) || source.st_dev != linked.st_dev
            || !sameMetadata(source, linked, afterRename(check)) || !matches(to, target, linked, check)
            || ::unlinkat(to, target.constData(), 0))
            return unlinkAttempted ? Unconfirmed : ESTALE;
        return error;
    };
    // Linking changes ctime and link count on every sibling. Pin the
    // resulting revision before removing the original name.
    if (!same(expected, linked) || linked.st_nlink != expected.st_nlink + 1)
        return rollback(EOPNOTSUPP);
    if (!unchanged(expected, linked, afterRename(check)))
        return rollback(ESTALE);
    if (::fsync(to))
        return rollback(errno);
    if (!matches(to, target, linked, check) || !matches(from, name, linked, check))
        return rollback(ESTALE);
    if (::unlinkat(from, name.constData(), 0))
        return rollback(errno, true);
    return 0;
}

int moveCandidate(int from, const QByteArray &name, const Stat &expected, int to, const QByteArray &target, Check check)
{
    if (!matches(from, name, expected, check))
        return ESTALE;
    if (!::renameat2(from, name.constData(), to, target.constData(), RENAME_NOREPLACE))
        return 0;
    if (!flagUnsupported(errno))
        return errno;
    if (!matches(from, name, expected, check))
        return ESTALE;
    if (S_ISDIR(expected.st_mode))
        return moveDirectory(from, name, expected, to, target, check);
    return moveByLink(from, name, expected, to, target, check);
}

} // namespace

QString unconfirmedMessage(const QString &from, const QString &to, bool folder)
{
    QString message = tr("Move could not be confirmed. Check both places before deleting either.");
    if (folder)
        message += ' ' + tr("One may be an empty folder.");
    return message + '\n' + from + '\n' + to;
}

QString withRecoveryFolder(const QString &message, const QString &path)
{
    return message + '\n' + tr("Check the recovery folder at %1.").arg(path);
}

bool refreshStat(int parent, const QByteArray &name, Stat &info)
{
    struct statx fresh{};
    if (::statx(parent, name.constData(), AT_SYMLINK_NOFOLLOW | AT_STATX_FORCE_SYNC, STATX_BASIC_STATS, &fresh))
        return false;
    constexpr unsigned required = STATX_INO | STATX_NLINK | STATX_TYPE | STATX_MODE
        | STATX_SIZE | STATX_CTIME | STATX_MTIME;
    if ((fresh.stx_mask & required) != required) {
        errno = EOPNOTSUPP;
        return false;
    }
    info = {};
    info.st_dev = makedev(fresh.stx_dev_major, fresh.stx_dev_minor);
    info.st_ino = fresh.stx_ino;
    info.st_nlink = fresh.stx_nlink;
    info.st_mode = fresh.stx_mode;
    info.st_size = fresh.stx_size;
    info.st_mtim = {fresh.stx_mtime.tv_sec, fresh.stx_mtime.tv_nsec};
    info.st_ctim = {fresh.stx_ctime.tv_sec, fresh.stx_ctime.tv_nsec};
    info.st_uid = fresh.stx_uid;
    info.st_gid = fresh.stx_gid;
    return true;
}

int moveExclusive(int from, const QByteArray &name, const Stat &expected, int to, const QByteArray &target)
{
    return moveCandidate(from, name, expected, to, target, Check::Exact);
}

int checkPublication(int stage)
{
    // Test the actual destination with an empty file before copying data.
    // A missing source name would fail in the VFS before reaching the mount.
    const QByteArray probe(".probe"), moved(".moved");
    Stat created{};
    {
        const Descriptor file(::openat(stage, probe.constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
        if (file.fd < 0 || ::fstat(file.fd, &created))
            return errno;
    }
    const auto check = stagingCheck(stage);
    const int error = moveCandidate(stage, probe, created, stage, moved, check);
    if (error == Unconfirmed) {
        // Neither of these private, empty test names holds user data.
        for (const auto &candidate : {probe, moved})
            if (matches(stage, candidate, created, afterRename(check)))
                ::unlinkat(stage, candidate.constData(), 0);
        return EIO;
    }
    const auto &name = error ? probe : moved;
    if (!matches(stage, name, created, afterRename(check)))
        return ESTALE;
    if (::unlinkat(stage, name.constData(), 0))
        return errno;
    return error;
}

namespace {

// The approved revision must come from the same source throughout a
// replacement. On kernel SMB a local write can leave different cached times.
bool matchesExisting(int parent, const QByteArray &name, const Stat &expected, Check check = Check::Exact)
{
    Stat current{};
    return statForUndo(parent, name, current) && unchanged(expected, current, check);
}

int replaceViaStage(int from, const QByteArray &name, const Stat &incoming, int to,
                    const QByteArray &target, const Stat &existing, Stage &stage, Check check)
{
    if (existing.st_dev != incoming.st_dev)
        return EXDEV;
    if (const int error = stage.ensure())
        return error;
    const QByteArray previous("previous");
    if (!matchesExisting(to, target, existing))
        return ESTALE;
    const int moveError = moveExclusive(to, target, existing, stage.fd, previous);

    // If a third party has claimed the name, keep both files and direct
    // the user to the recorded folder. Never replace that third party.
    const auto restore = [&](int error) {
        // A writer may still hold the old file open. Restore its latest
        // revision only while the original folder and inode are intact.
        Stat latest{};
        const int unresolved = error == Unconfirmed ? Unconfirmed : recoveryRequired;
        if (!stage.current())
            return unresolved;
        if (!refreshStat(stage.fd, previous, latest)) {
            // A failed move can be a lost reply. Report the original error
            // alone only when the old file is still in its original place.
            if (moveError && errno == ENOENT && refreshStat(to, target, latest) && same(existing, latest))
                return moveError;
            return unresolved;
        }
        if (!same(existing, latest))
            return unresolved;
        if (const int restored = moveExclusive(stage.fd, previous, latest, to, target))
            return restored == Unconfirmed ? Unconfirmed : unresolved;
        if (::fsync(to) || ::fsync(stage.fd))
            return error == Unconfirmed ? Unconfirmed : EIO;
        // A confirmed restoration after a lost set-aside reply leaves
        // the original at its name and nothing in recovery.
        return moveError == Unconfirmed ? EIO : error;
    };
    if (moveError)
        return restore(moveError);
    Stat saved{};
    if (!statForUndo(stage.fd, previous, saved))
        return restore(ESTALE);
    if (!unchanged(existing, saved, Check::Renamed) || !stage.current())
        return restore(ESTALE);
    if (::fsync(stage.fd) || ::fsync(to))
        return restore(errno);
    if (!matchesExisting(stage.fd, previous, saved) || !stage.current())
        return restore(ESTALE);
    if (const int error = moveCandidate(from, name, incoming, to, target, check))
        return restore(error);

    Stat installed{};
    if (::fstatat(to, target.constData(), &installed, AT_SYMLINK_NOFOLLOW)
        || !unchanged(incoming, installed, afterRename(check)))
        return restore(ESTALE);
    if (::fsync(to) || ::fsync(from)) {
        const int error = errno;
        if (const int undo = moveCandidate(to, target, installed, from, name, check))
            return undo == Unconfirmed ? Unconfirmed : recoveryRequired;
        return restore(error);
    }
    if (!matches(to, target, installed, check) || !matchesExisting(stage.fd, previous, saved) || !stage.current())
        return recoveryRequired;
    // The new document is in place. Never clear the old one's protection
    // or recursively delete a folder that may hold another app's open file.
    if (::unlinkat(stage.fd, previous.constData(), 0)) {
        if (!matchesExisting(stage.fd, previous, saved))
            return recoveryRequired;
        stage.cleanup = Stage::Cleanup::Previous;
    } else {
        stage.removeIfEmpty();
    }
    return 0;
}

// Preserve the displaced object until we know it is the exact file approved
// for replacement. renameat2 changes ctime even when the data is unchanged.
int publish(int from, const QByteArray &name, const Stat &incoming, int to,
            const QByteArray &target, const Stat &existing, bool replace, Stage &stage, Check check = Check::Exact)
{
    if (!matches(from, name, incoming, check))
        return ESTALE;
    if (replace && !matchesExisting(to, target, existing))
        return ESTALE;
    const auto exchange = [&] {
        return ::renameat2(from, name.constData(), to, target.constData(), RENAME_EXCHANGE);
    };
    if (!replace) {
        if (const int error = moveCandidate(from, name, incoming, to, target, check))
            return error;
    } else if (exchange()) {
        if (flagUnsupported(errno))
            return replaceViaStage(from, name, incoming, to, target, existing, stage, check);
        return errno;
    }
    if (replace && !matchesExisting(from, name, existing, Check::Renamed)) {
        if (matches(to, target, incoming, afterRename(check)) && exchange() == 0)
            return ESTALE;
        return -1;
    }
    if (!matches(to, target, incoming, afterRename(check)) || ::fsync(to) != 0)
        return -1;
    if (replace && (!matchesExisting(from, name, existing, Check::Renamed)
                    || ::unlinkat(from, name.constData(), 0) != 0))
        return -1;
    return 0;
}

QString stageName(const QString &token)
{
    return QStringLiteral(".hyprshelld-transfer-") + token;
}

} // namespace

// Creating a sibling changes directory timestamps. Keep folder identifiers
// stable across those writes, but bind files to the revision the user saw.
QString identity(const Stat &s)
{
    QString key = QStringLiteral("%1:%2:%3").arg(s.st_dev).arg(s.st_ino).arg(s.st_mode & S_IFMT);
    if (!S_ISDIR(s.st_mode))
        key += QStringLiteral(":%1:%2:%3").arg(s.st_ctim.tv_sec).arg(s.st_ctim.tv_nsec).arg(s.st_size);
    return key;
}

QVariantMap describe(const QString &path)
{
    Stat info{};
    if (!validPath(path) || SecretPaths::protectedPath(path) || ::lstat(QFile::encodeName(path).constData(), &info) != 0 || !supported(info))
        return {};
    return description(path, info);
}

// On kernel SMB the cached local close time may differ from the server's
// timestamp. Compare server revisions on both sides of Undo so a same-size
// edit by a second client cannot hide behind a cached receipt.
bool UndoMount::read(int parent, const QByteArray &name, Stat &info)
{
    if (!smb_) {
        struct statfs fs{};
        if (::fstatfs(parent, &fs))
            return false;
        smb_ = kernelSmb(fs);
    }
    if (*smb_)
        return refreshStat(parent, name, info);
    return ::fstatat(parent, name.constData(), &info, AT_SYMLINK_NOFOLLOW) == 0;
}

bool statForUndo(int parent, const QByteArray &name, Stat &info)
{
    return UndoMount{}.read(parent, name, info);
}

static QVariantMap undoDescription(UndoMount &mount, int parent, const QString &path)
{
    Stat info{};
    if (parent < 0 || !mount.read(parent, QFile::encodeName(QFileInfo(path).fileName()), info) || !supported(info))
        return {};
    return description(path, info);
}

// Open one folder at a time, even for an interleaved selection. Keep
// mount detection tied to that descriptor for this check only.
bool matchesUndo(const QVariantList &outputs)
{
    QMap<QString, QVariantList> folders;
    for (const auto &item : outputs) {
        const auto path = item.toMap().value("path").toString();
        if (!validPath(path) || SecretPaths::protectedPath(path))
            return false;
        folders[QFileInfo(path).absolutePath()].append(item);
    }
    for (auto it = folders.cbegin(); it != folders.cend(); ++it) {
        const Descriptor parent(::open(QFile::encodeName(it.key()), O_PATH | O_DIRECTORY | O_CLOEXEC));
        UndoMount mount;
        for (const auto &item : it.value()) {
            const auto output = item.toMap();
            if (undoDescription(mount, parent.fd, output.value("path").toString()) != output)
                return false;
        }
    }
    return true;
}

QVariantMap describeForUndo(const QString &path)
{
    if (!validPath(path) || SecretPaths::protectedPath(path))
        return {};
    const QFileInfo file(path);
    const Descriptor parent(::open(QFile::encodeName(file.absolutePath()), O_PATH | O_DIRECTORY | O_CLOEXEC));
    UndoMount mount;
    return undoDescription(mount, parent.fd, path);
}

QVariantMap perform(const QVariantMap &task, const Progress &progress, const Checkpoint &checkpoint)
{
    const auto operation = task.value("operation").toString();
    const auto decision = task.value("decision", "ask").toString();
    const auto source = task.value("source").toMap();
    const auto directory = task.value("destination").toMap();
    const auto path = source.value("path").toString();
    const auto destination = directory.value("path").toString();
    const bool moving = operation == "move" || operation == "rename";
    const bool link = operation == "link";
    const bool duplicate = operation == "duplicate";
    if ((!moving && !link && !duplicate && operation != "copy")
        || (decision != "ask" && decision != "replace" && decision != "keep" && decision != "skip")
        || !validPath(path) || path == "/" || !validPath(destination))
        return failure(EINVAL);
    if (decision == "skip")
        return {{"status", "skipped"}, {"message", tr("Skipped.")}};

    const auto slash = path.lastIndexOf('/');
    const auto parent = slash == 0 ? QStringLiteral("/") : path.left(slash);
    const auto sourceName = path.mid(slash + 1);
    QString name = task.value("name").toString();
    if (name.isEmpty() && operation != "rename")
        name = sourceName;
    if (name.trimmed().isEmpty() || name == "." || name == ".." || name.contains('/')
        || name.contains(QChar::Null) || !name.isValidUtf16() || name.toUtf8().size() > 255)
        return failure(EINVAL);

    const SecretPaths::Snapshot privatePaths;
    if (privatePaths.protects(path, true) || privatePaths.protects(destination)
        || privatePaths.protects(QDir(destination).filePath(name)))
        return failure(EACCES);
    const Descriptor from(::open(QFile::encodeName(parent).constData(), O_DIRECTORY | O_RDONLY | O_CLOEXEC));
    if (from.fd < 0)
        return failure(errno);
    const Descriptor to(openFolder(AT_FDCWD, QFile::encodeName(destination)));
    if (to.fd < 0)
        return failure(errno);

    Item item;
    item.name = QFile::encodeName(sourceName);
    Stat start{}, end{};
    if (::fstat(from.fd, &start) != 0 || ::fstat(to.fd, &end) != 0
        || ::fstatat(from.fd, item.name.constData(), &item.original, AT_SYMLINK_NOFOLLOW) != 0)
        return failure(errno);
    if (!supported(item.original) || identity(item.original) != source.value("identity").toString()
        || identity(end) != directory.value("identity").toString())
        return failure(ESTALE);
    if (operation == "rename" && !same(start, end))
        return failure(EINVAL);
    const bool self = same(start, end) && name == sourceName;
    if (self && moving)
        return done(path);
    if (!link && S_ISDIR(item.original.st_mode) && inside(to.fd, item.original))
        return failure(ELOOP);

    Stat existing{};
    const bool exists = statForUndo(to.fd, QFile::encodeName(name), existing);
    if (!exists && errno != ENOENT)
        return failure(errno);
    const bool replace = decision == "replace";
    const bool canReplace = !link && !duplicate && S_ISREG(item.original.st_mode)
        && S_ISREG(existing.st_mode) && !same(item.original, existing);
    if (replace) {
        if (!canReplace || task.value("conflictIdentity").toString() != identity(existing))
            return failure(ESTALE);
    } else if (exists) {
        if (decision != "keep" && !duplicate && !(link && self))
            return conflict(QDir(destination).filePath(name), existing, canReplace);
        name = numberedName(to.fd, name, S_ISDIR(item.original.st_mode),
                            task.value("reservedNames").value<QSet<QString>>());
        if (name.isEmpty())
            return failure(EEXIST);
    }

    const auto target = QFile::encodeName(name);
    const auto output = QDir(destination).filePath(name);
    const auto uuid = QUuid::fromString(task.value("token").toString());
    const auto stage = stageName((uuid.isNull() ? QUuid::createUuid() : uuid).toString(QUuid::WithoutBraces));
    const auto stagePath = QDir(destination).filePath(stage);
    if (checkpoint && !checkpoint({{"output", output}, {"stage", stagePath}}))
        return failure(EIO);
    if (progress && !progress(0, 0))
        return failure(0);

    auto stillHere = [&] {
        return currentFolder(parent, start) && currentFolder(destination, end)
            && matches(from.fd, item.name, item.original);
    };
    if (!stillHere())
        return failure(ESTALE);
    Stage staging(to.fd, stage.toLatin1());
    const auto completed = [&](QString message = {}) {
        if (staging.cleanup == Stage::Cleanup::Previous || staging.cleanup == Stage::Cleanup::Folder) {
            if (!message.isEmpty())
                message += ' ';
            message += staging.cleanup == Stage::Cleanup::Previous
                ? tr("Replacement completed. The old file was kept at %1.").arg(stagePath + "/previous")
                : tr("Replacement completed. The transfer folder remains at %1.").arg(stagePath);
        }
        return done(output, message);
    };
    const QByteArray payload("item");
    QHash<ino_t, Stat> links;
    const auto failed = [&](int error) {
        // A staged directory may already be visible at the destination,
        // even if our cached path still resolves to it.
        if (staging.fd >= 0 && !(error == Unconfirmed && S_ISDIR(item.staged.st_mode)))
            removeTree(staging.fd, payload, item, true, links);
        staging.removeIfEmpty();
        auto result = failure(error);
        if (error == Unconfirmed)
            result["message"] = unconfirmedMessage(path, output, S_ISDIR(item.original.st_mode));
        if (error == recoveryRequired)
            result["message"] = tr("Replacement interrupted. Check the destination.");
        if (staging.cleanup == Stage::Cleanup::Folder)
            result["message"] = withRecoveryFolder(result["message"].toString(), stagePath);
        return result;
    };
    const auto publishError = [&](int error) {
        if (!replace && error == ENOTEMPTY) {
            Stat taken{};
            if (statForUndo(to.fd, target, taken)) {
                const auto result = failed(error);
                if (staging.cleanup == Stage::Cleanup::Folder)
                    return result;
                return conflict(output, taken, false);
            }
        }
        return failed(error);
    };
    if (moving) {
        const int error = publish(from.fd, item.name, item.original, to.fd, target, existing, replace, staging);
        if (error == 0) {
            if (::fsync(from.fd) != 0)
                return completed(tr("Moved. The source folder could not be synchronized."));
            return completed();
        }
        if (error == -1)
            return completed(tr("Check both locations. The move could not be confirmed."));
        if (error != EXDEV || operation == "rename")
            return publishError(error);
    }

    const auto check = stagingCheck(to.fd);
    Copy copy{progress, end, item.original.st_dev, moving, check};
    if (!link) {
        if (const int error = copy.scan(from.fd, item))
            return failure(std::max(error, 0));
    }
    if (!stillHere())
        return failure(ESTALE);

    if (const int error = staging.ensure())
        return failed(error);
    if (!link && S_ISREG(item.original.st_mode)) {
        if (const int error = checkPublication(staging.fd))
            return failed(error);
    }

    if (link) {
        if (::symlinkat(QFile::encodeName(path).constData(), staging.fd, payload.constData()) != 0
            || ::fstatat(staging.fd, payload.constData(), &item.staged, AT_SYMLINK_NOFOLLOW) != 0)
            return failed(errno);
    } else {
        if (const int error = copy.copy(from.fd, staging.fd, payload, item))
            return failed(std::max(0, error));
    }
    if (!copy.proceed())
        return failed(0);
    if (!stillHere() || !sameTree(from.fd, item.name, item, false)
        || !sameTree(staging.fd, payload, item, true, check))
        return failed(ESTALE);
    if (::fsync(staging.fd) != 0)
        return failed(errno);
    // Verifying a large tree can outlast a cancellation request.
    if (!copy.proceed())
        return failed(0);
    if (!stillHere())
        return failed(ESTALE);
    const int error = publish(staging.fd, payload, item.staged, to.fd, target, existing, replace, staging, check);
    if (error && error != -1)
        return publishError(error);
    if (error < 0) {
        staging.removeIfEmpty();
        auto message = tr("Check the destination. Original retained.");
        if (staging.cleanup == Stage::Cleanup::Folder)
            message = withRecoveryFolder(message, stagePath);
        return done(output, message);
    }
    if (copy.lostTags) {
        QString warning = tr("Some extended attributes could not be copied.");
        if (copy.splitLinks)
            warning += ' ' + tr("Some hard links became independent copies.");
        if (moving)
            warning += ' ' + tr("The original was kept.");
        return completed(warning);
    }
    if (copy.splitLinks)
        return completed(moving
            ? tr("Some hard links became independent copies. The original folder was kept.")
            : tr("Some hard links became independent copies at the destination."));
    if (moving) {
        if (!stillHere() || !sameTree(to.fd, target, item, true, afterRename(check))
            || !sameTree(from.fd, item.name, item, false)
            || !removeTree(from.fd, item.name, item, false, links))
            return completed(tr("Copied. Some or all of the original remains in the source folder."));
        if (::fsync(from.fd) != 0)
            return completed(tr("Copied. The source folder could not be synchronized."));
    }
    return completed();
}

QString recover(const QVariantMap &task, const QVariantMap &checkpoint)
{
    const auto stage = checkpoint.value("stage").toString();
    const auto folder = task.value("destination").toMap().value("path").toString();
    const auto token = QUuid::fromString(task.value("token").toString());
    if (validPath(folder) && !token.isNull()
        && stage == QDir(folder).filePath(stageName(token.toString(QUuid::WithoutBraces)))
        && QFileInfo::exists(stage))
        return tr("Interrupted. Review the original, destination and recovery folder %1 before retrying.").arg(stage);
    return tr("Interrupted. Check the original and destination before retrying.");
}

} // namespace HyprShelld::Transfers
