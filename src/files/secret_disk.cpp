#include "secret_disk.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QThread>
#include <QUuid>

#include <fcntl.h>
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

Result pending()
{
    return {"pending", {}, QObject::tr("Lock pending. Close open documents and check the storage service.")};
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

struct Mapping {
    QString backing;
    QString clear;
    QString mount;
    dev_t device = 0;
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

    Result shutdown(const QString &expected = {}) const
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

Result open(const QString &image, const QByteArray &passphrase, bool initialize)
{
    Storage storage;
    Mapping state;
    if (passphrase.isEmpty() || !storage.bind(image, true) || !storage.read(state) || !state.backing.isEmpty())
        return pending();
    if (initialize && !image.endsWith("/hyprshelld/secret-folder/setup.luks"))
        return {"locked", {}, QObject::tr("Only a new Secret Folder can be initialized.")};

    const QVariantMap loopOptions{{"no-part-scan", true}};
    const QDBusReply<Path> attached = storage.call(root + "/Manager", manager, "LoopSetup",
        {QVariant::fromValue(QDBusUnixFileDescriptor(storage.image.handle())), loopOptions}, true);
    const auto device = attached.value().path();
    if (!attached.isValid() || device.isEmpty() || device == "/") {
        if (storage.read(state) && state.backing.isEmpty())
            return {"locked", {}, QObject::tr("Could not attach the Secret Folder image. Check storage permissions.")};
        return pending();
    }
    const auto abort = [&] {
        auto result = storage.shutdown(device);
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
    const QVariantMap options{{"fstype", "ext4"}, {"options", "nodev,nosuid,noexec"}};
    const QDBusReply<QString> mounted = storage.call(clear, filesystem, "Mount", {options}, true);
    if (!mounted.isValid() || mounted.value().isEmpty()
        || !storage.waitFor(state, [&] { return state.backing == device && state.clear == clear && state.mount == mounted.value(); })
        || !privateMount(state, initialize))
        return abort();
    return {"open", state.mount, {}};
}

} // namespace HyprShelld::SecretDisk
