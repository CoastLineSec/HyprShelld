#include "wallpaper_client.h"
#include "wallpaper/media_probe.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaProperty>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <csignal>
#include <sys/stat.h>
#include <unistd.h>

using HyprShelld::WallpaperClient;
using HyprShelld::WallpaperMediaProbe;

class FakeWallpaperRuntime final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Wallpaper1")
    Q_PROPERTY(QString SnapshotJson READ snapshot)
public:
    explicit FakeWallpaperRuntime(QString json) : json_(std::move(json)) {}
    ~FakeWallpaperRuntime() override { stop(); }
    bool start() {
        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerObject("/org/hyprshelld/Coordinator1/Wallpaper", this,
                QDBusConnection::ExportAllProperties | QDBusConnection::ExportAllSlots)) return false;
        if (!bus.registerService("org.hyprshelld.Coordinator1")) {
            bus.unregisterObject("/org/hyprshelld/Coordinator1/Wallpaper");
            return false;
        }
        started_ = true;
        return true;
    }
    void stop() {
        if (!started_) return;
        auto bus = QDBusConnection::sessionBus();
        bus.unregisterObject("/org/hyprshelld/Coordinator1/Wallpaper");
        bus.unregisterService("org.hyprshelld.Coordinator1");
        started_ = false;
    }
    QString snapshot() const { return json_; }
    QList<QVariantList> calls;
    bool accepted = true;
public slots:
    bool StepRotation(const QString &assignment, int direction, const QString &revision) {
        calls.append({assignment, direction, revision});
        return accepted;
    }
private:
    QString json_;
    bool started_ = false;
};

class WallpaperClientTest final : public QObject {
    Q_OBJECT
private:
    static QString snapshot() {
        const QJsonObject display{{"name", "DP-1"}, {"description", "Test display"}, {"width", 1920}, {"height", 1080}};
        const QJsonObject output{{"name", "DP-1"}, {"path", "/tmp/image.png"}, {"fit", "cover"},
            {"reportedPath", "/tmp/image.png"}, {"status", "accepted"}, {"message", "Accepted by hyprpaper."}};
        return QString::fromUtf8(QJsonDocument(QJsonObject{{"status", "ready"}, {"message", "Ready"}, {"revision", "7"},
            {"displays", QJsonArray{display}}, {"outputs", QJsonArray{output}}}).toJson(QJsonDocument::Compact));
    }
    static bool receive(WallpaperClient &client, const QString &json) {
        return QMetaObject::invokeMethod(&client, "snapshotChanged", Qt::DirectConnection, Q_ARG(QString, json));
    }
    static QJsonObject rotationRow(const QString &name = QString()) {
        return {{"name", name}, {"path", "/missing/雪, album/image.png"}, {"paused", false},
            {"message", "Ready"}, {"nextChange", "2026-09-09T09:05:00-04:00"}, {"status", "ready"}};
    }
    static QJsonObject rotationSnapshot() {
        auto object = QJsonDocument::fromJson(snapshot().toUtf8()).object();
        object.insert("rotations", QJsonArray{rotationRow(), rotationRow("DP-1")});
        return object;
    }
    static QString json(const QJsonObject &object) {
        return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
    }

private slots:
    void initTestCase() {
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        const auto names = bus.interface()->activatableServiceNames();
        QVERIFY(names.isValid());
        QCOMPARE(names.value(), QStringList{QStringLiteral("org.freedesktop.DBus")});
    }

    void builtInPairIsAvailableOfflineAndUsesImageValidation() {
        WallpaperClient client(QDBusConnection::sessionBus(), nullptr);
        QVERIFY(!client.available());
        QCOMPARE(client.builtInLightPath(), QFileInfo(QStringLiteral(WALLPAPER_SOURCE_DIRECTORY "/quiet-peaks-light.png")).canonicalFilePath());
        QCOMPARE(client.builtInDarkPath(), QFileInfo(QStringLiteral(WALLPAPER_SOURCE_DIRECTORY "/quiet-peaks-dark.png")).canonicalFilePath());
        for (const auto *name : {"builtInLightPath", "builtInDarkPath"}) {
            const auto property = client.metaObject()->property(client.metaObject()->indexOfProperty(name));
            QVERIFY(property.isConstant());
            QVERIFY(!property.isWritable());
        }
        WallpaperMediaProbe probe(nullptr, QStringLiteral(WALLPAPER_IMAGE_WORKER));
        QSignalSpy finished(&probe, &WallpaperMediaProbe::finished);
        for (const auto &path : {client.builtInLightPath(), client.builtInDarkPath()}) {
            QVERIFY(!path.isEmpty());
            probe.validate(path);
            QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 5000);
            QVERIFY2(finished.front()[2].toBool(), qPrintable(finished.front()[3].toString()));
            QCOMPARE(probe.previewUrl(path).scheme(), QStringLiteral("data"));
            finished.clear();
        }
        QVERIFY(!client.available());
    }

    void relocatedModuleUsesOnlyItsPackagedPair() {
        QTemporaryDir stage;
        QVERIFY(stage.isValid());
        const auto libraryRoot = stage.path() + QStringLiteral(WALLPAPER_INSTALL_LIBDIR);
        const auto wallpaperRoot = stage.path() + QStringLiteral(WALLPAPER_INSTALL_DATADIR "/hyprshelld/wallpaper/backgrounds");
        QVERIFY(QDir().mkpath(libraryRoot));
        QVERIFY(QDir().mkpath(wallpaperRoot));
        QVERIFY(QFile::copy(QStringLiteral(WALLPAPER_CLIENT_LIBRARY),
            QDir(libraryRoot).filePath(QFileInfo(QStringLiteral(WALLPAPER_CLIENT_LIBRARY)).fileName())));
        const auto light = QDir(wallpaperRoot).filePath("quiet-peaks-light.png");
        const auto dark = QDir(wallpaperRoot).filePath("quiet-peaks-dark.png");
        QVERIFY(QFile::copy(QStringLiteral(WALLPAPER_SOURCE_DIRECTORY "/quiet-peaks-light.png"), light));
        QVERIFY(QFile::copy(QStringLiteral(WALLPAPER_SOURCE_DIRECTORY "/quiet-peaks-dark.png"), dark));
        QProcessEnvironment environment;
        environment.insert("LANG", "C.UTF-8");
        environment.insert("LD_LIBRARY_PATH", libraryRoot);
        environment.insert("DBUS_SESSION_BUS_ADDRESS", qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS"));
        auto inspect = [&]() {
            QProcess process;
            process.setProcessEnvironment(environment);
            process.setWorkingDirectory(stage.path());
            process.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--built-in-paths")});
            if (!process.waitForFinished(5000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
                return QJsonObject{};
            return QJsonDocument::fromJson(process.readAllStandardOutput()).object();
        };
        QCOMPARE(inspect(), (QJsonObject{{"light", QFileInfo(light).canonicalFilePath()}, {"dark", QFileInfo(dark).canonicalFilePath()}}));
        QVERIFY(QFile::remove(light));
        QCOMPARE(inspect(), (QJsonObject{{"light", ""}, {"dark", QFileInfo(dark).canonicalFilePath()}}));
        QVERIFY(QFile::remove(dark));
        QVERIFY(QDir().mkpath(light));
        QCOMPARE(inspect(), (QJsonObject{{"light", ""}, {"dark", ""}}));
    }

    void validSnapshotAndMalformedReplacement() {
        WallpaperClient client(QDBusConnection::sessionBus(), nullptr);
        QVERIFY(!client.available());
        QVERIFY(receive(client, snapshot()));
        QVERIFY(client.available());
        QCOMPARE(client.status(), QStringLiteral("ready"));
        QCOMPARE(client.outputs().size(), 1);
        QCOMPARE(client.displays().size(), 1);
        auto object = QJsonDocument::fromJson(snapshot().toUtf8()).object();
        object["displays"] = QJsonArray{QJsonObject{{"name", "DP-1"}, {"width", "1920"}, {"height", 1080}}};
        QVERIFY(receive(client, QString::fromUtf8(QJsonDocument(object).toJson())));
        QVERIFY(client.available());
        QCOMPARE(client.status(), QStringLiteral("unavailable"));
        QVERIFY(client.outputs().isEmpty());
        QVERIFY(client.displays().isEmpty());
        QVERIFY(receive(client, snapshot()));
        QCOMPARE(client.status(), QStringLiteral("ready"));
    }

    void outputDuplicatesAndMalformedRevisionAreRejected() {
        WallpaperClient client(QDBusConnection::sessionBus(), nullptr);
        auto object = QJsonDocument::fromJson(snapshot().toUtf8()).object();
        auto rows = object.value("outputs").toArray();
        rows.append(rows.first());
        object["outputs"] = rows;
        QVERIFY(receive(client, QString::fromUtf8(QJsonDocument(object).toJson())));
        QCOMPARE(client.status(), QStringLiteral("unavailable"));
        object = QJsonDocument::fromJson(snapshot().toUtf8()).object();
        object["revision"] = "07";
        QVERIFY(receive(client, QString::fromUtf8(QJsonDocument(object).toJson())));
        QCOMPARE(client.status(), QStringLiteral("unavailable"));
    }

    void rotationCapabilityIsOptionalAndRetainsExactRevision() {
        WallpaperClient client(QDBusConnection::sessionBus(), nullptr);
        QVERIFY(receive(client, snapshot()));
        QVERIFY(!client.rotationSupported());
        QVERIFY(client.rotations().isEmpty());
        QCOMPARE(client.revisionToken(), QStringLiteral("7"));
        auto object = rotationSnapshot();
        object.insert("revision", "18446744073709551615");
        object.insert("rotations", QJsonArray{});
        QVERIFY(receive(client, json(object)));
        QVERIFY(client.rotationSupported());
        QCOMPARE(client.revisionToken(), QStringLiteral("18446744073709551615"));
        QJsonArray rows{rotationRow()};
        for (int index = 0; index < 32; ++index)
            rows.append(rotationRow(QStringLiteral("DP-%1").arg(index)));
        object.insert("rotations", rows);
        QVERIFY(receive(client, json(object)));
        QCOMPARE(client.rotations().size(), 33);
        for (const auto &status : {"inactive", "loading", "ready", "paused", "empty", "failed"}) {
            auto row = rotationRow();
            row.insert("status", status);
            row.insert("paused", QString(status) == "paused");
            row.insert("path", "");
            row.insert("nextChange", "");
            object.insert("rotations", QJsonArray{row});
            QVERIFY(receive(client, json(object)));
            QCOMPARE(client.status(), QStringLiteral("ready"));
            QCOMPARE(client.rotations().first().toMap().value("status").toString(), QString(status));
        }
        for (const auto &time : {"2026-09-09T09:05:00Z", "2026-09-09T09:05:00.123+05:30"}) {
            auto row = rotationRow();
            row.insert("nextChange", time);
            object.insert("rotations", QJsonArray{row});
            QVERIFY(receive(client, json(object)));
            QCOMPARE(client.status(), QStringLiteral("ready"));
        }
        QVERIFY(receive(client, snapshot()));
        QVERIFY(!client.rotationSupported());
        QVERIFY(client.rotations().isEmpty());
    }

    void malformedRotationSnapshotsAreRejected_data() {
        QTest::addColumn<QString>("wire");
        const auto original = rotationSnapshot();
        const auto rowCase = [&](const char *name, const QString &field, const QJsonValue &value) {
            auto object = original;
            auto row = rotationRow();
            row.insert(field, value);
            object.insert("rotations", QJsonArray{row});
            QTest::newRow(name) << json(object);
        };
        rowCase("unknown-field", "future", true);
        rowCase("missing-field", "paused", QJsonValue(QJsonValue::Undefined));
        rowCase("name-type", "name", 1);
        rowCase("name-invalid", "name", "desc:Monitor");
        rowCase("name-overlong", "name", QString(129, u'x'));
        rowCase("path-type", "path", false);
        rowCase("path-relative", "path", "relative.png");
        rowCase("path-control", "path", "/missing\n.png");
        rowCase("path-overlong", "path", QStringLiteral("/") + QString(4096, u'x'));
        rowCase("path-utf8-overlong", "path", QStringLiteral("/") + QString(2000, QChar(0x96ea)));
        rowCase("paused-type", "paused", 1);
        rowCase("status-unknown", "status", "cycling");
        rowCase("status-type", "status", false);
        rowCase("message-type", "message", QJsonArray{});
        rowCase("message-overlong", "message", QString(4097, u'x'));
        rowCase("next-change-type", "nextChange", false);
        rowCase("next-change-text", "nextChange", "tomorrow");
        rowCase("next-change-date", "nextChange", "2026-02-30T09:05:00Z");
        rowCase("next-change-local", "nextChange", "2026-09-09T09:05:00");
        rowCase("next-change-hour", "nextChange", "2026-09-09T24:00:00Z");
        rowCase("next-change-trailing", "nextChange", "2026-09-09T09:05:00Z\n");
        for (const auto &revision : {"07", "+7", "-1", "1.5", "18446744073709551616"}) {
            auto object = original;
            object.insert("revision", revision);
            QTest::newRow(qPrintable(QStringLiteral("revision-%1").arg(revision))) << json(object);
        }
        auto object = original;
        object.insert("revision", 7);
        QTest::newRow("revision-type") << json(object);
        object = original;
        object.insert("rotations", QJsonObject{});
        QTest::newRow("rotations-type") << json(object);
        object.insert("rotations", QJsonArray{false});
        QTest::newRow("row-type") << json(object);
        object.insert("rotations", QJsonArray{rotationRow(), rotationRow()});
        QTest::newRow("duplicate-assignment") << json(object);
        QJsonArray rows{rotationRow()};
        for (int index = 0; index < 33; ++index)
            rows.append(rotationRow(QStringLiteral("DP-%1").arg(index)));
        object.insert("rotations", rows);
        QTest::newRow("row-limit") << json(object);
        object = original;
        object.insert("future", false);
        QTest::newRow("unknown-snapshot-field") << json(object);
        auto duplicate = json(original);
        duplicate.replace("\"paused\":false", "\"paused\":true,\"paused\":false");
        QTest::newRow("duplicate-nested-field") << duplicate;
        duplicate = json(original);
        duplicate.replace("\"rotations\":", "\"rotations\":[],\"rotations\":");
        QTest::newRow("duplicate-rotations-field") << duplicate;
        auto malformed = json(original);
        malformed.replace("Ready", QString(QChar(0xd800)));
        QTest::newRow("malformed-unicode") << malformed;
        QTest::newRow("snapshot-byte-limit") << QString(2 * 1024 * 1024 + 1, u' ');
    }

    void malformedRotationSnapshotsAreRejected() {
        QFETCH(QString, wire);
        WallpaperClient client(QDBusConnection::sessionBus(), nullptr);
        QVERIFY(receive(client, json(rotationSnapshot())));
        QVERIFY(client.rotationSupported());
        QVERIFY(receive(client, wire));
        QCOMPARE(client.status(), QStringLiteral("unavailable"));
        QVERIFY(!client.rotationSupported());
        QVERIFY(client.rotations().isEmpty());
        QVERIFY(client.revisionToken().isEmpty());
        QVERIFY(client.outputs().isEmpty());
        QVERIFY(client.displays().isEmpty());
    }

    void rotationStepGuardsAndOwnerLossNeverAutostart() {
        FakeWallpaperRuntime runtime(json(rotationSnapshot()));
        QVERIFY(runtime.start());
        WallpaperClient client(QDBusConnection::sessionBus(), nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(client.rotationSupported(), 3000);
        client.stepRotation("", 0, "7");
        client.stepRotation("", 2, "7");
        client.stepRotation("", 1, "6");
        client.stepRotation("", 1, "");
        client.stepRotation("desc:Monitor", 1, "7");
        client.stepRotation("DP-99", 1, "7");
        for (const auto &state : {"starting", "applying", "off", "shell-stopped", "unavailable", "external-owner"}) {
            auto object = rotationSnapshot();
            object.insert("status", state);
            QVERIFY(receive(client, json(object)));
            client.stepRotation("", 1, "7");
        }
        for (const auto &state : {"inactive", "loading", "empty", "failed"}) {
            auto object = rotationSnapshot();
            auto row = rotationRow();
            row.insert("status", state);
            object.insert("rotations", QJsonArray{row});
            QVERIFY(receive(client, json(object)));
            client.stepRotation("", 1, "7");
        }
        QVERIFY(receive(client, snapshot()));
        client.stepRotation("", 1, "7");
        QTest::qWait(40);
        QVERIFY(runtime.calls.isEmpty());
        QVERIFY(receive(client, json(rotationSnapshot())));
        client.stepRotation("", -1, "7");
        QTRY_COMPARE_WITH_TIMEOUT(runtime.calls.size(), 1, 3000);
        QCOMPARE(runtime.calls.first(), (QVariantList{QString(), -1, QStringLiteral("7")}));
        auto object = rotationSnapshot();
        auto row = rotationRow("DP-1");
        row.insert("status", "paused");
        row.insert("paused", true);
        object.insert("rotations", QJsonArray{row});
        QVERIFY(receive(client, json(object)));
        runtime.accepted = false;
        client.stepRotation("DP-1", 1, "7");
        QTRY_COMPARE_WITH_TIMEOUT(runtime.calls.size(), 2, 3000);
        QCOMPARE(runtime.calls.last(), (QVariantList{QStringLiteral("DP-1"), 1, QStringLiteral("7")}));
        QTRY_VERIFY_WITH_TIMEOUT(client.message().contains("could not advance"), 3000);
        runtime.stop();
        QTRY_VERIFY_WITH_TIMEOUT(!client.available(), 3000);
        QCOMPARE(client.status(), QStringLiteral("shell-stopped"));
        QVERIFY(!client.rotationSupported());
        QVERIFY(client.rotations().isEmpty());
        QVERIFY(client.revisionToken().isEmpty());
        client.stepRotation("DP-1", 1, "7");
        QTest::qWait(40);
        QCOMPARE(runtime.calls.size(), 2);
        const auto owned = QDBusConnection::sessionBus().interface()->isServiceRegistered("org.hyprshelld.Coordinator1");
        QVERIFY(owned.isValid());
        QVERIFY(!owned.value());
    }

    void animationFallbackIsSeparateFromSuccessfulWallpaperStatus() {
        WallpaperClient client(QDBusConnection::sessionBus(), nullptr);
        auto object = QJsonDocument::fromJson(snapshot().toUtf8()).object();
        object.insert("transitionStatus", "static");
        object.insert("transitionMessage", "Animation surface unavailable; using hyprpaper.");
        QVERIFY(receive(client, QString::fromUtf8(QJsonDocument(object).toJson())));
        QCOMPARE(client.status(), QStringLiteral("ready"));
        QCOMPARE(client.transitionStatus(), QStringLiteral("static"));
        QVERIFY(!client.transitionMessage().isEmpty());
        object.insert("transitionStatus", "invented");
        QVERIFY(receive(client, QString::fromUtf8(QJsonDocument(object).toJson())));
        QCOMPARE(client.status(), QStringLiteral("unavailable"));
        QVERIFY(client.transitionMessage().isEmpty());
        QVERIFY(receive(client, snapshot()));
        QCOMPARE(client.status(), QStringLiteral("ready"));
        QCOMPARE(client.transitionStatus(), QStringLiteral("idle"));
    }

    void fileUrlsPreserveLiteralCharacters() {
        WallpaperClient client(QDBusConnection::sessionBus(), nullptr);
        const auto path = QString::fromUtf8("/tmp/雪, blue #1%.png");
        QCOMPARE(client.localFilePath(client.fileUrl(path)), path);
        QVERIFY(client.localFilePath(QUrl("https://example.org/image.png")).isEmpty());
        QVERIFY(client.localFilePath(QUrl("file://remotehost/share/image.png")).isEmpty());
        QVERIFY(client.fileUrl("relative.png").isEmpty());
    }

    void validatesActualPngAndJpegContent() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage image(64, 32, QImage::Format_RGB32);
        image.fill(Qt::darkBlue);
        const QString png = directory.filePath(QString::fromUtf8("雪, blue.png"));
        const QString jpeg = directory.filePath("jpeg-without-extension");
        QVERIFY(image.save(png, "PNG"));
        QVERIFY(image.save(jpeg, "JPEG"));
        WallpaperMediaProbe probe(nullptr, QStringLiteral(WALLPAPER_IMAGE_WORKER));
        QSignalSpy finished(&probe, &WallpaperMediaProbe::finished);
        auto token = probe.validate(png);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 3000);
        QCOMPARE(finished.front()[0].toUInt(), token);
        QCOMPARE(finished.front()[1].toString(), png);
        QVERIFY(finished.takeFirst()[2].toBool());
        const auto preview = probe.previewUrl(png);
        QCOMPARE(preview.scheme(), QStringLiteral("data"));
        QVERIFY(probe.previewUrl(jpeg).isEmpty());
        const auto pngBytes = QByteArray::fromBase64(preview.toString().section(',', 1).toLatin1());
        const auto previewImage = QImage::fromData(pngBytes, "PNG");
        QVERIFY(!previewImage.isNull());
        QVERIFY(previewImage.width() <= 512 && previewImage.height() <= 512);
        QVERIFY(QFile::remove(png));
        QCOMPARE(probe.previewUrl(png), preview);
        token = probe.validate(jpeg);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 3000);
        QCOMPARE(finished.front()[0].toUInt(), token);
        QVERIFY(finished.front()[2].toBool());
    }

    void rejectsCorruptionOtherFormatsAndNonRegularFiles() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage image(64, 32, QImage::Format_RGB32);
        image.fill(Qt::darkRed);
        const QString bmp = directory.filePath("not-a-png.png");
        QVERIFY(image.save(bmp, "BMP"));
        const QString corrupt = directory.filePath("corrupt.png");
        QVERIFY(image.save(corrupt, "PNG"));
        QFile truncated(corrupt);
        QVERIFY(truncated.open(QIODevice::ReadWrite));
        QVERIFY(truncated.resize(45));
        truncated.close();
        const QString corruptJpeg = directory.filePath("truncated.jpg");
        QVERIFY(image.save(corruptJpeg, "JPEG"));
        QFile truncatedJpeg(corruptJpeg);
        QVERIFY(truncatedJpeg.open(QIODevice::ReadWrite));
        QVERIFY(truncatedJpeg.resize(truncatedJpeg.size() - 2));
        truncatedJpeg.close();
        const QString huge = directory.filePath("huge.png");
        QFile sparse(huge);
        QVERIFY(sparse.open(QIODevice::WriteOnly));
        QVERIFY(sparse.resize(33LL * 1024 * 1024));
        sparse.close();
        const QString fifo = directory.filePath("pipe.png");
        QVERIFY(::mkfifo(QFile::encodeName(fifo).constData(), 0600) == 0);
        const QString wide = directory.filePath("too-wide.png");
        QImage wideImage(20000, 1, QImage::Format_RGB32);
        wideImage.fill(Qt::darkGreen);
        QVERIFY(wideImage.save(wide, "PNG"));
        WallpaperMediaProbe probe(nullptr, QStringLiteral(WALLPAPER_IMAGE_WORKER));
        QSignalSpy finished(&probe, &WallpaperMediaProbe::finished);
        for (const auto &path : {bmp, corrupt, corruptJpeg, huge, fifo, wide, directory.path(), directory.filePath("absent.png")}) {
            probe.validate(path);
            QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 3000);
            QVERIFY2(!finished.takeFirst()[2].toBool(), qPrintable(path));
        }
    }

    void validationCancellationDoesNotPublishStaleResult() {
        WallpaperMediaProbe probe(nullptr, QCoreApplication::applicationFilePath());
        QSignalSpy finished(&probe, &WallpaperMediaProbe::finished);
        const auto old = probe.validate("/fake-slow");
        QTest::qWait(100);
        const auto current = probe.validate("/fake-fast");
        QVERIFY(current != old);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 2000);
        QCOMPARE(finished.front()[0].toUInt(), current);
        QCOMPARE(finished.front()[1].toString(), QStringLiteral("/fake-fast"));
        QVERIFY(finished.front()[2].toBool());
        QTest::qWait(200);
        QCOMPARE(finished.size(), 1);
        probe.validate("/fake-slow");
        QTest::qWait(50);
        probe.cancel();
        QTest::qWait(150);
        QCOMPARE(finished.size(), 1);
    }

    void malformedWorkerReplyAndFailureAreReported() {
        WallpaperMediaProbe probe(nullptr, QCoreApplication::applicationFilePath());
        QSignalSpy finished(&probe, &WallpaperMediaProbe::finished);
        for (const auto &path : {QStringLiteral("/fake-malformed"), QStringLiteral("/fake-crash")}) {
            probe.validate(path);
            QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 2000);
            QVERIFY(!finished.front()[2].toBool());
            QVERIFY(!finished.takeFirst()[3].toString().isEmpty());
        }
    }

    void missingHelperCompletesAfterTokenIsReturned() {
        QTemporaryDir directory;
        WallpaperMediaProbe probe(nullptr, directory.filePath("absent-helper"));
        QSignalSpy finished(&probe, &WallpaperMediaProbe::finished);
        bool returned = false;
        bool synchronous = false;
        connect(&probe, &WallpaperMediaProbe::finished, this, [&] { synchronous |= !returned; });
        const auto token = probe.validate(directory.filePath("image.png"));
        returned = true;
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 2000);
        QVERIFY(!synchronous);
        QCOMPARE(finished.front()[0].toUInt(), token);
        QVERIFY(!finished.front()[2].toBool());
    }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().size() == 2 && app.arguments()[1] == "--built-in-paths") {
        WallpaperClient client(QDBusConnection::sessionBus(), nullptr);
        QFile output;
        if (!output.open(STDOUT_FILENO, QIODevice::WriteOnly)) return 2;
        output.write(QJsonDocument(QJsonObject{{"light", client.builtInLightPath()},
            {"dark", client.builtInDarkPath()}}).toJson(QJsonDocument::Compact));
        output.flush();
        return 0;
    }
    if (app.arguments().size() == 3 && app.arguments()[1] == "--validate") {
        const auto mode = app.arguments()[2];
        if (mode == "/fake-slow") QThread::msleep(2000);
        if (mode == "/fake-crash") ::raise(SIGKILL);
        QFile output;
        if (!output.open(STDOUT_FILENO, QIODevice::WriteOnly)) return 2;
        output.write(mode == "/fake-malformed" ? QByteArrayLiteral("{\"valid\":true}")
            : QByteArrayLiteral("{\"valid\":true,\"message\":\"Valid\",\"width\":64,\"height\":32}"));
        output.flush();
        return 0;
    }
    WallpaperClientTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "wallpaper_client_test.moc"
