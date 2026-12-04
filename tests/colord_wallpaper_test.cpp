#include "colord/color_service.h"

#include <QDBusConnectionInterface>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QProcess>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

using namespace HyprShelld;

namespace {
const QString configName = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString coordinatorName = QStringLiteral("org.hyprshelld.Coordinator1");
const QString wallpaperInterface = QStringLiteral("org.hyprshelld.Wallpaper1");
const QString wallpaperPath = QStringLiteral("/org/hyprshelld/Coordinator1/Wallpaper");
QString encoded(const QJsonObject &value) {
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
}
QJsonObject rotation(const QString &name, const QString &path, const QString &status = QStringLiteral("ready")) {
    return {{"name", name}, {"path", path}, {"paused", status == "paused"}, {"status", status},
        {"message", ""}, {"nextChange", ""}};
}
QString runtime(qulonglong revision, const QJsonArray &rotations, const QString &status = QStringLiteral("ready")) {
    return encoded({{"status", status}, {"message", ""}, {"revision", QString::number(revision)},
        {"displays", QJsonArray{}}, {"outputs", QJsonArray{}}, {"rotations", rotations}});
}

class Authorities final : public QDBusVirtualObject {
public:
    ColorConfig colors;
    WallpaperConfig wallpaper;
    qulonglong revision = 1;
    QString current = runtime(1, {});
    bool holdWallpaper = false;
    bool holdConfig = false;
    QDBusMessage heldWallpaper;
    QDBusMessage heldConfig;
    int wallpaperReads = 0;
    int writes = 0;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override {
        if (message.interface() != "org.freedesktop.DBus.Properties") { ++writes; return false; }
        if (message.path() == configPath && message.member() == "GetAll") {
            const QVariantMap values{{"ColorsJson", colorConfigToJson(colors)}, {"WallpaperJson", wallpaperConfigToJson(wallpaper)},
                {"Revision", QVariant::fromValue(revision)}, {"EffectiveAppearanceMode", "dark"}};
            const auto reply = message.createReply(QVariantList{values});
            if (holdConfig) { holdConfig = false; message.setDelayedReply(true); heldConfig = reply; }
            else bus.send(reply);
            return true;
        }
        if (message.path() == wallpaperPath && message.member() == "Get"
            && message.arguments() == QVariantList{wallpaperInterface, QStringLiteral("SnapshotJson")}) {
            ++wallpaperReads;
            const auto reply = message.createReply(QVariantList{QVariant::fromValue(QDBusVariant(current))});
            if (holdWallpaper) { holdWallpaper = false; message.setDelayedReply(true); heldWallpaper = reply; }
            else bus.send(reply);
            return true;
        }
        ++writes;
        return false;
    }
    bool signalConfig(const QDBusConnection &bus) const {
        auto message = QDBusMessage::createSignal(configPath, "org.freedesktop.DBus.Properties", "PropertiesChanged");
        message.setArguments({configName, QVariantMap{{"Revision", QVariant::fromValue(revision)}}, QStringList{}});
        return bus.send(message);
    }
    bool signalWallpaper(const QDBusConnection &bus) const {
        auto message = QDBusMessage::createSignal(wallpaperPath, wallpaperInterface, "SnapshotChanged");
        message.setArguments({current});
        return bus.send(message);
    }
};
}

class ColordWallpaperTest final : public QObject {
    Q_OBJECT
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusConnection server_{QStringLiteral("rotation-server-disconnected")};
    QString serverName_;
    int serial_ = 0;
    std::unique_ptr<Authorities> authority_;
    std::unique_ptr<QTemporaryDir> directory_;
    std::unique_ptr<ColorService> service_;
    QJsonObject snapshot() const { return QJsonDocument::fromJson(service_->GetSnapshot().toUtf8()).object(); }
    QString source(const QString &mode = QStringLiteral("dark")) const {
        return snapshot().value("sources").toObject().value(mode).toObject().value("path").toString();
    }
    QString image(const QString &name, const QColor &color) const {
        const auto path = directory_->filePath(name);
        QImage value(80, 50, QImage::Format_RGB32);
        value.fill(color);
        return value.save(path) ? path : QString{};
    }
    void configureRotation(const QString &path) {
        authority_->colors.source = "wallpaper";
        authority_->wallpaper.enabled = true;
        authority_->wallpaper.defaultAssignment.mode = "rotation";
        authority_->wallpaper.defaultAssignment.rotation.folder = directory_->path();
        authority_->current = runtime(authority_->revision, {rotation("", path)});
    }
    void start() {
        service_ = std::make_unique<ColorService>(bus_, QCoreApplication::applicationFilePath());
        service_->start();
    }
private slots:
    void initTestCase() {
        QVERIFY(bus_.isConnected());
        const auto activatable = bus_.interface()->activatableServiceNames();
        QVERIFY(activatable.isValid());
        QCOMPARE(activatable.value(), QStringList{"org.freedesktop.DBus"});
    }
    void init() {
        directory_ = std::make_unique<QTemporaryDir>();
        QVERIFY(directory_->isValid());
        authority_ = std::make_unique<Authorities>();
        serverName_ = "rotation-server-" + QString::number(++serial_);
        server_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, serverName_);
        QVERIFY(server_.isConnected());
        QVERIFY(server_.registerVirtualObject(configPath, authority_.get()));
        QVERIFY(server_.registerVirtualObject(wallpaperPath, authority_.get()));
        QVERIFY(server_.registerService(configName));
        QVERIFY(server_.registerService(coordinatorName));
    }
    void cleanup() {
        service_.reset();
        const int writes = authority_ ? authority_->writes : 0;
        server_.unregisterService(configName);
        server_.unregisterService(coordinatorName);
        server_.unregisterObject(configPath);
        server_.unregisterObject(wallpaperPath);
        QDBusConnection::disconnectFromBus(serverName_);
        authority_.reset();
        directory_.reset();
        QCOMPARE(writes, 0);
    }
    void workerGetsOnlyTheImageAndItsOwnProcessContext() {
        QVERIFY(qEnvironmentVariableIsSet("DBUS_SESSION_BUS_ADDRESS"));
        QFile marker(QStringLiteral("/dev/null"));
        QVERIFY(marker.open(QIODevice::ReadOnly));
        // A high, deliberately inheritable descriptor avoids the helper's own startup descriptors.
        const int descriptor = fcntl(marker.handle(), F_DUPFD, 64);
        QVERIFY(descriptor >= 64);
        const auto cleanup = qScopeGuard([descriptor] { close(descriptor); });
        const auto path = image(QStringLiteral("worker-context-%1.png").arg(descriptor), Qt::red);
        QVERIFY(!path.isEmpty());
        configureRotation(path);
        start();
        QTRY_VERIFY2_WITH_TIMEOUT(snapshot().value("status").toString() == "ready",
            qPrintable(snapshot().value("error").toString()), 10000);
        QCOMPARE(source(), path);
    }
    void initialSnapshotAndChangesUseAcceptedOriginals() {
        const auto red = image("red.png", Qt::red);
        const auto blue = image("blue.png", Qt::blue);
        QVERIFY(!red.isEmpty() && !blue.isEmpty());
        configureRotation(red);
        start();
        QTRY_VERIFY2_WITH_TIMEOUT(snapshot().value("status").toString() == "ready",
            qPrintable(snapshot().value("error").toString()), 10000);
        QCOMPARE(source("light"), red);
        QCOMPARE(source(), red);
        QCOMPARE(authority_->wallpaperReads, 1);
        const auto prior = snapshot().value("palettes");
        authority_->current = runtime(1, {rotation("", blue)});
        QVERIFY(authority_->signalWallpaper(server_));
        QTRY_COMPARE_WITH_TIMEOUT(source(), blue, 10000);
        QCOMPARE(source("light"), blue);
        QVERIFY(snapshot().value("palettes") != prior);
        QCOMPARE(authority_->revision, qulonglong(1));
        const auto generation = snapshot().value("generation");
        authority_->current = runtime(1, {rotation("", blue, "paused")});
        QVERIFY(authority_->signalWallpaper(server_));
        QTest::qWait(50);
        QCOMPARE(snapshot().value("generation"), generation);
        QCOMPARE(snapshot().value("status").toString(), QString("ready"));
        // A failed later candidate does not replace the published accepted path.
        authority_->current = runtime(1, {rotation("", blue, "failed")}, "partial");
        QVERIFY(authority_->signalWallpaper(server_));
        QTest::qWait(50);
        QCOMPARE(source(), blue);
        QCOMPARE(snapshot().value("generation"), generation);
    }
    void connectorOverrideDoesNotFallBackUntilRemoved() {
        const auto red = image("red.png", Qt::red);
        const auto blue = image("blue.png", Qt::blue);
        configureRotation(red);
        authority_->colors.wallpaper.source = "connector";
        authority_->colors.wallpaper.connector = "DP-9";
        authority_->wallpaper.outputs.insert("DP-9", authority_->wallpaper.defaultAssignment);
        authority_->current = runtime(1, {rotation("", red), rotation("DP-9", blue)});
        start();
        QTRY_COMPARE_WITH_TIMEOUT(source(), blue, 10000);
        const auto retained = snapshot().value("palettes");
        // The configured disconnected override is not permission to use default.
        authority_->current = runtime(1, {rotation("", red), rotation("DP-9", "", "inactive")});
        QVERIFY(authority_->signalWallpaper(server_));
        QTRY_COMPARE(snapshot().value("status").toString(), QString("degraded"));
        QCOMPARE(snapshot().value("palettes"), retained);
        QCOMPARE(source(), blue);
        authority_->wallpaper.outputs.remove("DP-9");
        authority_->revision = 2;
        authority_->current = runtime(2, {rotation("", red)});
        QVERIFY(authority_->signalWallpaper(server_));
        QVERIFY(authority_->signalConfig(server_));
        QTRY_VERIFY_WITH_TIMEOUT(source() == red && snapshot().value("status").toString() == "ready", 10000);
    }
    void unavailableMalformedAndStaleSnapshotsRetainLastGood_data() {
        QTest::addColumn<QString>("failure");
        for (const auto &failure : {"unavailable", "malformed", "duplicate-key", "duplicate-row", "stale-revision",
                 "future-revision", "outside-folder", "folder-itself", "dot-segment", "symlink", "missing-rotations", "wrong-path-type", "unknown-status"})
            QTest::newRow(failure) << QString(failure);
    }
    void unavailableMalformedAndStaleSnapshotsRetainLastGood() {
        QFETCH(QString, failure);
        const auto red = image("red.png", Qt::red);
        configureRotation(red);
        start();
        QTRY_COMPARE_WITH_TIMEOUT(source(), red, 10000);
        const auto retained = snapshot().value("palettes");
        auto value = QJsonDocument::fromJson(authority_->current.toUtf8()).object();
        if (failure == "unavailable") value.insert("status", "unavailable");
        else if (failure == "unknown-status") value.insert("status", "unknown");
        else if (failure == "stale-revision") value.insert("revision", "0");
        else if (failure == "future-revision") value.insert("revision", "2");
        else if (failure == "missing-rotations") value.remove("rotations");
        else if (failure == "duplicate-row") value.insert("rotations", QJsonArray{rotation("", red), rotation("", red)});
        else if (failure == "wrong-path-type") {
            auto row = rotation("", red); row.insert("path", 7); value.insert("rotations", QJsonArray{row});
        } else if (failure == "outside-folder") value.insert("rotations", QJsonArray{rotation("", "/tmp/not-in-album.png")});
        else if (failure == "folder-itself") value.insert("rotations", QJsonArray{rotation("", directory_->path())});
        else if (failure == "dot-segment") value.insert("rotations", QJsonArray{rotation("", directory_->path() + "/./red.png")});
        else if (failure == "symlink") {
            const auto link = directory_->filePath("linked.png");
            QVERIFY(QFile::link(red, link));
            value.insert("rotations", QJsonArray{rotation("", link)});
        }
        authority_->current = failure == "malformed" ? QStringLiteral("{")
            : failure == "duplicate-key" ? QStringLiteral("{\"revision\":\"1\",\"revision\":\"1\"}") : encoded(value);
        QVERIFY(authority_->signalWallpaper(server_));
        QTRY_COMPARE(snapshot().value("status").toString(), QString("degraded"));
        QCOMPARE(snapshot().value("palettes"), retained);
        QCOMPARE(source(), red);
        QVERIFY(!snapshot().value("error").toString().isEmpty());
        authority_->current = runtime(1, {rotation("", red)});
        QVERIFY(authority_->signalWallpaper(server_));
        QTRY_COMPARE(snapshot().value("status").toString(), QString("ready"));
        QCOMPARE(snapshot().value("palettes"), retained);
    }
    void pendingGetCannotReplaceNewerSignal() {
        const auto red = image("red.png", Qt::red);
        const auto blue = image("blue.png", Qt::blue);
        configureRotation(red);
        authority_->holdWallpaper = true;
        start();
        QTRY_COMPARE(authority_->heldWallpaper.type(), QDBusMessage::ReplyMessage);
        authority_->current = runtime(1, {rotation("", blue)});
        QVERIFY(authority_->signalWallpaper(server_));
        QTRY_COMPARE_WITH_TIMEOUT(source(), blue, 10000);
        QVERIFY(server_.send(authority_->heldWallpaper));
        QTest::qWait(100);
        QCOMPARE(source(), blue);
    }
    void settingsAndRuntimeRevisionRacesNeverPublishWrongSource_data() {
        QTest::addColumn<bool>("runtimeFirst");
        QTest::newRow("runtime-first") << true;
        QTest::newRow("config-first") << false;
    }
    void settingsAndRuntimeRevisionRacesNeverPublishWrongSource() {
        QFETCH(bool, runtimeFirst);
        const auto red = image("red.png", Qt::red);
        const auto blue = image("blue.png", Qt::blue);
        configureRotation(red);
        start();
        QTRY_COMPARE_WITH_TIMEOUT(source(), red, 10000);
        const auto retained = snapshot().value("palettes");
        authority_->revision = 2;
        authority_->current = runtime(2, {rotation("", blue)});
        if (runtimeFirst) QVERIFY(authority_->signalWallpaper(server_));
        else QVERIFY(authority_->signalConfig(server_));
        QTRY_COMPARE(snapshot().value("status").toString(), QString("degraded"));
        QCOMPARE(snapshot().value("palettes"), retained);
        QCOMPARE(source(), red);
        if (runtimeFirst) QVERIFY(authority_->signalConfig(server_));
        else QVERIFY(authority_->signalWallpaper(server_));
        QTRY_VERIFY_WITH_TIMEOUT(source() == blue && snapshot().value("status").toString() == "ready", 10000);
        QCOMPARE(snapshot().value("inputRevision").toString(), QString("2"));
    }
    void olderExtractionAndPreviewAreCanceledOnRotationChange() {
        const auto red = image("red.png", Qt::red);
        const auto slow = image("slow-green.png", Qt::green);
        const auto blue = image("blue.png", Qt::blue);
        configureRotation(red);
        start();
        QTRY_COMPARE_WITH_TIMEOUT(source(), red, 10000);
        authority_->current = runtime(1, {rotation("", slow)});
        QVERIFY(authority_->signalWallpaper(server_));
        QTRY_COMPARE(snapshot().value("status").toString(), QString("updating"));
        QSignalSpy previews(service_.get(), &ColorService::previewFinished);
        const auto id = service_->Preview(colorConfigToJson(authority_->colors));
        QVERIFY(!id.isEmpty());
        QTest::qWait(80);
        authority_->current = runtime(1, {rotation("", blue)});
        QVERIFY(authority_->signalWallpaper(server_));
        QTRY_COMPARE(previews.size(), 1);
        QCOMPARE(previews[0][1].toString(), id);
        QCOMPARE(QJsonDocument::fromJson(previews[0][2].toString().toUtf8()).object().value("status").toString(), QString("unavailable"));
        QTRY_COMPARE_WITH_TIMEOUT(source(), blue, 10000);
        const auto retained = snapshot().value("palettes");
        QTest::qWait(450);
        QCOMPARE(snapshot().value("palettes"), retained);
        QCOMPARE(source(), blue);
        QCOMPARE(previews.size(), 1);
    }
    void observedConfigChangeCancelsBeforeDelayedPreferencesReply() {
        const auto red = image("red.png", Qt::red);
        const auto slow = image("slow-blue.png", Qt::blue);
        configureRotation(red);
        start();
        QTRY_COMPARE_WITH_TIMEOUT(source(), red, 10000);
        authority_->current = runtime(1, {rotation("", slow)});
        QVERIFY(authority_->signalWallpaper(server_));
        QTRY_COMPARE(snapshot().value("status").toString(), QString("updating"));
        authority_->holdConfig = true;
        authority_->revision = 2;
        QVERIFY(authority_->signalConfig(server_));
        QTRY_COMPARE(authority_->heldConfig.type(), QDBusMessage::ReplyMessage);
        QTest::qWait(500);
        QCOMPARE(source(), red);
        QCOMPARE(snapshot().value("status").toString(), QString("degraded"));
        QVERIFY(server_.send(authority_->heldConfig));
        QTRY_COMPARE(snapshot().value("inputRevision").toString(), QString("2"));
        QCOMPARE(source(), red);
        authority_->current = runtime(2, {rotation("", slow)});
        QVERIFY(authority_->signalWallpaper(server_));
        QTRY_COMPARE_WITH_TIMEOUT(source(), slow, 10000);
    }
    void ownerLossRetainsPaletteAndReplacementRejectsOldSignals() {
        const auto red = image("red.png", Qt::red);
        const auto blue = image("blue.png", Qt::blue);
        configureRotation(red);
        start();
        QTRY_COMPARE_WITH_TIMEOUT(source(), red, 10000);
        const auto retained = snapshot().value("palettes");
        QVERIFY(server_.unregisterService(coordinatorName));
        QTRY_COMPARE(snapshot().value("status").toString(), QString("degraded"));
        QCOMPARE(snapshot().value("palettes"), retained);
        const auto replacementName = serverName_ + "-replacement";
        auto replacement = QDBusConnection::connectToBus(QDBusConnection::SessionBus, replacementName);
        QVERIFY(replacement.isConnected());
        QVERIFY(replacement.registerVirtualObject(wallpaperPath, authority_.get()));
        authority_->current = runtime(1, {rotation("", blue)});
        QVERIFY(replacement.registerService(coordinatorName));
        QTRY_COMPARE_WITH_TIMEOUT(source(), blue, 10000);
        authority_->current = runtime(1, {rotation("", red)});
        QVERIFY(authority_->signalWallpaper(server_));
        QTest::qWait(100);
        QCOMPARE(source(), blue);
        replacement.unregisterService(coordinatorName);
        replacement.unregisterObject(wallpaperPath);
        QDBusConnection::disconnectFromBus(replacementName);
    }
    void ownerLossCancelsPendingExtractionAndDependentPreview() {
        const auto red = image("red.png", Qt::red);
        const auto slow = image("slow-blue.png", Qt::blue);
        configureRotation(red);
        start();
        QTRY_COMPARE_WITH_TIMEOUT(source(), red, 10000);
        const auto retained = snapshot().value("palettes");
        authority_->current = runtime(1, {rotation("", slow)});
        QVERIFY(authority_->signalWallpaper(server_));
        QTRY_COMPARE(snapshot().value("status").toString(), QString("updating"));
        QSignalSpy previews(service_.get(), &ColorService::previewFinished);
        const auto id = service_->Preview(colorConfigToJson(authority_->colors));
        QVERIFY(!id.isEmpty());
        QTest::qWait(80);
        QVERIFY(server_.unregisterService(coordinatorName));
        QTRY_COMPARE(previews.size(), 1);
        QCOMPARE(QJsonDocument::fromJson(previews[0][2].toString().toUtf8()).object().value("status").toString(), QString("unavailable"));
        QTRY_COMPARE(snapshot().value("status").toString(), QString("degraded"));
        QTest::qWait(450);
        QCOMPARE(snapshot().value("palettes"), retained);
        QCOMPARE(source(), red);
        QCOMPARE(previews.size(), 1);
    }
    void replacingAcceptedOriginalRefreshesColorsWithoutPreferenceWrites() {
        const auto path = image("changing.png", Qt::red);
        configureRotation(path);
        start();
        QTRY_COMPARE_WITH_TIMEOUT(source(), path, 10000);
        const auto prior = snapshot().value("palettes");
        QCOMPARE(image("changing.png", Qt::blue), path);
        QTRY_VERIFY_WITH_TIMEOUT(snapshot().value("status").toString() == "ready" && snapshot().value("palettes") != prior, 10000);
        QCOMPARE(source(), path);
        QCOMPARE(authority_->revision, qulonglong(1));
    }
    void independentImagePreviewSurvivesRuntimeLoss() {
        const auto red = image("red.png", Qt::red);
        const auto slow = image("slow-blue.png", Qt::blue);
        configureRotation(red);
        start();
        QTRY_COMPARE_WITH_TIMEOUT(source(), red, 10000);
        ColorConfig config;
        config.source = "wallpaper";
        config.wallpaper.source = "images";
        config.wallpaper.lightPath = slow;
        config.wallpaper.darkPath = slow;
        QSignalSpy previews(service_.get(), &ColorService::previewFinished);
        const auto id = service_->Preview(colorConfigToJson(config));
        QVERIFY(!id.isEmpty());
        QVERIFY(server_.unregisterService(coordinatorName));
        QTRY_COMPARE_WITH_TIMEOUT(previews.size(), 1, 10000);
        const auto result = QJsonDocument::fromJson(previews[0][2].toString().toUtf8()).object();
        QCOMPARE(previews[0][1].toString(), id);
        QCOMPARE(result.value("status").toString(), QString("ready"));
        QCOMPARE(result.value("sources").toObject().value("dark").toObject().value("path").toString(), slow);
        QCOMPARE(source(), red);
    }
    void independentSourcesDoNotNeedWallpaperRuntime_data() {
        QTest::addColumn<QString>("sourceKind");
        for (const auto &kind : {"preset", "custom", "images", "static", "appearance"})
            QTest::newRow(kind) << QString(kind);
    }
    void independentSourcesDoNotNeedWallpaperRuntime() {
        QFETCH(QString, sourceKind);
        const auto red = image("red.png", Qt::red);
        const auto blue = image("blue.png", Qt::blue);
        authority_->colors.source = sourceKind == "preset" || sourceKind == "custom" ? sourceKind : QString("wallpaper");
        if (sourceKind == "images") {
            authority_->colors.wallpaper.source = "images";
            authority_->colors.wallpaper.lightPath = red;
            authority_->colors.wallpaper.darkPath = blue;
        } else {
            authority_->wallpaper.defaultAssignment.path = red;
            authority_->wallpaper.defaultAssignment.lightPath = red;
            authority_->wallpaper.defaultAssignment.darkPath = blue;
            authority_->wallpaper.defaultAssignment.mode = sourceKind == "appearance" ? "appearance" : "static";
        }
        QVERIFY(server_.unregisterService(coordinatorName));
        start();
        QTRY_COMPARE_WITH_TIMEOUT(snapshot().value("status").toString(), QString("ready"), 10000);
        const auto retained = service_->GetSnapshot();
        QVERIFY(server_.registerService(coordinatorName));
        authority_->current = "malformed";
        QVERIFY(authority_->signalWallpaper(server_));
        QTest::qWait(100);
        QCOMPARE(service_->GetSnapshot(), retained);
        QVERIFY(server_.unregisterService(coordinatorName));
        QTest::qWait(50);
        QCOMPARE(service_->GetSnapshot(), retained);
    }
};

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 3 && args[1] == "--colors") {
        const auto base = QFileInfo(args[2]).completeBaseName();
        if (base.startsWith("worker-context-")) {
            bool ok = false;
            const int descriptor = base.sliced(QStringLiteral("worker-context-").size()).toInt(&ok);
            if (!ok || descriptor < 64 || fcntl(descriptor, F_GETFD) != -1 || errno != EBADF
                || qEnvironmentVariableIsSet("DBUS_SESSION_BUS_ADDRESS")
                || qgetenv("LANG") != "C.UTF-8" || QDir::currentPath() != QStringLiteral("/"))
                return 1;
        }
        if (args[2].contains("slow-")) QThread::msleep(400);
        QProcess process;
        process.start(QStringLiteral(WALLPAPER_IMAGE_HELPER), args.mid(1));
        if (!process.waitForFinished(10000)) return 1;
        QFile output;
        if (!output.open(stdout, QIODevice::WriteOnly)) return 1;
        output.write(process.readAllStandardOutput());
        output.flush();
        return process.exitCode();
    }
    ColordWallpaperTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "colord_wallpaper_test.moc"
