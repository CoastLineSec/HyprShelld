#include "usb_camera_monitor.h"

#include <QDir>
#include <QFile>
#include <QtConcurrentRun>

#include <systemd/sd-device.h>
#include <systemd/sd-login.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <utility>

namespace HyprShelld {
namespace {
using Access = UsbCameraSource::Access;

QByteArray sessionField(const QByteArray &id, int (*get)(const char *, char **))
{
    char *value = nullptr;
    if (get(id.constData(), &value) < 0)
        return {};
    QByteArray result(value);
    free(value);
    return result;
}

QByteArray localSeat(const QByteArray &id)
{
    uid_t uid;
    if (id.isEmpty() || sd_session_get_uid(id.constData(), &uid) < 0 || uid != getuid()
        || sd_session_is_remote(id.constData()) != 0 || sessionField(id, sd_session_get_type) != "wayland"
        || sessionField(id, sd_session_get_class) != "user")
        return {};
    return sessionField(id, sd_session_get_seat);
}

QByteArray desktopSession()
{
    char *session = nullptr;
    if (sd_pid_get_session(0, &session) >= 0) {
        QByteArray result(session);
        free(session);
        return result;
    }
    const auto inherited = qgetenv("XDG_SESSION_ID");
    if (!inherited.isEmpty())
        return inherited;

    // A user service can be outside the session scope. Only bind it to an
    // unambiguous desktop, even if a different session later takes the seat.
    char **sessions = nullptr;
    const int count = sd_uid_get_sessions(getuid(), 0, &sessions);
    QByteArray result;
    int desktops = 0;
    for (int i = 0; i < count; ++i) {
        if (!localSeat(sessions[i]).isEmpty()) {
            result = sessions[i];
            ++desktops;
        }
        free(sessions[i]);
    }
    free(sessions);
    return desktops == 1 ? result : QByteArray();
}

Access accessForSeat(const QString &node, const QByteArray &seat)
{
    const auto path = QFile::encodeName(node);
    struct stat status{};
    if (seat.isEmpty() || lstat(path.constData(), &status) != 0 || !S_ISCHR(status.st_mode)
        || access(path.constData(), R_OK) != 0)
        return Access::Denied;
    sd_device *raw = nullptr;
    if (sd_device_new_from_devnum(&raw, 'c', status.st_rdev) < 0)
        return Access::Denied;
    const std::unique_ptr<sd_device, decltype(&sd_device_unref)> device(raw, sd_device_unref);
    const char *name = nullptr;
    if (sd_device_get_is_initialized(raw) <= 0 || sd_device_get_devname(raw, &name) < 0 || path != name)
        return Access::Denied;
    const char *assigned = nullptr;
    const int result = sd_device_get_property_value(raw, "ID_SEAT", &assigned);
    if (result == -ENOENT)
        assigned = "seat0";
    else if (result < 0)
        return Access::Denied;
    if (seat != assigned)
        return Access::Denied;
    const char *caps = nullptr;
    if (sd_device_get_property_value(raw, "ID_V4L_CAPABILITIES", &caps) < 0)
        return Access::Denied;
    return QByteArrayView(caps).contains(":capture:") ? Access::Capture : Access::Metadata;
}

QByteArray attribute(const QString &path, const QString &name)
{
    QFile file(path + u'/' + name);
    return file.open(QIODevice::ReadOnly) ? file.read(32).trimmed() : QByteArray();
}

int descriptor(const QString &path, const QString &name)
{
    const auto value = attribute(path, name);
    bool ok;
    const int n = value.toInt(&ok, 16);
    return ok && value.size() == 2 && n >= 0 ? n : -1;
}

struct Function {
    int first;
    int count;
    bool operator==(const Function &) const = default;
};

Function videoFunction(const QString &path, QByteArrayView subclass)
{
    if (attribute(path, "bInterfaceClass") != "0e" || attribute(path, "bInterfaceSubClass") != subclass
        || attribute(path, "iad_bFunctionClass") != "0e"
        || QFileInfo(QFileInfo(path + "/driver").canonicalFilePath()).fileName() != "uvcvideo")
        return {-1, 0};
    const int first = descriptor(path, "iad_bFirstInterface");
    const int count = descriptor(path, "iad_bInterfaceCount");
    const int index = descriptor(path, "bInterfaceNumber");
    if (first < 0 || count < 2 || first + count > 256 || index < first || index >= first + count)
        return {-1, 0};
    return {first, count};
}

bool videoInput(const QString &stream)
{
    const auto setting = attribute(stream, "bAlternateSetting");
    bool ok;
    const int n = setting.toInt(&ok);
    if (!ok || n <= 0 || n > 255)
        return false;
    const QDir dir(stream);
    for (const auto &name : dir.entryList({"ep_*"}, QDir::Dirs, QDir::Unsorted)) {
        const auto endpoint = dir.filePath(name);
        if (attribute(endpoint, "type") == "Isoc" && attribute(endpoint, "direction") == "in")
            return attribute(stream, "bAlternateSetting") == setting;
    }
    return false;
}
} // namespace

UsbCameraSource UsbCameraSource::local()
{
    return {
        [session = QByteArray()]() mutable {
            if (session.isEmpty())
                session = desktopSession();
            if (session.isEmpty() || sd_session_is_active(session.constData()) <= 0)
                return QByteArray();
            return localSeat(session);
        },
        [](const QByteArray &seat) {
            return inspect("/sys/class/video4linux", [&seat](const QString &node) {
                return accessForSeat(node, seat);
            });
        }
    };
}

UsbCameraSample UsbCameraSource::inspect(const QString &videoClass,
    const std::function<Access(const QString &)> &permitted)
{
    UsbCameraSample sample;
    const QDir nodes(videoClass);
    if (!nodes.isReadable())
        return sample;
    sample.available = true;
    struct Camera {
        QSet<QString> paths;
        bool capture = false;
    };
    QHash<QString, Camera> cameras;
    bool denied = false;
    for (const auto &name : nodes.entryList({"video*"}, QDir::Dirs, QDir::Unsorted)) {
        const auto suffix = QStringView(name).sliced(5);
        if (suffix.isEmpty() || !std::ranges::all_of(suffix, [](QChar c) { return c >= u'0' && c <= u'9'; }))
            continue;
        const auto path = "/dev/" + name;
        const auto access = permitted(path);
        if (access == Access::Denied) {
            denied = true;
            continue;
        }
        const auto control = QFileInfo(nodes.filePath(name + "/device")).canonicalFilePath();
        if (control.isEmpty())
            continue;
        auto &camera = cameras[control];
        camera.capture |= access == Access::Capture;
        camera.paths.insert(path);
    }

    for (const auto &[control, camera] : cameras.asKeyValueRange()) {
        if (!camera.capture)
            continue;
        const auto group = videoFunction(control, "01");
        if (!group.count)
            continue;
        const auto device = QFileInfo(control).dir();
        for (const auto &name : device.entryList({"*:*"}, QDir::Dirs, QDir::Unsorted)) {
            const auto stream = device.filePath(name);
            if (videoFunction(stream, "02") != group)
                continue;
            sample.hasDevices = true;
            if (videoInput(stream)) {
                sample.active.append(camera.paths);
                break;
            }
        }
    }
    if (!sample.hasDevices && denied)
        sample.available = false;
    return sample;
}

UsbCameraMonitor::UsbCameraMonitor(UsbCameraSource source) : source_(std::move(source))
{
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &UsbCameraMonitor::check);
    connect(&worker_, &QFutureWatcher<UsbCameraSample>::finished, this, [this] {
        pending_ = false;
        auto sample = worker_.future().takeResult();
        if (!enabled_)
            return;
        if (source_.activeSeat() != seat_) {
            clear();
            check();
            return;
        }
        if (stale_) {
            check();
            return;
        }
        // The UVC alternate setting changes without a sysfs notification.
        timer_.start(sample.hasDevices ? 500 : 3000);
        publish(std::move(sample));
    });
}

UsbCameraMonitor::~UsbCameraMonitor()
{
    notifier_.reset();
    sd_login_monitor_unref(login_);
}

void UsbCameraMonitor::setEnabled(bool enabled)
{
    if (enabled == enabled_)
        return;
    enabled_ = enabled;
    if (!enabled) {
        notifier_.reset();
        login_ = sd_login_monitor_unref(login_);
        clear();
        return;
    }
    if (sd_login_monitor_new("session", &login_) >= 0) {
        notifier_ = std::make_unique<QSocketNotifier>(sd_login_monitor_get_fd(login_), QSocketNotifier::Read);
        connect(notifier_.get(), &QSocketNotifier::activated, this, [this] {
            sd_login_monitor_flush(login_);
            if (source_.activeSeat() != seat_) {
                clear();
                check();
            }
        });
    }
    check();
}

void UsbCameraMonitor::check()
{
    if (!enabled_ || pending_)
        return;
    seat_ = source_.activeSeat();
    if (seat_.isEmpty()) {
        timer_.start(3000);
        publish({});
        return;
    }
    pending_ = true;
    stale_ = false;
    worker_.setFuture(QtConcurrent::run(source_.sample, seat_));
}

void UsbCameraMonitor::clear()
{
    timer_.stop();
    seat_.clear();
    stale_ = true;
    publish({});
}

void UsbCameraMonitor::publish(UsbCameraSample sample)
{
    if (sample_.available == sample.available && sample_.active == sample.active)
        return;
    sample_ = std::move(sample);
    emit changed();
}

void UsbCameraMonitor::receiversStopped(const QSet<QString> &paths)
{
    if (!enabled_ || paths.isEmpty())
        return;
    // A sample taken before PipeWire released the camera cannot establish
    // independent use. Keep other cameras visible while checking it again.
    sample_.active.removeIf([&](const auto &group) { return group.intersects(paths); });
    if (pending_)
        stale_ = true;
    else
        timer_.start(0);
}

int UsbCameraMonitor::unmatched(const QSet<QString> &pipeWirePaths) const
{
    return std::ranges::count_if(sample_.active, [&](const auto &paths) {
        return !paths.intersects(pipeWirePaths);
    });
}

} // namespace HyprShelld
