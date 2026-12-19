#include <gio/gio.h>
#include "secret_paths.h"

#include "storage_locations.h"
#include "share_pins.h"
#include "network/share_credentials.h"

#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QtConcurrentRun>

#include <algorithm>

namespace HyprShelld {
namespace {

template<typename T>
std::shared_ptr<T> take(T *object)
{
    return object ? std::shared_ptr<T>(object, g_object_unref) : std::shared_ptr<T>{};
}

QString cleanName(const char *name)
{
    auto text = QString::fromUtf8(name).simplified().left(255);
    text.removeIf([](QChar c) {
        return c.category() == QChar::Other_Control || c.category() == QChar::Other_Format;
    });
    return text;
}

QString localPath(GFile *file)
{
    g_autofree char *path = file ? g_file_get_path(file) : nullptr;
    if (!path)
        return {};
    const auto decoded = QFile::decodeName(path);
    if (!decoded.startsWith('/') || decoded == "/" || QFile::encodeName(decoded) != path
        || SecretPaths::protectedPath(decoded))
        return {};
    return decoded;
}

QString message(const GError *error)
{
    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        return {};
    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED))
        return StorageLocations::tr("Access denied. Check the account or device permissions.");
    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_BUSY))
        return StorageLocations::tr("The volume is busy. Close open files, finish transfers and try again.");
    if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED))
        return StorageLocations::tr("This operation is unavailable. Check GVfs and the SMB backend.");
    return StorageLocations::tr("Could not reach this location. Check the connection and try again.");
}

struct Entry {
    int id = 0;
    QString name;
    QString detail;
    QUrl address;
    std::shared_ptr<GVolume> volume;
    std::shared_ptr<GMount> mount;

    QVariantMap display() const
    {
        const bool network = !address.isEmpty();
        const bool mounted = bool(mount);
        return {{"id", id}, {"name", name}, {"detail", detail},
                {"address", address.toString(QUrl::FullyEncoded)},
                {"kind", network ? (address.path().isEmpty() ? "server" : "share") : "device"},
                {"mounted", mounted},
                {"canMount", !mounted && volume && bool(g_volume_can_mount(volume.get()))},
                {"canUnmount", mounted && bool(g_mount_can_unmount(mount.get()))},
                {"canEject", (mounted && g_mount_can_eject(mount.get()))
                    || (volume && g_volume_can_eject(volume.get()))}};
    }
};

struct Listing {
    QList<Entry> entries;
    QString error;
    bool needsMount = false;
};

Listing browse(const QUrl &server, const std::shared_ptr<GCancellable> &cancel)
{
    const bool discovery = server.isEmpty();
    const auto address = discovery ? QByteArray("network:///") : server.toEncoded() + '/';
    g_autoptr(GFile) root = g_file_new_for_uri(address.constData());
    g_autoptr(GError) error = nullptr;
    g_autoptr(GFileEnumerator) list = g_file_enumerate_children(root,
        "standard::name,standard::display-name,standard::target-uri,standard::type",
        G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, cancel.get(), &error);
    Listing result;
    if (!list) {
        result.needsMount = !discovery && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_MOUNTED);
        result.error = message(error);
        return result;
    }
    QSet<QUrl> known;
    for (int i = 0; i < 2048; ++i) {
        g_autoptr(GFileInfo) info = g_file_enumerator_next_file(list, cancel.get(), &error);
        if (!info) {
            if (error)
                result.error = message(error);
            break;
        }
        const char *target = g_file_info_get_attribute_string(info, G_FILE_ATTRIBUTE_STANDARD_TARGET_URI);
        auto url = target ? Shares::smbAddress(QString::fromUtf8(target)) : QUrl();
        if (discovery) {
            if (!target || !g_str_has_prefix(target, "smb://") || url.isEmpty())
                continue;
            url.setPath({});
        } else {
            // An advertised share can never redirect a connection to another server.
            if (!target && g_file_info_get_file_type(info) == G_FILE_TYPE_DIRECTORY) {
                url = server;
                url.setPath('/' + QString::fromUtf8(g_file_info_get_name(info)));
                url = Shares::smbAddress(url.toString(QUrl::FullyEncoded));
            }
            if (url.authority() != server.authority() || url.path().isEmpty()
                || url.path().compare("/IPC$", Qt::CaseInsensitive) == 0)
                continue;
        }
        if (known.contains(url))
            continue;
        known.insert(url);
        Entry entry;
        entry.address = url;
        entry.name = cleanName(g_file_info_get_display_name(info));
        if (entry.name.isEmpty())
            entry.name = discovery ? url.host() : url.fileName();
        entry.detail = url.toDisplayString();
        result.entries.append(entry);
    }
    return result;
}

} // namespace

struct StorageLocations::State {
    enum Task { Mount, Unmount, Eject, EjectVolume, Connect, ListShares };
    struct Request {
        QPointer<StorageLocations> owner;
        int serial;
        Task task;
        QUrl address;
    };

    StorageLocations *owner;
    bool enabled = false;
    bool showingDevices = false;
    bool showingNetwork = false;
    int serial = 0;
    int lastId = 0;
    QString error;
    QString location;
    QUrl server;
    QVariantMap prompt;
    QUrl authenticationTarget;
    QList<Shares::Account> saved;
    Shares::Account pending;
    Shares::Secret passwordToSave;
    int challenge = 0;
    QList<Entry> entries;
    QVariantList rows;
    std::shared_ptr<GVolumeMonitor> monitor;
    std::shared_ptr<GCancellable> cancellable;
    std::shared_ptr<GMountOperation> operation;
    QTimer deadline;
    QTimer refresh;
    int discoveryPass = 0;

    explicit State(StorageLocations *owner) : owner(owner)
    {
        deadline.setSingleShot(true);
        refresh.setSingleShot(true);
        QObject::connect(&deadline, &QTimer::timeout, owner, [this] {
            reset();
            error = tr("The operation timed out. Check the connection and try again.");
            emit this->owner->changed();
        });
        QObject::connect(&refresh, &QTimer::timeout, owner, [this] {
            if (cancellable)
                return;
            if (showingDevices)
                loadDevices();
            else if (showingNetwork && server.isEmpty())
                listNetwork({}, false);
        });
    }

    void reset()
    {
        ++serial;
        deadline.stop();
        if (operation) {
            g_signal_handlers_disconnect_by_data(operation.get(), this);
            if (!prompt.isEmpty())
                g_mount_operation_reply(operation.get(), G_MOUNT_OPERATION_ABORTED);
            g_mount_operation_set_password(operation.get(), "");
            operation.reset();
        }
        if (cancellable)
            g_cancellable_cancel(cancellable.get());
        cancellable.reset();
        ++challenge;
        saved.clear();
        pending = {};
        passwordToSave.reset();
        authenticationTarget.clear();
        prompt.clear();
        location.clear();
    }

    void begin()
    {
        refresh.stop();
        reset();
        cancellable = take(g_cancellable_new());
        error.clear();
        deadline.start(30000);
    }

    void publish(QList<Entry> items)
    {
        std::sort(items.begin(), items.end(), [](const auto &a, const auto &b) {
            const auto comparison = a.name.localeAwareCompare(b.name);
            return comparison == 0 ? a.detail < b.detail : comparison < 0;
        });
        entries = std::move(items);
        rows.clear();
        for (auto &entry : entries) {
            entry.id = ++lastId;
            rows.append(entry.display());
        }
        emit owner->changed();
    }

    static void deviceChanged(GVolumeMonitor *, gpointer, gpointer data)
    {
        auto *self = static_cast<State *>(data);
        if (self->showingDevices)
            self->refresh.start(250);
    }

    void loadDevices()
    {
        if (!monitor) {
            monitor = take(g_volume_monitor_get());
            for (const auto *signal : {"volume-added", "volume-removed", "volume-changed",
                                       "mount-added", "mount-removed", "mount-changed"})
                g_signal_connect(monitor.get(), signal, G_CALLBACK(deviceChanged), this);
        }
        QList<Entry> items;
        auto *volumes = g_volume_monitor_get_volumes(monitor.get());
        for (auto *node = volumes; node; node = node->next) {
            auto *volume = G_VOLUME(node->data);
            g_autofree char *device = g_volume_get_identifier(volume, G_VOLUME_IDENTIFIER_KIND_UNIX_DEVICE);
            g_autoptr(GDrive) drive = g_volume_get_drive(volume);
            if (!drive && !device)
                continue;
            Entry entry;
            entry.volume = take(g_object_ref(volume));
            entry.mount = take(g_volume_get_mount(volume));
            g_autofree char *name = g_volume_get_name(volume);
            entry.name = cleanName(name);
            g_autofree char *label = g_volume_get_identifier(volume, G_VOLUME_IDENTIFIER_KIND_LABEL);
            if (entry.name == "HyprSecret" || cleanName(label) == "HyprSecret")
                continue;
            entry.detail = cleanName(device);
            if (entry.mount) {
                g_autoptr(GFile) root = g_mount_get_default_location(entry.mount.get());
                const auto path = localPath(root);
                if (path.isEmpty())
                    continue;
                entry.detail = path;
            }
            items.append(entry);
        }
        g_list_free_full(volumes, g_object_unref);
        auto *mounts = g_volume_monitor_get_mounts(monitor.get());
        for (auto *node = mounts; node; node = node->next) {
            auto *mount = G_MOUNT(node->data);
            if (g_mount_is_shadowed(mount) || std::any_of(items.begin(), items.end(),
                [mount](const auto &entry) { return entry.mount.get() == mount; }))
                continue;
            g_autoptr(GFile) root = g_mount_get_default_location(mount);
            const bool smb = root && g_file_has_uri_scheme(root, "smb");
            const auto path = localPath(root);
            if (!smb && (!root || !g_file_is_native(root) || path.isEmpty()))
                continue;
            Entry entry;
            entry.mount = take(g_object_ref(mount));
            g_autofree char *name = g_mount_get_name(mount);
            entry.name = cleanName(name);
            entry.detail = smb ? tr("SMB network share") : path;
            items.append(entry);
        }
        g_list_free_full(mounts, g_object_unref);
        publish(std::move(items));
    }

    void listNetwork(const QUrl &address, bool tryMount)
    {
        begin();
        server = address;
        if (!server.isEmpty())
            publish({});
        auto *watcher = new QFutureWatcher<Listing>(owner);
        QObject::connect(watcher, &QFutureWatcher<Listing>::finished, owner,
            [this, watcher, current = serial, tryMount] {
                watcher->deleteLater();
                if (serial != current)
                    return;
                auto list = watcher->result();
                reset();
                if (list.needsMount && tryMount) {
                    perform({}, ListShares, server);
                    return;
                }
                error = list.error;
                // DNS-SD and WS-Discovery advertisements can arrive after
                // the virtual network directory has first been opened.
                if (server.isEmpty() && error.isEmpty() && ++discoveryPass < 3)
                    refresh.start(discoveryPass * 1500);
                publish(std::move(list.entries));
            });
        watcher->setFuture(QtConcurrent::run(browse, server, cancellable));
        emit owner->changed();
    }

    static void askPassword(GMountOperation *op, const char *, const char *user, const char *domain,
                            GAskPasswordFlags flags, gpointer data)
    {
        auto *self = static_cast<State *>(data);
        g_signal_stop_emission_by_name(op, "ask-password");
        self->deadline.stop();
        ++self->challenge;
        self->saved.clear();
        self->pending = {};
        self->passwordToSave.reset();
        g_mount_operation_set_password(op, "");
        // Keep a fixed username or domain byte-for-byte. Display-name
        // cleanup can collapse distinct identities into the same account.
        const auto exactUser = QString::fromUtf8(user);
        const auto exactDomain = QString::fromUtf8(domain);
        const bool askUser = flags & G_ASK_PASSWORD_NEED_USERNAME;
        const bool askDomain = flags & G_ASK_PASSWORD_NEED_DOMAIN;
        const Shares::Account fixed{self->authenticationTarget, askUser ? QStringLiteral("-") : exactUser,
                                    askDomain ? QString() : exactDomain, "session", {}};
        const bool canRemember = (flags & G_ASK_PASSWORD_NEED_PASSWORD) && fixed.valid()
            && (askUser || exactUser.toUtf8() == user) && (askDomain || !domain || exactDomain.toUtf8() == domain);
        self->prompt = {{"target", self->location},
                        {"user", exactUser}, {"domain", exactDomain},
                        {"canRemember", canRemember}, {"challenge", self->challenge},
                        {"needsUser", bool(flags & G_ASK_PASSWORD_NEED_USERNAME)},
                        {"needsPassword", bool(flags & G_ASK_PASSWORD_NEED_PASSWORD)},
                        {"needsDomain", bool(flags & G_ASK_PASSWORD_NEED_DOMAIN)},
                        {"guest", bool(flags & G_ASK_PASSWORD_ANONYMOUS_SUPPORTED)}};
        if (canRemember)
            self->listSaved();
        emit self->owner->changed();
    }

    void listSaved()
    {
        Shares::Account query;
        query.target = authenticationTarget;
        auto *watcher = new QFutureWatcher<Shares::Result>(owner);
        QObject::connect(watcher, &QFutureWatcher<Shares::Result>::finished, owner,
                         [this, watcher, token = challenge] {
            watcher->deleteLater();
            if (token != challenge || prompt.isEmpty())
                return;
            const auto result = watcher->result();
            QVariantList choices;
            for (const auto &row : result.accounts) {
                if ((!prompt.value("needsUser").toBool() && row.user != prompt.value("user"))
                    || (!prompt.value("needsDomain").toBool() && row.domain != prompt.value("domain")))
                    continue;
                saved.append(row);
                choices.append(row.display());
            }
            prompt.insert("accounts", choices);
            if (!result.error.isEmpty())
                prompt.insert("keyringError", result.error);
            emit owner->changed();
        });
        watcher->setFuture(QtConcurrent::run([query, cancel = cancellable] {
            return Shares::execute(Shares::Action::List, query, {}, cancel.get());
        }));
    }

    void answer(const QString &user, const QString &domain, const Shares::Secret &password, bool guest)
    {
        auto *op = operation.get();
        // Files owns its scoped records. Do not let the mount backend write
        // a second copy that Settings could not update or forget.
        g_mount_operation_set_password_save(op, G_PASSWORD_SAVE_NEVER);
        g_mount_operation_set_anonymous(op, guest);
        if (!guest) {
            if (prompt.value("needsUser").toBool())
                g_mount_operation_set_username(op, user.toUtf8().constData());
            if (prompt.value("needsDomain").toBool())
                g_mount_operation_set_domain(op, domain.toUtf8().constData());
            if (prompt.value("needsPassword").toBool())
                g_mount_operation_set_password(op, password->bytes.constData());
        }
        ++challenge;
        prompt.clear();
        saved.clear();
        deadline.start(30000);
        g_mount_operation_reply(op, G_MOUNT_OPERATION_HANDLED);
        emit owner->changed();
    }

    void readSaved(const Shares::Account &account)
    {
        prompt.insert("reading", true);
        deadline.start(30000);
        auto *watcher = new QFutureWatcher<Shares::Result>(owner);
        QObject::connect(watcher, &QFutureWatcher<Shares::Result>::finished, owner,
                         [this, watcher, account, token = challenge] {
            watcher->deleteLater();
            if (token != challenge || prompt.isEmpty())
                return;
            const auto result = watcher->result();
            if (result.password) {
                answer(account.user, account.domain, result.password, false);
                return;
            }
            deadline.stop();
            saved.clear();
            prompt.remove("reading");
            prompt.remove("accounts");
            prompt.insert("keyringError", result.error);
            emit owner->changed();
        });
        watcher->setFuture(QtConcurrent::run([account, cancel = cancellable] {
            return Shares::execute(Shares::Action::Read, account, {}, cancel.get());
        }));
        emit owner->changed();
    }

    void saveAfterMount(Task task, const QUrl &address, GFile *file)
    {
        const auto account = pending;
        const auto password = passwordToSave;
        begin();
        deadline.stop();
        auto *watcher = new QFutureWatcher<Shares::Result>(owner);
        const auto finish = [this, task, address, file = take(g_object_ref(file)), current = serial](const QString &warning) {
            if (current != serial)
                return;
            reset();
            if (!warning.isEmpty())
                emit owner->credentialWarning(warning);
            if (task == ListShares)
                listNetwork(address, false);
            else
                open(file.get());
        };
        // A keyring outage must not prevent use of an established mount.
        QTimer::singleShot(10000, watcher, [finish] {
            finish(tr("Connected. The keyring timed out. Check Saved network credentials in Settings before retrying."));
        });
        QObject::connect(watcher, &QFutureWatcher<Shares::Result>::finished, owner, [watcher, finish] {
            watcher->deleteLater();
            const auto error = watcher->result().error;
            finish(error.isEmpty() ? QString() : tr("Connected, but saving the sign-in failed. %1").arg(error));
        });
        watcher->setFuture(QtConcurrent::run([account, password, cancel = cancellable] {
            return Shares::execute(Shares::Action::Save, account, password, cancel.get());
        }));
        emit owner->changed();
    }

    static void busyDevice(GMountOperation *op, const char *, GArray *, const char **, gpointer data)
    {
        g_signal_stop_emission_by_name(op, "show-processes");
        auto *self = static_cast<State *>(data);
        self->error = tr("The volume is busy. Close open files, finish transfers and try again.");
        g_mount_operation_reply(op, G_MOUNT_OPERATION_ABORTED);
    }

    void perform(const Entry &entry, Task task, const QUrl &address = {})
    {
        begin();
        authenticationTarget = address;
        location = address.isEmpty() ? entry.name : address.toDisplayString();
        operation = take(g_mount_operation_new());
        g_signal_connect(operation.get(), "ask-password", G_CALLBACK(askPassword), this);
        g_signal_connect(operation.get(), "show-processes", G_CALLBACK(busyDevice), this);
        auto *request = new Request{owner, serial, task, address};
        auto *op = operation.get();
        auto *cancel = cancellable.get();
        if (task == Mount)
            g_volume_mount(entry.volume.get(), G_MOUNT_MOUNT_NONE, op, cancel, completed, request);
        else if (task == Unmount)
            g_mount_unmount_with_operation(entry.mount.get(), G_MOUNT_UNMOUNT_NONE, op, cancel, completed, request);
        else if (task == Eject)
            g_mount_eject_with_operation(entry.mount.get(), G_MOUNT_UNMOUNT_NONE, op, cancel, completed, request);
        else if (task == EjectVolume)
            g_volume_eject_with_operation(entry.volume.get(), G_MOUNT_UNMOUNT_NONE, op, cancel, completed, request);
        else {
            g_autoptr(GFile) path = g_file_new_for_uri(address.toEncoded().constData());
            g_file_mount_enclosing_volume(path, G_MOUNT_MOUNT_NONE, op, cancel, completed, request);
        }
        emit owner->changed();
    }

    static void completed(GObject *source, GAsyncResult *result, gpointer data)
    {
        std::unique_ptr<Request> request(static_cast<Request *>(data));
        g_autoptr(GError) error = nullptr;
        bool ok;
        switch (request->task) {
        case Mount: ok = g_volume_mount_finish(G_VOLUME(source), result, &error); break;
        case Unmount: ok = g_mount_unmount_with_operation_finish(G_MOUNT(source), result, &error); break;
        case Eject: ok = g_mount_eject_with_operation_finish(G_MOUNT(source), result, &error); break;
        case EjectVolume: ok = g_volume_eject_with_operation_finish(G_VOLUME(source), result, &error); break;
        default: ok = g_file_mount_enclosing_volume_finish(G_FILE(source), result, &error); break;
        }
        if (!request->owner)
            return;
        auto *self = request->owner->d.get();
        if (self->serial != request->serial)
            return;
        if (ok && self->passwordToSave && (request->task == Connect || request->task == ListShares)) {
            self->saveAfterMount(request->task, request->address, G_FILE(source));
            return;
        }
        const bool alreadyMounted = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_ALREADY_MOUNTED);
        if (alreadyMounted && self->passwordToSave)
            emit self->owner->credentialWarning(tr("Already connected. The new sign-in was not verified or saved."));
        self->reset();
        if (!ok && !alreadyMounted) {
            if (self->error.isEmpty())
                self->error = message(error);
        } else if (request->task == ListShares) {
            self->listNetwork(request->address, false);
            return;
        } else if (request->task == Connect) {
            self->open(G_FILE(source));
            return;
        } else if (request->task == Mount) {
            g_autoptr(GMount) mount = g_volume_get_mount(G_VOLUME(source));
            if (mount) {
                g_autoptr(GFile) root = g_mount_get_default_location(mount);
                self->open(root);
                return;
            }
        }
        if (self->showingDevices)
            self->loadDevices();
        else
            emit self->owner->changed();
    }

    void open(GFile *root)
    {
        const auto path = localPath(root);
        if (path.isEmpty())
            error = tr("Connected, but no local path is available. Check the GVfs FUSE bridge.");
        emit owner->changed();
        if (!path.isEmpty())
            emit owner->openRequested(path);
    }
};

StorageLocations::StorageLocations(QObject *parent) : QObject(parent), d(std::make_unique<State>(this)) {}
StorageLocations::~StorageLocations() { close(); }

void StorageLocations::setEnabled(bool enabled)
{
    d->enabled = enabled;
    if (!enabled)
        close();
}

bool StorageLocations::busy() const { return bool(d->cancellable); }
QString StorageLocations::error() const { return d->error; }
QString StorageLocations::server() const { return d->server.toDisplayString(); }
QVariantList StorageLocations::items() const { return d->rows; }
QVariantMap StorageLocations::prompt() const { return d->prompt; }

void StorageLocations::devices()
{
    if (!d->enabled || busy())
        return;
    d->showingNetwork = false;
    d->showingDevices = true;
    d->refresh.stop();
    d->server.clear();
    d->error.clear();
    d->loadDevices();
}

void StorageLocations::discover()
{
    if (!d->enabled || busy())
        return;
    d->showingDevices = false;
    d->showingNetwork = true;
    d->discoveryPass = 0;
    d->publish({});
    d->listNetwork({}, false);
}

void StorageLocations::connectAddress(const QString &address)
{
    if (!d->enabled || busy() || !d->showingNetwork)
        return;
    d->refresh.stop();
    const auto url = Shares::smbAddress(address);
    if (url.isEmpty()) {
        d->error = tr("Enter a server name or smb://server/share without credentials.");
        emit changed();
    } else if (url.path().isEmpty()) {
        d->listNetwork(url, true);
    } else {
        d->perform({}, State::Connect, url);
    }
}

void StorageLocations::connectPin(const QString &address)
{
    if (!d->enabled || busy())
        return;
    const auto url = Shares::smbAddress(address);
    if (url.path().isEmpty() || url.toString(QUrl::FullyEncoded) != address) {
        d->error = tr("This network shortcut is invalid.");
        emit changed();
        return;
    }
    // Opening a shortcut must not scan the network or enumerate the server.
    d->showingDevices = false;
    d->showingNetwork = true;
    d->server.clear();
    d->entries.clear();
    d->rows.clear();
    d->perform({}, State::Connect, url);
}

void StorageLocations::activate(int id, const QString &action)
{
    if (!d->enabled || busy())
        return;
    for (const auto &entry : std::as_const(d->entries)) {
        if (entry.id != id)
            continue;
        if (action == "open" && entry.mount) {
            g_autoptr(GFile) root = g_mount_get_default_location(entry.mount.get());
            d->open(root);
        } else if (action == "mount" && entry.volume && !entry.mount && g_volume_can_mount(entry.volume.get())) {
            d->perform(entry, State::Mount);
        } else if (action == "unmount" && entry.mount && g_mount_can_unmount(entry.mount.get())) {
            d->perform(entry, State::Unmount);
        } else if (action == "eject" && entry.mount && g_mount_can_eject(entry.mount.get())) {
            d->perform(entry, State::Eject);
        } else if (action == "eject" && entry.volume && g_volume_can_eject(entry.volume.get())) {
            d->perform(entry, State::EjectVolume);
        } else if (action == "browse" && !entry.address.isEmpty() && entry.address.path().isEmpty()) {
            d->listNetwork(entry.address, true);
        } else if (action == "connect" && !entry.address.path().isEmpty()) {
            d->perform(entry, State::Connect, entry.address);
        }
        return;
    }
    d->error = tr("The location changed. Refresh and select it again.");
    emit changed();
}

void StorageLocations::authenticate(const QString &user, const QString &domain, const QString &password,
                                    bool guest, const QString &lifetime)
{
    if (!d->enabled || !d->operation || d->prompt.isEmpty() || d->prompt.value("reading").toBool())
        return;
    const auto name = d->prompt.value("needsUser").toBool() ? user : d->prompt.value("user").toString();
    const auto group = d->prompt.value("needsDomain").toBool() ? domain : d->prompt.value("domain").toString();
    if ((guest && !d->prompt.value("guest").toBool())
        || (!guest && d->prompt.value("needsUser").toBool() && name.trimmed().isEmpty())
        || name.contains(QChar::Null) || group.contains(QChar::Null) || password.contains(QChar::Null))
        return;
    const auto secret = std::make_shared<Shares::Password>(password.toUtf8());
    if (!guest && lifetime != "never") {
        Shares::Account account{d->authenticationTarget, name, group, lifetime, {}};
        if (!d->prompt.value("canRemember").toBool() || !account.valid() || !secret->valid()) {
            d->prompt.insert("keyringError", tr("Check the username and password or choose Never remember."));
            emit changed();
            return;
        }
        d->pending = account;
        d->passwordToSave = secret;
    }
    d->answer(name, group, secret, guest);
}

void StorageLocations::useSaved(const QString &id)
{
    if (!d->enabled || !d->operation || !d->prompt.value("canRemember").toBool()
        || d->prompt.value("reading").toBool() || id.isEmpty())
        return;
    for (const auto &account : std::as_const(d->saved)) {
        if (account.id == id && account.target == d->authenticationTarget) {
            d->readSaved(account);
            return;
        }
    }
}

void StorageLocations::cancel()
{
    d->refresh.stop();
    d->reset();
    d->error.clear();
    emit changed();
}

void StorageLocations::close()
{
    d->showingDevices = false;
    d->showingNetwork = false;
    if (d->monitor)
        g_signal_handlers_disconnect_by_data(d->monitor.get(), d.get());
    d->monitor.reset();
    d->server.clear();
    d->entries.clear();
    d->rows.clear();
    cancel();
}

} // namespace HyprShelld
