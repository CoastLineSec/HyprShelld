#include "login/system_service.h"
#include "login/profile.h"
#include <QDBusMessage>
#include <QDBusArgument>
#include <QDBusVirtualObject>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QSemaphore>
#include <atomic>
#include <QtTest>
#include <unistd.h>

using namespace HyprShelld::Login;
class FakePolkit final : public QDBusVirtualObject {
public:
    QString expectedSender;
    bool validRequest = false;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        const auto args = message.arguments();
        validRequest = false;
        if (message.member() != QStringLiteral("CheckAuthorization") || args.size() != 5
            || args[0].metaType() != QMetaType::fromType<QDBusArgument>()) return false;
        const auto subject = args[0].value<QDBusArgument>();
        QString kind; QVariantMap details;
        subject.beginStructure(); subject >> kind >> details; subject.endStructure();
        validRequest = kind == QStringLiteral("system-bus-name") && details.size() == 1
            && details.value(QStringLiteral("name")).toString() == expectedSender
            && args[3].metaType() == QMetaType::fromType<uint>() && args[3].toUInt() == 1
            && args[4].toString().isEmpty();
        if (args[1].toString() == QStringLiteral("malformed"))
            return connection.send(message.createReply(QVariantList{QStringLiteral("not an authorization result")}));
        QDBusArgument result;
        result.beginStructure(); result << (validRequest && args[1].toString() == QStringLiteral("allow"))
            << false << QMap<QString, QString>{}; result.endStructure();
        return connection.send(message.createReply({QVariant::fromValue(result)}));
    }
};
class LoginSystemDBusTest : public QObject {
    Q_OBJECT
    QTemporaryDir root_;
    QDBusConnection server_ = QDBusConnection::sessionBus();
    QDBusConnection client_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("login-system-test-client"));
    std::unique_ptr<SystemStore> store_;
    std::unique_ptr<SystemService> service_;
    bool authorized_ = false;
    QStringList actions_;
    QString lastSender_;
    std::atomic<bool> holdWorker_ = false;
    std::atomic<bool> enteredWorker_ = false;
    QSemaphore releaseWorker_;
    QDBusPendingCall publish(const QDBusConnection &connection) {
        const QByteArray image("fixture image");
        Profile profile;
        profile.configRevision = store_->revision();
        profile.assetDigests = {QString::fromLatin1(QCryptographicHash::hash(image, QCryptographicHash::Sha256).toHex())};
        profile.outputs[QString()].lightAsset = profile.outputs[QString()].darkAsset = 0;
        auto message = QDBusMessage::createMethodCall(QStringLiteral("org.hyprshelld.Login1"), QStringLiteral("/org/hyprshelld/Login1"),
            QStringLiteral("org.hyprshelld.Login1"), QStringLiteral("Publish"));
        message.setArguments({QString::fromUtf8(encodeProfile(profile)), QVariant::fromValue(LoginAssets{image}), true, store_->revision()});
        return connection.asyncCall(message, 5000);
    }
    QDBusMessage call(const QString &method, const QVariantList &args = {}) {
        auto message = QDBusMessage::createMethodCall(QStringLiteral("org.hyprshelld.Login1"), QStringLiteral("/org/hyprshelld/Login1"),
            QStringLiteral("org.hyprshelld.Login1"), method);
        message.setArguments(args);
        QDBusPendingCallWatcher watcher(client_.asyncCall(message, 5000));
        QSignalSpy spy(&watcher, &QDBusPendingCallWatcher::finished);
        if (!watcher.isFinished()) spy.wait(6000);
        return watcher.reply();
    }
    QJsonObject object(const QDBusMessage &reply) {
        return reply.arguments().size() == 1 ? QJsonDocument::fromJson(reply.arguments()[0].toString().toUtf8()).object() : QJsonObject{};
    }
private slots:
    void initTestCase() {
        QVERIFY(server_.isConnected()); QVERIFY(client_.isConnected());
        SystemPaths paths;
        paths.stateDirectory = root_.path() + QStringLiteral("/state");
        paths.displayManagerAlias = root_.path() + QStringLiteral("/units/display-manager.service");
        paths.loginUnit = root_.path() + QStringLiteral("/units/hyprshelld-login.service");
        QVERIFY(QDir().mkpath(paths.stateDirectory)); QVERIFY(QDir().mkpath(root_.path() + QStringLiteral("/units")));
        QFile unit(paths.loginUnit); QVERIFY(unit.open(QIODevice::WriteOnly)); unit.write("fixture"); unit.close();
        store_ = std::make_unique<SystemStore>(paths, uint(getuid())); QVERIFY(store_->load());
        service_ = std::make_unique<SystemService>(*store_, server_, [this](const auto &input, auto &output) {
                if (holdWorker_) { enteredWorker_ = true; if (!releaseWorker_.tryAcquire(1, 5000)) return false; }
                output = input; return true;
            },
            [this](const QString &sender, const QString &action) { lastSender_ = sender; actions_.append(action); return authorized_; });
        QVERIFY(server_.registerService(QStringLiteral("org.hyprshelld.Login1")));
        QVERIFY(server_.registerObject(QStringLiteral("/org/hyprshelld/Login1"), service_.get(), QDBusConnection::ExportAllSlots
            | QDBusConnection::ExportAllProperties | QDBusConnection::ExportScriptableSignals));
    }
    void inspectIsCallerRelativeAndPassive() {
        const auto result = call(QStringLiteral("Inspect"));
        QCOMPARE(result.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(object(result).size(), 12);
        QVERIFY(!object(result)[QStringLiteral("callerEnrolled")].toBool());
        QVERIFY(actions_.isEmpty());
        QVERIFY(!QJsonDocument::fromJson(service_->snapshotJson().toUtf8()).object().contains(QStringLiteral("callerEnrolled")));
    }
    void deniedAdministratorCannotEnroll() {
        authorized_ = false;
        const auto result = call(QStringLiteral("Enroll"), {QStringLiteral("automatic"), store_->revision()});
        QCOMPARE(result.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(result.errorName(), QStringLiteral("org.hyprshelld.Login1.Error.Denied"));
        QCOMPARE(actions_.last(), QStringLiteral("org.hyprshelld.login.enroll"));
        QCOMPARE(lastSender_, client_.baseService());
        QCOMPARE(store_->snapshot()[QStringLiteral("mode")], QStringLiteral("off"));
    }
    void enrollmentUsesBusUidNotClaimedUid() {
        authorized_ = true;
        const auto result = call(QStringLiteral("Enroll"), {QStringLiteral("automatic"), store_->revision()});
        QCOMPARE(result.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(object(result)[QStringLiteral("enrolledUid")], QString::number(getuid()));
        QVERIFY(object(result)[QStringLiteral("callerEnrolled")].toBool());
        const int authorizationCount = actions_.size();
        const auto publication = call(QStringLiteral("Publish"), {QString::fromUtf8(encodeProfile(Profile{})), QVariant::fromValue(LoginAssets{}), true, store_->revision()});
        QCOMPARE(publication.type(), QDBusMessage::ReplyMessage);
        QVERIFY(object(publication)[QStringLiteral("published")].toBool());
        QCOMPARE(actions_.size(), authorizationCount);
    }
    void otherEnrolledUidCannotBeSpoofed() {
        QVERIFY(store_->enroll(uint(getuid()) + 1, QStringLiteral("automatic"), store_->revision()));
        const auto result = call(QStringLiteral("Publish"), {QString::fromUtf8(encodeProfile(Profile{})), QVariant::fromValue(LoginAssets{}), true, store_->revision()});
        QCOMPARE(result.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(result.errorName(), QStringLiteral("org.hyprshelld.Login1.Error.Denied"));
        QVERIFY(!object(call(QStringLiteral("Inspect")))[QStringLiteral("callerEnrolled")].toBool());
    }
    void administratorsHaveSeparateFixedActions() {
        authorized_ = false;
        for (const auto &name : {QStringLiteral("Enable"), QStringLiteral("Restore"), QStringLiteral("Revoke")}) {
            const auto result = call(name, {store_->revision()});
            QCOMPARE(result.type(), QDBusMessage::ErrorMessage);
            QCOMPARE(actions_.last(), QStringLiteral("org.hyprshelld.login.") + name.toLower());
        }
        authorized_ = true;
        QCOMPARE(call(QStringLiteral("Enable"), {store_->revision()}).type(), QDBusMessage::ReplyMessage);
        QVERIFY(store_->snapshot()[QStringLiteral("enabled")].toBool());
        QCOMPARE(call(QStringLiteral("Restore"), {store_->revision()}).type(), QDBusMessage::ReplyMessage);
        QVERIFY(!store_->snapshot()[QStringLiteral("enabled")].toBool());
        QCOMPARE(call(QStringLiteral("Revoke"), {store_->revision()}).type(), QDBusMessage::ReplyMessage);
    }
    void noDirectCallerAndNoGenericMethod() {
        QVERIFY(service_->Enroll(QStringLiteral("automatic"), store_->revision()).isEmpty());
        QCOMPARE(store_->snapshot()[QStringLiteral("mode")], QStringLiteral("off"));
        QCOMPARE(call(QStringLiteral("RunCommand"), {QStringLiteral("/bin/true")}).type(), QDBusMessage::ErrorMessage);
    }
    void nativePolkitUsesUniqueBusSubjectAndStrictReply() {
        QThread thread;
        auto *polkit = new FakePolkit;
        polkit->expectedSender = client_.baseService();
        polkit->moveToThread(&thread);
        connect(&thread, &QThread::finished, polkit, &QObject::deleteLater);
        thread.start();
        const auto cleanup = qScopeGuard([&] {
            server_.unregisterObject(QStringLiteral("/org/freedesktop/PolicyKit1/Authority"));
            server_.unregisterService(QStringLiteral("org.freedesktop.PolicyKit1"));
            thread.quit(); thread.wait();
        });
        QVERIFY(server_.registerService(QStringLiteral("org.freedesktop.PolicyKit1")));
        QVERIFY(server_.registerVirtualObject(QStringLiteral("/org/freedesktop/PolicyKit1/Authority"), polkit));
        QVERIFY(SystemService::authorize(client_, client_.baseService(), QStringLiteral("allow")));
        bool valid = false;
        QMetaObject::invokeMethod(polkit, [&] { valid = polkit->validRequest; }, Qt::BlockingQueuedConnection);
        QVERIFY(valid);
        QVERIFY(!SystemService::authorize(client_, client_.baseService(), QStringLiteral("deny")));
        QVERIFY(!SystemService::authorize(client_, client_.baseService(), QStringLiteral("malformed")));
    }
    void concurrentMutationsRejectedAndInspectionResponsive() {
        QVERIFY(store_->enroll(uint(getuid()), QStringLiteral("automatic"), store_->revision()));
        holdWorker_ = true; enteredWorker_ = false;
        const auto release = qScopeGuard([&] { holdWorker_ = false; releaseWorker_.release(); });
        QDBusPendingCallWatcher first(publish(client_));
        QTRY_VERIFY(enteredWorker_.load());
        QCOMPARE(call(QStringLiteral("Inspect")).type(), QDBusMessage::ReplyMessage);
        const int authorizations = actions_.size();
        QCOMPARE(call(QStringLiteral("Enable"), {store_->revision()}).errorName(), QStringLiteral("org.hyprshelld.Login1.Error.Busy"));
        QCOMPARE(actions_.size(), authorizations);
        QDBusPendingCallWatcher second(publish(client_));
        QTRY_VERIFY(second.isFinished());
        QCOMPARE(second.reply().errorName(), QStringLiteral("org.hyprshelld.Login1.Error.Busy"));
        holdWorker_ = false; releaseWorker_.release();
        QTRY_VERIFY(first.isFinished()); QCOMPARE(first.reply().type(), QDBusMessage::ReplyMessage);
    }
    void preparationRechecksRevisionBeforeCommit() {
        QVERIFY(store_->enroll(uint(getuid()), QStringLiteral("automatic"), store_->revision()));
        holdWorker_ = true; enteredWorker_ = false;
        while (releaseWorker_.tryAcquire()) {}
        const auto release = qScopeGuard([&] { holdWorker_ = false; releaseWorker_.release(); });
        QDBusPendingCallWatcher pending(publish(client_));
        QTRY_VERIFY(enteredWorker_.load());
        const auto previous = store_->snapshot().value(QStringLiteral("profileJson"));
        QVERIFY(store_->enroll(uint(getuid()), QStringLiteral("manual"), store_->revision()));
        holdWorker_ = false; releaseWorker_.release();
        QTRY_VERIFY(pending.isFinished());
        QCOMPARE(pending.reply().errorName(), QStringLiteral("org.hyprshelld.Login1.Error.Conflict"));
        QCOMPARE(store_->snapshot()[QStringLiteral("profileJson")], previous);
    }
    void disconnectedCallerCannotCommitPreparedImages() {
        QVERIFY(store_->enroll(uint(getuid()), QStringLiteral("automatic"), store_->revision()));
        holdWorker_ = true; enteredWorker_ = false;
        while (releaseWorker_.tryAcquire()) {}
        const auto release = qScopeGuard([&] { holdWorker_ = false; releaseWorker_.release(); });
        const auto previous = store_->snapshot();
        const QString name = QStringLiteral("login-system-disconnecting-client");
        {
            const auto connection = QDBusConnection::connectToBus(QDBusConnection::SessionBus, name);
            auto pending = publish(connection);
            QTRY_VERIFY(enteredWorker_.load());
        }
        QDBusConnection::disconnectFromBus(name);
        QSignalSpy retired(service_.get(), &SystemService::activity);
        holdWorker_ = false; releaseWorker_.release();
        QTRY_VERIFY(!retired.isEmpty());
        QCOMPARE(store_->snapshot(), previous);
    }
    void cleanupTestCase() {
        server_.unregisterObject(QStringLiteral("/org/hyprshelld/Login1"));
        server_.unregisterService(QStringLiteral("org.hyprshelld.Login1"));
    }
};
QTEST_GUILESS_MAIN(LoginSystemDBusTest)
#include "login_system_dbus_test.moc"
