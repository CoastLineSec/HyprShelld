#include <gio/gio.h>

#include "files/storage_locations.h"
#include "files/share_pins.h"
#include "settings/network_credentials.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>

using namespace HyprShelld;

namespace {

// Supply a virtual SMB backend and volume monitor so the tests never
// enumerate the real network, unlock storage or use actual credentials.
QByteArray mountPath;
std::atomic_bool listed{false};
std::atomic_int scans{0};
int mounts = 0;
bool guest = false;
bool mounted = false;
bool busy = false;
bool ejected = false;
bool reject = false;
bool alreadyMounted = false;
QByteArray fixedUser;
QByteArray expected;

void reply(GMountOperation *op, GMountOperationResult result, gpointer data)
{
    auto *task = G_TASK(data);
    if (result != G_MOUNT_OPERATION_HANDLED) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_CANCELLED, "Cancelled");
    } else if (g_mount_operation_get_password_save(op) != G_PASSWORD_SAVE_NEVER) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "Unexpected persistence");
    } else if (alreadyMounted) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_ALREADY_MOUNTED, "Already mounted");
    } else if (reject || (!expected.isEmpty() && expected != g_mount_operation_get_password(op))) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED, "Denied");
    } else {
        guest = g_mount_operation_get_anonymous(op);
        if (G_IS_VOLUME(g_task_get_source_object(task)))
            mounted = true;
        g_task_return_boolean(task, true);
    }
    g_object_unref(task);
}

void ask(gpointer source, GMountOperation *op, GCancellable *cancel,
         GAsyncReadyCallback callback, gpointer data, bool volume)
{
    ++mounts;
    auto *task = g_task_new(source, cancel, callback, data);
    g_signal_connect(op, "reply", G_CALLBACK(reply), task);
    int flags = G_ASK_PASSWORD_NEED_PASSWORD;
    if (!volume)
        flags |= G_ASK_PASSWORD_NEED_DOMAIN | G_ASK_PASSWORD_NEED_USERNAME | G_ASK_PASSWORD_ANONYMOUS_SUPPORTED;
    if (!fixedUser.isEmpty())
        flags &= ~G_ASK_PASSWORD_NEED_USERNAME;
    g_signal_emit_by_name(op, "ask-password", "Untrusted prompt", fixedUser.constData(), "", flags);
}

struct Node { const char *name; const char *target; };
constexpr Node servers[] = {{"Home NAS", "smb://home.local/"},
                            {"Duplicate", "smb://home.local/"},
                            {"Home NAS", "smb://other.local/"},
                            {"Ignored", "sftp://other.local/"},
                            {"Private", "smb://user@private.local/"}, {}};
constexpr Node shares[] = {{"Photos", "smb://home.local/Photos"},
                           {"Personal", "smb://home.local/Personal%20Files/"},
                           {"Another host", "smb://other.local/Music"},
                           {"Ignored", "smb://home.local/IPC$"}, {}};

struct Listing { GFileEnumerator base; const Node *next; };
struct ListingClass { GFileEnumeratorClass base; };
G_DEFINE_TYPE(Listing, listing, G_TYPE_FILE_ENUMERATOR)
void listing_init(Listing *) {}
void listing_class_init(ListingClass *klass)
{
    auto *impl = G_FILE_ENUMERATOR_CLASS(klass);
    impl->next_file = [](GFileEnumerator *entry, GCancellable *, GError **) -> GFileInfo * {
        auto *list = reinterpret_cast<Listing *>(entry);
        if (!list->next->name)
            return nullptr;
        auto *info = g_file_info_new();
        g_file_info_set_display_name(info, list->next->name);
        g_file_info_set_attribute_string(info, G_FILE_ATTRIBUTE_STANDARD_TARGET_URI, list->next->target);
        ++list->next;
        return info;
    };
    impl->close_fn = [](GFileEnumerator *, GCancellable *, GError **) -> gboolean { return true; };
}

struct Location { GObject base; bool network; };
struct LocationClass { GObjectClass base; };
void fileInterface(GFileIface *iface)
{
    iface->enumerate_children = [](GFile *file, const char *, GFileQueryInfoFlags, GCancellable *, GError **error) {
        ++scans;
        const auto network = reinterpret_cast<Location *>(file)->network;
        if (!network && !listed) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_MOUNTED, "Mount needed");
            return static_cast<GFileEnumerator *>(nullptr);
        }
        auto *list = static_cast<Listing *>(g_object_new(listing_get_type(), "container", file, nullptr));
        list->next = network ? servers : shares;
        return G_FILE_ENUMERATOR(list);
    };
    iface->mount_enclosing_volume = [](GFile *file, GMountMountFlags, GMountOperation *op,
                                       GCancellable *cancel, GAsyncReadyCallback callback, gpointer data) {
        ask(file, op, cancel, callback, data, false);
    };
    iface->mount_enclosing_volume_finish = [](GFile *, GAsyncResult *result, GError **error) -> gboolean {
        const auto ok = g_task_propagate_boolean(G_TASK(result), error);
        if (ok)
            listed = true;
        return ok;
    };
    iface->get_path = [](GFile *) { return g_strdup(mountPath.constData()); };
}
G_DEFINE_TYPE_WITH_CODE(Location, location, G_TYPE_OBJECT, G_IMPLEMENT_INTERFACE(G_TYPE_FILE, fileInterface))
void location_init(Location *) {}
void location_class_init(LocationClass *) {}

GFile *lookup(GVfs *, const gchar *uri, gpointer)
{
    auto *item = static_cast<Location *>(g_object_new(location_get_type(), nullptr));
    item->network = g_str_has_prefix(uri, "network://");
    return G_FILE(item);
}

struct Disk { GObject base; };
struct DiskClass { GObjectClass base; };
void mountInterface(GMountIface *iface)
{
    iface->get_default_location = [](GMount *) { return g_file_new_for_path(mountPath.constData()); };
    iface->can_unmount = [](GMount *) -> gboolean { return true; };
    iface->can_eject = iface->can_unmount;
    iface->unmount_with_operation = [](GMount *mount, GMountUnmountFlags flags, GMountOperation *,
                                       GCancellable *cancel, GAsyncReadyCallback callback, gpointer data) {
        g_autoptr(GTask) task = g_task_new(mount, cancel, callback, data);
        if (busy || flags != G_MOUNT_UNMOUNT_NONE)
            g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_BUSY, "Busy");
        else
            g_task_return_boolean(task, true);
    };
    iface->eject_with_operation = iface->unmount_with_operation;
    iface->unmount_with_operation_finish = [](GMount *, GAsyncResult *result, GError **error) -> gboolean {
        if (!g_task_propagate_boolean(G_TASK(result), error))
            return false;
        mounted = false;
        return true;
    };
    iface->eject_with_operation_finish = [](GMount *, GAsyncResult *result, GError **error) -> gboolean {
        if (!g_task_propagate_boolean(G_TASK(result), error))
            return false;
        ejected = true;
        mounted = false;
        return true;
    };
}

void volumeInterface(GVolumeIface *iface)
{
    iface->get_identifier = [](GVolume *, const char *) { return g_strdup("/dev/fixture"); };
    iface->get_drive = [](GVolume *) -> GDrive * { return nullptr; };
    iface->get_mount = [](GVolume *disk) -> GMount * { return mounted ? G_MOUNT(g_object_ref(disk)) : nullptr; };
    iface->get_name = [](GVolume *) { return g_strdup("Fixture volume"); };
    iface->can_mount = [](GVolume *) -> gboolean { return !mounted; };
    iface->can_eject = [](GVolume *) -> gboolean { return false; };
    iface->mount_fn = [](GVolume *disk, GMountMountFlags, GMountOperation *op, GCancellable *cancel,
                         GAsyncReadyCallback callback, gpointer data) { ask(disk, op, cancel, callback, data, true); };
    iface->mount_finish = [](GVolume *, GAsyncResult *result, GError **error) {
        return g_task_propagate_boolean(G_TASK(result), error);
    };
}

G_DEFINE_TYPE_WITH_CODE(Disk, disk, G_TYPE_OBJECT,
                        G_IMPLEMENT_INTERFACE(G_TYPE_VOLUME, volumeInterface)
                        G_IMPLEMENT_INTERFACE(G_TYPE_MOUNT, mountInterface))
void disk_init(Disk *) {}
void disk_class_init(DiskClass *) {}

struct Monitor { GNativeVolumeMonitor base; };
struct MonitorClass { GNativeVolumeMonitorClass base; };
G_DEFINE_TYPE(Monitor, monitor, G_TYPE_NATIVE_VOLUME_MONITOR)
void monitor_init(Monitor *) {}
void monitor_class_init(MonitorClass *klass)
{
    auto *iface = G_VOLUME_MONITOR_CLASS(klass);
    iface->is_supported = []() -> gboolean { return true; };
    iface->get_volumes = [](GVolumeMonitor *) -> GList * {
        return ejected ? nullptr : g_list_append(nullptr, g_object_new(disk_get_type(), nullptr));
    };
    iface->get_mounts = [](GVolumeMonitor *) -> GList * { return nullptr; };
    iface->get_connected_drives = iface->get_mounts;
}

} // namespace

class StorageLocationsTest final : public QObject {
    Q_OBJECT
    QTemporaryDir path;

private slots:
    void initTestCase()
    {
        QVERIFY(path.isValid());
        mountPath = QFile::encodeName(path.path());
        qputenv("XDG_STATE_HOME", mountPath + "/state");
        qputenv("GIO_USE_VFS", "local");
        qputenv("GIO_USE_VOLUME_MONITOR", "fixture");
        qputenv("GIO_MODULE_DIR", mountPath);
        auto *vfs = g_vfs_get_default();
        QCOMPARE(G_OBJECT_TYPE(vfs), G_OBJECT_TYPE(g_vfs_get_local()));
        for (const auto *scheme : {"smb", "network"})
            QVERIFY(g_vfs_register_uri_scheme(vfs, scheme, lookup, nullptr, nullptr, nullptr, nullptr, nullptr));
        QVERIFY(g_io_extension_point_implement(G_NATIVE_VOLUME_MONITOR_EXTENSION_POINT_NAME,
                                                monitor_get_type(), "fixture", 1000));
    }

    void init()
    {
        scans = 0;
        mounts = 0;
        expected.clear();
        alreadyMounted = false;
        fixedUser.clear();
        reject = false;
        listed = false;
        mounted = false;
        ejected = false;
        busy = false;
        guest = false;
    }

    void network()
    {
        StorageLocations model;
        model.setEnabled(true);
        QSignalSpy opened(&model, &StorageLocations::openRequested);
        model.discover();
        QTRY_VERIFY(!model.busy());
        QCOMPARE(model.error(), QString());
        QCOMPARE(model.items().size(), 2);
        const auto server = model.items().first().toMap();
        QCOMPARE(server.value("name").toString(), "Home NAS");
        QCOMPARE(server.value("detail").toString(), "smb://home.local");
        QCOMPARE(mounts, 0);
        model.activate(server.value("id").toInt(), "browse");
        QTRY_VERIFY(!model.prompt().isEmpty());
        QVERIFY(!model.prompt().contains("password"));
        QCOMPARE(model.prompt().value("target").toString(), "smb://home.local");
        model.authenticate("", "", "", true);
        QTRY_VERIFY(!model.busy());
        QVERIFY(guest);
        QCOMPARE(model.error(), QString());
        QCOMPARE(model.items().size(), 2);
        QCOMPARE(model.server(), "smb://home.local");
        const auto share = model.items().first().toMap();
        QCOMPARE(share.value("kind").toString(), "share");
        QCOMPARE(share.value("address").toString(), "smb://home.local/Personal%20Files");
        model.activate(share.value("id").toInt(), "connect");
        QVERIFY(model.prompt().value("needsUser").toBool());
        model.authenticate("", "", "", false);
        QVERIFY(!model.prompt().isEmpty());
        model.authenticate("person", "group", "", false);
        QTRY_COMPARE(opened.count(), 1);
        QVERIFY(!guest);
        QCOMPARE(opened.first().first().toString(), path.path());
        QVERIFY(model.prompt().isEmpty());
    }

    void manualAndCancel()
    {
        StorageLocations model;
        model.setEnabled(true);
        model.discover();
        QTRY_VERIFY(!model.busy());
        for (const auto *input : {"sftp://server/", "smb://user@home.local/", "smb://server/%2e%2e",
                                 "smb://server/one%2ftwo", "smb://server/share#fragment", "smb://server/?q"}) {
            model.connectAddress(input);
            QVERIFY(!model.busy());
            QVERIFY(!model.error().isEmpty());
        }
        QCOMPARE(mounts, 0);
        model.connectAddress("home.local");
        QTRY_VERIFY(!model.prompt().isEmpty());
        model.cancel();
        QVERIFY(!model.busy());
        QVERIFY(model.prompt().isEmpty());
        QSignalSpy opened(&model, &StorageLocations::openRequested);
        model.connectAddress("smb://192.0.2.1/Share");
        QVERIFY(!model.prompt().isEmpty());
        model.setEnabled(false);
        QVERIFY(!model.busy());
        QVERIFY(model.prompt().isEmpty());
        QVERIFY(model.items().isEmpty());
        model.authenticate("person", "", "", false);
        QTest::qWait(40);
        QCOMPARE(opened.count(), 0);
    }

    void pinnedShares()
    {
        SharePins files(nullptr, false);
        const QString key = "smb://home.local:1445/Personal%20Files";
        const QString other = "smb://away.local/Personal%20Files";
        const auto fileName = path.filePath("state/hyprshelld/files/share-pins.json");
        QVERIFY(!files.pin(key, "Home"));
        QVERIFY(!QFile::exists(fileName));
        files.setEnabled(true);
        SharePins settings;
        QVERIFY(files.items().isEmpty());
        for (const auto *input : {"nas", "smb://nas/", "file:///Photos", "smb://alex@nas/Photos",
                                 "smb://a:b@nas/Photos", "smb://nas/one/two", "smb://nas/Photos?token",
                                 "smb://nas/a#fragment", "nas/..", "nas/a%2fb", "nas/a%2F",
                                 "nas/a%5Cb", "nas/%0A", "nas/%E2%80%AE"}) {
            QVERIFY2(files.candidate(input).isEmpty(), input);
            QVERIFY(!files.pin(input, "Home"));
        }
        QVERIFY(!files.pin(key, " "));
        QVERIFY(!files.pin(key, "Line\nBreak"));
        QVERIFY(!files.pin(key, QString(161, 'x')));
        QVERIFY(!QFile::exists(fileName));
        const auto candidate = files.candidate("Home.Local:1445/Personal Files/");
        QCOMPARE(candidate.value("address").toString(), key);
        QCOMPARE(candidate.value("label").toString(), "Personal Files on home.local:1445");
        const auto special = files.candidate("nas.local/été %23%20%25");
        QCOMPARE(special.value("label").toString(), "été # % on nas.local");
        QCOMPARE(special.value("address").toString(), "smb://nas.local/%C3%A9t%C3%A9%20%23%20%25");
        QVERIFY2(files.pin(key, " Home "), qPrintable(files.error()));
        QCOMPARE(files.items().size(), 1);
        QCOMPARE(files.items().first().toMap().value("label").toString(), "Home");
        // Edit before the other window receives its first notification.
        QVERIFY(settings.pin(other, "Remote"));
        QTRY_COMPARE(files.items().size(), 2);
        QCOMPARE(files.items(), settings.items());
        QVERIFY(!files.pin("SMB://HOME.LOCAL:1445/Personal Files/", "Duplicate"));
        QVERIFY(!files.error().isEmpty());
        QVERIFY(settings.rename(key, "Home NAS"));
        QTRY_COMPARE(files.items(), settings.items());
        QVERIFY(files.error().isEmpty());
        QFile saved(fileName);
        QVERIFY(saved.open(QFile::ReadOnly));
        QVERIFY(!(saved.permissions() & (QFile::ReadGroup | QFile::ReadOther)));
        const auto share = QJsonDocument::fromJson(saved.readAll()).object().value("shares").toArray().first().toObject();
        QCOMPARE(share, QJsonObject({{"label", "Home NAS"}, {"address", key}}));
        SharePins restarted;
        QCOMPARE(restarted.items(), files.items());
        files.setEnabled(false);
        QVERIFY(files.items().isEmpty());
        QVERIFY(settings.remove(key));
        QVERIFY(!restarted.rename(key, "Stale"));
        QTRY_COMPARE(restarted.items(), settings.items());
        QVERIFY(files.items().isEmpty());
        files.setEnabled(true);
        QCOMPARE(files.items(), settings.items());
        QVERIFY(files.remove(other));
        QTRY_VERIFY(settings.items().isEmpty());
        QCOMPARE(mounts, 0);
        QCOMPARE(scans.load(), 0);
    }

    void damagedShortcutsArePreserved()
    {
        const auto fileName = path.filePath("state/hyprshelld/files/share-pins.json");
        SharePins files;
        const QString address = "smb://home.local/Photos";
        QVERIFY(files.pin(address, "Photos"));
        QFile file(fileName);
        QVERIFY(file.open(QFile::ReadWrite));
        const auto original = file.readAll();
        const auto changed = QByteArray(original).replace("home.local", "user@home.local");
        QVERIFY(file.seek(0));
        QCOMPARE(file.write(changed), changed.size());
        file.close();
        files.refresh();
        QVERIFY(!files.error().isEmpty());
        QVERIFY(files.items().isEmpty());
        QVERIFY(!files.pin(address, "New"));
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), changed);
        file.close();
        const auto target = fileName + ".backup";
        QVERIFY(QFile::rename(fileName, target));
        QVERIFY(QFile::link(target, fileName));
        QVERIFY(!files.pin(address, "New"));
        QVERIFY(QFileInfo(fileName).isSymLink());
        QVERIFY(QFile::remove(fileName));
        files.refresh();
        QVERIFY(files.error().isEmpty());
    }

    void openShortcutWithoutDiscovery()
    {
        StorageLocations model;
        const QString address = "smb://home.local/Personal%20Files";
        model.connectPin(address);
        QCOMPARE(mounts, 0);
        model.setEnabled(true);
        for (const auto *bad : {"smb://home.local", "smb://user@home.local/Photos", "other/Photos"}) {
            model.connectPin(bad);
            QVERIFY(!model.error().isEmpty());
        }
        QCOMPARE(mounts, 0);
        QSignalSpy opened(&model, &StorageLocations::openRequested);
        model.connectPin(address);
        QCOMPARE(model.prompt().value("target").toString(), "smb://home.local/Personal Files");
        reject = true;
        model.authenticate("person", "", "", false);
        QTRY_VERIFY(!model.busy());
        QVERIFY(!model.error().isEmpty());
        QCOMPARE(opened.size(), 0);
        reject = false;
        model.connectPin(address);
        model.authenticate("", "", "", true);
        QTRY_COMPARE(opened.size(), 1);
        QCOMPARE(opened.first().first().toString(), path.path());
        QCOMPARE(scans.load(), 0);
        QCOMPARE(mounts, 2);
    }

    void credentialValidation()
    {
        Shares::Account row{QUrl("smb://storage.example.test/Photos"), "person", {}, "session", {}};
        QVERIFY(row.valid());
        for (const auto *location : {"smb://user@server/Photos", "smb://server/Photos/other",
                                     "smb://server/a%2Fb", "file:///home", "smb://server/a?key=1",
                                     "smb://server/..", "smb://server/%0A"}) {
            auto invalid = row;
            invalid.target = QUrl(location);
            QVERIFY(!invalid.valid());
        }
        row.lifetime = "never";
        QVERIFY(!row.valid());
        QVERIFY(!Shares::Password({}).valid());
        QVERIFY(!Shares::Password(QByteArray("a\0b", 3)).valid());
    }

    void fixedSignInAndExistingMount()
    {
        StorageLocations model;
        model.setEnabled(true);
        model.discover();
        QTRY_VERIFY(!model.busy());
        QSignalSpy warnings(&model, &StorageLocations::credentialWarning);
        QSignalSpy opened(&model, &StorageLocations::openRequested);
        fixedUser = "Test  Account";
        model.connectAddress("smb://server.example.test/Share");
        QCOMPARE(model.prompt().value("user").toString(), "Test  Account");
        QVERIFY(model.prompt().value("canRemember").toBool());
        alreadyMounted = true;
        model.authenticate({}, {}, QUuid::createUuid().toString(), false, "permanent");
        QTRY_COMPARE(opened.count(), 1);
        QCOMPARE(warnings.count(), 1);
        for (const auto &invalid : {QByteArray(257, 'a'), QByteArray("Test\nAccount"), QByteArray("\xff")}) {
            fixedUser = invalid;
            model.connectAddress("smb://server.example.test/Share");
            QVERIFY(!model.prompt().isEmpty());
            QVERIFY(!model.prompt().value("canRemember").toBool());
            model.cancel();
        }
    }

    void rememberedSignIns()
    {
        // The normal CTest bus has no providers. Qualify successful storage
        // only on an explicitly supplied, disposable Secret Service bus.
        const auto testBus = qgetenv("HSD_TEST_PRIVATE_KEYRING");
        const bool provider = !testBus.isEmpty() && testBus == qgetenv("DBUS_SESSION_BUS_ADDRESS");
        if (!provider)
            QVERIFY(qEnvironmentVariableIsSet("HSD_TEST_NO_KEYRING"));

        StorageLocations model;
        model.setEnabled(true);
        model.discover();
        QTRY_VERIFY(!model.busy());
        QSignalSpy warnings(&model, &StorageLocations::credentialWarning);
        QSignalSpy opened(&model, &StorageLocations::openRequested);
        const auto share = "smb://" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".example.test/Photos";
        const auto entries = [&] { return model.prompt().value("accounts").toList(); };
        const auto prompt = [&](const QString &target) {
            model.connectAddress(target);
            QTRY_VERIFY(model.prompt().contains("accounts"));
            QVERIFY(model.prompt().value("canRemember").toBool());
        };
        expected = QUuid::createUuid().toByteArray();
        const auto manual = [&](const QString &lifetime) {
            model.authenticate("person", "group", QString::fromUtf8(expected), false, lifetime);
            QTRY_VERIFY(!model.busy());
        };
        for (const auto *lifetime : {"session", "permanent"}) {
            prompt(share);
            QVERIFY(entries().isEmpty());
            reject = true;
            manual(lifetime);
            QVERIFY(!model.error().isEmpty());
            reject = false;
        }
        prompt(share);
        QVERIFY(entries().isEmpty());
        manual("never");
        QCOMPARE(opened.count(), 1);
        QCOMPARE(warnings.count(), 0);
        prompt(share);
        QVERIFY(entries().isEmpty());
        model.authenticate("person", "group", QString::fromUtf8(expected), false, "session");
        model.cancel();
        prompt(share);
        QVERIFY(entries().isEmpty());
        manual("session");
        QCOMPARE(opened.count(), 2);
        if (!provider) {
            QCOMPARE(warnings.count(), 1);
            prompt(share);
            manual("permanent");
            QCOMPARE(warnings.count(), 2);
            QCOMPARE(opened.count(), 3);
            Settings::NetworkCredentials settings;
            settings.refresh();
            QTRY_VERIFY(!settings.busy());
            QVERIFY(settings.items().isEmpty() && !settings.error().isEmpty());
            return;
        }

        QCOMPARE(warnings.count(), 0);
        prompt(share + "-other");
        QVERIFY(entries().isEmpty());
        model.cancel();
        prompt(share);
        QCOMPARE(entries().size(), 1);
        auto entry = entries().first().toMap();
        QCOMPARE(entry.value("lifetime").toString(), "session");
        QVERIFY(!entry.contains("password"));
        const auto id = entry.value("id").toString();
        model.useSaved(id + "stale");
        QVERIFY(!model.prompt().value("reading").toBool());
        model.useSaved(id);
        QTRY_COMPARE(opened.count(), 3);
        prompt(share);
        expected = QUuid::createUuid().toByteArray();
        manual("permanent");
        prompt(share);
        QCOMPARE(entries().size(), 2);
        Settings::NetworkCredentials settings;
        settings.refresh();
        QTRY_VERIFY(!settings.busy());
        QVERIFY2(settings.error().isEmpty(), qPrintable(settings.error()));
        QCOMPARE(settings.items().size(), 2);
        expected = QUuid::createUuid().toByteArray();
        settings.updatePassword(id, QString::fromUtf8(expected));
        QTRY_VERIFY(!settings.busy());
        QVERIFY2(settings.error().isEmpty(), qPrintable(settings.error()));
        model.useSaved(id);
        QTRY_COMPARE(opened.count(), 5);
        prompt(share);
        settings.forget(id);
        QTRY_VERIFY(!settings.busy());
        QCOMPARE(settings.items().size(), 1);
        model.useSaved(id);
        QTRY_VERIFY(!model.prompt().value("keyringError").toString().isEmpty());
        QCOMPARE(opened.count(), 5);
        model.cancel();
        auto permanent = settings.items().first().toMap();
        QCOMPARE(permanent.value("lifetime").toString(), "permanent");
        settings.forget(permanent.value("id").toString());
        QTRY_VERIFY(!settings.busy());
        QVERIFY(settings.items().isEmpty());
        QCOMPARE(warnings.count(), 0);
    }

    void volume()
    {
        StorageLocations model;
        model.setEnabled(true);
        QSignalSpy opened(&model, &StorageLocations::openRequested);
        model.devices();
        QCOMPARE(model.items().size(), 1);
        const auto disk = model.items().first().toMap();
        QVERIFY(disk.value("canMount").toBool());
        model.activate(disk.value("id").toInt(), "mount");
        QVERIFY(model.prompt().value("needsPassword").toBool());
        QVERIFY(!model.prompt().value("guest").toBool());
        QVERIFY(!model.prompt().value("canRemember").toBool());
        model.authenticate("person", "", "", false, "session");
        QVERIFY(!model.prompt().isEmpty());
        model.authenticate("", "", "", false);
        QTRY_COMPARE(opened.count(), 1);
        model.devices();
        model.activate(disk.value("id").toInt(), "eject");
        QVERIFY(!model.error().isEmpty());
        busy = true;
        model.activate(model.items().first().toMap().value("id").toInt(), "unmount");
        QTRY_VERIFY(!model.busy());
        QVERIFY(!model.error().isEmpty());
        QVERIFY(mounted);
        busy = false;
        model.activate(model.items().first().toMap().value("id").toInt(), "unmount");
        QTRY_VERIFY(!model.busy());
        QVERIFY(!mounted);
        mounted = true;
        model.devices();
        model.activate(model.items().first().toMap().value("id").toInt(), "eject");
        QTRY_VERIFY(!model.busy());
        QVERIFY(ejected);
        QVERIFY(model.items().isEmpty());
    }

    void disabledAndClosed()
    {
        StorageLocations model;
        model.discover();
        model.devices();
        QVERIFY(!model.busy());
        QVERIFY(model.items().isEmpty());
        model.setEnabled(true);
        model.discover();
        model.close();
        QTest::qWait(60);
        QVERIFY(!model.busy());
        QVERIFY(model.items().isEmpty());
    }
};

QTEST_GUILESS_MAIN(StorageLocationsTest)
#include "storage_locations_test.moc"
