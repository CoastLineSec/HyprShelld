#include "wallpaper_presentation_client.h"
#include "wallpaper/transition_policy.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

using namespace HyprShelld;

class WallpaperPresentationTest final : public QObject {
    Q_OBJECT
    QDBusConnection server_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "wallpaper-presentation-test-server");
    QDBusConnection coordinator_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "wallpaper-presentation-test-coordinator");
    QDBusConnection other_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "wallpaper-presentation-test-other");
    QTemporaryDir directory_;
    std::unique_ptr<WallpaperPresentationClient> client_;
    QString oldPath_, newPath_;
    const QString first_ = QString(32, 'a'), second_ = QString(32, 'b');

    QJsonObject request(const QString &token) const {
        return {{"token", token}, {"output", "DP-1"}, {"oldPath", oldPath_}, {"newPath", newPath_},
            {"oldFit", "cover"}, {"newFit", "contain"}, {"effect", "crossfade"}, {"direction", "left"}, {"durationMs", 500},
            {"width", 160}, {"height", 90}, {"scale", 1.25}};
    }
    QDBusMessage call(const QDBusConnection &connection, const QString &method, const QVariantList &arguments) {
        auto message = QDBusMessage::createMethodCall(wallpaperPresentationService, wallpaperPresentationPath,
            wallpaperPresentationService, method);
        message.setAutoStartService(false);
        message.setArguments(arguments);
        QDBusPendingCallWatcher watcher(connection.asyncCall(message, 3000));
        QSignalSpy finished(&watcher, &QDBusPendingCallWatcher::finished);
        if (!watcher.isFinished() && !finished.wait(3500)) return {};
        return watcher.reply();
    }
    bool booleanCall(const QDBusConnection &connection, const QString &method, const QVariantList &arguments) {
        const auto reply = call(connection, method, arguments);
        return reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
            && reply.arguments().first().metaType().id() == QMetaType::Bool && reply.arguments().first().toBool();
    }
    bool prepare(const QJsonObject &object, bool images = true) {
        const bool accepted = booleanCall(coordinator_, "Prepare", {QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact))});
        if (accepted && images) client_->prepareImages(object.value("token").toString(), 160, 90, 1.25);
        return accepted;
    }

private slots:
    void initTestCase() {
        QVERIFY(server_.isConnected()); QVERIFY(coordinator_.isConnected()); QVERIFY(other_.isConnected());
        QVERIFY(server_.baseService() != coordinator_.baseService());
        QVERIFY(other_.baseService() != coordinator_.baseService());
        const auto activatable = server_.interface()->activatableServiceNames();
        QVERIFY(activatable.isValid());
        QCOMPARE(activatable.value(), QStringList{QStringLiteral("org.freedesktop.DBus")});
        QVERIFY(directory_.isValid());
        oldPath_ = directory_.filePath("old.png"); newPath_ = directory_.filePath("new.png");
    }
    void init() {
        QImage image(48, 32, QImage::Format_RGB32); image.fill(Qt::red); QVERIFY(image.save(oldPath_));
        image.fill(Qt::blue); QVERIFY(image.save(newPath_));
        QVERIFY(coordinator_.registerService(wallpaperCoordinatorService));
        client_ = std::make_unique<WallpaperPresentationClient>(server_, nullptr, QStringLiteral(WALLPAPER_IMAGE_WORKER));
        QVERIFY(client_->start());
    }
    void cleanup() {
        client_.reset();
        coordinator_.unregisterService(wallpaperCoordinatorService);
        other_.unregisterService(wallpaperCoordinatorService);
        QCoreApplication::processEvents();
    }

    void onlyCurrentCoordinatorCanPrepareBeginOrCancel() {
        const auto json = QString::fromUtf8(QJsonDocument(request(first_)).toJson(QJsonDocument::Compact));
        QVERIFY(!client_->Prepare(json));
        QVERIFY(!booleanCall(other_, "Prepare", {json}));
        QVERIFY(client_->request().isEmpty());
        QVERIFY(prepare(request(first_)));
        QTRY_VERIFY_WITH_TIMEOUT(!client_->oldImage().isEmpty() && !client_->newImage().isEmpty(), 14000);
        client_->prepared(first_);
        QVERIFY(!booleanCall(other_, "Begin", {first_}));
        QCOMPARE(call(other_, "Cancel", {first_}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(client_->request().value("token").toString(), first_);
        QVERIFY(!client_->Begin(first_));
        QVERIFY(booleanCall(coordinator_, "Begin", {first_}));
        QCOMPARE(call(coordinator_, "Cancel", {first_}).type(), QDBusMessage::ReplyMessage);
        QVERIFY(client_->request().isEmpty());
        QVERIFY(client_->oldImage().isEmpty()); QVERIFY(client_->newImage().isEmpty());
    }
    void malformedRequestsDoNotReplaceCurrentWork() {
        QVERIFY(prepare(request(first_), false));
        for (const auto &field : {QStringLiteral("token"), QStringLiteral("output"), QStringLiteral("oldPath"),
                 QStringLiteral("newFit"), QStringLiteral("effect"), QStringLiteral("direction"), QStringLiteral("durationMs"),
                 QStringLiteral("width"), QStringLiteral("height"), QStringLiteral("scale")}) {
            auto malformed = request(second_); malformed.insert(field, true);
            QVERIFY(!prepare(malformed, false));
            QCOMPARE(client_->request().value("token").toString(), first_);
        }
        auto malformed = request(second_); malformed.insert("unexpected", false);
        QVERIFY(!prepare(malformed, false));
        for (const auto value : {0.0, 99.0, 2001.0, 500.5}) {
            malformed = request(second_); malformed.insert("durationMs", value);
            QVERIFY(!prepare(malformed, false));
        }
        for (const auto &field : {QStringLiteral("width"), QStringLiteral("height")})
            for (const auto value : {-1.0, 0.0, 10.5, 32769.0}) {
                malformed = request(second_); malformed.insert(field, value);
                QVERIFY(!prepare(malformed, false));
            }
        for (const auto value : {-1.0, 0.0, 0.09, 10.01}) {
            malformed = request(second_); malformed.insert("scale", value);
            QVERIFY(!prepare(malformed, false));
        }
        malformed = request(second_); malformed.insert("scale", "1.25");
        QVERIFY(!prepare(malformed, false));
        for (const auto &text : {QStringLiteral("{"), QStringLiteral("{\"token\":\"a\",\"token\":\"b\"}"), QString(33000, 'x')})
            QVERIFY(!booleanCall(coordinator_, "Prepare", {text}));
        QCOMPARE(client_->request().value("token").toString(), first_);
    }
    void preparationAndEndpointHoldCompleteExactlyOnce() {
        QSignalSpy ready(client_.get(), &WallpaperPresentationClient::Ready);
        QSignalSpy begun(client_.get(), &WallpaperPresentationClient::beginRequested);
        QSignalSpy finished(client_.get(), &WallpaperPresentationClient::Finished);
        QVERIFY(prepare(request(first_), false));
        client_->prepared(first_);
        QVERIFY(ready.isEmpty());
        QVERIFY(!booleanCall(coordinator_, "Begin", {first_}));
        client_->prepareImages(first_, 160, 90, 1.25);
        QTRY_VERIFY_WITH_TIMEOUT(!client_->oldImage().isEmpty() && !client_->newImage().isEmpty(), 14000);
        client_->prepared(second_); QVERIFY(ready.isEmpty());
        // Simulates the QML old-frame acknowledgement; this is not a render test.
        client_->prepared(first_); client_->prepared(first_);
        QCOMPARE(ready.size(), 1); QCOMPARE(ready.first()[0].toString(), first_); QVERIFY(ready.first()[1].toBool());
        QVERIFY(!booleanCall(coordinator_, "Begin", {second_}));
        QVERIFY(booleanCall(coordinator_, "Begin", {first_}));
        QVERIFY(!booleanCall(coordinator_, "Begin", {first_}));
        QCOMPARE(begun.size(), 1);
        client_->completed(second_); QVERIFY(finished.isEmpty());
        client_->completed(first_); client_->completed(first_);
        QVERIFY(finished.isEmpty());
        QTest::qWait(100);
        QVERIFY(!client_->request().isEmpty()); QVERIFY(!client_->newImage().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 1500);
        QCOMPARE(finished.first()[0].toString(), first_); QVERIFY(finished.first()[1].toBool());
        QVERIFY(client_->request().isEmpty()); QVERIFY(client_->oldImage().isEmpty()); QVERIFY(client_->newImage().isEmpty());
        client_->completed(first_); QTest::qWait(50); QCOMPARE(finished.size(), 1);
    }
    void sourceReplacementBeforeReadyAndBeginFailsClosed_data() {
        QTest::addColumn<bool>("afterReady");
        QTest::newRow("before-ready") << false;
        QTest::newRow("before-begin") << true;
    }
    void sourceReplacementBeforeReadyAndBeginFailsClosed() {
        QFETCH(bool, afterReady);
        QSignalSpy ready(client_.get(), &WallpaperPresentationClient::Ready);
        QSignalSpy finished(client_.get(), &WallpaperPresentationClient::Finished);
        QVERIFY(prepare(request(first_)));
        QTRY_VERIFY_WITH_TIMEOUT(!client_->oldImage().isEmpty() && !client_->newImage().isEmpty(), 14000);
        if (afterReady) { client_->prepared(first_); QCOMPARE(ready.size(), 1); QVERIFY(ready.first()[1].toBool()); }
        const auto moved = directory_.filePath("prior-" + QString::number(afterReady) + ".png");
        QVERIFY(QFile::rename(newPath_, moved));
        QImage image(48, 32, QImage::Format_RGB32); image.fill(Qt::green); QVERIFY(image.save(newPath_));
        if (afterReady) {
            QVERIFY(!booleanCall(coordinator_, "Begin", {first_}));
            QCOMPARE(finished.size(), 1); QVERIFY(!finished.first()[1].toBool());
        } else {
            client_->prepared(first_);
            QCOMPARE(ready.size(), 1); QVERIFY(!ready.first()[1].toBool());
            QVERIFY(finished.isEmpty());
        }
        QVERIFY(client_->request().isEmpty()); QVERIFY(client_->oldImage().isEmpty()); QVERIFY(client_->newImage().isEmpty());
    }
    void missingImageAndInvalidOutputReturnPreparationFailure() {
        QSignalSpy ready(client_.get(), &WallpaperPresentationClient::Ready);
        auto object = request(first_); object.insert("newPath", directory_.filePath("missing.png"));
        QVERIFY(prepare(object));
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 3000);
        QVERIFY(!ready.takeFirst()[1].toBool());
        QVERIFY(client_->request().isEmpty());
        auto excessive = request(second_); excessive.insert("width", 4096); excessive.insert("height", 4096);
        QVERIFY(prepare(excessive, false));
        client_->prepareImages(second_, 4096, 4096, 1.25);
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 3000);
        QVERIFY(!ready.first()[1].toBool());
        QVERIFY(client_->request().isEmpty());
    }
    void preparationRejectsGeometryThatDiffersFromNativeRequest_data() {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::addColumn<double>("scale");
        QTest::newRow("different-width") << 161 << 90 << 1.25;
        QTest::newRow("different-height") << 160 << 91 << 1.25;
        QTest::newRow("integer-qscreen-scale") << 160 << 90 << 2.0;
    }
    void preparationRejectsGeometryThatDiffersFromNativeRequest() {
        QFETCH(int, width); QFETCH(int, height); QFETCH(double, scale);
        QSignalSpy ready(client_.get(), &WallpaperPresentationClient::Ready);
        QVERIFY(prepare(request(first_), false));
        client_->prepareImages(first_, width, height, scale);
        QCOMPARE(ready.size(), 1);
        QVERIFY(!ready.first()[1].toBool());
        QVERIFY(ready.first()[2].toString().contains("geometry"));
        QVERIFY(client_->request().isEmpty());
        QVERIFY(client_->oldImage().isEmpty()); QVERIFY(client_->newImage().isEmpty());
        QVERIFY(!booleanCall(coordinator_, "Begin", {first_}));
    }
    void latestAndCancelSuppressStaleCompletion() {
        QSignalSpy ready(client_.get(), &WallpaperPresentationClient::Ready);
        QSignalSpy finished(client_.get(), &WallpaperPresentationClient::Finished);
        QVERIFY(prepare(request(first_)));
        QVERIFY(prepare(request(second_)));
        QTRY_VERIFY_WITH_TIMEOUT(!client_->oldImage().isEmpty() && !client_->newImage().isEmpty(), 14000);
        client_->prepared(first_); client_->completed(first_); client_->fail(first_, "obsolete");
        QVERIFY(ready.isEmpty()); QVERIFY(finished.isEmpty());
        QCOMPARE(call(coordinator_, "Cancel", {first_}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(client_->request().value("token").toString(), second_);
        client_->prepared(second_);
        QCOMPARE(ready.size(), 1); QVERIFY(ready.first()[1].toBool());
        QVERIFY(booleanCall(coordinator_, "Begin", {second_}));
        client_->completed(second_);
        QCOMPARE(call(coordinator_, "Cancel", {second_}).type(), QDBusMessage::ReplyMessage);
        QTest::qWait(650);
        QVERIFY(finished.isEmpty());
        QVERIFY(client_->request().isEmpty()); QVERIFY(client_->oldImage().isEmpty()); QVERIFY(client_->newImage().isEmpty());
    }
    void coordinatorOwnerLossClearsImagesAndRevokesOldCaller() {
        QSignalSpy ready(client_.get(), &WallpaperPresentationClient::Ready);
        QSignalSpy finished(client_.get(), &WallpaperPresentationClient::Finished);
        QVERIFY(prepare(request(first_)));
        QTRY_VERIFY_WITH_TIMEOUT(!client_->oldImage().isEmpty() && !client_->newImage().isEmpty(), 14000);
        client_->prepared(first_);
        QVERIFY(booleanCall(coordinator_, "Begin", {first_}));
        client_->completed(first_);
        QVERIFY(coordinator_.unregisterService(wallpaperCoordinatorService));
        QTRY_VERIFY(client_->request().isEmpty());
        QVERIFY(client_->oldImage().isEmpty()); QVERIFY(client_->newImage().isEmpty());
        QVERIFY(other_.registerService(wallpaperCoordinatorService));
        QTest::qWait(30);
        const auto json = QString::fromUtf8(QJsonDocument(request(second_)).toJson(QJsonDocument::Compact));
        QVERIFY(!booleanCall(coordinator_, "Prepare", {json}));
        QVERIFY(booleanCall(other_, "Prepare", {json}));
        QCOMPARE(client_->request().value("token").toString(), second_);
        QTest::qWait(600); QVERIFY(finished.isEmpty());
    }
};

QTEST_GUILESS_MAIN(WallpaperPresentationTest)
#include "wallpaper_presentation_test.moc"
