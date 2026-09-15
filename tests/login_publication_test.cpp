#include "login/publication.h"
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>

using namespace HyprShelld;
using namespace HyprShelld::Login;
namespace {
QString json(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QJsonObject status(const Publication &p) { return QJsonDocument::fromJson(p.GetSnapshot().toUtf8()).object(); }
class Fixture final : public QDBusVirtualObject {
public:
    bool enrolled = true, failPublish = false, holdColors = false;
    QString mode = QStringLiteral("automatic"), colorStatus = QStringLiteral("ready");
    QString revision = QStringLiteral("1"), colorRevision = QStringLiteral("7"), published;
    QJsonObject wallpaper;
    QDBusMessage held;
    int publishes = 0, inspectReads = 0, colorReads = 0, wallpaperReads = 0;
    bool lastAutomatic = false;
    QList<QByteArray> assets;
    QString introspect(const QString &) const override { return {}; }
    QJsonObject machine() const { return {{"version", 1}, {"revision", revision}, {"callerEnrolled", enrolled},
        {"enrolledUid", enrolled ? QStringLiteral("1000") : QString{}}, {"mode", mode}, {"published", !published.isEmpty()}, {"profileJson", published}}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &bus) override {
        if (m.member() == "Inspect") { ++inspectReads; bus.send(m.createReply(json(machine()))); }
        else if (m.member() == "Publish") {
            if (failPublish || m.arguments().last().toString() != revision) bus.send(m.createErrorReply(QStringLiteral("org.hyprshelld.Login1.Error.Rejected"), QStringLiteral("Rejected")));
            else {
                ++publishes; published = m.arguments()[0].toString(); assets = qdbus_cast<QList<QByteArray>>(m.arguments()[1]);
                lastAutomatic = m.arguments()[2].toBool(); bus.send(m.createReply(json(machine())));
            }
        } else if (m.member() == "GetSnapshot") {
            ++colorReads;
            const auto value = json({{"inputRevision", colorRevision}, {"mode", "dark"}, {"status", colorStatus},
                {"palettes", Colors::pairToObject(Colors::defaults())}, {"sources", QJsonObject{}}});
            if (holdColors) { m.setDelayedReply(true); held = m.createReply(value); holdColors = false; }
            else bus.send(m.createReply(value));
        } else if (m.member() == "Get") {
            ++wallpaperReads; bus.send(m.createReply(QVariant::fromValue(QDBusVariant(json(wallpaper)))));
        } else return false;
        return true;
    }
};
}

class LoginPublicationTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temporary_{QStringLiteral("/tmp/hsd-login-pub-XXXXXX")};
    QProcess daemon_;
    QProcess configd_;
    QString address_;
    std::optional<QDBusConnection> bus_;
    std::optional<QDBusConnection> clientBus_;
    Fixture fixture_;
    ConfigState inputs_;
    std::unique_ptr<Publication> publisher_;
    QString writeImage(const QString &name, QColor color) {
        const auto path = temporary_.filePath(name); QImage image(64, 32, QImage::Format_RGB32); image.fill(color);
        image.setText(QStringLiteral("private"), QStringLiteral("PRIVATE_METADATA")); return image.save(path) ? path : QString{};
    }
    void start(QString helper = QStringLiteral(WALLPAPER_IMAGE_WORKER)) {
        publisher_ = std::make_unique<Publication>(*clientBus_, *clientBus_, std::move(helper));
        publisher_->setInputs(inputs_, QStringLiteral("dark")); publisher_->start();
    }
private slots:
    void initTestCase() {
        QVERIFY(temporary_.isValid()); QFile config(temporary_.filePath(QStringLiteral("bus.conf")));
        QVERIFY(config.open(QIODevice::WriteOnly));
        const auto bytes = QByteArray("<busconfig><type>session</type><listen>unix:path=") + temporary_.filePath("bus").toUtf8()
            + "</listen><auth>EXTERNAL</auth><policy context=\"default\"><allow send_destination=\"*\"/><allow receive_sender=\"*\"/><allow own=\"*\"/></policy></busconfig>";
        QCOMPARE(config.write(bytes), bytes.size()); config.close();
        daemon_.start(QStringLiteral("dbus-daemon"), {"--nofork", "--print-address=1", "--config-file=" + config.fileName()});
        QVERIFY(daemon_.waitForStarted(1000)); QVERIFY2(daemon_.waitForReadyRead(1000), daemon_.readAllStandardError().constData());
        address_ = QString::fromUtf8(daemon_.readLine().trimmed());
        bus_ = QDBusConnection::connectToBus(address_, QStringLiteral("login-publication-test"));
        clientBus_ = QDBusConnection::connectToBus(address_, QStringLiteral("login-publication-client-test"));
        QVERIFY(bus_->isConnected()); QVERIFY(clientBus_->isConnected()); qDBusRegisterMetaType<QList<QByteArray>>();
        for (const auto &name : {"org.hyprshelld.Login1", "org.hyprshelld.Color1"}) QVERIFY(bus_->registerService(QString::fromLatin1(name)));
        for (const auto &path : {"/org/hyprshelld/Login1", "/org/hyprshelld/Color1", "/org/hyprshelld/Coordinator1/Wallpaper"})
            QVERIFY(bus_->registerVirtualObject(QString::fromLatin1(path), &fixture_));
    }
    void init() {
        fixture_.enrolled = true; fixture_.failPublish = false; fixture_.holdColors = false;
        fixture_.mode = QStringLiteral("automatic"); fixture_.colorStatus = QStringLiteral("ready");
        fixture_.revision = QStringLiteral("1"); fixture_.colorRevision = QStringLiteral("7");
        fixture_.published.clear(); fixture_.assets.clear(); fixture_.publishes = fixture_.inspectReads = fixture_.colorReads = fixture_.wallpaperReads = 0;
        fixture_.held = {}; fixture_.wallpaper = {}; inputs_ = {}; inputs_.revision = 7;
    }
    void cleanup() {
        publisher_.reset();
        if (configd_.state() != QProcess::NotRunning) {
            configd_.terminate();
            if (!configd_.waitForFinished(1000)) { configd_.kill(); configd_.waitForFinished(1000); }
        }
        bus_->unregisterService(QStringLiteral("org.hyprshelld.Coordinator1"));
    }
    void realConfigdPublishesSharedSavesWithoutShellAndExportsClosedEndpoint() {
        const auto root = temporary_.filePath(QStringLiteral("configd"));
        const auto runtime = root + QStringLiteral("/runtime");
        QVERIFY(QDir().mkpath(runtime));
        QVERIFY(QFile::setPermissions(runtime, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QProcessEnvironment environment;
        environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin"));
        environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
        environment.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), address_);
        environment.insert(QStringLiteral("DBUS_SYSTEM_BUS_ADDRESS"), address_);
        environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime);
        for (const auto &location : {QStringLiteral("CONFIG"), QStringLiteral("STATE"), QStringLiteral("DATA"), QStringLiteral("CACHE")})
            environment.insert(QStringLiteral("XDG_") + location + QStringLiteral("_HOME"), root + u'/' + location.toLower());
        configd_.setProcessEnvironment(environment); configd_.setProcessChannelMode(QProcess::MergedChannels);
        fixture_.colorRevision = QStringLiteral("0");
        configd_.start(QStringLiteral(CONFIGD_EXECUTABLE), QStringList{}); QVERIFY(configd_.waitForStarted(1000));
        QTRY_VERIFY2(bus_->interface()->isServiceRegistered(QStringLiteral("org.hyprshelld.Config1")).value(), configd_.readAll().constData());
        const auto call = [this](const QString &path, const QString &interface, const QString &method, const QVariantList &arguments = QVariantList{}) {
            auto request = QDBusMessage::createMethodCall(QStringLiteral("org.hyprshelld.Config1"), path, interface, method);
            request.setArguments(arguments); request.setAutoStartService(false);
            return clientBus_->call(request, QDBus::Block, 1000);
        };
        const auto publicationStatus = [&] {
            const auto reply = call(QStringLiteral("/org/hyprshelld/Config1/Login"), QStringLiteral("org.hyprshelld.LoginPublication1"), QStringLiteral("GetSnapshot"));
            return reply.arguments().isEmpty() ? QString{} : QJsonDocument::fromJson(reply.arguments()[0].toString().toUtf8()).object().value("status").toString();
        };
        QTRY_COMPARE(fixture_.publishes, 1); QTRY_COMPARE(publicationStatus(), QStringLiteral("published"));
        const auto introspection = call(QStringLiteral("/org/hyprshelld/Config1/Login"), QStringLiteral("org.freedesktop.DBus.Introspectable"), QStringLiteral("Introspect"));
        QCOMPARE(introspection.type(), QDBusMessage::ReplyMessage);
        QXmlStreamReader xml(introspection.arguments()[0].toString()); QStringList methods, signalNames; bool target = false;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == u"interface") target = xml.attributes().value("name") == QStringLiteral("org.hyprshelld.LoginPublication1");
            else if (target && xml.isStartElement() && xml.name() == u"method") methods.append(xml.attributes().value("name").toString());
            else if (target && xml.isStartElement() && xml.name() == u"signal") signalNames.append(xml.attributes().value("name").toString());
            else if (xml.isEndElement() && xml.name() == u"interface") target = false;
        }
        QVERIFY(!xml.hasError()); methods.sort();
        QCOMPARE(methods, QStringList({QStringLiteral("GetSnapshot"), QStringLiteral("PublishNow")}));
        QCOMPARE(signalNames, QStringList{QStringLiteral("SnapshotChanged")});
        fixture_.colorRevision = QStringLiteral("1");
        const auto saved = call(QStringLiteral("/org/hyprshelld/Config1"), QStringLiteral("org.hyprshelld.Config1"), QStringLiteral("SetTimePreferences"),
            {QStringLiteral("24h"), QStringLiteral("ar_EG"), true, false});
        QCOMPARE(saved.type(), QDBusMessage::ReplyMessage); QCOMPARE(saved.arguments()[0].toULongLong(), 1ULL);
        QTRY_COMPARE(fixture_.publishes, 2); QTRY_COMPARE(publicationStatus(), QStringLiteral("published"));
        QString error; auto profile = decodeProfile(fixture_.published.toUtf8(), error); QVERIFY(profile);
        QCOMPARE(profile->configRevision, QStringLiteral("1")); QCOMPARE(profile->time.locale, QStringLiteral("ar_EG"));
        fixture_.mode = QStringLiteral("manual");
        auto changed = QDBusMessage::createSignal(QStringLiteral("/org/hyprshelld/Login1"), QStringLiteral("org.hyprshelld.Login1"), QStringLiteral("Changed"));
        auto global = fixture_.machine(); global.remove(QStringLiteral("callerEnrolled")); changed.setArguments({json(global)}); QVERIFY(bus_->send(changed));
        QTRY_COMPARE(publicationStatus(), QStringLiteral("disabled"));
        fixture_.colorRevision = QStringLiteral("2");
        const auto frozen = call(QStringLiteral("/org/hyprshelld/Config1"), QStringLiteral("org.hyprshelld.Config1"), QStringLiteral("SetTimePreferences"),
            {QStringLiteral("12h"), QStringLiteral("de_DE"), false, true});
        QCOMPARE(frozen.type(), QDBusMessage::ReplyMessage); QCOMPARE(frozen.arguments()[0].toULongLong(), 2ULL);
        const auto beforeInspect = fixture_.inspectReads; QTRY_VERIFY(fixture_.inspectReads > beforeInspect);
        QTRY_COMPARE(publicationStatus(), QStringLiteral("disabled")); QCOMPARE(fixture_.publishes, 2);
        QCOMPARE(call(QStringLiteral("/org/hyprshelld/Config1/Login"), QStringLiteral("org.hyprshelld.LoginPublication1"), QStringLiteral("PublishNow")).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(fixture_.publishes, 3); QTRY_COMPARE(publicationStatus(), QStringLiteral("published")); QVERIFY(!fixture_.lastAutomatic);
        profile = decodeProfile(fixture_.published.toUtf8(), error); QVERIFY(profile); QCOMPARE(profile->configRevision, QStringLiteral("2"));
        const auto configCall = [&](const QString &method, const QVariantList &arguments) {
            return call(QStringLiteral("/org/hyprshelld/Config1"), QStringLiteral("org.hyprshelld.Config1"), method, arguments);
        };
        auto layout = LockLoginConfig{}; layout.clock.offsetX = 20;
        layout.backgroundDim = 0.3; layout.backgroundBlur = 2;
        QCOMPARE(configCall(QStringLiteral("SetSharedTypography"), {QStringLiteral("Manrope"), QStringLiteral("Adwaita"), QVariant::fromValue<qulonglong>(2)}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(configCall(QStringLiteral("SetTimeShowSeconds"), {true}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(configCall(QStringLiteral("SetLockLoginSettings"), {json(lockLoginConfigToObject(layout)), QVariant::fromValue<qulonglong>(4)}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(configCall(QStringLiteral("SetSharedBorder"), {true, QVariant::fromValue<uint>(5), QVariant::fromValue<uint>(17), false}).type(), QDBusMessage::ReplyMessage);
        fixture_.colorRevision = QStringLiteral("6");
        QCOMPARE(call(QStringLiteral("/org/hyprshelld/Config1/Login"), QStringLiteral("org.hyprshelld.LoginPublication1"), QStringLiteral("PublishNow")).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(fixture_.publishes, 4); QTRY_COMPARE(publicationStatus(), QStringLiteral("published"));
        profile = decodeProfile(fixture_.published.toUtf8(), error); QVERIFY2(profile, qPrintable(error));
        QCOMPARE(profile->configRevision, QStringLiteral("6")); QCOMPARE(profile->layout, layout);
        QCOMPARE(profile->time.hourCycle, QStringLiteral("12h")); QCOMPARE(profile->time.locale, QStringLiteral("de_DE"));
        QVERIFY(profile->time.showSeconds); QCOMPARE(profile->fontFamily, QStringLiteral("Manrope"));
        QCOMPARE(profile->iconTheme, QStringLiteral("Adwaita")); QCOMPARE(profile->borderWidth, 5);
        QCOMPARE(profile->cornerRadius, 17); QCOMPARE(profile->palettes, Colors::defaults());
        // These saved shared preferences reach both native targets without a
        // component owner, Time widget or running shell being present.
        const auto native = presentationFor(*profile, QStringLiteral("dark"), QStringLiteral("/public/profile-6"), {});
        for (const auto target : {LockLogin::Target::Lock, LockLogin::Target::Login}) {
            const auto rendered = LockLogin::renderNative(native, target, QStringLiteral("/usr/bin/clock"), error);
            QVERIFY2(rendered, qPrintable(error)); QVERIFY(rendered->contains(LockLogin::encodeTimeDisplay(profile->time)));
            QVERIFY(rendered->contains("font_family = Manrope")); QVERIFY(rendered->contains("outline_thickness = 5"));
        }
        const auto names = bus_->interface()->registeredServiceNames().value();
        QVERIFY(!names.contains(QStringLiteral("org.hyprshelld.Coordinator1"))); QVERIFY(!names.contains(QStringLiteral("org.freedesktop.systemd1")));
        QVERIFY(!names.contains(QStringLiteral("org.hyprshelld.Component1")));
        QCOMPARE(fixture_.wallpaperReads, 0);
    }
    void settingsOnlyAutomaticNoShellStartup() {
        start(); QTRY_COMPARE(fixture_.publishes, 1); QTRY_COMPARE(status(*publisher_)["status"].toString(), QStringLiteral("published"));
        QVERIFY(fixture_.lastAutomatic); QCOMPARE(fixture_.wallpaperReads, 0);
        const auto names = bus_->interface()->registeredServiceNames().value();
        QVERIFY(!names.contains(QStringLiteral("org.hyprshelld.Coordinator1")));
        QVERIFY(!names.contains(QStringLiteral("org.freedesktop.systemd1")));
        QString error; QVERIFY(decodeProfile(fixture_.published.toUtf8(), error));
    }
    void unenrolledDoesNotResolveOrPublish() {
        fixture_.enrolled = false; start(); QTRY_COMPARE(fixture_.inspectReads, 1);
        QTRY_COMPARE(status(*publisher_)["status"].toString(), QStringLiteral("disabled"));
        QCOMPARE(fixture_.colorReads, 0); QCOMPARE(fixture_.publishes, 0);
        publisher_->PublishNow(); QTRY_VERIFY(!status(*publisher_)["error"].toString().isEmpty()); QCOMPARE(fixture_.publishes, 0);
    }
    void manualFrozenUntilExplicitRequest() {
        fixture_.mode = QStringLiteral("manual"); start(); QTRY_COMPARE(fixture_.inspectReads, 1);
        QTRY_COMPARE(status(*publisher_)["status"].toString(), QStringLiteral("disabled"));
        QCOMPARE(fixture_.publishes, 0); publisher_->PublishNow(); QTRY_COMPARE(fixture_.publishes, 1);
        QTRY_COMPARE(status(*publisher_)["status"].toString(), QStringLiteral("published")); QVERIFY(!fixture_.lastAutomatic);
        inputs_.revision = 8; fixture_.colorRevision = QStringLiteral("8"); publisher_->setInputs(inputs_, QStringLiteral("dark"));
        QTRY_COMPARE(status(*publisher_)["status"].toString(), QStringLiteral("disabled")); QCOMPARE(fixture_.publishes, 1);
    }
    void pendingColorsRetainPublished() {
        fixture_.published = QString::fromUtf8(encodeProfile(Profile{})); const auto previous = fixture_.published;
        fixture_.colorRevision = QStringLiteral("6"); start(); QTRY_COMPARE(status(*publisher_)["status"].toString(), QStringLiteral("pending"));
        QCOMPARE(fixture_.publishes, 0); QCOMPARE(fixture_.published, previous);
        fixture_.colorRevision = QStringLiteral("7"); publisher_->PublishNow(); QTRY_COMPARE(fixture_.publishes, 1);
    }
    void staleColorJobDiscardedAndRapidSavesCoalesced() {
        fixture_.holdColors = true; start(); QTRY_COMPARE(fixture_.colorReads, 1);
        QTRY_COMPARE(fixture_.held.type(), QDBusMessage::ReplyMessage); QCOMPARE(fixture_.publishes, 0);
        for (quint64 revision = 8; revision <= 20; ++revision) {
            inputs_.revision = revision; publisher_->setInputs(inputs_, QStringLiteral("dark"));
        }
        fixture_.colorRevision = QStringLiteral("20"); QVERIFY(bus_->send(fixture_.held));
        QTRY_COMPARE(fixture_.publishes, 1); QCOMPARE(fixture_.colorReads, 2);
        QString error; const auto p = decodeProfile(fixture_.published.toUtf8(), error); QVERIFY(p); QCOMPARE(p->configRevision, QStringLiteral("20"));
    }
    void completeLightDarkAndPerOutputPairs() {
        inputs_.wallpaper.enabled = true; inputs_.wallpaper.defaultAssignment.mode = QStringLiteral("appearance");
        inputs_.wallpaper.defaultAssignment.lightPath = writeImage(QStringLiteral("private-light.png"), Qt::red);
        inputs_.wallpaper.defaultAssignment.darkPath = writeImage(QStringLiteral("private-dark.png"), Qt::blue);
        auto other = inputs_.wallpaper.defaultAssignment; other.fit = QStringLiteral("contain");
        std::swap(other.lightPath, other.darkPath); inputs_.wallpaper.outputs.insert(QStringLiteral("DP-1"), other);
        start(); QTRY_COMPARE(fixture_.publishes, 1); QString error;
        const auto p = decodeProfile(fixture_.published.toUtf8(), error); QVERIFY2(p, qPrintable(error));
        QCOMPARE(p->outputs.size(), 2); QCOMPARE(fixture_.assets.size(), 2); QVERIFY(validateAssets(*p, fixture_.assets, error));
        QCOMPARE(p->outputs[QString{}].lightAsset, p->outputs[QStringLiteral("DP-1")].darkAsset);
        QCOMPARE(p->outputs[QStringLiteral("DP-1")].fit, QStringLiteral("contain"));
        QVERIFY(!fixture_.published.contains(temporary_.path()));
        for (const auto &asset : fixture_.assets) QVERIFY(!asset.contains("PRIVATE_METADATA"));
    }
    void schedulePolicyExportsOnlySupportedAutomation_data() {
        QTest::addColumn<QString>("source"); QTest::addColumn<QString>("schedule"); QTest::addColumn<QString>("policy");
        QTest::newRow("fixed-time") << QStringLiteral("schedule") << QStringLiteral("time") << QStringLiteral("fixed");
        QTest::newRow("solar-last-published") << QStringLiteral("schedule") << QStringLiteral("sun") << QStringLiteral("last-published");
        QTest::newRow("desktop-last-published") << QStringLiteral("desktop") << QStringLiteral("time") << QStringLiteral("last-published");
    }
    void schedulePolicyExportsOnlySupportedAutomation() {
        QFETCH(QString, source); QFETCH(QString, schedule); QFETCH(QString, policy);
        inputs_.appearanceMode = QStringLiteral("automatic"); inputs_.appearanceAutomation.source = source;
        inputs_.appearanceAutomation.schedule.mode = schedule;
        inputs_.appearanceAutomation.schedule.lightStartMinute = 450;
        inputs_.appearanceAutomation.schedule.darkStartMinute = 1230;
        inputs_.appearanceAutomation.schedule.hasLocation = true;
        inputs_.appearanceAutomation.schedule.latitude = 42.12345;
        inputs_.appearanceAutomation.schedule.longitude = -71.98765;
        start(); QTRY_COMPARE(fixture_.publishes, 1);
        QString error; const auto profile = decodeProfile(fixture_.published.toUtf8(), error); QVERIFY2(profile, qPrintable(error));
        QCOMPARE(profile->modePolicy, policy); QCOMPARE(profile->lastPublishedMode, QStringLiteral("dark"));
        QCOMPARE(profile->lightStartMinute, 450); QCOMPARE(profile->darkStartMinute, 1230);
        QVERIFY(!fixture_.published.contains("latitude")); QVERIFY(!fixture_.published.contains("longitude"));
        QVERIFY(!fixture_.published.contains("42.12345")); QVERIFY(!fixture_.published.contains("71.98765"));
    }
    void missingSourceAndRejectedPublicationRetainLastGood() {
        fixture_.published = QString::fromUtf8(encodeProfile(Profile{})); const auto previous = fixture_.published;
        inputs_.wallpaper.enabled = true; inputs_.wallpaper.defaultAssignment.path = temporary_.filePath("missing.png");
        start(); QTRY_COMPARE(status(*publisher_)["status"].toString(), QStringLiteral("error"));
        QCOMPARE(fixture_.publishes, 0); QCOMPARE(fixture_.published, previous);
        publisher_.reset(); inputs_.wallpaper.enabled = false; fixture_.failPublish = true;
        start(); publisher_->PublishNow(); QTRY_COMPARE(status(*publisher_)["status"].toString(), QStringLiteral("error"));
        QCOMPARE(fixture_.published, previous);
    }
    void rotationDoesNotActivateAbsentCoordinator() {
        inputs_.wallpaper.enabled = true; inputs_.wallpaper.defaultAssignment.mode = QStringLiteral("rotation");
        inputs_.wallpaper.defaultAssignment.rotation.folder = temporary_.path();
        start(); QTRY_COMPARE(status(*publisher_)["status"].toString(), QStringLiteral("pending"));
        QCOMPARE(fixture_.publishes, 0); QCOMPARE(fixture_.wallpaperReads, 0);
        QVERIFY(!bus_->interface()->isServiceRegistered(QStringLiteral("org.hyprshelld.Coordinator1")).value());
    }
    void rotationPublishesOnlyAcceptedOriginalAndFollowsAcceptedChange() {
        QVERIFY(bus_->registerService(QStringLiteral("org.hyprshelld.Coordinator1")));
        inputs_.wallpaper.enabled = true; inputs_.wallpaper.defaultAssignment.mode = QStringLiteral("rotation");
        inputs_.wallpaper.defaultAssignment.rotation.folder = temporary_.path();
        const auto first = writeImage(QStringLiteral("accepted-one.png"), Qt::red);
        const auto second = writeImage(QStringLiteral("accepted-two.png"), Qt::blue);
        const auto accepted = [this](const QString &path) {
            fixture_.wallpaper = {{"revision", "7"}, {"rotations", QJsonArray{QJsonObject{
                {"name", ""}, {"path", path}, {"paused", true}, {"status", "ready"}, {"message", ""}, {"nextChange", ""}}}}};
        };
        accepted(first); start(); QTRY_COMPARE(fixture_.publishes, 1);
        QTRY_COMPARE(status(*publisher_)["status"].toString(), QStringLiteral("published"));
        QCOMPARE(fixture_.assets.size(), 1); QCOMPARE(QImage::fromData(fixture_.assets[0]).pixelColor(0, 0), QColor(Qt::red));
        QString error; auto profile = decodeProfile(fixture_.published.toUtf8(), error); QVERIFY(profile);
        QCOMPARE(profile->outputs[QString{}].lightAsset, profile->outputs[QString{}].darkAsset);
        const auto previous = fixture_.published;
        accepted(second);
        auto changed = QDBusMessage::createSignal(QStringLiteral("/org/hyprshelld/Coordinator1/Wallpaper"),
            QStringLiteral("org.hyprshelld.Wallpaper1"), QStringLiteral("SnapshotChanged"));
        changed.setArguments({json(fixture_.wallpaper)}); QVERIFY(bus_->send(changed));
        QTRY_COMPARE(fixture_.publishes, 2); QTRY_COMPARE(status(*publisher_)["status"].toString(), QStringLiteral("published"));
        QCOMPARE(fixture_.assets.size(), 1); QCOMPARE(QImage::fromData(fixture_.assets[0]).pixelColor(0, 0), QColor(Qt::blue));
        QVERIFY(fixture_.published != previous); QVERIFY(!fixture_.published.contains(temporary_.path()));
        profile = decodeProfile(fixture_.published.toUtf8(), error); QVERIFY(profile); QCOMPARE(profile->configRevision, QStringLiteral("7"));
        QVERIFY(!bus_->interface()->isServiceRegistered(QStringLiteral("org.freedesktop.systemd1")).value());
    }
    void cleanupTestCase() {
        publisher_.reset(); if (clientBus_) QDBusConnection::disconnectFromBus(clientBus_->name()); clientBus_.reset();
        if (bus_) QDBusConnection::disconnectFromBus(bus_->name()); bus_.reset();
        daemon_.terminate(); if (!daemon_.waitForFinished(1000)) { daemon_.kill(); daemon_.waitForFinished(1000); }
    }
};
QTEST_GUILESS_MAIN(LoginPublicationTest)
#include "login_publication_test.moc"
