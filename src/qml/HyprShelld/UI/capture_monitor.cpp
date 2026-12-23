#include "capture_monitor.h"

#include <QRegularExpression>
#include <QSet>
#include <QSocketNotifier>

#include <pipewire/pipewire.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <map>
#include <utility>

namespace HyprShelld {
namespace {
QString mediaProperty(const spa_dict *props, const char *key)
{
    const char *value = props ? spa_dict_lookup(props, key) : nullptr;
    return value ? QString::fromUtf8(value) : QString();
}

QString appLabel(const QString &name)
{
    if (name.isEmpty() || name.size() > 96 || name.contains(u'/')
        || std::ranges::any_of(name, [](QChar c) {
            return c.category() == QChar::Other_Control || c.category() == QChar::Other_Format
                || c == QChar::LineSeparator || c == QChar::ParagraphSeparator;
        }))
        return {};
    const auto key = name.toLower();
    if (key.startsWith("xdg-desktop-portal") || key.startsWith("org.freedesktop.portal.")
        || key == "pipewire" || key == "wireplumber" || key == "pipewire-pulse"
        || key == "unknown" || key == "portal")
        return {};
    if (key == "obs" || key == "com.obsproject.studio")
        return QStringLiteral("OBS Studio");
    if (key == "firefox")
        return QStringLiteral("Firefox");
    if (key == "chromium" || key == "chromium input")
        return QStringLiteral("Chromium");
    if (key == "google chrome" || key == "google chrome input")
        return QStringLiteral("Google Chrome");
    return name;
}

// A Flatpak can share its display name with another app. Keep the desktop
// ID through deduplication and resolve the local name and icon in the bar.
struct AppIdentity {
    QString id;
    QString label;

    static AppIdentity from(const spa_dict *props)
    {
        static const QRegularExpression desktopId(
            QStringLiteral(R"(\A[A-Za-z_][A-Za-z0-9_-]*(?:\.[A-Za-z0-9_-]+)+\z)"));
        for (const char *key : {PW_KEY_SEC_APP_ID, "pipewire.access.portal.app_id"}) {
            const auto id = mediaProperty(props, key);
            if (!id.isEmpty() && id.size() <= 255 && desktopId.match(id).hasMatch()
                && !id.startsWith("org.freedesktop.portal.", Qt::CaseInsensitive))
                return {id, {}};
        }
        for (const char *key : {PW_KEY_APP_NAME, PW_KEY_APP_ID}) {
            const auto name = appLabel(mediaProperty(props, key).trimmed());
            if (!name.isEmpty())
                return {{}, name};
        }
        return {};
    }
};

enum class Source { None, Screen, Camera, Microphone };

bool audioSource(const QString &cls)
{
    return cls == "Audio/Source" || cls == "Audio/Source/Virtual";
}

bool videoSource(const QString &cls)
{
    return cls == "Video/Source" || cls == "Video/Source/Virtual";
}

Source sourceKind(const QString &cls, const spa_dict *props)
{
    if (audioSource(cls))
        return Source::Microphone;
    if (!videoSource(cls))
        return Source::None;

    const auto role = mediaProperty(props, PW_KEY_MEDIA_ROLE);
    if (role == "Camera")
        return Source::Camera;
    // XDPH names its stream even when the optional Screen role is absent.
    // The stream name is a source marker only, never a recipient label.
    const auto name = mediaProperty(props, PW_KEY_NODE_NAME);
    if (role == "Screen" || role == "ScreenCast" || name.startsWith("xdph-streaming-")
        || mediaProperty(props, PW_KEY_MEDIA_NAME).startsWith("xdph-streaming-")
        || name == "xdg-desktop-portal-hyprland")
        return Source::Screen;
    // A generic video producer could equally be a shared window or a player.
    const auto api = mediaProperty(props, PW_KEY_DEVICE_API);
    const auto factory = mediaProperty(props, PW_KEY_FACTORY_NAME);
    if (api == "v4l2" || api == "libcamera" || factory == "api.v4l2.source"
        || factory == "api.libcamera.source" || name.startsWith("v4l2_input.")
        || name.startsWith("libcamera_input.") || spa_dict_lookup(props, "api.v4l2.path"))
        return Source::Camera;
    return Source::None;
}

struct Subscription {
    pw_proxy *proxy = nullptr;
    spa_hook listener{};

    ~Subscription()
    {
        if (proxy)
            pw_proxy_destroy(proxy);
    }
};

struct ReceiverClient : Subscription {
    AppIdentity identity;
    static void info(void *data, const pw_client_info *info)
    {
        if (info->change_mask & PW_CLIENT_CHANGE_MASK_PROPS)
            static_cast<ReceiverClient *>(data)->identity = AppIdentity::from(info->props);
    }
};

struct CaptureNode : Subscription {
    Source source = Source::None;
    QString cameraPath;
    bool audioInput = false;
    bool videoInput = false;
    bool running = false;
    uint32_t client = PW_ID_ANY;
    AppIdentity application;

    static void info(void *data, const pw_node_info *info)
    {
        auto &node = *static_cast<CaptureNode *>(data);
        if (info->change_mask & PW_NODE_CHANGE_MASK_STATE)
            node.running = info->state == PW_NODE_STATE_RUNNING;
        if (!(info->change_mask & PW_NODE_CHANGE_MASK_PROPS))
            return;
        const auto cls = mediaProperty(info->props, PW_KEY_MEDIA_CLASS);
        node.source = sourceKind(cls, info->props);
        node.cameraPath = node.source == Source::Camera
            ? mediaProperty(info->props, "api.v4l2.path") : QString();
        node.videoInput = cls == "Stream/Input/Video";
        node.audioInput = cls == "Stream/Input/Audio"
            && !spa_atob(spa_dict_lookup(info->props, PW_KEY_STREAM_CAPTURE_SINK));
        node.application = (node.videoInput || node.audioInput) ? AppIdentity::from(info->props) : AppIdentity{};
        bool valid;
        const auto id = mediaProperty(info->props, PW_KEY_CLIENT_ID).toUInt(&valid);
        node.client = valid ? id : PW_ID_ANY;
    }
};

struct CaptureLink : Subscription {
    uint32_t output = PW_ID_ANY;
    uint32_t input = PW_ID_ANY;
    bool active = false;

    static void info(void *data, const pw_link_info *info)
    {
        auto &link = *static_cast<CaptureLink *>(data);
        link.output = info->output_node_id;
        link.input = info->input_node_id;
        if (info->change_mask & PW_LINK_CHANGE_MASK_STATE)
            link.active = info->state == PW_LINK_STATE_ACTIVE;
    }
};
} // namespace

// Drive the PipeWire registry from Qt without a polling timer, stream or media buffers.
class CaptureMonitor::Graph {
public:
    bool open(CaptureMonitor *owner)
    {
        pw_init(nullptr, nullptr);
        loop = pw_loop_new(nullptr);
        if (!loop)
            return false;
        context = pw_context_new(loop, nullptr, 0);
        if (!context)
            return false;
        core = pw_context_connect(context, pw_properties_new(PW_KEY_APP_NAME, "HyprShelld", nullptr), 0);
        if (!core)
            return false;
        static const pw_core_events coreEvents{
            .version = PW_VERSION_CORE_EVENTS,
            .done = [](void *data, uint32_t id, int seq) {
                auto &g = *static_cast<Graph *>(data);
                if (id != PW_ID_CORE || seq != g.sequence)
                    return;
                // The second round trip includes initial states for newly bound objects.
                if (g.enumerated)
                    g.ready = true;
                else {
                    g.enumerated = true;
                    g.sequence = pw_core_sync(g.core, PW_ID_CORE, seq);
                }
            },
            .error = [](void *data, uint32_t id, int, int res, const char *) {
                // An object can vanish between a registry event and binding it.
                if (id == PW_ID_CORE && res == -ENOENT)
                    return;
                if (id == PW_ID_CORE || res == -EPIPE)
                    static_cast<Graph *>(data)->failed = true;
            }
        };
        pw_core_add_listener(core, &coreHook, &coreEvents, this);
        registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
        if (!registry)
            return false;
        static const pw_registry_events registryEvents{
            .version = PW_VERSION_REGISTRY_EVENTS,
            .global = [](void *data, uint32_t id, uint32_t permissions, const char *type,
                         uint32_t version, const spa_dict *props) {
                if (permissions & PW_PERM_R)
                    static_cast<Graph *>(data)->observe(id, type, version, props);
            },
            .global_remove = [](void *data, uint32_t id) {
                auto &g = *static_cast<Graph *>(data);
                // Removal of the receiving client can precede its stream and
                // link. Never bind its old ID again during teardown.
                if (g.clientIds.remove(id)) {
                    g.clients.erase(id);
                    for (auto &[nodeId, node] : g.nodes) {
                        if (node.client == id) {
                            node.client = PW_ID_ANY;
                            node.application = {};
                        }
                    }
                }
                g.nodes.erase(id);
                g.links.erase(id);
            }
        };
        pw_registry_add_listener(registry, &registryHook, &registryEvents, this);
        sequence = pw_core_sync(core, PW_ID_CORE, 0);
        if (sequence < 0 || pw_loop_get_fd(loop) < 0)
            return false;
        notifier = std::make_unique<QSocketNotifier>(pw_loop_get_fd(loop), QSocketNotifier::Read);
        connect(notifier.get(), &QSocketNotifier::activated, owner, [owner, this] {
            pw_loop_enter(loop);
            const int result = pw_loop_iterate(loop, 0);
            pw_loop_leave(loop);
            if (failed || (result < 0 && result != -EINTR && result != -EAGAIN))
                owner->disconnectGraph();
            else if (ready) {
                owner->startup_.stop();
                owner->update();
            }
        });
        return true;
    }

    ~Graph()
    {
        notifier.reset();
        clients.clear();
        links.clear();
        nodes.clear();
        if (registry)
            pw_proxy_destroy(reinterpret_cast<pw_proxy *>(registry));
        if (core)
            pw_core_disconnect(core);
        if (context)
            pw_context_destroy(context);
        if (loop)
            pw_loop_destroy(loop);
        pw_deinit();
    }

    Activity recipients(int compositorCount)
    {
        QSet<uint32_t> screens, receivingClients;
        Activity result;
        for (const auto &[id, link] : links) {
            if (!link.active)
                continue;
            const auto from = nodes.find(link.output);
            const auto to = nodes.find(link.input);
            if (from == nodes.end() || !from->second.running || to == nodes.end() || !to->second.running)
                continue;
            const auto source = from->second.source;
            const auto &receiver = to->second;
            if (source == Source::None || !(source == Source::Microphone ? receiver.audioInput : receiver.videoInput))
                continue;
            AppIdentity client;
            if (clientIds.contains(receiver.client)) {
                receivingClients.insert(receiver.client);
                client = clientIdentity(receiver.client);
            }
            const auto &appId = client.id.isEmpty() ? receiver.application.id : client.id;
            const auto &name = client.label.isEmpty() ? receiver.application.label : client.label;
            const auto &label = appId.isEmpty() ? name : appId;
            if (source == Source::Screen) {
                screens.insert(link.output);
                result.screen.append(label);
            } else if (source == Source::Camera) {
                result.camera.append(label);
                if (!from->second.cameraPath.isEmpty())
                    result.cameraDevices.insert(from->second.cameraPath);
            } else {
                result.microphone.append(label);
            }
        }
        std::erase_if(clients, [&](const auto &client) {
            return !receivingClients.contains(client.first);
        });
        // A compositor-only share has no known receiving application. Count
        // distinct sources before deduplicating several streams from one app.
        if (compositorCount > screens.size())
            result.screen.append(QString());
        for (auto *apps : {&result.screen, &result.microphone, &result.camera}) {
            apps->removeDuplicates();
            apps->sort(Qt::CaseInsensitive);
        }
        return result;
    }

    bool ready = false;

private:
    // Portal clients often publish application.name only on the client
    // object. Subscribe to that object only while it receives a capture stream.
    AppIdentity clientIdentity(uint32_t id)
    {
        auto [it, added] = clients.try_emplace(id);
        auto &client = it->second;
        if (added) {
            auto *proxy = static_cast<pw_client *>(pw_registry_bind(
                registry, id, PW_TYPE_INTERFACE_Client, PW_VERSION_CLIENT, 0));
            if (proxy) {
                client.proxy = reinterpret_cast<pw_proxy *>(proxy);
                static const pw_client_events events{
                    .version = PW_VERSION_CLIENT_EVENTS, .info = ReceiverClient::info
                };
                pw_client_add_listener(proxy, &client.listener, &events, &client);
            }
        }
        return client.identity;
    }

    void observe(uint32_t id, const char *type, uint32_t version, const spa_dict *props)
    {
        if (!std::strcmp(type, PW_TYPE_INTERFACE_Client)) {
            clientIds.insert(id);
        } else if (!std::strcmp(type, PW_TYPE_INTERFACE_Node)) {
            const auto cls = mediaProperty(props, PW_KEY_MEDIA_CLASS);
            if (!videoSource(cls) && !audioSource(cls)
                && cls != "Stream/Input/Video" && cls != "Stream/Input/Audio")
                return;
            auto *proxy = static_cast<pw_node *>(pw_registry_bind(
                registry, id, type, std::min(version, uint32_t(PW_VERSION_NODE)), 0));
            if (!proxy)
                return;
            auto &node = nodes[id];
            node.proxy = reinterpret_cast<pw_proxy *>(proxy);
            static const pw_node_events events{.version = PW_VERSION_NODE_EVENTS, .info = CaptureNode::info};
            pw_node_add_listener(proxy, &node.listener, &events, &node);
        } else if (!std::strcmp(type, PW_TYPE_INTERFACE_Link)) {
            if (!nodes.contains(mediaProperty(props, PW_KEY_LINK_OUTPUT_NODE).toUInt())
                && !nodes.contains(mediaProperty(props, PW_KEY_LINK_INPUT_NODE).toUInt()))
                return;
            auto *proxy = static_cast<pw_link *>(pw_registry_bind(
                registry, id, type, std::min(version, uint32_t(PW_VERSION_LINK)), 0));
            if (!proxy)
                return;
            auto &link = links[id];
            link.proxy = reinterpret_cast<pw_proxy *>(proxy);
            static const pw_link_events events{.version = PW_VERSION_LINK_EVENTS, .info = CaptureLink::info};
            pw_link_add_listener(proxy, &link.listener, &events, &link);
        }
    }

    pw_loop *loop = nullptr;
    pw_context *context = nullptr;
    pw_core *core = nullptr;
    pw_registry *registry = nullptr;
    spa_hook coreHook{}, registryHook{};
    std::unique_ptr<QSocketNotifier> notifier;
    std::map<uint32_t, CaptureNode> nodes;
    std::map<uint32_t, CaptureLink> links;
    QSet<uint32_t> clientIds;
    std::map<uint32_t, ReceiverClient> clients;
    int sequence = -1;
    bool enumerated = false;
    bool failed = false;
};

CaptureMonitor::CaptureMonitor(QObject *parent) : CaptureMonitor(UsbCameraSource::local(), parent)
{
}

CaptureMonitor::CaptureMonitor(UsbCameraSource source, QObject *parent)
    : QObject(parent), usb_(std::move(source))
{
    connect(&usb_, &UsbCameraMonitor::changed, this, &CaptureMonitor::update);
    retry_.setSingleShot(true);
    startup_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, &CaptureMonitor::connectGraph);
    connect(&startup_, &QTimer::timeout, this, &CaptureMonitor::disconnectGraph);
}

CaptureMonitor::~CaptureMonitor() = default;

void CaptureMonitor::setCheckUsbCameras(bool check)
{
    if (checkUsbCameras_ == check)
        return;
    checkUsbCameras_ = check;
    usb_.setEnabled(enabled_ && check);
    emit checkUsbCamerasChanged();
}

void CaptureMonitor::setEnabled(bool enabled)
{
    if (enabled == enabled_)
        return;
    enabled_ = enabled;
    usb_.setEnabled(enabled_ && checkUsbCameras_);
    if (enabled_)
        connectGraph();
    else {
        captures_.clear();
        disconnectGraph();
    }
    emit enabledChanged();
}

void CaptureMonitor::setCompositorLive(bool live)
{
    if (compositorLive_ == live)
        return;
    compositorLive_ = live;
    if (!live)
        captures_.clear();
    update();
    emit compositorLiveChanged();
}

void CaptureMonitor::captureChanged(bool started, const QString &kind)
{
    if (!enabled_ || !compositorLive_)
        return;
    if (started)
        ++captures_[kind];
    else if (captures_.value(kind) > 0)
        --captures_[kind];
    update();
}

void CaptureMonitor::connectGraph()
{
    graph_ = std::make_unique<Graph>();
    if (!graph_->open(this))
        disconnectGraph();
    else
        startup_.start(5000);
}

void CaptureMonitor::disconnectGraph()
{
    startup_.stop();
    retry_.stop();
    graph_.reset();
    if (enabled_)
        retry_.start(3000);
    update();
}

void CaptureMonitor::update()
{
    int count = 0;
    for (const auto n : std::as_const(captures_))
        count += n;
    const bool ready = enabled_ && graph_ && graph_->ready;
    const bool available = ready && compositorLive_;
    Activity names;
    if (ready)
        names = graph_->recipients(count);
    else if (enabled_ && count > 0)
        names.screen.append(QString());
    usb_.receiversStopped(activity_.cameraDevices - names.cameraDevices);
    const int unmatched = usb_.unmatched(names.cameraDevices);
    if (available == available_ && ready == devicesAvailable_ && activity_ == names
        && usbCameraAvailable_ == usb_.available() && usbCameraCount_ == unmatched)
        return;
    usbCameraAvailable_ = usb_.available();
    usbCameraCount_ = unmatched;
    available_ = available;
    devicesAvailable_ = ready;
    activity_ = std::move(names);
    emit changed();
}

} // namespace HyprShelld
