#include "capture_monitor.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QTest>

#include <pipewire/pipewire.h>
#include <pipewire/filter.h>

#include <atomic>

using HyprShelld::CaptureMonitor;
using HyprShelld::UsbCameraSample;
using HyprShelld::UsbCameraSource;

namespace {
// Run each endpoint as its own client. The private server has no device
// manager and the filters have no process callback or access to audio or video samples.
int endpoint(char **argv)
{
    pw_init(nullptr, nullptr);
    auto *loop = pw_main_loop_new(nullptr);
    const QByteArrayView cls(argv[2]);
    const bool output = !cls.startsWith("Stream/Input/");
    const bool audio = cls.contains("Audio");
    // As with an XDPH portal share, the app name belongs to the client,
    // while the input node exposes only its client ID and stream metadata.
    auto *context = pw_context_new(pw_main_loop_get_loop(loop), nullptr, 0);
    auto *client = pw_properties_new(PW_KEY_APP_NAME, argv[4], nullptr);
    if (argv[7] && QByteArrayView(argv[7]) == "client")
        pw_properties_set(client, "pipewire.access.portal.app_id", argv[8]);
    auto *core = pw_context_connect(context, client, 0);
    if (!core)
        return 2;
    auto *props = pw_properties_new(PW_KEY_NODE_NAME, argv[3],
        PW_KEY_MEDIA_CLASS, argv[2], PW_KEY_MEDIA_TYPE, audio ? "Audio" : "Video",
        PW_KEY_MEDIA_ROLE, argv[5], PW_KEY_MEDIA_NAME, argv[6], nullptr);
    if (argv[7] && QByteArrayView(argv[7]) != "client")
        pw_properties_set(props, argv[7], argv[8]);
    auto *filter = pw_filter_new(core, argv[6], props);
    if (!filter)
        return 2;
    for (int i = 0; i < (audio ? 2 : 1); ++i) {
        const auto *port = output ? (i ? "right-out" : "out") : (i ? "right-in" : "in");
        if (!pw_filter_add_port(filter, output ? PW_DIRECTION_OUTPUT : PW_DIRECTION_INPUT,
                PW_FILTER_PORT_FLAG_NONE, 8, pw_properties_new(PW_KEY_PORT_NAME, port, PW_KEY_FORMAT_DSP,
                    audio ? "32 bit float mono audio" : "32 bit float RGBA video", nullptr), nullptr, 0))
            return 2;
    }
    if (pw_filter_connect(filter, PW_FILTER_FLAG_NONE, nullptr, 0) < 0)
        return 2;
    return pw_main_loop_run(loop);
}

class Process : public QProcess {
public:
    ~Process() override { stop(); }
    void stop()
    {
        if (state() != NotRunning) {
            terminate();
            if (!waitForFinished(1000)) {
                kill();
                waitForFinished();
            }
        }
    }
};

bool hasPort(const QString &port)
{
    QProcess list;
    list.start("pw-link", {port.endsWith("in") ? "-i" : "-o"});
    return list.waitForFinished(1500) && list.readAllStandardOutput().contains(port.toUtf8());
}
} // namespace

class ScreenCaptureTest : public QObject {
    Q_OBJECT
    QTemporaryDir runtime;
    Process server;
    const QString self = QCoreApplication::applicationFilePath();

private slots:
    void initTestCase()
    {
        QVERIFY(runtime.isValid());
        for (auto *key : {"HOME", "XDG_RUNTIME_DIR", "PIPEWIRE_RUNTIME_DIR", "XDG_CONFIG_HOME",
                          "XDG_STATE_HOME", "XDG_CACHE_HOME"})
            qputenv(key, runtime.path().toUtf8());
        for (auto *key : {"PIPEWIRE_PROPS", "PIPEWIRE_CONFIG_DIR", "PIPEWIRE_CONFIG_NAME", "PIPEWIRE_CORE"})
            qunsetenv(key);
        qputenv("PIPEWIRE_REMOTE", "pipewire-0");
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent");
        qputenv("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent");

        server.start("pipewire");
        QVERIFY(server.waitForStarted());
        QTRY_VERIFY(QFile::exists(runtime.filePath("pipewire-0")));
    }

    void liveGraph()
    {
        Process source, webcam, obs, browser, other, unnamed;
        source.start(self, {"endpoint", "Video/Source", "desktop", "Portal", "Video", "xdph-streaming-1"});
        webcam.start(self, {"endpoint", "Video/Source", "camera", "Camera", "Camera", "Private title"});
        obs.start(self, {"endpoint", "Stream/Input/Video", "preview", "obs", "Screen", "Private window title"});
        browser.start(self, {"endpoint", "Stream/Input/Video", "browser", "Firefox", "Screen", "Private tab title"});
        other.start(self, {"endpoint", "Stream/Input/Video", "second", "obs", "Screen", "Second stream"});
        unnamed.start(self, {"endpoint", "Stream/Input/Video", "unnamed", "xdg-desktop-portal-hyprland", "Screen", "Private title"});
        for (const auto *name : {"desktop:out", "camera:out", "preview:in", "browser:in", "second:in", "unnamed:in"})
            QTRY_VERIFY(hasPort(name));

        CaptureMonitor monitor;
        monitor.setCompositorLive(true);
        monitor.setEnabled(true);
        QTRY_VERIFY(monitor.available());
        QVERIFY(!monitor.active());
        QCOMPARE(QProcess::execute("pw-link", {"camera:out", "browser:in"}), 0);
        QCOMPARE(QProcess::execute("pw-link", {"desktop:out", "preview:in"}), 0);
        QTRY_COMPARE(monitor.applications(), QStringList{"OBS Studio"});
        QTRY_COMPARE(monitor.cameraApplications(), QStringList{"Firefox"});
        QVERIFY(monitor.microphoneApplications().isEmpty());
        // An existing share is discoverable when the bar appears.
        monitor.setEnabled(false);
        QVERIFY(!monitor.available() && !monitor.active());
        QVERIFY(!monitor.devicesAvailable() && monitor.cameraApplications().isEmpty());
        monitor.setEnabled(true);
        QTRY_COMPARE(monitor.applications(), QStringList{"OBS Studio"});
        QTRY_COMPARE(monitor.cameraApplications(), QStringList{"Firefox"});
        monitor.captureChanged(true, "monitor");
        QCOMPARE(monitor.applications(), QStringList{"OBS Studio"});
        monitor.captureChanged(true, "window");
        QCOMPARE(monitor.applications(), (QStringList{"", "OBS Studio"}));
        monitor.captureChanged(false, "region");
        QCOMPARE(monitor.applications().size(), 2);
        monitor.captureChanged(false, "window");
        QCOMPARE(monitor.applications(), QStringList{"OBS Studio"});
        monitor.captureChanged(false, "monitor");

        QCOMPARE(QProcess::execute("pw-link", {"-d", "camera:out", "browser:in"}), 0);
        QCOMPARE(QProcess::execute("pw-link", {"desktop:out", "second:in"}), 0);
        QCOMPARE(QProcess::execute("pw-link", {"desktop:out", "browser:in"}), 0);
        QTRY_COMPARE(monitor.applications(), (QStringList{"Firefox", "OBS Studio"}));
        QVERIFY(monitor.cameraApplications().isEmpty());
        QCOMPARE(QProcess::execute("pw-link", {"desktop:out", "unnamed:in"}), 0);
        QTRY_COMPARE(monitor.applications(), (QStringList{"", "Firefox", "OBS Studio"}));
        unnamed.stop();
        browser.stop();
        obs.stop();
        QTRY_COMPARE(monitor.applications(), QStringList{"OBS Studio"});
        QCOMPARE(QProcess::execute("pw-link", {"-d", "desktop:out", "second:in"}), 0);
        QTRY_VERIFY(!monitor.active());
        QVERIFY(monitor.available());

        monitor.captureChanged(true, "window");
        monitor.captureChanged(true, "window");
        monitor.captureChanged(false, "window");
        QCOMPARE(monitor.applications(), QStringList{QString()});
        monitor.setCompositorLive(false);
        QVERIFY(!monitor.active() && !monitor.available());
        monitor.setCompositorLive(true);
        QCOMPARE(QProcess::execute("pw-link", {"desktop:out", "second:in"}), 0);
        QTRY_COMPARE(monitor.applications(), QStringList{"OBS Studio"});
        QCOMPARE(QProcess::execute("pw-link", {"camera:out", "second:in"}), 0);
        QTRY_COMPARE(monitor.cameraApplications(), QStringList{"OBS Studio"});
        server.stop();
        QTRY_VERIFY(!monitor.available() && !monitor.active());
        QVERIFY(!monitor.devicesAvailable() && monitor.cameraApplications().isEmpty());
        monitor.captureChanged(true, "region");
        QCOMPARE(monitor.applications(), QStringList{QString()});
        monitor.captureChanged(false, "region");
        server.start("pipewire");
        QVERIFY(server.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(monitor.available(), 8000);
        QVERIFY(!monitor.active() && monitor.devicesAvailable());
        QVERIFY(monitor.microphoneApplications().isEmpty() && monitor.cameraApplications().isEmpty());
    }

    void usbInterfaceEvidence()
    {
        using Access = UsbCameraSource::Access;
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto nodes = root.filePath("video4linux");
        const auto control = root.filePath("usb/1-2:1.0");
        const auto stream = root.filePath("usb/1-2:1.1");
        const auto endpoint = stream + "/ep_81";
        const auto driver = root.filePath("drivers/uvcvideo");
        auto put = [](const QString &path, const QByteArray &value) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QCOMPARE(file.write(value), value.size());
        };
        QVERIFY(QDir().mkpath(driver));
        QVERIFY(QDir().mkpath(control));
        QVERIFY(QDir().mkpath(endpoint));
        for (const auto &path : {control, stream}) {
            QVERIFY(QFile::link(driver, path + "/driver"));
            put(path + "/bInterfaceClass", "0e\n");
            put(path + "/bInterfaceSubClass", path == control ? "01" : "02");
            put(path + "/bInterfaceNumber", path == control ? "00" : "01");
            put(path + "/iad_bFunctionClass", "0e");
            put(path + "/iad_bFirstInterface", "00");
            put(path + "/iad_bInterfaceCount", "02");
        }
        for (const auto *name : {"video0", "video1", "video2x"}) {
            const auto node = nodes + "/" + name;
            QVERIFY(QDir().mkpath(node));
            QVERIFY(QFile::link(control, node + "/device"));
        }
        auto access = Access::Capture;
        const auto read = [&] {
            return UsbCameraSource::inspect(nodes, [access](const QString &node) {
                return node == "/dev/video1" ? Access::Metadata : access;
            });
        };
        put(endpoint + "/type", "Isoc\n");
        put(endpoint + "/direction", "in\n");
        put(stream + "/bAlternateSetting", " 0\n");
        QVERIFY(read().available && read().hasDevices && read().active.isEmpty());
        put(stream + "/bAlternateSetting", "10\n");
        QCOMPARE(read().active, (QList<QSet<QString>>{{"/dev/video0", "/dev/video1"}}));
        access = Access::Denied;
        QVERIFY(!read().available && read().active.isEmpty()); // A readable metadata node alone is insufficient.
        access = Access::Capture;
        for (const auto &value : {"", "0", "-1", "256", "malformed"}) {
            put(stream + "/bAlternateSetting", value);
            QVERIFY(read().active.isEmpty());
        }
        put(stream + "/bAlternateSetting", "1");
        put(endpoint + "/type", "Bulk");
        QVERIFY(read().active.isEmpty());
        put(endpoint + "/type", "Isoc");
        put(endpoint + "/direction", "out");
        QVERIFY(read().active.isEmpty());
        put(endpoint + "/direction", "in");
        put(stream + "/bInterfaceClass", "01"); // Audio on a composite device.
        QVERIFY(read().active.isEmpty());
        put(stream + "/bInterfaceClass", "0e");
        put(stream + "/iad_bFirstInterface", "01"); // Different function on the same USB device.
        QVERIFY(read().active.isEmpty());
        put(stream + "/iad_bFirstInterface", "00");
        QCOMPARE(read().active.size(), 1);
        QVERIFY(QFile::remove(stream + "/driver"));
        QVERIFY(read().active.isEmpty());
        QVERIFY(QFile::link(driver, stream + "/driver"));
        QVERIFY(QFile::remove(nodes + "/video0/device"));
        QVERIFY(read().active.isEmpty());
        QVERIFY(QDir().rename(nodes, nodes + "-removed"));
        QVERIFY(!read().available && read().active.isEmpty());
    }

    void usbSessionAndLateResult()
    {
        struct State {
            QSemaphore release;
            std::atomic_int samples = 0;
            QByteArray seat = "seat0";
        };
        auto state = std::make_shared<State>();
        CaptureMonitor monitor({
            [state] { return state->seat; },
            [state](const QByteArray &) {
                const int number = ++state->samples;
                if (number == 1)
                    state->release.tryAcquire(1, 4000);
                return UsbCameraSample{true, true, number == 2 ? QList<QSet<QString>>{}
                    : QList<QSet<QString>>{{"/dev/video0"}}};
            }
        }, nullptr);
        QVERIFY(!monitor.checkUsbCameras());
        monitor.setEnabled(true);
        QTRY_VERIFY(monitor.devicesAvailable());
        QCOMPARE(state->samples.load(), 0);
        monitor.setCheckUsbCameras(true);
        QTRY_COMPARE(state->samples.load(), 1);
        monitor.setEnabled(false);
        QVERIFY(!monitor.usbCameraAvailable());
        QCOMPARE(monitor.usbCameraCount(), 0);
        bool stale = false;
        connect(&monitor, &CaptureMonitor::changed, this, [&] {
            if (state->samples.load() <= 2 && monitor.usbCameraCount())
                stale = true;
        });
        monitor.setEnabled(true);
        state->release.release();
        QTRY_VERIFY(monitor.usbCameraAvailable());
        QVERIFY(!stale);
        QTRY_COMPARE(monitor.usbCameraCount(), 1);
        state->seat.clear();
        QTRY_VERIFY(!monitor.usbCameraAvailable());
        QCOMPARE(monitor.usbCameraCount(), 0);
        QVERIFY(monitor.devicesAvailable());
        const int paused = state->samples.load();
        QTest::qWait(650);
        QCOMPARE(state->samples.load(), paused);
        state->seat = "seat0";
        QTRY_COMPARE(monitor.usbCameraCount(), 1);
        monitor.setCheckUsbCameras(false);
        QVERIFY(!monitor.usbCameraAvailable());
        QCOMPARE(monitor.usbCameraCount(), 0);
        QVERIFY(monitor.devicesAvailable());
    }

    void stoppedCameraDoesNotReappearAsUsb()
    {
        Process camera, call;
        camera.start(self, {"endpoint", "Video/Source", "camera", "Device", "Camera", "Video",
            "api.v4l2.path", "/dev/video0"});
        call.start(self, {"endpoint", "Stream/Input/Video", "call", "Firefox", "Camera", "Call"});
        QTRY_VERIFY(hasPort("camera:out") && hasPort("call:in"));
        QCOMPARE(QProcess::execute("pw-link", {"camera:out", "call:in"}), 0);
        struct State {
            QSemaphore release;
            std::atomic_int samples = 0;
        };
        auto state = std::make_shared<State>();
        CaptureMonitor monitor({
            [] { return QByteArray("seat0"); },
            [state](const QByteArray &) {
                const int number = ++state->samples;
                if (number == 2)
                    state->release.tryAcquire(1, 4000);
                UsbCameraSample sample{true, true, {{"/dev/video2"}}};
                if (number <= 2)
                    sample.active.append(QSet<QString>{"/dev/video0", "/dev/video1"});
                return sample;
            }
        }, nullptr);
        monitor.setEnabled(true);
        QTRY_COMPARE(monitor.cameraApplications().size(), 1);
        monitor.setCheckUsbCameras(true);
        QTRY_COMPARE(monitor.usbCameraCount(), 1);
        QTRY_COMPARE(state->samples.load(), 2);
        // Keep the second USB camera visible through both the disconnect and
        // a delayed sample that still includes the first camera.
        connect(&monitor, &CaptureMonitor::changed, this, [&] {
            QCOMPARE(monitor.usbCameraCount(), 1);
        });
        call.stop();
        QTRY_VERIFY(monitor.cameraApplications().isEmpty());
        state->release.release();
        QTRY_VERIFY(state->samples.load() >= 4);
        QCOMPARE(monitor.usbCameraCount(), 1);
    }

    void usbWithPipeWire()
    {
        Process camera, second, call, preview;
        camera.start(self, {"endpoint", "Video/Source", "camera1", "Device", "Camera", "Video",
            "api.v4l2.path", "/dev/video0"});
        second.start(self, {"endpoint", "Video/Source", "camera2", "Device", "Camera", "Video",
            "api.v4l2.path", "/dev/video2"});
        call.start(self, {"endpoint", "Stream/Input/Video", "call", "Firefox", "Camera", "Private call"});
        preview.start(self, {"endpoint", "Stream/Input/Video", "preview", "obs", "Camera", "Private title"});
        for (const auto *name : {"camera1:out", "camera2:out", "call:in", "preview:in"})
            QTRY_VERIFY(hasPort(name));

        CaptureMonitor monitor({
            [] { return QByteArray("seat0"); },
            [](const QByteArray &) {
                return UsbCameraSample{true, true, {{"/dev/video0", "/dev/video1"}, {"/dev/video2"}}};
            }
        }, nullptr);
        monitor.setCheckUsbCameras(true);
        QVERIFY(!monitor.usbCameraAvailable());
        monitor.setEnabled(true);
        QTRY_VERIFY(monitor.devicesAvailable());
        QTRY_COMPARE(monitor.usbCameraCount(), 2);
        QCOMPARE(QProcess::execute("pw-link", {"camera1:out", "call:in"}), 0);
        QTRY_COMPARE(monitor.cameraApplications(), QStringList{"Firefox"});
        QCOMPARE(monitor.usbCameraCount(), 1);
        QCOMPARE(QProcess::execute("pw-link", {"camera1:out", "preview:in"}), 0);
        QTRY_COMPARE(monitor.cameraApplications().size(), 2);
        QCOMPARE(monitor.usbCameraCount(), 1);
        QCOMPARE(QProcess::execute("pw-link", {"camera2:out", "preview:in"}), 0);
        QTRY_COMPARE(monitor.usbCameraCount(), 0);
        QCOMPARE(monitor.cameraApplications(), (QStringList{"Firefox", "OBS Studio"}));
        monitor.setEnabled(false);
        QVERIFY(monitor.cameraApplications().isEmpty() && !monitor.usbCameraAvailable());
        QCOMPARE(monitor.usbCameraCount(), 0);
        monitor.setEnabled(true);
        QTRY_COMPARE(monitor.cameraApplications().size(), 2);
        QTRY_VERIFY(monitor.usbCameraAvailable());
        QCOMPARE(monitor.usbCameraCount(), 0);
        second.stop();
        QTRY_COMPARE(monitor.usbCameraCount(), 1);
        QCOMPARE(monitor.cameraApplications().size(), 2);
        server.stop();
        QTRY_VERIFY(!monitor.devicesAvailable());
        QTRY_COMPARE(monitor.usbCameraCount(), 2);
        QVERIFY(monitor.cameraApplications().isEmpty());
        server.start("pipewire");
        QVERIFY(server.waitForStarted());
        QTRY_VERIFY(QFile::exists(runtime.filePath("pipewire-0")));
    }

    void browserAndFlatpakIdentities()
    {
        Process mic, chromium, screen, browser, firefox, first, second, malformed;
        mic.start(self, {"endpoint", "Audio/Source/Virtual", "virtual", "Device", "Music", "Source"});
        chromium.start(self, {"endpoint", "Stream/Input/Audio", "chromemic", "Chromium input",
            "Communication", "Private call"});
        screen.start(self, {"endpoint", "Video/Source", "screen", "Portal", "Screen", "Private window"});
        browser.start(self, {"endpoint", "Stream/Input/Video", "chromeview", "chromium", "Screen", "Private tab"});
        firefox.start(self, {"endpoint", "Stream/Input/Video", "foxview", "firefox", "Screen", "Private tab"});
        // Pulse exposes the ID on the stream, whereas native video clients
        // can expose it only on the PipeWire client. Both apps use one name.
        first.start(self, {"endpoint", "Stream/Input/Audio", "call1", "Demo Call", "Communication",
            "Private call", "pipewire.access.portal.app_id", "org.example.Meeting"});
        second.start(self, {"endpoint", "Stream/Input/Audio", "call2", "Demo Call", "Communication",
            "Private call", "client", "org.example.Recorder"});
        malformed.start(self, {"endpoint", "Stream/Input/Audio", "badid", "portal", "Communication",
            "Private call", "pipewire.access.portal.app_id", "file:///missing.desktop"});
        for (const auto *name : {"virtual:out", "screen:out", "chromemic:in", "chromeview:in",
                                 "foxview:in", "call1:in", "call2:in", "badid:in"})
            QTRY_VERIFY(hasPort(name));

        CaptureMonitor monitor;
        monitor.setEnabled(true);
        monitor.setCompositorLive(true);
        QTRY_VERIFY(monitor.available());
        for (const auto *port : {"call1:in", "call2:in", "chromemic:in", "badid:in"})
            QCOMPARE(QProcess::execute("pw-link", {"virtual:out", port}), 0);
        for (const auto *port : {"chromeview:in", "foxview:in"})
            QCOMPARE(QProcess::execute("pw-link", {"screen:out", port}), 0);
        QTRY_COMPARE(monitor.applications(), (QStringList{"Chromium", "Firefox"}));
        QTRY_COMPARE(monitor.microphoneApplications(),
            (QStringList{"", "Chromium", "org.example.Meeting", "org.example.Recorder"}));
        QVERIFY(monitor.cameraApplications().isEmpty());
        first.stop();
        malformed.stop();
        chromium.stop();
        QTRY_COMPARE(monitor.microphoneApplications(), QStringList{"org.example.Recorder"});
        QCOMPARE(monitor.applications(), (QStringList{"Chromium", "Firefox"}));
    }

    void simultaneousDevices()
    {
        Process mic, camera, desktop, speaker, call, recorder, video, preview, share, mixer;
        mic.start(self, {"endpoint", "Audio/Source", "mic", "Device", "Music", "Line input"});
        camera.start(self, {"endpoint", "Video/Source", "webcam", "Device", "Video", "Webcam", "device.api", "v4l2"});
        desktop.start(self, {"endpoint", "Video/Source", "panel", "Portal", "Screen", "Private title"});
        speaker.start(self, {"endpoint", "Audio/Sink", "speaker", "Device", "Music", "Playback"});
        call.start(self, {"endpoint", "Stream/Input/Audio", "call", "Firefox", "Communication", "Private call"});
        recorder.start(self, {"endpoint", "Stream/Input/Audio", "recorder", "pipewire-pulse", "Music", "Private title",
            PW_KEY_APP_NAME, "Recorder"});
        video.start(self, {"endpoint", "Stream/Input/Video", "video", "Firefox", "Camera", "Private call"});
        preview.start(self, {"endpoint", "Stream/Input/Video", "player", "portal", "Camera", "Private title"});
        share.start(self, {"endpoint", "Stream/Input/Video", "share", "obs", "Camera", "Private title"});
        mixer.start(self, {"endpoint", "Stream/Input/Audio", "mixer", "Mixer", "Music", "Monitor",
            PW_KEY_STREAM_CAPTURE_SINK, "true"});
        for (const auto *name : {"mic:right-out", "webcam:out", "panel:out", "speaker:out", "call:right-in",
                                 "recorder:in", "video:in", "player:in", "share:in", "mixer:in"})
            QTRY_VERIFY(hasPort(name));

        // The player asks for a camera, but its source is unclassified. Neither
        // a sink monitor nor a stream marked as a sink capture is a microphone.
        Process generic;
        generic.start(self, {"endpoint", "Video/Source", "movie", "Device", "Video", "Camera"});
        QTRY_VERIFY(hasPort("movie:out"));
        QCOMPARE(QProcess::execute("pw-link", {"movie:out", "player:in"}), 0);
        QCOMPARE(QProcess::execute("pw-link", {"speaker:out", "recorder:in"}), 0);
        QCOMPARE(QProcess::execute("pw-link", {"mic:out", "mixer:in"}), 0);
        CaptureMonitor monitor;
        monitor.setEnabled(true);
        QTRY_VERIFY(monitor.devicesAvailable());
        QVERIFY(!monitor.available());
        QVERIFY(monitor.microphoneApplications().isEmpty() && monitor.cameraApplications().isEmpty());

        QCOMPARE(QProcess::execute("pw-link", {"mic:out", "call:in"}), 0);
        QCOMPARE(QProcess::execute("pw-link", {"mic:right-out", "call:right-in"}), 0);
        QCOMPARE(QProcess::execute("pw-link", {"webcam:out", "video:in"}), 0);
        QTRY_COMPARE(monitor.microphoneApplications(), QStringList{"Firefox"});
        QTRY_COMPARE(monitor.cameraApplications(), QStringList{"Firefox"});
        monitor.setCompositorLive(true);
        QCOMPARE(QProcess::execute("pw-link", {"mic:out", "recorder:in"}), 0);
        QCOMPARE(QProcess::execute("pw-link", {"webcam:out", "player:in"}), 0);
        QCOMPARE(QProcess::execute("pw-link", {"panel:out", "share:in"}), 0);
        QTRY_COMPARE(monitor.applications(), QStringList{"OBS Studio"});
        QTRY_COMPARE(monitor.microphoneApplications(), (QStringList{"Firefox", "Recorder"}));
        QTRY_COMPARE(monitor.cameraApplications(), (QStringList{"", "Firefox"}));

        monitor.setCompositorLive(false);
        QCOMPARE(QProcess::execute("pw-link", {"-d", "mic:out", "call:in"}), 0);
        recorder.stop();
        preview.stop();
        QTRY_COMPARE(monitor.microphoneApplications(), QStringList{"Firefox"});
        QTRY_COMPARE(monitor.cameraApplications(), QStringList{"Firefox"});
        QVERIFY(monitor.devicesAvailable());
        call.stop();
        QTRY_VERIFY(monitor.microphoneApplications().isEmpty());
        QCOMPARE(monitor.cameraApplications(), QStringList{"Firefox"});
        camera.stop();
        QTRY_VERIFY(monitor.cameraApplications().isEmpty());
        QCOMPARE(monitor.applications(), QStringList{"OBS Studio"});
    }
};

int main(int argc, char **argv)
{
    if ((argc == 7 || argc == 9) && QByteArrayView(argv[1]) == "endpoint")
        return endpoint(argv);
    QCoreApplication app(argc, argv);
    ScreenCaptureTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "screen_capture_test.moc"
