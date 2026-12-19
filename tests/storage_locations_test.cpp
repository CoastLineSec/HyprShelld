#include <gio/gio.h>

#include "files/storage_locations.h"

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
int mounts = 0;
bool guest = false;
bool mounted = false;
bool busy = false;
bool ejected = false;

void reply(GMountOperation *op, GMountOperationResult result, gpointer data)
{
    auto *task = G_TASK(data);
    if (result != G_MOUNT_OPERATION_HANDLED) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_CANCELLED, "Cancelled");
    } else if (g_mount_operation_get_password_save(op) != G_PASSWORD_SAVE_NEVER) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "Unexpected persistence");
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
    g_signal_emit_by_name(op, "ask-password", "Untrusted prompt", "", "", flags);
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
        mounts = 0;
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
