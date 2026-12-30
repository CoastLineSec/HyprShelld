#include "config/search_settings.h"
#include "config/time_preferences.h"
#include "config/lock_login_config.h"
#include "config/idle_lock_config.h"
#include "config/color_config.h"
#include "config/wallpaper_config.h"
#include "config1_interface.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QVariantMap>
#include <QXmlStreamReader>
#include <QtTest>

#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <utility>

namespace {

constexpr int expectedSnapshotVersion = 45;
const QString busName = QStringLiteral("org.hyprshelld.Config1");
const QString startupBusName = QStringLiteral("org.hyprshelld.Config1.Startup");
const QString objectPath = QStringLiteral("/org/hyprshelld/Config1");
const QString interfaceName = QStringLiteral("org.hyprshelld.Config1");
const QString propertiesInterface =
    QStringLiteral("org.freedesktop.DBus.Properties");

QString attribute(const QXmlStreamReader &xml, const char16_t *name) {
  return xml.attributes().value(QStringView(name)).toString();
}

QStringList describeInterface(QXmlStreamReader &xml, QString &error) {
  QStringList description;
  QString memberKind;
  QString memberName;
  bool insideTarget = false;

  while (!xml.atEnd()) {
    xml.readNext();

    if (xml.isStartElement()) {
      const auto element = xml.name();
      if (element == u"interface") {
        insideTarget = attribute(xml, u"name") == interfaceName;
        if (insideTarget) {
          description.append(QStringLiteral("interface=") + interfaceName);
        }
      } else if (insideTarget && element == u"property") {
        memberKind = QStringLiteral("property");
        memberName = attribute(xml, u"name");
        description.append(QStringLiteral("property=%1:%2:%3")
                               .arg(memberName, attribute(xml, u"type"),
                                    attribute(xml, u"access")));
      } else if (insideTarget &&
                 (element == u"method" || element == u"signal")) {
        memberKind = element.toString();
        memberName = attribute(xml, u"name");
        description.append(QStringLiteral("%1=%2").arg(memberKind, memberName));
      } else if (insideTarget && element == u"arg") {
        description.append(
            QStringLiteral("arg=%1:%2:%3:%4:%5")
                .arg(memberKind, memberName, attribute(xml, u"name"),
                     attribute(xml, u"type"), attribute(xml, u"direction")));
      } else if (insideTarget && element == u"annotation") {
        description.append(QStringLiteral("annotation=%1:%2:%3:%4")
                               .arg(memberKind, memberName,
                                    attribute(xml, u"name"),
                                    attribute(xml, u"value")));
      }
    } else if (xml.isEndElement()) {
      const auto element = xml.name();
      if (insideTarget && (element == u"property" || element == u"method" ||
                           element == u"signal")) {
        memberKind.clear();
        memberName.clear();
      } else if (element == u"interface" && insideTarget) {
        insideTarget = false;
      }
    }
  }

  if (xml.hasError()) {
    error = xml.errorString();
    return {};
  }

  description.sort();
  return description;
}

QStringList describeInterface(const QString &xmlText, QString &error) {
  QXmlStreamReader xml(xmlText);
  return describeInterface(xml, error);
}

QStringList describeInterfaceFile(const QString &path, QString &error) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    error = file.errorString();
    return {};
  }

  QXmlStreamReader xml(&file);
  return describeInterface(xml, error);
}

QByteArray readFile(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {};
  }
  return file.readAll();
}

bool writeFile(const QString &path, const QByteArray &data) {
  if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
    return false;
  }

  QFile file(path);
  return file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
         file.write(data) == data.size();
}

bool blockDirectory(const QString &path) {
  if (!QDir().rename(path, path + QStringLiteral(".held"))) {
    return false;
  }

  QFile blocker(path);
  return blocker.open(QIODevice::WriteOnly);
}

bool restoreDirectory(const QString &path) {
  return QFile::remove(path) &&
         QDir().rename(path + QStringLiteral(".held"), path);
}

HyprShelld::SearchFilesystemRoots
filesystemRootsFromVariant(const QVariant &value) {
  if (value.metaType() ==
      QMetaType::fromType<HyprShelld::SearchFilesystemRoots>()) {
    return value.value<HyprShelld::SearchFilesystemRoots>();
  }
  if (value.metaType() == QMetaType::fromType<QDBusArgument>()) {
    const auto argument = value.value<QDBusArgument>();
    if (argument.currentSignature() == QStringLiteral("a(sas)")) {
      return qdbus_cast<HyprShelld::SearchFilesystemRoots>(argument);
    }
  }
  return {};
}

} // namespace

class ConfigdDbusTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    qDBusRegisterMetaType<HyprShelld::SearchFilesystemRoot>();
    qDBusRegisterMetaType<HyprShelld::SearchFilesystemRoots>();
    executable_ = qEnvironmentVariable("HYPRSHELLD_CONFIGD_EXECUTABLE");
    contractPath_ = qEnvironmentVariable("HYPRSHELLD_CONFIG1_XML");
    QVERIFY(!executable_.isEmpty());
    QVERIFY(!contractPath_.isEmpty());
    QVERIFY2(bus_.isConnected(), qPrintable(bus_.lastError().message()));
    const auto names = bus_.interface()->activatableServiceNames();
    QVERIFY(names.isValid());
    QCOMPARE(names.value(), QStringList{QStringLiteral("org.freedesktop.DBus")});
  }

  void cleanup() {
    stopService();
    bus_.unregisterService(busName);
    bus_.unregisterService(startupBusName);
    resetSignalCapture();
  }

  void trayPreferencesAreAtomicAndRejectStaleEdits() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal(true));
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    const QStringList order{"Cloud Drive", "mail", "Mail"};
    const QStringList hidden{"mail"};
    QCOMPARE(proxy.trayVisibleLimit(), 0U);
    QCOMPARE(proxy.trayIconSpacing(), 8U);
    QCOMPARE(proxy.trayExpansion(), QStringLiteral("popup"));
    QCOMPARE(proxy.trayTint(), QStringLiteral("none"));
    QCOMPARE(proxy.trayTintStrength(), 70U);
    QVERIFY(proxy.trayOrder().isEmpty());
    QVERIFY(proxy.trayHidden().isEmpty());
    const auto initial = QJsonDocument::fromJson(readFile(activeFile_)).object();
    QCOMPARE(proxy.SetTrayAppearance(20, 0, "inline", "primary", 100).value(), 1ULL);
    QTRY_COMPARE(signalCount_, 1);
    QCOMPARE(lastChanged_, (QVariantMap{
        {"TrayVisibleLimit", 20U}, {"TrayIconSpacing", 0U}, {"TrayExpansion", "inline"},
        {"TrayTint", "primary"}, {"TrayTintStrength", 100U},
        {"TrayOrder", QStringList{}}, {"TrayHidden", QStringList{}}, {"Revision", 1ULL}
    }));
    QCOMPARE(QJsonDocument::fromJson(bytesSeenAtSignal_).object().value("tray").toObject()
                 .value("tintStrength").toInt(), 100);
    QCOMPARE(proxy.SetTrayOrganization(order, hidden, {}, {}).value(), 2ULL);
    QTRY_COMPARE(signalCount_, 2);
    QCOMPARE(lastChanged_.size(), 8);
    QCOMPARE(lastChanged_.value("TrayOrder").toStringList(), order);
    QCOMPARE(lastChanged_.value("TrayHidden").toStringList(), hidden);
    QCOMPARE(lastChanged_.value("TrayExpansion").toString(), QStringLiteral("inline"));
    QCOMPARE(proxy.SetTrayOrganization(order, hidden, order, hidden).value(), 2ULL);
    const auto persisted = readFile(activeFile_);
    QCOMPARE(persisted, bytesSeenAtSignal_);
    QCOMPARE(readFile(recoveryFile_), persisted);

    for (auto stale : {proxy.SetTrayOrganization({}, {}, {}, hidden),
                       proxy.SetTrayOrganization({}, {}, order, {})}) {
      stale.waitForFinished();
      QVERIFY(stale.isError());
      QCOMPARE(stale.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.TrayOrganizationChanged"));
    }
    for (auto invalid : {proxy.SetTrayOrganization({"a", "a"}, {}, order, hidden),
                         proxy.SetTrayOrganization({}, {" trailing "}, order, hidden),
                         proxy.SetTrayOrganization({}, {}, {""}, hidden)}) {
      invalid.waitForFinished();
      QVERIFY(invalid.isError());
      QCOMPARE(invalid.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidTrayOrganization"));
    }
    for (auto invalid : {proxy.SetTrayAppearance(21, 0, "inline", "primary", 100),
                         proxy.SetTrayAppearance(10, 21, "inline", "secondary", 100),
                         proxy.SetTrayAppearance(10, 0, "inline", "monochrome", 101),
                         proxy.SetTrayAppearance(10, 0, "other", "none", 100),
                         proxy.SetTrayAppearance(10, 0, "inline", "other", 100)}) {
      invalid.waitForFinished();
      QVERIFY(invalid.isError());
      QCOMPARE(invalid.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidTrayAppearance"));
    }
    QCOMPARE(signalCount_, 2);
    QCOMPARE(readFile(activeFile_), persisted);
    QCOMPARE(proxy.revision(), 2ULL);
    QCOMPARE(proxy.SetTrayAppearance(1, 20, "popup", "monochrome", 0).value(), 3ULL);
    QTRY_COMPARE(signalCount_, 3);
    QCOMPARE(proxy.trayOrder(), order);
    QCOMPARE(proxy.trayHidden(), hidden);
    QCOMPARE(proxy.SetTrayOrganization(order, {}, order, hidden).value(), 4ULL);
    QTRY_COMPARE(signalCount_, 4);
    stopService();
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QCOMPARE(proxy.trayOrder(), order);
    QVERIFY(proxy.trayHidden().isEmpty());
    QCOMPARE(proxy.trayTint(), QStringLiteral("monochrome"));
    QCOMPARE(proxy.ResetTrayPreferences().value(), 5ULL);
    QCOMPARE(proxy.ResetTrayPreferences().value(), 5ULL);
    auto expected = initial;
    expected.insert("revision", "5");
    QCOMPARE(QJsonDocument::fromJson(readFile(activeFile_)).object(), expected);
  }

  void dockPinSignalsKeepBothLegacyViewsInSync() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal(true));
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    const QString a = "first.desktop", b = "second.desktop", c = "third.desktop";
    QCOMPARE(proxy.maximumDockPins(), 64U);

    QCOMPARE(proxy.AddDockPin(a).value(), 1ULL);
    QTRY_COMPARE(signalCount_, 1);
    QCOMPARE(lastChanged_.value("DockPins").toStringList(), QStringList{a});
    QCOMPARE(lastChanged_.value("DockPinnedDesktopIds").toStringList(), QStringList{a});
    QCOMPARE(lastChanged_.value("DockPinnedDesktopId").toString(), a);

    QCOMPARE(proxy.AddDockPin(b).value(), 2ULL);
    QTRY_COMPARE(signalCount_, 2);
    QCOMPARE(lastChanged_.value("DockPinnedDesktopIds").toStringList(), (QStringList{a, b}));
    QVERIFY(!lastChanged_.contains("DockPinnedDesktopId"));

    QCOMPARE(proxy.AddDockPin(c).value(), 3ULL);
    QTRY_COMPARE(signalCount_, 3);
    QCOMPARE(lastChanged_.size(), 2);
    QCOMPARE(lastChanged_.value("DockPins").toStringList(), (QStringList{a, b, c}));
    QCOMPARE(lastChanged_.value("Revision").toULongLong(), 3ULL);
    QCOMPARE(proxy.MoveDockPinBefore(c, b).value(), 4ULL);
    QTRY_COMPARE(signalCount_, 4);
    QCOMPARE(lastChanged_.value("DockPins").toStringList(), (QStringList{a, c, b}));
    QCOMPARE(lastChanged_.value("DockPinnedDesktopIds").toStringList(), (QStringList{a, c}));
    QVERIFY(!lastChanged_.contains("DockPinnedDesktopId"));
    QCOMPARE(proxy.MoveDockPinBefore(c, a).value(), 5ULL);
    QTRY_COMPARE(signalCount_, 5);
    QCOMPARE(lastChanged_.value("DockPinnedDesktopId").toString(), c);
    QCOMPARE(proxy.dockPins(), (QStringList{c, a, b}));
    QCOMPARE(proxy.dockPinnedDesktopIds(), (QStringList{c, a}));
    QCOMPARE(proxy.dockPinnedDesktopId(), c);

    const QStringList beforeDrop{c, a, b};
    QVERIFY(proxy.dockPinDropSupported());
    QCOMPARE(proxy.MoveDockPinTo(b, c, beforeDrop).value(), 6ULL);
    QTRY_COMPARE(signalCount_, 6);
    QCOMPARE(lastChanged_.value("DockPins").toStringList(), (QStringList{b, c, a}));
    QCOMPARE(lastChanged_.value("DockPinnedDesktopIds").toStringList(), (QStringList{b, c}));
    QCOMPARE(lastChanged_.value("DockPinnedDesktopId").toString(), b);
    QCOMPARE(lastChanged_.value("Revision").toULongLong(), 6ULL);
  }

  void standaloneBarVisibilityPublishesItsLegacyProjectionAtomically() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal(true));
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.SetStandaloneBarVisibilityMode("dodge").value(), 1ULL);
    QTRY_COMPARE(signalCount_, 1);
    QCOMPARE(lastChanged_.value("StandaloneBarVisibilityMode").toString(), QStringLiteral("dodge"));
    QCOMPARE(lastChanged_.value("StandaloneBarAutoHide"), QVariant(true));
    QCOMPARE(lastChanged_.value("Revision").toULongLong(), 1ULL);
    QCOMPARE(QJsonDocument::fromJson(bytesSeenAtSignal_).object().value("standaloneBarVisibilityMode"), QJsonValue("dodge"));
    QCOMPARE(proxy.SetStandaloneBarAutoHide(true).value(), 2ULL);
    QTRY_COMPARE(signalCount_, 2);
    QCOMPARE(lastChanged_.value("StandaloneBarVisibilityMode").toString(), QStringLiteral("auto-hide"));
    QVERIFY(!lastChanged_.contains("StandaloneBarAutoHide"));
    QCOMPARE(proxy.SetStandaloneBarAutoHide(false).value(), 3ULL);
    QTRY_COMPARE(signalCount_, 3);
    QCOMPARE(lastChanged_.value("StandaloneBarVisibilityMode").toString(), QStringLiteral("always"));
    QCOMPARE(lastChanged_.value("StandaloneBarAutoHide"), QVariant(false));
    QCOMPARE(lastChanged_.value("Revision").toULongLong(), 3ULL);
  }

  void colorsAndRecentsHaveIndependentAtomicCasUpdates() {
    using namespace HyprShelld;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    // Appearance runtime discovery can finish after the public object appears.
    // This test counts durable color mutations, not unrevisioned runtime status.
    QVERIFY(connectPropertiesSignal(true));
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    const auto defaults = proxy.colorsJson();
    QCOMPARE(proxy.recentColorsJson(), QStringLiteral("[]"));
    ColorConfig colors;
    colors.source = QStringLiteral("wallpaper");
    colors.wallpaper = {QStringLiteral("connector"), QStringLiteral("DP-99"), {}, {}};
    colors.darkOverrides.insert(QStringLiteral("companion"), *Colors::parseHex(QStringLiteral("#f08231")));
    const auto json = colorConfigToJson(colors);
    auto saved = proxy.SetColors(json, 0);
    saved.waitForFinished();
    QVERIFY2(!saved.isError(), qPrintable(saved.error().message()));
    QCOMPARE(saved.value(), 1ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 1, 1000);
    QCOMPARE(lastChanged_.size(), 2);
    QCOMPARE(lastChanged_.value(QStringLiteral("ColorsJson")).toString(), json);
    QCOMPARE(QJsonDocument::fromJson(bytesSeenAtSignal_).object().value(QStringLiteral("colors")).toObject(), colorConfigToObject(colors));
    const auto before = readFile(activeFile_);
    auto noop = proxy.SetColors(json, 1);
    noop.waitForFinished();
    QVERIFY(!noop.isError());
    QCOMPARE(noop.value(), 1ULL);
    auto conflict = proxy.SetColors(json, 0);
    conflict.waitForFinished();
    QCOMPARE(conflict.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict"));
    auto resetConflict = proxy.ResetColors(0);
    resetConflict.waitForFinished();
    QVERIFY(resetConflict.isError());
    auto malformed = proxy.SetColors(QStringLiteral("{\"source\":\"custom\"}"), 1);
    malformed.waitForFinished();
    QCOMPARE(malformed.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidColors"));
    QCOMPARE(readFile(activeFile_), before);
    QCOMPARE(signalCount_, 1);
    const auto recent = QStringLiteral("{\"rgb\":\"#abc123\",\"opacity\":0.375}");
    auto recorded = proxy.RecordRecentColor(recent, 1);
    recorded.waitForFinished();
    QVERIFY2(!recorded.isError(), qPrintable(recorded.error().message()));
    QCOMPARE(recorded.value(), 2ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 2, 1000);
    QCOMPARE(lastChanged_.size(), 2);
    QVERIFY(lastChanged_.contains(QStringLiteral("RecentColorsJson")));
    QVERIFY(!lastChanged_.contains(QStringLiteral("ColorsJson")));
    QCOMPARE(proxy.colorsJson(), json);
    const auto recents = proxy.recentColorsJson();
    auto repeated = proxy.RecordRecentColor(recent, 2);
    repeated.waitForFinished();
    QCOMPARE(repeated.value(), 2ULL);
    auto staleRecent = proxy.RecordRecentColor(recent, 1);
    staleRecent.waitForFinished();
    QVERIFY(staleRecent.isError());
    auto reset = proxy.ResetColors(2);
    reset.waitForFinished();
    QVERIFY(!reset.isError());
    QCOMPARE(reset.value(), 3ULL);
    QCOMPARE(proxy.colorsJson(), defaults);
    QCOMPARE(proxy.recentColorsJson(), recents);
    stopService();
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QCOMPARE(proxy.recentColorsJson(), recents);
    QCOMPARE(proxy.colorsJson(), defaults);
  }

  void wallpaperSavesAtomicallyWithCompareAndSwap_data() {
    QTest::addColumn<bool>("legacy");
    QTest::addColumn<bool>("paired");
    QTest::addColumn<bool>("rotating");
    QTest::newRow("legacy-static") << true << false << false;
    QTest::newRow("static-with-retained-pair") << false << false << false;
    QTest::newRow("appearance-with-retained-single") << false << true << false;
    QTest::newRow("rotation-with-retained-images") << false << false << true;
  }

  void wallpaperSavesAtomicallyWithCompareAndSwap() {
    QFETCH(bool, legacy);
    QFETCH(bool, paired);
    QFETCH(bool, rotating);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    // Runtime appearance updates can arrive while a wallpaper save is in flight.
    QVERIFY(connectPropertiesSignal(true));
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    const auto initial = proxy.wallpaperJson();
    QVERIFY(!QJsonDocument::fromJson(initial.toUtf8()).object()
                 .value(QStringLiteral("enabled")).toBool());
    const auto assignment = [legacy, paired, rotating](const QString &path,
                                              const QString &fit) {
      return QJsonObject{
          {QStringLiteral("path"), path}, {QStringLiteral("fit"), fit},
          {QStringLiteral("mode"), rotating ? QStringLiteral("rotation") : paired ? QStringLiteral("appearance")
                                          : QStringLiteral("static")},
          {QStringLiteral("lightPath"), legacy ? QString{} : path + QStringLiteral(".day.png")},
          {QStringLiteral("darkPath"), legacy ? QString{} : path + QStringLiteral(".night.jpg")},
          {QStringLiteral("rotation"), HyprShelld::WallpaperSettings::rotationToObject(rotating
              ? HyprShelld::WallpaperAssignment::Rotation{QStringLiteral("/missing/album"),
                    QStringLiteral("daily"), 27, QStringLiteral("06:35"), true}
              : HyprShelld::WallpaperAssignment::Rotation{})}};
    };
    const auto defaultAssignment = assignment(QStringLiteral("/missing/雪, blue.png"),
                                               QStringLiteral("contain"));
    const auto outputAssignment = assignment(QStringLiteral("/offline/image.jpg"),
                                              QStringLiteral("tile"));
    const QJsonObject expected{
        {QStringLiteral("enabled"), true},
        {QStringLiteral("default"), defaultAssignment},
        {QStringLiteral("outputs"), QJsonObject{{QStringLiteral("DP-99"), outputAssignment}}},
        {QStringLiteral("folders"), QJsonArray{}},
        {QStringLiteral("transition"), QJsonObject{
            {QStringLiteral("effect"), legacy ? QStringLiteral("crossfade") : QStringLiteral("wipe")},
            {QStringLiteral("durationMs"), legacy ? 500 : 1375},
            {QStringLiteral("direction"), legacy ? QStringLiteral("left") : QStringLiteral("up")}}}};
    auto wire = expected;
    if (legacy) {
      wire.remove(QStringLiteral("folders"));
      wire.remove(QStringLiteral("transition"));
      const auto oldAssignment = [](QJsonObject value) {
        value.remove(QStringLiteral("mode"));
        value.remove(QStringLiteral("lightPath"));
        value.remove(QStringLiteral("darkPath"));
        value.remove(QStringLiteral("rotation"));
        return value;
      };
      wire.insert(QStringLiteral("default"), oldAssignment(defaultAssignment));
      wire.insert(QStringLiteral("outputs"),
                  QJsonObject{{QStringLiteral("DP-99"), oldAssignment(outputAssignment)}});
    }
    const auto selected = QString::fromUtf8(QJsonDocument(wire).toJson(QJsonDocument::Compact));
    auto saved = proxy.SetWallpaper(selected, 0);
    saved.waitForFinished();
    QVERIFY2(!saved.isError(), qPrintable(saved.error().message()));
    QCOMPARE(saved.value(), 1ULL);
    const auto canonical = proxy.wallpaperJson();
    QCOMPARE(QJsonDocument::fromJson(canonical.toUtf8()).object(), expected);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 1, 1000);
    QCOMPARE(lastChanged_.size(), 2);
    QCOMPARE(lastChanged_.value(QStringLiteral("WallpaperJson")).toString(), canonical);
    QCOMPARE(lastChanged_.value(QStringLiteral("Revision")).toULongLong(), 1ULL);
    QCOMPARE(QJsonDocument::fromJson(bytesSeenAtSignal_).object()
                 .value(QStringLiteral("wallpaper")).toObject(),
             expected);
    const auto before = readFile(activeFile_);
    auto noOp = proxy.SetWallpaper(selected, 1);
    noOp.waitForFinished();
    QVERIFY(!noOp.isError());
    QCOMPARE(noOp.value(), 1ULL);
    auto stale = proxy.SetWallpaper(selected, 0);
    stale.waitForFinished();
    QVERIFY(stale.isError());
    QCOMPARE(stale.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict"));
    auto staleReset = proxy.ResetWallpaper(0);
    staleReset.waitForFinished();
    QVERIFY(staleReset.isError());
    QCOMPARE(staleReset.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict"));
    auto invalid = proxy.SetWallpaper(QStringLiteral("{\"enabled\":true}"), 1);
    invalid.waitForFinished();
    QVERIFY(invalid.isError());
    QCOMPARE(invalid.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidWallpaper"));
    if (paired) {
      auto incomplete = expected;
      auto image = defaultAssignment;
      image.insert(QStringLiteral("darkPath"), QString());
      incomplete.insert(QStringLiteral("default"), image);
      auto incompleteSave = proxy.SetWallpaper(
          QString::fromUtf8(QJsonDocument(incomplete).toJson(QJsonDocument::Compact)), 1);
      incompleteSave.waitForFinished();
      QVERIFY(incompleteSave.isError());
      QCOMPARE(incompleteSave.error().name(),
               QStringLiteral("org.hyprshelld.Config1.Error.InvalidWallpaper"));
    }
    QTest::qWait(30);
    QCOMPARE(signalCount_, 1);
    QCOMPARE(readFile(activeFile_), before);
    QCOMPARE(proxy.wallpaperJson(), canonical);
    stopService();
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    OrgHyprshelldConfig1Interface restarted(busName, objectPath, bus_);
    QCOMPARE(restarted.wallpaperJson(), canonical);
    QCOMPARE(restarted.revision(), 1ULL);
    auto reset = restarted.ResetWallpaper(1);
    reset.waitForFinished();
    QVERIFY2(!reset.isError(), qPrintable(reset.error().message()));
    QCOMPARE(reset.value(), 2ULL);
    QCOMPARE(restarted.wallpaperJson(), initial);
    QCOMPARE(restarted.barHeight(), 46U);
    QCOMPARE(restarted.searchDefaultSurfaceMode(), QStringLiteral("full-launcher"));
    const auto names = bus_.interface()->registeredServiceNames();
    QVERIFY(names.isValid());
    QVERIFY(!names.value().contains(QStringLiteral("org.hyprshelld.Coordinator1")));
    QVERIFY(!process_.readAll().contains("/missing/"));
  }

  void wallpaperPersistenceFailureRetainsSavedRevision() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    const auto original = proxy.wallpaperJson();
    QVERIFY(blockDirectory(QFileInfo(activeFile_).absolutePath()));
    auto failed = proxy.SetWallpaper(QStringLiteral(
        "{\"enabled\":true,\"default\":{\"path\":\"/missing/single.png\",\"fit\":\"cover\","
        "\"mode\":\"appearance\",\"lightPath\":\"/missing/day.png\",\"darkPath\":\"/missing/night.jpg\"},"
        "\"outputs\":{},\"folders\":[\"/missing/pictures\"]}"), 0);
    failed.waitForFinished();
    QVERIFY(failed.isError());
    QCOMPARE(failed.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QCOMPARE(proxy.revision(), 0ULL);
    QCOMPARE(proxy.wallpaperJson(), original);
    QCOMPARE(signalCount_, 0);
    QVERIFY(restoreDirectory(QFileInfo(activeFile_).absolutePath()));
  }

  void wallpaperFoldersPersistThroughOtherWritesRemovalAndReset() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    const auto initial = proxy.wallpaperJson();
    const auto asJson = [](const QJsonObject &object) {
      return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
    };
    auto selected = QJsonDocument::fromJson(initial.toUtf8()).object();
    const QJsonArray folders{QStringLiteral("/missing/雪, pictures"),
                             QStringLiteral("/missing/second")};
    selected.insert(QStringLiteral("folders"), folders);
    auto assignment = selected.value(QStringLiteral("default")).toObject();
    assignment.insert(QStringLiteral("path"), QStringLiteral("/missing/雪, pictures/keep.png"));
    selected.insert(QStringLiteral("default"), assignment);
    auto saved = proxy.SetWallpaper(asJson(selected), 0);
    saved.waitForFinished();
    QVERIFY2(!saved.isError(), qPrintable(saved.error().message()));
    QCOMPARE(saved.value(), 1ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 1, 1000);
    QCOMPARE(QJsonDocument::fromJson(bytesSeenAtSignal_).object()
                 .value(QStringLiteral("wallpaper")).toObject(), selected);
    QCOMPARE(QJsonDocument::fromJson(proxy.wallpaperJson().toUtf8()).object(), selected);
    auto unrelated = proxy.SetBarHeight(61);
    unrelated.waitForFinished();
    QVERIFY(!unrelated.isError());
    QCOMPARE(proxy.revision(), 2ULL);
    QCOMPARE(QJsonDocument::fromJson(proxy.wallpaperJson().toUtf8()).object(), selected);
    auto unchanged = proxy.SetWallpaper(asJson(selected), 2);
    unchanged.waitForFinished();
    QVERIFY(!unchanged.isError());
    QCOMPARE(unchanged.value(), 2ULL);
    auto stale = proxy.SetWallpaper(asJson(selected), 1);
    stale.waitForFinished();
    QVERIFY(stale.isError());
    QCOMPARE(stale.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict"));
    auto invalid = selected;
    invalid.insert(QStringLiteral("folders"), QJsonArray{folders.first(), folders.first()});
    const auto before = readFile(activeFile_);
    auto rejected = proxy.SetWallpaper(asJson(invalid), 2);
    rejected.waitForFinished();
    QVERIFY(rejected.isError());
    QCOMPARE(rejected.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidWallpaper"));
    QCOMPARE(readFile(activeFile_), before);
    stopService();
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    OrgHyprshelldConfig1Interface restarted(busName, objectPath, bus_);
    QCOMPARE(restarted.revision(), 2ULL);
    QCOMPARE(QJsonDocument::fromJson(restarted.wallpaperJson().toUtf8()).object(), selected);
    auto removed = selected;
    removed.insert(QStringLiteral("folders"), QJsonArray{});
    auto remove = restarted.SetWallpaper(asJson(removed), 2);
    remove.waitForFinished();
    QVERIFY(!remove.isError());
    QCOMPARE(remove.value(), 3ULL);
    QCOMPARE(QJsonDocument::fromJson(restarted.wallpaperJson().toUtf8()).object(), removed);
    QCOMPARE(removed.value(QStringLiteral("default")), selected.value(QStringLiteral("default")));
    auto reset = restarted.ResetWallpaper(3);
    reset.waitForFinished();
    QVERIFY(!reset.isError());
    QCOMPARE(reset.value(), 4ULL);
    QCOMPARE(restarted.wallpaperJson(), initial);
    QCOMPARE(restarted.barHeight(), 61U);
    QVERIFY(!process_.readAll().contains("/missing/"));
  }

  void duplicateOwnerLeavesSnapshotsUntouched_data() {
    QTest::addColumn<bool>("existingSnapshots");
    QTest::addColumn<QString>("ownerName");
    QTest::newRow("public-owner-fresh-storage") << false << busName;
    QTest::newRow("public-owner-damaged-storage") << true << busName;
    QTest::newRow("startup-owner-fresh-storage") << false << startupBusName;
    QTest::newRow("startup-owner-damaged-storage") << true << startupBusName;
  }

  void duplicateOwnerLeavesSnapshotsUntouched() {
    QFETCH(bool, existingSnapshots);
    QFETCH(QString, ownerName);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto active =
        directory.filePath(QStringLiteral("config/hyprshelld/settings.json"));
    const auto recovery = directory.filePath(
        QStringLiteral("state/hyprshelld/settings.last-good.json"));
    const auto activeBytes =
        QByteArrayLiteral("preserve damaged active snapshot");
    const auto recoveryBytes =
        QByteArrayLiteral("preserve damaged recovery snapshot");
    if (existingSnapshots) {
      QVERIFY(writeFile(active, activeBytes));
      QVERIFY(writeFile(recovery, recoveryBytes));
    }
    QVERIFY(bus_.registerService(ownerName));
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("DBUS_SYSTEM_BUS_ADDRESS"),
                       environment.value(QStringLiteral("DBUS_SESSION_BUS_ADDRESS")));
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"),
                       directory.filePath(QStringLiteral("config")));
    environment.insert(QStringLiteral("XDG_STATE_HOME"),
                       directory.filePath(QStringLiteral("state")));
    environment.insert(QStringLiteral("XDG_DATA_HOME"),
                       directory.filePath(QStringLiteral("data")));
    QProcess duplicate;
    duplicate.setProcessEnvironment(environment);
    duplicate.start(executable_, {});
    QVERIFY(duplicate.waitForStarted(3000));
    QVERIFY(duplicate.waitForFinished(5000));
    QCOMPARE(duplicate.exitStatus(), QProcess::NormalExit);
    QVERIFY(duplicate.exitCode() != 0);
    QCOMPARE(QFileInfo::exists(active), existingSnapshots);
    QCOMPARE(QFileInfo::exists(recovery), existingSnapshots);
    if (existingSnapshots) {
      QCOMPARE(readFile(active), activeBytes);
      QCOMPARE(readFile(recovery), recoveryBytes);
    }
  }

  void publishesThePublicNameOnlyAfterLoadingAndExporting() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("config/hyprshelld/settings.json"));
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    const auto filesystemPath = QFile::encodeName(path);
    QCOMPARE(::mkfifo(filesystemPath.constData(), 0600), 0);
    QVERIFY2(launchService(directory.path()), qPrintable(processError_));

    // Hold the snapshot read open until the well-known names have been checked.
    int writerFd = -1;
    QTRY_VERIFY_WITH_TIMEOUT(writerFd >= 0 || (writerFd = ::open(filesystemPath.constData(),
        O_WRONLY | O_NONBLOCK | O_CLOEXEC)) >= 0, 3000);
    QFile writer;
    QVERIFY(writer.open(writerFd, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle));
    const auto reserved = bus_.interface()->isServiceRegistered(startupBusName);
    QVERIFY(reserved.isValid());
    QVERIFY(reserved.value());
    const auto publicName = bus_.interface()->isServiceRegistered(busName);
    QVERIFY(publicName.isValid());
    QVERIFY(!publicName.value());

    const auto snapshot = QByteArrayLiteral("{\"formatVersion\":1,\"revision\":\"9\",\"barHeight\":32}\n");
    // The process keeps the open pipe, while migration sees a normal file.
    QVERIFY(QFile::remove(path));
    QVERIFY(writeFile(path, snapshot));
    QCOMPARE(writer.write(snapshot), snapshot.size());
    writer.close();
    const bool started = waitForService();
    QVERIFY2(started, qPrintable(processError_));

    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.barHeight(), 32U);
    for (const auto &child : {QStringLiteral("/Components"), QStringLiteral("/Login")}) {
      auto request = QDBusMessage::createMethodCall(busName, objectPath + child,
          QStringLiteral("org.freedesktop.DBus.Introspectable"), QStringLiteral("Introspect"));
      const auto reply = bus_.call(request, QDBus::Block, 1000);
      QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    }
  }

  void exportsContractAndMutatesConfiguration() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QVERIFY(proxy.isValid());
    QCOMPARE(proxy.barHeight(), 46U);
    QCOMPARE(proxy.shellBorderEnabled(), true);
    QCOMPARE(proxy.shellBorderWidth(), 1U);
    QCOMPARE(proxy.shellBorderRadius(), 19U);
    QCOMPARE(proxy.syncHyprlandWindowBorders(), true);
    QCOMPARE(proxy.shellInnerSpacing(), 8U);
    QCOMPARE(proxy.shellOuterSpacing(), 12U);
    QCOMPARE(proxy.syncHyprlandWindowSpacing(), true);
    QCOMPARE(proxy.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(proxy.appearanceAutomationSource(), QStringLiteral("desktop"));
    QCOMPARE(proxy.appearanceScheduleMode(), QStringLiteral("time"));
    QCOMPARE(proxy.appearanceDarkStartMinute(), 18U * 60U);
    QCOMPARE(proxy.appearanceLightStartMinute(), 6U * 60U);
    QCOMPARE(proxy.appearanceLocationSource(), QStringLiteral("manual"));
    QCOMPARE(proxy.appearanceHasLocation(), false);
    QCOMPARE(proxy.appearanceLatitude(), 0.0);
    QCOMPARE(proxy.appearanceLongitude(), 0.0);
    QCOMPARE(proxy.scheduledAppearanceMode(), QStringLiteral("system"));
    QCOMPARE(proxy.appearanceNextTransition(), QString());
    QCOMPARE(proxy.appearanceSunrise(), QString());
    QCOMPARE(proxy.appearanceSunset(), QString());
    QCOMPARE(proxy.appearanceAutomationStatus(), QStringLiteral("desktop"));
    QCOMPARE(proxy.nightLightEnabled(), false);
    QCOMPARE(proxy.nightLightAutomatic(), true);
    QCOMPARE(proxy.nightLightScheduleMode(), QStringLiteral("time"));
    QCOMPARE(proxy.nightLightDarkStartMinute(), 20U * 60U);
    QCOMPARE(proxy.nightLightLightStartMinute(), 6U * 60U);
    QCOMPARE(proxy.nightLightLocationSource(), QStringLiteral("manual"));
    QCOMPARE(proxy.nightLightHasLocation(), false);
    QCOMPARE(proxy.nightLightLatitude(), 0.0);
    QCOMPARE(proxy.nightLightLongitude(), 0.0);
    QCOMPARE(proxy.nightLightTemperature(), 4000U);
    QCOMPARE(proxy.nightLightDayTemperature(), 6500U);
    QCOMPARE(proxy.nightLightGradual(), true);
    QCOMPARE(proxy.launcherFavoriteDesktopIds(), QStringList());
    QCOMPARE(proxy.searchDefaultSurfaceMode(), QStringLiteral("full-launcher"));
    QCOMPARE(proxy.searchApplicationResultsEnabled(), true);
    QCOMPARE(proxy.searchWebResultsEnabled(), true);
    QCOMPARE(proxy.searchWebEngine(), QStringLiteral("duckduckgo"));
    QCOMPARE(proxy.searchFilesystemEnabled(), false);
    QCOMPARE(proxy.searchFilesystemRoots(),
             HyprShelld::SearchFilesystemRoots());
    QCOMPARE(proxy.searchFilesystemIncludeHidden(), false);
    QCOMPARE(proxy.searchFilesystemFollowSymlinks(), false);
    QCOMPARE(proxy.searchFilesystemIncludeNestedMounts(), false);
    QCOMPARE(proxy.searchFilesystemAllowRemoteFilesystems(), false);
    QCOMPARE(proxy.searchFilesystemSearchTextAndMarkupContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchDocumentContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchDocumentProperties(), false);
    QCOMPARE(proxy.searchFilesystemMaximumExtractedInputSizeMiB(), 5U);
    QCOMPARE(proxy.searchFilesystemShowMatchedExcerpts(), false);
    QCOMPARE(proxy.hyprsunsetAvailable(), true);
    QCOMPARE(proxy.nightLightRuntimeState(), QStringLiteral("disabled"));
    QCOMPARE(proxy.nightLightCurrentTemperature(), 0U);
    const auto nightLightNextTransition = QDateTime::fromString(
        proxy.nightLightNextTransition(), Qt::ISODateWithMs);
    QVERIFY(nightLightNextTransition.isValid());
    QVERIFY(nightLightNextTransition > QDateTime::currentDateTime());
    QVERIFY(QDateTime::fromString(proxy.nightLightSunrise(), Qt::ISODateWithMs)
                .isValid());
    QVERIFY(QDateTime::fromString(proxy.nightLightSunset(), Qt::ISODateWithMs)
                .isValid());
    QCOMPARE(proxy.nightLightStatus(), QStringLiteral("disabled"));
    QCOMPARE(proxy.revision(), 0ULL);
    QCOMPARE(proxy.recoveryState(), QStringLiteral("normal"));

    QDBusInterface introspection(
        busName, objectPath,
        QStringLiteral("org.freedesktop.DBus.Introspectable"), bus_);
    const QDBusReply<QString> liveXml =
        introspection.call(QStringLiteral("Introspect"));
    QVERIFY2(liveXml.isValid(), qPrintable(liveXml.error().message()));

    QString sourceError;
    QString liveError;
    const auto sourceDescription =
        describeInterfaceFile(contractPath_, sourceError);
    const auto liveDescription = describeInterface(liveXml.value(), liveError);
    QVERIFY2(sourceError.isEmpty(), qPrintable(sourceError));
    QVERIFY2(liveError.isEmpty(), qPrintable(liveError));
    QCOMPARE(liveDescription, sourceDescription);

    QVERIFY(connectPropertiesSignal());
    const auto originalBytes = readFile(activeFile_);
    QVERIFY(!originalBytes.isEmpty());

    for (const auto invalidHeight : {23U, 97U}) {
      auto invalid = proxy.SetBarHeight(invalidHeight);
      invalid.waitForFinished();
      QVERIFY(invalid.isError());
      QCOMPARE(invalid.error().name(),
               QStringLiteral("org.hyprshelld.Config1.Error.InvalidBarHeight"));
    }
    QTest::qWait(50);
    QCOMPARE(signalCount_, 0);
    QCOMPARE(proxy.barHeight(), 46U);
    QCOMPARE(proxy.revision(), 0ULL);
    QCOMPARE(readFile(activeFile_), originalBytes);

    auto changed = proxy.SetBarHeight(60);
    changed.waitForFinished();
    QVERIFY2(!changed.isError(), qPrintable(changed.error().message()));
    QCOMPARE(changed.value(), 1ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 1, 1000);
    QCOMPARE(lastChanged_.value(QStringLiteral("BarHeight")).toUInt(), 60U);
    QCOMPARE(lastChanged_.value(QStringLiteral("Revision")).toULongLong(),
             1ULL);
    QVERIFY(lastInvalidated_.isEmpty());
    QVERIFY(!bytesSeenAtSignal_.isEmpty());

    const auto persisted = QJsonDocument::fromJson(bytesSeenAtSignal_).object();
    QCOMPARE(persisted.size(), 55);
    QCOMPARE(persisted.value("applicationThemesEnabled"), QJsonValue(false));
    QCOMPARE(persisted.value(QStringLiteral("mapProvider")).toString(), QStringLiteral("ask"));
    QCOMPARE(persisted.value(QStringLiteral("preferredBluetoothAdapter")), QJsonValue(QString()));
    QCOMPARE(persisted.value(QStringLiteral("controlStyle")).toString(), QStringLiteral("simple"));
    QCOMPARE(persisted.value(QStringLiteral("timeFormatSharing")), QJsonValue(false));
    QCOMPARE(persisted.value(QStringLiteral("automaticTimeZone")), QJsonValue(false));
    QCOMPARE(persisted.value(QStringLiteral("standaloneBarVisibilityMode")), QJsonValue("always"));
    QCOMPARE(persisted.value(QStringLiteral("standaloneDockOutput")), QJsonValue(QString()));
    QCOMPARE(persisted.value(QStringLiteral("standaloneDockEdge")).toString(), QStringLiteral("bottom"));
    QCOMPARE(persisted.value(QStringLiteral("connectedFrameOutput")), QJsonValue(QString()));
    QCOMPARE(persisted.value(QStringLiteral("dockItemSpacing")), QJsonValue(13));
    QCOMPARE(persisted.value(QStringLiteral("dockIconSize")), QJsonValue(48));
    QCOMPARE(persisted.value(QStringLiteral("dockPinnedDesktopIds")), QJsonValue(QJsonArray{}));
    QCOMPARE(persisted.value(QStringLiteral("standaloneBarOutput")), QJsonValue(QString()));
    QCOMPARE(persisted.value(QStringLiteral("dockEnabled")), QJsonValue(false));
    QCOMPARE(persisted.value(QStringLiteral("notificationHistoryEnabled")), QJsonValue(false));
    QCOMPARE(persisted.value(QStringLiteral("batteryWarningsEnabled")), QJsonValue(true));
    QCOMPARE(persisted.value(QStringLiteral("hideLockScreenNotifications")), QJsonValue(true));
    QCOMPARE(persisted.value(QStringLiteral("connectedFrameEnabled")), QJsonValue(false));
    QCOMPARE(persisted.value(QStringLiteral("frameRailThickness")), QJsonValue(8));
    QCOMPARE(persisted.value(QStringLiteral("frameInnerRadius")), QJsonValue(19));
    QCOMPARE(persisted.value(QStringLiteral("formatVersion")).toInteger(), expectedSnapshotVersion);
    QCOMPARE(persisted.value(QStringLiteral("barHeight")).toInteger(), 60);
    QCOMPARE(persisted.value(QStringLiteral("shellBorderEnabled")).toBool(),
             true);
    QCOMPARE(persisted.value(QStringLiteral("shellBorderWidth")).toInteger(),
             1);
    QCOMPARE(persisted.value(QStringLiteral("shellBorderRadius")).toInteger(),
             19);
    QCOMPARE(
        persisted.value(QStringLiteral("syncHyprlandWindowBorders")).toBool(),
        true);
    QCOMPARE(persisted.value(QStringLiteral("shellInnerSpacing")).toInteger(),
             8);
    QCOMPARE(persisted.value(QStringLiteral("shellOuterSpacing")).toInteger(),
             12);
    QCOMPARE(
        persisted.value(QStringLiteral("syncHyprlandWindowSpacing")).toBool(),
        true);
    QCOMPARE(persisted.value(QStringLiteral("appearanceMode")).toString(),
             QStringLiteral("dark"));
    QCOMPARE(persisted.value(QStringLiteral("revision")).toString(),
             QStringLiteral("1"));
    QVERIFY(!persisted.contains(QStringLiteral("workspaceSwitcher")));
    QCOMPARE(persisted.value(QStringLiteral("appearanceAutomation"))
                 .toObject()
                 .value(QStringLiteral("source"))
                 .toString(),
             QStringLiteral("desktop"));
    QCOMPARE(persisted.value(QStringLiteral("nightLight"))
                 .toObject()
                 .value(QStringLiteral("nightTemperature"))
                 .toInteger(),
             4000);
    QCOMPARE(
        persisted.value(QStringLiteral("launcherFavoriteDesktopIds")).toArray(),
        QJsonArray());
    QCOMPARE(proxy.barHeight(), 60U);
    QCOMPARE(proxy.revision(), 1ULL);

    const auto changedBytes = readFile(activeFile_);
    const auto changedRecoveryBytes = readFile(recoveryFile_);
    const auto configDirectory = QFileInfo(activeFile_).absolutePath();
    const auto stateDirectory = QFileInfo(recoveryFile_).absolutePath();
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto idempotent = proxy.SetBarHeight(60);
    idempotent.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY2(!idempotent.isError(), qPrintable(idempotent.error().message()));
    QCOMPARE(idempotent.value(), 1ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 1);
    QCOMPARE(readFile(activeFile_), changedBytes);
    QCOMPARE(readFile(recoveryFile_), changedRecoveryBytes);

    auto reset = proxy.ResetBarHeight();
    reset.waitForFinished();
    QVERIFY2(!reset.isError(), qPrintable(reset.error().message()));
    QCOMPARE(reset.value(), 2ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 2, 1000);
    QCOMPARE(proxy.barHeight(), 46U);
    QCOMPARE(proxy.revision(), 2ULL);

    const auto resetBytes = readFile(activeFile_);
    const auto resetRecoveryBytes = readFile(recoveryFile_);
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto repeatedReset = proxy.ResetBarHeight();
    repeatedReset.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY2(!repeatedReset.isError(),
             qPrintable(repeatedReset.error().message()));
    QCOMPARE(repeatedReset.value(), 2ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 2);
    QCOMPARE(readFile(activeFile_), resetBytes);
    QCOMPARE(readFile(recoveryFile_), resetRecoveryBytes);
  }

  void mutatesSharedBorderAsOnePersistentTuple() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());

    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    const auto originalActive = readFile(activeFile_);
    const auto originalRecovery = readFile(recoveryFile_);

    for (const auto invalid : {
             std::pair{21U, 15U},
             std::pair{1U, 21U},
         }) {
      auto reply =
          proxy.SetSharedBorder(true, invalid.first, invalid.second, true);
      reply.waitForFinished();
      QVERIFY(reply.isError());
      QCOMPARE(
          reply.error().name(),
          QStringLiteral("org.hyprshelld.Config1.Error.InvalidSharedBorder"));
    }
    QTest::qWait(50);
    QCOMPARE(signalCount_, 0);
    QCOMPARE(proxy.revision(), 0ULL);
    QCOMPARE(readFile(activeFile_), originalActive);
    QCOMPARE(readFile(recoveryFile_), originalRecovery);

    auto changed = proxy.SetSharedBorder(false, 7U, 12U, false);
    changed.waitForFinished();
    QVERIFY2(!changed.isError(), qPrintable(changed.error().message()));
    QCOMPARE(changed.value(), 1ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 1, 1000);
    QCOMPARE(lastChanged_.size(), 5);
    QCOMPARE(lastChanged_.value(QStringLiteral("ShellBorderEnabled")).toBool(),
             false);
    QCOMPARE(lastChanged_.value(QStringLiteral("ShellBorderWidth")).toUInt(),
             7U);
    QCOMPARE(lastChanged_.value(QStringLiteral("ShellBorderRadius")).toUInt(),
             12U);
    QCOMPARE(lastChanged_.value(QStringLiteral("SyncHyprlandWindowBorders"))
                 .toBool(),
             false);
    QCOMPARE(lastChanged_.value(QStringLiteral("Revision")).toULongLong(),
             1ULL);
    QVERIFY(!lastChanged_.contains(QStringLiteral("BarHeight")));
    QVERIFY(lastInvalidated_.isEmpty());

    const auto persisted = QJsonDocument::fromJson(bytesSeenAtSignal_).object();
    QCOMPARE(persisted.value(QStringLiteral("formatVersion")).toInteger(), expectedSnapshotVersion);
    QCOMPARE(persisted.value(QStringLiteral("shellBorderEnabled")).toBool(),
             false);
    QCOMPARE(persisted.value(QStringLiteral("shellBorderWidth")).toInteger(),
             7);
    QCOMPARE(persisted.value(QStringLiteral("shellBorderRadius")).toInteger(),
             12);
    QCOMPARE(
        persisted.value(QStringLiteral("syncHyprlandWindowBorders")).toBool(),
        false);
    QCOMPARE(persisted.value(QStringLiteral("revision")).toString(),
             QStringLiteral("1"));
    QCOMPARE(proxy.shellBorderEnabled(), false);
    QCOMPARE(proxy.shellBorderWidth(), 7U);
    QCOMPARE(proxy.shellBorderRadius(), 12U);
    QCOMPARE(proxy.syncHyprlandWindowBorders(), false);

    const auto changedActive = readFile(activeFile_);
    const auto changedRecovery = readFile(recoveryFile_);
    const auto configDirectory = QFileInfo(activeFile_).absolutePath();
    const auto stateDirectory = QFileInfo(recoveryFile_).absolutePath();
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto idempotent = proxy.SetSharedBorder(false, 7U, 12U, false);
    idempotent.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY2(!idempotent.isError(), qPrintable(idempotent.error().message()));
    QCOMPARE(idempotent.value(), 1ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 1);
    QCOMPARE(readFile(activeFile_), changedActive);
    QCOMPARE(readFile(recoveryFile_), changedRecovery);

    auto reset = proxy.ResetSharedBorder();
    reset.waitForFinished();
    QVERIFY2(!reset.isError(), qPrintable(reset.error().message()));
    QCOMPARE(reset.value(), 2ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 2, 1000);
    QCOMPARE(proxy.shellBorderEnabled(), true);
    QCOMPARE(proxy.shellBorderWidth(), 1U);
    QCOMPARE(proxy.shellBorderRadius(), 19U);
    QCOMPARE(proxy.syncHyprlandWindowBorders(), true);
    QCOMPARE(proxy.revision(), 2ULL);

    const auto resetActive = readFile(activeFile_);
    const auto resetRecovery = readFile(recoveryFile_);
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto repeatedReset = proxy.ResetSharedBorder();
    repeatedReset.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY2(!repeatedReset.isError(),
             qPrintable(repeatedReset.error().message()));
    QCOMPARE(repeatedReset.value(), 2ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 2);
    QCOMPARE(readFile(activeFile_), resetActive);
    QCOMPARE(readFile(recoveryFile_), resetRecovery);
  }

  void mutatesSharedSpacingAsOnePersistentTuple() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());

    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.shellInnerSpacing(), 8U);
    QCOMPARE(proxy.shellOuterSpacing(), 12U);
    QCOMPARE(proxy.syncHyprlandWindowSpacing(), true);
    const auto originalActive = readFile(activeFile_);
    const auto originalRecovery = readFile(recoveryFile_);

    for (const auto invalid : {
             std::pair{33U, 12U},
             std::pair{8U, 33U},
         }) {
      auto reply = proxy.SetSharedSpacing(invalid.first, invalid.second, false);
      reply.waitForFinished();
      QVERIFY(reply.isError());
      QCOMPARE(
          reply.error().name(),
          QStringLiteral("org.hyprshelld.Config1.Error.InvalidSharedSpacing"));
    }
    QTest::qWait(50);
    QCOMPARE(signalCount_, 0);
    QCOMPARE(proxy.revision(), 0ULL);
    QCOMPARE(readFile(activeFile_), originalActive);
    QCOMPARE(readFile(recoveryFile_), originalRecovery);

    auto changed = proxy.SetSharedSpacing(0U, 32U, false);
    changed.waitForFinished();
    QVERIFY2(!changed.isError(), qPrintable(changed.error().message()));
    QCOMPARE(changed.value(), 1ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 1, 1000);
    QCOMPARE(lastChanged_.size(), 4);
    QCOMPARE(lastChanged_.value(QStringLiteral("ShellInnerSpacing")).toUInt(),
             0U);
    QCOMPARE(lastChanged_.value(QStringLiteral("ShellOuterSpacing")).toUInt(),
             32U);
    QCOMPARE(lastChanged_.value(QStringLiteral("SyncHyprlandWindowSpacing"))
                 .toBool(),
             false);
    QCOMPARE(lastChanged_.value(QStringLiteral("Revision")).toULongLong(),
             1ULL);
    QVERIFY(!lastChanged_.contains(QStringLiteral("BarHeight")));
    QVERIFY(!lastChanged_.contains(QStringLiteral("ShellBorderWidth")));
    QVERIFY(lastInvalidated_.isEmpty());

    const auto persisted = QJsonDocument::fromJson(bytesSeenAtSignal_).object();
    QCOMPARE(persisted.value(QStringLiteral("formatVersion")).toInteger(), expectedSnapshotVersion);
    QCOMPARE(persisted.value(QStringLiteral("shellInnerSpacing")).toInteger(),
             0);
    QCOMPARE(persisted.value(QStringLiteral("shellOuterSpacing")).toInteger(),
             32);
    QCOMPARE(
        persisted.value(QStringLiteral("syncHyprlandWindowSpacing")).toBool(),
        false);
    QCOMPARE(persisted.value(QStringLiteral("revision")).toString(),
             QStringLiteral("1"));
    QCOMPARE(proxy.shellInnerSpacing(), 0U);
    QCOMPARE(proxy.shellOuterSpacing(), 32U);
    QCOMPARE(proxy.syncHyprlandWindowSpacing(), false);

    const auto changedActive = readFile(activeFile_);
    const auto changedRecovery = readFile(recoveryFile_);
    const auto configDirectory = QFileInfo(activeFile_).absolutePath();
    const auto stateDirectory = QFileInfo(recoveryFile_).absolutePath();
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto idempotent = proxy.SetSharedSpacing(0U, 32U, false);
    idempotent.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY2(!idempotent.isError(), qPrintable(idempotent.error().message()));
    QCOMPARE(idempotent.value(), 1ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 1);
    QCOMPARE(readFile(activeFile_), changedActive);
    QCOMPARE(readFile(recoveryFile_), changedRecovery);

    auto reset = proxy.ResetSharedSpacing();
    reset.waitForFinished();
    QVERIFY2(!reset.isError(), qPrintable(reset.error().message()));
    QCOMPARE(reset.value(), 2ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 2, 1000);
    QCOMPARE(proxy.shellInnerSpacing(), 8U);
    QCOMPARE(proxy.shellOuterSpacing(), 12U);
    QCOMPARE(proxy.syncHyprlandWindowSpacing(), true);
    QCOMPARE(proxy.revision(), 2ULL);

    const auto resetActive = readFile(activeFile_);
    const auto resetRecovery = readFile(recoveryFile_);
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto repeatedReset = proxy.ResetSharedSpacing();
    repeatedReset.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY2(!repeatedReset.isError(),
             qPrintable(repeatedReset.error().message()));
    QCOMPARE(repeatedReset.value(), 2ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 2);
    QCOMPARE(readFile(activeFile_), resetActive);
    QCOMPARE(readFile(recoveryFile_), resetRecovery);
  }

  void persistsOrderedLauncherFavoritesWithClosedValidation() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());

    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.launcherFavoriteDesktopIds(), QStringList());
    const QStringList ordered{
        QStringLiteral("missing.desktop"),
        QStringLiteral("present.desktop"),
        QStringLiteral("another-missing.desktop"),
    };
    auto changed = proxy.SetLauncherFavoriteDesktopIds(ordered);
    changed.waitForFinished();
    QVERIFY2(!changed.isError(), qPrintable(changed.error().message()));
    QCOMPARE(changed.value(), 1ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 1, 1000);
    QCOMPARE(lastChanged_.size(), 2);
    QCOMPARE(lastChanged_.value(QStringLiteral("LauncherFavoriteDesktopIds"))
                 .toStringList(),
             ordered);
    QCOMPARE(lastChanged_.value(QStringLiteral("Revision")).toULongLong(),
             1ULL);
    QCOMPARE(proxy.launcherFavoriteDesktopIds(), ordered);

    const auto persisted = QJsonDocument::fromJson(bytesSeenAtSignal_).object();
    const auto persistedFavorites =
        persisted.value(QStringLiteral("launcherFavoriteDesktopIds")).toArray();
    QCOMPARE(persistedFavorites.size(), ordered.size());
    for (qsizetype index = 0; index < ordered.size(); ++index) {
      QCOMPARE(persistedFavorites.at(index).toString(), ordered.at(index));
    }

    const auto changedActive = readFile(activeFile_);
    const auto changedRecovery = readFile(recoveryFile_);
    const auto configDirectory = QFileInfo(activeFile_).absolutePath();
    const auto stateDirectory = QFileInfo(recoveryFile_).absolutePath();
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto idempotent = proxy.SetLauncherFavoriteDesktopIds(ordered);
    idempotent.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY2(!idempotent.isError(), qPrintable(idempotent.error().message()));
    QCOMPARE(idempotent.value(), 1ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 1);
    QCOMPARE(readFile(activeFile_), changedActive);
    QCOMPARE(readFile(recoveryFile_), changedRecovery);

    QStringList maximumCount;
    maximumCount.append(QString(512, QLatin1Char('x')));
    for (int index = 1; index < 64; ++index) {
      maximumCount.append(QStringLiteral("boundary-%1.desktop").arg(index));
    }
    auto boundary = proxy.SetLauncherFavoriteDesktopIds(maximumCount);
    boundary.waitForFinished();
    QVERIFY2(!boundary.isError(), qPrintable(boundary.error().message()));
    QCOMPARE(boundary.value(), 2ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 2, 1000);
    QCOMPARE(proxy.launcherFavoriteDesktopIds(), maximumCount);

    QStringList tooMany = maximumCount;
    tooMany.append(QStringLiteral("overflow.desktop"));
    auto control = QStringLiteral("control");
    control.append(QLatin1Char('\n'));
    control.append(QStringLiteral(".desktop"));
    const QList<QStringList> invalidValues{
        {QString()},
        {QString(513, QLatin1Char('x'))},
        {QStringLiteral("same.desktop"), QStringLiteral("same.desktop")},
        {control},
        tooMany,
    };
    const auto beforeInvalidActive = readFile(activeFile_);
    const auto beforeInvalidRecovery = readFile(recoveryFile_);
    for (const auto &invalidValue : invalidValues) {
      auto invalid = proxy.SetLauncherFavoriteDesktopIds(invalidValue);
      invalid.waitForFinished();
      QVERIFY(invalid.isError());
      QCOMPARE(invalid.error().name(),
               QStringLiteral(
                   "org.hyprshelld.Config1.Error.InvalidLauncherFavorites"));
      QCOMPARE(proxy.launcherFavoriteDesktopIds(), maximumCount);
      QCOMPARE(proxy.revision(), 2ULL);
      QCOMPARE(readFile(activeFile_), beforeInvalidActive);
      QCOMPARE(readFile(recoveryFile_), beforeInvalidRecovery);
    }
    QTest::qWait(50);
    QCOMPARE(signalCount_, 2);

    auto reset = proxy.ResetLauncherFavoriteDesktopIds();
    reset.waitForFinished();
    QVERIFY2(!reset.isError(), qPrintable(reset.error().message()));
    QCOMPARE(reset.value(), 3ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 3, 1000);
    QCOMPARE(proxy.launcherFavoriteDesktopIds(), QStringList());

    const auto resetActive = readFile(activeFile_);
    const auto resetRecovery = readFile(recoveryFile_);
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto repeatedReset = proxy.ResetLauncherFavoriteDesktopIds();
    repeatedReset.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY2(!repeatedReset.isError(),
             qPrintable(repeatedReset.error().message()));
    QCOMPARE(repeatedReset.value(), 3ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 3);
    QCOMPARE(readFile(activeFile_), resetActive);
    QCOMPARE(readFile(recoveryFile_), resetRecovery);
  }

  void mutatesSearchSettingsAsAtomicPersistentGroups() {
    using HyprShelld::SearchFilesystemRoot;
    using HyprShelld::SearchFilesystemRoots;

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());

    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.searchDefaultSurfaceMode(), QStringLiteral("full-launcher"));
    QCOMPARE(proxy.searchApplicationResultsEnabled(), true);
    QCOMPARE(proxy.searchWebResultsEnabled(), true);
    QCOMPARE(proxy.searchWebEngine(), QStringLiteral("duckduckgo"));
    QCOMPARE(proxy.searchFilesystemEnabled(), false);
    QCOMPARE(proxy.searchFilesystemRoots(), SearchFilesystemRoots());
    QCOMPARE(proxy.searchFilesystemIncludeHidden(), false);
    QCOMPARE(proxy.searchFilesystemFollowSymlinks(), false);
    QCOMPARE(proxy.searchFilesystemIncludeNestedMounts(), false);
    QCOMPARE(proxy.searchFilesystemAllowRemoteFilesystems(), false);
    QCOMPARE(proxy.searchFilesystemSearchTextAndMarkupContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchDocumentContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchDocumentProperties(), false);
    QCOMPARE(proxy.searchFilesystemMaximumExtractedInputSizeMiB(), 5U);
    QCOMPARE(proxy.searchFilesystemShowMatchedExcerpts(), false);

    const auto originalActive = readFile(activeFile_);
    const auto originalRecovery = readFile(recoveryFile_);
    for (const auto &invalid : {
             std::pair{QStringLiteral("launcher"),
                       QStringLiteral("duckduckgo")},
             std::pair{QStringLiteral("search-bar"), QStringLiteral("custom")},
         }) {
      auto reply = proxy.SetSearchExperience(invalid.first, false, false,
                                             invalid.second);
      reply.waitForFinished();
      QVERIFY(reply.isError());
      QCOMPARE(reply.error().name(),
               QStringLiteral(
                   "org.hyprshelld.Config1.Error.InvalidSearchExperience"));
    }
    QTest::qWait(50);
    QCOMPARE(signalCount_, 0);
    QCOMPARE(proxy.revision(), 0ULL);
    QCOMPARE(readFile(activeFile_), originalActive);
    QCOMPARE(readFile(recoveryFile_), originalRecovery);

    auto experience = proxy.SetSearchExperience(
        QStringLiteral("search-bar"), false, false, QStringLiteral("brave"));
    experience.waitForFinished();
    QVERIFY2(!experience.isError(), qPrintable(experience.error().message()));
    QCOMPARE(experience.value(), 1ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 1, 1000);
    QCOMPARE(lastChanged_.size(), 5);
    QCOMPARE(lastChanged_.value(QStringLiteral("SearchDefaultSurfaceMode"))
                 .toString(),
             QStringLiteral("search-bar"));
    QCOMPARE(
        lastChanged_.value(QStringLiteral("SearchApplicationResultsEnabled"))
            .toBool(),
        false);
    QCOMPARE(
        lastChanged_.value(QStringLiteral("SearchWebResultsEnabled")).toBool(),
        false);
    QCOMPARE(lastChanged_.value(QStringLiteral("SearchWebEngine")).toString(),
             QStringLiteral("brave"));
    QCOMPARE(lastChanged_.value(QStringLiteral("Revision")).toULongLong(),
             1ULL);
    QVERIFY(lastInvalidated_.isEmpty());
    QCOMPARE(proxy.searchDefaultSurfaceMode(), QStringLiteral("search-bar"));
    QCOMPARE(proxy.searchApplicationResultsEnabled(), false);
    QCOMPARE(proxy.searchWebResultsEnabled(), false);
    QCOMPARE(proxy.searchWebEngine(), QStringLiteral("brave"));

    const SearchFilesystemRoots requestedRoots{
        SearchFilesystemRoot{
            .path = QStringLiteral("/home/example/../user/Documents"),
            .excludedRelativePathPrefixes =
                {
                    QStringLiteral("Private"),
                    QStringLiteral("Projects/generated"),
                },
        },
        SearchFilesystemRoot{
            .path = QStringLiteral("/srv/reference"),
            .excludedRelativePathPrefixes = {},
        },
    };
    const SearchFilesystemRoots expectedRoots{
        SearchFilesystemRoot{
            .path = QStringLiteral("/home/user/Documents"),
            .excludedRelativePathPrefixes =
                {
                    QStringLiteral("Private"),
                    QStringLiteral("Projects/generated"),
                },
        },
        requestedRoots.at(1),
    };
    auto filesystem =
        proxy.SetSearchFilesystem(true, requestedRoots, true, true, true, true);
    filesystem.waitForFinished();
    QVERIFY2(!filesystem.isError(), qPrintable(filesystem.error().message()));
    QCOMPARE(filesystem.value(), 2ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 2, 1000);
    QCOMPARE(lastChanged_.size(), 16);
    QCOMPARE(
        lastChanged_.value(QStringLiteral("SearchFilesystemEnabled")).toBool(),
        true);
    QCOMPARE(filesystemRootsFromVariant(
                 lastChanged_.value(QStringLiteral("SearchFilesystemRoots"))),
             expectedRoots);
    QCOMPARE(lastChanged_.value(QStringLiteral("SearchFilesystemIncludeHidden"))
                 .toBool(),
             true);
    QCOMPARE(
        lastChanged_.value(QStringLiteral("SearchFilesystemFollowSymlinks"))
            .toBool(),
        true);
    QCOMPARE(lastChanged_
                 .value(QStringLiteral("SearchFilesystemIncludeNestedMounts"))
                 .toBool(),
             true);
    QCOMPARE(
        lastChanged_
            .value(QStringLiteral("SearchFilesystemAllowRemoteFilesystems"))
            .toBool(),
        true);
    QCOMPARE(lastChanged_
                 .value(QStringLiteral(
                     "SearchFilesystemSearchTextAndMarkupContents"))
                 .toBool(),
             false);
    QCOMPARE(
        lastChanged_
            .value(QStringLiteral("SearchFilesystemSearchSourceCodeContents"))
            .toBool(),
        false);
    QCOMPARE(
        lastChanged_
            .value(QStringLiteral("SearchFilesystemSearchDocumentContents"))
            .toBool(),
        false);
    QCOMPARE(
        lastChanged_
            .value(QStringLiteral("SearchFilesystemSearchDocumentProperties"))
            .toBool(),
        false);
    QCOMPARE(lastChanged_
                 .value(QStringLiteral(
                     "SearchFilesystemMaximumExtractedInputSizeMiB"))
                 .toUInt(),
             5U);
    QCOMPARE(lastChanged_
                 .value(QStringLiteral("SearchFilesystemShowMatchedExcerpts"))
                 .toBool(),
             false);
    QCOMPARE(lastChanged_.value(QStringLiteral("Revision")).toULongLong(),
             2ULL);
    QCOMPARE(proxy.searchFilesystemEnabled(), true);
    QCOMPARE(proxy.searchFilesystemRoots(), expectedRoots);
    QCOMPARE(proxy.searchFilesystemIncludeHidden(), true);
    QCOMPARE(proxy.searchFilesystemFollowSymlinks(), true);
    QCOMPARE(proxy.searchFilesystemIncludeNestedMounts(), true);
    QCOMPARE(proxy.searchFilesystemAllowRemoteFilesystems(), true);
    QCOMPARE(proxy.searchFilesystemSearchTextAndMarkupContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchDocumentContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchDocumentProperties(), false);
    QCOMPARE(proxy.searchFilesystemMaximumExtractedInputSizeMiB(), 5U);
    QCOMPARE(proxy.searchFilesystemShowMatchedExcerpts(), false);

    const auto persisted = QJsonDocument::fromJson(bytesSeenAtSignal_).object();
    QCOMPARE(persisted.value(QStringLiteral("formatVersion")).toInteger(), expectedSnapshotVersion);
    QCOMPARE(persisted.value(QStringLiteral("revision")).toString(),
             QStringLiteral("2"));
    QCOMPARE(persisted.value(QStringLiteral("searchExperience"))
                 .toObject()
                 .value(QStringLiteral("webEngine"))
                 .toString(),
             QStringLiteral("brave"));
    const auto persistedRoots =
        persisted.value(QStringLiteral("searchFilesystem"))
            .toObject()
            .value(QStringLiteral("roots"))
            .toArray();
    QCOMPARE(persistedRoots.size(), 2);
    QCOMPARE(persistedRoots.at(0)
                 .toObject()
                 .value(QStringLiteral("path"))
                 .toString(),
             QStringLiteral("/home/user/Documents"));

    const auto changedActive = readFile(activeFile_);
    const auto changedRecovery = readFile(recoveryFile_);
    const auto configDirectory = QFileInfo(activeFile_).absolutePath();
    const auto stateDirectory = QFileInfo(recoveryFile_).absolutePath();
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto idempotent =
        proxy.SetSearchFilesystem(true, expectedRoots, true, true, true, true);
    idempotent.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY2(!idempotent.isError(), qPrintable(idempotent.error().message()));
    QCOMPARE(idempotent.value(), 2ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 2);
    QCOMPARE(readFile(activeFile_), changedActive);
    QCOMPARE(readFile(recoveryFile_), changedRecovery);

    const QList<SearchFilesystemRoots> invalidRoots{
        SearchFilesystemRoots{},
        {{.path = QStringLiteral("relative")}},
        {{.path = QStringLiteral("/same")},
         {.path = QStringLiteral("/same/.")}},
        {{.path = QStringLiteral("/root"),
          .excludedRelativePathPrefixes = {QStringLiteral("a/../b")}}},
        {{.path = QStringLiteral("/root"),
          .excludedRelativePathPrefixes = {QStringLiteral("same"),
                                           QStringLiteral("same")}}},
    };
    for (const auto &roots : invalidRoots) {
      auto invalid =
          proxy.SetSearchFilesystem(true, roots, false, false, false, false);
      invalid.waitForFinished();
      QVERIFY(invalid.isError());
      QCOMPARE(invalid.error().name(),
               QStringLiteral(
                   "org.hyprshelld.Config1.Error.InvalidSearchFilesystem"));
      QCOMPARE(proxy.searchFilesystemRoots(), expectedRoots);
      QCOMPARE(proxy.revision(), 2ULL);
      QCOMPARE(readFile(activeFile_), changedActive);
      QCOMPARE(readFile(recoveryFile_), changedRecovery);
    }
    QTest::qWait(50);
    QCOMPARE(signalCount_, 2);

    stopService();
    QVERIFY(writeFile(activeFile_, QByteArrayLiteral("not json\n")));
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    OrgHyprshelldConfig1Interface recovered(busName, objectPath, bus_);
    QCOMPARE(recovered.recoveryState(), QStringLiteral("recovered"));
    QCOMPARE(recovered.searchDefaultSurfaceMode(),
             QStringLiteral("search-bar"));
    QCOMPARE(recovered.searchWebEngine(), QStringLiteral("brave"));
    QCOMPARE(recovered.searchFilesystemRoots(), expectedRoots);
    QCOMPARE(recovered.revision(), 2ULL);

    auto resetFilesystem = recovered.ResetSearchFilesystem();
    resetFilesystem.waitForFinished();
    QVERIFY2(!resetFilesystem.isError(),
             qPrintable(resetFilesystem.error().message()));
    QCOMPARE(resetFilesystem.value(), 3ULL);
    QCOMPARE(recovered.searchFilesystemEnabled(), false);
    QCOMPARE(recovered.searchFilesystemRoots(), SearchFilesystemRoots());
    QCOMPARE(recovered.searchFilesystemIncludeHidden(), false);
    QCOMPARE(recovered.searchFilesystemFollowSymlinks(), false);
    QCOMPARE(recovered.searchFilesystemIncludeNestedMounts(), false);
    QCOMPARE(recovered.searchFilesystemAllowRemoteFilesystems(), false);
    QCOMPARE(recovered.searchFilesystemSearchTextAndMarkupContents(), false);
    QCOMPARE(recovered.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(recovered.searchFilesystemSearchDocumentContents(), false);
    QCOMPARE(recovered.searchFilesystemSearchDocumentProperties(), false);
    QCOMPARE(recovered.searchFilesystemMaximumExtractedInputSizeMiB(), 5U);
    QCOMPARE(recovered.searchFilesystemShowMatchedExcerpts(), false);

    auto resetExperience = recovered.ResetSearchExperience();
    resetExperience.waitForFinished();
    QVERIFY2(!resetExperience.isError(),
             qPrintable(resetExperience.error().message()));
    QCOMPARE(resetExperience.value(), 4ULL);
    QCOMPARE(recovered.searchDefaultSurfaceMode(),
             QStringLiteral("full-launcher"));
    QCOMPARE(recovered.searchApplicationResultsEnabled(), true);
    QCOMPARE(recovered.searchWebResultsEnabled(), true);
    QCOMPARE(recovered.searchWebEngine(), QStringLiteral("duckduckgo"));

    auto repeatedFilesystemReset = recovered.ResetSearchFilesystem();
    repeatedFilesystemReset.waitForFinished();
    QVERIFY2(!repeatedFilesystemReset.isError(),
             qPrintable(repeatedFilesystemReset.error().message()));
    QCOMPARE(repeatedFilesystemReset.value(), 4ULL);
    auto repeatedExperienceReset = recovered.ResetSearchExperience();
    repeatedExperienceReset.waitForFinished();
    QVERIFY2(!repeatedExperienceReset.isError(),
             qPrintable(repeatedExperienceReset.error().message()));
    QCOMPARE(repeatedExperienceReset.value(), 4ULL);
  }

  void mutatesAdvancedFilesystemIndexingAsOneValidatedGroup() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());

    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.searchFilesystemSearchTextAndMarkupContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchDocumentContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchDocumentProperties(), false);
    QCOMPARE(proxy.searchFilesystemSearchMediaMetadata(), false);
    QCOMPARE(proxy.searchFilesystemSearchEmbeddedGpsLocation(), false);
    QCOMPARE(proxy.searchFilesystemSearchUserExtendedAttributes(), false);
    QCOMPARE(proxy.searchFilesystemMaximumExtractedInputSizeMiB(), 5U);
    QCOMPARE(proxy.searchFilesystemShowMatchedExcerpts(), false);

    auto invalidSize = proxy.SetSearchFilesystemIndexing(
        true, false, false, false, false, false, false, 2U, false);
    invalidSize.waitForFinished();
    QVERIFY(invalidSize.isError());
    QCOMPARE(
        invalidSize.error().name(),
        QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchFilesystem"));
    auto invalidExcerpt = proxy.SetSearchFilesystemIndexing(
        false, false, false, false, false, false, false, 5U, true);
    invalidExcerpt.waitForFinished();
    QVERIFY(invalidExcerpt.isError());
    QCOMPARE(
        invalidExcerpt.error().name(),
        QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchFilesystem"));
    QCOMPARE(proxy.revision(), 0ULL);
    QCOMPARE(signalCount_, 0);

    auto invalidLocation = proxy.SetSearchFilesystemIndexing(
        false, false, false, false, false, true, false, 5U, false);
    invalidLocation.waitForFinished();
    QVERIFY(invalidLocation.isError());
    QCOMPARE(
        invalidLocation.error().name(),
        QStringLiteral("org.hyprshelld.Config1.Error.InvalidSearchFilesystem"));
    QCOMPARE(proxy.revision(), 0ULL);
    QCOMPARE(signalCount_, 0);

    auto changed = proxy.SetSearchFilesystemIndexing(
        true, true, true, true, true, true, true, 25U, true);
    changed.waitForFinished();
    QVERIFY2(!changed.isError(), qPrintable(changed.error().message()));
    QCOMPARE(changed.value(), 1ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 1, 1000);
    QCOMPARE(lastChanged_.size(), 16);
    QCOMPARE(proxy.searchFilesystemEnabled(), false);
    QCOMPARE(proxy.searchFilesystemRoots(),
             HyprShelld::SearchFilesystemRoots());
    QCOMPARE(proxy.searchFilesystemSearchTextAndMarkupContents(), true);
    QCOMPARE(proxy.searchFilesystemSearchSourceCodeContents(), true);
    QCOMPARE(proxy.searchFilesystemSearchDocumentContents(), true);
    QCOMPARE(proxy.searchFilesystemSearchDocumentProperties(), true);
    QCOMPARE(proxy.searchFilesystemSearchMediaMetadata(), true);
    QCOMPARE(proxy.searchFilesystemSearchEmbeddedGpsLocation(), true);
    QCOMPARE(proxy.searchFilesystemSearchUserExtendedAttributes(), true);
    QCOMPARE(proxy.searchFilesystemMaximumExtractedInputSizeMiB(), 25U);
    QCOMPARE(proxy.searchFilesystemShowMatchedExcerpts(), true);
    QCOMPARE(lastChanged_
                 .value(QStringLiteral(
                     "SearchFilesystemSearchTextAndMarkupContents"))
                 .toBool(),
             true);
    QCOMPARE(lastChanged_
                 .value(QStringLiteral(
                     "SearchFilesystemMaximumExtractedInputSizeMiB"))
                 .toUInt(),
             25U);
    QCOMPARE(lastChanged_
                 .value(QStringLiteral("SearchFilesystemShowMatchedExcerpts"))
                 .toBool(),
             true);
    QCOMPARE(lastChanged_.value(QStringLiteral("Revision")).toULongLong(),
             1ULL);

    const auto persisted = QJsonDocument::fromJson(readFile(activeFile_))
                               .object()
                               .value(QStringLiteral("searchFilesystem"))
                               .toObject();
    QCOMPARE(
        persisted.value(QStringLiteral("searchTextAndMarkupContents")).toBool(),
        true);
    QCOMPARE(
        persisted.value(QStringLiteral("searchSourceCodeContents")).toBool(),
        true);
    QCOMPARE(persisted.value(QStringLiteral("searchDocumentContents")).toBool(),
             true);
    QCOMPARE(
        persisted.value(QStringLiteral("searchDocumentProperties")).toBool(),
        true);
    QCOMPARE(persisted.value(QStringLiteral("searchMediaMetadata")).toBool(),
             true);
    QCOMPARE(
        persisted.value(QStringLiteral("searchEmbeddedGpsLocation")).toBool(),
        true);
    QCOMPARE(persisted.value(QStringLiteral("searchUserExtendedAttributes"))
                 .toBool(),
             true);
    QCOMPARE(persisted.value(QStringLiteral("maximumExtractedInputSizeMiB"))
                 .toInteger(),
             25);
    QCOMPARE(persisted.value(QStringLiteral("showMatchedExcerpts")).toBool(),
             true);

    const auto active = readFile(activeFile_);
    auto idempotent = proxy.SetSearchFilesystemIndexing(
        true, true, true, true, true, true, true, 25U, true);
    idempotent.waitForFinished();
    QVERIFY2(!idempotent.isError(), qPrintable(idempotent.error().message()));
    QCOMPARE(idempotent.value(), 1ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 1);
    QCOMPARE(readFile(activeFile_), active);

    auto baseline = proxy.SetSearchFilesystem(
        true,
        HyprShelld::SearchFilesystemRoots{{
            .path = QStringLiteral("/home/example/Documents"),
        }},
        false, false, false, false);
    baseline.waitForFinished();
    QVERIFY2(!baseline.isError(), qPrintable(baseline.error().message()));
    QCOMPARE(baseline.value(), 2ULL);
    QCOMPARE(proxy.searchFilesystemSearchTextAndMarkupContents(), true);
    QCOMPARE(proxy.searchFilesystemSearchSourceCodeContents(), true);
    QCOMPARE(proxy.searchFilesystemSearchDocumentContents(), true);
    QCOMPARE(proxy.searchFilesystemSearchDocumentProperties(), true);
    QCOMPARE(proxy.searchFilesystemMaximumExtractedInputSizeMiB(), 25U);
    QCOMPARE(proxy.searchFilesystemShowMatchedExcerpts(), true);

    auto reset = proxy.ResetSearchFilesystem();
    reset.waitForFinished();
    QVERIFY2(!reset.isError(), qPrintable(reset.error().message()));
    QCOMPARE(reset.value(), 3ULL);
    QCOMPARE(proxy.searchFilesystemEnabled(), false);
    QCOMPARE(proxy.searchFilesystemRoots(),
             HyprShelld::SearchFilesystemRoots());
    QCOMPARE(proxy.searchFilesystemSearchTextAndMarkupContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchSourceCodeContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchDocumentContents(), false);
    QCOMPARE(proxy.searchFilesystemSearchDocumentProperties(), false);
    QCOMPARE(proxy.searchFilesystemMaximumExtractedInputSizeMiB(), 5U);
    QCOMPARE(proxy.searchFilesystemShowMatchedExcerpts(), false);
  }

  void recoversLauncherFavoritesAcrossServiceRestart() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    const QStringList favorites{
        QStringLiteral("missing.desktop"),
        QStringLiteral("present.desktop"),
    };
    {
      OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
      auto changed = proxy.SetLauncherFavoriteDesktopIds(favorites);
      changed.waitForFinished();
      QVERIFY2(!changed.isError(), qPrintable(changed.error().message()));
      QCOMPARE(changed.value(), 1ULL);
    }

    stopService();
    QVERIFY(writeFile(activeFile_, QByteArrayLiteral("not json\n")));
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    OrgHyprshelldConfig1Interface recovered(busName, objectPath, bus_);
    QCOMPARE(recovered.recoveryState(), QStringLiteral("recovered"));
    QCOMPARE(recovered.launcherFavoriteDesktopIds(), favorites);
    QCOMPARE(recovered.revision(), 1ULL);
    QCOMPARE(readFile(activeFile_), readFile(recoveryFile_));
  }

  void reportsPersistenceFailureWithoutChangingState() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());

    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    const auto originalBytes = readFile(activeFile_);
    const auto configDirectory = QFileInfo(activeFile_).absolutePath();
    QVERIFY(blockDirectory(configDirectory));

    auto failed = proxy.SetBarHeight(64);
    failed.waitForFinished();

    auto failedBorder = proxy.SetSharedBorder(false, 7U, 12U, false);
    failedBorder.waitForFinished();

    auto failedSpacing = proxy.SetSharedSpacing(0U, 32U, false);
    failedSpacing.waitForFinished();

    auto failedAppearance = proxy.SetAppearanceMode(QStringLiteral("light"));
    failedAppearance.waitForFinished();

    auto failedStyle = proxy.SetControlStyle(QStringLiteral("fluid"));
    failedStyle.waitForFinished();

    auto failedThemes = proxy.SetApplicationThemesEnabled(true, 0);
    failedThemes.waitForFinished();

    auto failedMap = proxy.SetMapProvider(QStringLiteral("apple"), 0);
    failedMap.waitForFinished();

    auto failedTray = proxy.SetTrayOrganization({"Mail"}, {"Mail"}, {}, {});
    failedTray.waitForFinished();

    auto failedFavorites = proxy.SetLauncherFavoriteDesktopIds(
        QStringList{QStringLiteral("missing.desktop")});
    failedFavorites.waitForFinished();

    auto failedSearchExperience = proxy.SetSearchExperience(
        QStringLiteral("search-bar"), false, false, QStringLiteral("brave"));
    failedSearchExperience.waitForFinished();

    auto failedSearchFilesystem = proxy.SetSearchFilesystem(
        true,
        HyprShelld::SearchFilesystemRoots{{
            .path = QStringLiteral("/home/example/Documents"),
        }},
        false, false, false, false);
    failedSearchFilesystem.waitForFinished();

    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY(failed.isError());
    QCOMPARE(failed.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(failedBorder.isError());
    QCOMPARE(failedBorder.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(failedSpacing.isError());
    QCOMPARE(failedSpacing.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(failedAppearance.isError());
    QCOMPARE(failedAppearance.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(failedStyle.isError());
    QCOMPARE(failedStyle.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QCOMPARE(proxy.controlStyle(), QStringLiteral("simple"));
    QVERIFY(failedThemes.isError());
    QCOMPARE(failedThemes.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(!proxy.applicationThemesEnabled());
    QVERIFY(failedMap.isError());
    QCOMPARE(failedMap.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QCOMPARE(proxy.mapProvider(), QStringLiteral("ask"));
    QVERIFY(failedTray.isError());
    QCOMPARE(failedTray.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(proxy.trayOrder().isEmpty());
    QVERIFY(proxy.trayHidden().isEmpty());
    QVERIFY(failedFavorites.isError());
    QCOMPARE(failedFavorites.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(failedSearchExperience.isError());
    QCOMPARE(failedSearchExperience.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(failedSearchFilesystem.isError());
    QCOMPARE(failedSearchFilesystem.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QTest::qWait(50);
    QCOMPARE(signalCount_, 0);
    QCOMPARE(proxy.barHeight(), 46U);
    QCOMPARE(proxy.shellBorderEnabled(), true);
    QCOMPARE(proxy.shellBorderWidth(), 1U);
    QCOMPARE(proxy.shellBorderRadius(), 19U);
    QCOMPARE(proxy.syncHyprlandWindowBorders(), true);
    QCOMPARE(proxy.shellInnerSpacing(), 8U);
    QCOMPARE(proxy.shellOuterSpacing(), 12U);
    QCOMPARE(proxy.syncHyprlandWindowSpacing(), true);
    QCOMPARE(proxy.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(proxy.launcherFavoriteDesktopIds(), QStringList());
    QCOMPARE(proxy.searchDefaultSurfaceMode(), QStringLiteral("full-launcher"));
    QCOMPARE(proxy.searchFilesystemRoots(),
             HyprShelld::SearchFilesystemRoots());
    QCOMPARE(proxy.revision(), 0ULL);
    QCOMPARE(readFile(activeFile_), originalBytes);
  }

  void acceptsInclusiveRangeBoundaries() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    auto minimum = proxy.SetBarHeight(24);
    minimum.waitForFinished();
    QVERIFY2(!minimum.isError(), qPrintable(minimum.error().message()));
    QCOMPARE(minimum.value(), 1ULL);
    QCOMPARE(proxy.barHeight(), 24U);

    auto maximum = proxy.SetBarHeight(96);
    maximum.waitForFinished();
    QVERIFY2(!maximum.isError(), qPrintable(maximum.error().message()));
    QCOMPARE(maximum.value(), 2ULL);
    QCOMPARE(proxy.barHeight(), 96U);

    auto borderMinimumMaximum = proxy.SetSharedBorder(false, 0U, 20U, false);
    borderMinimumMaximum.waitForFinished();
    QVERIFY2(!borderMinimumMaximum.isError(),
             qPrintable(borderMinimumMaximum.error().message()));
    QCOMPARE(borderMinimumMaximum.value(), 3ULL);
    QCOMPARE(proxy.shellBorderWidth(), 0U);
    QCOMPARE(proxy.shellBorderRadius(), 20U);

    auto borderMaximumMinimum = proxy.SetSharedBorder(true, 20U, 0U, true);
    borderMaximumMinimum.waitForFinished();
    QVERIFY2(!borderMaximumMinimum.isError(),
             qPrintable(borderMaximumMinimum.error().message()));
    QCOMPARE(borderMaximumMinimum.value(), 4ULL);
    QCOMPARE(proxy.shellBorderWidth(), 20U);
    QCOMPARE(proxy.shellBorderRadius(), 0U);

    auto spacingMinimumMaximum = proxy.SetSharedSpacing(0U, 32U, false);
    spacingMinimumMaximum.waitForFinished();
    QVERIFY2(!spacingMinimumMaximum.isError(),
             qPrintable(spacingMinimumMaximum.error().message()));
    QCOMPARE(spacingMinimumMaximum.value(), 5ULL);
    QCOMPARE(proxy.shellInnerSpacing(), 0U);
    QCOMPARE(proxy.shellOuterSpacing(), 32U);

    auto spacingMaximumMinimum = proxy.SetSharedSpacing(32U, 0U, true);
    spacingMaximumMinimum.waitForFinished();
    QVERIFY2(!spacingMaximumMinimum.isError(),
             qPrintable(spacingMaximumMinimum.error().message()));
    QCOMPARE(spacingMaximumMinimum.value(), 6ULL);
    QCOMPARE(proxy.shellInnerSpacing(), 32U);
    QCOMPARE(proxy.shellOuterSpacing(), 0U);
    QCOMPARE(proxy.syncHyprlandWindowSpacing(), true);
  }

  void automaticTimeZoneHasIndependentConsentAndNoBroadcastLocation() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QSignalSpy changed(&proxy, &OrgHyprshelldConfig1Interface::TimeZoneStatusChanged);
    auto initial = proxy.GetTimeZoneStatus();
    initial.waitForFinished();
    QVERIFY2(!initial.isError(), qPrintable(initial.error().message()));
    QCOMPARE(initial.value().value("status").toString(), "off");
    QVERIFY(!initial.value().value("enabled").toBool());
    QVERIFY(!initial.value().contains("latitude"));
    const auto original = proxy.revision();
    auto retry = proxy.RetryAutomaticTimeZone();
    retry.waitForFinished();
    QVERIFY(retry.isError());
    QCOMPARE(proxy.revision(), original);
    auto enable = proxy.SetAutomaticTimeZone(true);
    enable.waitForFinished();
    QVERIFY2(!enable.isError(), qPrintable(enable.error().message()));
    QCOMPARE(enable.value(), original + 1);
    QTRY_VERIFY(!changed.isEmpty());
    QVERIFY(changed.first().isEmpty());
    auto reset = proxy.ResetTimePreferences();
    reset.waitForFinished();
    QVERIFY(!reset.isError());
    auto enabled = proxy.GetTimeZoneStatus();
    enabled.waitForFinished();
    QVERIFY(enabled.value().value("enabled").toBool());
    const auto saved = QJsonDocument::fromJson(readFile(activeFile_)).object();
    QCOMPARE(saved.value("automaticTimeZone"), QJsonValue(true));
    QVERIFY(!saved.contains("detectedTimeZone"));
    auto disable = proxy.SetAutomaticTimeZone(false);
    disable.waitForFinished();
    QVERIFY2(!disable.isError(), qPrintable(disable.error().message()));
    auto finalState = proxy.GetTimeZoneStatus();
    finalState.waitForFinished();
    QCOMPARE(finalState.value().value("status").toString(), "off");
    QVERIFY(!finalState.value().contains("longitude"));
  }

  void timePreferencesAreAtomicDurableAndIndependent() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    const auto original = readFile(activeFile_);
    QCOMPARE(proxy.timeHourCycle(), HyprShelld::TimePreferences::systemHourCycle());
    QVERIFY(proxy.timeLocale().isEmpty());
    QVERIFY(!proxy.timeLeadingZero());
    QVERIFY(proxy.timeShowPeriod());
    for (const auto &invalid : {QStringLiteral("en_XX"), QStringLiteral("invalid"), QStringLiteral(" en_US")}) {
      auto reply = proxy.SetTimePreferences(QStringLiteral("24h"), invalid, true, false);
      reply.waitForFinished();
      QVERIFY(reply.isError());
      QCOMPARE(reply.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidTimePreferences"));
    }
    auto invalid = proxy.SetTimePreferences(QStringLiteral("24"), QStringLiteral("en_US"), true, false);
    invalid.waitForFinished();
    QVERIFY(invalid.isError());
    QCOMPARE(readFile(activeFile_), original);
    QCOMPARE(readFile(recoveryFile_), original);
    auto saved = proxy.SetTimePreferences(QStringLiteral("24h"), QStringLiteral("ar_EG"), true, false);
    saved.waitForFinished();
    QVERIFY2(!saved.isError(), qPrintable(saved.error().message()));
    QCOMPARE(saved.value(), 1ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 1, 1000);
    QCOMPARE(changes_.first(), (QVariantMap{{"TimeHourCycle", "24h"}, {"TimeLocale", "ar_EG"},
        {"TimeLeadingZero", true}, {"TimeShowPeriod", false}, {"Revision", qulonglong(1)}}));
    const auto atSignal = QJsonDocument::fromJson(bytesSeenAtSignal_).object();
    QCOMPARE(atSignal.value(QStringLiteral("timeLocale")).toString(), QStringLiteral("ar_EG"));
    QCOMPARE(atSignal.value(QStringLiteral("timeLeadingZero")), QJsonValue(true));
    QCOMPARE(atSignal.value(QStringLiteral("timeShowPeriod")), QJsonValue(false));
    QCOMPARE(atSignal.value(QStringLiteral("revision")).toString(), QStringLiteral("1"));
    auto preserved = atSignal;
    const auto old = QJsonDocument::fromJson(original).object();
    for (const auto &key : {QStringLiteral("timeLocale"), QStringLiteral("timeHourCycle"),
                           QStringLiteral("timeLeadingZero"), QStringLiteral("timeShowPeriod"), QStringLiteral("revision")})
      preserved.insert(key, old.value(key));
    QCOMPARE(preserved, old);
    const auto savedBytes = readFile(activeFile_);
    const auto configDirectory = QFileInfo(activeFile_).absolutePath();
    const auto stateDirectory = QFileInfo(recoveryFile_).absolutePath();
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto noOp = proxy.SetTimePreferences(QStringLiteral("24h"), QStringLiteral("ar_EG"), true, false);
    noOp.waitForFinished();
    auto failed = proxy.SetTimePreferences(QStringLiteral("12h"), QStringLiteral("de_DE"), false, true);
    failed.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY(!noOp.isError());
    QCOMPARE(noOp.value(), 1ULL);
    QVERIFY(failed.isError());
    QCOMPARE(failed.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QCOMPARE(readFile(activeFile_), savedBytes);
    QCOMPARE(readFile(recoveryFile_), savedBytes);
    QCOMPARE(proxy.timeLocale(), QStringLiteral("ar_EG"));
    QVERIFY(proxy.timeLeadingZero());
    QVERIFY(!proxy.timeShowPeriod());
    QCOMPARE(proxy.revision(), 1ULL);
    auto reset = proxy.ResetTimePreferences();
    reset.waitForFinished();
    QVERIFY2(!reset.isError(), qPrintable(reset.error().message()));
    QCOMPARE(reset.value(), 2ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 2, 1000);
    QCOMPARE(proxy.timeHourCycle(), HyprShelld::TimePreferences::systemHourCycle());
    QVERIFY(proxy.timeLocale().isEmpty());
    QVERIFY(!proxy.timeLeadingZero());
    QVERIFY(proxy.timeShowPeriod());
    auto resetAgain = proxy.ResetTimePreferences();
    resetAgain.waitForFinished();
    QVERIFY(!resetAgain.isError());
    QCOMPARE(resetAgain.value(), 2ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 2);
  }

  void idleLockPreferencesAreAtomicRevisionedAndDormant() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.idleLockSettingsJson(), HyprShelld::idleLockConfigToJson(HyprShelld::IdleLockConfig()));
    auto settings = HyprShelld::IdleLockConfig{true, 1, false};
    auto saved = proxy.SetIdleLockSettings(HyprShelld::idleLockConfigToJson(settings), 0);
    saved.waitForFinished();
    QVERIFY2(!saved.isError(), qPrintable(saved.error().message()));
    QCOMPARE(saved.value(), 1ULL);
    const auto bytes = readFile(activeFile_);
    QTRY_COMPARE(signalCount_, 1);
    QCOMPARE(lastChanged_.value(QStringLiteral("IdleLockSettingsJson")).toString(), HyprShelld::idleLockConfigToJson(settings));
    QCOMPARE(lastChanged_.value(QStringLiteral("Revision")).toULongLong(), 1ULL);
    auto duplicate = proxy.SetIdleLockSettings(HyprShelld::idleLockConfigToJson(settings), 1);
    duplicate.waitForFinished();
    QVERIFY(!duplicate.isError());
    QCOMPARE(duplicate.value(), 1ULL);
    auto conflict = proxy.ResetIdleLockSettings(0);
    conflict.waitForFinished();
    QVERIFY(conflict.isError());
    QCOMPARE(conflict.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict"));
    for (const auto timeout : {0, 1441}) {
      auto invalid = settings;
      invalid.timeoutMinutes = timeout;
      auto rejected = proxy.SetIdleLockSettings(HyprShelld::idleLockConfigToJson(invalid), 1);
      rejected.waitForFinished();
      QVERIFY(rejected.isError());
      QCOMPARE(rejected.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidIdleLock"));
    }
    QCOMPARE(readFile(activeFile_), bytes);
    QTest::qWait(30);
    QCOMPARE(signalCount_, 1);
    settings.enabled = false;
    auto disabled = proxy.SetIdleLockSettings(HyprShelld::idleLockConfigToJson(settings), 1);
    disabled.waitForFinished();
    QVERIFY(!disabled.isError());
    QCOMPARE(disabled.value(), 2ULL);
    QCOMPARE(proxy.idleLockSettingsJson(), HyprShelld::idleLockConfigToJson(settings));
    auto reset = proxy.ResetIdleLockSettings(2);
    reset.waitForFinished();
    QVERIFY(!reset.isError());
    QCOMPARE(reset.value(), 3ULL);
    QCOMPARE(proxy.idleLockSettingsJson(), HyprShelld::idleLockConfigToJson(HyprShelld::IdleLockConfig()));
    QCOMPARE(proxy.lockLoginSettingsJson(), HyprShelld::lockLoginConfigToJson(HyprShelld::LockLoginConfig()));
  }

  void sharedPresentationIsValidatedRevisionedAndIndependent() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QVERIFY(proxy.fontFamily().isEmpty());
    QVERIFY(proxy.iconTheme().isEmpty());
    QVERIFY(!proxy.timeShowSeconds());
    auto typography = proxy.SetSharedTypography(QStringLiteral("Manrope"), QStringLiteral("Adwaita"), 0);
    typography.waitForFinished();
    QVERIFY2(!typography.isError(), qPrintable(typography.error().message()));
    QCOMPARE(typography.value(), 1ULL);
    QCOMPARE(proxy.fontFamily(), QStringLiteral("Manrope"));
    auto layout = HyprShelld::LockLoginConfig();
    layout.backgroundDim = 0.5;
    auto saved = proxy.SetLockLoginSettings(HyprShelld::lockLoginConfigToJson(layout), 1);
    saved.waitForFinished();
    QVERIFY2(!saved.isError(), qPrintable(saved.error().message()));
    QCOMPARE(saved.value(), 2ULL);
    const auto bytes = readFile(activeFile_);
    auto duplicate = proxy.SetLockLoginSettings(HyprShelld::lockLoginConfigToJson(layout), 2);
    duplicate.waitForFinished();
    QVERIFY(!duplicate.isError());
    QCOMPARE(duplicate.value(), 2ULL);
    auto stale = proxy.ResetSharedTypography(0);
    stale.waitForFinished();
    QVERIFY(stale.isError());
    auto invalidFont = proxy.SetSharedTypography(QStringLiteral("$BAD\nfont"), QString(), 2);
    invalidFont.waitForFinished();
    QVERIFY(invalidFont.isError());
    auto overlapping = layout;
    overlapping.clock.anchor = QStringLiteral("center");
    overlapping.clock.offsetY = -24;
    auto invalidLayout = proxy.SetLockLoginSettings(HyprShelld::lockLoginConfigToJson(overlapping), 2);
    invalidLayout.waitForFinished();
    QVERIFY(invalidLayout.isError());
    QCOMPARE(readFile(activeFile_), bytes);
    auto seconds = proxy.SetTimeShowSeconds(true);
    seconds.waitForFinished();
    QVERIFY(!seconds.isError());
    QCOMPARE(seconds.value(), 3ULL);
    QVERIFY(proxy.timeShowSeconds());
    auto reset = proxy.ResetTimePreferences();
    reset.waitForFinished();
    QVERIFY(!reset.isError());
    QCOMPARE(reset.value(), 4ULL);
    QVERIFY(!proxy.timeShowSeconds());
    QCOMPARE(proxy.fontFamily(), QStringLiteral("Manrope"));
    QCOMPARE(proxy.lockLoginSettingsJson(), HyprShelld::lockLoginConfigToJson(layout));
  }

  void entrypointPromotesSecondsBeforeComponentCatalogAndIgnoresRetiredState() {
    QTemporaryDir directory;
    const auto componentPath = directory.path() + QStringLiteral("/config/hyprshelld/components.json");
    const QByteArray component = R"json({
      "formatVersion":1,"revision":"7",
      "components":{"io.github.coastlinesec.hyprshelld.time":{
        "packageDigest":"2dc29c826dab275d9db8da1f21575a3d5cbef38b0f20d2ba060693f55ef3f86c",
        "enabled":false,"grantedCapabilities":[],"settings":{}}},
      "instances":{"f7a734d1-310f-414f-9d6b-dc316f607534":{
        "componentId":"io.github.coastlinesec.hyprshelld.time","enabled":false,"settings":{"showSeconds":true}}},
      "layouts":{"bars":{"main":{"outputs":{"mode":"all"},"regions":{
        "start":[],"center":["f7a734d1-310f-414f-9d6b-dc316f607534"],"end":[]}}},"desktops":{}}
    })json";
    QVERIFY(writeFile(componentPath, component));
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    {
      OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
      QVERIFY(proxy.timeShowSeconds());
      QCOMPARE(proxy.revision(), 0ULL);
      QCOMPARE(QJsonDocument::fromJson(readFile(activeFile_)).object().value(QStringLiteral("formatVersion")).toInt(), expectedSnapshotVersion);
    }
    stopService();
    QCOMPARE(readFile(componentPath), component);
    QVERIFY(writeFile(componentPath, QByteArrayLiteral("broken retired component state")));
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QVERIFY(proxy.timeShowSeconds());
    QCOMPARE(proxy.revision(), 0ULL);
  }

  void timeBooleanPreferencesChangeIndependentlyAndPropertiesRemainReadOnly() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    const auto cycle = proxy.timeHourCycle();
    qulonglong revision = 0;
    for (const auto &[leadingZero, showPeriod] :
         {std::pair{true, true}, std::pair{true, false},
          std::pair{false, false}, std::pair{false, true}}) {
      auto reply = proxy.SetTimePreferences(cycle, QString(), leadingZero, showPeriod);
      reply.waitForFinished();
      QVERIFY2(!reply.isError(), qPrintable(reply.error().message()));
      QCOMPARE(reply.value(), ++revision);
      QTRY_COMPARE_WITH_TIMEOUT(signalCount_, static_cast<int>(revision), 1000);
      QCOMPARE(changes_.last(), (QVariantMap{{"TimeHourCycle", cycle}, {"TimeLocale", QString()},
          {"TimeLeadingZero", leadingZero}, {"TimeShowPeriod", showPeriod}, {"Revision", revision}}));
      QCOMPARE(proxy.timeLeadingZero(), leadingZero);
      QCOMPARE(proxy.timeShowPeriod(), showPeriod);
      const auto persisted = QJsonDocument::fromJson(readFile(activeFile_)).object();
      QCOMPARE(persisted.value(QStringLiteral("timeLeadingZero")), QJsonValue(leadingZero));
      QCOMPARE(persisted.value(QStringLiteral("timeShowPeriod")), QJsonValue(showPeriod));
    }
    const auto saved = readFile(activeFile_);
    for (const auto &property : {QStringLiteral("TimeLeadingZero"), QStringLiteral("TimeShowPeriod")}) {
      auto request = QDBusMessage::createMethodCall(busName, objectPath,
          QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"));
      request.setArguments({interfaceName, property, QVariant::fromValue(QDBusVariant(false))});
      QCOMPARE(bus_.call(request).type(), QDBusMessage::ErrorMessage);
    }
    QCOMPARE(readFile(activeFile_), saved);
    QCOMPARE(readFile(recoveryFile_), saved);
    QCOMPARE(proxy.revision(), revision);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 4);
  }

  void controlStyleChangesOnlyAfterPersistenceAndResetsIndependently() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.controlStyle(), QStringLiteral("simple"));
    const auto original = readFile(activeFile_);
    for (const auto &style : {QString(), QStringLiteral("Fluid"), QStringLiteral("../custom")}) {
      auto invalid = proxy.SetControlStyle(style);
      invalid.waitForFinished();
      QVERIFY(invalid.isError());
      QCOMPARE(invalid.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidControlStyle"));
    }
    QCOMPARE(readFile(activeFile_), original);
    QCOMPARE(proxy.revision(), 0ULL);

    qulonglong revision = 0;
    for (const auto &style : {QStringLiteral("fluid"), QStringLiteral("structured"),
                              QStringLiteral("precise"), QStringLiteral("simple")}) {
      auto change = style == QStringLiteral("simple") ? proxy.ResetControlStyle() : proxy.SetControlStyle(style);
      change.waitForFinished();
      QVERIFY2(!change.isError(), qPrintable(change.error().message()));
      QCOMPARE(change.value(), ++revision);
      QTRY_COMPARE_WITH_TIMEOUT(signalCount_, static_cast<int>(revision), 1000);
      QCOMPARE(lastChanged_, (QVariantMap{{"ControlStyle", style}, {"Revision", revision}}));
      QVERIFY(lastInvalidated_.isEmpty());
      QCOMPARE(proxy.controlStyle(), style);
      auto expected = QJsonDocument::fromJson(original).object();
      expected.insert("controlStyle", style);
      expected.insert("revision", QString::number(revision));
      QCOMPARE(QJsonDocument::fromJson(bytesSeenAtSignal_).object(), expected);
      QCOMPARE(readFile(recoveryFile_), bytesSeenAtSignal_);
      auto unchanged = proxy.SetControlStyle(style);
      unchanged.waitForFinished();
      QVERIFY(!unchanged.isError());
      QCOMPARE(unchanged.value(), revision);
    }
    QTest::qWait(50);
    QCOMPARE(signalCount_, 4);
  }

  void mapChangesPersistAndRejectRacingFirstUseChoices() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.mapProvider(), QStringLiteral("ask"));
    const auto original = readFile(activeFile_);
    for (const auto &provider : {QString(), QStringLiteral("Apple"), QStringLiteral("https://example.test")}) {
      auto invalid = proxy.SetMapProvider(provider, 0);
      invalid.waitForFinished();
      QVERIFY(invalid.isError());
      QCOMPARE(invalid.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.InvalidMapProvider"));
    }
    QCOMPARE(readFile(activeFile_), original);
    qulonglong revision = 0;
    for (const auto &provider : {QStringLiteral("apple"), QStringLiteral("google"), QStringLiteral("ask")}) {
      auto change = provider == QStringLiteral("ask")
          ? proxy.ResetMapProvider(revision) : proxy.SetMapProvider(provider, revision);
      change.waitForFinished();
      QVERIFY2(!change.isError(), qPrintable(change.error().message()));
      QCOMPARE(change.value(), ++revision);
      QTRY_COMPARE_WITH_TIMEOUT(signalCount_, static_cast<int>(revision), 1000);
      QCOMPARE(lastChanged_, (QVariantMap{{"MapProvider", provider}, {"Revision", revision}}));
      QVERIFY(lastInvalidated_.isEmpty());
      auto expected = QJsonDocument::fromJson(original).object();
      expected.insert("mapProvider", provider);
      expected.insert("revision", QString::number(revision));
      QCOMPARE(QJsonDocument::fromJson(bytesSeenAtSignal_).object(), expected);
      QCOMPARE(readFile(recoveryFile_), bytesSeenAtSignal_);
      auto stale = proxy.SetMapProvider(QStringLiteral("google"), revision - 1);
      stale.waitForFinished();
      QVERIFY(stale.isError());
      QCOMPARE(stale.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict"));
      auto unchanged = proxy.SetMapProvider(provider, revision);
      unchanged.waitForFinished();
      QVERIFY(!unchanged.isError());
      QCOMPARE(unchanged.value(), revision);
      QCOMPARE(proxy.mapProvider(), provider);
    }
    QTest::qWait(50);
    QCOMPARE(signalCount_, 3);
  }

  void applicationThemesPublishOnlyPersistedRevisionedChanges() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QVERIFY(!proxy.applicationThemesEnabled());
    const auto original = QJsonDocument::fromJson(readFile(activeFile_)).object();
    qulonglong revision = 0;
    for (const bool enabled : {true, false}) {
      auto change = proxy.SetApplicationThemesEnabled(enabled, revision);
      change.waitForFinished();
      QVERIFY2(!change.isError(), qPrintable(change.error().message()));
      ++revision;
      QCOMPARE(change.value(), revision);
      QTRY_COMPARE_WITH_TIMEOUT(signalCount_, static_cast<int>(revision), 1000);
      QCOMPARE(lastChanged_, (QVariantMap{{"ApplicationThemesEnabled", enabled}, {"Revision", revision}}));
      QVERIFY(lastInvalidated_.isEmpty());
      auto expected = original;
      expected.insert("applicationThemesEnabled", enabled);
      expected.insert("revision", QString::number(revision));
      QCOMPARE(QJsonDocument::fromJson(bytesSeenAtSignal_).object(), expected);
      QCOMPARE(readFile(recoveryFile_), bytesSeenAtSignal_);
      auto stale = proxy.SetApplicationThemesEnabled(!enabled, revision - 1);
      stale.waitForFinished();
      QVERIFY(stale.isError());
      QCOMPARE(stale.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.RevisionConflict"));
      auto unchanged = proxy.SetApplicationThemesEnabled(enabled, revision);
      unchanged.waitForFinished();
      QVERIFY(!unchanged.isError());
      QCOMPARE(unchanged.value(), revision);
      QCOMPARE(proxy.applicationThemesEnabled(), enabled);
      QCOMPARE(readFile(activeFile_), bytesSeenAtSignal_);
    }
    QTest::qWait(50);
    QCOMPARE(signalCount_, 2);
  }

  void mutatesAppearanceModeWithStrictEnumValidation() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(proxy.revision(), 0ULL);
    QVERIFY(connectPropertiesSignal(false));
    const auto originalActive = readFile(activeFile_);
    const auto originalRecovery = readFile(recoveryFile_);

    for (const auto &invalid : {
             QString(),
             QStringLiteral("system"),
             QStringLiteral("Dark"),
         }) {
      auto reply = proxy.SetAppearanceMode(invalid);
      reply.waitForFinished();
      QVERIFY(reply.isError());
      QCOMPARE(
          reply.error().name(),
          QStringLiteral("org.hyprshelld.Config1.Error.InvalidAppearanceMode"));
    }
    QTest::qWait(50);
    QCOMPARE(signalCount_, 0);
    QCOMPARE(proxy.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(proxy.revision(), 0ULL);
    QCOMPARE(readFile(activeFile_), originalActive);
    QCOMPARE(readFile(recoveryFile_), originalRecovery);

    auto light = proxy.SetAppearanceMode(QStringLiteral("light"));
    light.waitForFinished();
    QVERIFY2(!light.isError(), qPrintable(light.error().message()));
    QCOMPARE(light.value(), 1ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 2, 1000);
    QCOMPARE(changes_.at(0), (QVariantMap{
        {QStringLiteral("AppearanceMode"), QStringLiteral("light")},
        {QStringLiteral("Revision"), qulonglong(1)}}));
    QCOMPARE(changes_.at(1), (QVariantMap{
        {QStringLiteral("EffectiveAppearanceMode"), QStringLiteral("light")}}));
    QVERIFY(lastInvalidated_.isEmpty());
    QCOMPARE(proxy.appearanceMode(), QStringLiteral("light"));
    QCOMPARE(proxy.effectiveAppearanceMode(), QStringLiteral("light"));
    QCOMPARE(proxy.revision(), 1ULL);

    const auto persisted = QJsonDocument::fromJson(bytesSeenAtSignal_).object();
    QCOMPARE(persisted.value(QStringLiteral("formatVersion")).toInteger(), expectedSnapshotVersion);
    QCOMPARE(persisted.value(QStringLiteral("appearanceMode")).toString(),
             QStringLiteral("light"));
    QCOMPARE(persisted.value(QStringLiteral("revision")).toString(), QStringLiteral("1"));
    QVERIFY(!persisted.contains(QStringLiteral("effectiveAppearanceMode")));

    const auto lightActive = readFile(activeFile_);
    const auto lightRecovery = readFile(recoveryFile_);
    const auto configDirectory = QFileInfo(activeFile_).absolutePath();
    const auto stateDirectory = QFileInfo(recoveryFile_).absolutePath();
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto idempotent = proxy.SetAppearanceMode(QStringLiteral("light"));
    idempotent.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY2(!idempotent.isError(), qPrintable(idempotent.error().message()));
    QCOMPARE(idempotent.value(), 1ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 2);
    QCOMPARE(readFile(activeFile_), lightActive);
    QCOMPARE(readFile(recoveryFile_), lightRecovery);

    auto automatic = proxy.SetAppearanceMode(QStringLiteral("automatic"));
    automatic.waitForFinished();
    QVERIFY2(!automatic.isError(), qPrintable(automatic.error().message()));
    QCOMPARE(automatic.value(), 2ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 4, 1000);
    QCOMPARE(changes_.at(2), (QVariantMap{
        {QStringLiteral("AppearanceMode"), QStringLiteral("automatic")},
        {QStringLiteral("Revision"), qulonglong(2)}}));
    QCOMPARE(changes_.at(3), (QVariantMap{
        {QStringLiteral("EffectiveAppearanceMode"), QStringLiteral("dark")}}));
    QCOMPARE(proxy.appearanceMode(), QStringLiteral("automatic"));
    QCOMPARE(proxy.effectiveAppearanceMode(), QStringLiteral("dark"));
    QCOMPARE(proxy.revision(), 2ULL);

    auto reset = proxy.ResetAppearanceMode();
    reset.waitForFinished();
    QVERIFY2(!reset.isError(), qPrintable(reset.error().message()));
    QCOMPARE(reset.value(), 3ULL);
    QTRY_COMPARE_WITH_TIMEOUT(signalCount_, 5, 1000);
    QCOMPARE(changes_.at(4), (QVariantMap{
        {QStringLiteral("AppearanceMode"), QStringLiteral("dark")},
        {QStringLiteral("Revision"), qulonglong(3)}}));
    QCOMPARE(proxy.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(proxy.effectiveAppearanceMode(), QStringLiteral("dark"));

    const auto resetActive = readFile(activeFile_);
    const auto resetRecovery = readFile(recoveryFile_);
    QVERIFY(blockDirectory(configDirectory));
    QVERIFY(blockDirectory(stateDirectory));
    auto repeatedReset = proxy.ResetAppearanceMode();
    repeatedReset.waitForFinished();
    QVERIFY(restoreDirectory(stateDirectory));
    QVERIFY(restoreDirectory(configDirectory));
    QVERIFY2(!repeatedReset.isError(),
             qPrintable(repeatedReset.error().message()));
    QCOMPARE(repeatedReset.value(), 3ULL);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 5);
    QCOMPARE(readFile(activeFile_), resetActive);
    QCOMPARE(readFile(recoveryFile_), resetRecovery);
  }

  void sunsetRoutinePersistsOneChangeAndOverridesStayInSession() {
    QTemporaryDir directory;
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal(false));
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.nightLightBrightness(), 100U);
    QVERIFY(!proxy.nightLightTwilight());
    auto invalid = proxy.SetNightLightOverride("warm");
    invalid.waitForFinished();
    QVERIFY(invalid.isError());

    auto configured = proxy.SetNightLightSettings(false, true, "location", 1200, 360,
                                                  "manual", true, 34.1, -118.2, 3500, 7000, false);
    configured.waitForFinished();
    QCOMPARE(configured.value(), 1ULL);
    auto routine = proxy.ApplySunsetRoutine();
    routine.waitForFinished();
    QCOMPARE(routine.value(), 2ULL);
    QCOMPARE(proxy.appearanceMode(), QStringLiteral("automatic"));
    QCOMPARE(proxy.appearanceAutomationSource(), QStringLiteral("night-light"));
    QCOMPARE(proxy.nightLightScheduleMode(), QStringLiteral("location"));
    QCOMPARE(proxy.nightLightLatitude(), 34.1);
    QCOMPARE(proxy.nightLightBrightness(), 80U);
    QVERIFY(proxy.nightLightEnabled() && proxy.nightLightTwilight());
    QCOMPARE(proxy.nightLightTemperature(), 4000U);
    QCOMPARE(proxy.nightLightDayTemperature(), 6500U);
    QCOMPARE(proxy.appearanceNextTransition(), proxy.nightLightNextTransition());
    QVERIFY(!proxy.nightLightNextTransition().isEmpty());
    const auto before = readFile(activeFile_);
    for (auto reply : {proxy.SetNightLightDimming(49), proxy.SetNightLightDimming(101),
                       proxy.SetNightLightTemperature(6001), proxy.SetNightLightOverride("invalid")}) {
      reply.waitForFinished();
      QVERIFY(reply.isError());
    }
    for (const auto &mode : {QStringLiteral("pause"), QStringLiteral("auto"), QStringLiteral("warm")}) {
      auto temporary = proxy.SetNightLightOverride(mode);
      temporary.waitForFinished();
      QCOMPARE(temporary.value(), 2ULL);
      QCOMPARE(proxy.nightLightOverride(), mode);
      QCOMPARE(readFile(activeFile_), before);
    }
    auto dim = proxy.SetNightLightDimming(75);
    dim.waitForFinished();
    QCOMPARE(dim.value(), 3ULL);
    auto legacy = proxy.SetNightLightSettings(true, true, "time", 1200, 360,
                                              "manual", false, 0, 0, 3900, 6600, true);
    legacy.waitForFinished();
    QCOMPARE(legacy.value(), 4ULL);
    QCOMPARE(proxy.nightLightOverride(), QStringLiteral("auto"));
    QCOMPARE(proxy.nightLightBrightness(), 75U);
    QVERIFY(proxy.nightLightTwilight());
    auto warm = proxy.SetNightLightOverride("warm");
    warm.waitForFinished();
    QCOMPARE(warm.value(), 4ULL);
    stopService();
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    OrgHyprshelldConfig1Interface restarted(busName, objectPath, bus_);
    QCOMPARE(restarted.nightLightOverride(), QStringLiteral("auto"));
    QCOMPARE(restarted.nightLightBrightness(), 75U);
    QVERIFY(restarted.nightLightTwilight());
    auto off = restarted.SetNightLightEnabled(false);
    off.waitForFinished();
    QCOMPARE(off.value(), 5ULL);
    QCOMPARE(restarted.appearanceAutomationSource(), QStringLiteral("night-light"));
    auto reset = restarted.ResetNightLightSettings();
    reset.waitForFinished();
    QCOMPARE(reset.value(), 6ULL);
    QCOMPARE(restarted.nightLightBrightness(), 100U);
    QVERIFY(!restarted.nightLightTwilight());
  }

  void mutatesAppearanceAutomationAndNightLightAsAtomicTuples() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY2(startService(directory.path()), qPrintable(processError_));

    // Name registration precedes initial runtime publication. Finish a
    // round trip before counting signals from the requests under test.
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.revision(), 0ULL);
    QVERIFY(connectPropertiesSignal(false));
    const auto originalActive = readFile(activeFile_);
    const auto originalRecovery = readFile(recoveryFile_);

    const auto expectInvalidAppearance =
        [&proxy](const QString &source, const QString &mode,
                 const uint darkStart, const uint lightStart,
                 const QString &locationSource, const double latitude,
                 const double longitude) {
          auto reply = proxy.SetAppearanceAutomation(source, mode, darkStart,
                                                     lightStart, locationSource,
                                                     true, latitude, longitude);
          reply.waitForFinished();
          QVERIFY(reply.isError());
          QCOMPARE(reply.error().name(),
                   QStringLiteral("org.hyprshelld.Config1.Error."
                                  "InvalidAppearanceAutomation"));
        };
    expectInvalidAppearance(QStringLiteral("system"), QStringLiteral("time"),
                            18U * 60U, 6U * 60U, QStringLiteral("manual"), 0.0,
                            0.0);
    expectInvalidAppearance(QStringLiteral("schedule"), QStringLiteral("solar"),
                            18U * 60U, 6U * 60U, QStringLiteral("manual"), 0.0,
                            0.0);
    expectInvalidAppearance(QStringLiteral("schedule"), QStringLiteral("time"),
                            1440U, 6U * 60U, QStringLiteral("manual"), 0.0,
                            0.0);
    expectInvalidAppearance(QStringLiteral("schedule"), QStringLiteral("time"),
                            6U * 60U, 6U * 60U, QStringLiteral("manual"), 0.0,
                            0.0);
    expectInvalidAppearance(QStringLiteral("schedule"),
                            QStringLiteral("location"), 18U * 60U, 6U * 60U,
                            QStringLiteral("network"), 0.0, 0.0);
    expectInvalidAppearance(QStringLiteral("schedule"),
                            QStringLiteral("location"), 18U * 60U, 6U * 60U,
                            QStringLiteral("manual"), 91.0, 0.0);
    QTest::qWait(50);
    QCOMPARE(signalCount_, 0);
    QCOMPARE(proxy.revision(), 0ULL);
    QCOMPARE(readFile(activeFile_), originalActive);
    QCOMPARE(readFile(recoveryFile_), originalRecovery);

    auto appearance = proxy.SetAppearanceAutomation(
        QStringLiteral("schedule"), QStringLiteral("location"), 19U * 60U,
        6U * 60U + 30U, QStringLiteral("manual"), true, 51.5074, -0.1278);
    appearance.waitForFinished();
    QVERIFY2(!appearance.isError(), qPrintable(appearance.error().message()));
    QCOMPARE(appearance.value(), 1ULL);
    QTRY_VERIFY_WITH_TIMEOUT(signalCount_ >= 1, 1000);
    QCOMPARE(proxy.appearanceAutomationSource(), QStringLiteral("schedule"));
    QCOMPARE(proxy.appearanceScheduleMode(), QStringLiteral("location"));
    QCOMPARE(proxy.appearanceDarkStartMinute(), 19U * 60U);
    QCOMPARE(proxy.appearanceLightStartMinute(), 6U * 60U + 30U);
    QCOMPARE(proxy.appearanceLocationSource(), QStringLiteral("manual"));
    QCOMPARE(proxy.appearanceHasLocation(), true);
    QCOMPARE(proxy.appearanceLatitude(), 51.5074);
    QCOMPARE(proxy.appearanceLongitude(), -0.1278);
    QCOMPARE(proxy.revision(), 1ULL);

    auto appearanceChangeFound = false;
    auto runtimeWithoutRevisionFound = false;
    for (const auto &change : std::as_const(changes_)) {
      if (change.value(QStringLiteral("Revision")).toULongLong() == 1ULL &&
          change.contains(QStringLiteral("AppearanceAutomationSource"))) {
        QCOMPARE(change.size(), 9);
        QCOMPARE(change.value(QStringLiteral("AppearanceAutomationSource"))
                     .toString(),
                 QStringLiteral("schedule"));
        QCOMPARE(change.value(QStringLiteral("AppearanceLatitude")).toDouble(),
                 51.5074);
        appearanceChangeFound = true;
      }
      if (change.contains(QStringLiteral("ScheduledAppearanceMode")) &&
          !change.contains(QStringLiteral("Revision"))) {
        runtimeWithoutRevisionFound = true;
      }
    }
    QVERIFY(appearanceChangeFound);
    QTRY_VERIFY_WITH_TIMEOUT(runtimeWithoutRevisionFound || signalCount_ >= 2,
                             1000);
    if (!runtimeWithoutRevisionFound) {
      for (const auto &change : std::as_const(changes_)) {
        runtimeWithoutRevisionFound =
            runtimeWithoutRevisionFound ||
            (change.contains(QStringLiteral("ScheduledAppearanceMode")) &&
             !change.contains(QStringLiteral("Revision")));
      }
    }
    QVERIFY(runtimeWithoutRevisionFound);

    const auto appearanceObject =
        QJsonDocument::fromJson(readFile(activeFile_))
            .object()
            .value(QStringLiteral("appearanceAutomation"))
            .toObject();
    QCOMPARE(appearanceObject.value(QStringLiteral("source")).toString(),
             QStringLiteral("schedule"));
    const auto appearanceSchedule =
        appearanceObject.value(QStringLiteral("schedule")).toObject();
    QCOMPARE(appearanceSchedule.value(QStringLiteral("mode")).toString(),
             QStringLiteral("location"));
    QCOMPARE(
        appearanceSchedule.value(QStringLiteral("darkStartMinute")).toInteger(),
        19 * 60);
    QCOMPARE(appearanceSchedule.value(QStringLiteral("hasLocation")).toBool(),
             true);

    const auto beforeInvalidNightLight = readFile(activeFile_);
    const auto expectInvalidNightLight = [&proxy](const QString &mode,
                                                  const uint darkStart,
                                                  const uint lightStart,
                                                  const QString &locationSource,
                                                  const double latitude,
                                                  const uint nightTemperature,
                                                  const uint dayTemperature) {
      auto reply = proxy.SetNightLightSettings(
          false, true, mode, darkStart, lightStart, locationSource, true,
          latitude, 0.0, nightTemperature, dayTemperature, true);
      reply.waitForFinished();
      QVERIFY(reply.isError());
      QCOMPARE(reply.error().name(),
               QStringLiteral(
                   "org.hyprshelld.Config1.Error.InvalidNightLightSettings"));
    };
    expectInvalidNightLight(QStringLiteral("solar"), 20U * 60U, 6U * 60U,
                            QStringLiteral("manual"), 0.0, 4000U, 6500U);
    expectInvalidNightLight(QStringLiteral("time"), 20U * 60U, 20U * 60U,
                            QStringLiteral("manual"), 0.0, 4000U, 6500U);
    expectInvalidNightLight(QStringLiteral("location"), 20U * 60U, 6U * 60U,
                            QStringLiteral("network"), 0.0, 4000U, 6500U);
    expectInvalidNightLight(QStringLiteral("location"), 20U * 60U, 6U * 60U,
                            QStringLiteral("manual"), -91.0, 4000U, 6500U);
    expectInvalidNightLight(QStringLiteral("time"), 20U * 60U, 6U * 60U,
                            QStringLiteral("manual"), 0.0, 2499U, 6500U);
    expectInvalidNightLight(QStringLiteral("time"), 20U * 60U, 6U * 60U,
                            QStringLiteral("manual"), 0.0, 6001U, 6500U);
    QTest::qWait(50);
    QCOMPARE(proxy.revision(), 1ULL);
    QCOMPARE(readFile(activeFile_), beforeInvalidNightLight);

    resetSignalCapture();
    auto nightLight = proxy.SetNightLightSettings(
        false, false, QStringLiteral("location"), 21U * 60U, 7U * 60U,
        QStringLiteral("manual"), true, 35.6762, 139.6503, 3300U, 6800U, false);
    nightLight.waitForFinished();
    QVERIFY2(!nightLight.isError(), qPrintable(nightLight.error().message()));
    QCOMPARE(nightLight.value(), 2ULL);
    QTRY_VERIFY_WITH_TIMEOUT(signalCount_ >= 1, 1000);
    QCOMPARE(proxy.nightLightEnabled(), false);
    QCOMPARE(proxy.nightLightAutomatic(), false);
    QCOMPARE(proxy.nightLightScheduleMode(), QStringLiteral("location"));
    QCOMPARE(proxy.nightLightDarkStartMinute(), 21U * 60U);
    QCOMPARE(proxy.nightLightLightStartMinute(), 7U * 60U);
    QCOMPARE(proxy.nightLightLocationSource(), QStringLiteral("manual"));
    QCOMPARE(proxy.nightLightHasLocation(), true);
    QCOMPARE(proxy.nightLightLatitude(), 35.6762);
    QCOMPARE(proxy.nightLightLongitude(), 139.6503);
    QCOMPARE(proxy.nightLightTemperature(), 3300U);
    QCOMPARE(proxy.nightLightDayTemperature(), 6800U);
    QCOMPARE(proxy.nightLightGradual(), false);
    QCOMPARE(proxy.revision(), 2ULL);

    auto nightLightChangeFound = false;
    for (const auto &change : std::as_const(changes_)) {
      if (change.value(QStringLiteral("Revision")).toULongLong() == 2ULL &&
          change.contains(QStringLiteral("NightLightEnabled"))) {
        QCOMPARE(change.size(), 15);
        QCOMPARE(change.value("NightLightBrightness").toUInt(), 100U);
        QCOMPARE(change.value("NightLightTwilight"), QVariant(false));
        QCOMPARE(change.value(QStringLiteral("NightLightTemperature")).toUInt(),
                 3300U);
        QCOMPARE(change.value(QStringLiteral("NightLightLongitude")).toDouble(),
                 139.6503);
        nightLightChangeFound = true;
      }
    }
    QVERIFY(nightLightChangeFound);

    const auto nightLightObject = QJsonDocument::fromJson(readFile(activeFile_))
                                      .object()
                                      .value(QStringLiteral("nightLight"))
                                      .toObject();
    QCOMPARE(nightLightObject.value(QStringLiteral("enabled")).toBool(), false);
    QCOMPARE(nightLightObject.value(QStringLiteral("automatic")).toBool(),
             false);
    QCOMPARE(
        nightLightObject.value(QStringLiteral("nightTemperature")).toInteger(),
        3300);
    QCOMPARE(
        nightLightObject.value(QStringLiteral("dayTemperature")).toInteger(),
        6800);

    stopService();
    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    OrgHyprshelldConfig1Interface restarted(busName, objectPath, bus_);
    QCOMPARE(restarted.revision(), 2ULL);
    QCOMPARE(restarted.appearanceAutomationSource(),
             QStringLiteral("schedule"));
    QCOMPARE(restarted.appearanceLatitude(), 51.5074);
    QCOMPARE(restarted.nightLightAutomatic(), false);
    QCOMPARE(restarted.nightLightTemperature(), 3300U);
    QCOMPARE(restarted.nightLightLongitude(), 139.6503);

    auto resetAppearance = restarted.ResetAppearanceAutomation();
    resetAppearance.waitForFinished();
    QVERIFY2(!resetAppearance.isError(),
             qPrintable(resetAppearance.error().message()));
    QCOMPARE(resetAppearance.value(), 3ULL);
    QCOMPARE(restarted.appearanceAutomationSource(), QStringLiteral("desktop"));
    QCOMPARE(restarted.appearanceScheduleMode(), QStringLiteral("time"));
    QCOMPARE(restarted.appearanceDarkStartMinute(), 18U * 60U);
    QCOMPARE(restarted.appearanceLightStartMinute(), 6U * 60U);
    QCOMPARE(restarted.appearanceHasLocation(), false);

    auto resetNightLight = restarted.ResetNightLightSettings();
    resetNightLight.waitForFinished();
    QVERIFY2(!resetNightLight.isError(),
             qPrintable(resetNightLight.error().message()));
    QCOMPARE(resetNightLight.value(), 4ULL);
    QCOMPARE(restarted.nightLightEnabled(), false);
    QCOMPARE(restarted.nightLightAutomatic(), true);
    QCOMPARE(restarted.nightLightScheduleMode(), QStringLiteral("time"));
    QCOMPARE(restarted.nightLightDarkStartMinute(), 20U * 60U);
    QCOMPARE(restarted.nightLightLightStartMinute(), 6U * 60U);
    QCOMPARE(restarted.nightLightHasLocation(), false);
    QCOMPARE(restarted.nightLightTemperature(), 4000U);
    QCOMPARE(restarted.nightLightDayTemperature(), 6500U);
    QCOMPARE(restarted.nightLightGradual(), true);
    QCOMPARE(restarted.revision(), 4ULL);
  }

  void reportsRestartRecoveryStates() {
    QTemporaryDir recoveredDirectory;
    QVERIFY(recoveredDirectory.isValid());
    QVERIFY2(startService(recoveredDirectory.path()),
             qPrintable(processError_));

    {
      OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
      auto changed = proxy.SetBarHeight(72);
      changed.waitForFinished();
      QVERIFY2(!changed.isError(), qPrintable(changed.error().message()));
      QCOMPARE(changed.value(), 1ULL);
    }

    stopService();
    QVERIFY2(startService(recoveredDirectory.path()),
             qPrintable(processError_));
    {
      OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
      QCOMPARE(proxy.recoveryState(), QStringLiteral("normal"));
      QCOMPARE(proxy.barHeight(), 72U);
      QCOMPARE(proxy.revision(), 1ULL);
    }

    stopService();
    QVERIFY(writeFile(activeFile_, "not json\n"));
    QVERIFY2(startService(recoveredDirectory.path()),
             qPrintable(processError_));
    {
      OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
      QCOMPARE(proxy.recoveryState(), QStringLiteral("recovered"));
      QCOMPARE(proxy.barHeight(), 72U);
      QCOMPARE(proxy.revision(), 1ULL);
    }

    stopService();

    QTemporaryDir defaultedDirectory;
    QVERIFY(defaultedDirectory.isValid());
    const auto defaultedActive =
        defaultedDirectory.path() +
        QStringLiteral("/config/hyprshelld/settings.json");
    QVERIFY(writeFile(defaultedActive, "not json\n"));
    QVERIFY2(startService(defaultedDirectory.path()),
             qPrintable(processError_));

    OrgHyprshelldConfig1Interface defaulted(busName, objectPath, bus_);
    QCOMPARE(defaulted.recoveryState(), QStringLiteral("defaulted"));
    QCOMPARE(defaulted.barHeight(), 46U);
    QCOMPARE(defaulted.revision(), 0ULL);
  }

  void publishesMigratedFormatOneVisualsWithoutAdvancingRevision() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto active =
        directory.path() + QStringLiteral("/config/hyprshelld/settings.json");
    QVERIFY(writeFile(
        active,
        QByteArrayLiteral(
            "{\"formatVersion\":1,\"revision\":\"9\",\"barHeight\":32}\n")));

    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.barHeight(), 32U);
    QCOMPARE(proxy.shellBorderEnabled(), true);
    QCOMPARE(proxy.shellBorderWidth(), 1U);
    QCOMPARE(proxy.shellBorderRadius(), 12U);
    QCOMPARE(proxy.syncHyprlandWindowBorders(), false);
    QCOMPARE(proxy.shellInnerSpacing(), 8U);
    QCOMPARE(proxy.shellOuterSpacing(), 12U);
    QCOMPARE(proxy.syncHyprlandWindowSpacing(), false);
    QCOMPARE(proxy.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(proxy.revision(), 9ULL);
    QCOMPARE(proxy.recoveryState(), QStringLiteral("normal"));

    QCOMPARE(readFile(activeFile_), readFile(recoveryFile_));
    const auto migrated =
        QJsonDocument::fromJson(readFile(activeFile_)).object();
    QCOMPARE(migrated.value(QStringLiteral("formatVersion")).toInteger(), expectedSnapshotVersion);
    QCOMPARE(proxy.launcherFavoriteDesktopIds(), QStringList());
    QCOMPARE(migrated.value(QStringLiteral("revision")).toString(),
             QStringLiteral("9"));
    QCOMPARE(migrated.value(QStringLiteral("shellBorderRadius")).toInteger(),
             12);
    QCOMPARE(
        migrated.value(QStringLiteral("syncHyprlandWindowBorders")).toBool(),
        false);
    QCOMPARE(migrated.value(QStringLiteral("shellInnerSpacing")).toInteger(),
             8);
    QCOMPARE(migrated.value(QStringLiteral("shellOuterSpacing")).toInteger(),
             12);
    QCOMPARE(
        migrated.value(QStringLiteral("syncHyprlandWindowSpacing")).toBool(),
        false);
  }

  void rejectsMutationsAtMaximumRevisionWithoutChangingState() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto active =
        directory.path() + QStringLiteral("/config/hyprshelld/settings.json");
    QVERIFY(writeFile(
        active,
        QByteArrayLiteral(
            "{\"formatVersion\":3,\"revision\":\"18446744073709551615\","
            "\"barHeight\":40,\"shellBorderEnabled\":true,"
            "\"shellBorderWidth\":1,\"shellBorderRadius\":15,"
            "\"syncHyprlandWindowBorders\":true,\"shellInnerSpacing\":8,"
            "\"shellOuterSpacing\":12,\"syncHyprlandWindowSpacing\":true}\n")));

    QVERIFY2(startService(directory.path()), qPrintable(processError_));
    QVERIFY(connectPropertiesSignal());
    OrgHyprshelldConfig1Interface proxy(busName, objectPath, bus_);
    QCOMPARE(proxy.revision(), std::numeric_limits<qulonglong>::max());
    const auto original = readFile(activeFile_);

    auto idempotent = proxy.SetSharedSpacing(8U, 12U, true);
    auto noOpTime = proxy.SetTimePreferences(QStringLiteral("12h"), QString(), false, true);
    noOpTime.waitForFinished();
    QVERIFY(!noOpTime.isError());
    QCOMPARE(noOpTime.value(), std::numeric_limits<qulonglong>::max());
    auto exhaustedTime = proxy.SetTimePreferences(QStringLiteral("24h"), QStringLiteral("de_DE"), true, false);
    exhaustedTime.waitForFinished();
    QVERIFY(exhaustedTime.isError());
    QCOMPARE(exhaustedTime.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    for (const auto &[leadingZero, showPeriod] : {std::pair{true, true}, std::pair{false, false}}) {
      auto exhaustedBoolean = proxy.SetTimePreferences(QStringLiteral("12h"), QString(), leadingZero, showPeriod);
      exhaustedBoolean.waitForFinished();
      QVERIFY(exhaustedBoolean.isError());
      QCOMPARE(exhaustedBoolean.error().name(), QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    }
    QCOMPARE(readFile(activeFile_), original);
    idempotent.waitForFinished();
    QVERIFY2(!idempotent.isError(), qPrintable(idempotent.error().message()));
    QCOMPARE(idempotent.value(), std::numeric_limits<qulonglong>::max());

    auto idempotentAppearance = proxy.SetAppearanceMode(QStringLiteral("dark"));
    idempotentAppearance.waitForFinished();
    QVERIFY2(!idempotentAppearance.isError(),
             qPrintable(idempotentAppearance.error().message()));
    QCOMPARE(idempotentAppearance.value(),
             std::numeric_limits<qulonglong>::max());

    auto idempotentFavorites =
        proxy.SetLauncherFavoriteDesktopIds(QStringList());
    idempotentFavorites.waitForFinished();
    QVERIFY2(!idempotentFavorites.isError(),
             qPrintable(idempotentFavorites.error().message()));
    QCOMPARE(idempotentFavorites.value(),
             std::numeric_limits<qulonglong>::max());

    auto idempotentSearchExperience =
        proxy.SetSearchExperience(QStringLiteral("full-launcher"), true, true,
                                  QStringLiteral("duckduckgo"));
    idempotentSearchExperience.waitForFinished();
    QVERIFY2(!idempotentSearchExperience.isError(),
             qPrintable(idempotentSearchExperience.error().message()));
    QCOMPARE(idempotentSearchExperience.value(),
             std::numeric_limits<qulonglong>::max());

    auto idempotentSearchFilesystem = proxy.SetSearchFilesystem(
        false, HyprShelld::SearchFilesystemRoots(), false, false, false, false);
    idempotentSearchFilesystem.waitForFinished();
    QVERIFY2(!idempotentSearchFilesystem.isError(),
             qPrintable(idempotentSearchFilesystem.error().message()));
    QCOMPARE(idempotentSearchFilesystem.value(),
             std::numeric_limits<qulonglong>::max());

    auto failed = proxy.SetSharedSpacing(0U, 32U, false);
    failed.waitForFinished();
    QVERIFY(failed.isError());
    QCOMPARE(failed.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(failed.error().message().contains(QStringLiteral("exhausted")));

    auto failedAppearance = proxy.SetAppearanceMode(QStringLiteral("light"));
    failedAppearance.waitForFinished();
    QVERIFY(failedAppearance.isError());
    QCOMPARE(failedAppearance.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(failedAppearance.error().message().contains(
        QStringLiteral("exhausted")));

    auto failedFavorites = proxy.SetLauncherFavoriteDesktopIds(
        QStringList{QStringLiteral("missing.desktop")});
    failedFavorites.waitForFinished();
    QVERIFY(failedFavorites.isError());
    QCOMPARE(failedFavorites.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(failedFavorites.error().message().contains(
        QStringLiteral("exhausted")));

    auto failedSearchExperience = proxy.SetSearchExperience(
        QStringLiteral("search-bar"), false, true, QStringLiteral("qwant"));
    failedSearchExperience.waitForFinished();
    QVERIFY(failedSearchExperience.isError());
    QCOMPARE(failedSearchExperience.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(failedSearchExperience.error().message().contains(
        QStringLiteral("exhausted")));

    auto failedSearchFilesystem = proxy.SetSearchFilesystem(
        true,
        HyprShelld::SearchFilesystemRoots{{
            .path = QStringLiteral("/home/example/Documents"),
        }},
        false, false, false, false);
    failedSearchFilesystem.waitForFinished();
    QVERIFY(failedSearchFilesystem.isError());
    QCOMPARE(failedSearchFilesystem.error().name(),
             QStringLiteral("org.hyprshelld.Config1.Error.PersistenceFailed"));
    QVERIFY(failedSearchFilesystem.error().message().contains(
        QStringLiteral("exhausted")));
    QTest::qWait(50);
    QCOMPARE(signalCount_, 0);
    QCOMPARE(proxy.shellInnerSpacing(), 8U);
    QCOMPARE(proxy.shellOuterSpacing(), 12U);
    QCOMPARE(proxy.syncHyprlandWindowSpacing(), true);
    QCOMPARE(proxy.appearanceMode(), QStringLiteral("dark"));
    QCOMPARE(proxy.launcherFavoriteDesktopIds(), QStringList());
    QCOMPARE(proxy.searchDefaultSurfaceMode(), QStringLiteral("full-launcher"));
    QCOMPARE(proxy.searchFilesystemRoots(),
             HyprShelld::SearchFilesystemRoots());
    QCOMPARE(proxy.revision(), std::numeric_limits<qulonglong>::max());
    QCOMPARE(readFile(activeFile_), original);
  }

  void propertiesChanged(const QString &changedInterface,
                         const QVariantMap &changed,
                         const QStringList &invalidated,
                         const QDBusMessage &message) {
    if (message.service() != signalOwner_ || changedInterface != interfaceName) {
      return;
    }
    if (persistedSignalsOnly_ && !changed.contains(QStringLiteral("Revision")))
      return;

    ++signalCount_;
    lastChanged_ = changed;
    changes_.append(changed);
    lastInvalidated_ = invalidated;
    bytesSeenAtSignal_ = readFile(activeFile_);
  }

private:
  bool startService(const QString &root) {
    return launchService(root) && waitForService();
  }

  bool launchService(const QString &root) {
    stopService();
    resetSignalCapture();
    processError_.clear();

    const auto configHome = root + QStringLiteral("/config");
    const auto stateHome = root + QStringLiteral("/state");
    activeFile_ = configHome + QStringLiteral("/hyprshelld/settings.json");
    recoveryFile_ =
        stateHome + QStringLiteral("/hyprshelld/settings.last-good.json");

    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"), configHome);
    environment.insert(QStringLiteral("XDG_STATE_HOME"), stateHome);
    environment.insert(QStringLiteral("DBUS_SYSTEM_BUS_ADDRESS"),
                       environment.value(QStringLiteral("DBUS_SESSION_BUS_ADDRESS")));
    environment.insert(QStringLiteral("XDG_DATA_HOME"), root + QStringLiteral("/data"));
    environment.insert(QStringLiteral("XDG_CACHE_HOME"), root + QStringLiteral("/cache"));
    const auto runtime = root + QStringLiteral("/runtime");
    if (!QDir().mkpath(runtime) ||
        !QFile::setPermissions(runtime, QFileDevice::ReadOwner |
                              QFileDevice::WriteOwner | QFileDevice::ExeOwner)) {
      processError_ = QStringLiteral("Cannot create private test runtime");
      return false;
    }
    environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime);

    process_.setProcessEnvironment(environment);
    process_.setProgram(executable_);
    process_.setProcessChannelMode(QProcess::MergedChannels);
    process_.start();
    if (!process_.waitForStarted(3000)) {
      processError_ = process_.errorString();
      return false;
    }
    return true;
  }

  bool waitForService() {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 5000) {
      if (process_.state() == QProcess::NotRunning) {
        processError_ = QString::fromUtf8(process_.readAll());
        return false;
      }

      const auto registered = bus_.interface()->isServiceRegistered(busName);
      if (registered.isValid() && registered.value()) {
        return true;
      }
      QTest::qWait(20);
    }

    processError_ = QStringLiteral("Timed out waiting for Config1 service");
    return false;
  }

  void stopService() {
    signalOwner_.clear();
    bus_.disconnect(busName, objectPath, propertiesInterface,
                    QStringLiteral("PropertiesChanged"), this,
                    SLOT(propertiesChanged(QString, QVariantMap, QStringList, QDBusMessage)));

    if (process_.state() != QProcess::NotRunning) {
      process_.terminate();
      if (!process_.waitForFinished(3000)) {
        process_.kill();
        process_.waitForFinished(3000);
      }
    }

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 1000) {
      const auto registered = bus_.interface()->isServiceRegistered(busName);
      if (!registered.isValid() || !registered.value()) {
        break;
      }
      QTest::qWait(10);
    }
  }

  // Runtime appearance discovery can finish after Config1 is exported. Most tests count durable writes.
  bool connectPropertiesSignal(const bool persistedOnly = true) {
    const auto owner = bus_.interface()->serviceOwner(busName);
    if (!owner.isValid() || owner.value().isEmpty())
      return false;
    signalOwner_ = owner.value();
    persistedSignalsOnly_ = persistedOnly;
    return bus_.connect(
        busName, objectPath, propertiesInterface,
        QStringLiteral("PropertiesChanged"), this,
        SLOT(propertiesChanged(QString, QVariantMap, QStringList, QDBusMessage)));
  }

  void resetSignalCapture() {
    signalCount_ = 0;
    lastChanged_.clear();
    changes_.clear();
    lastInvalidated_.clear();
    bytesSeenAtSignal_.clear();
  }

  QString executable_;
  QString contractPath_;
  QString activeFile_;
  QString recoveryFile_;
  QString processError_;
  QProcess process_;
  QDBusConnection bus_ = QDBusConnection::sessionBus();
  QString signalOwner_;
  int signalCount_ = 0;
  bool persistedSignalsOnly_ = false;
  QVariantMap lastChanged_;
  QList<QVariantMap> changes_;
  QStringList lastInvalidated_;
  QByteArray bytesSeenAtSignal_;
};

QTEST_GUILESS_MAIN(ConfigdDbusTest)

#include "configd_dbus_test.moc"
