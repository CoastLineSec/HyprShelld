#include "files/secret_disk.h"
#include "files/secret_folder.h"
#include "files/secret_volume.h"
#include "files/file_preferences.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusUnixFileDescriptor>
#include <QDBusVirtualObject>
#include <QDesktopServices>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <future>
#include <sys/stat.h>
#include <unistd.h>

#ifndef HYPRSHELLD_SECRET_DISK_TEST
#error Secret disk tests require the private bus build
#endif

namespace Disk = HyprShelld::SecretDisk;

namespace {
constexpr qint64 MiB = 1024 * 1024;
constexpr qint64 headerBytes = 16 * MiB;
using Path = QDBusObjectPath;
using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<Path, Interfaces>;
const QString service = QStringLiteral("org.freedesktop.UDisks2");
const QString root = QStringLiteral("/org/freedesktop/UDisks2");
const Path manager(root + "/Manager");
const Path loop(root + "/block_devices/loop123");
const Path clear(root + "/block_devices/dm_321");

template<typename Function>
auto run(Function function)
{
    auto result = std::async(std::launch::async, function);
    if (!QTest::qWaitFor([&] { return result.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready; }, 8000))
        qFatal("Timeout waiting for the private storage service");
    return result.get();
}

class FakeStorage final : public QDBusVirtualObject {
public:
    QString image, mount, uuid;
    QByteArray key = QUuid::createUuid().toRfc4122() + '\0' + QUuid::createUuid().toRfc4122();
    bool attached = false, unlocked = false, formatted = false, mounted = false;
    bool busy = false, hold = false, mismatch = false;
    qint64 fsBytes = 48 * MiB;
    qint64 used = 0;
    bool denied = false, uncertain = false, unknown = false;
    QStringList changes;
    bool unexpected = false, readHeader = false;

    Objects objects() const
    {
        Objects all;
        all[manager][service + ".Manager"] = {{"SupportedFilesystems", QStringList{"ext4"}},
                                            {"SupportedEncryptionTypes", QStringList{"luks2"}}};
        if (attached) {
            all[loop][service + ".Loop"] = {{"BackingFile", QFile::encodeName(image) + '\0'}, {"SetupByUID", ::geteuid()}};
            all[loop][service + ".Block"] = {{"IdType", "crypto_LUKS"}, {"IdVersion", "2"}, {"IdLabel", "HyprSecret"},
                                            {"IdUUID", uuid}, {"Size", QFileInfo(image).size()}};
            all[loop][service + ".Encrypted"] = {{"CleartextDevice", QVariant::fromValue(unlocked ? clear : Path("/"))}};
        }
        if (unlocked) {
            struct stat st{};
            ::stat(QFile::encodeName(mount).constData(), &st);
            all[clear][service + ".Block"] = {
                {"Size", qulonglong(QFileInfo(image).size() - headerBytes)},
                {"DeviceNumber", qulonglong(st.st_dev)}, {"CryptoBackingDevice", QVariant::fromValue(mismatch ? Path("/") : loop)},
                {"IdUsage", formatted ? "filesystem" : ""}, {"IdType", formatted ? "ext4" : ""},
                {"IdUUID", formatted ? "fixture" : ""}, {"IdLabel", formatted ? "HyprSecret" : ""}};
            if (formatted) {
                QByteArrayList paths;
                if (mounted)
                    paths.append(QFile::encodeName(mount) + '\0');
                all[clear][service + ".Filesystem"] = {
                    {"MountPoints", QVariant::fromValue(paths)}, {"TestAvailable", fsBytes - used}};
            }
        }
        return all;
    }

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &msg, const QDBusConnection &bus) override
    {
        const auto method = msg.member();
        const auto args = msg.arguments();
        const auto reply = [&](const QVariantList &args = {}) { return bus.send(msg.createReply(args)); };
        const auto fail = [&] { return bus.send(msg.createErrorReply(QDBusError::Failed, "PRIVATE_ERROR")); };
        if (method == "GetManagedObjects")
            return reply({QVariant::fromValue(objects())});
        if (method == "Get" && msg.interface() == "org.freedesktop.DBus.Properties" && msg.path() == clear.path()
            && unlocked && formatted && args == QVariantList({service + ".Filesystem", "Size"})) {
            return reply({QVariant::fromValue(QDBusVariant(qulonglong(unknown ? 0 : fsBytes)))});
        }
        changes.append(method);
        const auto options = qdbus_cast<QVariantMap>(args.last());
        if (method == "LoopSetup" && msg.path() == manager.path() && !attached) {
            const auto fd = args[0].value<QDBusUnixFileDescriptor>();
            if (readHeader) {
                image = QFile::symLinkTarget(QString("/proc/self/fd/%1").arg(fd.fileDescriptor()));
                QFile file(image);
                if (!file.open(QIODevice::ReadOnly))
                    return fail();
                uuid = QString::fromLatin1(file.read(208).sliced(168, 36));
            }
            struct stat have{}, wanted{};
            unexpected |= ::fstat(fd.fileDescriptor(), &have) || ::stat(QFile::encodeName(image), &wanted)
                || have.st_dev != wanted.st_dev || have.st_ino != wanted.st_ino || !options.value("no-part-scan").toBool();
            attached = true;
            return reply({QVariant::fromValue(loop)});
        }
        if (method == "Unlock" && msg.path() == loop.path() && attached && !unlocked) {
            unexpected |= !args[0].toString().isEmpty();
            if (options.value("keyfile_contents").toByteArray() != key)
                return fail();
            unlocked = true;
            return reply({QVariant::fromValue(clear)});
        }
        if (method == "Format" && msg.path() == clear.path() && unlocked && !formatted) {
            unexpected |= args[0] != "ext4" || !options.value("take-ownership").toBool() || options.value("label") != "HyprSecret";
            fsBytes = QFileInfo(image).size() - headerBytes;
            formatted = true;
            return reply();
        }
        if (method == "Mount" && msg.path() == clear.path() && formatted && unlocked && !mounted) {
            unexpected |= options.value("options") != "nodev,nosuid,noexec";
            mounted = true;
            return reply({mount});
        }
        if (method == "Resize" && msg.path() == clear.path() && msg.interface() == service + ".Filesystem"
            && unlocked && mounted && formatted) {
            const auto size = args.first().toLongLong();
            struct stat st{};
            unexpected |= args.first().typeId() != QMetaType::ULongLong || !options.isEmpty()
                || !msg.isInteractiveAuthorizationAllowed() || size <= fsBytes
                || ::stat(QFile::encodeName(image).constData(), &st) || size > st.st_size - headerBytes
                || st.st_blocks * 512 < size + headerBytes;
            if (denied)
                return fail();
            fsBytes = size;
            return uncertain ? fail() : reply();
        }
        unexpected |= options.contains("force") || options.contains("lazy") || msg.isInteractiveAuthorizationAllowed();
        if (method == "Unmount" && msg.path() == clear.path() && mounted) {
            if (busy)
                return fail();
            mounted = false;
            return reply();
        }
        if (method == "Lock" && msg.path() == loop.path() && unlocked && !mounted) {
            if (!hold)
                unlocked = false;
            return reply();
        }
        if (method == "Delete" && msg.path() == loop.path() && !unlocked && attached) {
            attached = false;
            return reply();
        }
        unexpected = true;
        return fail();
    }
};
} // namespace

class SecretDiskTest final : public QObject {
    Q_OBJECT
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "mock-storage");
    QTemporaryDir directory;
    FakeStorage disks;
    QList<QUrl> requested;
    Q_INVOKABLE void openDocument(const QUrl &url) { requested.append(url); }

    Disk::Result unlock(bool initialize = false)
    {
        return run([&] { return Disk::open(disks.image, disks.key, initialize); });
    }
    Disk::Result lock() { return run([&] { return Disk::close(disks.image); }); }
    Disk::Result inspect() { return run([&] { return Disk::inspect(disks.image); }); }

private slots:
    void initTestCase()
    {
        QVERIFY(directory.isValid());
        QVERIFY(bus.interface());
        QCOMPARE(bus.interface()->activatableServiceNames().value(), QStringList{"org.freedesktop.DBus"});
        QVERIFY(bus.registerVirtualObject(root, &disks, QDBusConnection::SubPath));
        QVERIFY(bus.registerService(service));
        disks.mount = directory.filePath("mount");
        disks.image = directory.filePath("hyprshelld/secret-folder/setup.luks");
        disks.uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QVERIFY(QDir().mkpath(disks.mount));
        QVERIFY(QDir().mkpath(QFileInfo(disks.image).absolutePath()));
        QByteArray header(208, '\0');
        header.replace(0, 8, QByteArray("LUKS\xba\xbe\0\x02", 8));
        header.replace(168, 36, disks.uuid.toLatin1());
        QFile file(disks.image);
        QVERIFY(file.open(QFile::WriteOnly));
        QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner));
        QCOMPARE(file.write(header), header.size());
    }

    void init()
    {
        disks.fsBytes = 48 * MiB;
        disks.used = 0;
        disks.unknown = disks.denied = disks.uncertain = false;
        disks.changes.clear();
        disks.attached = disks.unlocked = disks.formatted = disks.mounted = false;
        disks.unexpected = disks.busy = disks.hold = disks.mismatch = false;
    }
    void cleanup() { QVERIFY(!disks.unexpected); }

    void lifecycle()
    {
        QVERIFY(run([] { return Disk::available(); }));
        QCOMPARE(inspect().state, "locked");
        const auto result = unlock(true);
        QCOMPARE(result.state, "open");
        QCOMPARE(result.mount, disks.mount);
        QCOMPARE(inspect().state, "open");
        QCOMPARE(lock().state, "locked");
        QCOMPARE(unlock().state, "open");
        QCOMPARE(lock().state, "locked");
        QCOMPARE(disks.changes.count("Format"), 1);
        QCOMPARE(disks.changes.count("Lock"), 2);
        QVERIFY(!disks.attached);
    }

    void noReformat()
    {
        QCOMPARE(unlock().state, "locked");
        disks.formatted = true;
        QVERIFY(!unlock(true).error.isEmpty());
        QVERIFY(!disks.changes.contains("Format"));
        QVERIFY(!disks.attached);
        const auto existing = directory.filePath("documents.luks");
        QVERIFY(QFile::copy(disks.image, existing));
        disks.changes.clear();
        QVERIFY(!run([&] { return Disk::open(existing, disks.key, true); }).error.isEmpty());
        QVERIFY(disks.changes.isEmpty());
    }

    void wrongPassword()
    {
        disks.formatted = true;
        const auto result = run([&] { return Disk::open(disks.image, QUuid::createUuid().toRfc4122(), false); });
        QCOMPARE(result.state, "locked");
        QVERIFY(!result.error.isEmpty() && !result.error.contains("PRIVATE_ERROR"));
        QVERIFY(!disks.attached);
        QCOMPARE(disks.changes, QStringList({"LoopSetup", "Unlock", "Delete"}));
    }

    void busyAndDelayedLock()
    {
        QCOMPARE(unlock(true).state, "open");
        disks.busy = true;
        QCOMPARE(lock().state, "pending");
        QVERIFY(disks.mounted && disks.unlocked);
        QVERIFY(!disks.changes.contains("Lock"));
        disks.busy = false;
        disks.hold = true;
        QCOMPARE(lock().state, "pending");
        QVERIFY(!disks.mounted && disks.unlocked);
        QVERIFY(!disks.changes.contains("Delete"));
        disks.hold = false;
        QCOMPARE(lock().state, "locked");
        QVERIFY(!disks.attached);
    }

    void incompleteInventory()
    {
        const auto dir = QFileInfo(disks.image).absolutePath() + "/devices/loop10/loop";
        QVERIFY(QDir().mkpath(dir));
        QFile backing(dir + "/backing_file");
        QVERIFY(backing.open(QFile::WriteOnly));
        QVERIFY(backing.write(QFile::encodeName(disks.image) + '\n') > 0);
        backing.close();
        QCOMPARE(inspect().state, "pending");
        QCOMPARE(lock().state, "pending");
        QVERIFY(disks.changes.isEmpty());
        QVERIFY(backing.remove());
        QCOMPARE(inspect().state, "locked");
    }

    void interruptedCreate()
    {
        QTemporaryDir tmp;
        const auto stage = tmp.filePath("hyprshelld/secret-folder/setup.luks");
        QVERIFY(QDir().mkpath(QFileInfo(stage).absolutePath()));
        QFile file(stage);
        QVERIFY(file.open(QFile::WriteOnly));
        QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner));
        file.close();
        QCOMPARE(run([&] { return Disk::close(stage); }).state, "locked");
        QCOMPARE(run([&] { return Disk::open(stage, disks.key, true); }).state, "pending");
        QVERIFY(disks.changes.isEmpty());
    }

    void unrelatedMapping()
    {
        disks.attached = disks.unlocked = disks.mismatch = true;
        QCOMPARE(lock().state, "pending");
        QCOMPARE(inspect().state, "pending");
        QCOMPARE(unlock(true).state, "pending");
        QVERIFY(disks.changes.isEmpty());
    }

    void growth()
    {
        const auto original = disks.image;
        const auto restore = qScopeGuard([&] { disks.image = original; });
        disks.image = directory.filePath("hyprshelld/secret-folder/documents.luks");
        QVERIFY(QFile::copy(original, disks.image));
        QVERIFY(QFile::resize(disks.image, 64 * MiB));
        disks.formatted = true;
        QCOMPARE(unlock().state, "open");
        QVERIFY(QFileInfo(disks.image).size() >= 512 * MiB);
        const auto reserve = [&](qint64 bytes) {
            return run([&] { return Disk::ensureSpace(disks.image, disks.mount, bytes); });
        };
        QVERIFY(reserve(MiB).isEmpty());
        QVERIFY(!disks.changes.contains("Resize"));
        QVERIFY(!reserve(std::numeric_limits<qint64>::max()).isEmpty());
        disks.mismatch = true;
        QVERIFY(!reserve(50 * MiB).isEmpty());
        disks.mismatch = false;
        disks.unknown = true;
        QVERIFY(!reserve(50 * MiB).isEmpty());
        disks.unknown = false;
        QVERIFY(!disks.changes.contains("Resize"));
        disks.denied = true;
        QVERIFY(!reserve(50 * MiB).isEmpty());
        QCOMPARE(disks.fsBytes, 48 * MiB);
        disks.denied = false;
        disks.uncertain = true;
        QVERIFY(!reserve(50 * MiB).isEmpty());
        QVERIFY(disks.fsBytes >= 50 * MiB);
        disks.uncertain = false;
        QVERIFY(reserve(50 * MiB).isEmpty());
        QCOMPARE(disks.changes.count("Resize"), 2);
        disks.used = disks.fsBytes - 2 * MiB;
        QVERIFY(reserve(5 * MiB).isEmpty());
        QCOMPARE(disks.changes.count("Resize"), 3);
        const auto grown = disks.fsBytes + headerBytes;
        QVERIFY(grown > 64 * MiB);
        QCOMPARE(lock().state, "locked");
        QCOMPARE(QFileInfo(disks.image).size(), grown);
        QCOMPARE(unlock().state, "open");
        QVERIFY(reserve(5 * MiB).isEmpty());
        QCOMPARE(disks.changes.count("Resize"), 3);
        // Refuse to shorten the detached file when unexpected data exists
        // beyond the verified filesystem boundary.
        QFile file(disks.image);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.seek(grown + MiB));
        QCOMPARE(file.write("keep"), 4);
        file.close();
        QCOMPARE(lock().state, "locked");
        QVERIFY(QFileInfo(disks.image).size() > grown + MiB);
        QVERIFY(!disks.changes.contains("Format"));
    }

    void controller()
    {
        using namespace HyprShelld;
        qputenv("XDG_DATA_HOME", directory.filePath("data").toUtf8());
        qputenv("XDG_CONFIG_HOME", directory.filePath("config").toUtf8());
        qputenv("XDG_RUNTIME_DIR", directory.path().toUtf8());
        disks.readHeader = true;
        disks.key = SecretVolume::recoveryKey().toLatin1();
        const auto password = QString::fromLatin1(disks.key);
        FilePreferences prefs;
        QDesktopServices::setUrlHandler("file", this, "openDocument");
        const auto removeHandler = qScopeGuard([] { QDesktopServices::unsetUrlHandler("file"); });
        SecretFolder vault(&prefs);
        vault.setDesktopVisible(true);
        QVERIFY(!prefs.values()["secretEnabled"].toBool());
        QVERIFY(!prefs.values()["secretSidebar"].toBool());
        QVERIFY(vault.generateRecovery().isEmpty());
        QVERIFY(prefs.apply({{"secretEnabled", true}}));
        QTRY_VERIFY_WITH_TIMEOUT(!vault.busy(), 15000);
        QVERIFY(vault.available());
        const auto recovery = vault.generateRecovery();
        QVERIFY(!recovery.isEmpty());
        vault.create(password, {}, false);
        QVERIFY(!vault.busy() && !vault.error().isEmpty());
        vault.create(password, recovery, false);
        QTRY_VERIFY_WITH_TIMEOUT(!vault.busy(), 60000);
        QCOMPARE(vault.state(), "locked");
        QVERIFY(!disks.attached);
        QCOMPARE(disks.fsBytes + headerBytes, 512 * MiB);
        vault.unlock(password, false);
        QTRY_VERIFY_WITH_TIMEOUT(!vault.busy(), 30000);
        QCOMPARE(vault.state(), "open");
        QFile outside(directory.filePath("outside.txt"));
        QVERIFY(outside.open(QIODevice::WriteOnly));
        QCOMPARE(outside.write("test"), 4);
        outside.close();
        vault.importFile(QUrl::fromLocalFile(outside.fileName()));
        QTRY_VERIFY(!vault.busy());
        QCOMPARE(vault.items().size(), 1);
        QVERIFY(outside.exists());
        vault.openFile("outside.txt");
        QTRY_VERIFY(!vault.busy());
        QVERIFY2(vault.error().isEmpty(), qPrintable(vault.error()));
        // Hand the private URL to the desktop directly. A detached scope can
        // hold this mount open past Files' final lock attempt.
        QCOMPARE(requested, QList<QUrl>{QUrl::fromLocalFile(disks.mount + "/outside.txt")});
        vault.openFile("missing.txt");
        QTRY_VERIFY(!vault.busy());
        QVERIFY(!vault.error().isEmpty());
        QCOMPARE(requested.size(), 1);
        QVERIFY(!disks.changes.contains("Resize"));
        disks.used = disks.fsBytes - 1024;
        QFile large(directory.filePath("large.txt"));
        QVERIFY(large.open(QIODevice::WriteOnly));
        QVERIFY(large.resize(3 * MiB));
        large.close();
        disks.denied = true;
        vault.importFile(QUrl::fromLocalFile(large.fileName()));
        QTRY_VERIFY(!vault.busy());
        QVERIFY(!vault.error().isEmpty());
        QCOMPARE(vault.items().size(), 1);
        QVERIFY(!QFileInfo::exists(disks.mount + "/large.txt"));
        disks.denied = false;
        vault.importFile(QUrl::fromLocalFile(large.fileName()));
        QTRY_VERIFY(!vault.busy());
        QVERIFY(vault.error().isEmpty());
        QCOMPARE(vault.items().size(), 2);
        QCOMPARE(disks.changes.count("Resize"), 2);
        QCOMPARE(disks.changes.count("Unlock"), 2);
        QVERIFY(disks.fsBytes + headerBytes > 512 * MiB);
        const auto grown = disks.fsBytes + headerBytes;
        disks.busy = true;
        requested.clear();
        vault.openFile("outside.txt");
        QVERIFY(vault.busy());
        vault.setDesktopVisible(false);
        QCOMPARE(vault.state(), "pending");
        QVERIFY(vault.items().isEmpty());
        QTRY_VERIFY(!vault.busy());
        QVERIFY(disks.mounted);
        QVERIFY(requested.isEmpty());
        const auto moved = disks.image + ".moved";
        QVERIFY(QFile::rename(disks.image, moved));
        vault.lock();
        QTRY_VERIFY(!vault.busy());
        QCOMPARE(vault.state(), "pending");
        QVERIFY(QFile::rename(moved, disks.image));
        disks.busy = false;
        QTRY_COMPARE_WITH_TIMEOUT(vault.state(), "locked", 10000);
        QVERIFY(!disks.attached);
        vault.unlock(password, false);
        QVERIFY(!vault.busy() && !vault.error().isEmpty());
        vault.setDesktopVisible(true);
        const auto copy = QUrl::fromLocalFile(directory.filePath("backup.luks"));
        vault.backup(copy);
        QTRY_VERIFY_WITH_TIMEOUT(!vault.busy(), 10000);
        QVERIFY(vault.error().isEmpty());
        QCOMPARE(QFileInfo(copy.toLocalFile()).size(), grown);
        vault.removeVault(password, false, {});
        QVERIFY(!vault.busy() && !vault.error().isEmpty());
        vault.removeVault(password, false, "DELETE");
        QTRY_VERIFY_WITH_TIMEOUT(!vault.busy(), 30000);
        QCOMPARE(vault.state(), "absent");
        vault.restoreBackup(copy, recovery);
        QTRY_VERIFY_WITH_TIMEOUT(!vault.busy(), 30000);
        QCOMPARE(vault.state(), "locked");
        disks.key = recovery.toLatin1();
        vault.unlock(recovery, true);
        QTRY_VERIFY_WITH_TIMEOUT(!vault.busy(), 30000);
        QCOMPARE(vault.state(), "open");
        QVERIFY(prefs.apply({{"secretEnabled", false}}));
        QVERIFY(vault.items().isEmpty());
        QTRY_COMPARE(vault.state(), "locked");
        QVERIFY(!disks.attached);
        QCOMPARE(disks.changes.count("Format"), 1);
        QCOMPARE(QFileInfo(disks.image).size(), grown);
    }
};

QTEST_GUILESS_MAIN(SecretDiskTest)
#include "secret_disk_test.moc"
