#include "files/transfer_engine.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <QUuid>

#include <cstdarg>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <linux/magic.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <sys/xattr.h>
#include <utility>
#include <unistd.h>

using namespace HyprShelld::Transfers;

// Inject server responses only on the current test thread. The real kernel
// still performs all other I/O on the temporary source and destination.
namespace {
struct Failures {
    int mode = 0;
    int times = 0;
    int timeCalls = 0;
    int sync = 0;
    int stat = 0;
    int finishing = -1;
    int readTag = 0;
    int writeTag = 0;
    int acl = 0;
    int link = 0;
    bool crossDevice = false;
    int exchange = 0;
    int noReplace = 0;
    long mountType = 0;
    bool refuseProbeRemoval = false, alteredMode = false;
    bool changedTimes = false, changedProbe = false, changedSize = false, changedId = false;
    bool holdPrevious = false, protectPrevious = false;
    bool pathInodes = false, lostSource = false, replaceSource = false;
    bool loseUnlinkReply = false, cachedUnlink = false;
    int unlinkReply = EIO;
    struct stat linked{};
    struct statx cached{};
    int forcedError = 0;
    bool reusedInode = false, concealedRemove = false, missingCount = false;
    int splitError = 0;
    bool leaveForeign = false;
    bool cacheLink = false, hideCount = false;
    QByteArray cachedName;
    struct stat beforeLink{};
    int removeError = 0, createError = 0, folderError = 0;
    bool completed = false, refuseCleanup = false;
    int rollbacks = 0;
    bool duringRestore = false, failAfterPublish = false;
    bool refuseSetAside = false, losePreviousLookup = false;
    bool loseSetAsideReply = false, newOwner = false;
    bool raceFolder = false;
    int backup = -1, parent = -1;
    bool syncedBackup = false, syncedParent = false;
    ino_t approved = 0;
    int serverReads = 0, changeAt = 0, remote = -1;
    bool unavailable = false;
    int writer = -1;
    bool editDuringRename = false, editDuringParentSync = false;
    bool claimAfterEdit = false, swapAfterEdit = false;
    int failBackupSync = 0;
    bool failedPublication = false, interloper = false, exitBeforePublish = false, restored = false;
    void (*onExchange)(const char *, int) = nullptr;
};
thread_local Failures faults;

void editPrevious()
{
    if (::write(std::exchange(faults.writer, -1), "-edit", 5) != 5)
        ::abort();
    if (faults.claimAfterEdit || faults.swapAfterEdit) {
        if (faults.swapAfterEdit && ::renameat(faults.backup, "previous", faults.backup, "other"))
            ::abort();
        const int fd = faults.swapAfterEdit
            ? ::openat(faults.backup, "previous", O_CREAT | O_EXCL | O_WRONLY, 0600)
            : ::openat(faults.parent, "target", O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd < 0 || ::write(fd, "third", 5) != 5)
            ::abort();
        ::close(fd);
    }
}

int refused(int error)
{
    errno = error;
    return -1;
}
int lostSetAsideReply()
{
    faults.loseSetAsideReply = false;
    if (faults.newOwner) {
        const int fd = ::openat(faults.parent, "target", O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd < 0 || ::write(fd, "third", 5) != 5)
            ::abort();
        ::close(fd);
    }
    return refused(EIO);
}

} // namespace

extern "C" int openat(int dir, const char *name, int flags, ...) noexcept
{
    mode_t mode = 0;
    if ((flags & O_CREAT) || (flags & O_TMPFILE) == O_TMPFILE) {
        va_list args;
        va_start(args, flags);
        mode = va_arg(args, mode_t);
        va_end(args);
    }
    if (faults.splitError && (flags & O_CREAT) && !faults.cachedName.isEmpty()
        && (!strcmp(name, "one") || !strcmp(name, "two"))) {
        if (faults.leaveForeign) {
            const int fd = ::syscall(SYS_openat, dir, name, flags, 0600);
            if (fd < 0 || ::write(fd, "other", 5) != 5)
                ::abort();
            ::close(fd);
        }
        return refused(std::exchange(faults.splitError, 0));
    }
    return ::syscall(SYS_openat, dir, name, flags, mode);
}

extern "C" int fchmod(int fd, mode_t mode) noexcept
{
    return faults.mode ? refused(faults.mode) : ::syscall(SYS_fchmod, fd, mode);
}

extern "C" int futimens(int fd, const timespec times[2]) noexcept
{
    ++faults.timeCalls;
    faults.finishing = fd;
    return faults.times ? refused(faults.times) : ::syscall(SYS_utimensat, fd, nullptr, times, 0);
}

extern "C" ssize_t fgetxattr(int fd, const char *name, void *data, size_t size) noexcept
{
    if (faults.readTag && !strncmp(name, "user.", 5))
        return refused(faults.readTag);
    return ::syscall(SYS_fgetxattr, fd, name, data, size);
}

extern "C" int fsetxattr(int fd, const char *name, const void *data, size_t size, int flags) noexcept
{
    if (faults.writeTag && !strncmp(name, "user.", 5))
        return refused(faults.writeTag);
    if (faults.acl && !strncmp(name, "system.posix_acl_", 17))
        return refused(faults.acl);
    return ::syscall(SYS_fsetxattr, fd, name, data, size, flags);
}

extern "C" int linkat(int src, const char *from, int dst, const char *to, int flags) noexcept
{
    if (faults.createError && !strcmp(from, "original")) {
        if (faults.completed && ::syscall(SYS_linkat, src, from, dst, to, flags))
            ::abort();
        return refused(std::exchange(faults.createError, 0));
    }
    if (faults.link)
        return refused(faults.link);
    if (faults.cacheLink || faults.hideCount) {
        if (::syscall(SYS_newfstatat, src, from, &faults.beforeLink, AT_SYMLINK_NOFOLLOW))
            ::abort();
        faults.cachedName = from;
        // Make the server's post-link change time distinct even on fast tmpfs.
        QTest::qSleep(2);
    }
    const int result = ::syscall(SYS_linkat, src, from, dst, to, flags);
    if (!result && faults.lostSource && !strcmp(from, "original")) {
        if (::unlinkat(src, from, 0))
            ::abort();
        if (faults.replaceSource) {
            const int fd = ::openat(src, from, O_CREAT | O_EXCL | O_WRONLY, 0600);
            if (fd < 0 || ::write(fd, "other", 5) != 5)
                ::abort();
            ::close(fd);
        }
    }
    return result;
}

extern "C" int fstatfs(int fd, struct statfs *fs) noexcept
{
    const int result = ::syscall(SYS_fstatfs, fd, fs);
    if (!result && faults.mountType)
        fs->f_type = faults.mountType;
    return result;
}

extern "C" int fstatat(int dir, const char *name, struct stat *info, int flags) noexcept
{
    const int result = ::syscall(SYS_newfstatat, dir, name, info, flags);
    // A local write can have a different cached time until the first refresh.
    if (!result && faults.approved && faults.approved == info->st_ino && !faults.serverReads)
        ++info->st_ctim.tv_sec;
    if (faults.cachedUnlink && (!strcmp(name, "original") || !strcmp(name, "renamed"))) {
        *info = faults.linked;
        return 0;
    }
    if (!result && faults.cacheLink && faults.cachedName == name
        && faults.beforeLink.st_ino == info->st_ino)
        *info = faults.beforeLink;
    if (!result && faults.hideCount && faults.beforeLink.st_ino == info->st_ino)
        info->st_nlink = 1;
    if (!result && !strcmp(name, "item")) {
        if (std::exchange(faults.alteredMode, false))
            info->st_mode ^= S_IXUSR;
        if (std::exchange(faults.changedId, false))
            ++info->st_ino;
        if (std::exchange(faults.changedSize, false))
            ++info->st_size;
    }
    if (!result && faults.changedProbe && (!strcmp(name, ".probe") || !strcmp(name, ".moved"))) {
        ++info->st_ctim.tv_sec;
        ++info->st_mtim.tv_sec;
    }
    if (!result && faults.pathInodes && (!strcmp(name, ".moved") || !strcmp(name, "renamed"))) {
        ++info->st_ino;
        info->st_nlink = 1;
    }
    return result;
}

extern "C" int statx(int dir, const char *name, int flags, unsigned mask, struct statx *info) noexcept
{
    if (dir == faults.backup && !strcmp(name, "previous") &&
        (flags & AT_STATX_FORCE_SYNC) && std::exchange(faults.losePreviousLookup, false))
        return refused(EIO);
    if (faults.cachedUnlink && !strcmp(name, "original")) {
        // A stale dentry can still resolve to the live inode via its new name.
        // Only a server refresh reveals the changed link count.
        *info = faults.cached;
        if (flags & AT_STATX_FORCE_SYNC) {
            if (faults.forcedError)
                return refused(faults.forcedError);
            if (faults.reusedInode)
                ++info->stx_ino;
            if (faults.missingCount)
                info->stx_mask &= ~STATX_NLINK;
            if (!faults.concealedRemove)
                --info->stx_nlink;
        }
        return 0;
    }
    const int result = ::syscall(SYS_statx, dir, name, flags, mask, info);
    if (!result && faults.approved && info->stx_ino == faults.approved && (flags & AT_STATX_FORCE_SYNC)
        && ++faults.serverReads == faults.changeAt) {
        if (faults.unavailable)
            return refused(EIO);
        if (::pwrite(faults.remote, "OLD", 3, 0) != 3)
            ::abort();
        return ::syscall(SYS_statx, dir, name, flags, mask, info);
    }
    if (!result && faults.hideCount && faults.beforeLink.st_ino == info->stx_ino)
        info->stx_nlink = 1;
    return result;
}

extern "C" int renameat2(int src, const char *from, int dst, const char *to, unsigned flags) noexcept
{
    if (faults.crossDevice) {
        faults.crossDevice = false;
        return refused(EXDEV);
    }
    if (flags == RENAME_EXCHANGE && faults.exchange) {
        if (faults.onExchange)
            faults.onExchange(to, dst);
        return refused(faults.exchange);
    }
    if (flags == RENAME_NOREPLACE && !strcmp(to, "previous")) {
        if (std::exchange(faults.refuseSetAside, false))
            return refused(EACCES);
        if (faults.editDuringRename)
            editPrevious();
        faults.backup = dst;
        faults.parent = src;
    }
    if (faults.backup >= 0 && dst == faults.parent) {
        if (!strcmp(from, "previous")) {
            faults.restored = true;
        } else {
            if (faults.exitBeforePublish)
                ::_exit(42);
            if (faults.failedPublication)
                return refused(EIO);
            if (faults.interloper) {
                int fd = ::openat(dst, to, O_CREAT | O_EXCL | O_WRONLY, 0600);
                if (fd >= 0) {
                    const auto written = ::write(fd, "third", 5);
                    ::close(fd);
                    if (written != 5)
                        return refused(EIO);
                }
            }
        }
    }
    if (flags == RENAME_NOREPLACE && faults.noReplace) {
        if (faults.raceFolder)
            ::mkdirat(dst, to, 0700);
        return refused(faults.noReplace);
    }
    const int result = ::syscall(SYS_renameat2, src, from, dst, to, flags);
    if (!result && faults.loseSetAsideReply && !strcmp(to, "previous"))
        return lostSetAsideReply();
    return result;
}

extern "C" int renameat(int src, const char *from, int dst, const char *to) noexcept
{
    if (faults.folderError && !strcmp(to, "renamed")) {
        if (faults.completed && ::syscall(SYS_renameat, src, from, dst, to))
            ::abort();
        return refused(std::exchange(faults.folderError, 0));
    }
    return ::syscall(SYS_renameat, src, from, dst, to);
}

extern "C" int unlinkat(int dir, const char *name, int flags) noexcept
{
    if (!strcmp(name, ".probe") && std::exchange(faults.refuseProbeRemoval, false))
        return refused(EBUSY);
    if (faults.removeError && (faults.duringRestore ? !strcmp(name, "previous")
                                                   : (!strcmp(name, "original") || !strcmp(name, "target")))) {
        if (faults.completed && ::syscall(SYS_unlinkat, dir, name, flags))
            ::abort();
        return refused(std::exchange(faults.removeError, 0));
    }
    if (!strcmp(name, "renamed"))
        ++faults.rollbacks;
    if (faults.refuseCleanup && QByteArrayView(name).startsWith(".hyprshelld-transfer-"))
        return refused(EBUSY);
    if (faults.loseSetAsideReply && !strcmp(name, "target") && dir == faults.parent) {
        if (::syscall(SYS_unlinkat, dir, name, flags))
            ::abort();
        return lostSetAsideReply();
    }
    if (faults.loseUnlinkReply && !strcmp(name, "original")) {
        if (::syscall(SYS_newfstatat, dir, name, &faults.linked, AT_SYMLINK_NOFOLLOW)
            || ::syscall(SYS_statx, dir, name, AT_SYMLINK_NOFOLLOW, STATX_BASIC_STATS, &faults.cached)
            || ::syscall(SYS_unlinkat, dir, name, flags))
            ::abort();
        faults.cachedUnlink = true;
        return refused(faults.unlinkReply);
    }
    if (!strcmp(name, "previous") && dir == faults.backup) {
        if (faults.protectPrevious)
            return refused(EINVAL);
        if (faults.holdPrevious)
            return ::syscall(SYS_renameat, dir, name, dir, ".fuse_hidden");
    }
    return ::syscall(SYS_unlinkat, dir, name, flags);
}

extern "C" int fsync(int fd)
{
    if (faults.failAfterPublish && !::faccessat(fd, "published", F_OK, 0))
        return refused(EIO);
    if (faults.writer >= 0 && fd == (faults.editDuringParentSync ? faults.parent : faults.backup)
        && ::faccessat(faults.parent, "target", F_OK, 0) && errno == ENOENT)
        editPrevious();
    if (fd == faults.backup) {
        if (faults.failBackupSync > 0 && --faults.failBackupSync == 0)
            return refused(EIO);
        faults.syncedBackup = true;
    }
    if (fd == faults.parent)
        faults.syncedParent = true;
    return faults.sync && faults.finishing == fd ? refused(faults.sync) : ::syscall(SYS_fsync, fd);
}

extern "C" int fstat(int fd, struct stat *info) noexcept
{
    if (faults.stat && faults.finishing == fd)
        return refused(faults.stat);
    const int result = ::syscall(SYS_fstat, fd, info);
    if (!result && faults.changedTimes && faults.finishing == fd) {
        // Do not alter a later source check that reuses the descriptor.
        faults.finishing = -1;
        --info->st_mtim.tv_sec;
        --info->st_ctim.tv_sec;
    }
    return result;
}

namespace {

const char accessAcl[] = "system.posix_acl_access";
const char defaultAcl[] = "system.posix_acl_default";
const char tag[] = "user.xdg.tags";
// Linux POSIX ACL: owner rw-, named user ---, owning group ---,
// mask rw-, other r--. The mode alone (0664) does not describe access.
const auto restricted = [] {
    auto acl = QByteArray::fromHex("02000000 01000600ffffffff 0200000000000000 "
                                   "04000000ffffffff 10000600ffffffff 20000400ffffffff");
    // The build namespace may have only one mapped user.
    qToLittleEndian<quint32>(::geteuid(), acl.data() + 16);
    return acl;
}();

bool attribute(const QString &path, const char *name, const QByteArray &data)
{
    return ::setxattr(QFile::encodeName(path).constData(), name, data.constData(), data.size(), 0) == 0;
}

QByteArray attribute(const QString &path, const char *name)
{
    char bytes[256];
    const auto n = ::getxattr(QFile::encodeName(path).constData(), name, bytes, sizeof(bytes));
    return n > 0 ? QByteArray(bytes, n) : QByteArray{};
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(data) == data.size() && file.flush();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

QVariantMap request(const QString &action, const QString &source, const QString &destination, const QString &name = {})
{
    return {{"source", describe(source)}, {"destination", describe(destination)},
            {"token", QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {"operation", action}, {"name", name}};
}

QStringList contents(const QString &folder)
{
    return QDir(folder).entryList(QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
}

} // namespace

class TransferEngineTest final : public QObject {
    Q_OBJECT

private slots:
    void cleanup() { faults = {}; }

    void serverMetadata_data()
    {
        QTest::addColumn<int>("mode");
        QTest::addColumn<int>("times");
        QTest::addColumn<int>("sync");
        QTest::addColumn<int>("statError");
        QTest::addColumn<bool>("allowed");
        for (int error : {EOPNOTSUPP, ENOSYS, EPERM, EACCES, EIO, ENOSPC, EROFS}) {
            const bool allowed = error != EIO && error != ENOSPC && error != EROFS;
            QTest::addRow("mode-%d", error) << error << 0 << 0 << 0 << allowed;
            QTest::addRow("times-%d", error) << 0 << error << 0 << 0 << allowed;
        }
        QTest::newRow("both") << EPERM << EACCES << 0 << 0 << true;
        QTest::newRow("sync") << EPERM << EPERM << EACCES << 0 << false;
        QTest::newRow("stat") << EPERM << EPERM << 0 << EACCES << false;
    }

    void serverMetadata()
    {
        QFETCH(int, mode);
        QFETCH(int, times);
        QFETCH(int, sync);
        QFETCH(int, statError);
        QFETCH(bool, allowed);
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("source"));
        QVERIFY(QDir(dir.path()).mkdir("out"));
        QVERIFY(writeFile(dir.filePath("source/a"), "abc"));
        const auto task = request("copy", dir.filePath("source"), dir.filePath("out"));
        faults = {mode, times, 0, sync, statError};
        const auto result = perform(task);
        const auto timeCalls = faults.timeCalls;
        faults = {};
        if (!allowed) {
            QCOMPARE(result.value("status"), "error");
            QVERIFY(contents(dir.filePath("out")).isEmpty());
            return;
        }
        QCOMPARE(result.value("status"), "done");
        QCOMPARE(timeCalls, 2);
        QCOMPARE(contents(dir.filePath("out")), QStringList{"source"});
        QCOMPARE(readFile(dir.filePath("out/source/a")), "abc");
    }

    void cifsReplacementChecksOldFile_data()
    {
        QTest::addColumn<int>("exchange");
        QTest::newRow("exchange") << 0;
        QTest::newRow("holding-folder") << EOPNOTSUPP;
    }

    void cifsReplacementChecksOldFile()
    {
        QFETCH(int, exchange);
        QTemporaryDir dir;
        const auto source = dir.filePath("source");
        const auto target = dir.filePath("target");
        QVERIFY(writeFile(source, "new"));
        QVERIFY(writeFile(target, "old"));
        const timespec past[]{{1, 0}, {1, 0}};
        QVERIFY(!::utimensat(AT_FDCWD, QFile::encodeName(target), past, 0));
        auto task = request("copy", source, dir.path(), "target");
        task["decision"] = "replace";
        task["conflictIdentity"] = describe(target).value("identity");
        faults.mountType = SMB2_SUPER_MAGIC;
        faults.exchange = exchange;
        bool edited = false;
        const auto result = perform(task, [&](qint64 bytes, qint64 total) {
            if (!edited && total && bytes == total)
                edited = writeFile(target, "OLD");
            return true;
        });
        QVERIFY(edited);
        QCOMPARE(readFile(target), "OLD");
        QCOMPARE(readFile(source), "new");
        QCOMPARE(result.value("status"), "error");
        QCOMPARE(contents(dir.path()), QStringList({"source", "target"}));
    }

    void smbServerRevision_data()
    {
        QTest::addColumn<int>("exchange");
        QTest::addColumn<int>("changeAt");
        QTest::addColumn<bool>("unavailable");
        for (int exchange : {0, EOPNOTSUPP}) {
            const auto *kind = exchange ? "staged" : "exchange";
            QTest::addRow("%s-unchanged", kind) << exchange << 0 << false;
            // Approval, publication, optional set-aside, verification and deletion.
            for (int at = 2; at <= (exchange ? 7 : 5); ++at)
                for (bool failure : {false, true})
                    QTest::addRow("%s-%d-%s", kind, at, failure ? "offline" : "edit")
                        << exchange << at << failure;
        }
    }

    void smbServerRevision()
    {
        QFETCH(int, exchange);
        QFETCH(int, changeAt);
        QFETCH(bool, unavailable);
        QTemporaryDir dir;
        const auto source = dir.filePath("source");
        const auto target = dir.filePath("target");
        QVERIFY(writeFile(source, "new"));
        QVERIFY(writeFile(target, "old"));
        QFile server(target);
        QVERIFY(server.open(QIODevice::ReadWrite));
        const timespec past[]{{1, 0}, {1, 0}};
        QVERIFY(!::utimensat(AT_FDCWD, QFile::encodeName(target), past, 0));
        struct stat old{};
        QVERIFY(!::fstat(server.handle(), &old));
        auto task = request("copy", source, dir.path(), "target");
        faults.mountType = CIFS_SUPER_MAGIC;
        faults.approved = old.st_ino;
        faults.exchange = exchange;
        faults.changeAt = changeAt;
        faults.unavailable = unavailable;
        faults.remote = server.handle();
        const auto question = perform(task);
        QCOMPARE(question.value("conflictIdentity").toString(), identity(old));
        task["decision"] = "replace";
        task["conflictIdentity"] = question.value("conflictIdentity");
        const auto result = perform(task);
        const int last = exchange ? 7 : 5;
        QCOMPARE(readFile(source), "new");
        if (!changeAt) {
            QCOMPARE(result.value("status"), "done");
            QCOMPARE(readFile(target), "new");
            QVERIFY(faults.serverReads >= last);
        } else {
            QVERIFY(faults.serverReads >= changeAt);
            const QByteArray retained = unavailable ? "old" : "OLD";
            if (changeAt == last) {
                QCOMPARE(readFile(target), "new");
                const auto folders = QDir(dir.path()).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
                QCOMPARE(folders.size(), 1);
                const auto folder = dir.filePath(folders.first());
                QVERIFY(result.value("message").toString().contains(folder));
                QCOMPARE(readFile(folder + (exchange ? "/previous" : "/item")), retained);
                return;
            }
            QCOMPARE(result.value("status"), "error");
            QCOMPARE(readFile(target), retained);
        }
        QCOMPARE(contents(dir.path()), QStringList({"source", "target"}));
    }

    void stagedShareTimes_data()
    {
        QTest::addColumn<long>("mountType");
        QTest::addColumn<QString>("operation");
        QTest::addColumn<QString>("change");
        QTest::addColumn<bool>("allowed");
        QTest::newRow("probe") << long(CIFS_SUPER_MAGIC) << QString("copy") << QString("probe") << true;
        QTest::newRow("regular") << long(SMB2_SUPER_MAGIC) << QString("copy") << QString("file") << true;
        QTest::newRow("tree") << long(SMB2_SUPER_MAGIC) << QString("move") << QString("tree") << true;
        for (const auto *kind : {"probe", "file", "tree", "linked", "size", "inode", "mode"}) {
            const QString change = QString::fromLatin1(kind);
            QTest::addRow("nfs-%s", kind) << long(NFS_SUPER_MAGIC) << QString("move") << change
                << (change != "size" && change != "inode" && change != "mode");
        }
        QTest::newRow("nfs-duplicate") << long(NFS_SUPER_MAGIC) << QString("duplicate") << QString("file") << true;
        QTest::newRow("local") << long(TMPFS_MAGIC) << QString("copy") << QString("file") << false;
        QTest::newRow("different-size") << long(CIFS_SUPER_MAGIC) << QString("move") << QString("size") << false;
        QTest::newRow("different-inode") << long(SMB2_SUPER_MAGIC) << QString("move") << QString("inode") << false;
    }

    void stagedShareTimes()
    {
        QFETCH(long, mountType);
        QFETCH(QString, operation);
        QFETCH(QString, change);
        QFETCH(bool, allowed);
        QTemporaryDir dir;
        const auto original = dir.filePath("source");
        const auto suffix = change == "tree" || change == "linked" ? QString("/child") : QString();
        QVERIFY(QDir().mkpath(QFileInfo(original + suffix).absolutePath()));
        QVERIFY(writeFile(original + suffix, "contents"));
        if (change == "linked")
            QVERIFY(!::link(QFile::encodeName(original + suffix), QFile::encodeName(original + "/second")));
        if (mountType == NFS_SUPER_MAGIC)
            faults.noReplace = EOPNOTSUPP;
        faults.alteredMode = change == "mode";
        faults.mountType = mountType;
        faults.crossDevice = operation == "move";
        faults.changedProbe = change == "probe";
        faults.changedTimes = !faults.changedProbe;
        faults.changedId = change == "inode";
        faults.changedSize = change == "size";
        const auto result = perform(request(operation, original, dir.path(), "new"));
        faults = {};
        QCOMPARE(result.value("status"), allowed ? "done" : "error");
        QCOMPARE(QFile::exists(original), !allowed || operation != "move");
        if (allowed)
            QCOMPARE(readFile(dir.filePath("new") + suffix), "contents");
        else
            QVERIFY(!QFile::exists(dir.filePath("new")));
        if (change == "linked") {
            QVERIFY(writeFile(dir.filePath("new/child"), "modified"));
            QCOMPARE(readFile(dir.filePath("new/second")), "modified");
        }
    }

    void nfsProbeRollback()
    {
        QTemporaryDir dir;
        const auto file = dir.filePath("file");
        QVERIFY(writeFile(file, "source"));
        faults.mountType = NFS_SUPER_MAGIC;
        faults.noReplace = EINVAL;
        faults.changedProbe = true;
        faults.refuseProbeRemoval = true;
        const auto result = perform(request("copy", file, dir.path(), "dest"));
        QVERIFY(!faults.refuseProbeRemoval);
        QCOMPARE(result["status"], "error");
        QCOMPARE(contents(dir.path()), QStringList{"file"});
    }

    void nfsSameShareStaysStrict()
    {
        for (const auto *action : {"rename", "move"}) {
            QTemporaryDir dir;
            const auto file = dir.filePath("source");
            QVERIFY(writeFile(file, "source"));
            faults.mountType = NFS_SUPER_MAGIC;
            const auto task = request(action, file, dir.path(), "target");
            const auto result = perform(task, [&](qint64, qint64) {
                const timespec past[]{{1, 0}, {1, 0}};
                return !::utimensat(AT_FDCWD, QFile::encodeName(file), past, 0);
            });
            QCOMPARE(result["status"], "error");
            QCOMPARE(contents(dir.path()), QStringList{"source"});
        }
    }

    void cifsMoveChecksSourceAndReadback_data()
    {
        QTest::addColumn<bool>("editSource");
        QTest::newRow("source-revision") << true;
        QTest::newRow("wrong-bytes") << false;
    }

    void cifsMoveChecksSourceAndReadback()
    {
        QFETCH(bool, editSource);
        QTemporaryDir dir;
        const auto original = dir.filePath("source");
        QVERIFY(writeFile(original, "text"));
        auto task = request("move", original, dir.path(), "new");
        const auto staged = dir.filePath(".hyprshelld-transfer-" + task["token"].toString() + "/item");
        faults.mountType = SMB2_SUPER_MAGIC;
        faults.crossDevice = true;
        bool changed = false;
        const auto result = perform(task, [&](qint64 bytes, qint64 total) {
            if (!changed && total && bytes == total) {
                const timespec times[]{{1, 0}, {1, 0}};
                changed = editSource ? !::utimensat(AT_FDCWD, QFile::encodeName(original), times, 0)
                                     : writeFile(staged, "oops");
            }
            return true;
        });
        QVERIFY(changed);
        QCOMPARE(result.value("status"), "error");
        QCOMPARE(readFile(original), "text");
        QCOMPARE(contents(dir.path()), QStringList{"source"});
    }

    void serverDuplicateAndMove()
    {
        QTemporaryDir dir, target(QDir::current().filePath("files-share-XXXXXX"));
        QVERIFY(dir.isValid() && target.isValid());
        const auto file = dir.filePath("report");
        QVERIFY(writeFile(file, "verified"));
        faults.mode = EACCES;
        faults.times = EOPNOTSUPP;
        const auto duplicate = perform(request("duplicate", file, dir.path()));
        const auto moved = perform(request("move", file, target.path()));
        faults = {};
        QCOMPARE(duplicate.value("status"), "done");
        QCOMPARE(moved.value("status"), "done");
        QCOMPARE(readFile(duplicate.value("output").toString()), "verified");
        QCOMPARE(readFile(target.filePath("report")), "verified");
        QVERIFY(!QFile::exists(file));
    }

    void serverCleanupOnCancel()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("source/sub"));
        QVERIFY(QDir(dir.path()).mkdir("out"));
        QVERIFY(writeFile(dir.filePath("source/sub/a"), QByteArray(600000, 'x')));
        const auto task = request("copy", dir.filePath("source"), dir.filePath("out"));
        faults.mode = EOPNOTSUPP;
        const auto result = perform(task, [](qint64 done, qint64) { return !done; });
        faults = {};
        QCOMPARE(result.value("status"), "cancelled");
        QVERIFY(contents(dir.filePath("out")).isEmpty());
    }

    void preservesAttributesAndAccess()
    {
        QTemporaryDir source, target(QDir::current().filePath("files-meta-XXXXXX"));
        QVERIFY(source.isValid() && target.isValid());
        const auto folder = source.filePath("in");
        const auto file = folder + "/a";
        QVERIFY(QDir().mkpath(folder));
        QVERIFY(writeFile(file, "content"));
        QVERIFY(attribute(folder, tag, "green"));
        QVERIFY(attribute(folder, defaultAcl, restricted));
        QVERIFY(attribute(file, tag, "blue"));
        QVERIFY(attribute(file, accessAcl, restricted));
        QVERIFY(!::chmod(QFile::encodeName(file).constData(), 0440));
        const auto expectedAcl = attribute(file, accessAcl);
        QVERIFY(!expectedAcl.isEmpty());
        for (const auto *operation : {"copy", "move"}) {
            const auto result = perform(request(operation, folder, target.path(), operation));
            QCOMPARE(result.value("status"), "done");
            const auto output = target.filePath(operation);
            QCOMPARE(attribute(output, tag), "green");
            QCOMPARE(attribute(output, defaultAcl), restricted);
            QCOMPARE(attribute(output + "/a", tag), "blue");
            QCOMPARE(attribute(output + "/a", accessAcl), expectedAcl);
            struct stat st{};
            QCOMPARE(::stat(QFile::encodeName(output + "/a").constData(), &st), 0);
            QCOMPARE(st.st_mode & 0777, 0440u);
        }
        QVERIFY(!QFile::exists(folder));
    }

    void refusedAclDoesNotGrantMaskedOrNamedAccess()
    {
        QTemporaryDir dir;
        const auto source = dir.filePath("original");
        QVERIFY(writeFile(source, "text"));
        QVERIFY(attribute(source, accessAcl, restricted));
        faults.acl = EOPNOTSUPP;
        const auto result = perform(request("duplicate", source, dir.path()));
        faults = {};
        QCOMPARE(result.value("status"), "done");
        struct stat st{};
        QVERIFY(!::stat(QFile::encodeName(result.value("output").toString()).constData(), &st));
        QCOMPARE(st.st_mode & 0777, 0600u);
    }

    void aclFallbackHonoursOwningGroupAndMask()
    {
        QTemporaryDir dir;
        const auto source = dir.filePath("original");
        QVERIFY(writeFile(source, "text"));
        auto acl = restricted;
        qToLittleEndian<quint16>(7, acl.data() + 14); // named user
        qToLittleEndian<quint16>(6, acl.data() + 22); // group
        qToLittleEndian<quint16>(4, acl.data() + 30); // mask
        QVERIFY(attribute(source, accessAcl, acl));
        faults.acl = ENOSPC;
        const auto result = perform(request("duplicate", source, dir.path()));
        faults = {};
        QCOMPARE(result.value("status"), "done");
        struct stat st{};
        QVERIFY(!::stat(QFile::encodeName(result.value("output").toString()).constData(), &st));
        QCOMPARE(st.st_mode & 0777, 0644u);
        faults.acl = EIO;
        const auto error = perform(request("duplicate", source, dir.path()));
        faults = {};
        QCOMPARE(error.value("status"), "error");
    }

    void destinationAclInheritedWhenSourceHasNone()
    {
        QTemporaryDir dir;
        const auto source = dir.filePath("original");
        QVERIFY(writeFile(source, "text"));
        const auto out = dir.filePath("out");
        QVERIFY(QDir().mkpath(out));
        auto inherited = restricted;
        qToLittleEndian<quint16>(7, inherited.data() + 6); // owner may enter new directories
        QVERIFY(attribute(out, defaultAcl, inherited));
        const auto result = perform(request("copy", source, out));
        QCOMPARE(result.value("status"), "done");
        QVERIFY(!attribute(out + "/original", accessAcl).isEmpty());
    }

    void refusedAclClearsInheritedUsers()
    {
        QTemporaryDir dir;
        const auto source = dir.filePath("note");
        const auto destination = dir.filePath("folder");
        QVERIFY(writeFile(source, "private"));
        QVERIFY(QDir().mkpath(destination));
        auto defaultAccess = restricted;
        qToLittleEndian<quint16>(7, defaultAccess.data() + 6); // owner rwx
        qToLittleEndian<quint16>(7, defaultAccess.data() + 14); // named user rwx
        QVERIFY(attribute(destination, defaultAcl, defaultAccess));
        auto sourceAccess = restricted;
        qToLittleEndian<quint16>(4, sourceAccess.data() + 14); // named user r--
        qToLittleEndian<quint16>(4, sourceAccess.data() + 22); // group r--
        QVERIFY(attribute(source, accessAcl, sourceAccess));
        faults.acl = ENOSPC;
        const auto result = perform(request("copy", source, destination));
        faults = {};
        QCOMPARE(result.value("status"), "done");
        const auto copy = QFile::encodeName(destination + "/note");
        QCOMPARE(::getxattr(copy, accessAcl, nullptr, 0), -1);
        QCOMPARE(errno, ENODATA);
        struct stat info{};
        QCOMPARE(::stat(copy, &info), 0);
        QCOMPARE(info.st_mode & 0777, 0644u);
    }

    void refusedTags_data()
    {
        QTest::addColumn<QByteArray>("key");
        QTest::addColumn<int>("readError");
        QTest::addColumn<int>("writeError");
        QTest::addColumn<QString>("expected");
        for (int error : {EOPNOTSUPP, ENOSYS, EACCES, EPERM, ENOSPC, E2BIG, EFBIG, ERANGE, EDQUOT})
            QTest::addRow("denied-%d", error) << QByteArray(tag) << 0 << error << QString("retained");
        QTest::newRow("unreadable") << QByteArray(tag) << EACCES << 0 << QString("retained");
        QTest::newRow("read-failed") << QByteArray(tag) << EIO << 0 << QString("error");
        QTest::newRow("write-failed") << QByteArray(tag) << 0 << EIO << QString("error");
        QTest::newRow("origin") << QByteArray("user.xdg.origin.url") << 0 << EPERM << QString("done");
        QTest::newRow("referrer") << QByteArray("user.xdg.referrer.url") << EACCES << 0 << QString("done");
    }

    void refusedTags()
    {
        QFETCH(QByteArray, key);
        QFETCH(int, readError);
        QFETCH(int, writeError);
        QFETCH(QString, expected);
        QTemporaryDir source, target(QDir::current().filePath("files-attr-XXXXXX"));
        QVERIFY(source.isValid() && target.isValid());
        const auto file = source.filePath("test");
        QVERIFY(writeFile(file, "abc"));
        QVERIFY(attribute(file, key.constData(), "blue"));
        for (const auto *operation : {"copy", "move"}) {
            // Exercise the copy-and-remove path even when TMPDIR and the
            // test suite happen to reside on the same filesystem.
            faults.crossDevice = QByteArray(operation) == "move";
            faults.readTag = readError;
            faults.writeTag = writeError;
            const auto result = perform(request(operation, file, target.path(), operation));
            faults = {};
            QCOMPARE(result.value("status"), expected);
            QCOMPARE(result.value("message").toString().isEmpty(), expected == "done");
            QCOMPARE(QFile::exists(target.filePath(operation)), expected != "error");
            if (expected != "error")
                QCOMPARE(readFile(target.filePath(operation)), "abc");
        }
        QCOMPARE(QFile::exists(file), expected != "done");
    }

    void reportsSplitLinksAndTagsTogether()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("source"));
        const auto file = dir.filePath("source/a");
        QVERIFY(writeFile(file, "abc"));
        QVERIFY(attribute(file, tag, "blue"));
        QVERIFY(!::link(QFile::encodeName(file).constData(), QFile::encodeName(dir.filePath("source/b")).constData()));
        faults.link = EPERM;
        faults.writeTag = ENOSPC;
        const auto result = perform(request("copy", dir.filePath("source"), dir.path(), "copy"));
        faults = {};
        QCOMPARE(result.value("status"), "retained");
        const auto text = result.value("message").toString();
        QVERIFY(text.contains("hard links") && text.contains("attributes"));
    }

    void sparseContentsAndProgress()
    {
        QTemporaryDir source, target(QDir::current().filePath("files-sparse-XXXXXX"));
        QVERIFY(source.isValid() && target.isValid());
        for (const auto *name : {"data", "empty"}) {
            QFile file(source.filePath(name));
            QVERIFY(file.open(QIODevice::ReadWrite));
            constexpr qint64 size = 8 * 1024 * 1024 + 101;
            if (QByteArray(name) == "data") {
                QVERIFY(file.seek(1 << 20));
                QCOMPARE(file.write("abc"), 3);
                QVERIFY(file.seek(5 << 20));
                QCOMPARE(file.write("def"), 3);
            }
            QVERIFY(file.resize(size));
            file.close();
            const auto data = readFile(file.fileName());
            const auto task = request("move", file.fileName(), target.path());
            QCOMPARE(perform(task, [](qint64 n, qint64) { return n == 0; }).value("status"), "cancelled");
            QVERIFY(contents(target.path()).isEmpty());
            qint64 last = 0;
            const auto result = perform(task, [&](qint64 n, qint64) { last = n; return true; });
            QCOMPARE(result.value("status"), "done");
            QCOMPARE(last, size);
            QCOMPARE(readFile(target.filePath(name)), data);
            QVERIFY(!QFile::exists(file.fileName()));
            struct stat st{};
            QVERIFY(!::stat(QFile::encodeName(target.filePath(name)).constData(), &st));
            QVERIFY(st.st_blocks * 512 < size / 2);
            QVERIFY(QFile::remove(target.filePath(name)));
        }
    }

    void replaceWithoutExchange_data()
    {
        QTest::addColumn<QString>("operation");
        QTest::addColumn<bool>("cross");
        QTest::addColumn<int>("refusal");
        QTest::addColumn<bool>("both");
        for (int e : {EOPNOTSUPP, ENOSYS, EINVAL}) {
            for (bool both : {false, true}) {
                QTest::addRow("copy-%d-%d", e, both) << QString("copy") << false << e << both;
                QTest::addRow("move-%d-%d", e, both) << QString("move") << false << e << both;
                QTest::addRow("cross-%d-%d", e, both) << QString("move") << true << e << both;
            }
        }
    }

    void replaceWithoutExchange()
    {
        QFETCH(QString, operation);
        QFETCH(bool, cross);
        QFETCH(int, refusal);
        QTemporaryDir dir;
        const auto source = dir.filePath("source");
        const auto target = dir.filePath("target");
        QVERIFY(writeFile(source, "new"));
        QVERIFY(writeFile(target, "old"));
        auto task = request(operation, source, dir.path(), "target");
        task["decision"] = "replace";
        task["conflictIdentity"] = describe(target).value("identity");
        QFETCH(bool, both);
        faults.exchange = refusal;
        faults.noReplace = both ? refusal : 0;
        faults.crossDevice = cross;
        const auto result = perform(task);
        QCOMPARE(result.value("status"), "done");
        QVERIFY(faults.syncedBackup && faults.syncedParent);
        QCOMPARE(readFile(target), "new");
        QCOMPARE(QFile::exists(source), operation == "copy");
        QCOMPARE(contents(dir.path()).size(), operation == "copy" ? 2 : 1);
    }

    void retainedReplacement_data()
    {
        QTest::addColumn<bool>("protectedFile");
        QTest::addColumn<QString>("operation");
        QTest::addColumn<bool>("cross");
        for (bool protect : {false, true}) {
            QTest::addRow("copy-protected-%d", protect) << protect << QString("copy") << false;
            QTest::addRow("move-protected-%d", protect) << protect << QString("move") << false;
            QTest::addRow("cross-protected-%d", protect) << protect << QString("move") << true;
        }
    }

    void retainedReplacement()
    {
        QFETCH(bool, protectedFile);
        QFETCH(QString, operation);
        QFETCH(bool, cross);
        QTemporaryDir dir;
        const auto source = dir.filePath("original");
        const auto target = dir.filePath("target");
        QVERIFY(writeFile(source, "incoming"));
        QVERIFY(writeFile(target, "old"));
        auto task = request(operation, source, dir.path(), "target");
        const auto stage = dir.filePath(".hyprshelld-transfer-" + task["token"].toString());
        task["decision"] = "replace";
        task["conflictIdentity"] = describe(target).value("identity");
        faults.exchange = EOPNOTSUPP;
        faults.crossDevice = cross;
        faults.holdPrevious = !protectedFile;
        faults.protectPrevious = protectedFile;
        const auto result = perform(task);
        faults = {};
        QCOMPARE(readFile(target), "incoming");
        QCOMPARE(readFile(stage + (protectedFile ? "/previous" : "/.fuse_hidden")), "old");
        QCOMPARE(result.value("status"), "retained");
        QCOMPARE(QFile::exists(source), operation == "copy");
        const auto text = result.value("message").toString();
        QVERIFY(text.contains("Replacement completed"));
        QVERIFY(text.contains(stage));
        QCOMPARE(text.contains("/previous"), protectedFile);
    }

    void setAsideLookup_data()
    {
        QTest::addColumn<bool>("lost");
        QTest::newRow("lost") << true;
        QTest::newRow("permission") << false;
    }

    void setAsideLookup()
    {
        QFETCH(bool, lost);
        QTemporaryDir dir;
        const auto source = dir.filePath("original");
        const auto target = dir.filePath("target");
        QVERIFY(writeFile(source, "incoming"));
        QVERIFY(writeFile(target, "old"));
        auto task = request("move", source, dir.path(), "target");
        task["decision"] = "replace";
        task["conflictIdentity"] = describe(target).value("identity");
        faults.exchange = EOPNOTSUPP;
        faults.loseSetAsideReply = faults.losePreviousLookup = lost;
        faults.refuseSetAside = !lost;
        const auto result = perform(task);
        QVERIFY(!faults.refuseSetAside && !faults.loseSetAsideReply && !faults.losePreviousLookup);
        const auto stage = dir.filePath(".hyprshelld-transfer-" + task["token"].toString());
        QCOMPARE(result["status"], "error");
        QCOMPARE(readFile(source), "incoming");
        QCOMPARE(QFile::exists(stage), lost);
        QCOMPARE(QFile::exists(target), !lost);
        QCOMPARE(readFile(lost ? stage + "/previous" : target), "old");
        const auto message = result["message"].toString();
        QCOMPARE(message.contains(stage), lost);
        QCOMPARE(message.contains("recovery"), lost);
        QVERIFY(message.contains(lost ? "Replacement interrupted" : "permissions"));
    }

    void interruptedSetAside_data()
    {
        QTest::addColumn<bool>("link");
        QTest::addColumn<bool>("taken");
        for (const auto link : {false, true}) {
            QTest::addRow("restore-link-%d", link) << link << false;
            QTest::addRow("taken-link-%d", link) << link << true;
        }
    }

    void interruptedSetAside()
    {
        QFETCH(bool, link);
        QFETCH(bool, taken);
        QTemporaryDir dir;
        const auto source = dir.filePath("original");
        const auto target = dir.filePath("target");
        QVERIFY(writeFile(source, "incoming"));
        QVERIFY(writeFile(target, "old"));
        auto task = request("move", source, dir.path(), "target");
        const auto stage = dir.filePath(".hyprshelld-transfer-" + task["token"].toString());
        task["decision"] = "replace";
        task["conflictIdentity"] = describe(target).value("identity");
        faults.exchange = EOPNOTSUPP;
        faults.noReplace = link ? EINVAL : 0;
        faults.loseSetAsideReply = true;
        faults.newOwner = taken;
        const auto result = perform(task);
        QVERIFY(!faults.loseSetAsideReply);
        QCOMPARE(result.value("status"), "error");
        QCOMPARE(readFile(source), "incoming");
        if (taken) {
            QCOMPARE(readFile(target), "third");
            QCOMPARE(readFile(stage + "/previous"), "old");
            QVERIFY(result.value("message").toString().contains(stage));
        } else {
            QCOMPARE(readFile(target), "old");
            QVERIFY(!QFile::exists(stage));
        }
    }

    void editedReplacement_data()
    {
        QTest::addColumn<QString>("event");
        QTest::addColumn<bool>("noFlags");
        QTest::newRow("rename") << QString("rename") << false;
        for (const auto *event : {"stage-sync", "parent-sync", "taken", "swapped"}) {
            QTest::newRow(event) << QString(event) << false;
            QTest::addRow("link-%s", event) << QString(event) << true;
        }
    }

    void editedReplacement()
    {
        QFETCH(QString, event);
        QFETCH(bool, noFlags);
        QTemporaryDir dir;
        const auto source = dir.filePath("incoming");
        const auto target = dir.filePath("target");
        QVERIFY(writeFile(source, "new"));
        QVERIFY(writeFile(target, "old"));
        QFile writer(target);
        QVERIFY(writer.open(QIODevice::WriteOnly | QIODevice::Append));
        auto task = request("move", source, dir.path(), "target");
        task["decision"] = "replace";
        task["conflictIdentity"] = describe(target).value("identity");
        const auto stage = dir.filePath(".hyprshelld-transfer-" + task["token"].toString());
        faults.exchange = EINVAL;
        faults.noReplace = noFlags ? EINVAL : 0;
        faults.writer = writer.handle();
        faults.editDuringRename = event == "rename";
        faults.editDuringParentSync = event == "parent-sync";
        faults.claimAfterEdit = event == "taken";
        faults.swapAfterEdit = event == "swapped";
        const auto result = perform(task);
        QCOMPARE(faults.writer, -1);
        faults = {};
        QCOMPARE(result.value("status"), "error");
        QCOMPARE(readFile(source), "new");
        if (event == "taken" || event == "swapped") {
            QVERIFY(result.value("message").toString().contains(stage));
            const auto saved = stage + "/previous";
            const bool swapped = event == "swapped";
            QCOMPARE(readFile(swapped ? saved : target), "third");
            QCOMPARE(readFile(swapped ? stage + "/other" : saved), "old-edit");
            if (swapped)
                QVERIFY(!QFile::exists(target));
        } else {
            QCOMPARE(readFile(target), "old-edit");
            QVERIFY(!QFile::exists(stage));
        }
    }

    void interruptedReplace_data()
    {
        QTest::addColumn<QByteArray>("action");
        QTest::addColumn<bool>("both");
        for (const auto *action : {"edited", "publish", "sync", "taken", "crash"}) {
            QTest::newRow(action) << QByteArray(action) << false;
            QTest::addRow("both-%s", action) << QByteArray(action) << true;
        }
    }

    void interruptedReplace()
    {
        QFETCH(QByteArray, action);
        QFETCH(bool, both);
        faults.noReplace = both ? EOPNOTSUPP : 0;
        QTemporaryDir dir;
        const auto source = dir.filePath("source");
        const auto target = dir.filePath("target");
        QVERIFY(writeFile(source, "new"));
        QVERIFY(writeFile(target, "old"));
        auto task = request("move", source, dir.path(), "target");
        task["decision"] = "replace";
        task["conflictIdentity"] = describe(target).value("identity");
        faults.exchange = EINVAL;
        faults.onExchange = action == "edited" ? +[](const char *name, int parent) {
            const int fd = ::openat(parent, name, O_WRONLY | O_TRUNC);
            if (fd >= 0) {
                const auto written = ::write(fd, "changed", 7);
                ::close(fd);
                if (written != 7)
                    faults.failedPublication = true;
            }
        } : nullptr;
        // The hard-link fallback also syncs before unlinking the old
        // name. Fail the next sync, with the original already set aside.
        if (action == "sync")
            faults.failBackupSync = both ? 2 : 1;
        faults.failedPublication = action == "publish";
        faults.interloper = action == "taken";
        const auto stage = dir.filePath(".hyprshelld-transfer-" + task["token"].toString());
        if (action == "crash") {
            const auto child = ::fork();
            if (!child) {
                faults.exitBeforePublish = true;
                perform(task);
                ::_exit(2);
            }
            QVERIFY(child > 0);
            int status{};
            QCOMPARE(::waitpid(child, &status, 0), child);
            QVERIFY(WIFEXITED(status) && WEXITSTATUS(status) == 42);
            QVERIFY(recover(task, {{"stage", stage}}).contains(stage));
            QCOMPARE(readFile(stage + "/previous"), "old");
            QVERIFY(!QFile::exists(target));
        } else {
            const auto result = perform(task);
            QCOMPARE(result.value("status"), "error");
            if (action == "taken") {
                QVERIFY(result.value("message").toString().contains(stage));
                QCOMPARE(readFile(target), "third");
                QCOMPARE(readFile(stage + "/previous"), "old");
            } else {
                QCOMPARE(readFile(target), action == "edited" ? "changed" : "old");
                QVERIFY(!QFile::exists(stage));
                if (action != "edited")
                    QVERIFY(faults.restored);
            }
        }
        QCOMPARE(readFile(source), "new");
    }

    void withoutRenameFlags_data()
    {
        QTest::addColumn<int>("refusal");
        for (int error : {EINVAL, EOPNOTSUPP, ENOSYS})
            QTest::addRow("unsupported-%d", error) << error;
    }

    void withoutRenameFlags()
    {
        QFETCH(int, refusal);
        QTemporaryDir dir;
        const auto file = dir.filePath("file");
        QVERIFY(writeFile(file, "new"));
        QVERIFY(QDir().mkpath(dir.filePath("folder/out")));
        QVERIFY(writeFile(dir.filePath("folder/data"), "data"));
        QVERIFY(QFile::link(file, dir.filePath("link")));
        faults.noReplace = refusal;
        faults.exchange = refusal;
        for (const auto *kind : {"file", "folder", "link"}) {
            const auto name = QString::fromLatin1(kind) + "-copy";
            const auto copy = request("copy", dir.filePath(kind), dir.path(), name);
            QCOMPARE(perform(copy).value("status"), "done");
            QCOMPARE(perform(copy).value("status"), "conflict");
            const auto renamed = request("rename", dir.filePath(name), dir.path(), name + "-renamed");
            QCOMPARE(perform(renamed).value("status"), "done");
        }
        QCOMPARE(readFile(dir.filePath("folder-copy-renamed/data")), "data");
        QCOMPARE(readFile(dir.filePath("file-copy-renamed")), "new");
        QVERIFY(QFileInfo(dir.filePath("link-copy-renamed")).isSymLink());
        QCOMPARE(perform(request("move", dir.filePath("folder"), dir.filePath("folder/out"))).value("status"), "error");
    }

    void rollbackPreservesOnlyLink_data()
    {
        QTest::addColumn<bool>("reused");
        QTest::newRow("missing-source") << false;
        QTest::newRow("different-source") << true;
    }

    void rollbackPreservesOnlyLink()
    {
        QFETCH(bool, reused);
        QTemporaryDir dir;
        const auto file = dir.filePath("original");
        QVERIFY(writeFile(file, "only copy"));
        faults.noReplace = EINVAL;
        faults.lostSource = true;
        faults.replaceSource = reused;
        auto result = perform(request("rename", file, dir.path(), "renamed"));
        QCOMPARE(result.value("status"), "error");
        QCOMPARE(readFile(dir.filePath("renamed")), "only copy");
        QCOMPARE(QFile::exists(file), reused);
        if (reused)
            QCOMPARE(readFile(file), "other");
    }

    void ambiguousMove_data()
    {
        QTest::addColumn<QString>("step");
        QTest::addColumn<int>("error");
        QTest::addColumn<bool>("completed");
        QTest::addColumn<bool>("uncertain");
        for (const auto *step : {"unlink", "link", "folder"}) {
            for (const bool completed : {false, true}) {
                const auto row = [&](int error, bool refused) {
                    QTest::addRow("%s-%d-%d", step, error, completed)
                        << QString::fromLatin1(step) << error << completed
                        << (!refused || (completed && !strcmp(step, "unlink")));
                };
                for (int error : {EIO, ETIMEDOUT, ESTALE, EINTR, ENOENT, ECONNRESET})
                    row(error, false);
                for (int error : {EACCES, EPERM, EROFS, EBUSY})
                    row(error, true);
                for (int error : {ENOSPC, EDQUOT, EXDEV, EINVAL, ENOSYS, EOPNOTSUPP,
                                  ENAMETOOLONG, ELOOP, EMLINK, ENOTEMPTY, EEXIST})
                    row(error, strcmp(step, "unlink") != 0);
            }
        }
    }

    void ambiguousMove()
    {
        QFETCH(QString, step);
        QFETCH(int, error);
        QFETCH(bool, completed);
        QFETCH(bool, uncertain);
        QTemporaryDir dir;
        const auto original = dir.filePath("original"), target = dir.filePath("renamed");
        const bool folder = step == "folder";
        if (folder)
            QVERIFY(QDir().mkdir(original));
        else
            QVERIFY(writeFile(original, "data"));
        faults.noReplace = EINVAL;
        if (folder)
            faults.folderError = error;
        else if (step == "link")
            faults.createError = error;
        else
            faults.removeError = error;
        faults.completed = completed;
        const auto result = perform(request("rename", original, dir.path(), "renamed"));
        QVERIFY(!faults.removeError && !faults.folderError && !faults.createError);
        const auto text = result["message"].toString();
        QCOMPARE(text.contains("before deleting either"), uncertain);
        if (uncertain) {
            QCOMPARE(result["status"], "error");
            QVERIFY(text.contains(original) && text.contains(target));
            QCOMPARE(faults.rollbacks, 0);
        }
        QCOMPARE(QFile::exists(original), !completed || step == "link");
        const bool arrives = completed || (uncertain && step != "link");
        QCOMPARE(QFile::exists(target), arrives);
        if (!completed && uncertain) {
            // A queued server operation can still finish after the check.
            if (folder)
                QCOMPARE(::rename(QFile::encodeName(original), QFile::encodeName(target)), 0);
            else if (step == "link")
                QCOMPARE(::link(QFile::encodeName(original), QFile::encodeName(target)), 0);
            else
                QVERIFY(QFile::remove(original));
        }
        if (folder)
            QVERIFY(QDir(completed || uncertain ? target : original).exists());
        else
            QCOMPARE(readFile(completed || uncertain ? target : original), "data");
    }

    void ambiguousReplacement()
    {
        for (bool restoring : {false, true}) {
            QTemporaryDir dir;
            const auto source = dir.filePath("original");
            const auto target = dir.filePath("target");
            QVERIFY(writeFile(source, "new"));
            QVERIFY(writeFile(target, "old"));
            auto task = request("move", source, dir.path(), "target");
            const auto stage = dir.filePath(".hyprshelld-transfer-" + task["token"].toString());
            task["decision"] = "replace";
            task["conflictIdentity"] = describe(target).value("identity");
            faults.exchange = EOPNOTSUPP;
            faults.noReplace = EINVAL;
            faults.removeError = EIO;
            faults.duringRestore = restoring;
            faults.failedPublication = restoring;
            const auto result = perform(task);
            QCOMPARE(faults.removeError, 0);
            QCOMPARE(result["status"], "error");
            const auto text = result["message"].toString();
            QVERIFY(text.contains("before deleting either") && text.contains(stage) && text.contains(target));
            QCOMPARE(readFile(source), "new");
            QCOMPARE(readFile(target), "old");
            QCOMPARE(readFile(stage + "/previous"), "old");
            faults = {};
        }
    }

    void stagedFolderReply_data()
    {
        QTest::addColumn<int>("error");
        QTest::addColumn<bool>("completed");
        QTest::newRow("moved") << EIO << true;
        QTest::newRow("delayed") << ETIMEDOUT << false;
        QTest::newRow("refused") << EACCES << false;
        QTest::newRow("cross-device") << EXDEV << false;
    }

    void stagedFolderReply()
    {
        QFETCH(int, error);
        QFETCH(bool, completed);
        QTemporaryDir dir;
        const auto source = dir.filePath("src%2<b>");
        QVERIFY(QDir().mkdir(source));
        QVERIFY(writeFile(source + "/child", "contents"));
        const auto task = request(error == EXDEV ? "move" : "copy", source, dir.path(), "renamed");
        const auto stage = dir.filePath(".hyprshelld-transfer-" + task["token"].toString());
        faults.noReplace = EINVAL;
        faults.folderError = error;
        faults.completed = completed;
        const auto result = perform(task);
        const bool waiting = error == ETIMEDOUT;
        QCOMPARE(result["status"], error == EXDEV ? "done" : "error");
        const auto text = result["message"].toString();
        QCOMPARE(text.contains(stage), waiting);
        QCOMPARE(QFile::exists(stage), waiting);
        QCOMPARE(QFile::exists(source), error != EXDEV);
        if (waiting || completed) {
            QVERIFY(text.startsWith("Move could not be confirmed"));
            QVERIFY(text.contains(source) && text.contains(dir.filePath("renamed")));
            QVERIFY(text.contains("empty folder"));
        }
        if (waiting)
            QCOMPARE(::rename(QFile::encodeName(stage + "/item"), QFile::encodeName(dir.filePath("renamed"))), 0);
        if (error == EACCES)
            QVERIFY(!QFile::exists(dir.filePath("renamed")));
        else
            QCOMPARE(readFile(dir.filePath("renamed/child")), "contents");
    }

    void uncertainSyncNamesOnlyExistingFolders()
    {
        QTemporaryDir dir;
        const auto input = dir.filePath("source");
        QVERIFY(writeFile(input, "data"));
        faults.failAfterPublish = true;
        const auto result = perform(request("copy", input, dir.path(), "published"));
        QCOMPARE(result["status"], "retained");
        QVERIFY(!result["message"].toString().contains(".hyprshelld-transfer-"));
        QCOMPARE(contents(dir.path()).size(), 2);
    }

    void keptTransferFolder()
    {
        for (bool cancel : {false, true}) {
            for (bool keep : {false, true}) {
                QTemporaryDir dir;
                const auto source = dir.filePath("input");
                QVERIFY(writeFile(source, "data"));
                const auto task = request("copy", source, dir.path(), "output");
                const auto stage = dir.filePath(".hyprshelld-transfer-" + task["token"].toString());
                faults.refuseCleanup = keep;
                faults.times = cancel ? 0 : ENOSPC;
                const auto result = perform(task, [cancel](qint64 n, qint64) { return !cancel || !n; });
                faults = {};
                QCOMPARE(result["status"], cancel ? "cancelled" : "error");
                QCOMPARE(QFile::exists(stage), keep);
                QCOMPARE(result["message"].toString().contains(stage), keep);
                if (cancel && !keep)
                    QCOMPARE(result["message"], "Transfer cancelled.");
            }
        }
    }

    void staleSourceAfterLostUnlink_data()
    {
        QTest::addColumn<QString>("reply");
        QTest::addColumn<int>("error");
        for (auto name : {"lower-count", "different-inode", "no-count", "timeout"}) {
            QTest::newRow(name) << QString::fromLatin1(name) << EIO;
            // Even a definite refusal needs a fresh check before rollback.
            QTest::addRow("%s-busy", name) << QString::fromLatin1(name) << EBUSY;
        }
    }

    void staleSourceAfterLostUnlink()
    {
        QFETCH(QString, reply);
        QTemporaryDir dir;
        const auto source = dir.filePath("original");
        QVERIFY(writeFile(source, "data"));
        faults.noReplace = EINVAL;
        QFETCH(int, error);
        faults.unlinkReply = error;
        faults.loseUnlinkReply = true;
        faults.reusedInode = reply == "different-inode";
        faults.missingCount = reply == "no-count";
        faults.concealedRemove = reply != "lower-count";
        faults.forcedError = reply == "timeout" ? ETIMEDOUT : 0;
        const auto result = perform(request("rename", source, dir.path(), "renamed"));
        QVERIFY(faults.cachedUnlink);
        faults = {};
        QVERIFY(!QFile::exists(source));
        QCOMPARE(readFile(dir.filePath("renamed")), "data");
        QCOMPARE(result.value("status"), "error");
        QVERIFY(result.value("message").toString().contains("both"));
    }

    void pathBasedInodes_data()
    {
        QTest::addColumn<QString>("operation");
        QTest::addColumn<bool>("cached");
        QTest::addColumn<bool>("pathNumbered");
        for (const auto *operation : {"rename", "copy"}) {
            QTest::newRow(operation) << QString(operation) << false << true;
            QTest::addRow("cached-ctime-%s", operation) << QString(operation) << true << true;
            QTest::addRow("cached-inode-%s", operation) << QString(operation) << true << false;
        }
    }

    void pathBasedInodes()
    {
        QFETCH(QString, operation);
        QTemporaryDir dir;
        const auto file = dir.filePath("original");
        const QByteArray data(900000, 'x');
        QVERIFY(writeFile(file, data));
        faults.noReplace = EINVAL;
        QFETCH(bool, cached);
        QFETCH(bool, pathNumbered);
        faults.pathInodes = pathNumbered;
        faults.cacheLink = cached;
        faults.hideCount = true;
        qint64 bytes = 0;
        auto result = perform(request(operation, file, dir.path(), "renamed"), [&](qint64 n, qint64) {
            bytes = n;
            return true;
        });
        QCOMPARE(result.value("status"), "error");
        QCOMPARE(contents(dir.path()), QStringList{"original"});
        QCOMPARE(readFile(file), data);
        QCOMPARE(bytes, 0);
        QVERIFY(result.value("message").toString().contains("support"));
    }

    void noPublicationSupport()
    {
        QTemporaryDir dir;
        const auto file = dir.filePath("file");
        QVERIFY(writeFile(file, QByteArray(900000, 'a')));
        faults.noReplace = EINVAL;
        faults.link = EPERM;
        qint64 copied = 0;
        const auto result = perform(request("duplicate", file, dir.path()), [&](qint64 n, qint64) {
            copied = n;
            return true;
        });
        QCOMPARE(result.value("status"), "error");
        QCOMPARE(copied, 0);
        QVERIFY(result.value("message").toString().contains("support"));
        QCOMPARE(contents(dir.path()), QStringList{"file"});
    }

    void fileConflictDuringFallback()
    {
        QTemporaryDir dir;
        const auto source = dir.filePath("original");
        const auto target = dir.filePath("new");
        QVERIFY(writeFile(source, "source"));
        faults.noReplace = EOPNOTSUPP;
        bool claimed = false;
        const auto result = perform(request("copy", source, dir.path(), "new"), [&](qint64 done, qint64) {
            if (done && !claimed)
                claimed = writeFile(target, "other");
            return true;
        });
        QVERIFY(claimed);
        QCOMPARE(result.value("status"), "conflict");
        QCOMPARE(readFile(source), "source");
        QCOMPARE(readFile(target), "other");
        QCOMPARE(contents(dir.path()).size(), 2);
    }

    void directoryConflictDuringFallback()
    {
        QTemporaryDir dir;
        QVERIFY(QDir().mkpath(dir.filePath("folder")));
        QVERIFY(writeFile(dir.filePath("folder/data"), "stored"));
        faults.noReplace = EINVAL;
        faults.raceFolder = true;
        const auto result = perform(request("rename", dir.filePath("folder"), dir.path(), "taken"));
        QCOMPARE(result.value("status"), "conflict");
        QCOMPARE(readFile(dir.filePath("folder/data")), "stored");
        QVERIFY(QDir(dir.filePath("taken")).exists());
        QVERIFY(contents(dir.filePath("taken")).isEmpty());
    }

    void copyAndDuplicate()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("Notes #1 'é'.txt");
        const auto data = QByteArray(600000, 'x');
        QVERIFY(writeFile(source, data));
        QVERIFY(QDir(dir.path()).mkdir("out"));
        const auto target = dir.filePath("out");
        qint64 bytes = 0;
        qint64 size = 0;
        QVariantMap saved;
        auto result = perform(request("copy", source, target), [&](qint64 done, qint64 total) {
            if (done < bytes || total < done)
                return false;
            bytes = done;
            size = total;
            return true;
        }, [&](const QVariantMap &checkpoint) {
            saved = checkpoint;
            return true;
        });
        QCOMPARE(result.value("status"), "done");
        QCOMPARE(bytes, data.size());
        QCOMPARE(size, data.size());
        QCOMPARE(saved.value("output"), result.value("output"));
        QVERIFY(!QFile::exists(saved.value("stage").toString()));
        QCOMPARE(readFile(result.value("output").toString()), data);
        QCOMPARE(readFile(source), data);
        QCOMPARE(contents(target).size(), 1);

        result = perform(request("duplicate", source, dir.path()));
        QCOMPARE(result.value("status"), "done");
        QCOMPARE(result.value("output"), dir.filePath("Notes #1 'é' (2).txt"));
        QCOMPARE(readFile(result.value("output").toString()), data);
        result = perform(request("duplicate", source, dir.path()));
        QCOMPARE(result.value("output"), dir.filePath("Notes #1 'é' (3).txt"));
        result = perform(request("move", source, dir.path()));
        QCOMPARE(result.value("status"), "done");
        QCOMPARE(result.value("output"), source);
        QCOMPARE(contents(dir.path()).size(), 4);
    }

    void reviewedConflicts()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("a.pdf");
        const auto target = dir.filePath("b.pdf");
        QVERIFY(writeFile(source, "new"));
        QVERIFY(writeFile(target, "old"));

        auto plan = request("copy", source, dir.path(), "b.pdf");
        const auto conflict = perform(plan);
        QCOMPARE(conflict.value("status"), "conflict");
        QCOMPARE(conflict.value("existing").toMap(), describe(target));
        QVERIFY(conflict.value("canReplace").toBool());
        plan["decision"] = "skip";
        QCOMPARE(perform(plan).value("status"), "skipped");
        QCOMPARE(readFile(target), "old");
        plan["decision"] = "keep";
        QCOMPARE(perform(plan).value("status"), "done");
        QCOMPARE(readFile(dir.filePath("b (2).pdf")), "new");
        QCOMPARE(readFile(target), "old");

        plan["decision"] = "replace";
        QCOMPARE(perform(plan).value("status"), "error");
        plan["conflictIdentity"] = conflict.value("conflictIdentity");
        QVERIFY(writeFile(target, "edited"));
        QCOMPARE(perform(plan).value("status"), "error");
        QCOMPARE(readFile(target), "edited");

        plan["conflictIdentity"] = describe(target).value("identity");
        QCOMPARE(perform(plan).value("status"), "done");
        QCOMPARE(readFile(target), "new");
        QCOMPARE(readFile(source), "new");
        QCOMPARE(contents(dir.path()).size(), 3);

        QVERIFY(writeFile(source, "another"));
        plan = request("move", source, dir.path(), "b.pdf");
        plan["decision"] = "replace";
        plan["conflictIdentity"] = describe(target).value("identity");
        QCOMPARE(perform(plan).value("status"), "done");
        QCOMPARE(readFile(target), "another");
        QVERIFY(!QFile::exists(source));
        QCOMPARE(contents(dir.path()).size(), 2);
    }

    void foldersAndLinks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto tree = dir.filePath("tree");
        const auto target = dir.filePath("out");
        QVERIFY(QDir().mkpath(tree + "/notes/empty"));
        QVERIFY(QDir().mkpath(target));
        QVERIFY(writeFile(tree + "/notes/.private", "note"));
        QVERIFY(writeFile(tree + "/notes/a", "other"));
        QVERIFY(writeFile(dir.filePath("outside"), "unrelated"));
        QVERIFY(::symlink("../../outside", QFile::encodeName(tree + "/notes/link").constData()) == 0);
        QVERIFY(::symlink(".", QFile::encodeName(tree + "/loop").constData()) == 0);
        QCOMPARE(perform(request("copy", tree, target)).value("status"), "done");
        QVERIFY(QDir(target + "/tree/notes/empty").exists());
        QCOMPARE(readFile(target + "/tree/notes/.private"), "note");
        QCOMPARE(QFileInfo(target + "/tree/notes/link").readSymLink(), "../../outside");
        QVERIFY(QFileInfo(target + "/tree/loop").isSymLink());
        QCOMPARE(readFile(dir.filePath("outside")), "unrelated");
        const auto conflict = perform(request("move", tree, target));
        QCOMPARE(conflict.value("status"), "conflict");
        QVERIFY(!conflict.value("canReplace").toBool());
        QCOMPARE(perform(request("link", tree, target, "shortcut")).value("status"), "done");
        QCOMPARE(QFileInfo(target + "/shortcut").symLinkTarget(), tree);
        const auto sameFolder = perform(request("link", tree, dir.path()));
        QCOMPARE(sameFolder.value("status"), "done");
        QCOMPARE(QFileInfo(dir.filePath("tree (2)")).symLinkTarget(), tree);
        const auto before = describe(tree);
        QCOMPARE(perform(request("move", tree, target, "moved")).value("status"), "done");
        QVERIFY(!QDir(tree).exists());
        QCOMPARE(before.value("identity"), describe(target + "/moved").value("identity"));
        QCOMPARE(perform(request("rename", target + "/moved", target, "new")).value("status"), "done");
        QCOMPARE(readFile(target + "/new/notes/a"), "other");
    }

    void invalidTargets()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto tree = dir.filePath("tree");
        QVERIFY(QDir().mkpath(tree + "/sub"));
        QVERIFY(QFile::link(tree, dir.filePath("alias")));
        QCOMPARE(perform(request("copy", tree, tree)).value("status"), "error");
        QCOMPARE(perform(request("move", tree, tree + "/sub")).value("status"), "error");
        QCOMPARE(perform(request("copy", tree, dir.filePath("alias/sub"))).value("status"), "error");
        QCOMPARE(perform(request("copy", tree, dir.filePath("alias"))).value("status"), "error");
        for (const auto *name : {"", ".", "..", "../elsewhere", "a/b"})
            QCOMPARE(perform(request("rename", tree, dir.path(), name)).value("status"), "error");
        QCOMPARE(contents(tree), QStringList{"sub"});
        const auto fifo = tree + "/stream";
        QVERIFY(::mkfifo(QFile::encodeName(fifo).constData(), 0600) == 0);
        QVERIFY(describe(fifo).isEmpty());
        QCOMPARE(perform(request("duplicate", tree, dir.path())).value("status"), "error");
        QCOMPARE(contents(dir.path()).size(), 2);
    }

    void cancellationAndRevalidation()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto tree = dir.filePath("tree");
        const auto target = dir.filePath("out");
        QVERIFY(QDir().mkpath(tree + "/sub"));
        QVERIFY(QDir().mkpath(target));
        const auto source = tree + "/sub/document";
        const QByteArray data(700000, 'n');
        QVERIFY(writeFile(source, data));
        const auto plan = request("copy", tree, target);
        const auto result = perform(plan, [](qint64 done, qint64) { return done == 0; });
        QCOMPARE(result.value("status"), "cancelled");
        QCOMPARE(readFile(source), data);
        QVERIFY(contents(target).isEmpty());
        QCOMPARE(perform(plan, {}, [](const QVariantMap &) { return false; }).value("status"), "error");
        QVERIFY(contents(target).isEmpty());
        bool edited = false;
        const auto interrupted = perform(plan, [&](qint64 done, qint64) {
            if (done > 0 && !edited)
                edited = writeFile(source, "new data");
            return true;
        });
        QVERIFY(edited);
        QCOMPARE(interrupted.value("status"), "error");
        QVERIFY(contents(target).isEmpty());
        QCOMPARE(readFile(source), "new data");

        const auto stale = request("copy", source, target);
        QVERIFY(QFile::rename(source, tree + "/original"));
        QVERIFY(writeFile(source, "new contents"));
        QCOMPARE(perform(stale).value("status"), "error");
        const auto changed = request("move", tree, target);
        QVERIFY(QDir().rename(target, dir.filePath("old")));
        QVERIFY(QDir().mkdir(target));
        QCOMPARE(perform(changed).value("status"), "error");
        QCOMPARE(readFile(source), "new contents");
        QVERIFY(contents(target).isEmpty());
    }

    void raceBeforePublication()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("source");
        const auto target = dir.filePath("target");
        QVERIFY(writeFile(source, "new"));
        bool raced = false;
        auto changeTarget = [&](qint64 done, qint64) {
            if (done > 0 && !raced)
                raced = writeFile(target, "another file");
            return true;
        };
        auto plan = request("copy", source, dir.path(), "target");
        QCOMPARE(perform(plan, changeTarget).value("status"), "error");
        QVERIFY(raced);
        QCOMPARE(readFile(target), "another file");
        QVERIFY(writeFile(target, "old"));
        raced = false;
        plan["decision"] = "replace";
        plan["conflictIdentity"] = describe(target).value("identity");
        QCOMPARE(perform(plan, changeTarget).value("status"), "error");
        QVERIFY(raced);
        QCOMPARE(readFile(target), "another file");
        QCOMPARE(readFile(source), "new");
        QCOMPARE(contents(dir.path()).size(), 2);
    }

    void interruptedStage()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("source");
        QVERIFY(writeFile(source, "new"));
        const auto plan = request("copy", source, dir.path(), "target");
        QVariantMap checkpoint;
        const auto result = perform(plan, {}, [&](const QVariantMap &saved) {
            checkpoint = saved;
            const auto stage = saved.value("stage").toString();
            return QDir().mkdir(stage) && writeFile(stage + "/item", "other");
        });
        QCOMPARE(result.value("status"), "error");
        const auto stage = checkpoint.value("stage").toString();
        QVERIFY(recover(plan, checkpoint).contains(stage));
        QCOMPARE(readFile(stage + "/item"), "other");
        QCOMPARE(readFile(source), "new");
        QVERIFY(!QFile::exists(dir.filePath("target")));
    }

    void changedStagedSize()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("source");
        QVERIFY(writeFile(source, "small"));
        QString stage;
        bool changed = false;
        const auto result = perform(request("copy", source, dir.path(), "target"), [&](qint64 done, qint64 total) {
            if (!changed && total && done == total)
                changed = writeFile(stage + "/item", "larger");
            return true;
        }, [&](const QVariantMap &checkpoint) {
            stage = checkpoint["stage"].toString();
            return true;
        });
        QVERIFY(changed);
        QCOMPARE(result.value("status"), "error");
        QCOMPARE(contents(dir.path()), QStringList{"source"});
        QCOMPARE(readFile(source), "small");
    }

    void fileSizeLimit()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto source = dir.filePath("source");
        const QByteArray data(16384, 'a');
        QVERIFY(writeFile(source, data));
        rlimit previous{};
        QVERIFY(::getrlimit(RLIMIT_FSIZE, &previous) == 0);
        const auto old = std::signal(SIGXFSZ, SIG_IGN);
        QVERIFY(old != SIG_ERR);
        auto restore = qScopeGuard([&] {
            ::setrlimit(RLIMIT_FSIZE, &previous);
            std::signal(SIGXFSZ, old);
        });
        const rlimit limit{128, previous.rlim_max};
        QVERIFY(::setrlimit(RLIMIT_FSIZE, &limit) == 0);
        const auto result = perform(request("copy", source, dir.path(), "target"));
        QVERIFY(::setrlimit(RLIMIT_FSIZE, &previous) == 0);
        QCOMPARE(result.value("status"), "error");
        QCOMPARE(readFile(source), data);
        QCOMPARE(contents(dir.path()), QStringList{"source"});

        // A separate integration run supplies a tiny, private tmpfs. Never
        // exhaust the storage of the machine running the ordinary suite.
        const auto volume = qEnvironmentVariable("FILES_TEST_FULL_DIR");
        if (volume.isEmpty())
            return;
        struct statfs fs{};
        QVERIFY(::statfs(QFile::encodeName(volume).constData(), &fs) == 0);
        QVERIFY(fs.f_type == TMPFS_MAGIC && fs.f_blocks > 0 && fs.f_bsize > 0
            && fs.f_blocks <= 256 * 1024 / fs.f_bsize);
        QTemporaryDir small(QDir(volume).filePath("full-test-XXXXXX"));
        QVERIFY(small.isValid());
        const auto target = small.filePath("target");
        const QByteArray incoming(512 * 1024, 'x');
        QVERIFY(writeFile(source, incoming));
        QVERIFY(writeFile(target, "old"));
        auto plan = request("move", source, small.path(), "target");
        plan["decision"] = "replace";
        plan["conflictIdentity"] = describe(target).value("identity");
        const auto full = perform(plan);
        QCOMPARE(full.value("status"), "error");
        QCOMPARE(full.value("message"), result.value("message"));
        QCOMPARE(readFile(source), incoming);
        QCOMPARE(readFile(target), "old");
        QCOMPARE(contents(small.path()), QStringList{"target"});
    }

    void failedSplit_data()
    {
        QTest::addColumn<int>("error");
        QTest::addColumn<bool>("foreign");
        QTest::newRow("full") << ENOSPC << false;
        QTest::newRow("permissions") << EACCES << false;
        QTest::newRow("changed") << ESTALE << false;
        QTest::newRow("claimed") << EEXIST << true;
    }

    void failedSplit()
    {
        QFETCH(int, error);
        QFETCH(bool, foreign);
        QTemporaryDir dir;
        const auto tree = dir.filePath("tree");
        QVERIFY(QDir().mkdir(tree));
        QVERIFY(writeFile(tree + "/one", "original"));
        QVERIFY(!::link(QFile::encodeName(tree + "/one"), QFile::encodeName(tree + "/two")));
        const auto task = request("copy", tree, dir.path(), "out");
        const auto stage = dir.filePath(".hyprshelld-transfer-" + task["token"].toString());
        faults.hideCount = true;
        faults.splitError = error;
        faults.leaveForeign = foreign;
        const auto result = perform(task);
        QCOMPARE(faults.splitError, 0);
        QCOMPARE(result["status"], "error");
        const auto text = result["message"].toString();
        QVERIFY(text.contains(error == ENOSPC ? "space" : error == EACCES ? "permissions" : "changed"));
        QCOMPARE(QFile::exists(stage), foreign);
        QCOMPARE(text.contains(stage), foreign);
        if (foreign) {
            const auto kept = contents(stage + "/item");
            QCOMPARE(kept.size(), 1);
            QCOMPARE(readFile(stage + "/item/" + kept.first()), "other");
        }
        QCOMPARE(readFile(tree + "/one"), "original");
        QCOMPARE(readFile(tree + "/two"), "original");
    }

    void hardlinksWithCachedAttributes_data()
    {
        QTest::addColumn<bool>("hidden");
        QTest::addColumn<bool>("cached");
        QTest::addColumn<bool>("move");
        QTest::newRow("cached") << false << true << false;
        QTest::newRow("hidden") << true << false << false;
        QTest::newRow("both") << true << true << false;
        QTest::newRow("move") << true << true << true;
    }

    void hardlinksWithCachedAttributes()
    {
        QFETCH(bool, hidden);
        QFETCH(bool, cached);
        QFETCH(bool, move);
        QTemporaryDir dir;
        const auto tree = dir.filePath("tree"), target = dir.filePath("out");
        QVERIFY(QDir().mkpath(tree));
        QVERIFY(QDir().mkpath(target));
        const QByteArray data(400000, 'n');
        QVERIFY(writeFile(tree + "/one", data));
        for (const auto *name : {"/two", "/three"})
            QVERIFY(!::link(QFile::encodeName(tree + "/one"), QFile::encodeName(tree + name)));
        faults.hideCount = hidden;
        faults.cacheLink = cached;
        faults.crossDevice = move;
        qint64 bytes = 0;
        const auto result = perform(request(move ? "move" : "copy", tree, target),
                                    [&](qint64 n, qint64 total) {
            if (n < bytes || total < n)
                return false;
            bytes = n;
            return true;
        });
        faults = {};
        QCOMPARE(result.value("status"), hidden ? "retained" : "done");
        QCOMPARE(result.value("message").toString().contains("independent"), hidden);
        QCOMPARE(bytes, 3 * data.size());
        QCOMPARE(contents(target), QStringList{"tree"});
        for (const auto *name : {"/one", "/two", "/three"}) {
            QCOMPARE(readFile(tree + name), data);
            QCOMPARE(readFile(target + "/tree" + name), data);
        }
        QVERIFY(writeFile(target + "/tree/one", "updated"));
        QCOMPARE(readFile(target + "/tree/two"), hidden ? data : QByteArray("updated"));
    }

    void folderHardlinks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto tree = dir.filePath("tree");
        const auto target = dir.filePath("out");
        const auto first = tree + "/left/note";
        const auto outside = dir.filePath("outside");
        QVERIFY(QDir().mkpath(tree + "/left"));
        QVERIFY(QDir().mkpath(tree + "/right/deeper"));
        QVERIFY(QDir().mkpath(target));
        QVERIFY(writeFile(first, "contents"));
        QVERIFY(writeFile(tree + "/unrelated", "contents"));
        QVERIFY(!::link(QFile::encodeName(first).constData(), QFile::encodeName(outside).constData()));
        for (int i = 0; i < 32; ++i) {
            const auto alias = tree + "/right/deeper/alias-" + QString::number(i);
            QVERIFY(!::link(QFile::encodeName(first).constData(), QFile::encodeName(alias).constData()));
        }

        qint64 bytes = 0;
        const auto result = perform(request("copy", tree, target), [&](qint64 done, qint64 total) {
            if (done < bytes || total < done)
                return false;
            bytes = done;
            return true;
        });
        QCOMPARE(result.value("status"), "done");
        QCOMPARE(bytes, 34 * 8);
        const auto output = target + "/tree/left/note";
        struct stat copied{};
        QVERIFY(!::stat(QFile::encodeName(output).constData(), &copied));
        QCOMPARE(copied.st_nlink, 33u);
        QVERIFY(writeFile(output, "edited"));
        for (int i = 0; i < 32; ++i)
            QCOMPARE(readFile(target + "/tree/right/deeper/alias-" + QString::number(i)), "edited");
        QCOMPARE(readFile(target + "/tree/unrelated"), "contents");
        QCOMPARE(readFile(first), "contents");
        QCOMPARE(readFile(outside), "contents");

        const auto duplicate = perform(request("duplicate", tree, dir.path()));
        QCOMPARE(duplicate.value("status"), "done");
        const auto second = duplicate.value("output").toString();
        QVERIFY(writeFile(second + "/right/deeper/alias-0", "duplicate"));
        QCOMPARE(readFile(second + "/left/note"), "duplicate");
        QCOMPARE(readFile(first), "contents");
        QCOMPARE(readFile(output), "edited");
    }

    void cancelAndRecheckHardlinks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto tree = dir.filePath("tree");
        const auto target = dir.filePath("out");
        QVERIFY(QDir().mkpath(tree));
        QVERIFY(QDir().mkpath(target));
        QVERIFY(writeFile(tree + "/first", "untouched"));
        QVERIFY(!::link(QFile::encodeName(tree + "/first").constData(), QFile::encodeName(tree + "/second").constData()));
        const auto plan = request("copy", tree, target);
        const auto cancelled = perform(plan, [](qint64 done, qint64 total) { return !total || done < total; });
        QCOMPARE(cancelled.value("status"), "cancelled");
        QVERIFY(contents(target).isEmpty());

        QString stage;
        bool changed = false;
        const auto result = perform(plan, [&](qint64 done, qint64 total) {
            if (!changed && total && done == total)
                changed = writeFile(stage + "/item/first", "different contents");
            return true;
        }, [&](const QVariantMap &checkpoint) {
            stage = checkpoint["stage"].toString();
            return true;
        });
        QVERIFY(changed);
        QCOMPARE(result.value("status"), "error");
        QVERIFY(contents(target).isEmpty());
        QCOMPARE(readFile(tree + "/first"), "untouched");
        QCOMPARE(readFile(tree + "/second"), "untouched");
    }

    void crossFilesystemHardlinks()
    {
        QTemporaryDir source, other(QDir::current().filePath("files-links-XXXXXX"));
        QVERIFY(source.isValid() && other.isValid());
        struct stat first{}, second{};
        QVERIFY(!::stat(QFile::encodeName(source.path()).constData(), &first));
        QVERIFY(!::stat(QFile::encodeName(other.path()).constData(), &second));
        if (first.st_dev == second.st_dev)
            QSKIP("A second writable file system is required.");
        const auto tree = source.filePath("tree");
        QVERIFY(QDir().mkpath(tree + "/sub"));
        QVERIFY(writeFile(tree + "/one", "contents"));
        QVERIFY(!::link(QFile::encodeName(tree + "/one").constData(),
                        QFile::encodeName(tree + "/sub/two").constData()));
        const auto moved = perform(request("move", tree, other.path()));
        QCOMPARE(readFile(other.filePath("tree/one")), "contents");
        QCOMPARE(readFile(other.filePath("tree/sub/two")), "contents");
        QCOMPARE(moved.value("status"), "done");
        QVERIFY(!QDir(tree).exists());
        QVERIFY(writeFile(other.filePath("tree/one"), "edited after move"));
        QCOMPARE(readFile(other.filePath("tree/sub/two")), "edited after move");
    }

    void crossFilesystem()
    {
        QTemporaryDir source;
        QVERIFY(source.isValid());
        QTemporaryDir other(QDir::current().filePath("files-transfer-XXXXXX"));
        QVERIFY(other.isValid());
        auto device = [](const QString &path) {
            struct stat info{};
            return ::stat(QFile::encodeName(path).constData(), &info) == 0 ? info.st_dev : dev_t{};
        };
        if (device(source.path()) == device(other.path()))
            QSKIP("A second writable file system is required.");
        const auto tree = source.filePath("tree");
        const auto target = other.filePath("tree");
        QVERIFY(QDir().mkpath(tree + "/sub"));
        const QByteArray data(600000, 'x');
        QVERIFY(writeFile(tree + "/sub/document", data));
        QVERIFY(QFile::link(tree + "/sub/document", tree + "/link"));
        const auto plan = request("move", tree, other.path());
        QCOMPARE(perform(plan, [](qint64 done, qint64) { return done == 0; }).value("status"), "cancelled");
        QCOMPARE(readFile(tree + "/sub/document"), data);
        QVERIFY(contents(other.path()).isEmpty());
        QCOMPARE(perform(plan).value("status"), "done");
        QVERIFY(!QDir(tree).exists());
        QCOMPARE(readFile(target + "/sub/document"), data);
        QVERIFY(QFileInfo(target + "/link").isSymLink());

        if (::geteuid() == 0)
            return;
        const auto keep = source.filePath("retained");
        QVERIFY(writeFile(keep, "retain me"));
        QVERIFY(::chmod(QFile::encodeName(source.path()).constData(), 0500) == 0);
        const auto result = perform(request("move", keep, other.path()));
        QVERIFY(::chmod(QFile::encodeName(source.path()).constData(), 0700) == 0);
        QCOMPARE(result.value("status"), "retained");
        QCOMPARE(readFile(keep), "retain me");
        QCOMPARE(readFile(other.filePath("retained")), "retain me");
    }
};

QTEST_GUILESS_MAIN(TransferEngineTest)
#include "transfer_engine_test.moc"
