#include "secret_disk.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QScopeGuard>
#include <QThread>
#include <QUuid>

#include <fcntl.h>
#include <limits>
#include <linux/magic.h>
#include <sys/resource.h>
#include <sys/vfs.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace HyprShelld::SecretDisk {
namespace {
using Path = QDBusObjectPath;
using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<Path, Interfaces>;
const QString service = QStringLiteral("org.freedesktop.UDisks2");
const QString root = QStringLiteral("/org/freedesktop/UDisks2");
const QString manager = service + ".Manager";
const QString loop = service + ".Loop";
const QString encrypted = service + ".Encrypted";
const QString block = service + ".Block";
const QString filesystem = service + ".Filesystem";
const QString label = QStringLiteral("HyprSecret");
constexpr qint64 MiB = 1024 * 1024;
constexpr qint64 increment = 64 * MiB;

bool published(const QString &path)
{
    return path.endsWith("/hyprshelld/secret-folder/documents.luks");
}

qint64 byteCount(quint64 blocks, quint64 unit)
{
    if (!unit || blocks > quint64(std::numeric_limits<qint64>::max()) / unit)
        return 0;
    return qint64(blocks * unit);
}

bool privateImage(const QString &name, QFile &image, bool write)
{
    if (!QDir::isAbsolutePath(name) || QDir::cleanPath(name) != name || name.contains(QChar::Null)
        || QFileInfo(name).canonicalFilePath() != name)
        return false;
    const auto path = QFile::encodeName(name);
    const int fd = ::open(path.constData(), O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK | (write ? O_RDWR : O_RDONLY));
    if (fd < 0)
        return false;
    if (!image.open(fd, write ? QFile::ReadWrite : QFile::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return false;
    }
    struct stat info{};
    return !::fstat(fd, &info) && S_ISREG(info.st_mode) && info.st_uid == ::geteuid()
        && (info.st_mode & 0777) == 0600 && info.st_nlink == 1;
}

// The loop and LUKS mappings take their size at unlock. Give them a sparse
// address range while detached so later imports need no cached credential.
// The filesystem itself is always bounded by physically reserved space.
void allowGrowth(int fd, qint64 original)
{
    struct statfs type{};
    struct statvfs space{};
    struct rlimit limit{};
    if (::fstatfs(fd, &type) || ::fstatvfs(fd, &space) || ::getrlimit(RLIMIT_FSIZE, &limit))
        return;
    switch (type.f_type) {
    case EXT4_SUPER_MAGIC:
    case BTRFS_SUPER_MAGIC:
    case XFS_SUPER_MAGIC:
    case TMPFS_MAGIC:
    case OVERLAYFS_SUPER_MAGIC:
    case 0x2fc12fc1: // ZFS
        break;
    default:
        return;
    }
    auto size = byteCount(space.f_blocks, space.f_frsize);
    if (limit.rlim_cur < quint64(size))
        size = qint64(limit.rlim_cur);
    // An individual file may be smaller than its host volume.
    for (size -= size % MiB; size > original; size = (size / 2 / MiB) * MiB) {
        if (!::ftruncate(fd, size) || errno != EFBIG)
            break;
    }
}

// Only discard a proven empty tail after detachment. Never shorten a
// filesystem or infer its length from the last nonzero block.
void trimTail(const QFile &held, const QString &path, qint64 boundary)
{
    if (boundary < 64 * MiB || boundary % 512 || boundary >= held.size())
        return;
    QFile writer;
    struct stat a{}, b{};
    if (!privateImage(path, writer, true) || ::fstat(held.handle(), &a) || ::fstat(writer.handle(), &b)
        || a.st_dev != b.st_dev || a.st_ino != b.st_ino || a.st_size != b.st_size || boundary >= b.st_size)
        return;
    if (::lseek(writer.handle(), boundary, SEEK_DATA) < 0 && errno == ENXIO
        && !::ftruncate(writer.handle(), boundary))
        ::fsync(writer.handle());
}

Result pending()
{
    return {"pending", {}, QObject::tr("Lock pending. Close open documents and check the storage service.")};
}

struct Mapping {
    QString backing;
    QString clear;
    QString mount;
    dev_t device = 0;
    qint64 capacity = 0;
#ifdef HYPRSHELLD_SECRET_DISK_TEST
    qint64 available = 0;
#endif
    bool blank = false;
};

QString decoded(QByteArray bytes)
{
    if (bytes.endsWith('\0'))
        bytes.chop(1);
    return bytes.contains('\0') ? QString{} : QFile::decodeName(bytes);
}

// The object manager may be repopulating after a daemon restart. Never
// infer that an image is detached from an incomplete list of objects.
bool detached(const QString &path)
{
#ifdef HYPRSHELLD_SECRET_DISK_TEST
    const QDir devices(QFileInfo(path).absolutePath() + "/devices");
    if (!devices.exists())
        return true;
#else
    const QDir devices("/sys/block");
    if (!devices.isReadable())
        return false;
#endif
    const auto names = devices.entryList({"loop[0-9]*"}, QDir::Dirs);
    const auto image = QFile::encodeName(path);
    for (const auto &name : names) {
        QFile file(devices.filePath(name + "/loop/backing_file"));
        if (!file.open(QFile::ReadOnly)) {
            if (file.exists())
                return false;
            continue;
        }
        auto bytes = file.read(4096);
        if (bytes.endsWith('\n'))
            bytes.chop(1);
        if (bytes == image || bytes == image + " (deleted)")
            return false;
    }
    return true;
}

bool privateMount(const Mapping &mapping, bool initialize = false)
{
    const auto &path = mapping.mount;
    if (path.isEmpty() || path == "/" || QFileInfo(path).canonicalFilePath() != path)
        return false;
    const auto fd = ::open(QFile::encodeName(path).constData(), O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY);
    if (fd < 0)
        return false;
    struct stat st{};
    bool ok = !::fstat(fd, &st) && st.st_dev == mapping.device && st.st_uid == ::geteuid();
#ifndef HYPRSHELLD_SECRET_DISK_TEST
    struct statvfs fs{};
    constexpr unsigned long required = ST_NOEXEC | ST_NODEV | ST_NOSUID;
    ok = ok && !::fstatvfs(fd, &fs) && (fs.f_flag & required) == required;
#endif
    if (ok)
        ok = initialize ? !::fchmod(fd, 0700) : !(st.st_mode & 0077);
    ::close(fd);
    return ok;
}

class Storage {
public:
#ifdef HYPRSHELLD_SECRET_DISK_TEST
    QDBusConnection bus = QDBusConnection::sessionBus();
    const uid_t expectedUid = ::geteuid();
#else
    QDBusConnection bus = QDBusConnection::systemBus();
    const uid_t expectedUid = 0;
#endif
    QString peer;
    QFile image;
    QString path;
    QString uuid;

    Storage()
    {
        qDBusRegisterMetaType<Interfaces>();
        qDBusRegisterMetaType<Objects>();
        qDBusRegisterMetaType<QByteArrayList>();
        if (!bus.interface() || !bus.connectionCapabilities().testFlag(QDBusConnection::UnixFileDescriptorPassing))
            return;
        auto owner = bus.interface()->serviceOwner(service).value();
        if (owner.isEmpty() && bus.interface()->startService(service).isValid())
            owner = bus.interface()->serviceOwner(service).value();
        if (owner.isEmpty())
            return;
        const auto uid = bus.interface()->serviceUid(owner);
        if (uid.isValid() && uid.value() == expectedUid)
            peer = owner;
    }

    QDBusMessage call(const QString &object, const QString &interface, const QString &method,
                      const QVariantList &args = {}, bool interactive = false) const
    {
        auto msg = QDBusMessage::createMethodCall(peer, object, interface, method);
        msg.setArguments(args);
        msg.setInteractiveAuthorizationAllowed(interactive);
        return bus.call(msg, QDBus::Block, interactive ? 120000 : 4000);
    }

    Objects objects() const
    {
        if (peer.isEmpty())
            return {};
        const QDBusReply<Objects> reply = call(root, "org.freedesktop.DBus.ObjectManager", "GetManagedObjects");
        return reply.value();
    }

    bool bind(const QString &name, bool write = false, bool shuttingDown = false)
    {
        if (peer.isEmpty() || !privateImage(name, image, write))
            return false;
        // The public UUID in the LUKS2 binary header identifies this image
        // independently of the loop device number, which can be reused.
        const auto header = image.read(208);
        path = name;
        if (header.size() == 208 && header.first(8) == QByteArrayView("LUKS\xba\xbe\0\x02", 8))
            uuid = QString::fromLatin1(header.sliced(168, 36));
        if (!QUuid(uuid).isNull())
            return image.seek(0);
        // An interrupted create may not have written a full header yet.
        // Only allow proving detachment, never changing a device without an ID.
        uuid.clear();
        return shuttingDown && name.endsWith("/hyprshelld/secret-folder/setup.luks");
    }

    bool read(Mapping &mapping) const
    {
        mapping = {};
        const auto all = objects();
        struct stat held{}, current{};
        if (!all.value(Path(root + "/Manager")).contains(manager)
            || ::fstat(image.handle(), &held) || ::lstat(QFile::encodeName(path).constData(), &current)
            || current.st_dev != held.st_dev || current.st_ino != held.st_ino || held.st_nlink != 1)
            return false;
        for (auto it = all.cbegin(); it != all.cend(); ++it) {
            if (!it->contains(loop))
                continue;
            const auto props = it->value(loop);
            const auto backing = decoded(props.value("BackingFile").toByteArray());
            const auto info = it->value(block);
            if (backing != path) {
                if ((!uuid.isEmpty() && info.value("IdUUID") == uuid) || backing == path + " (deleted)")
                    return false;
                continue;
            }
            if (uuid.isEmpty() || !mapping.backing.isEmpty() || props.value("SetupByUID", -1).toUInt() != ::geteuid()
                || info.value("IdType") != "crypto_LUKS" || info.value("IdVersion") != "2"
                || info.value("IdLabel") != label || info.value("IdUUID") != uuid
                || info.value("Size").toLongLong() != held.st_size)
                return false;
            mapping.backing = it.key().path();
            const auto clear = it->value(encrypted).value("CleartextDevice").value<Path>().path();
            if (clear.isEmpty())
                return false;
            if (clear != "/")
                mapping.clear = clear;
        }
        if (mapping.backing.isEmpty())
            return detached(path);

        // Cross-check both ends of the association. During a udev change the
        // two properties can settle at different times.
        for (auto it = all.cbegin(); it != all.cend(); ++it) {
            if (it->value(block).value("CryptoBackingDevice").value<Path>().path() == mapping.backing
                && it.key().path() != mapping.clear)
                return false;
        }
        if (mapping.clear.isEmpty())
            return true;
        const auto object = all.value(Path(mapping.clear));
        const auto info = object.value(block);
        mapping.device = info.value("DeviceNumber").toULongLong();
        mapping.capacity = info.value("Size").toLongLong();
#ifdef HYPRSHELLD_SECRET_DISK_TEST
        mapping.available = object.value(filesystem).value("TestAvailable").toLongLong();
#endif
        if (!mapping.device || info.value("CryptoBackingDevice").value<Path>().path() != mapping.backing)
            return false;
        mapping.blank = info.value("IdUsage") == "" && info.value("IdType") == ""
            && info.value("IdUUID") == "" && info.value("IdLabel") == ""
            && !object.contains(filesystem) && !object.contains(service + ".PartitionTable");
        if (mapping.blank)
            return true;
        const auto points = object.value(filesystem).value("MountPoints");
        if (info.value("IdUsage") != "filesystem" || info.value("IdType") != "ext4"
            || info.value("IdLabel") != label || !points.isValid())
            return false;
        const auto mounts = qdbus_cast<QByteArrayList>(points);
        if (mounts.isEmpty())
            return true;
        mapping.mount = decoded(mounts.first());
        return mounts.size() == 1 && !mapping.mount.isEmpty();
    }

    template<typename Predicate>
    bool waitFor(Mapping &state, Predicate ready) const
    {
        QElapsedTimer timer;
        timer.start();
        do {
            if (read(state) && ready())
                return true;
            QThread::msleep(50);
        } while (timer.elapsed() < 1000);
        return false;
    }

    qint64 filesystemSize(const Mapping &state) const
    {
        if (state.clear.isEmpty() || state.blank || state.capacity <= 0 || state.capacity >= image.size())
            return 0;
        // UDisks reads this property on demand from the ext4 superblock.
        const QDBusReply<QDBusVariant> reply = call(state.clear, "org.freedesktop.DBus.Properties",
                                                    "Get", {filesystem, QStringLiteral("Size")});
        const auto size = reply.value().variant().toLongLong();
        return size > 0 && size <= state.capacity && !(size % 1024) ? size : 0;
    }

    Result shutdown(const QString &expected = {}, qint64 original = 0) const
    {
        Mapping state;
        if (!read(state) || (!expected.isEmpty() && !state.backing.isEmpty() && expected != state.backing))
            return pending();
        const auto device = state.backing;
        const auto clear = state.clear;
        const QVariantMap options{{"auth.no_user_interaction", true}};
        if (!state.mount.isEmpty()) {
            if (call(clear, filesystem, "Unmount", {options}).type() != QDBusMessage::ReplyMessage
                || !waitFor(state, [&] { return state.mount.isEmpty() && state.backing == device && state.clear == clear; }))
                return pending();
        }
        // Query after unmount, while the decrypted device still exists.
        // The difference between loop and clear sizes includes the LUKS header.
        if (published(path) && !state.clear.isEmpty()) {
            const auto size = filesystemSize(state);
            original = size ? image.size() - state.capacity + size : 0;
        }
        if (!state.clear.isEmpty()) {
            if (call(device, encrypted, "Lock", {options}).type() != QDBusMessage::ReplyMessage
                || !waitFor(state, [&] { return state.clear.isEmpty() && state.backing == device; }))
                return pending();
        }
        if (!state.backing.isEmpty()) {
            if (call(device, loop, "Delete", {options}).type() != QDBusMessage::ReplyMessage
                || !waitFor(state, [&] { return state.backing.isEmpty(); }))
                return pending();
        }
        if (original && published(path))
            trimTail(image, path, original);
        return {"locked", {}, {}};
    }
};
} // namespace

bool available()
{
    const auto info = Storage().objects().value(Path(root + "/Manager")).value(manager);
    return info.value("SupportedFilesystems").toStringList().contains("ext4")
        && info.value("SupportedEncryptionTypes").toStringList().contains("luks2");
}

Result inspect(const QString &image)
{
    Storage storage;
    Mapping state;
    if (!storage.bind(image) || !storage.read(state))
        return pending();
    if (state.backing.isEmpty())
        return {"locked", {}, {}};
    if (privateMount(state))
        return {"open", state.mount, {}};
    return pending();
}

Result close(const QString &image)
{
    Storage storage;
    return storage.bind(image, false, true) ? storage.shutdown() : pending();
}

QString ensureSpace(const QString &image, const QString &mount, qint64 bytes)
{
    const auto invalid = QObject::tr("Cannot verify Secret Folder storage. Refresh and try again.");
    const auto full = QObject::tr("Not enough space to grow Secret Folder. Free disk space and try again.");
    const auto denied = QObject::tr("Could not expand Secret Folder. Check storage permissions and ext4 support, then retry.");
    Storage storage;
    Mapping state;
    if (bytes < 0 || !published(image) || !storage.bind(image, true) || !storage.read(state)
        || mount != state.mount || !privateMount(state))
        return invalid;
    const auto initial = state;
    const auto fd = ::open(QFile::encodeName(mount).constData(), O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY);
    if (fd < 0)
        return invalid;
    const auto guard = qScopeGuard([fd] { ::close(fd); });
    const auto sameMount = [&] {
        return state.mount == mount && state.device == initial.device && state.capacity == initial.capacity
            && state.backing == initial.backing && state.clear == initial.clear && privateMount(state);
    };
    // A second pass can be needed across ext4 block group boundaries.
    for (int attempt = 0; attempt <= 2; ++attempt) {
        struct stat st{};
        struct statvfs fs{};
        if (::fstat(fd, &st) || st.st_dev != state.device || ::fstatvfs(fd, &fs) || !fs.f_frsize)
            return invalid;
#ifdef HYPRSHELLD_SECRET_DISK_TEST
        const auto available = state.available;
#else
        const auto available = byteCount(fs.f_bavail, fs.f_frsize);
#endif
        if (available >= bytes && available - bytes >= MiB)
            return {};
        if (attempt == 2 || bytes > state.capacity || available < 0)
            return full;
        const auto current = storage.filesystemSize(state);
        if (!current || !storage.read(state) || !sameMount())
            return invalid;

        // Leave room for metadata and root-reserved blocks. Only reserve the
        // increment, then verify usable space after the online resize.
        const auto missing = qMax<qint64>(0, bytes - available);
        const auto room = state.capacity - current;
        struct statvfs host{};
        const auto backing = storage.image.handle();
        if (::fstatvfs(backing, &host))
            return invalid;
        const auto free = byteCount(host.f_bavail, host.f_frsize);
        const auto budget = qMin(room, free - increment);
        if (budget <= missing || budget - missing < MiB)
            return available >= bytes ? QString{} : full;
        const auto extra = qMin(budget - missing, missing / 8 + 8 * MiB);
        const auto requested = missing + extra;
        const auto aligned = requested + qMin(budget - requested, (increment - requested % increment) % increment);
        const auto growth = aligned - aligned % 4096;
        if (growth < missing || !growth)
            return full;
        // Never truncate on error. A timeout can mean the daemon is still
        // finishing. On retry read the actual filesystem boundary again.
        const auto offset = storage.image.size() - state.capacity;
        if (offset <= 0)
            return invalid;
        if (::fallocate(backing, 0, offset + current, growth) || ::fsync(backing))
            return errno == ENOSPC || errno == EDQUOT ? full : denied;
        if (!storage.read(state) || !sameMount() || storage.filesystemSize(state) != current)
            return invalid;
        const auto target = current + growth;
        const auto reply = storage.call(state.clear, filesystem, "Resize",
                                        {qulonglong(target), QVariantMap{}}, true);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return denied;
        if (!storage.waitFor(state, [&] { return sameMount() && storage.filesystemSize(state) == target; }))
            return invalid;
    }
    return full;
}

Result open(const QString &image, const QByteArray &passphrase, bool initialize)
{
    Storage storage;
    Mapping state;
    if (passphrase.isEmpty() || !storage.bind(image, true) || !storage.read(state) || !state.backing.isEmpty())
        return pending();
    if (initialize && !image.endsWith("/hyprshelld/secret-folder/setup.luks"))
        return {"locked", {}, QObject::tr("Only a new Secret Folder can be initialized.")};

    const auto original = storage.image.size();
    const bool dynamic = !initialize && published(image);
    if (dynamic)
        allowGrowth(storage.image.handle(), original);
    const QVariantMap loopOptions{{"no-part-scan", true}};
    const QDBusReply<Path> attached = storage.call(root + "/Manager", manager, "LoopSetup",
        {QVariant::fromValue(QDBusUnixFileDescriptor(storage.image.handle())), loopOptions}, true);
    const auto device = attached.value().path();
    if (!attached.isValid() || device.isEmpty() || device == "/") {
        if (storage.read(state) && state.backing.isEmpty()) {
            if (dynamic)
                trimTail(storage.image, image, original);
            return {"locked", {}, QObject::tr("Could not attach the Secret Folder image. Check storage permissions.")};
        }
        return pending();
    }
    const auto abort = [&] {
        auto result = storage.shutdown(device, dynamic ? original : 0);
        if (result.state == "locked")
            result.error = QObject::tr("Could not open Secret Folder. Check the password and storage permissions.");
        return result;
    };
    if (!storage.waitFor(state, [&] { return state.backing == device && state.clear.isEmpty(); }))
        return abort();
    const QVariantMap credentials{{"keyfile_contents", passphrase}};
    const QDBusReply<Path> unlocked = storage.call(device, encrypted, "Unlock", {QString{}, credentials}, true);
    const auto clear = unlocked.value().path();
    if (!unlocked.isValid() || clear.isEmpty() || clear == "/"
        || !storage.waitFor(state, [&] { return state.backing == device && state.clear == clear; }))
        return abort();
    if (initialize) {
        if (!state.blank)
            return abort();
        const QVariantMap options{{"take-ownership", true}, {"label", label}};
        if (storage.call(clear, block, "Format", {QStringLiteral("ext4"), options}, true).type() != QDBusMessage::ReplyMessage
            || !storage.waitFor(state, [&] { return state.backing == device && state.clear == clear && !state.blank; }))
            return abort();
    }
    if (state.blank || !state.mount.isEmpty())
        return abort();
    if (dynamic) {
        const auto size = storage.filesystemSize(state);
        const auto offset = storage.image.size() - state.capacity;
        // Backups may contain holes where ext4 had unwritten blocks. Restore
        // the reservation before allowing any writes to the filesystem.
        if (!size || offset <= 0 || size > original - offset
            || ::fallocate(storage.image.handle(), 0, 0, offset + size)
            || ::fsync(storage.image.handle())) {
            auto result = abort();
            if (result.state == "locked")
                result.error = QObject::tr("Could not verify or reserve space for Secret Folder. Check storage and free space.");
            return result;
        }
    }
    const QVariantMap options{{"fstype", "ext4"}, {"options", "nodev,nosuid,noexec"}};
    const QDBusReply<QString> mounted = storage.call(clear, filesystem, "Mount", {options}, true);
    if (!mounted.isValid() || mounted.value().isEmpty()
        || !storage.waitFor(state, [&] { return state.backing == device && state.clear == clear && state.mount == mounted.value(); })
        || !privateMount(state, initialize))
        return abort();
    return {"open", state.mount, {}};
}

} // namespace HyprShelld::SecretDisk
