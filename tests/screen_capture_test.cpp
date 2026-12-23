#include "screen_capture_monitor.h"

#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <pipewire/pipewire.h>
#include <pipewire/filter.h>

using HyprShelld::ScreenCaptureMonitor;

namespace {
// Run each endpoint as its own client. The private server has no device
// manager and the filters have no process callback or real video data.
int endpoint(char **argv)
{
    pw_init(nullptr, nullptr);
    auto *loop = pw_main_loop_new(nullptr);
    const bool output = QByteArrayView(argv[2]) == "source";
    // As with an XDPH portal share, the app name belongs to the client,
    // while the input node exposes only its client ID and stream metadata.
    auto *context = pw_context_new(pw_main_loop_get_loop(loop), nullptr, 0);
    auto *core = pw_context_connect(context, pw_properties_new(PW_KEY_APP_NAME, argv[4], nullptr), 0);
    if (!core)
        return 2;
    auto *props = pw_properties_new(PW_KEY_NODE_NAME, argv[3],
        PW_KEY_MEDIA_CLASS, output ? "Video/Source" : "Stream/Input/Video",
        PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_ROLE, argv[5], PW_KEY_MEDIA_NAME, argv[6], nullptr);
    auto *filter = pw_filter_new(core, argv[6], props);
    if (!filter || !pw_filter_add_port(filter, output ? PW_DIRECTION_OUTPUT : PW_DIRECTION_INPUT,
            PW_FILTER_PORT_FLAG_NONE, 8, pw_properties_new(PW_KEY_PORT_NAME, output ? "out" : "in",
                PW_KEY_FORMAT_DSP, "32 bit float RGBA video", nullptr), nullptr, 0)
        || pw_filter_connect(filter, PW_FILTER_FLAG_NONE, nullptr, 0) < 0)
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
    list.start("pw-link", {port.endsWith(":in") ? "-i" : "-o"});
    return list.waitForFinished(1500) && list.readAllStandardOutput().contains(port.toUtf8());
}
} // namespace

class ScreenCaptureTest : public QObject {
    Q_OBJECT
private slots:
    void liveGraph()
    {
        QTemporaryDir runtime;
        QVERIFY(runtime.isValid());
        for (auto *key : {"HOME", "XDG_RUNTIME_DIR", "PIPEWIRE_RUNTIME_DIR", "XDG_CONFIG_HOME",
                          "XDG_STATE_HOME", "XDG_CACHE_HOME"})
            qputenv(key, runtime.path().toUtf8());
        for (auto *key : {"PIPEWIRE_PROPS", "PIPEWIRE_CONFIG_DIR", "PIPEWIRE_CONFIG_NAME", "PIPEWIRE_CORE"})
            qunsetenv(key);
        qputenv("PIPEWIRE_REMOTE", "pipewire-0");
        qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent");
        qputenv("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent");

        Process server, source, webcam, obs, browser, other, unnamed;
        server.start("pipewire");
        QVERIFY(server.waitForStarted());
        QTRY_VERIFY(QFile::exists(runtime.filePath("pipewire-0")));
        const auto self = QCoreApplication::applicationFilePath();
        source.start(self, {"endpoint", "source", "desktop", "Portal", "Video", "xdph-streaming-1"});
        webcam.start(self, {"endpoint", "source", "camera", "Camera", "Camera", "Private title"});
        obs.start(self, {"endpoint", "input", "preview", "obs", "Screen", "Private window title"});
        browser.start(self, {"endpoint", "input", "browser", "Firefox", "Screen", "Private tab title"});
        other.start(self, {"endpoint", "input", "second", "obs", "Screen", "Second stream"});
        unnamed.start(self, {"endpoint", "input", "unnamed", "xdg-desktop-portal-hyprland", "Screen", "Private title"});
        for (const auto *name : {"desktop:out", "camera:out", "preview:in", "browser:in", "second:in", "unnamed:in"})
            QTRY_VERIFY(hasPort(name));

        ScreenCaptureMonitor monitor;
        monitor.setCompositorLive(true);
        monitor.setEnabled(true);
        QTRY_VERIFY(monitor.available());
        QVERIFY(!monitor.active());
        QCOMPARE(QProcess::execute("pw-link", {"camera:out", "browser:in"}), 0);
        QCOMPARE(QProcess::execute("pw-link", {"desktop:out", "preview:in"}), 0);
        QTRY_COMPARE(monitor.applications(), QStringList{"OBS Studio"});
        // An existing share is discoverable when the bar appears.
        monitor.setEnabled(false);
        QVERIFY(!monitor.available() && !monitor.active());
        monitor.setEnabled(true);
        QTRY_COMPARE(monitor.applications(), QStringList{"OBS Studio"});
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
        server.stop();
        QTRY_VERIFY(!monitor.available() && !monitor.active());
        monitor.captureChanged(true, "region");
        QCOMPARE(monitor.applications(), QStringList{QString()});
        monitor.captureChanged(false, "region");
        server.start("pipewire");
        QVERIFY(server.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(monitor.available(), 8000);
        QVERIFY(!monitor.active());
    }
};

int main(int argc, char **argv)
{
    if (argc == 7 && QByteArrayView(argv[1]) == "endpoint")
        return endpoint(argv);
    QCoreApplication app(argc, argv);
    ScreenCaptureTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "screen_capture_test.moc"
