#include "color_client.h"
#include "color/color_core.h"
#include "config/color_config.h"

#include <QDBusConnectionInterface>
#include <QDBusVirtualObject>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QtTest>

using namespace HyprShelld;

namespace {
const QString name = QStringLiteral("org.hyprshelld.Color1");
const QString path = QStringLiteral("/org/hyprshelld/Color1");

QString encoded(const QJsonObject& value)
{
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
}

QString snapshot(const QString& preset = QStringLiteral("hsd"), const QString& generation = QStringLiteral("1"),
                 const QString& status = QStringLiteral("ready"), const QString& mode = QStringLiteral("dark"))
{
    const Colors::PalettePair pair {*Colors::generate(Colors::Mode::Light, preset),
                                   *Colors::generate(Colors::Mode::Dark, preset)};
    return encoded({{"schemaVersion", 1}, {"algorithmVersion", Colors::AlgorithmVersion},
        {"generation", generation}, {"inputRevision", "7"}, {"mode", mode}, {"status", status},
        {"error", ""}, {"palettes", Colors::pairToObject(pair)}, {"sources", QJsonObject {}},
        {"data", Colors::exportData(pair, mode == "light" ? Colors::Mode::Light : Colors::Mode::Dark)}});
}

QString primary(const QVariantMap& palettes, const QString& mode = QStringLiteral("dark"))
{
    return palettes.value(mode).toMap().value(QStringLiteral("primary")).toString();
}

class FakeColorService final : public QDBusVirtualObject {
public:
    QString current = snapshot();
    QString preview = snapshot(QStringLiteral("purple"));
    bool holdGet = false;
    bool holdPreview = false;
    bool earlyPreview = false;
    bool rejectPreview = false;
    QDBusMessage heldSnapshot;
    QDBusMessage heldPreview;
    QString heldPreviewId;
    QString heldPreviewOwner;
    QString lastPreviewId;
    QString lastPreviewOwner;
    QStringList canceled;
    QStringList requested;
    int serial = 0;
    int retryCount = 0;

    QString introspect(const QString&) const override { return {}; }

    bool signalSnapshot(const QDBusConnection& connection) const
    {
        auto signal = QDBusMessage::createSignal(path, name, QStringLiteral("SnapshotChanged"));
        signal.setArguments({current});
        return connection.send(signal);
    }

    bool signalPreview(const QDBusConnection& connection, const QString& owner,
                       const QString& id, const QString& value) const
    {
        auto signal = QDBusMessage::createTargetedSignal(owner, path, name, QStringLiteral("PreviewReady"));
        signal.setArguments({id, value});
        return connection.send(signal);
    }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override
    {
        if (message.interface() != name)
            return false;
        if (message.member() == "GetSnapshot") {
            if (holdGet) {
                holdGet = false;
                message.setDelayedReply(true);
                heldSnapshot = message.createReply(QVariantList {current});
            } else
                connection.send(message.createReply(QVariantList {current}));
            return true;
        }
        if (message.member() == "Preview") {
            requested.push_back(message.arguments().value(0).toString());
            if (rejectPreview) {
                connection.send(message.createErrorReply(name + ".Busy", "Busy"));
                return true;
            }
            lastPreviewId = QString::number(++serial);
            lastPreviewOwner = message.service();
            if (holdPreview) {
                holdPreview = false;
                message.setDelayedReply(true);
                heldPreview = message.createReply(QVariantList {lastPreviewId});
                heldPreviewId = lastPreviewId;
                heldPreviewOwner = lastPreviewOwner;
            } else {
                if (earlyPreview)
                    signalPreview(connection, lastPreviewOwner, lastPreviewId, preview);
                connection.send(message.createReply(QVariantList {lastPreviewId}));
            }
            return true;
        }
        if (message.member() == "Cancel") {
            canceled.push_back(message.arguments().value(0).toString());
            connection.send(message.createReply(QVariantList {true}));
            return true;
        }
        if (message.member() == "RetrySavedSource") {
            ++retryCount;
            connection.send(message.createReply());
            return true;
        }
        return false;
    }
};

} // namespace

class ColorClientTest final : public QObject {
    Q_OBJECT
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusConnection server_ {QStringLiteral("color-client-disconnected")};
    FakeColorService service_;
    QString serverName_;
    int connectionSerial_ = 0;

private slots:
    void initTestCase()
    {
        QVERIFY(bus_.isConnected());
        const auto names = bus_.interface()->activatableServiceNames();
        QVERIFY(names.isValid());
        QCOMPARE(names.value(), QStringList {QStringLiteral("org.freedesktop.DBus")});
    }

    void init()
    {
        service_.current = snapshot();
        service_.preview = snapshot(QStringLiteral("purple"));
        service_.holdGet = false;
        service_.holdPreview = false;
        service_.earlyPreview = false;
        service_.rejectPreview = false;
        service_.heldSnapshot = {};
        service_.heldPreview = {};
        service_.heldPreviewId.clear();
        service_.heldPreviewOwner.clear();
        service_.lastPreviewId.clear();
        service_.lastPreviewOwner.clear();
        service_.canceled.clear();
        service_.requested.clear();
        service_.serial = 0;
        service_.retryCount = 0;
        serverName_ = "color-client-test-" + QString::number(++connectionSerial_);
        server_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, serverName_);
        QVERIFY(server_.isConnected());
        QVERIFY(server_.registerVirtualObject(path, &service_));
        QVERIFY(server_.registerService(name));
    }

    void cleanup()
    {
        server_.unregisterService(name);
        server_.unregisterObject(path);
        QDBusConnection::disconnectFromBus(serverName_);
    }

    void readsPairAndRetainsItAcrossOwnerLoss()
    {
        service_.current = snapshot("orange", "17");
        ColorClient client(bus_, nullptr);
        QTRY_VERIFY(client.available());
        QCOMPARE(client.status(), QString("ready"));
        QCOMPARE(primary(client.palettes()), QString("#fff97316"));
        const auto retained = client.palettes();
        QVERIFY(server_.unregisterService(name));
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.palettes(), retained);
        QCOMPARE(client.status(), QString("unavailable"));
        QVERIFY(!client.errorMessage().isEmpty());

        const QString replacementName = serverName_ + "-replacement";
        auto replacement = QDBusConnection::connectToBus(QDBusConnection::SessionBus, replacementName);
        FakeColorService replacementService;
        replacementService.current = snapshot("hsd", "0", "unavailable");
        QVERIFY(replacement.registerVirtualObject(path, &replacementService));
        QVERIFY(replacement.registerService(name));
        QTRY_VERIFY(client.available());
        QCOMPARE(client.status(), QString("unavailable"));
        QCOMPARE(client.palettes(), retained);
        for (const auto &status : {QStringLiteral("updating"), QStringLiteral("degraded")}) {
            replacementService.current = snapshot("hsd", "1", status);
            QVERIFY(replacementService.signalSnapshot(replacement));
            QTRY_COMPARE(client.status(), status);
            QCOMPARE(client.palettes(), retained);
        }
        replacementService.current = snapshot("green", "2");
        QVERIFY(replacementService.signalSnapshot(replacement));
        QTRY_COMPARE(primary(client.palettes()), QString("#ff22c55e"));
        replacement.unregisterService(name);
        replacement.unregisterObject(path);
        QDBusConnection::disconnectFromBus(replacementName);
        QTRY_VERIFY(!client.available());
    }

    void lateSubscriberUsesRetainedPairDuringSourceFailure()
    {
        service_.current = snapshot("orange", "17", "degraded");
        ColorClient client(bus_, nullptr);
        QTRY_VERIFY(client.available());
        QCOMPARE(client.status(), QString("degraded"));
        QCOMPARE(primary(client.palettes()), QString("#fff97316"));
        service_.current = snapshot("green", "18");
        QVERIFY(service_.signalSnapshot(server_));
        QTRY_COMPARE(primary(client.palettes()), QString("#ff22c55e"));
    }

    void sameGenerationPublicationSupersedesDelayedSnapshot()
    {
        service_.current = snapshot("blue", "8", "updating", "dark");
        service_.holdGet = true;
        ColorClient client(bus_, nullptr);
        QTRY_COMPARE(service_.heldSnapshot.type(), QDBusMessage::ReplyMessage);
        service_.current = snapshot("orange", "8", "ready", "light");
        QVERIFY(service_.signalSnapshot(server_));
        QTRY_VERIFY(client.available());
        QCOMPARE(client.status(), QString("ready"));
        QCOMPARE(primary(client.palettes()), QString("#fff97316"));
        QVERIFY(server_.send(service_.heldSnapshot));
        QTest::qWait(50);
        QCOMPARE(client.status(), QString("ready"));
        QCOMPARE(primary(client.palettes()), QString("#fff97316"));
    }

    void rejectsMalformedAndRegressedSnapshots()
    {
        service_.current = snapshot("blue", "8");
        ColorClient client(bus_, nullptr);
        QTRY_VERIFY(client.available());
        const auto retained = client.palettes();
        service_.current = snapshot("red", "7");
        QVERIFY(service_.signalSnapshot(server_));
        QTest::qWait(50);
        QCOMPARE(client.palettes(), retained);
        service_.current = snapshot("green", "9");
        QVERIFY(service_.signalSnapshot(server_));
        QTRY_COMPARE(primary(client.palettes()), QString("#ff22c55e"));
        auto malformed = QJsonDocument::fromJson(service_.current.toUtf8()).object();
        auto pair = malformed["palettes"].toObject();
        auto dark = pair["dark"].toObject();
        dark["primary"] = QJsonObject {{"rgb", "#123456"}, {"opacity", 0.5}};
        pair["dark"] = dark;
        malformed["palettes"] = pair;
        service_.current = encoded(malformed);
        QVERIFY(service_.signalSnapshot(server_));
        QTRY_VERIFY(!client.available());
        QCOMPARE(primary(client.palettes()), QString("#ff22c55e"));
    }

    void earlyPreviewIsLocalAndCannotPublishGlobally()
    {
        service_.earlyPreview = true;
        ColorClient client(bus_, nullptr);
        QTRY_VERIFY(client.available());
        establishSignalOwner(client);
        const auto saved = client.palettes();
        client.requestPreview(colorConfigToObject(ColorConfig {}).toVariantMap());
        QTRY_VERIFY(!client.previewBusy());
        QVERIFY(client.previewResult().value("valid").toBool());
        QCOMPARE(primary(client.previewResult().value("palettes").toMap()), QString("#ffa855f7"));
        QCOMPARE(client.palettes(), saved);
        QCOMPARE(service_.requested.size(), 1);
        client.cancelPreview();
        QVERIFY(client.previewResult().isEmpty());
        QCOMPARE(client.palettes(), saved);
    }

    void initialAvailabilityCanStartPreviewSynchronously_data()
    {
        QTest::addColumn<bool>("cancel");
        QTest::newRow("complete") << false;
        QTest::newRow("cancel-before-request-id") << true;
    }

    void initialAvailabilityCanStartPreviewSynchronously()
    {
        QFETCH(bool, cancel);
        service_.holdGet = true;
        service_.earlyPreview = !cancel;
        service_.holdPreview = cancel;
        ColorClient client(bus_, nullptr);
        bool requested = false;
        connect(&client, &ColorClient::changed, &client, [&] {
            if (!client.available() || requested)
                return;
            requested = true;
            client.requestPreview(colorConfigToObject(ColorConfig {}).toVariantMap());
        });
        QTRY_COMPARE(service_.heldSnapshot.type(), QDBusMessage::ReplyMessage);
        // Initial availability arrives with a real unique sender, before any
        // preview is requested by its synchronous notification consumer.
        QVERIFY(service_.signalSnapshot(server_));
        QTRY_COMPARE(service_.requested.size(), 1);
        QVERIFY(requested);
        if (cancel) {
            QTRY_COMPARE(service_.heldPreview.type(), QDBusMessage::ReplyMessage);
            client.cancelPreview();
            QVERIFY(server_.send(service_.heldPreview));
            QTRY_VERIFY_WITH_TIMEOUT(service_.canceled.contains(service_.heldPreviewId), 1000);
            QVERIFY(client.previewResult().isEmpty());
        } else {
            QTRY_VERIFY_WITH_TIMEOUT(!client.previewBusy(), 1000);
            QVERIFY(client.previewResult().value("valid").toBool());
            QCOMPARE(primary(client.previewResult().value("palettes").toMap()), QString("#ffa855f7"));
        }
        QVERIFY(!client.previewBusy());
        QCOMPARE(primary(client.palettes()), QString("#ff91a4ff"));
        QVERIFY(server_.send(service_.heldSnapshot));
        QTest::qWait(50);
        QCOMPARE(service_.requested.size(), 1);
        QVERIFY(!client.previewBusy());
    }

    void cancellationBeforeRequestIdRetiresLateReply()
    {
        ColorClient client(bus_, nullptr);
        QTRY_VERIFY(client.available());
        establishSignalOwner(client);
        service_.holdPreview = true;
        client.requestPreview(colorConfigToObject(ColorConfig {}).toVariantMap());
        QTRY_COMPARE(service_.heldPreview.type(), QDBusMessage::ReplyMessage);
        QVERIFY(client.previewBusy());
        client.cancelPreview();
        QVERIFY(!client.previewBusy());
        QVERIFY(server_.send(service_.heldPreview));
        QTRY_VERIFY(service_.canceled.contains(service_.heldPreviewId));
        QVERIFY(service_.signalPreview(server_, service_.heldPreviewOwner, service_.heldPreviewId, service_.preview));
        QTest::qWait(50);
        QVERIFY(client.previewResult().isEmpty());
        QCOMPARE(primary(client.palettes()), QString("#ff91a4ff"));
    }

    void newestPreviewWinsAndOldResultCannotReplaceIt()
    {
        ColorClient client(bus_, nullptr);
        QTRY_VERIFY(client.available());
        establishSignalOwner(client);
        service_.holdPreview = true;
        client.requestPreview(colorConfigToObject(ColorConfig {}).toVariantMap());
        QTRY_COMPARE(service_.heldPreview.type(), QDBusMessage::ReplyMessage);
        const auto oldReply = service_.heldPreview;
        const auto oldId = service_.heldPreviewId;
        const auto oldOwner = service_.heldPreviewOwner;
        service_.earlyPreview = true;
        service_.preview = snapshot("orange");
        client.requestPreview(colorConfigToObject(ColorConfig {}).toVariantMap());
        QTRY_VERIFY(!client.previewBusy());
        QCOMPARE(primary(client.previewResult().value("palettes").toMap()), QString("#fff97316"));
        QVERIFY(server_.send(oldReply));
        QVERIFY(service_.signalPreview(server_, oldOwner, oldId, snapshot("purple")));
        QTRY_VERIFY(service_.canceled.contains(oldId));
        QCOMPARE(primary(client.previewResult().value("palettes").toMap()), QString("#fff97316"));
        QCOMPARE(primary(client.palettes()), QString("#ff91a4ff"));
    }

    void ownerLossCancelsPreviewAndDoesNotReplacePalette()
    {
        ColorClient client(bus_, nullptr);
        QTRY_VERIFY(client.available());
        establishSignalOwner(client);
        client.requestPreview(colorConfigToObject(ColorConfig {}).toVariantMap());
        QTRY_VERIFY(!service_.lastPreviewId.isEmpty());
        QVERIFY(client.previewBusy());
        QVERIFY(server_.unregisterService(name));
        QTRY_VERIFY(!client.available());
        QVERIFY(!client.previewBusy());
        QVERIFY(client.previewResult().isEmpty());
        QCOMPARE(primary(client.palettes()), QString("#ff91a4ff"));
    }

    void invalidAndRejectedPreviewRemainRepairable()
    {
        ColorClient client(bus_, nullptr);
        QTRY_VERIFY(client.available());
        establishSignalOwner(client);
        client.requestPreview({{"source", "unsupported"}});
        QVERIFY(!client.previewBusy());
        QVERIFY(!client.previewResult().value("valid").toBool());
        QVERIFY(service_.requested.isEmpty());
        service_.rejectPreview = true;
        client.requestPreview(colorConfigToObject(ColorConfig {}).toVariantMap());
        QTRY_VERIFY(!client.previewBusy());
        QVERIFY(!client.previewResult().value("valid").toBool());
        QVERIFY(!client.previewResult().value("error").toString().isEmpty());
        service_.rejectPreview = false;
        service_.earlyPreview = true;
        client.requestPreview(colorConfigToObject(ColorConfig {}).toVariantMap());
        QTRY_VERIFY(!client.previewBusy());
        QVERIFY(client.previewResult().value("valid").toBool());
        client.retry();
        QTRY_COMPARE(service_.retryCount, 1);
        QCOMPARE(primary(client.palettes()), QString("#ff91a4ff"));
    }

private:
    void establishSignalOwner(ColorClient &client)
    {
        // Qt optimizes same-process method replies and omits their sender,
        // even with separate bus connections. Signals travel through the bus
        // and retain the real unique owner, as cross-process replies do.
        QSignalSpy changed(&client, &ColorClient::changed);
        QVERIFY(service_.signalSnapshot(server_));
        QTRY_VERIFY(!changed.isEmpty());
        QVERIFY(client.available());
    }
};

QTEST_GUILESS_MAIN(ColorClientTest)
#include "color_client_test.moc"
