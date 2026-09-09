#include "config/color_config.h"
#include "config/wallpaper_config.h"

#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QJsonDocument>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace HyprShelld;

namespace {
const QString colorName = QStringLiteral("org.hyprshelld.Color1");
const QString colorPath = QStringLiteral("/org/hyprshelld/Color1");
const QString configName = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");

class ConfigFixture final : public QDBusVirtualObject {
public:
    ColorConfig colors;
    QString mode = QStringLiteral("dark");
    bool hold = false;
    QDBusMessage held;
    int reads = 0;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override {
        if (message.interface() != "org.freedesktop.DBus.Properties" || message.member() != "GetAll") return false;
        ++reads;
        const QVariantMap properties{{"ColorsJson", colorConfigToJson(colors)},
            {"WallpaperJson", wallpaperConfigToJson({})},
            {"Revision", QVariant::fromValue(qulonglong(7))}, {"EffectiveAppearanceMode", mode}};
        const auto reply = message.createReply(QVariantList{properties});
        if (hold) { hold = false; message.setDelayedReply(true); held = reply; }
        else bus.send(reply);
        return true;
    }
    void changed(const QDBusConnection &bus) const {
        auto message = QDBusMessage::createSignal(configPath, "org.freedesktop.DBus.Properties", "PropertiesChanged");
        message.setArguments({configName, QVariantMap{{"EffectiveAppearanceMode", mode}}, QStringList{}});
        bus.send(message);
    }
};
}

class PreviewReceiver final : public QObject {
    Q_OBJECT
public slots:
    void receive(const QString &id, const QString &snapshot) { emit received(id, snapshot); }
signals:
    void received(const QString &id, const QString &snapshot);
};

class ColordDbusTest final : public QObject {
    Q_OBJECT
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusConnection other_ {QStringLiteral("colord-observer")};
    ConfigFixture config_;
    QProcess daemon_;
    QTemporaryDir directory_;

    QDBusMessage invoke(const QString &method, const QVariantList &arguments = {}, bool other = false) const {
        auto message = QDBusMessage::createMethodCall(colorName, colorPath, colorName, method);
        message.setArguments(arguments);
        return (other ? other_ : bus_).call(message, QDBus::Block, 2000);
    }
    QJsonObject snapshot() const {
        const QDBusReply<QString> reply = invoke("GetSnapshot");
        return QJsonDocument::fromJson(reply.value().toUtf8()).object();
    }

private slots:
    void initTestCase() {
        QVERIFY(directory_.isValid());
        QVERIFY(bus_.isConnected());
        QCOMPARE(bus_.interface()->activatableServiceNames().value(), QStringList{"org.freedesktop.DBus"});
        QVERIFY(bus_.registerVirtualObject(configPath, &config_));
        QVERIFY(bus_.registerService(configName));
        other_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "colord-observer");
        QVERIFY(other_.isConnected());
        auto environment = QProcessEnvironment::systemEnvironment();
        for (const auto &key : {"XDG_CONFIG_HOME", "XDG_STATE_HOME", "XDG_CACHE_HOME", "XDG_DATA_HOME"})
            environment.insert(key, directory_.path());
        environment.remove("WAYLAND_DISPLAY");
        environment.remove("DISPLAY");
        environment.remove("HYPRLAND_INSTANCE_SIGNATURE");
        daemon_.setProcessEnvironment(environment);
        daemon_.start(QStringLiteral(COLORD_EXECUTABLE), {});
        QVERIFY(daemon_.waitForStarted(2000));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(colorName).value());
        QTRY_COMPARE(snapshot().value("status").toString(), QString("ready"));
    }

    void actualAdaptorAndIndependentRuntime() {
        auto message = QDBusMessage::createMethodCall(colorName, colorPath, "org.freedesktop.DBus.Introspectable", "Introspect");
        const QDBusReply<QString> reply = bus_.call(message);
        QVERIFY(reply.isValid());
        QVERIFY(reply.value().contains("name=\"PreviewReady\""));
        QVERIFY(!reply.value().contains("name=\"previewFinished\""));
        QCOMPARE(snapshot().value("palettes").toObject(), Colors::pairToObject(Colors::defaults()));
        const auto names = bus_.interface()->registeredServiceNames().value();
        for (const auto &name : {"org.hyprshelld.Coordinator1", "org.hyprshelld.Wallpaper1", "org.hyprshelld.Compositor1", "org.freedesktop.systemd1"})
            QVERIFY(!names.contains(name));
        QCOMPARE(invoke("Preview", {"{}"}).type(), QDBusMessage::ErrorMessage);
    }

    void previewIsRequesterScopedAndNeverPublished() {
        PreviewReceiver owner, observer;
        QVERIFY(bus_.connect(colorName, colorPath, colorName, "PreviewReady", &owner, SLOT(receive(QString,QString))));
        QVERIFY(other_.connect(colorName, colorPath, colorName, "PreviewReady", &observer, SLOT(receive(QString,QString))));
        QSignalSpy received(&owner, &PreviewReceiver::received), leaked(&observer, &PreviewReceiver::received);
        const auto original = snapshot().value("palettes");
        ColorConfig draft; draft.source = "custom"; draft.custom.dark = "#123456";
        const QDBusReply<QString> reply = invoke("Preview", {colorConfigToJson(draft)});
        QVERIFY2(reply.isValid(), qPrintable(reply.error().message()));
        QVERIFY(!reply.value().isEmpty());
        QTRY_COMPARE(received.size(), 1);
        QCOMPARE(received[0][0].toString(), reply.value());
        QCOMPARE(QJsonDocument::fromJson(received[0][1].toString().toUtf8()).object().value("status").toString(), QString("ready"));
        QTest::qWait(50);
        QCOMPARE(leaked.size(), 0);
        QCOMPARE(snapshot().value("palettes"), original);
        const QDBusReply<bool> foreignCancel = invoke("Cancel", {reply.value()}, true);
        QVERIFY(foreignCancel.isValid());
        QVERIFY(!foreignCancel.value());
    }

    void sameRevisionModeRejectsAnOlderGetAll() {
        config_.hold = true;
        config_.mode = "light";
        config_.changed(bus_);
        QTRY_COMPARE(config_.held.type(), QDBusMessage::ReplyMessage);
        config_.mode = "dark";
        config_.colors.preset = "orange";
        config_.changed(bus_);
        QTRY_COMPARE(snapshot().value("palettes").toObject().value("dark").toObject().value("primary").toObject().value("rgb").toString(), QString("#f97316"));
        QVERIFY(bus_.send(config_.held));
        QTest::qWait(50);
        QCOMPARE(snapshot().value("mode").toString(), QString("dark"));
        QCOMPARE(snapshot().value("inputRevision").toString(), QString("7"));
        config_.mode = "light";
        config_.changed(bus_);
        QTRY_COMPARE(snapshot().value("mode").toString(), QString("light"));
    }

    void preferencesOwnerLossRetainsPairAndRecovers() {
        const auto pair = snapshot().value("palettes");
        QVERIFY(bus_.unregisterService(configName));
        QTRY_COMPARE(snapshot().value("status").toString(), QString("unavailable"));
        QCOMPARE(snapshot().value("palettes"), pair);
        QVERIFY(bus_.registerService(configName));
        QTRY_COMPARE(snapshot().value("status").toString(), QString("ready"));
        QCOMPARE(snapshot().value("palettes"), pair);
    }

    void cleanupTestCase() {
        daemon_.terminate();
        if (!daemon_.waitForFinished(2000)) { daemon_.kill(); daemon_.waitForFinished(2000); }
        QVERIFY2(!daemon_.readAllStandardError().contains("Cannot"), "Color1 failed to start on its private bus.");
        bus_.unregisterObject(configPath);
        bus_.unregisterService(configName);
        QDBusConnection::disconnectFromBus("colord-observer");
    }
};

QTEST_GUILESS_MAIN(ColordDbusTest)
#include "colord_dbus_test.moc"
