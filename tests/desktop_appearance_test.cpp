#include "config/appearance_mode.h"
#include "configd/config_service.h"
#include "configd/desktop_appearance_observer.h"

#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusMetaType>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>

using PortalSettings = QMap<QString, QVariantMap>;
Q_DECLARE_METATYPE(PortalSettings)

namespace {
const QString portalName = QStringLiteral("org.freedesktop.portal.Desktop");
const QString portalPath = QStringLiteral("/org/freedesktop/portal/desktop");
const QString appearanceGroup = QStringLiteral("org.freedesktop.appearance");
const QString appearanceKey = QStringLiteral("color-scheme");

class FakePortal final : public QObject, protected QDBusContext {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Settings")
public:
  QVariant value = uint(2);
  int reads = 0;
  bool hold = false;
  QDBusMessage held;
  void publish(const QVariant &next) {
    value = next;
    emit SettingChanged(appearanceGroup, appearanceKey, QDBusVariant(value));
  }
public slots:
  QDBusVariant ReadOne(const QString &group, const QString &key) {
    ++reads;
    if (group != appearanceGroup || key != appearanceKey)
      return {};
    if (hold && calledFromDBus()) {
      setDelayedReply(true);
      held = message();
    }
    return QDBusVariant(value);
  }
  PortalSettings ReadAll(const QStringList &) {
    return {{appearanceGroup, {{appearanceKey, value}}}};
  }
signals:
  void SettingChanged(const QString &group, const QString &key,
                      const QDBusVariant &value);
};

class DesktopAppearanceTest final : public QObject {
  Q_OBJECT
private slots:
  void initTestCase() {
    qDBusRegisterMetaType<PortalSettings>();
    QVERIFY(bus_.isConnected());
    const auto names = bus_.interface()->activatableServiceNames();
    QVERIFY(names.isValid());
    QCOMPARE(names.value(),
             QStringList{QStringLiteral("org.freedesktop.DBus")});
    client_ = QDBusConnection::connectToBus(
        QDBusConnection::SessionBus,
        QStringLiteral("desktop-appearance-client"));
    QVERIFY(client_.isConnected());
    QVERIFY(bus_.registerObject(portalPath, &portal_,
                                QDBusConnection::ExportAllSlots |
                                    QDBusConnection::ExportAllSignals));
  }
  void init() {
    portal_.value = uint(2);
    portal_.reads = 0;
    portal_.hold = false;
    portal_.held = {};
    QVERIFY(bus_.registerService(portalName));
  }
  void cleanup() {
    bus_.unregisterService(portalName);
    QTest::qWait(10);
  }
  void cleanupTestCase() {
    bus_.unregisterObject(portalPath);
    QDBusConnection::disconnectFromBus(
        QStringLiteral("desktop-appearance-client"));
  }
  void resolverPrecedence() {
    const QStringList modes{QString(), QStringLiteral("light"),
                            QStringLiteral("dark")};
    for (const auto &desktop : modes) {
      for (const auto &scheduled :
           modes + QStringList{QStringLiteral("unavailable"),
                               QStringLiteral("system")}) {
        for (const auto &source :
             {QStringLiteral("desktop"), QStringLiteral("schedule"),
              QStringLiteral("night-light")}) {
          QCOMPARE(HyprShelld::resolveAppearanceMode("light", source, scheduled,
                                                     desktop),
                   QStringLiteral("light"));
          QCOMPARE(HyprShelld::resolveAppearanceMode("dark", source, scheduled,
                                                     desktop),
                   QStringLiteral("dark"));
          const auto expected = source != "desktop" && (scheduled == "light" ||
                                                        scheduled == "dark")
                                    ? scheduled
                                : desktop == "light" ? QStringLiteral("light")
                                                     : QStringLiteral("dark");
          QCOMPARE(HyprShelld::resolveAppearanceMode("automatic", source,
                                                     scheduled, desktop),
                   expected);
        }
      }
    }
  }
  void onlyHyprlandUsesThePortal() {
    using Observer = HyprShelld::DesktopAppearanceObserver;
    QCOMPARE(Observer::sourceForDesktop("Hyprland"), Observer::Source::Portal);
    QCOMPARE(Observer::sourceForDesktop("hyprland"), Observer::Source::Portal);
    for (const auto &desktop :
         {QString(), QStringLiteral("KDE"), QStringLiteral("GNOME"),
          QStringLiteral("Hyprland:KDE"), QStringLiteral("KDE:Hyprland")})
      QCOMPARE(Observer::sourceForDesktop(desktop), Observer::Source::Unknown);
    Observer ignored(client_, Observer::sourceForDesktop("KDE"));
    ignored.start();
    QTest::qWait(30);
    QCOMPARE(portal_.reads, 0);
    QCOMPARE(ignored.mode(), QString());
  }
  void followsPortalThatStartsAfterTheObserver() {
    using Observer = HyprShelld::DesktopAppearanceObserver;
    QVERIFY(bus_.unregisterService(portalName));
    Observer observer(client_, Observer::sourceForDesktop("Hyprland"));
    observer.start();
    QTest::qWait(30);
    QCOMPARE(portal_.reads, 0);
    QCOMPARE(observer.mode(), QString());
    QVERIFY(bus_.registerService(portalName));
    QTRY_COMPARE(observer.mode(), QStringLiteral("light"));
    QCOMPARE(portal_.reads, 1);
  }
  void observesTypedChangesWithoutPolling() {
    HyprShelld::DesktopAppearanceObserver observer(
        client_, HyprShelld::DesktopAppearanceObserver::Source::Portal);
    QSignalSpy changes(&observer,
                       &HyprShelld::DesktopAppearanceObserver::modeChanged);
    observer.start();
    observer.start();
    QTRY_COMPARE(observer.mode(), QStringLiteral("light"));
    QCOMPARE(portal_.reads, 1);
    portal_.publish(uint(1));
    QTRY_COMPARE(observer.mode(), QStringLiteral("dark"));
    portal_.publish(QStringLiteral("2"));
    QTRY_COMPARE(observer.mode(), QString());
    portal_.publish(uint(2));
    QTRY_COMPARE(observer.mode(), QStringLiteral("light"));
    portal_.publish(uint(99));
    QTRY_COMPARE(observer.mode(), QString());
    QCOMPARE(changes.count(), 5);
    QTest::qWait(50);
    QCOMPARE(portal_.reads, 1);
  }
  void newerSignalWinsOverHeldInitialRead() {
    portal_.hold = true;
    HyprShelld::DesktopAppearanceObserver observer(
        client_, HyprShelld::DesktopAppearanceObserver::Source::Portal);
    observer.start();
    QTRY_COMPARE(portal_.reads, 1);
    portal_.publish(uint(1));
    QTRY_COMPARE(observer.mode(), QStringLiteral("dark"));
    QVERIFY(bus_.send(portal_.held.createReply(
        QVariantList{QVariant::fromValue(QDBusVariant(uint(2)))})));
    QTest::qWait(50);
    QCOMPARE(observer.mode(), QStringLiteral("dark"));
  }
  void ownerLossAndReappearanceRejectOldEvents() {
    HyprShelld::DesktopAppearanceObserver observer(
        client_, HyprShelld::DesktopAppearanceObserver::Source::Portal);
    observer.start();
    QTRY_COMPARE(observer.mode(), QStringLiteral("light"));
    QVERIFY(bus_.unregisterService(portalName));
    QTRY_COMPARE(observer.mode(), QString());
    portal_.publish(uint(1));
    QTest::qWait(30);
    QCOMPARE(observer.mode(), QString());
    QVERIFY(bus_.registerService(portalName));
    QTRY_COMPARE(observer.mode(), QStringLiteral("dark"));
    QCOMPARE(portal_.reads, 2);
  }
  void hungReadTerminatesAndLaterSignalRecovers() {
    portal_.hold = true;
    HyprShelld::DesktopAppearanceObserver observer(
        client_, HyprShelld::DesktopAppearanceObserver::Source::Portal);
    observer.start();
    QTRY_COMPARE(portal_.reads, 1);
    QTest::qWait(2200);
    QCOMPARE(observer.mode(), QString());
    QCOMPARE(portal_.reads, 1);
    portal_.publish(uint(2));
    QTRY_COMPARE(observer.mode(), QStringLiteral("light"));
  }
  void sharedModeNeverPersistsDesktopChanges() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const HyprShelld::ConfigPaths paths{directory.filePath("settings.json"),
                                        directory.filePath("recovery.json")};
    HyprShelld::ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY(loaded.success);
    HyprShelld::DesktopAppearanceObserver observer(
        client_, HyprShelld::DesktopAppearanceObserver::Source::Portal);
    HyprShelld::ConfigService service(std::move(store), loaded, bus_);
    service.attachDesktopAppearance(&observer);
    QCOMPARE(service.effectiveAppearanceMode(), QStringLiteral("dark"));
    service.SetAppearanceMode(QStringLiteral("automatic"));
    QTRY_COMPARE(service.effectiveAppearanceMode(), QStringLiteral("light"));
    const auto revision = service.revision();
    QFile file(paths.activeFile);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto saved = file.readAll();
    file.close();
    portal_.publish(uint(1));
    QTRY_COMPARE(service.effectiveAppearanceMode(), QStringLiteral("dark"));
    QCOMPARE(service.revision(), revision);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), saved);
    file.close();
    // An explicit mode remains authoritative over external preference changes.
    service.SetAppearanceMode(QStringLiteral("light"));
    QCOMPARE(service.effectiveAppearanceMode(), QStringLiteral("light"));
    portal_.publish(uint(0));
    QTest::qWait(30);
    QCOMPARE(service.effectiveAppearanceMode(), QStringLiteral("light"));
    // Existing fixed-time evaluator remains the sole scheduling owner.
    const auto now = QTime::currentTime();
    const uint minute = uint(now.hour() * 60 + now.minute());
    service.SetAppearanceAutomation("schedule", "time", (minute + 10) % 1440,
                                    (minute + 1439) % 1440, "manual", false, 0,
                                    0);
    service.SetAppearanceMode(QStringLiteral("automatic"));
    QCOMPARE(service.scheduledAppearanceMode(), QStringLiteral("light"));
    QCOMPARE(service.effectiveAppearanceMode(), QStringLiteral("light"));
    service.SetAppearanceAutomation("schedule", "location", 1080, 360, "manual",
                                    false, 0, 0);
    QCOMPARE(service.scheduledAppearanceMode(), QStringLiteral("unavailable"));
    QCOMPARE(service.effectiveAppearanceMode(), QStringLiteral("dark"));
    portal_.publish(uint(2));
    QTRY_COMPARE(service.effectiveAppearanceMode(), QStringLiteral("light"));
    QCOMPARE(service.nightLightEnabled(), false);
  }
  void desktopPreferenceIsIndependentOfQtHints_data() {
    QTest::addColumn<QString>("theme");
    QTest::addColumn<uint>("preference");
    QTest::addColumn<QString>("qtHint");
    QTest::newRow("generic-hint-unknown")
        << QStringLiteral("generic") << uint(2) << QString();
    QTest::newRow("qt6ct-hint-unknown")
        << QStringLiteral("qt6ct") << uint(2) << QString();
    QTest::newRow("portal-light") << QStringLiteral("xdgdesktopportal")
                                  << uint(2) << QStringLiteral("light");
    QTest::newRow("portal-dark") << QStringLiteral("xdgdesktopportal")
                                 << uint(1) << QStringLiteral("dark");
    QTest::newRow("portal-unknown")
        << QStringLiteral("xdgdesktopportal") << uint(0) << QString();
  }
  void desktopPreferenceIsIndependentOfQtHints() {
    QFETCH(QString, theme);
    QFETCH(uint, preference);
    QFETCH(QString, qtHint);
    if (theme == "qt6ct" &&
        !QFile::exists(
            QStringLiteral("/usr/lib/qt6/plugins/platformthemes/libqt6ct.so")))
      QSKIP("Optional qt6ct platform theme is not installed");
    portal_.value = preference;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("XDG_CONFIG_HOME", directory.filePath("config"));
    environment.insert("XDG_DATA_HOME", directory.filePath("data"));
    environment.insert("XDG_CACHE_HOME", directory.filePath("cache"));
    environment.insert("XDG_RUNTIME_DIR", directory.path());
    environment.insert("XDG_CURRENT_DESKTOP", "Hyprland");
    environment.insert("QT_QPA_PLATFORM", "offscreen");
    environment.insert("QT_QPA_OFFSCREEN_NO_GLX", "1");
    environment.insert("QT_QPA_PLATFORMTHEME", theme);
    environment.remove("QT_FATAL_WARNINGS");
    environment.remove("DISPLAY");
    environment.remove("WAYLAND_DISPLAY");
    environment.insert("DBUS_SYSTEM_BUS_ADDRESS",
                       environment.value("DBUS_SESSION_BUS_ADDRESS"));
    QProcess sample;
    sample.setProcessEnvironment(environment);
    sample.start(QCoreApplication::applicationFilePath(), {"--qt-sample"});
    QVERIFY(sample.waitForStarted(2000));
    QTRY_COMPARE_WITH_TIMEOUT(sample.state(), QProcess::NotRunning, 5000);
    QCOMPARE(sample.exitCode(), 0);
    QCOMPARE(QString::fromUtf8(sample.readAllStandardOutput()).trimmed(),
             qtHint);
    using Observer = HyprShelld::DesktopAppearanceObserver;
    Observer observer(client_, Observer::sourceForDesktop("Hyprland"));
    const auto previousReads = portal_.reads;
    observer.start();
    QTRY_COMPARE(portal_.reads, previousReads + 1);
    if (preference == 2)
      QTRY_COMPARE(observer.mode(), QStringLiteral("light"));
    else if (preference == 1)
      QTRY_COMPARE(observer.mode(), QStringLiteral("dark"));
    else
      QCOMPARE(observer.mode(), QString());
  }

private:
  QDBusConnection bus_ = QDBusConnection::sessionBus();
  QDBusConnection client_{QStringLiteral("not-connected")};
  FakePortal portal_;
};
} // namespace

int main(int argc, char **argv) {
  if (argc == 2 && QByteArray(argv[1]) == "--qt-sample") {
    QGuiApplication application(argc, argv);
    const auto mode = application.styleHints()->colorScheme();
    std::fputs(mode == Qt::ColorScheme::Light  ? "light\n"
               : mode == Qt::ColorScheme::Dark ? "dark\n"
                                               : "\n",
               stdout);
    return 0;
  }
  QCoreApplication application(argc, argv);
  DesktopAppearanceTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "desktop_appearance_test.moc"
