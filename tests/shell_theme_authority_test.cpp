#include "config_client.h"
#include "configd/config_service.h"

#include <QDBusVirtualObject>
#include <QGuiApplication>
#include <QMetaProperty>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTemporaryDir>
#include <QTest>

namespace {
const QString serviceName = QStringLiteral("org.hyprshelld.Config1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Config1");

class Snapshot final : public QDBusVirtualObject {
public:
  QVariantMap values;
  bool holdNext = false;
  QDBusMessage heldReply;
  QString introspect(const QString &) const override { return {}; }
  bool handleMessage(const QDBusMessage &message,
                     const QDBusConnection &connection) override {
    if (message.interface() == "org.freedesktop.DBus.Properties" &&
        message.member() == "GetAll") {
      if (holdNext) {
        holdNext = false;
        message.setDelayedReply(true);
        heldReply = message.createReply(QVariantList{values});
        return true;
      }
      connection.send(message.createReply(QVariantList{values}));
      return true;
    }
    return false;
  }
};

class ShellThemeAuthorityTest final : public QObject {
  Q_OBJECT
private slots:
  void productionThemeUsesSharedModeAndKeepsOnlyExplicitFallbacks() {
    auto bus = QDBusConnection::connectToBus(
        QDBusConnection::SessionBus, QStringLiteral("theme-authority-server"));
    QVERIFY(bus.isConnected());
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    HyprShelld::ConfigStore store({directory.filePath("settings.json"),
                                   directory.filePath("recovery.json")});
    const auto loaded = store.load();
    QVERIFY(loaded.success);
    HyprShelld::ConfigService service(std::move(store), loaded, bus);
    Snapshot snapshot;
    const auto *meta = service.metaObject();
    for (int index = meta->propertyOffset(); index < meta->propertyCount();
         ++index) {
      const auto property = meta->property(index);
      snapshot.values.insert(QString::fromLatin1(property.name()),
                             property.read(&service));
    }
    snapshot.values.insert("EffectiveAppearanceMode", QStringLiteral("light"));
    // Deliberately disagree with the local preference to prove central
    // precedence.
    QCOMPARE(snapshot.values.value("AppearanceMode").toString(),
             QStringLiteral("dark"));
    QVERIFY(bus.registerVirtualObject(objectPath, &snapshot));
    QVERIFY(bus.registerService(serviceName));
    struct Cleanup {
      QDBusConnection bus;
      ~Cleanup() {
        bus.unregisterService(serviceName);
        bus.unregisterObject(objectPath);
      }
    } cleanup{bus};
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral(HYPRSHELLD_TEST_QML_IMPORT_PATH));
    QQmlComponent component(&engine);
    component.setData(R"(
      import QtQuick
      import HyprShelld.UI
      import HyprShelld.Client
      Item {
        Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
        readonly property string mode: ShellTheme.effectiveMode
        readonly property string fallback: ShellTheme.fallbackMode
        readonly property bool available: ConfigClient.available
        readonly property bool supported: ConfigClient.effectiveAppearanceSupported
        function preview(mode) { ShellTheme.previewMode = mode; }
      })",
                      QUrl("file:///shell-theme-authority-test.qml"));
    QScopedPointer<QObject> view(component.create());
    QVERIFY2(view, qPrintable(component.errorString()));
    QTRY_VERIFY(view->property("available").toBool());
    QVERIFY(view->property("supported").toBool());
    QCOMPARE(view->property("mode").toString(), QStringLiteral("light"));
    QVERIFY(QMetaObject::invokeMethod(view.data(), "preview",
                                      Q_ARG(QVariant, QStringLiteral("dark"))));
    QCOMPARE(view->property("mode").toString(), QStringLiteral("dark"));
    QVERIFY(QMetaObject::invokeMethod(view.data(), "preview",
                                      Q_ARG(QVariant, QString())));
    QCOMPARE(view->property("mode").toString(), QStringLiteral("light"));
    QVERIFY(bus.unregisterService(serviceName));
    QTRY_VERIFY(!view->property("available").toBool());
    QCOMPARE(view->property("mode"), view->property("fallback"));
    QCOMPARE(view->property("mode").toString(), QStringLiteral("dark"));
    snapshot.values.insert("EffectiveAppearanceMode", QStringLiteral("dark"));
    snapshot.holdNext = true;
    QVERIFY(bus.registerService(serviceName));
    QTRY_COMPARE(snapshot.heldReply.type(), QDBusMessage::ReplyMessage);
    snapshot.values.insert("EffectiveAppearanceMode", QStringLiteral("light"));
    auto signal = QDBusMessage::createSignal(
        objectPath, QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"));
    signal.setArguments({serviceName,
                         QVariantMap{{QStringLiteral("EffectiveAppearanceMode"),
                                      QStringLiteral("light")}},
                         QStringList{}});
    QVERIFY(bus.send(signal));
    QTRY_VERIFY(view->property("available").toBool());
    QCOMPARE(view->property("mode").toString(), QStringLiteral("light"));
    QVERIFY(bus.send(snapshot.heldReply));
    QTest::qWait(50);
    QCOMPARE(view->property("mode").toString(), QStringLiteral("light"));
    QVERIFY(bus.unregisterService(serviceName));
    QTRY_VERIFY(!view->property("available").toBool());
    // An older Config1 snapshot remains usable but cannot claim shared mode.
    snapshot.values.remove(QStringLiteral("EffectiveAppearanceMode"));
    snapshot.values.insert(QStringLiteral("AppearanceMode"),
                           QStringLiteral("light"));
    snapshot.values.insert(QStringLiteral("Revision"), qulonglong(1));
    QVERIFY(bus.registerService(serviceName));
    QTRY_VERIFY(view->property("available").toBool());
    QVERIFY(!view->property("supported").toBool());
    QCOMPARE(view->property("mode").toString(), QStringLiteral("light"));
    QVERIFY(QMetaObject::invokeMethod(view.data(), "preview",
                                      Q_ARG(QVariant, QStringLiteral("dark"))));
    QCOMPARE(view->property("mode").toString(), QStringLiteral("dark"));
    QVERIFY(QMetaObject::invokeMethod(view.data(), "preview",
                                      Q_ARG(QVariant, QString())));
  }
};
} // namespace

int main(int argc, char **argv) {
  QTemporaryDir environment;
  if (!environment.isValid())
    return 1;
  qputenv("XDG_CONFIG_HOME", environment.filePath("config").toUtf8());
  qputenv("XDG_STATE_HOME", environment.filePath("state").toUtf8());
  qputenv("XDG_DATA_HOME", environment.filePath("data").toUtf8());
  qputenv("XDG_CACHE_HOME", environment.filePath("cache").toUtf8());
  qputenv("XDG_RUNTIME_DIR", environment.path().toUtf8());
  qputenv("DBUS_SYSTEM_BUS_ADDRESS", qgetenv("DBUS_SESSION_BUS_ADDRESS"));
  QGuiApplication application(argc, argv);
  ShellThemeAuthorityTest test;
  return QTest::qExec(&test, argc, argv);
}
#include "shell_theme_authority_test.moc"
