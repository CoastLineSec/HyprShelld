#include "capture_monitor.h"

#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <pipewire/pipewire.h>
#include <pipewire/filter.h>

using HyprShelld::CaptureMonitor;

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
