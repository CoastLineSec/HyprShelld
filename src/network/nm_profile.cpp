#include "nm_ip_fields.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QHostAddress>
#include <cstring>
#include <algorithm>
#include <QJsonDocument>
#include <QLockFile>
#include <QProcess>
#include <QSaveFile>
#include <QRegularExpression>
#include <cerrno>
#include <sys/stat.h>
#include <pwd.h>
#include <unistd.h>
#include <QUuid>

#include <stdexcept>
#include <time.h>

using namespace HyprShelld::NmIp;
namespace {
constexpr char service[] = "org.freedesktop.NetworkManager";
constexpr char manager[] = "/org/freedesktop/NetworkManager";
constexpr char deviceIface[] = "org.freedesktop.NetworkManager.Device";
constexpr char activeIface[] = "org.freedesktop.NetworkManager.Connection.Active";
constexpr char profileIface[] = "org.freedesktop.NetworkManager.Settings.Connection";
constexpr int previewSeconds = 60;
constexpr int journalLimit = 128 * 1024;

void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

qint64 monotonicSeconds()
{
    timespec ts { };
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec;
}

QString hash(const QByteArray& data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

class NmBus {
public:
    NmBus()
    {
        if (geteuid() == 0)
            qputenv("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/run/dbus/system_bus_socket");
        bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr);
        require(bus, "Could not contact the system bus.");
        const auto reply = call("/org/freedesktop/DBus", "org.freedesktop.DBus", "GetNameOwner",
            g_variant_new("(s)", service), false, "org.freedesktop.DBus");
        Variant value(g_variant_get_child_value(reply.get(), 0));
        owner = g_variant_get_string(value.get(), nullptr);
    }
    ~NmBus()
    {
        g_object_unref(bus);
    }
    Variant call(const char* path, const char* interface, const char* method, GVariant* args,
        bool interactive = false, const char* destination = nullptr) const
    {
        g_autoptr(GError) error = nullptr;
        auto flags = G_DBUS_CALL_FLAGS_NO_AUTO_START;
        if (interactive)
            flags = GDBusCallFlags(flags | G_DBUS_CALL_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION);
        Variant reply(g_dbus_connection_call_sync(bus, destination ? destination : owner.constData(), path, interface,
            method, args, nullptr, flags, interactive ? 90000 : 5000, nullptr, &error));
        if (!reply) {
            g_autofree char* name = error ? g_dbus_error_get_remote_error(error) : nullptr;
            const QByteArray code(name ? name : "");
            if (code.contains("Denied") || code.contains("Permission") || code.contains("NotAuthorized"))
                throw std::runtime_error("Permission to change the NetworkManager connection was denied.");
            if (code.contains("Version") || code.contains("Mismatch"))
                throw std::runtime_error(
                    "The connection changed in another application. Reload it before trying again.");
            if (code.contains("Checkpoint") || code.contains("AlreadyExists"))
                throw std::runtime_error("The NetworkManager preview expired or another change is in progress.");
            if (code.contains("Unknown") || code.contains("NotFound") || code.contains("CannotFind"))
                throw std::runtime_error("The NetworkManager connection or preview is no longer available.");
            throw std::runtime_error(("NetworkManager could not complete " + QByteArray(method) + ".").constData());
        }
        return reply;
    }
    Variant properties(const QByteArray& path, const char* interface) const
    {
        auto r = call(path, "org.freedesktop.DBus.Properties", "GetAll", g_variant_new("(s)", interface));
        return Variant(g_variant_get_child_value(r.get(), 0));
    }
    QByteArray owner;

private:
    GDBusConnection* bus = nullptr;
};

struct Snapshot {
    QByteArray device, profile;
    QString uuid, label, scope, savedVersion, liveVersion, revision;
    Variant saved, live;
    QJsonArray dns;
    QJsonObject details;
};

QByteArray objectPath(GVariant* dict, const char* key)
{
    const auto path = text(dict, key).toUtf8();
    require(path.size() > 1 && g_variant_is_object_path(path.constData()),
        "Select a connected Wi-Fi or Ethernet interface.");
    return path;
}

Snapshot inspect(const NmBus& nm, const QByteArray& iface, bool withDns)
{
    auto deviceReply = nm.call(manager, service, "GetDeviceByIpIface", g_variant_new("(s)", iface.constData()));
    Variant path(g_variant_get_child_value(deviceReply.get(), 0));
    Snapshot s;
    s.device = g_variant_get_string(path.get(), nullptr);
    auto device = nm.properties(s.device, deviceIface);
    auto managed = field(device.get(), "Managed"), state = field(device.get(), "State"),
         kind = field(device.get(), "DeviceType");
    require(managed && g_variant_get_boolean(managed.get()) && state && g_variant_get_uint32(state.get()) == 100
            && kind && (g_variant_get_uint32(kind.get()) == 1 || g_variant_get_uint32(kind.get()) == 2)
            && text(device.get(), "Interface").toUtf8() == iface,
        "Select an active Wi-Fi or Ethernet connection managed by NetworkManager.");
    auto active = nm.properties(objectPath(device.get(), "ActiveConnection"), activeIface);
    s.profile = objectPath(active.get(), "Connection");
    s.uuid = text(active.get(), "Uuid");
    auto shared = field(active.get(), "Devices");
    require(shared && g_variant_n_children(shared.get()) == 1,
        "This active profile spans multiple interfaces. Edit it with NetworkManager.");
    auto p = nm.properties(s.profile, profileIface);
    auto version = field(p.get(), "VersionId");
    require(version && g_variant_get_uint64(version.get()),
        "NetworkManager cannot verify this connection's saved version.");
    s.savedVersion = QString::number(g_variant_get_uint64(version.get()));
    auto r = nm.call(s.profile, profileIface, "GetSettings", nullptr);
    s.saved.reset(g_variant_get_child_value(r.get(), 0));
    auto conn = field(s.saved.get(), "connection");
    require(conn && text(conn.get(), "uuid") == s.uuid, "The selected NetworkManager profile changed.");
    auto multi = field(conn.get(), "multi-connect");
    require(!multi || g_variant_get_int32(multi.get()) <= 1,
        "This profile can be active on several interfaces. Edit it with NetworkManager.");
    // Privileged writes may only select a profile visible to their original caller.
    auto permissions = field(conn.get(), "permissions");
    if (permissions && g_variant_n_children(permissions.get())) {
        uid_t user = getuid();
        const auto original = qgetenv("PKEXEC_UID");
        if (user == 0 && !original.isEmpty()) {
            bool ok = false;
            user = original.toUInt(&ok);
            require(ok, "Invalid caller identity.");
        }
        if (user != 0) {
            const auto* pw = getpwuid(user);
            require(pw, "Could not identify the user requesting this change.");
            const QByteArray allowed = QByteArray("user:") + pw->pw_name + ':';
            bool visible = false;
            for (gsize i = 0; i < g_variant_n_children(permissions.get()); ++i) {
                Variant entry(g_variant_get_child_value(permissions.get(), i));
                visible = visible || allowed == g_variant_get_string(entry.get(), nullptr);
            }
            require(visible, "The selected connection is private to another user.");
        }
    }
    s.label = text(conn.get(), "id");
    s.scope = "Applies to this saved NetworkManager profile whenever it is used.";
    auto live = nm.call(s.device, deviceIface, "GetAppliedConnection", g_variant_new("(u)", 0u));
    s.live.reset(g_variant_get_child_value(live.get(), 0));
    Variant liveVer(g_variant_get_child_value(live.get(), 1));
    s.liveVersion = QString::number(g_variant_get_uint64(liveVer.get()));
    auto liveConn = field(s.live.get(), "connection");
    require(liveConn && text(liveConn.get(), "uuid") == s.uuid, "The active NetworkManager profile changed.");
    s.revision = hash(nm.owner + '|' + s.device + '|' + s.profile + '|' + s.uuid.toUtf8() + '|'
        + s.savedVersion.toUtf8() + '|' + s.liveVersion.toUtf8());
    if (withDns) {
        s.details.insert("mac", text(device.get(), "HwAddress"));
        s.details.insert("driver", text(device.get(), "Driver"));
        if (auto mtu = field(device.get(), "Mtu"))
            s.details.insert("mtu", qint64(g_variant_get_uint32(mtu.get())));
        const bool wired = g_variant_get_uint32(kind.get()) == 1;
        auto link = nm.properties(s.device, wired ? "org.freedesktop.NetworkManager.Device.Wired"
                                                  : "org.freedesktop.NetworkManager.Device.Wireless");
        if (auto speed = field(link.get(), wired ? "Speed" : "Bitrate"))
            s.details.insert("speedMbps", g_variant_get_uint32(speed.get()) / (wired ? 1.0 : 1000.0));
        QJsonArray addresses, gateways, routes, domains;
        for (bool v6 : { false, true }) {
            const auto dnsPath = text(device.get(), v6 ? "Ip6Config" : "Ip4Config").toUtf8();
            if (dnsPath.size() <= 1)
                continue;
            auto props = nm.properties(dnsPath,
                v6 ? "org.freedesktop.NetworkManager.IP6Config" : "org.freedesktop.NetworkManager.IP4Config");
            const QString gateway = text(props.get(), "Gateway");
            if (!gateway.isEmpty()) gateways.append(gateway);
            for (const bool route : {false, true}) {
                auto data = field(props.get(), route ? "RouteData" : "AddressData");
                for (gsize i=0; data && i<std::min<gsize>(g_variant_n_children(data.get()),64); ++i) {
                    Variant row(g_variant_get_child_value(data.get(), i));
                    auto prefix = field(row.get(), "prefix");
                    if (!prefix) continue;
                    auto value = text(row.get(), route ? "dest" : "address") + '/' + QString::number(g_variant_get_uint32(prefix.get()));
                    auto via = text(row.get(), "next-hop");
                    if (!via.isEmpty()) value += " via " + via;
                    (route ? routes : addresses).append(value);
                }
            }
            for (const char* key : {"Domains", "Searches"}) {
                auto list = field(props.get(),key);
                for (gsize i=0; list && i<g_variant_n_children(list.get()); ++i) {
                    Variant entry(g_variant_get_child_value(list.get(),i));
                    const QString domain=QString::fromUtf8(g_variant_get_string(entry.get(),nullptr));
                    if (!domains.contains(domain)) domains.append(domain);
                }
            }
            auto items = field(props.get(), "NameserverData");
            if (!items && v6) {
                auto servers = field(props.get(), "Nameservers");
                for (gsize i = 0; servers && i < g_variant_n_children(servers.get()); ++i) {
                    Variant row(g_variant_get_child_value(servers.get(), i));
                    gsize size = 0;
                    const auto* bytes = g_variant_get_fixed_array(row.get(), &size, 1);
                    if (size != 16)
                        continue;
                    Q_IPV6ADDR ip { };
                    std::memcpy(ip.c, bytes, sizeof(ip.c));
                    const QString address = QHostAddress(ip).toString();
                    if (!s.dns.contains(address))
                        s.dns.append(address);
                }
            }
            if (!items)
                continue;
            for (gsize i = 0; i < g_variant_n_children(items.get()); ++i) {
                Variant row(g_variant_get_child_value(items.get(), i));
                const auto address = text(row.get(), "address");
                if (!address.isEmpty() && !s.dns.contains(address))
                    s.dns.append(address);
            }
        }
        s.details.insert("addresses",addresses);
        s.details.insert("routes",routes);
        s.details.insert("gateways",gateways);
        s.details.insert("domains",domains);
    }
    return s;
}

QJsonObject parse(const QByteArray& input)
{
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(input, &error);
    require(error.error == QJsonParseError::NoError && doc.isObject(), "Invalid network profile request.");
    return doc.object();
}

const QString stateDirectory = QStringLiteral("/run/hyprshelld-nm-profile");

uid_t caller()
{
    require(getuid() == 0 && geteuid() == 0, "Administrative authorization is required for this operation.");
    const auto original = qgetenv("PKEXEC_UID");
    if (original.isEmpty())
        return 0;
    bool ok = false;
    const auto uid = original.toUInt(&ok);
    require(ok, "Invalid caller identity.");
    return uid;
}

QString statePath(const QString& key)
{
    struct stat st { };
    const auto directory = stateDirectory.toLatin1();
    require((::mkdir(directory.constData(), 0700) == 0 || errno == EEXIST) && ::lstat(directory.constData(), &st) == 0
            && S_ISDIR(st.st_mode) && st.st_uid == 0 && (st.st_mode & 0777) == 0700,
        "Could not open the private network transaction directory.");
    return stateDirectory + '/' + key + ".json";
}

QString interfaceIndex(const QByteArray& iface)
{
    QFile in("/sys/class/net/" + QString::fromUtf8(iface) + "/ifindex");
    if (!in.open(QIODevice::ReadOnly))
        return { };
    return QString::fromLatin1(in.readAll().trimmed());
}

void saveState(const QString& path, const QJsonObject& s)
{
    QSaveFile out(path);
    const QByteArray bytes = QJsonDocument(s).toJson(QJsonDocument::Compact);
    require(bytes.size() <= journalLimit, "This network profile is too large to preview safely.");
    require(out.open(QIODevice::WriteOnly) && out.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
            && out.write(bytes) == bytes.size() && out.commit(),
        "Could not store the NetworkManager preview token.");
}

QJsonObject loadState(const QString& path)
{
    QFile in(path);
    require(in.open(QIODevice::ReadOnly) && in.size() <= journalLimit, "The preview is no longer available.");
    return parse(in.readAll());
}

void reapply(const NmBus& nm, const Snapshot& s, GVariant* settings)
{
    nm.call(s.device, deviceIface, "Reapply",
        g_variant_new("(@a{sa{sv}}tu)", g_variant_ref(settings), guint64(s.liveVersion.toULongLong()), 1u));
}

// Reapply changes only the volatile device state. No trial is ever written to
// NetworkManager's stored profile. systemd owns rollback after the editor exits.
void armRollback(const QString& key, const QString& token)
{
    const QString unit = "hyprshelld-nm-preview@" + key + "-" + token + ".service";
    QProcess process;
    process.setProgram("/usr/bin/systemctl");
    process.setArguments({ "--system", "--no-ask-password", "start", "--", unit });
    QProcessEnvironment env;
    env.insert("PATH", "/usr/bin");
    env.insert("LANG", "C");
    process.setProcessEnvironment(env);
    process.start();
    require(process.waitForFinished(10000) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
        "The system manager could not arm automatic network rollback.");
}

bool stillActive(const NmBus& nm, const QByteArray& iface, const QJsonObject& state)
{
    if (interfaceIndex(iface) != state.value("ifindex").toString())
        return false;
    auto root = nm.properties(manager, service);
    auto devices = field(root.get(), "Devices");
    require(bool(devices), "NetworkManager's device inventory is unavailable.");
    for (gsize i = 0; i < g_variant_n_children(devices.get()); ++i) {
        Variant path(g_variant_get_child_value(devices.get(), i));
        auto props = nm.properties(g_variant_get_string(path.get(), nullptr), deviceIface);
        if (text(props.get(), "Interface").toUtf8() != iface)
            continue;
        auto managed = field(props.get(), "Managed");
        const auto activePath = text(props.get(), "ActiveConnection").toUtf8();
        if (!managed || !g_variant_get_boolean(managed.get()) || activePath.size() <= 1)
            return false;
        auto active = nm.properties(activePath, activeIface);
        return text(active.get(), "Uuid") == state.value("uuid").toString();
    }
    return false;
}

void restore(const NmBus& nm, const QByteArray& iface, const QJsonObject& state)
{
    if (!stillActive(nm, iface, state))
        return;
    const auto s = inspect(nm, iface, false);
    if (s.uuid != state.value("uuid").toString())
        return;
    QJsonObject current;
    try {
        current = readConfig(s.live.get());
    } catch (const std::runtime_error&) {
        // An unsupported method could not have come from this preview.
        return;
    }
    const auto trial = state.value("trial").toObject();
    const auto before = state.value("before").toObject();
    if (current == before && s.savedVersion == state.value("saved").toString())
        return;
    // Another editor may have modified an individual field after the trial.
    // Restore only values still matching our trial. Take their replacement
    // from the latest saved profile if it was edited while the dialog was open.
    const bool changed
        = s.savedVersion != state.value("saved").toString() || nm.owner != state.value("owner").toString().toUtf8();
    QJsonObject desired = before;
    if (changed) {
        try {
            desired = readConfig(s.saved.get());
        } catch (const std::runtime_error&) {
            // An external advanced profile remains on disk. Where our trial is
            // still live, restore the previous live values from this journal.
        }
    }
    const auto merged = restoredConfig(before, trial, current, desired);
    if (merged != current) {
        auto target = editConfig(s.live.get(), current, merged);
        reapply(nm, s, target.get());
    }
}

void clearState(const QString& path)
{
    require(QFile::remove(path), "Could not retire the network preview journal.");
}

QJsonObject apply(
    const NmBus& nm, const QByteArray& iface, const QJsonObject& request, const QString& path, uid_t user)
{
    if (QFile::exists(path)) {
        const auto prior = loadState(path);
        require(monotonicSeconds() >= prior.value("deadline").toInteger(),
            "A network preview is already in progress on this interface.");
        restore(nm, iface, prior);
        clearState(path);
    }
    const auto s = inspect(nm, iface, false);
    require(s.revision == request.value("revision").toString(),
        "The connection changed. Reload the editor before applying.");
    const auto before = readConfig(s.saved.get());
    auto proposed = request.value("config").toObject();
    const auto profile = proposed.take("profile");
    if (!profile.isUndefined())
        editPreferences(s.saved.get(), profile.toObject()); // Validate before previewing IP changes.
    const bool metadataChange = profile.isObject() && profile.toObject() != readPreferences(s.saved.get());
    require(!proposed.isEmpty() && (before != proposed || metadataChange), "There are no changes to preview.");
    require(before == readConfig(s.live.get()),
        "The active IP settings differ from the saved profile. Reconcile them in NetworkManager first.");
    const auto ifindex = interfaceIndex(iface);
    require(!ifindex.isEmpty(), "The selected interface is no longer available.");
    auto staged = editConfig(s.live.get(), before, proposed);
    const auto token = QUuid::createUuid().toString(QUuid::Id128);
    const auto deadline = monotonicSeconds() + previewSeconds;
    QJsonObject state { { "token", token }, { "owner", QString::fromUtf8(nm.owner) }, { "uid", qint64(user) },
        { "interface", QString::fromUtf8(iface) }, { "ifindex", ifindex }, { "uuid", s.uuid },
        { "revision", s.revision }, { "saved", s.savedVersion }, { "trial", readConfig(staged.get()) },
        { "before", before }, { "deadline", deadline } };
    if (metadataChange) state.insert("profile", profile);
    // Start the fixed guard before publishing the journal or touching the link.
    // Its first read takes this same interface lock after systemd reports exec.
    armRollback(hash(iface), token);
    saveState(path, state);
    try {
        require(inspect(nm, iface, false).revision == s.revision,
            "The selected connection changed before the preview started.");
        if (readConfig(staged.get()) != before)
            reapply(nm, s, staged.get());
        auto now = inspect(nm, iface, false);
        require(now.uuid == s.uuid && now.savedVersion == s.savedVersion,
            "The connection changed while starting the preview.");
        state.insert("live", now.liveVersion);
        state.insert("trial", readConfig(now.live.get()));
        saveState(path, state);
    } catch (...) {
        restore(nm, iface, state);
        clearState(path);
        throw;
    }
    return { { "token", token }, { "timeout", deadline - monotonicSeconds() } };
}

QJsonObject finish(
    const NmBus& nm, const QByteArray& iface, const QJsonObject& request, const QString& path, uid_t user, bool keep)
{
    const auto state = loadState(path);
    require(state.value("uid").toInteger(-1) == qint64(user) && state.value("token") == request.value("token")
            && state.value("revision") == request.value("revision"),
        "The preview does not belong to this caller or profile.");
    if (!keep) {
        restore(nm, iface, state);
    } else {
        require(state.value("deadline").toInteger() > monotonicSeconds(), "The confirmation period expired.");
        const auto s = inspect(nm, iface, false);
        const bool current = state.value("owner").toString().toUtf8() == nm.owner
            && s.uuid == state.value("uuid").toString() && interfaceIndex(iface) == state.value("ifindex").toString()
            && s.savedVersion == state.value("saved").toString() && s.liveVersion == state.value("live").toString()
            && readConfig(s.live.get()) == state.value("trial").toObject();
        if (!current) {
            restore(nm, iface, state);
            clearState(path);
            throw std::runtime_error("The connection changed elsewhere. Reload its latest settings.");
        }
        auto settings = editConfig(s.saved.get(), readConfig(s.saved.get()), state.value("trial").toObject());
        if (state.contains("profile"))
            settings = editPreferences(settings.get(), state.value("profile").toObject());
        GVariantDict options;
        g_variant_dict_init(&options, nullptr);
        g_variant_dict_insert(&options, "version-id", "t", guint64(s.savedVersion.toULongLong()));
        nm.call(s.profile, profileIface, "Update2",
            g_variant_new("(@a{sa{sv}}u@a{sv})", settings.release(), 1u, g_variant_dict_end(&options)));
    }
    clearState(path);
    return { };
}

void expire(const QString& instance)
{
    require(getuid() == 0 && geteuid() == 0 && !qEnvironmentVariableIsSet("PKEXEC_UID"),
        "Only the system manager can expire a preview.");
    static const QRegularExpression allowed("^[a-f0-9]{64}-[a-f0-9]{32}$");
    require(allowed.match(instance).hasMatch(), "Invalid network rollback instance.");
    const auto path = statePath(instance.left(64));
    QJsonObject state;
    {
        QLockFile initialLock(path + ".lock");
        require(initialLock.tryLock(6000), "The network preview is initializing.");
        if (!QFile::exists(path))
            return;
        state = loadState(path);
        if (state.value("token").toString() != instance.mid(65))
            return;
    }
    timespec when { time_t(state.value("deadline").toInteger()), 0 };
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &when, nullptr) == EINTR) { }
    QLockFile lock(path + ".lock");
    require(lock.tryLock(6000), "Another network transaction is completing.");
    if (!QFile::exists(path))
        return;
    state = loadState(path);
    if (state.value("token").toString() != instance.mid(65))
        return;
    const auto iface = state.value("interface").toString().toUtf8();
    NmBus nm;
    restore(nm, iface, state);
    clearState(path);
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    QJsonObject result;
    try {
        if (args.size() == 3 && args[1] == "expire") {
            expire(args[2]);
            return 0;
        }
        require(args.size() == 2, "Specify a network profile action.");
        QFile in;
        require(in.open(stdin, QIODevice::ReadOnly), "Cannot read the profile request.");
        const QByteArray payload = in.read(96 * 1024 + 1);
        require(payload.size() <= 96 * 1024, "The network profile request is too large.");
        const auto request = parse(payload);
        const QByteArray iface = request.value("interface").toString().toUtf8();
        require(!iface.isEmpty() && iface.size() < 16 && !iface.contains(char(0)) && !iface.contains('/'),
            "Invalid network interface.");
        NmBus nm;
        if (args[1] == "inspect") {
            const auto s = inspect(nm, iface, true);
            auto config = readConfig(s.saved.get());
            config.insert("profile", readPreferences(s.saved.get()));
            result = { { "revision", s.revision }, { "config", config }, { "effectiveDns", s.dns },
                { "details", s.details }, { "description", s.label }, { "scope", s.scope } };
        } else {
            const auto user = caller();
            const auto path = statePath(hash(iface));
            QLockFile lock(path + ".lock");
            require(lock.tryLock(1000), "Another NetworkManager change is in progress.");
            if (args[1] == "apply")
                result = apply(nm, iface, request, path, user);
            else if (args[1] == "keep" || args[1] == "revert")
                result = finish(nm, iface, request, path, user, args[1] == "keep");
            else
                throw std::runtime_error("Unknown network profile action.");
        }
        result.insert("ok", true);
    } catch (const std::exception& e) {
        result = { { "ok", false }, { "error", QString::fromUtf8(e.what()) } };
    }
    QFile out;
    if (!out.open(stdout, QIODevice::WriteOnly))
        return 1;
    out.write(QJsonDocument(result).toJson(QJsonDocument::Compact) + '\n');
    return result.value("ok").toBool() ? 0 : 1;
}
