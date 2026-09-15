#include "qml/HyprShelld/Client/login_client.h"
#include "login/profile.h"
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QtTest>

using namespace HyprShelld;
namespace {
const QString service = QStringLiteral("org.hyprshelld.Login1");
const QString path = QStringLiteral("/org/hyprshelld/Login1");
const QString config = QStringLiteral("org.hyprshelld.Config1");
const QString publicationPath = QStringLiteral("/org/hyprshelld/Config1/Login");
const QString publicationInterface = QStringLiteral("org.hyprshelld.LoginPublication1");
QString json(const QJsonObject &object) { return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)); }
class Fake final : public QDBusVirtualObject {
public:
    QJsonObject snapshot{{"version", 1}, {"revision", "7"}, {"enrolledUid", "1000"},
        {"mode", "manual"}, {"callerEnrolled", true}, {"enabled", false},
        {"restoreAvailable", false}, {"activationState", "disabled"}, {"published", false},
        {"profileJson", ""}, {"publicationSerial", "0"}, {"publishedAt", ""}};
    QJsonObject publication{{"version", 1}, {"status", "pending"}, {"configRevision", "10"}, {"error", ""}};
    QString rawSnapshot;
    QString error;
    QStringList methods;
    QVariantList arguments;
    bool interactive = false;
    bool hold = false;
    QList<QDBusMessage> held;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        methods.append(message.member());
        if (message.member() == u"Inspect") {
            connection.send(message.createReply(QVariantList{rawSnapshot.isEmpty() ? json(snapshot) : rawSnapshot}));
        } else if (message.member() == u"GetSnapshot") {
            connection.send(message.createReply(QVariantList{json(publication)}));
        } else {
            arguments = message.arguments();
            interactive = message.isInteractiveAuthorizationAllowed();
            if (hold) held.append(message);
            else if (!error.isEmpty()) connection.send(message.createErrorReply(service + ".Error." + error, "Backend details must not appear in the UI"));
            else if (message.member() == u"PublishNow") connection.send(message.createReply());
            else connection.send(message.createReply(QVariantList{json(snapshot)}));
        }
        return true;
    }
};
}

class LoginClientTest final : public QObject {
    Q_OBJECT
    QDBusConnection server_ = QDBusConnection::sessionBus();
    QDBusConnection bus_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("login-client-fixture"));
    std::unique_ptr<Fake> fake_;
    std::unique_ptr<LoginClient> client_;
    void notify() {
        auto changed = QDBusMessage::createSignal(path, service, QStringLiteral("Changed"));
        auto global = fake_->snapshot;
        global.remove("callerEnrolled");
        changed.setArguments({json(global)});
        server_.send(changed);
    }
private slots:
    void init() {
        QVERIFY(server_.isConnected()); QVERIFY(bus_.isConnected());
        fake_ = std::make_unique<Fake>();
        QVERIFY(server_.registerService(service));
        QVERIFY(server_.registerService(config));
        QVERIFY(server_.registerVirtualObject(path, fake_.get()));
        QVERIFY(server_.registerVirtualObject(publicationPath, fake_.get()));
        client_ = std::make_unique<LoginClient>(bus_, bus_, nullptr);
    }
    void cleanup() {
        client_.reset();
        server_.unregisterObject(path); server_.unregisterObject(publicationPath);
        server_.unregisterService(service); server_.unregisterService(config);
        fake_.reset();
    }
    void openingIsPassiveAndCallerRelative() {
        QVERIFY(fake_->methods.isEmpty());
        client_->setActive(true);
        QTRY_VERIFY(client_->available());
        QTRY_COMPARE(client_->publicationStatus(), QStringLiteral("pending"));
        QCOMPARE(client_->revisionToken(), QStringLiteral("7"));
        QVERIFY(client_->callerEnrolled());
        for (const auto &method : fake_->methods) QVERIFY(method == u"Inspect" || method == u"GetSnapshot");
        fake_->snapshot["callerEnrolled"] = false;
        notify();
        QTRY_VERIFY(!client_->callerEnrolled());
        QVERIFY(client_->available());
    }
    void confirmationRevisionCannotRetarget() {
        client_->refresh(); QTRY_VERIFY(client_->available());
        QSignalSpy finished(client_.get(), &LoginClient::operationFinished);
        client_->enroll(QStringLiteral("automatic"), QStringLiteral("6"));
        QCOMPARE(finished.size(), 1); QCOMPARE(finished[0][0].toBool(), false);
        QVERIFY(!fake_->methods.contains(QStringLiteral("Enroll")));
        client_->enroll(QStringLiteral("automatic"), client_->revisionToken());
        QTRY_COMPARE(finished.size(), 2);
        QCOMPARE(fake_->arguments, QVariantList({QStringLiteral("automatic"), QStringLiteral("7")}));
        QVERIFY(fake_->interactive);
        QCOMPARE(finished[1][0].toBool(), true);
    }
    void denialDoesNotRetryOrExposeBackendText() {
        client_->refresh(); QTRY_VERIFY(client_->available());
        fake_->error = QStringLiteral("Denied");
        QSignalSpy finished(client_.get(), &LoginClient::operationFinished);
        client_->enableLogin(client_->revisionToken());
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!finished[0][0].toBool());
        QVERIFY(client_->errorText().contains(QStringLiteral("authorization")));
        QVERIFY(!client_->errorText().contains(QStringLiteral("Backend details")));
        QCOMPARE(fake_->methods.count(QStringLiteral("Enable")), 1);
    }
    void publishedPreviewUsesOnlyPublicValidatedGeneration() {
        Login::Profile profile;
        profile.configRevision = QStringLiteral("987");
        profile.fontFamily = QStringLiteral("Manrope");
        profile.time.hourCycle = QStringLiteral("12h");
        profile.lastPublishedMode = QStringLiteral("light");
        profile.assetDigests.append(QString(64, u'a'));
        profile.outputs[QString{}].lightAsset = 0;
        fake_->snapshot["published"] = true;
        fake_->snapshot["profileJson"] = QString::fromUtf8(Login::encodeProfile(profile));
        fake_->snapshot["publicationSerial"] = QStringLiteral("12");
        fake_->snapshot["publishedAt"] = QStringLiteral("2026-09-14T12:00:00.000Z");
        client_->refresh(); QTRY_VERIFY(client_->available());
        const auto appearance = client_->publishedAppearance();
        QCOMPARE(appearance.value("configRevision").toString(), QStringLiteral("987"));
        QCOMPARE(appearance.value("fontFamily").toString(), QStringLiteral("Manrope"));
        QCOMPARE(appearance.value("effectiveMode").toString(), QStringLiteral("light"));
        QCOMPARE(appearance.value("wallpaperSource").toUrl().toLocalFile(),
            QStringLiteral("/var/lib/hyprshelld/login/profile-12/") + QString(64, u'a') + QStringLiteral(".png"));
        QVERIFY(!appearance.value("palette").toMap().isEmpty());
        fake_->snapshot["profileJson"] = QStringLiteral("{\"homePath\":\"/home/private/wall.png\"}");
        client_->refresh(); QTRY_VERIFY(!client_->available());
        QVERIFY(client_->publishedAppearance().isEmpty());
    }
    void malformedSnapshots_data() {
        QTest::addColumn<QString>("key"); QTest::addColumn<QVariant>("value");
        QTest::newRow("numeric-revision") << "revision" << QVariant(7);
        QTest::newRow("leading-zero") << "revision" << QVariant("07");
        QTest::newRow("overflow") << "revision" << QVariant("18446744073709551616");
        QTest::newRow("unknown-key") << "extra" << QVariant(true);
        QTest::newRow("incoherent-enabled") << "enabled" << QVariant(true);
        QTest::newRow("wrong-bool") << "callerEnrolled" << QVariant("true");
        QTest::newRow("missing-profile") << "published" << QVariant(true);
        QTest::newRow("owner-off") << "mode" << QVariant("off");
    }
    void malformedSnapshots() {
        QFETCH(QString, key); QFETCH(QVariant, value);
        fake_->snapshot[key] = QJsonValue::fromVariant(value);
        client_->refresh();
        QTRY_VERIFY(fake_->methods.contains(QStringLiteral("Inspect")));
        QTest::qWait(30);
        QVERIFY(!client_->available());
    }
    void duplicateKeysRejected() {
        fake_->rawSnapshot = json(fake_->snapshot);
        fake_->rawSnapshot.insert(1, QStringLiteral("\"revision\":\"7\","));
        client_->refresh();
        QTRY_VERIFY(fake_->methods.contains(QStringLiteral("Inspect")));
        QTest::qWait(30); QVERIFY(!client_->available());
    }
    void manualPublicationDoesNotClaimSuccessBeforePublished() {
        client_->refresh(); QTRY_VERIFY(client_->available());
        QTRY_COMPARE(client_->publicationStatus(), QStringLiteral("pending"));
        QSignalSpy finished(client_.get(), &LoginClient::operationFinished);
        client_->publishNow();
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(fake_->methods.count(QStringLiteral("PublishNow")), 1);
        QVERIFY(fake_->arguments.isEmpty()); QVERIFY(!fake_->interactive);
        QVERIFY(!client_->published());
        QCOMPARE(client_->publicationStatus(), QStringLiteral("pending"));
        fake_->error = QStringLiteral("Unavailable");
        client_->publishNow(); QTRY_COMPARE(finished.size(), 2);
        QVERIFY(!finished[1][0].toBool());
        QVERIFY(client_->errorText().contains(QStringLiteral("retained")));
    }
    void ownerLossInvalidatesPendingAndLateReply() {
        client_->setActive(true); QTRY_VERIFY(client_->available());
        fake_->hold = true;
        QSignalSpy finished(client_.get(), &LoginClient::operationFinished);
        client_->enableLogin(client_->revisionToken());
        QTRY_COMPARE(fake_->held.size(), 1);
        QVERIFY(server_.unregisterService(service));
        QTRY_VERIFY(!client_->requestPending());
        QTRY_VERIFY(!client_->available());
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished[0][0].toBool());
        // A reply from the old name owner must not resurrect trusted state.
        fake_->snapshot["revision"] = QStringLiteral("99");
        server_.send(fake_->held[0].createReply(QVariantList{json(fake_->snapshot)}));
        QTest::qWait(40);
        QVERIFY(!client_->available());
        QCOMPARE(finished.size(), 1);
        QVERIFY(server_.registerService(service));
        QTRY_VERIFY(client_->available());
        QCOMPARE(client_->revisionToken(), QStringLiteral("99"));
    }
};
QTEST_GUILESS_MAIN(LoginClientTest)
#include "login_client_test.moc"
