#include "lock_login/presentation.h"
#include "config/color_config.h"
#include "config/wallpaper_config.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QDir>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>
#include <sys/stat.h>

using namespace HyprShelld;

class ConfigFixture : public QDBusVirtualObject {
    Q_OBJECT
public:
    QVariantMap values;
    bool mutate = false;
    int calls = 0;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        if (message.interface() != QStringLiteral("org.freedesktop.DBus.Properties")
            || message.member() != QStringLiteral("GetAll")) return false;
        if (mutate && ++calls > 1) values[QStringLiteral("Revision")] = qulonglong(2);
        connection.send(message.createReply(QVariant::fromValue(values)));
        return true;
    }
};

class LockPrepareTest : public QObject {
    Q_OBJECT
    QTemporaryDir temporary_{QStringLiteral("/tmp/hsd-lock-prep-XXXXXX")};
    QProcess daemon_;
    std::optional<QDBusConnection> bus_;
    ConfigFixture config_;
    QByteArray address_;
    QByteArray run(const QProcessEnvironment &environment, int expectedCode) {
        QProcess child;
        child.setProcessEnvironment(environment);
        child.start(QStringLiteral(LOCK_PREPARE_FIXTURE), {});
        if (!child.waitForStarted(1000)) return "START_FAILED";
        QElapsedTimer elapsed; elapsed.start();
        while (child.state() != QProcess::NotRunning && elapsed.elapsed() < 3000) {
            QCoreApplication::processEvents();
            child.waitForFinished(5);
        }
        if (child.state() != QProcess::NotRunning) { child.kill(); child.waitForFinished(1000); return "TIMEOUT"; }
        if (child.exitStatus() != QProcess::NormalExit || child.exitCode() != expectedCode)
            return "BAD_EXIT:" + QByteArray::number(child.exitCode()) + ':' + child.readAllStandardError();
        return child.readAllStandardOutput();
    }
    QProcessEnvironment environment(const QString &runtime) const {
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), QString::fromUtf8(address_));
        env.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime);
        env.insert(QStringLiteral("HOME"), temporary_.path());
        env.insert(QStringLiteral("XDG_CONFIG_HOME"), temporary_.filePath(QStringLiteral("config")));
        env.insert(QStringLiteral("XDG_CACHE_HOME"), temporary_.filePath(QStringLiteral("cache")));
        env.remove(QStringLiteral("WAYLAND_DISPLAY"));
        env.remove(QStringLiteral("DISPLAY"));
        env.remove(QStringLiteral("HYPRLAND_INSTANCE_SIGNATURE"));
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        return env;
    }
private slots:
    void initTestCase() {
        QVERIFY(temporary_.isValid());
        QFile config(temporary_.filePath(QStringLiteral("bus.conf")));
        QVERIFY(config.open(QIODevice::WriteOnly));
        const auto bytes = QByteArray("<busconfig><type>session</type><listen>unix:path=")
            + temporary_.filePath(QStringLiteral("bus")).toUtf8()
            + "</listen><auth>EXTERNAL</auth><policy context=\"default\"><allow send_destination=\"*\"/><allow receive_sender=\"*\"/><allow own=\"*\"/></policy></busconfig>";
        QCOMPARE(config.write(bytes), bytes.size()); config.close();
        daemon_.start(QStringLiteral("dbus-daemon"), {QStringLiteral("--nofork"), QStringLiteral("--print-address=1"),
            QStringLiteral("--config-file=") + config.fileName()});
        QVERIFY(daemon_.waitForStarted(1000));
        QVERIFY2(daemon_.waitForReadyRead(1000), daemon_.readAllStandardError().constData());
        address_ = daemon_.readLine().trimmed();
        bus_ = QDBusConnection::connectToBus(QString::fromUtf8(address_), QStringLiteral("lock-prepare-test"));
        QVERIFY(bus_->isConnected());
        QVERIFY(bus_->registerService(QStringLiteral("org.hyprshelld.Config1")));
        QVERIFY(bus_->registerVirtualObject(QStringLiteral("/org/hyprshelld/Config1"), &config_));
    }
    void init() {
        config_.calls = 0; config_.mutate = false;
        config_.values = {{"Revision", qulonglong(1)}, {"LockLoginSettingsJson", lockLoginConfigToJson({})},
            {"WallpaperJson", wallpaperConfigToJson({})}, {"ColorsJson", colorConfigToJson({})},
            {"EffectiveAppearanceMode", "dark"}, {"TimeHourCycle", "24h"}, {"TimeLocale", "en-US"},
            {"TimeLeadingZero", false}, {"TimeShowPeriod", true}, {"TimeShowSeconds", false},
            {"FontFamily", "Sans"}, {"IconTheme", ""}, {"ShellBorderEnabled", true}, {"ShellBorderWidth", uint(5)}, {"ShellBorderRadius", uint(15)}};
    }
    void opaqueAndPrivate() {
        QTemporaryDir runtime(temporary_.filePath(QStringLiteral("runtime-XXXXXX")));
        const auto result = run(environment(runtime.path()), 0).trimmed();
        QVERIFY2(result.startsWith(runtime.path().toUtf8() + "/hyprshelld-lock/presentation-"), result.constData());
        QFile file(QString::fromUtf8(result)); QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        QFile checksum(QFileInfo(file).absolutePath() + QStringLiteral("/config.sha256"));
        QVERIFY(checksum.open(QIODevice::ReadOnly));
        QCOMPARE(checksum.readAll(), QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() + '\n');
        QVERIFY(bytes.contains("outline_thickness = 5"));
        QVERIFY(bytes.contains("placeholder_text = $PAMPROMPT"));
        QVERIFY(!bytes.contains("screenshot"));
        struct stat info{}; QVERIFY(::stat(result.constData(), &info) == 0); QCOMPARE(info.st_mode & 0777, 0600U);
        QFile pointer(runtime.filePath(QStringLiteral("hyprshelld-lock/last-good"))); QVERIFY(pointer.open(QIODevice::ReadOnly));
        QCOMPARE(pointer.readAll().trimmed(), result);
    }
    void notificationPreviewRequiresExplicitConsent_data() {
        QTest::addColumn<QVariant>("setting");
        QTest::addColumn<bool>("visible");
        QTest::newRow("missing") << QVariant{} << false;
        QTest::newRow("hidden") << QVariant(true) << false;
        QTest::newRow("malformed") << QVariant(QStringLiteral("false")) << false;
        QTest::newRow("enabled") << QVariant(false) << true;
    }
    void notificationPreviewRequiresExplicitConsent() {
        QFETCH(QVariant, setting);
        QFETCH(bool, visible);
        if (setting.isValid())
            config_.values.insert(QStringLiteral("HideLockScreenNotifications"), setting);
        QTemporaryDir runtime(temporary_.filePath(QStringLiteral("runtime-XXXXXX")));
        const auto result = run(environment(runtime.path()), 0).trimmed();
        QFile file(QString::fromUtf8(result));
        QVERIFY2(file.open(QIODevice::ReadOnly), result.constData());
        QCOMPARE(file.readAll().contains("hyprshelld-lock-notification"), visible);
    }
    void preparedWallpaperHasNoSourceMetadata() {
        QTemporaryDir runtime(temporary_.filePath(QStringLiteral("runtime-XXXXXX")));
        const auto path = temporary_.filePath(QStringLiteral("personal-source.png"));
        QImage image(64, 64, QImage::Format_RGB32); image.fill(Qt::blue);
        image.setText(QStringLiteral("Private description"), QStringLiteral("SENSITIVE_IMAGE_METADATA")); QVERIFY(image.save(path));
        WallpaperConfig wallpaper; wallpaper.enabled = true; wallpaper.defaultAssignment.path = path;
        config_.values[QStringLiteral("WallpaperJson")] = wallpaperConfigToJson(wallpaper);
        const auto result = run(environment(runtime.path()), 0).trimmed();
        QVERIFY2(!result.startsWith("BAD") && !result.isEmpty(), result.constData());
        QFile file(QString::fromUtf8(result)); QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        QVERIFY(!bytes.contains("personal-source"));
        const QDir generation(QFileInfo(file).absolutePath());
        const auto images = generation.entryList({QStringLiteral("*.png")}, QDir::Files);
        QCOMPARE(images.size(), 2);
        for (const auto &name : images) {
            QFile png(generation.filePath(name)); QVERIFY(png.open(QIODevice::ReadOnly));
            QVERIFY(!png.readAll().contains("SENSITIVE_IMAGE_METADATA"));
        }
    }
    void topologyScaleReachesNativePixels_data() {
        QTest::addColumn<int>("transform");
        QTest::newRow("landscape") << 0;
        QTest::newRow("rotated-portrait") << 1;
    }
    void topologyScaleReachesNativePixels() {
        QFETCH(int, transform);
        QTemporaryDir runtime(temporary_.filePath(QStringLiteral("runtime-XXXXXX")));
        auto env = environment(runtime.path());
        env.insert(QStringLiteral("HSD_TEST_LOCK_SCALE"), QStringLiteral("1.25"));
        env.insert(QStringLiteral("HSD_TEST_LOCK_TRANSFORM"), QString::number(transform));
        const auto result = run(env, 0).trimmed();
        QFile file(QString::fromUtf8(result)); QVERIFY2(file.open(QIODevice::ReadOnly), result.constData());
        const auto bytes = file.readAll();
        QVERIFY(bytes.contains("input-field {\n    monitor = DP-1\n    size = 450.00,80.00\n    outline_thickness = 6\n"));
        QVERIFY(bytes.contains("position = 0.00,-35.00\n"));
        // Physical clock center is 110px from the top in both orientations.
        QVERIFY(bytes.contains(transform == 0 ? "position = 0.00,370.00\n" : "position = 0.00,530.00\n"));
    }
    void missingImageStillPreparesOpaque() {
        QTemporaryDir runtime(temporary_.filePath(QStringLiteral("runtime-XXXXXX")));
        WallpaperConfig wallpaper; wallpaper.enabled = true; wallpaper.defaultAssignment.path = temporary_.filePath(QStringLiteral("missing.png"));
        config_.values[QStringLiteral("WallpaperJson")] = wallpaperConfigToJson(wallpaper);
        const auto result = run(environment(runtime.path()), 0).trimmed();
        QFile file(QString::fromUtf8(result)); QVERIFY2(file.open(QIODevice::ReadOnly), result.constData());
        QVERIFY(file.readAll().contains("path = \n"));
        QFile status(QFileInfo(file).absolutePath() + QStringLiteral("/status")); QVERIFY(status.open(QIODevice::ReadOnly));
        QCOMPARE(status.readAll(), QByteArray("opaque-fallback\n"));
    }
    void configDriftDoesNotPublish() {
        QTemporaryDir runtime(temporary_.filePath(QStringLiteral("runtime-XXXXXX")));
        config_.mutate = true;
        QCOMPARE(run(environment(runtime.path()), 1), QByteArray{});
        QVERIFY(!QFileInfo::exists(runtime.filePath(QStringLiteral("hyprshelld-lock/last-good"))));
    }
    void missingConfigDoesNotPublish() {
        QTemporaryDir runtime(temporary_.filePath(QStringLiteral("runtime-XXXXXX")));
        auto env = environment(runtime.path()); env.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), QStringLiteral("unix:path=") + temporary_.filePath(QStringLiteral("absent")));
        QCOMPARE(run(env, 1), QByteArray{});
        QVERIFY(!QFileInfo::exists(runtime.filePath(QStringLiteral("hyprshelld-lock/last-good"))));
    }
    void rejectsRuntimeSymlink() {
        QTemporaryDir runtime(temporary_.filePath(QStringLiteral("runtime-XXXXXX")));
        const auto link = temporary_.filePath(QStringLiteral("runtime-link"));
        QVERIFY(QFile::link(runtime.path(), link));
        QCOMPARE(run(environment(link), 1), QByteArray{});
    }
    void rejectsLastGoodSymlinkWithoutChangingTarget() {
        QTemporaryDir runtime(temporary_.filePath(QStringLiteral("runtime-XXXXXX")));
        const auto base = runtime.filePath(QStringLiteral("hyprshelld-lock"));
        QVERIFY(QDir().mkdir(base));
        QVERIFY(QFile::setPermissions(base, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QFile unrelated(runtime.filePath(QStringLiteral("unrelated.txt")));
        QVERIFY(unrelated.open(QIODevice::WriteOnly));
        const QByteArray original("unrelated private fixture\n");
        QCOMPARE(unrelated.write(original), original.size());
        unrelated.close();
        QVERIFY(unrelated.setPermissions(QFile::ReadOwner | QFile::WriteOwner));
        const auto pointer = base + QStringLiteral("/last-good");
        QVERIFY(QFile::link(unrelated.fileName(), pointer));
        const auto result = run(environment(runtime.path()), 1);
        QVERIFY(unrelated.open(QIODevice::ReadOnly));
        QCOMPARE(unrelated.readAll(), original);
        QVERIFY(QFileInfo(pointer).isSymLink());
        QCOMPARE(result, QByteArray{});
    }
    void clockUsesSharedPreferences_data() {
        QTest::addColumn<QString>("zoneId");
        QTest::addColumn<LockLogin::TimeDisplay>("display");
        QTest::addColumn<QString>("pattern");
        QTest::newRow("minute") << "UTC" << LockLogin::TimeDisplay{"24h", "en-US", false, false, false} << "HH:mm";
        QTest::newRow("quarter-hour-offset") << "Asia/Kathmandu"
            << LockLogin::TimeDisplay{"24h", "en-US", false, false, true} << "HH:mm:ss";
        QTest::newRow("padded-period") << "America/New_York"
            << LockLogin::TimeDisplay{"12h", "en-US", true, true, true} << "hh:mm:ss AP";
        QTest::newRow("regional-separator") << "Australia/Lord_Howe"
            << LockLogin::TimeDisplay{"24h", "fi_FI", false, true, true} << "HH.mm.ss";
        QTest::newRow("regional-digits") << "Pacific/Kiritimati"
            << LockLogin::TimeDisplay{"24h", "ar_EG", false, true, false} << "HH:mm";
    }
    void clockUsesSharedPreferences() {
        QFETCH(QString, zoneId);
        QFETCH(LockLogin::TimeDisplay, display);
        QFETCH(QString, pattern);
        const QTimeZone zone(zoneId.toUtf8());
        QVERIFY(zone.isValid());
        const QLocale locale(display.locale);
        const auto expected = [&] {
            return locale.toString(QDateTime::currentDateTimeUtc().toTimeZone(zone).time(), pattern).simplified();
        };
        // The same helper runs for both native targets. Only the child sees this zone.
        auto env = environment(temporary_.path());
        env.insert(QStringLiteral("TZ"), zoneId);
        QProcess child;
        child.setProcessEnvironment(env);
        const auto before = expected();
        child.start(QStringLiteral(LOCK_CLOCK_FIXTURE), {QStringLiteral("--data"), QString::fromLatin1(LockLogin::encodeTimeDisplay(display))});
        QVERIFY(child.waitForFinished(1000));
        const auto after = expected();
        QCOMPARE(child.exitCode(), 0);
        const auto text = QString::fromUtf8(child.readAllStandardOutput()).simplified();
        QVERIFY2(text == before || text == after, qPrintable(text));
    }
    void clockRejectsMalformedArguments() {
        QProcess child;
        child.setProcessEnvironment(environment(temporary_.path()));
        child.start(QStringLiteral(LOCK_CLOCK_FIXTURE), {QStringLiteral("--data"), QStringLiteral("invalid")});
        QVERIFY(child.waitForFinished(1000));
        QCOMPARE(child.exitCode(), 1);
        QCOMPARE(child.readAllStandardOutput(), QByteArray{});
    }
    void cleanupTestCase() {
        if (bus_) { bus_->unregisterObject(QStringLiteral("/org/hyprshelld/Config1")); bus_->unregisterService(QStringLiteral("org.hyprshelld.Config1")); }
        bus_.reset(); QDBusConnection::disconnectFromBus(QStringLiteral("lock-prepare-test"));
        daemon_.terminate();
        if (!daemon_.waitForFinished(1000)) { daemon_.kill(); daemon_.waitForFinished(1000); }
    }
};
QTEST_GUILESS_MAIN(LockPrepareTest)
#include "lock_prepare_test.moc"
