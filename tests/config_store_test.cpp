#include "config_store.h"

#include "config/launcher_favorites.h"
#include "config/search_settings.h"
#include "config/time_preferences.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <unistd.h>

using HyprShelld::ConfigPaths;
using HyprShelld::ConfigRecoveryState;
using HyprShelld::ConfigState;
using HyprShelld::ConfigStore;
using HyprShelld::LegacyWorkspaceSettings;
using HyprShelld::SearchExperienceConfig;
using HyprShelld::SearchFilesystemConfig;
using HyprShelld::SearchFilesystemInputSizeMiB;
using HyprShelld::SearchFilesystemRoot;
using HyprShelld::SearchFilesystemRoots;

namespace {

constexpr int currentConfigFormatVersion = 45;

QByteArray futureSnapshot() {
  const QJsonObject snapshot{
      {QStringLiteral("formatVersion"), currentConfigFormatVersion + 1},
      {QStringLiteral("revision"), QStringLiteral("9")},
      {QStringLiteral("barHeight"), 80}};
  return QJsonDocument(snapshot).toJson();
}

ConfigPaths pathsFor(const QString &root) {
  return {
      .activeFile = root + QStringLiteral("/config/hyprshelld/settings.json"),
      .recoveryFile =
          root + QStringLiteral("/state/hyprshelld/settings.last-good.json"),
  };
}

ConfigState freshState() {
  ConfigState state;
  state.timeHourCycle = HyprShelld::TimePreferences::systemHourCycle();
  return state;
}

QByteArray readFile(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {};
  }
  return file.readAll();
}

QStringList backups(const QString &path) {
  QStringList result;
  for (const auto &file : QFileInfo(path).absoluteDir().entryInfoList(
           {"settings.damaged-*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Name))
    result.append(file.absoluteFilePath());
  return result;
}

bool writeFile(const QString &path, const QByteArray &data) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile file(path);
  return file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
         file.write(data) == data.size();
}

QByteArray snapshotWithWorkspace(const QByteArray &workspace,
                                 quint32 height = 40) {
  return QByteArrayLiteral(
             "{\"formatVersion\":1,\"revision\":\"7\",\"barHeight\":") +
         QByteArray::number(height) +
         QByteArrayLiteral(",\"workspaceSwitcher\":") + workspace +
         QByteArrayLiteral("}\n");
}

ConfigState migratedFormatOneState(const quint32 height,
                                   const quint64 revision = 7) {
  ConfigState state;
  state.barHeight = height;
  state.shellBorderEnabled = true;
  state.shellBorderWidth = 1;
  state.shellBorderRadius = std::min(16U, height * 3U / 8U);
  state.syncHyprlandWindowBorders = false;
  state.shellInnerSpacing = 8;
  state.shellOuterSpacing = 12;
  state.syncHyprlandWindowSpacing = false;
  state.revision = revision;
  return state;
}

} // namespace

class ConfigStoreTest final : public QObject {
  Q_OBJECT

private slots:
  void version23PreservesSettingsWithHistoryOptedOut() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.frameInnerRadius = 34;
    saved.revision = 9007199254740993ULL;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert(QStringLiteral("formatVersion"), 23);
    old.remove(QStringLiteral("notificationHistoryEnabled"));
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));
    QVERIFY(writeFile(paths.recoveryFile, QJsonDocument(old).toJson()));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, saved);
    const auto current = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(current.value(QStringLiteral("notificationHistoryEnabled")), QJsonValue(false));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void version22MigratesWithDefaultRadiusAndPreservesRailAndRevision() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto original = initial.state;
    original.frameRailThickness = 66;
    original.connectedFrameEnabled = true;
    original.dockEnabled = true;
    original.barAttachmentMode = QStringLiteral("always-attached");
    original.revision = 9007199254740993ULL;
    QString error;
    QVERIFY2(store.persist(initial.state, original, std::nullopt, error), qPrintable(error));
    auto legacy = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    legacy.insert(QStringLiteral("formatVersion"), 22);
    legacy.remove(QStringLiteral("frameInnerRadius"));
    const auto bytes = QJsonDocument(legacy).toJson();
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));

    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, original);
    const auto canonical = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(canonical.value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(canonical.value(QStringLiteral("frameInnerRadius")), QJsonValue(19));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void oldProfilesNeverEnableAutomaticTimeZones() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto fresh = store.load();
    QVERIFY(fresh.success);
    QVERIFY(!fresh.state.automaticTimeZone);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert("formatVersion", 36);
    old.insert("automaticTimeZone", true);
    old.insert("standaloneBarVisibilityMode", "auto-hide");
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QVERIFY(!migrated.state.automaticTimeZone);
    QCOMPARE(migrated.state.standaloneBarVisibilityMode, QStringLiteral("auto-hide"));
    const auto current = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(current.value("automaticTimeZone"), QJsonValue(false));
    QCOMPARE(current.value("formatVersion").toInt(), currentConfigFormatVersion);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void version37KeepsAutomaticTimeZoneWithoutEnablingTimeFormatSharing_data() {
    QTest::addColumn<bool>("extraField");
    QTest::newRow("original") << false;
    QTest::newRow("unrecognized-extension") << true;
  }

  void version37KeepsAutomaticTimeZoneWithoutEnablingTimeFormatSharing() {
    QFETCH(bool, extraField);
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert("formatVersion", 37);
    old.insert("automaticTimeZone", true);
    old.insert("timeHourCycle", "24h");
    old.insert("revision", "9007199254740993");
    if (extraField)
      old.insert("timeFormatSharing", true);
    else
      old.remove("timeFormatSharing");
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QVERIFY(migrated.state.automaticTimeZone);
    QVERIFY(!migrated.state.timeFormatSharing);
    QCOMPARE(migrated.state.timeHourCycle, QStringLiteral("24h"));
    QCOMPARE(migrated.state.revision, 9007199254740993ULL);
    const auto current = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(current.value("formatVersion").toInt(), currentConfigFormatVersion);
    QCOMPARE(current.value("timeFormatSharing"), QJsonValue(false));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void version38AddsSimpleControlsWithoutChangingSavedPreferences() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    auto original = store.load();
    QVERIFY(original.success);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert("formatVersion", 38);
    old.remove("controlStyle");
    old.insert("timeFormatSharing", true);
    old.insert("appearanceMode", "light");
    old.insert("revision", "9007199254740993");
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    original.state.timeFormatSharing = true;
    original.state.appearanceMode = QStringLiteral("light");
    original.state.revision = 9007199254740993ULL;
    QCOMPARE(migrated.state, original.state);
    const auto current = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(current.value("formatVersion").toInt(), currentConfigFormatVersion);
    QCOMPARE(current.value("controlStyle").toString(), QStringLiteral("simple"));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void version39AddsTrayDefaultsAndPreservesOtherSettings() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    auto original = store.load();
    QVERIFY(original.success);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert("formatVersion", 39);
    old.remove("tray");
    old.insert("controlStyle", "structured");
    old.insert("timeFormatSharing", true);
    old.insert("dockPinnedDesktopIds", QJsonArray{"org.example.Mail.desktop"});
    old.insert("revision", "9007199254740993");
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.recoveryState, ConfigRecoveryState::Normal);
    original.state.controlStyle = QStringLiteral("structured");
    original.state.timeFormatSharing = true;
    original.state.dockPinnedDesktopIds = {QStringLiteral("org.example.Mail.desktop")};
    original.state.revision = 9007199254740993ULL;
    QCOMPARE(migrated.state, original.state);
    const auto current = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(current.value("formatVersion").toInt(), currentConfigFormatVersion);
    QCOMPARE(current.value("tray").toObject(), (QJsonObject{
        {"visibleLimit", 0}, {"iconSpacing", 8}, {"expansion", "popup"},
        {"tint", "none"}, {"tintStrength", 70}, {"order", QJsonArray{}}, {"hidden", QJsonArray{}}
    }));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void trayPreferencesRejectDamagedSnapshotsAndInvalidWrites() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.tray = {.visibleLimit = 20, .iconSpacing = 0, .expansion = "inline",
                  .tint = "secondary", .tintStrength = 100,
                  .order = {"Mail", "mail", "Cloud Drive"}, .hidden = {"Cloud Drive"}};
    ++saved.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, saved);
    const auto bytes = readFile(paths.activeFile);
    const auto expected = QJsonDocument::fromJson(bytes).object();
    const QList<QPair<QString, QJsonValue>> invalidFields{
        {"visibleLimit", -1}, {"visibleLimit", 21}, {"visibleLimit", 4294967296LL},
        {"iconSpacing", 7.5}, {"iconSpacing", true}, {"iconSpacing", 21},
        {"expansion", "unknown"}, {"tint", "custom"}, {"tintStrength", 101},
        {"tintStrength", QJsonValue::Undefined}, {"order", "Mail"}, {"order", QJsonArray{1}},
        {"order", QJsonArray{"Mail", "Mail"}}, {"hidden", QJsonArray{""}},
        {"hidden", QJsonArray{" Mail"}}, {"hidden", QJsonArray{"A\nB"}},
        {"hidden", QJsonArray{QStringLiteral("Mail\u202e")}},
        {"hidden", QJsonArray{QStringLiteral("Mail\U000e0001")}},
        {"hidden", QJsonArray{QString(257, u'x')}}, {"unknown", true}
    };
    for (const auto &[field, value] : invalidFields) {
      auto damaged = expected;
      auto tray = damaged.value("tray").toObject();
      tray.insert(field, value);
      damaged.insert("tray", tray);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(damaged).toJson()));
      const auto loaded = store.load();
      QVERIFY2(loaded.success, qPrintable(loaded.error));
      QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(loaded.state, saved);
      QCOMPARE(readFile(paths.activeFile), bytes);
    }
    auto invalid = saved;
    ++invalid.revision;
    invalid.tray.hidden.append("Cloud Drive");
    QVERIFY(!store.persist(saved, invalid, std::nullopt, error));
    QVERIFY(!store.persist(invalid, saved, std::nullopt, error));
    QVERIFY(!store.retireLegacyWorkspaceSettings(invalid, error));
    invalid.tray = saved.tray;
    invalid.tray.tintStrength = 101;
    QVERIFY(!store.persist(saved, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), bytes);
    QCOMPARE(readFile(paths.recoveryFile), bytes);
  }

  void trayIdListsAreIndependentlyBounded() {
    QTemporaryDir directory;
    const ConfigStore store(pathsFor(directory.path()));
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto full = initial.state;
    for (int i = 0; i < 256; ++i) {
      const auto id = QString::number(i).rightJustified(256, u'界');
      full.tray.order.append(id);
      full.tray.hidden.prepend(id);
    }
    ++full.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, full, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, full);
    auto extra = full;
    ++extra.revision;
    extra.tray.hidden.append("extra");
    QVERIFY(!store.persist(full, extra, std::nullopt, error));
    extra.tray.hidden = {};
    extra.tray.order.append("extra");
    QVERIFY(!store.persist(full, extra, std::nullopt, error));
    QCOMPARE(store.load().state, full);
  }

  void controlStyleRejectsInvalidWritesAndRecoversLastGoodChoice() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.controlStyle = QStringLiteral("precise");
    ++saved.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, saved);
    const auto bytes = readFile(paths.activeFile);
    auto invalid = saved;
    invalid.controlStyle = QStringLiteral("Fluid");
    ++invalid.revision;
    QVERIFY(!store.persist(saved, invalid, std::nullopt, error));
    QVERIFY(!store.retireLegacyWorkspaceSettings(invalid, error));
    QCOMPARE(readFile(paths.activeFile), bytes);
    QCOMPARE(readFile(paths.recoveryFile), bytes);
    for (const auto &value : {QJsonValue("unknown"), QJsonValue(1), QJsonValue(QJsonValue::Undefined)}) {
      auto profile = QJsonDocument::fromJson(bytes).object();
      profile.insert("controlStyle", value);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(profile).toJson()));
      const auto recovered = store.load();
      QVERIFY2(recovered.success, qPrintable(recovered.error));
      QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(recovered.state, saved);
      QCOMPARE(readFile(paths.activeFile), bytes);
    }
  }

  void version44PreservesAppearanceWithApplicationThemesDisabled() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    auto original = store.load();
    QVERIFY(original.success);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert("formatVersion", 44);
    old.remove("applicationThemesEnabled");
    old.insert("appearanceMode", "light");
    old.insert("mapProvider", "apple");
    old.insert("revision", "9007199254740993");
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));
    QVERIFY(writeFile(paths.recoveryFile, QJsonDocument(old).toJson()));

    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    original.state.appearanceMode = QStringLiteral("light");
    original.state.mapProvider = QStringLiteral("apple");
    original.state.revision = 9007199254740993ULL;
    QCOMPARE(migrated.state, original.state);
    const auto current = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(current.value("applicationThemesEnabled"), QJsonValue(false));
    QCOMPARE(current.value("formatVersion").toInt(), currentConfigFormatVersion);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void applicationThemesRequireSavedBooleanConsent() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    QVERIFY(!initial.state.applicationThemesEnabled);
    auto saved = initial.state;
    saved.applicationThemesEnabled = true;
    ++saved.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, saved);
    const auto bytes = readFile(paths.activeFile);
    auto profile = QJsonDocument::fromJson(bytes).object();
    QCOMPARE(profile.value("applicationThemesEnabled"), QJsonValue(true));
    for (const auto &value : {QJsonValue("true"), QJsonValue(1), QJsonValue(QJsonValue::Undefined)}) {
      profile.insert("applicationThemesEnabled", value);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(profile).toJson()));
      const auto recovered = store.load();
      QVERIFY2(recovered.success, qPrintable(recovered.error));
      QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(recovered.state, saved);
      QCOMPARE(readFile(paths.activeFile), bytes);
    }
    const auto damaged = QJsonDocument(profile).toJson();
    QVERIFY(writeFile(paths.activeFile, damaged));
    QVERIFY(writeFile(paths.recoveryFile, damaged));
    const auto reset = store.load();
    QVERIFY2(reset.success, qPrintable(reset.error));
    QCOMPARE(reset.recoveryState, ConfigRecoveryState::Defaulted);
    QVERIFY(!reset.state.applicationThemesEnabled);
  }

  void version43StartsWithNoChosenMapProvider() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    auto original = store.load();
    QVERIFY(original.success);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert("formatVersion", 43);
    old.remove("mapProvider");
    old.insert("controlStyle", "structured");
    old.insert("revision", "9007199254740993");
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    original.state.controlStyle = QStringLiteral("structured");
    original.state.revision = 9007199254740993ULL;
    QCOMPARE(migrated.state, original.state);
    const auto current = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(current.value("formatVersion").toInt(), currentConfigFormatVersion);
    QCOMPARE(current.value("mapProvider").toString(), QStringLiteral("ask"));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void mapProviderRejectsInvalidWritesAndRecoversLastGoodChoice() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.mapProvider = QStringLiteral("apple");
    ++saved.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, saved);
    const auto bytes = readFile(paths.activeFile);
    auto invalid = saved;
    invalid.mapProvider = QStringLiteral("Apple");
    ++invalid.revision;
    QVERIFY(!store.persist(saved, invalid, std::nullopt, error));
    QVERIFY(!store.retireLegacyWorkspaceSettings(invalid, error));
    QCOMPARE(readFile(paths.activeFile), bytes);
    QCOMPARE(readFile(paths.recoveryFile), bytes);
    for (const auto &value : {QJsonValue("unknown"), QJsonValue(1), QJsonValue(QJsonValue::Undefined)}) {
      auto profile = QJsonDocument::fromJson(bytes).object();
      profile.insert("mapProvider", value);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(profile).toJson()));
      const auto recovered = store.load();
      QVERIFY2(recovered.success, qPrintable(recovered.error));
      QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(recovered.state, saved);
      QCOMPARE(readFile(paths.activeFile), bytes);
    }
  }

  void timeFormatSharingRequiresABooleanAndRecoversSavedConsent() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    QVERIFY(!initial.state.timeFormatSharing);
    auto saved = initial.state;
    saved.timeFormatSharing = true;
    ++saved.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, saved);
    auto profile = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(profile.value("timeFormatSharing"), QJsonValue(true));
    for (const auto &value : {QJsonValue("true"), QJsonValue(1), QJsonValue(QJsonValue::Undefined)}) {
      profile.insert("timeFormatSharing", value);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(profile).toJson()));
      const auto recovered = store.load();
      QVERIFY2(recovered.success, qPrintable(recovered.error));
      QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(recovered.state, saved);
      QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    }
    auto disabled = saved;
    disabled.timeFormatSharing = false;
    ++disabled.revision;
    QVERIFY2(store.persist(saved, disabled, std::nullopt, error), qPrintable(error));
    QVERIFY(writeFile(paths.activeFile, "broken"));
    const auto recovered = store.load();
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(recovered.state, disabled);
  }

  void version26MigratesWithoutAddingADockPin() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    auto profile = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    const auto favorite = QStringLiteral("mail.desktop");
    profile.insert(QStringLiteral("formatVersion"), 26);
    profile.insert(QStringLiteral("revision"), QStringLiteral("9007199254740993"));
    profile.insert(QStringLiteral("standaloneBarOutput"), QStringLiteral("DP-1"));
    profile.insert(QStringLiteral("launcherFavoriteDesktopIds"), QJsonArray{favorite});
    profile.insert(QStringLiteral("dockEnabled"), true);
    profile.remove(QStringLiteral("dockPinnedDesktopIds"));
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(profile).toJson()));
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.state.revision, 9007199254740993ULL);
    QVERIFY(loaded.state.dockPinnedDesktopIds.isEmpty());
    QCOMPARE(loaded.state.standaloneBarOutput, QStringLiteral("DP-1"));
    QCOMPARE(loaded.state.launcherFavoriteDesktopIds, QStringList{favorite});
    QVERIFY(loaded.state.dockEnabled);
    const auto migrated = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(migrated.value(QStringLiteral("dockPinnedDesktopIds")), QJsonValue(QJsonArray{}));
    QCOMPARE(migrated.value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void version27MigratesTheExistingPin_data() {
    QTest::addColumn<QString>("legacyPin");
    QTest::newRow("empty") << QString();
    QTest::newRow("pinned") << QStringLiteral("org.example.Editor.desktop");
  }

  void version27MigratesTheExistingPin() {
    QFETCH(QString, legacyPin);
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.remove(QStringLiteral("dockPinnedDesktopIds"));
    old.insert(QStringLiteral("dockPinnedDesktopId"), legacyPin);
    old.insert(QStringLiteral("formatVersion"), 27);
    old.insert(QStringLiteral("revision"), QStringLiteral("9007199254740993"));
    const auto bytes = QJsonDocument(old).toJson();
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    const QStringList expected = legacyPin.isEmpty() ? QStringList{} : QStringList{legacyPin};
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.state.dockPinnedDesktopIds, expected);
    QCOMPARE(loaded.state.revision, 9007199254740993ULL);
    const auto canonical = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(canonical.value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(canonical.value(QStringLiteral("dockPinnedDesktopIds")), QJsonValue(QJsonArray::fromStringList(expected)));
    QVERIFY(!canonical.contains(QStringLiteral("dockPinnedDesktopId")));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void version28PreservesOrderedPinsAndDefaultsDockIconSize() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    const QStringList pins{"second.desktop", "third.desktop", "first.desktop"};
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert(QStringLiteral("formatVersion"), 28);
    old.insert(QStringLiteral("revision"), QStringLiteral("9007199254740993"));
    old.insert(QStringLiteral("dockEnabled"), true);
    old.insert(QStringLiteral("dockPinnedDesktopIds"), QJsonArray::fromStringList(pins));
    old.remove(QStringLiteral("dockIconSize"));
    const auto bytes = QJsonDocument(old).toJson();
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));

    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state.revision, 9007199254740993ULL);
    QVERIFY(migrated.state.dockEnabled);
    QCOMPARE(migrated.state.dockPinnedDesktopIds, pins);
    QCOMPARE(migrated.state.dockIconSize, 48U);
    const auto canonical = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(canonical.value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(canonical.value(QStringLiteral("dockIconSize")), QJsonValue(48));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void version29AddsSpacingAndPreservesSizePinsAndRevision() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    const QStringList pins{"third.desktop", "second.desktop", "first.desktop"};
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert(QStringLiteral("formatVersion"), 29);
    old.insert(QStringLiteral("revision"), QStringLiteral("9007199254740993"));
    old.insert(QStringLiteral("dockIconSize"), 57);
    old.insert(QStringLiteral("dockPinnedDesktopIds"), QJsonArray::fromStringList(pins));
    old.remove(QStringLiteral("dockItemSpacing"));
    const auto bytes = QJsonDocument(old).toJson();
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));

    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state.dockItemSpacing, 13U);
    QCOMPARE(migrated.state.dockIconSize, 57U);
    QCOMPARE(migrated.state.dockPinnedDesktopIds, pins);
    QCOMPARE(migrated.state.revision, 9007199254740993ULL);
    const auto canonical = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(canonical.value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(canonical.value(QStringLiteral("dockItemSpacing")), QJsonValue(13));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void invalidDockSpacingRecoversLastGoodZeroAndPreservesOtherPreferences() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.dockItemSpacing = 0;
    saved.dockIconSize = 80;
    saved.dockPinnedDesktopIds = {QStringLiteral("mail.desktop"), QStringLiteral("files.desktop")};
    ++saved.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    const auto good = readFile(paths.activeFile);
    for (const auto &value : {QJsonValue(-1), QJsonValue(33), QJsonValue(0.5), QJsonValue("0"),
                              QJsonValue(false), QJsonValue(QJsonValue::Undefined)}) {
      auto broken = QJsonDocument::fromJson(good).object();
      broken.insert(QStringLiteral("dockItemSpacing"), value);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(broken).toJson()));
      const auto restored = store.load();
      QCOMPARE(restored.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(restored.state, saved);
    }
    auto invalid = saved;
    invalid.dockItemSpacing = 33;
    QVERIFY(!store.persist(saved, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), good);
    QCOMPARE(readFile(paths.recoveryFile), good);
  }

  void damagedDockIconSizeRestoresTheSavedSizeAndPinOrder() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.dockIconSize = 68;
    saved.dockPinnedDesktopIds = {QStringLiteral("files.desktop"), QStringLiteral("mail.desktop")};
    ++saved.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    const auto good = readFile(paths.activeFile);
    for (const auto &value : {QJsonValue("60"), QJsonValue(42.5), QJsonValue(23), QJsonValue(97),
                              QJsonValue(QJsonValue::Undefined)}) {
      auto damaged = QJsonDocument::fromJson(good).object();
      damaged.insert(QStringLiteral("dockIconSize"), value);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(damaged).toJson()));
      const auto restored = store.load();
      QCOMPARE(restored.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(restored.state, saved);
    }
    auto invalid = saved;
    invalid.dockIconSize = 97;
    QVERIFY(!store.persist(saved, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), good);
    QCOMPARE(readFile(paths.recoveryFile), good);
  }

  void malformedDockPinsRecoverPreviousOrder() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto first = store.load();
    QVERIFY(first.success);
    auto pinned = first.state;
    for (int index = 0; index < 64; ++index)
      pinned.dockPinnedDesktopIds.append(QStringLiteral("fixture-%1.desktop").arg(index));
    ++pinned.revision;
    QString error;
    QVERIFY2(store.persist(first.state, pinned, std::nullopt, error), qPrintable(error));
    const auto good = readFile(paths.activeFile);
    const auto app = QStringLiteral("mail.desktop");
    for (const auto &invalid : {QJsonValue(true), QJsonValue(QJsonArray{true}), QJsonValue(QJsonArray{""}),
                                QJsonValue(QJsonArray{app, app}), QJsonValue(QJsonArray{"/tmp/Notes.desktop"}),
                                QJsonValue(QJsonArray::fromStringList(pinned.dockPinnedDesktopIds + QStringList{app})),
                                QJsonValue(QJsonValue::Undefined)}) {
      auto broken = QJsonDocument::fromJson(good).object();
      broken.insert(QStringLiteral("dockPinnedDesktopIds"), invalid);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(broken).toJson()));
      const auto restored = store.load();
      QCOMPARE(restored.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(restored.state, pinned);
    }
  }

  void version25MigratesToAllBarOutputsAndPreservesPrivacyAndRevision() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert(QStringLiteral("formatVersion"), 25);
    old.insert(QStringLiteral("revision"), QStringLiteral("9007199254740993"));
    old.insert(QStringLiteral("hideLockScreenNotifications"), false);
    old.remove(QStringLiteral("standaloneBarOutput"));
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state.standaloneBarOutput, QString());
    QCOMPARE(migrated.state.revision, 9007199254740993ULL);
    QVERIFY(!migrated.state.hideLockScreenNotifications);
    const auto active = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(active.value(QStringLiteral("standaloneBarOutput")), QJsonValue(QStringLiteral("")));
    QCOMPARE(active.value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void migratingDisplayPreferencesPreservesAssignmentsAndRevision_data() {
    QTest::addColumn<int>("version");
    QTest::newRow("before-standalone-dock") << 30;
    QTest::newRow("before-frame-display") << 31;
    QTest::newRow("before-dock-edge") << 32;
  }

  void migratingDisplayPreferencesPreservesAssignmentsAndRevision() {
    QFETCH(int, version);
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.standaloneBarOutput = QStringLiteral("eDP-1");
    if (version >= 31) saved.standaloneDockOutput = QStringLiteral("HDMI-A-1");
    if (version >= 32) saved.connectedFrameOutput = QStringLiteral("DP-4");
    saved.frameRailThickness = 20;
    saved.frameInnerRadius = 12;
    saved.dockEnabled = true;
    saved.connectedFrameEnabled = true;
    saved.dockItemSpacing = 0;
    saved.dockIconSize = 64;
    saved.dockPinnedDesktopIds = {QStringLiteral("mail.desktop"), QStringLiteral("files.desktop")};
    saved.revision = 9007199254740993ULL;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert(QStringLiteral("formatVersion"), version);
    if (version < 31) old.remove(QStringLiteral("standaloneDockOutput"));
    if (version < 32) old.remove(QStringLiteral("connectedFrameOutput"));
    old.remove(QStringLiteral("standaloneDockEdge"));
    const auto bytes = QJsonDocument(old).toJson();
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, saved);
    const auto canonical = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(canonical.value(QStringLiteral("standaloneDockOutput")), QJsonValue(saved.standaloneDockOutput));
    QCOMPARE(canonical.value(QStringLiteral("connectedFrameOutput")), QJsonValue(saved.connectedFrameOutput));
    QCOMPARE(canonical.value(QStringLiteral("standaloneDockEdge")).toString(), QStringLiteral("bottom"));
    QCOMPARE(canonical.value(QStringLiteral("formatVersion")), QJsonValue(currentConfigFormatVersion));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void standaloneBarVisibilityMigratesAndRecovers_data() {
    QTest::addColumn<int>("version");
    QTest::addColumn<bool>("autoHide");
    QTest::newRow("before-auto-hide") << 34 << false;
    QTest::newRow("bool-disabled") << 35 << false;
    QTest::newRow("bool-enabled") << 35 << true;
  }

  void standaloneBarVisibilityMigratesAndRecovers() {
    QFETCH(int, version);
    QFETCH(bool, autoHide);
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.standaloneBarEdge = QStringLiteral("left");
    saved.dockVisibilityMode = QStringLiteral("auto-hide");
    saved.revision = 42;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    auto legacy = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    legacy.insert(QStringLiteral("formatVersion"), version);
    legacy.remove(QStringLiteral("standaloneBarVisibilityMode"));
    if (version == 35)
      legacy.insert(QStringLiteral("standaloneBarAutoHide"), autoHide);
    const auto bytes = QJsonDocument(legacy).toJson();
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    saved.standaloneBarVisibilityMode = autoHide ? QStringLiteral("auto-hide") : QStringLiteral("always");
    QCOMPARE(migrated.state, saved);
    const auto canonical = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(canonical.value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QVERIFY(!canonical.contains(QStringLiteral("standaloneBarAutoHide")));
    QCOMPARE(canonical.value(QStringLiteral("standaloneBarVisibilityMode")).toString(), saved.standaloneBarVisibilityMode);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));

    auto dodge = saved;
    dodge.standaloneBarVisibilityMode = QStringLiteral("dodge");
    ++dodge.revision;
    QVERIFY2(store.persist(saved, dodge, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, dodge);
    const auto good = readFile(paths.recoveryFile);
    for (const auto &bad : {QJsonValue(true), QJsonValue("unknown"), QJsonValue(QJsonValue::Undefined)}) {
      auto invalid = QJsonDocument::fromJson(good).object();
      invalid.insert(QStringLiteral("standaloneBarVisibilityMode"), bad);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(invalid).toJson()));
      const auto restored = store.load();
      QVERIFY2(restored.success, qPrintable(restored.error));
      QCOMPARE(restored.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(restored.state, dodge);
      QCOMPARE(readFile(paths.activeFile), good);
    }
    if (version == 35) {
      legacy.insert(QStringLiteral("standaloneBarAutoHide"), QStringLiteral("true"));
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(legacy).toJson()));
      const auto restored = store.load();
      QCOMPARE(restored.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(restored.state, dodge);
    }
  }

  void migrateVersion33AndRecoverOverlappingPlacement() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.standaloneDockEdge = QStringLiteral("left");
    saved.dockEnabled = true;
    saved.dockPinnedDesktopIds = {QStringLiteral("mail.desktop")};
    saved.standaloneBarOutput = QStringLiteral("DP-1");
    saved.connectedFrameOutput = QStringLiteral("DP-2");
    saved.connectedFrameEnabled = true;
    saved.revision = 9007199254740993ULL;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    auto legacy = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    legacy.insert(QStringLiteral("formatVersion"), 33);
    for (const auto key : {"standaloneBarEdge", "connectedFrameBarEdge", "connectedFrameDockEdge", "dockVisibilityMode"})
      legacy.remove(QLatin1String(key));
    const auto bytes = QJsonDocument(legacy).toJson();
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, saved);
    const auto good = readFile(paths.activeFile);
    QCOMPARE(good, readFile(paths.recoveryFile));
    for (const auto key : {"standaloneBarEdge", "connectedFrameDockEdge", "dockVisibilityMode"}) {
      auto invalid = QJsonDocument::fromJson(good).object();
      const auto value = QLatin1String(key) == QLatin1String("standaloneBarEdge") ? "left"
                       : QLatin1String(key) == QLatin1String("connectedFrameDockEdge") ? "top" : "invalid";
      invalid.insert(QLatin1String(key), QString::fromLatin1(value));
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(invalid).toJson()));
      const auto restored = store.load();
      QCOMPARE(restored.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(restored.state, saved);
      QCOMPARE(readFile(paths.activeFile), good);
      QCOMPARE(readFile(paths.recoveryFile), good);
    }
  }

  void invalidDisplayLayoutPreservesAllAssignments_data() {
    QTest::addColumn<QString>("property");
    QTest::newRow("bar") << QStringLiteral("standaloneBarOutput");
    QTest::newRow("dock") << QStringLiteral("standaloneDockOutput");
    QTest::newRow("frame") << QStringLiteral("connectedFrameOutput");
    QTest::newRow("dock-edge") << QStringLiteral("standaloneDockEdge");
  }

  void invalidDisplayLayoutPreservesAllAssignments() {
    QFETCH(QString, property);
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.standaloneBarOutput = QStringLiteral("DP-3");
    saved.standaloneDockOutput = QStringLiteral("HDMI-A-1");
    saved.connectedFrameOutput = QStringLiteral("DP-4");
    saved.standaloneDockEdge = QStringLiteral("left");
    ++saved.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    const auto good = readFile(paths.activeFile);
    const QList<QJsonValue> invalidValues{true, QStringLiteral("DP-1\n"), QString(129, 'a'),
                                          QJsonValue(QJsonValue::Undefined)};
    for (const auto &invalid : invalidValues) {
      auto object = QJsonDocument::fromJson(good).object();
      object.insert(property, invalid);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(object).toJson()));
      const auto restored = store.load();
      QCOMPARE(restored.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(restored.state, saved);
    }
    auto invalid = saved;
    const auto value = QStringLiteral("DP-1/extra");
    if (property == "standaloneDockEdge") invalid.standaloneDockEdge = value;
    else if (property == "connectedFrameOutput") invalid.connectedFrameOutput = value;
    else if (property == "standaloneDockOutput") invalid.standaloneDockOutput = value;
    else invalid.standaloneBarOutput = value;
    QVERIFY(!store.persist(saved, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), good);
  }

  void version24AddsLockPrivacyWithoutChangingHistoryOrRevision() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto original = store.load();
    QVERIFY(original.success);
    QVERIFY(original.state.hideLockScreenNotifications);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert(QStringLiteral("formatVersion"), 24);
    old.insert(QStringLiteral("notificationHistoryEnabled"), true);
    old.insert(QStringLiteral("revision"), QStringLiteral("9007199254740993"));
    old.remove(QStringLiteral("hideLockScreenNotifications"));
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QVERIFY(migrated.state.hideLockScreenNotifications);
    QVERIFY(migrated.state.notificationHistoryEnabled);
    QCOMPARE(migrated.state.revision, 9007199254740993ULL);
    const auto current = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(current.value(QStringLiteral("hideLockScreenNotifications")), QJsonValue(true));
    QCOMPARE(current.value(QStringLiteral("formatVersion")), QJsonValue(currentConfigFormatVersion));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void malformedLockDisclosurePreferenceIsNotConsent() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    auto malformed = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    malformed.insert(QStringLiteral("hideLockScreenNotifications"), QStringLiteral("false"));
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(malformed).toJson()));
    const auto recovered = store.load();
    QVERIFY2(recovered.success, qPrintable(recovered.error));
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QVERIFY(recovered.state.hideLockScreenNotifications);
  }

  void version42PreservesNightLightWithoutDimmingOrTimingChanges() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert("formatVersion", 42);
    old.insert("revision", "19");
    auto filter = old.value("nightLight").toObject();
    filter.insert("enabled", true);
    filter.insert("nightTemperature", 3600);
    filter.remove("twilight");
    filter.remove("nightBrightness");
    old.insert("nightLight", filter);
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));

    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    auto expected = initial.state;
    expected.revision = 19;
    expected.nightLight.enabled = true;
    expected.nightLight.nightTemperature = 3600;
    QCOMPARE(loaded.state, expected);
    QCOMPARE(loaded.state.nightLight.nightBrightness, 100U);
    QVERIFY(!loaded.state.nightLight.twilight);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    const auto upgraded = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(upgraded.value("formatVersion").toInt(), currentConfigFormatVersion);
    filter.insert("twilight", false);
    filter.insert("nightBrightness", 100);
    QCOMPARE(upgraded.value("nightLight").toObject(), filter);
  }

  void damagedSunsetSettingsUseLastGoodSnapshot() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    ++saved.revision;
    saved.nightLight.nightBrightness = 50;
    saved.nightLight.twilight = true;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, saved);
    const auto bytes = readFile(paths.activeFile);
    const auto snapshot = QJsonDocument::fromJson(bytes).object();
    const QList<QPair<QString, QJsonValue>> invalid{
        {"nightBrightness", QJsonValue::Undefined}, {"nightBrightness", 49},
        {"nightBrightness", 101}, {"nightBrightness", 85.5},
        {"nightBrightness", "70"}, {"nightBrightness", true},
        {"twilight", QJsonValue::Undefined}, {"twilight", 1},
    };
    for (const auto &[key, value] : invalid) {
      auto malformed = snapshot;
      auto light = malformed.value("nightLight").toObject();
      light.insert(key, value);
      malformed.insert("nightLight", light);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(malformed).toJson()));
      const auto recovered = store.load();
      QVERIFY2(recovered.success, qPrintable(recovered.error));
      QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(recovered.state, saved);
      QCOMPARE(readFile(paths.activeFile), bytes);
    }
    auto next = saved;
    ++next.revision;
    next.nightLight.nightBrightness = 101;
    QVERIFY(!store.persist(saved, next, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), bytes);
    QCOMPARE(readFile(paths.recoveryFile), bytes);
  }

  void version41GainsAutomaticBluetoothSelection() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert("formatVersion", 41);
    old.insert("revision", "17");
    old.insert("batteryWarningsEnabled", false);
    old.remove("preferredBluetoothAdapter");
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state.revision, 17ULL);
    QVERIFY(!migrated.state.batteryWarningsEnabled);
    QVERIFY(migrated.state.preferredBluetoothAdapter.isEmpty());
    const auto saved = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(saved.value("formatVersion").toInt(), currentConfigFormatVersion);
    QCOMPARE(saved.value("preferredBluetoothAdapter"), QJsonValue(QString()));
  }

  void version40GainsBatteryWarningsWithoutChangingStoredSettings() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert("formatVersion", 40);
    old.insert("revision", "9");
    old.insert("notificationHistoryEnabled", true);
    old.remove("batteryWarningsEnabled");
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(old).toJson()));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QVERIFY(migrated.state.batteryWarningsEnabled);
    QVERIFY(migrated.state.notificationHistoryEnabled);
    QCOMPARE(migrated.state.revision, 9ULL);
    const auto snapshot = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(snapshot.value("batteryWarningsEnabled"), QJsonValue(true));
    QCOMPARE(snapshot.value("formatVersion").toInt(), currentConfigFormatVersion);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void malformedBatteryWarningPreferenceRestoresLastGoodValue() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto state = initial.state;
    state.batteryWarningsEnabled = false;
    ++state.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, state, std::nullopt, error), qPrintable(error));
    auto malformed = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    malformed.insert("batteryWarningsEnabled", "true");
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(malformed).toJson()));
    const auto recovered = store.load();
    QVERIFY2(recovered.success, qPrintable(recovered.error));
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QVERIFY(!recovered.state.batteryWarningsEnabled);
  }

  void malformedHistoryConsentDoesNotEnableHistory() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto malformed = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    malformed.insert(QStringLiteral("notificationHistoryEnabled"), QStringLiteral("true"));
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(malformed).toJson()));
    const auto recovered = store.load();
    QVERIFY2(recovered.success, qPrintable(recovered.error));
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QVERIFY(!recovered.state.notificationHistoryEnabled);
  }

  void invalidFrameInnerRadiusPreservesSavedSquareCorners() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.frameInnerRadius = 0;
    ++saved.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    const auto good = readFile(paths.activeFile);
    auto badState = saved;
    badState.frameInnerRadius = 101;
    QVERIFY(!store.persist(saved, badState, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), good);
    QCOMPARE(readFile(paths.recoveryFile), good);

    const QList<QJsonValue> invalidValues{-1, 101, 2.5, QStringLiteral("23"), true,
                                           QJsonValue(QJsonValue::Undefined)};
    for (const auto &invalid : invalidValues) {
      auto damaged = QJsonDocument::fromJson(good).object();
      damaged.insert(QStringLiteral("frameInnerRadius"), invalid);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(damaged).toJson()));
      const auto restored = store.load();
      QVERIFY2(restored.success, qPrintable(restored.error));
      QCOMPARE(restored.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(restored.state, saved);
      QCOMPARE(readFile(paths.activeFile), good);
    }
  }

  void version21MigratesWithDefaultRailsAndPreservesFrameAndRevision() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto original = initial.state;
    original.connectedFrameEnabled = true;
    original.dockEnabled = true;
    original.barAttachmentMode = QStringLiteral("always-attached");
    original.revision = 9007199254740993ULL;
    QString error;
    QVERIFY2(store.persist(initial.state, original, std::nullopt, error), qPrintable(error));
    auto legacy = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    legacy.insert(QStringLiteral("formatVersion"), 21);
    legacy.remove(QStringLiteral("frameRailThickness"));
    legacy.remove(QStringLiteral("frameInnerRadius"));
    const auto bytes = QJsonDocument(legacy).toJson();
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));

    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, original);
    const auto canonical = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(canonical.value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(canonical.value(QStringLiteral("frameRailThickness")), QJsonValue(8));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void invalidRailThicknessPreservesLastKnownGood() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto saved = initial.state;
    saved.frameRailThickness = 100;
    ++saved.revision;
    QString error;
    QVERIFY2(store.persist(initial.state, saved, std::nullopt, error), qPrintable(error));
    const auto good = readFile(paths.activeFile);
    auto badState = saved;
    badState.frameRailThickness = 101;
    QVERIFY(!store.persist(saved, badState, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), good);
    QCOMPARE(readFile(paths.recoveryFile), good);

    const QList<QJsonValue> invalidValues{1, 101, 2.5, QStringLiteral("16"), true,
                                           QJsonValue(QJsonValue::Undefined)};
    for (const auto &invalid : invalidValues) {
      auto damaged = QJsonDocument::fromJson(good).object();
      damaged.insert(QStringLiteral("frameRailThickness"), invalid);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(damaged).toJson()));
      const auto restored = store.load();
      QVERIFY2(restored.success, qPrintable(restored.error));
      QCOMPARE(restored.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(restored.state, saved);
      QCOMPARE(readFile(paths.activeFile), good);
    }
  }

  void version20MigratesWithFrameOffAndPreservesDockAndBar() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto original = initial.state;
    original.dockEnabled = true;
    original.barAttachmentMode = QStringLiteral("always-attached");
    original.shellOuterSpacing = 17;
    original.revision = 9007199254740993ULL;
    QString error;
    QVERIFY2(store.persist(initial.state, original, std::nullopt, error), qPrintable(error));
    auto legacy = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    legacy.insert(QStringLiteral("formatVersion"), 20);
    legacy.remove(QStringLiteral("connectedFrameEnabled"));
    legacy.remove(QStringLiteral("frameRailThickness"));
    legacy.remove(QStringLiteral("frameInnerRadius"));
    const auto bytes = QJsonDocument(legacy).toJson();
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));

    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, original);
    const auto canonical = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(canonical.value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(canonical.value(QStringLiteral("connectedFrameEnabled")), QJsonValue(false));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));

    auto framed = original;
    framed.connectedFrameEnabled = true;
    ++framed.revision;
    QVERIFY2(store.persist(original, framed, std::nullopt, error), qPrintable(error));
    auto damaged = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    for (const auto &invalid : {QJsonValue(QStringLiteral("false")), QJsonValue(QJsonValue::Undefined)}) {
      damaged.insert(QStringLiteral("connectedFrameEnabled"), invalid);
      QVERIFY(writeFile(paths.activeFile, QJsonDocument(damaged).toJson()));
      const auto restored = store.load();
      QVERIFY2(restored.success, qPrintable(restored.error));
      QCOMPARE(restored.recoveryState, ConfigRecoveryState::Recovered);
      QCOMPARE(restored.state, framed);
    }
  }

  void version19UpgradesWithDockDisabledAndRecoversItsSavedChoice() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto preferences = initial.state;
    preferences.barAttachmentMode = QStringLiteral("always-attached");
    preferences.shellOuterSpacing = 19;
    preferences.revision = 9007199254740993ULL;
    QString error;
    QVERIFY2(store.persist(initial.state, preferences, std::nullopt, error), qPrintable(error));
    auto legacy = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    legacy.insert(QStringLiteral("formatVersion"), 19);
    legacy.remove(QStringLiteral("dockEnabled"));
    legacy.remove(QStringLiteral("connectedFrameEnabled"));
    legacy.remove(QStringLiteral("frameRailThickness"));
    legacy.remove(QStringLiteral("frameInnerRadius"));
    const auto bytes = QJsonDocument(legacy).toJson();
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, preferences);
    const auto canonical = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(canonical.value(QStringLiteral("dockEnabled")), QJsonValue(false));
    QCOMPARE(canonical.value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));

    auto enabled = migrated.state;
    enabled.dockEnabled = true;
    ++enabled.revision;
    QVERIFY2(store.persist(migrated.state, enabled, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, enabled);
    auto damaged = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    damaged.insert(QStringLiteral("dockEnabled"), QStringLiteral("false"));
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(damaged).toJson()));
    const auto recovered = store.load();
    QVERIFY(recovered.success);
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(recovered.state, enabled);
  }

  void barAttachmentUpgradePreservesRevisionAndSharedGeometry() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto expected = initial.state;
    expected.barHeight = 61;
    expected.shellOuterSpacing = 21;
    expected.syncHyprlandWindowSpacing = false;
    expected.idleLock = {true, 42, false};
    expected.revision = 9007199254740993ULL;
    QString error;
    QVERIFY2(store.persist(initial.state, expected, std::nullopt, error), qPrintable(error));
    auto legacy = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    legacy.insert(QStringLiteral("formatVersion"), 18);
    legacy.remove(QStringLiteral("barAttachmentMode"));
    legacy.remove(QStringLiteral("dockEnabled"));
    legacy.remove(QStringLiteral("connectedFrameEnabled"));
    legacy.remove(QStringLiteral("frameRailThickness"));
    legacy.remove(QStringLiteral("frameInnerRadius"));
    const auto legacyBytes = QJsonDocument(legacy).toJson();
    QVERIFY(writeFile(paths.activeFile, legacyBytes));
    QVERIFY(writeFile(paths.recoveryFile, legacyBytes));

    const auto upgraded = store.load();
    QVERIFY2(upgraded.success, qPrintable(upgraded.error));
    QCOMPARE(upgraded.state, expected);
    const auto canonical = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(canonical.value(QStringLiteral("barAttachmentMode")).toString(), QStringLiteral("automatic"));
    QCOMPARE(canonical.value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));

    auto attached = expected;
    attached.barAttachmentMode = QStringLiteral("always-attached");
    ++attached.revision;
    QVERIFY2(store.persist(expected, attached, std::nullopt, error), qPrintable(error));
    const auto savedBytes = readFile(paths.activeFile);
    QCOMPARE(store.load().state, attached);
    auto invalid = attached;
    invalid.barAttachmentMode = QStringLiteral("floating");
    QVERIFY(!store.persist(attached, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), savedBytes);
    auto malformed = QJsonDocument::fromJson(savedBytes).object();
    malformed.insert(QStringLiteral("barAttachmentMode"), true);
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(malformed).toJson()));
    const auto recovered = store.load();
    QVERIFY(recovered.success);
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(recovered.state, attached);
  }

  void idleLockSettingsRoundTripAndRetainDormantPreferences() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    QVERIFY(!initial.state.idleLock.enabled);
    QCOMPARE(initial.state.idleLock.timeoutMinutes, 5);
    QVERIFY(initial.state.idleLock.lockBeforeSleep);
    auto next = initial.state;
    next.idleLock = {.enabled = true, .timeoutMinutes = 1440, .lockBeforeSleep = false};
    next.fontFamily = QStringLiteral("Manrope");
    next.timeShowSeconds = true;
    next.revision = 42;
    QString error;
    QVERIFY2(store.persist(initial.state, next, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, next);
    auto disabled = next;
    disabled.idleLock.enabled = false;
    ++disabled.revision;
    QVERIFY(store.persist(next, disabled, std::nullopt, error));
    QCOMPARE(store.load().state, disabled);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    const auto bytes = readFile(paths.activeFile);
    for (const auto timeout : {0, 1441}) {
      auto invalid = disabled;
      invalid.idleLock.timeoutMinutes = timeout;
      QVERIFY(!store.persist(disabled, invalid, std::nullopt, error));
      QCOMPARE(readFile(paths.activeFile), bytes);
      QCOMPARE(readFile(paths.recoveryFile), bytes);
    }
  }

  void idleLockAndControlsUpgradePreservesSharedState_data() {
    QTest::addColumn<bool>("recover");
    QTest::newRow("active") << false;
    QTest::newRow("recovery") << true;
  }

  void idleLockAndControlsUpgradePreservesSharedState() {
    QFETCH(bool, recover);
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    auto previous = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    previous.insert(QStringLiteral("formatVersion"), 17);
    previous.insert(QStringLiteral("revision"), QStringLiteral("9007199254740993"));
    previous.insert(QStringLiteral("timeShowSeconds"), true);
    previous.insert(QStringLiteral("fontFamily"), QStringLiteral("Manrope"));
    previous.insert(QStringLiteral("iconTheme"), QStringLiteral("Adwaita"));
    previous.remove(QStringLiteral("idleLock"));
    auto layout = HyprShelld::LockLoginConfig();
    layout.clock.offsetX = 72;
    layout.avatar.offsetY = -24;
    layout.authentication.offsetY = 100;
    layout.backgroundDim = 0.6;
    auto oldLayout = HyprShelld::lockLoginConfigToObject(layout);
    oldLayout.insert(QStringLiteral("version"), 1);
    oldLayout.remove(QStringLiteral("controls"));
    previous.insert(QStringLiteral("lockLogin"), oldLayout);
    const auto bytes = QJsonDocument(previous).toJson();
    QVERIFY(writeFile(paths.activeFile, recover ? QByteArrayLiteral("damaged") : bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    int reads = 0;
    const auto loaded = store.load([&](QString &) { ++reads; return std::optional(false); });
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(reads, 0);
    QCOMPARE(loaded.state.revision, quint64(9007199254740993ULL));
    QVERIFY(loaded.state.timeShowSeconds);
    QCOMPARE(loaded.state.fontFamily, QStringLiteral("Manrope"));
    QCOMPARE(loaded.state.iconTheme, QStringLiteral("Adwaita"));
    QCOMPARE(loaded.state.lockLogin, layout);
    QCOMPARE(loaded.state.idleLock, HyprShelld::IdleLockConfig());
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    const auto upgraded = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(upgraded.value(QStringLiteral("formatVersion")), QJsonValue(currentConfigFormatVersion));
    QCOMPARE(upgraded.value(QStringLiteral("lockLogin")).toObject().value(QStringLiteral("version")), QJsonValue(2));
    const auto reloaded = store.load();
    QCOMPARE(reloaded.state, loaded.state);
    QCOMPARE(reloaded.recoveryState, ConfigRecoveryState::Normal);
  }

  void idleLockJsonIsClosedTypedAndBounded() {
    using namespace HyprShelld;
    QString error;
    for (const int timeout : {1, 5, 1440}) {
      const IdleLockConfig settings{true, timeout, false};
      QCOMPARE(idleLockConfigFromJson(idleLockConfigToJson(settings), error), std::optional(settings));
      QVERIFY(error.isEmpty());
    }
    const auto defaults = idleLockConfigToObject(IdleLockConfig());
    for (const auto &key : defaults.keys()) {
      auto object = defaults;
      object.remove(key);
      QVERIFY(!idleLockConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
    }
    for (const auto &value : {QJsonValue(0), QJsonValue(1441), QJsonValue(1.5), QJsonValue("5"), QJsonValue(true)}) {
      auto object = defaults;
      object.insert(QStringLiteral("timeoutMinutes"), value);
      QVERIFY(!idleLockConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
    }
    for (const auto &key : {QStringLiteral("enabled"), QStringLiteral("lockBeforeSleep")}) {
      auto object = defaults;
      object.insert(key, 1);
      QVERIFY(!idleLockConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
    }
    auto object = defaults;
    object.insert(QStringLiteral("command"), QStringLiteral("anything"));
    QVERIFY(!idleLockConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
    QVERIFY(!idleLockConfigFromJson(QStringLiteral("{\"version\":1,\"enabled\":false,\"enabled\":true,\"timeoutMinutes\":5,\"lockBeforeSleep\":true}"), error));
    QVERIFY(!idleLockConfigFromJson(QString(1025, u' '), error));
  }

  void sharedPresentationRoundTripsAndRejectsInvalidSettings() {
    QTemporaryDir directory;
    ConfigStore store(pathsFor(directory.path()));
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto next = initial.state;
    next.fontFamily = QStringLiteral("Manrope");
    next.iconTheme = QStringLiteral("Adwaita");
    next.timeShowSeconds = true;
    next.lockLogin.clock.offsetX = 64;
    next.lockLogin.backgroundDim = 0.5;
    next.revision = 1;
    QString error;
    QVERIFY2(store.persist(initial.state, next, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, next);
    const auto snapshot = readFile(pathsFor(directory.path()).activeFile);
    for (const auto &font : {QStringLiteral("bad\nfont"), QStringLiteral("$HOME"), QStringLiteral("{x}"), QString(129, u'x')}) {
      auto invalid = next;
      invalid.fontFamily = font;
      QVERIFY(!store.persist(next, invalid, std::nullopt, error));
      QCOMPARE(readFile(pathsFor(directory.path()).activeFile), snapshot);
    }
    auto invalid = next;
    invalid.lockLogin.authentication.offsetY = 401;
    QVERIFY(!store.persist(next, invalid, std::nullopt, error));
  }

  void secondsPromotionIsDurableAndConsultsLegacyOnlyOnce() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    ConfigStore store(paths);
    QVERIFY(store.load().success);
    auto previous = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    previous.insert(QStringLiteral("formatVersion"), 16);
    previous.insert(QStringLiteral("revision"), QStringLiteral("31"));
    previous.insert(QStringLiteral("timeHourCycle"), QStringLiteral("24h"));
    previous.remove(QStringLiteral("timeShowSeconds"));
    const auto bytes = QJsonDocument(previous).toJson();
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    int reads = 0;
    const auto promoted = store.load([&](QString &) { ++reads; return std::optional(true); });
    QVERIFY2(promoted.success, qPrintable(promoted.error));
    QVERIFY(promoted.state.timeShowSeconds);
    QCOMPARE(promoted.state.timeHourCycle, QStringLiteral("24h"));
    QCOMPARE(promoted.state.revision, quint64(31));
    QCOMPARE(reads, 1);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    const auto reloaded = store.load([&](QString &error) {
      ++reads; error = QStringLiteral("must not read retired component state"); return std::optional(false);
    });
    QVERIFY(reloaded.success);
    QCOMPARE(reloaded.state, promoted.state);
    QCOMPARE(reads, 1);
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    const auto failed = store.load([](QString &error) {
      error = QStringLiteral("synthetic legacy read failure"); return std::optional<bool>();
    });
    QVERIFY(!failed.success);
    QCOMPARE(readFile(paths.activeFile), bytes);
    QCOMPARE(readFile(paths.recoveryFile), bytes);
  }

  void layoutJsonIsClosedTypedAndBounded() {
    using namespace HyprShelld;
    QString error;
    const LockLoginConfig defaults;
    QCOMPARE(lockLoginConfigFromJson(lockLoginConfigToJson(defaults), error), std::optional(defaults));
    for (const auto &key : lockLoginConfigToObject(defaults).keys()) {
      auto object = lockLoginConfigToObject(defaults);
      object.remove(key);
      QVERIFY(!lockLoginConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
    }
    for (const auto &value : {QJsonValue(400.5), QJsonValue(-401), QJsonValue("12"), QJsonValue(true)}) {
      for (const auto &element : {QStringLiteral("clock"), QStringLiteral("avatar"),
                                 QStringLiteral("authentication"), QStringLiteral("controls")}) {
        auto object = lockLoginConfigToObject(defaults);
        auto position = object.value(element).toObject();
        position.insert(QStringLiteral("offsetX"), value);
        object.insert(element, position);
        QVERIFY(!lockLoginConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
      }
    }
    auto object = lockLoginConfigToObject(defaults);
    object.insert(QStringLiteral("command"), QStringLiteral("anything"));
    QVERIFY(!lockLoginConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
  }
  void timeLocaleValidationUsesTheActualQtCatalog() {
    using namespace HyprShelld::TimePreferences;
    QVERIFY(isValidLocale(QString()));
    for (const auto &name : supportedLocaleNames())
      QVERIFY2(isValidLocale(name), qPrintable(name));
    QVERIFY(isValidLocale(QStringLiteral("en_US")));
    QVERIFY(isValidLocale(QStringLiteral("en-US")));
    QVERIFY(isValidLocale(QStringLiteral("ar_EG")));
    QVERIFY(isValidLocale(QStringLiteral("zh_Hant_TW")));
    QVERIFY(isValidLocale(QStringLiteral("zh-Hant-TW")));
    for (const auto &name : {QStringLiteral("not-a-locale"), QStringLiteral("en_XX"),
                            QStringLiteral("en_US_bad"), QStringLiteral("en_US.UTF-8"),
                            QStringLiteral(" en_US"), QStringLiteral("en_US\n")})
      QVERIFY2(!isValidLocale(name), qPrintable(name));
    QCOMPARE(systemHourCycle(QLocale(QStringLiteral("en_US"))), QStringLiteral("12h"));
    QCOMPARE(systemHourCycle(QLocale(QStringLiteral("de_DE"))), QStringLiteral("24h"));
    QVERIFY(isValidHourCycle(QStringLiteral("12h")));
    QVERIFY(isValidHourCycle(QStringLiteral("24h")));
    QVERIFY(!isValidHourCycle(QStringLiteral("system")));
  }

  void timePreferencesPersistAtomicallyAndPreserveOtherSettings() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    QCOMPARE(initial.state.timeHourCycle, HyprShelld::TimePreferences::systemHourCycle());
    QVERIFY(initial.state.timeLocale.isEmpty());
    QVERIFY(!initial.state.timeLeadingZero);
    QVERIFY(initial.state.timeShowPeriod);
    auto next = initial.state;
    next.timeHourCycle = QStringLiteral("24h");
    next.timeLocale = QStringLiteral("ar_EG");
    next.timeLeadingZero = true;
    next.timeShowPeriod = false;
    next.revision = 9007199254740993ULL;
    QString error;
    QVERIFY2(store.persist(initial.state, next, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, next);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    const auto bytes = readFile(paths.activeFile);
    const auto object = QJsonDocument::fromJson(bytes).object();
    QCOMPARE(object.value(QStringLiteral("formatVersion")).toInteger(), currentConfigFormatVersion);
    QCOMPARE(object.value(QStringLiteral("timeHourCycle")).toString(), QStringLiteral("24h"));
    QCOMPARE(object.value(QStringLiteral("timeLocale")).toString(), QStringLiteral("ar_EG"));
    QCOMPARE(object.value(QStringLiteral("timeLeadingZero")), QJsonValue(true));
    QCOMPARE(object.value(QStringLiteral("timeShowPeriod")), QJsonValue(false));
    auto invalid = next;
    invalid.timeLocale = QStringLiteral("en_XX");
    QVERIFY(!store.persist(next, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), bytes);
    QCOMPARE(readFile(paths.recoveryFile), bytes);
    invalid = next;
    invalid.timeHourCycle = QStringLiteral("24");
    QVERIFY(!store.persist(next, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), bytes);
  }

  void timePreferencesMigrateFormatFifteenWithoutChangingRevision_data() {
    QTest::addColumn<bool>("recover");
    QTest::newRow("active") << false;
    QTest::newRow("recovery") << true;
  }

  void timePreferencesMigrateFormatFifteenWithoutChangingRevision() {
    QFETCH(bool, recover);
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto previous = initial.state;
    previous.timeHourCycle = QStringLiteral("12h");
    previous.appearanceAutomation.schedule.darkStartMinute = 1234;
    previous.nightLight.schedule.lightStartMinute = 13;
    previous.wallpaper.defaultAssignment.rotation.dailyTime = QStringLiteral("23:47");
    previous.colors.preset = QStringLiteral("purple");
    previous.revision = 9007199254740993ULL;
    QString error;
    QVERIFY(store.persist(initial.state, previous, std::nullopt, error));
    auto old = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    old.insert(QStringLiteral("formatVersion"), 15);
    old.remove(QStringLiteral("timeHourCycle"));
    old.remove(QStringLiteral("timeLocale"));
    old.remove(QStringLiteral("timeLeadingZero"));
    old.remove(QStringLiteral("timeShowPeriod"));
    const auto bytes = QJsonDocument(old).toJson(QJsonDocument::Compact);
    QVERIFY(writeFile(paths.activeFile, recover ? QByteArrayLiteral("damaged") : bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    previous.timeHourCycle = QStringLiteral("12h");
    previous.timeLocale.clear();
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, previous);
    QCOMPARE(migrated.recoveryState, recover ? ConfigRecoveryState::Recovered : ConfigRecoveryState::Normal);
    const auto migratedBytes = readFile(paths.activeFile);
    QCOMPARE(migratedBytes, readFile(paths.recoveryFile));
    QCOMPARE(store.load().state, previous);
    QCOMPARE(readFile(paths.activeFile), migratedBytes);
  }

  void invalidTimeSnapshotRecoversExactSavedPreferences_data() {
    QTest::addColumn<QString>("field");
    QTest::addColumn<QJsonValue>("value");
    QTest::newRow("missing-cycle") << QStringLiteral("timeHourCycle") << QJsonValue(QJsonValue::Undefined);
    QTest::newRow("bad-cycle") << QStringLiteral("timeHourCycle") << QJsonValue("system");
    QTest::newRow("cycle-type") << QStringLiteral("timeHourCycle") << QJsonValue(24);
    QTest::newRow("missing-locale") << QStringLiteral("timeLocale") << QJsonValue(QJsonValue::Undefined);
    QTest::newRow("fallback-locale") << QStringLiteral("timeLocale") << QJsonValue("en_XX");
    QTest::newRow("locale-type") << QStringLiteral("timeLocale") << QJsonValue(false);
    QTest::newRow("missing-leading-zero") << QStringLiteral("timeLeadingZero") << QJsonValue(QJsonValue::Undefined);
    QTest::newRow("leading-zero-string") << QStringLiteral("timeLeadingZero") << QJsonValue("false");
    QTest::newRow("leading-zero-number") << QStringLiteral("timeLeadingZero") << QJsonValue(0);
    QTest::newRow("missing-period") << QStringLiteral("timeShowPeriod") << QJsonValue(QJsonValue::Undefined);
    QTest::newRow("period-string") << QStringLiteral("timeShowPeriod") << QJsonValue("true");
    QTest::newRow("period-number") << QStringLiteral("timeShowPeriod") << QJsonValue(1);
  }

  void invalidTimeSnapshotRecoversExactSavedPreferences() {
    QFETCH(QString, field);
    QFETCH(QJsonValue, value);
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    auto saved = initial.state;
    saved.timeHourCycle = QStringLiteral("12h");
    saved.timeLocale = QStringLiteral("de_DE");
    saved.timeLeadingZero = true;
    saved.timeShowPeriod = false;
    saved.revision = 7;
    QString error;
    QVERIFY(store.persist(initial.state, saved, std::nullopt, error));
    auto object = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    object.insert(field, value);
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(object).toJson()));
    const auto recovered = store.load();
    QVERIFY2(recovered.success, qPrintable(recovered.error));
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(recovered.state, saved);
  }

  void wallpaperRotationGrammarRetainsInactivePreferences() {
    using namespace HyprShelld;
    WallpaperConfig config;
    QCOMPARE(config.defaultAssignment.rotation,
             (WallpaperAssignment::Rotation{QString(), QStringLiteral("interval"), 5,
                                            QStringLiteral("09:00"), false}));
    config.defaultAssignment = {
        .path = QStringLiteral("/missing/single.png"), .fit = QStringLiteral("tile"),
        .mode = QStringLiteral("rotation"), .lightPath = QStringLiteral("/missing/day.png"),
        .darkPath = QStringLiteral("/missing/night.png"),
        .rotation = {QStringLiteral("/missing/雪, album"), QStringLiteral("daily"), 1440,
                     QStringLiteral("23:59"), true}};
    config.enabled = true;
    config.outputs.insert(QStringLiteral("DP-99"), config.defaultAssignment);
    QString error;
    const auto parsed = wallpaperConfigFromJson(wallpaperConfigToJson(config), error);
    QVERIFY2(parsed, qPrintable(error));
    QCOMPARE(*parsed, config);
    QVERIFY(wallpaperPathForAppearance(config.defaultAssignment, QStringLiteral("light")).isEmpty());
    QVERIFY(wallpaperPathForAppearance(config.defaultAssignment, QStringLiteral("dark")).isEmpty());
    const auto rotation = config.defaultAssignment.rotation;
    for (const auto &mode : {QStringLiteral("static"), QStringLiteral("appearance")}) {
      config.defaultAssignment.mode = mode;
      QVERIFY(isValidWallpaperConfig(config));
      const auto inactive = wallpaperConfigFromJson(wallpaperConfigToJson(config), error);
      QVERIFY2(inactive, qPrintable(error));
      QCOMPARE(inactive->defaultAssignment.rotation, rotation);
    }
    config.defaultAssignment.mode = QStringLiteral("rotation");
    config.defaultAssignment.rotation.folder.clear();
    QVERIFY(!isValidWallpaperConfig(config));
    config.enabled = false;
    QVERIFY(isValidWallpaperConfig(config));
    config.outputs.begin()->rotation.folder.clear();
    QVERIFY(!isValidWallpaperConfig(config));
    config.outputs.begin()->mode = QStringLiteral("static");
    QVERIFY(isValidWallpaperConfig(config));
  }

  void wallpaperRotationRejectsMalformedFields_data() {
    QTest::addColumn<QString>("field");
    QTest::addColumn<QJsonValue>("value");
    QTest::newRow("relative-folder") << QStringLiteral("folder") << QJsonValue("pictures");
    QTest::newRow("dot-folder") << QStringLiteral("folder") << QJsonValue("/pictures/../other");
    QTest::newRow("trailing-slash") << QStringLiteral("folder") << QJsonValue("/pictures/");
    QTest::newRow("control-folder") << QStringLiteral("folder") << QJsonValue("/pictures\n");
    QTest::newRow("empty-folder") << QStringLiteral("folder") << QJsonValue("");
    QTest::newRow("folder-type") << QStringLiteral("folder") << QJsonValue(QJsonArray{});
    QTest::newRow("long-folder") << QStringLiteral("folder") << QJsonValue(QStringLiteral("/") + QString(4096, u'x'));
    QTest::newRow("schedule") << QStringLiteral("schedule") << QJsonValue("random");
    QTest::newRow("schedule-type") << QStringLiteral("schedule") << QJsonValue(false);
    QTest::newRow("zero-interval") << QStringLiteral("intervalMinutes") << QJsonValue(0);
    QTest::newRow("long-interval") << QStringLiteral("intervalMinutes") << QJsonValue(1441);
    QTest::newRow("fractional-interval") << QStringLiteral("intervalMinutes") << QJsonValue(5.5);
    QTest::newRow("interval-type") << QStringLiteral("intervalMinutes") << QJsonValue("5");
    QTest::newRow("negative-interval") << QStringLiteral("intervalMinutes") << QJsonValue(-1);
    QTest::newRow("short-time") << QStringLiteral("dailyTime") << QJsonValue("9:00");
    QTest::newRow("hour-range") << QStringLiteral("dailyTime") << QJsonValue("24:00");
    QTest::newRow("minute-range") << QStringLiteral("dailyTime") << QJsonValue("09:60");
    QTest::newRow("seconds") << QStringLiteral("dailyTime") << QJsonValue("09:00:00");
    QTest::newRow("time-whitespace") << QStringLiteral("dailyTime") << QJsonValue("09:00\n");
    QTest::newRow("time-type") << QStringLiteral("dailyTime") << QJsonValue(900);
    QTest::newRow("paused-type") << QStringLiteral("paused") << QJsonValue(1);
    QTest::newRow("unknown-field") << QStringLiteral("future") << QJsonValue(true);
    QTest::newRow("missing-field") << QStringLiteral("dailyTime") << QJsonValue(QJsonValue::Undefined);
  }

  void wallpaperRotationRejectsMalformedFields() {
    QFETCH(QString, field);
    QFETCH(QJsonValue, value);
    using namespace HyprShelld;
    WallpaperConfig config{.enabled = true,
        .defaultAssignment = {.mode = QStringLiteral("rotation"),
                              .rotation = {.folder = QStringLiteral("/missing/album")}}};
    const auto original = wallpaperConfigToObject(config);
    for (const bool output : {false, true}) {
      auto object = original;
      auto assignment = object.value(QStringLiteral("default")).toObject();
      auto rotation = assignment.value(QStringLiteral("rotation")).toObject();
      rotation.insert(field, value);
      assignment.insert(QStringLiteral("rotation"), rotation);
      if (output)
        object.insert(QStringLiteral("outputs"), QJsonObject{{QStringLiteral("DP-2"), assignment}});
      else
        object.insert(QStringLiteral("default"), assignment);
      QString error;
      QVERIFY(!wallpaperConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
      QVERIFY(!error.isEmpty());
    }
  }

  void wallpaperRotationRejectsMissingObjectsAndDuplicateNestedFields() {
    using namespace HyprShelld;
    WallpaperConfig config{.defaultAssignment = {.mode = QStringLiteral("rotation")}};
    auto object = wallpaperConfigToObject(config);
    auto assignment = object.value(QStringLiteral("default")).toObject();
    assignment.remove(QStringLiteral("rotation"));
    object.insert(QStringLiteral("default"), assignment);
    QString error;
    QVERIFY(!wallpaperConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
    assignment.insert(QStringLiteral("rotation"), false);
    object.insert(QStringLiteral("default"), assignment);
    QVERIFY(!wallpaperConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
    config.outputs.insert(QStringLiteral("DP-1"), {.path = QStringLiteral("/existing.png")});
    auto json = wallpaperConfigToJson(config);
    const auto index = json.lastIndexOf(QStringLiteral("\"paused\":"));
    QVERIFY(index >= 0);
    json.insert(index, QStringLiteral("\"paused\":true,"));
    QVERIFY(!wallpaperConfigFromJson(json, error));
  }

  void wallpaperRotationMigratesFormatFourteenWithColorsAndExactRevision_data() {
    QTest::addColumn<bool>("recover");
    QTest::newRow("active") << false;
    QTest::newRow("recovery") << true;
  }

  void wallpaperRotationMigratesFormatFourteenWithColorsAndExactRevision() {
    QFETCH(bool, recover);
    using namespace HyprShelld;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto previous = initial.state;
    previous.timeHourCycle = QStringLiteral("12h");
    previous.revision = 9007199254740993ULL;
    previous.colors.preset = QStringLiteral("purple");
    previous.recentColors = {*Colors::parseHex(QStringLiteral("#123456"))};
    previous.wallpaper.defaultAssignment = {.path = QStringLiteral("/retained/single.png"),
        .fit = QStringLiteral("contain"), .mode = QStringLiteral("appearance"),
        .lightPath = QStringLiteral("/retained/day.png"), .darkPath = QStringLiteral("/retained/night.png")};
    previous.wallpaper.outputs.insert(QStringLiteral("DP-99"), previous.wallpaper.defaultAssignment);
    previous.wallpaper.folders = {QStringLiteral("/retained/library")};
    QString error;
    QVERIFY2(store.persist(initial.state, previous, std::nullopt, error), qPrintable(error));
    auto object = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    object.insert(QStringLiteral("formatVersion"), 14);
    auto wallpaper = object.value(QStringLiteral("wallpaper")).toObject();
    auto assignment = wallpaper.value(QStringLiteral("default")).toObject();
    assignment.remove(QStringLiteral("rotation"));
    wallpaper.insert(QStringLiteral("default"), assignment);
    wallpaper.insert(QStringLiteral("outputs"), QJsonObject{{QStringLiteral("DP-99"), assignment}});
    object.insert(QStringLiteral("wallpaper"), wallpaper);
    const auto bytes = QJsonDocument(object).toJson();
    QVERIFY(writeFile(paths.activeFile, recover ? QByteArrayLiteral("damaged") : bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.state, previous);
    QCOMPARE(loaded.recoveryState, recover ? ConfigRecoveryState::Recovered : ConfigRecoveryState::Normal);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    const auto migrated = readFile(paths.activeFile);
    QCOMPARE(QJsonDocument::fromJson(migrated).object().value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(store.load().state, previous);
    QCOMPARE(readFile(paths.activeFile), migrated);
  }

  void wallpaperRotationPersistsRecoversAndSurvivesLibraryRemoval() {
    using namespace HyprShelld;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto selected = initial.state;
    selected.revision = 1;
    selected.wallpaper.enabled = true;
    selected.wallpaper.defaultAssignment = {.mode = QStringLiteral("rotation"),
        .rotation = {QStringLiteral("/missing/album"), QStringLiteral("daily"), 1,
                     QStringLiteral("00:00"), true}};
    selected.wallpaper.outputs.insert(QStringLiteral("DP-99"), selected.wallpaper.defaultAssignment);
    selected.wallpaper.folders = {QStringLiteral("/missing/album")};
    QString error;
    QVERIFY2(store.persist(initial.state, selected, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, selected);
    auto removed = selected;
    removed.revision = 2;
    removed.wallpaper.folders.clear();
    QVERIFY2(store.persist(selected, removed, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, removed);
    QCOMPARE(removed.wallpaper.defaultAssignment.rotation, selected.wallpaper.defaultAssignment.rotation);
    auto corrupt = readFile(paths.activeFile);
    corrupt.replace("\"paused\":true", "\"paused\":true,\"paused\":false");
    QVERIFY(writeFile(paths.activeFile, corrupt));
    const auto recovered = store.load();
    QVERIFY(recovered.success);
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(recovered.state, removed);
    auto invalid = removed;
    invalid.revision = 3;
    invalid.wallpaper.outputs.begin()->rotation.dailyTime = QStringLiteral("24:00");
    const auto validBytes = readFile(paths.activeFile);
    QVERIFY(!store.persist(removed, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), validBytes);
  }

  void colorSettingsMigrateFormatThirteenWithoutChangingRevision_data() {
    QTest::addColumn<bool>("recover");
    QTest::newRow("active") << false;
    QTest::newRow("recovery") << true;
  }

  void colorSettingsMigrateFormatThirteenWithoutChangingRevision() {
    QFETCH(bool, recover);
    using namespace HyprShelld;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto previous = initial.state;
    previous.timeHourCycle = QStringLiteral("12h");
    previous.revision = 9007199254740993ULL;
    previous.barHeight = 57;
    previous.appearanceMode = QStringLiteral("dark");
    previous.wallpaper.defaultAssignment = {.path = QStringLiteral("/missing/single.png"),
        .fit = QStringLiteral("contain"), .mode = QStringLiteral("appearance"),
        .lightPath = QStringLiteral("/missing/light.png"), .darkPath = QStringLiteral("/missing/dark.jpg")};
    previous.wallpaper.transition = {QStringLiteral("circle"), 1357, QStringLiteral("down")};
    previous.wallpaper.folders = {QStringLiteral("/missing/retained")};
    previous.searchExperience.webEngine = QStringLiteral("mojeek");
    QString error;
    QVERIFY2(store.persist(initial.state, previous, std::nullopt, error), qPrintable(error));
    auto object = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    object.insert(QStringLiteral("formatVersion"), 13);
    object.remove(QStringLiteral("colors"));
    object.remove(QStringLiteral("recentColors"));
    const auto bytes = QJsonDocument(object).toJson();
    QVERIFY(writeFile(paths.activeFile, recover ? QByteArrayLiteral("damaged") : bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.state, previous);
    QCOMPARE(loaded.recoveryState, recover ? ConfigRecoveryState::Recovered : ConfigRecoveryState::Normal);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    const auto migrated = readFile(paths.activeFile);
    QCOMPARE(QJsonDocument::fromJson(migrated).object().value(QStringLiteral("formatVersion")).toInt(), currentConfigFormatVersion);
    QCOMPARE(store.load().state, previous);
    QCOMPARE(readFile(paths.activeFile), migrated);
  }

  void colorsAndRecentsPersistRecoverAndRejectInvalidInputs() {
    using namespace HyprShelld;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY(loaded.success);
    auto changed = loaded.state;
    changed.revision = 1;
    changed.colors.source = QStringLiteral("wallpaper");
    changed.colors.wallpaper = {QStringLiteral("images"), QStringLiteral("DP-7"),
                                QStringLiteral("/missing/day.png"), QStringLiteral("/missing/night.jpg")};
    changed.colors.preset = QStringLiteral("purple");
    auto override = *Colors::parseHex(QStringLiteral("#123456"));
    override.alpha = 0.375;
    changed.colors.darkOverrides.insert(QStringLiteral("outline"), override);
    changed.recentColors.append(override);
    QString error;
    QVERIFY2(store.persist(loaded.state, changed, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, changed);
    const auto saved = readFile(paths.activeFile);
    auto invalid = changed;
    invalid.revision = 2;
    invalid.colors.darkOverrides.insert(QStringLiteral("arbitrary"), override);
    QVERIFY(!store.persist(changed, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), saved);
    invalid = changed;
    invalid.recentColors.append(override);
    QVERIFY(!store.persist(changed, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), saved);
    auto duplicate = saved;
    duplicate.replace("\"colors\":{", "\"colors\":{\"source\":\"custom\",");
    QVERIFY(duplicate != saved);
    QVERIFY(writeFile(paths.activeFile, duplicate));
    const auto recovered = store.load();
    QVERIFY(recovered.success);
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(recovered.state, changed);
  }

  void wallpaperTransitionPresetsRoundTripWithoutFilesystemAccess() {
    using namespace HyprShelld;
    WallpaperConfig config;
    QCOMPARE(config.transition.effect, QStringLiteral("crossfade"));
    QCOMPARE(config.transition.durationMs, 500);
    QCOMPARE(config.transition.direction, QStringLiteral("left"));
    QString error;
    for (const auto &effect : {"none", "crossfade", "slide", "wipe", "zoom", "circle"}) {
      for (const auto &direction : {"left", "right", "up", "down"}) {
        for (const auto duration : {100, 501, 2000}) {
          config.transition = {QString::fromLatin1(effect), duration, QString::fromLatin1(direction)};
          QVERIFY(isValidWallpaperConfig(config));
          const auto parsed = wallpaperConfigFromJson(wallpaperConfigToJson(config), error);
          QVERIFY2(parsed.has_value(), qPrintable(error));
          QCOMPARE(*parsed, config);
        }
      }
    }
  }

  void rejectsMalformedWallpaperTransitions_data() {
    QTest::addColumn<QJsonValue>("transition");
    const auto valid = HyprShelld::WallpaperSettings::transitionToObject({});
    QTest::newRow("null") << QJsonValue(QJsonValue::Null);
    QTest::newRow("array") << QJsonValue(QJsonArray{});
    QTest::newRow("string") << QJsonValue(QStringLiteral("crossfade"));
    for (const auto &field : {QStringLiteral("effect"), QStringLiteral("durationMs"), QStringLiteral("direction")}) {
      auto missing = valid;
      missing.remove(field);
      QTest::newRow(qPrintable(QStringLiteral("missing-") + field)) << QJsonValue(missing);
    }
    auto extra = valid;
    extra.insert(QStringLiteral("shader"), QStringLiteral("anything"));
    QTest::newRow("extra") << QJsonValue(extra);
    for (const auto &value : {QJsonValue(99), QJsonValue(2001), QJsonValue(500.5),
                              QJsonValue(true), QJsonValue(QStringLiteral("500"))}) {
      auto changed = valid;
      changed.insert(QStringLiteral("durationMs"), value);
      QTest::newRow(qPrintable(QStringLiteral("duration-%1").arg(QString::fromUtf8(QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact))))) << QJsonValue(changed);
    }
    auto effect = valid;
    effect.insert(QStringLiteral("effect"), QStringLiteral("random"));
    QTest::newRow("unknown-effect") << QJsonValue(effect);
    auto direction = valid;
    direction.insert(QStringLiteral("direction"), QStringLiteral("diagonal"));
    QTest::newRow("unknown-direction") << QJsonValue(direction);
  }

  void rejectsMalformedWallpaperTransitions() {
    QFETCH(QJsonValue, transition);
    auto object = HyprShelld::wallpaperConfigToObject({});
    object.insert(QStringLiteral("transition"), transition);
    QString error;
    QVERIFY(!HyprShelld::wallpaperConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
    QVERIFY(!error.isEmpty());
  }

  void migratesFormatTwelveTransitionsWithoutAdvancingRevision_data() {
    QTest::addColumn<bool>("recover");
    QTest::newRow("active") << false;
    QTest::newRow("last-good") << true;
  }

  void migratesFormatTwelveTransitionsWithoutAdvancingRevision() {
    QFETCH(bool, recover);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto previous = initial.state;
    previous.timeHourCycle = QStringLiteral("12h");
    previous.barHeight = 53;
    previous.appearanceMode = QStringLiteral("light");
    previous.searchExperience.webEngine = QStringLiteral("qwant");
    previous.wallpaper.defaultAssignment.path = QStringLiteral("/missing/kept.png");
    previous.wallpaper.folders = {QStringLiteral("/missing/selected")};
    previous.revision = 9007199254740993ULL;
    QString error;
    QVERIFY(store.persist(initial.state, previous, std::nullopt, error));
    auto object = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    object.insert(QStringLiteral("formatVersion"), 12);
    auto wallpaper = object.value(QStringLiteral("wallpaper")).toObject();
    wallpaper.remove(QStringLiteral("transition"));
    object.insert(QStringLiteral("wallpaper"), wallpaper);
    const auto bytes = QJsonDocument(object).toJson();
    QVERIFY(writeFile(paths.activeFile, recover ? QByteArrayLiteral("damaged") : bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, previous);
    QCOMPARE(migrated.recoveryState, recover ? ConfigRecoveryState::Recovered : ConfigRecoveryState::Normal);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    const auto migratedBytes = readFile(paths.activeFile);
    QCOMPARE(QJsonDocument::fromJson(migratedBytes).object().value(QStringLiteral("formatVersion")).toInteger(), currentConfigFormatVersion);
    QCOMPARE(store.load().state, previous);
    QCOMPARE(readFile(paths.activeFile), migratedBytes);
    auto changed = previous;
    changed.wallpaper.transition = {QStringLiteral("wipe"), 1375, QStringLiteral("up")};
    ++changed.revision;
    QVERIFY(store.persist(previous, changed, std::nullopt, error));
    QCOMPARE(store.load().state, changed);
  }

  void wallpaperGrammarPreservesPathsAndRejectsAmbiguity() {
    using namespace HyprShelld;
    WallpaperConfig config{
        .enabled = true,
        .defaultAssignment = {.path = QStringLiteral("/pictures/雪, blue.png"),
                              .fit = QStringLiteral("contain")},
        .outputs = {{QStringLiteral("DP-1"),
                     {.path = QStringLiteral("/offline/image.jpg"),
                      .fit = QStringLiteral("tile")}}},
    };
    QString error;
    const auto parsed = wallpaperConfigFromJson(wallpaperConfigToJson(config), error);
    QVERIFY2(parsed.has_value(), qPrintable(error));
    QCOMPARE(*parsed, config);
    const auto defaultJson = wallpaperConfigToJson(WallpaperConfig());
    auto duplicate = defaultJson;
    duplicate.replace(QStringLiteral("\"enabled\":false"),
                      QStringLiteral("\"enabled\":false,\"enabled\":true"));
    QVERIFY(!wallpaperConfigFromJson(duplicate, error));
    const QList<QString> invalidJson{
        QStringLiteral("[]"),
        QStringLiteral("{\"enabled\":false,\"default\":{},\"outputs\":{}}"),
        defaultJson + QStringLiteral("{}"),
        QStringLiteral("{\"enabled\":false,\"default\":{\"path\":\"\\ud800\",\"fit\":\"cover\"},\"outputs\":{}}"),
    };
    for (const auto &json : invalidJson) {
      QVERIFY(!wallpaperConfigFromJson(json, error));
      QVERIFY(!error.isEmpty());
    }
    const auto validObject = wallpaperConfigToObject(config);
    auto rejectedObject = validObject;
    rejectedObject.insert(QStringLiteral("future"), false);
    QVERIFY(!wallpaperConfigFromJson(QString::fromUtf8(QJsonDocument(rejectedObject).toJson()), error));
    rejectedObject = validObject;
    rejectedObject.insert(QStringLiteral("enabled"), 1);
    QVERIFY(!wallpaperConfigFromJson(QString::fromUtf8(QJsonDocument(rejectedObject).toJson()), error));
    const QStringList badPaths{QStringLiteral("relative.png"), QStringLiteral("file:///tmp/image.png"),
                              QStringLiteral("/bad\nname.png"), QStringLiteral("/") + QString(4096, QLatin1Char('x'))};
    for (const auto &path : badPaths) {
      auto bad = config;
      bad.defaultAssignment.path = path;
      QVERIFY(!isValidWallpaperConfig(bad));
    }
    auto bad = config;
    bad.defaultAssignment.fit = QStringLiteral("stretch");
    QVERIFY(!isValidWallpaperConfig(bad));
    bad = config;
    bad.outputs.insert(QStringLiteral("desc:Monitor"), config.defaultAssignment);
    QVERIFY(!isValidWallpaperConfig(bad));
    bad = config;
    bad.defaultAssignment.path.clear();
    QVERIFY(!isValidWallpaperConfig(bad));
    bad.enabled = false;
    QVERIFY(isValidWallpaperConfig(bad));
    bad = config;
    bad.outputs.clear();
    for (int index = 0; index < 32; ++index) {
      bad.outputs.insert(QStringLiteral("DP-%1").arg(index), config.defaultAssignment);
    }
    QVERIFY(isValidWallpaperConfig(bad));
    bad.outputs.insert(QStringLiteral("DP-32"), config.defaultAssignment);
    QVERIFY(!isValidWallpaperConfig(bad));
  }

  void persistsWallpaperWithoutFilesystemAccessAndRecoversIt() {
    using namespace HyprShelld;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY(loaded.success);
    auto next = loaded.state;
    next.barHeight = 53;
    next.wallpaper = {.enabled = true,
                      .defaultAssignment = {.path = QStringLiteral("/not-present/雪, wallpaper.png"),
                                            .fit = QStringLiteral("contain"),
                                            .mode = QStringLiteral("appearance"),
                                            .lightPath = QStringLiteral("/not-present/light.jpg"),
                                            .darkPath = QStringLiteral("/not-present/dark.png")},
                      .outputs = {{QStringLiteral("DP-99"),
                                   {.path = QStringLiteral("/disconnected/image.jpg"),
                                    .fit = QStringLiteral("tile"),
                                    .mode = QStringLiteral("appearance"),
                                    .lightPath = QStringLiteral("/disconnected/light.png"),
                                    .darkPath = QStringLiteral("/disconnected/dark.jpg")}}},
                      .folders = {QStringLiteral("/not-present/雪, pictures"),
                                  QStringLiteral("/not-present/second")}};
    next.revision = 9007199254740993ULL;
    QString error;
    QVERIFY2(store.persist(loaded.state, next, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, next);
    auto disabled = next;
    disabled.wallpaper.enabled = false;
    ++disabled.revision;
    QVERIFY2(store.persist(next, disabled, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, disabled);
    QVERIFY(writeFile(paths.activeFile, QByteArrayLiteral("damaged")));
    const auto recovered = store.load();
    QVERIFY(recovered.success);
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(recovered.state, disabled);
    auto invalid = disabled;
    invalid.wallpaper.outputs.begin()->darkPath.clear();
    const auto before = readFile(paths.activeFile);
    QVERIFY(!store.persist(disabled, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), before);
    auto reset = disabled;
    reset.wallpaper = WallpaperConfig();
    ++reset.revision;
    QVERIFY(store.persist(disabled, reset, std::nullopt, error));
    QCOMPARE(store.load().state, reset);
    QCOMPARE(reset.barHeight, 53U);
  }

  void wallpaperFoldersAreOrderedExplicitAndBounded() {
    using namespace HyprShelld;
    WallpaperConfig config;
    QVERIFY(config.folders.isEmpty());
    QCOMPARE(wallpaperConfigToObject(config).value(QStringLiteral("folders")),
             QJsonValue(QJsonArray{}));
    config.folders = {QStringLiteral("/missing/雪, pictures"),
                      QStringLiteral("/missing/second"), QStringLiteral("/")};
    QVERIFY(isValidWallpaperConfig(config));
    QString error;
    auto parsed = wallpaperConfigFromJson(wallpaperConfigToJson(config), error);
    QVERIFY2(parsed.has_value(), qPrintable(error));
    QCOMPARE(parsed->folders, config.folders);
    config.folders.clear();
    for (int index = 0; index < 16; ++index)
      config.folders.append(QStringLiteral("/missing/folder-%1").arg(index));
    QVERIFY(isValidWallpaperConfig(config));
    config.folders.append(QStringLiteral("/missing/folder-16"));
    QVERIFY(!isValidWallpaperConfig(config));
    config.folders = {QStringLiteral("/") + QString(4095, QLatin1Char('x'))};
    QVERIFY(isValidWallpaperConfig(config));
    config.folders[0] += QLatin1Char('x');
    QVERIFY(!isValidWallpaperConfig(config));
    auto legacy = wallpaperConfigToObject(WallpaperConfig{});
    legacy.remove(QStringLiteral("folders"));
    legacy.remove(QStringLiteral("transition"));
    parsed = wallpaperConfigFromJson(QString::fromUtf8(QJsonDocument(legacy).toJson()), error);
    QVERIFY2(parsed.has_value(), qPrintable(error));
    QVERIFY(parsed->folders.isEmpty());
    QCOMPARE(wallpaperConfigToObject(*parsed).size(), 5);
    auto duplicate = wallpaperConfigToJson(WallpaperConfig{});
    duplicate.replace(QStringLiteral("\"folders\":[]"),
                      QStringLiteral("\"folders\":[],\"f\\u006flders\":[]"));
    QVERIFY(!wallpaperConfigFromJson(duplicate, error));
  }

  void rejectsMalformedWallpaperFolders_data() {
    QTest::addColumn<QJsonValue>("folders");
    QTest::newRow("not-array") << QJsonValue(QStringLiteral("/pictures"));
    QTest::newRow("null") << QJsonValue(QJsonValue::Null);
    QTest::newRow("nested-array") << QJsonValue(QJsonArray{QJsonArray{}});
    QTest::newRow("non-string") << QJsonValue(QJsonArray{false});
    QTest::newRow("empty-path") << QJsonValue(QJsonArray{QString()});
    QTest::newRow("relative") << QJsonValue(QJsonArray{QStringLiteral("Pictures")});
    QTest::newRow("url") << QJsonValue(QJsonArray{QStringLiteral("file:///pictures")});
    QTest::newRow("remote-url") << QJsonValue(QJsonArray{QStringLiteral("smb://host/pictures")});
    QTest::newRow("control") << QJsonValue(QJsonArray{QStringLiteral("/pictures\nprivate")});
    QTest::newRow("nul") << QJsonValue(QJsonArray{QStringLiteral("/pictures") + QChar::Null});
    QTest::newRow("unpaired-surrogate") << QJsonValue(QJsonArray{QStringLiteral("/") + QChar(0xd800)});
    QTest::newRow("too-long") << QJsonValue(QJsonArray{QStringLiteral("/") + QString(4096, QLatin1Char('x'))});
    QTest::newRow("utf8-too-long") << QJsonValue(QJsonArray{QStringLiteral("/") + QString(2048, QChar(0x00e9))});
    QTest::newRow("duplicate") << QJsonValue(QJsonArray{QStringLiteral("/pictures"), QStringLiteral("/pictures")});
    QTest::newRow("dot-segment") << QJsonValue(QJsonArray{QStringLiteral("/pictures/.")});
    QTest::newRow("parent-segment") << QJsonValue(QJsonArray{QStringLiteral("/pictures/../other")});
    QTest::newRow("repeated-separator") << QJsonValue(QJsonArray{QStringLiteral("/pictures//wallpapers")});
    QTest::newRow("trailing-separator") << QJsonValue(QJsonArray{QStringLiteral("/pictures/")});
    QJsonArray tooMany;
    for (int index = 0; index < 17; ++index)
      tooMany.append(QStringLiteral("/pictures/%1").arg(index));
    QTest::newRow("too-many") << QJsonValue(tooMany);
  }

  void rejectsMalformedWallpaperFolders() {
    using namespace HyprShelld;
    QFETCH(QJsonValue, folders);
    auto object = wallpaperConfigToObject(WallpaperConfig{});
    object.insert(QStringLiteral("folders"), folders);
    QString error;
    QVERIFY(!wallpaperConfigFromJson(QString::fromUtf8(QJsonDocument(object).toJson()), error));
    QVERIFY(!error.isEmpty());
    if (folders.isArray()) {
      WallpaperConfig direct;
      bool allStrings = true;
      for (const auto &value : folders.toArray()) {
        allStrings &= value.isString();
        direct.folders.append(value.toString());
      }
      if (allStrings)
        QVERIFY(!isValidWallpaperConfig(direct));
    }
  }

  void wallpaperFolderRemovalPreservesImagesAndOtherSettings() {
    using namespace HyprShelld;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    const auto folder = directory.filePath(QStringLiteral("chosen"));
    const auto image = folder + QStringLiteral("/keep.png");
    const auto original = QByteArrayLiteral("original untouched image data");
    QVERIFY(writeFile(image, original));
    auto selected = initial.state;
    selected.wallpaper.defaultAssignment.path = image;
    selected.wallpaper.folders = {folder, QStringLiteral("/missing/preserved")};
    selected.revision = 1;
    QString error;
    QVERIFY(store.persist(initial.state, selected, std::nullopt, error));
    auto unrelated = selected;
    unrelated.barHeight = 62;
    unrelated.appearanceMode = QStringLiteral("light");
    unrelated.searchExperience.webEngine = QStringLiteral("qwant");
    unrelated.revision = 2;
    QVERIFY(store.persist(selected, unrelated, std::nullopt, error));
    QCOMPARE(store.load().state.wallpaper, selected.wallpaper);
    auto removed = unrelated;
    removed.wallpaper.folders.clear();
    removed.revision = 3;
    QVERIFY(store.persist(unrelated, removed, std::nullopt, error));
    QCOMPARE(store.load().state, removed);
    QCOMPARE(removed.wallpaper.defaultAssignment.path, image);
    QCOMPARE(readFile(image), original);
    auto invalid = removed;
    invalid.wallpaper.folders = {folder, folder};
    invalid.revision = 4;
    const auto before = readFile(paths.activeFile);
    QVERIFY(!store.persist(removed, invalid, std::nullopt, error));
    QCOMPARE(readFile(paths.activeFile), before);
    QCOMPARE(readFile(image), original);
  }

  void migratesFormatElevenWithEmptyLibraryWithoutAdvancingRevision_data() {
    QTest::addColumn<bool>("recover");
    QTest::newRow("active") << false;
    QTest::newRow("last-good") << true;
  }

  void migratesFormatElevenWithEmptyLibraryWithoutAdvancingRevision() {
    using namespace HyprShelld;
    QFETCH(bool, recover);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto previous = initial.state;
    previous.timeHourCycle = QStringLiteral("12h");
    previous.wallpaper = {.enabled = true,
        .defaultAssignment = {.path = QStringLiteral("/retained.png"),
                              .fit = QStringLiteral("contain"),
                              .mode = QStringLiteral("appearance"),
                              .lightPath = QStringLiteral("/light.png"),
                              .darkPath = QStringLiteral("/dark.jpg")},
        .outputs = {{QStringLiteral("DP-99"), {.path = QStringLiteral("/offline.png")}}}};
    previous.barHeight = 54;
    previous.revision = 9007199254740993ULL;
    QString error;
    QVERIFY(store.persist(initial.state, previous, std::nullopt, error));
    auto object = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    object.insert(QStringLiteral("formatVersion"), 11);
    auto wallpaper = object.value(QStringLiteral("wallpaper")).toObject();
    wallpaper.remove(QStringLiteral("folders"));
    wallpaper.remove(QStringLiteral("transition"));
    object.insert(QStringLiteral("wallpaper"), wallpaper);
    const auto oldBytes = QJsonDocument(object).toJson();
    QVERIFY(writeFile(paths.activeFile, recover ? QByteArrayLiteral("damaged") : oldBytes));
    QVERIFY(writeFile(paths.recoveryFile, oldBytes));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, previous);
    QCOMPARE(migrated.recoveryState, recover ? ConfigRecoveryState::Recovered : ConfigRecoveryState::Normal);
    const auto stored = readFile(paths.activeFile);
    QCOMPARE(stored, readFile(paths.recoveryFile));
    QCOMPARE(QJsonDocument::fromJson(stored).object().value(QStringLiteral("formatVersion")).toInteger(), currentConfigFormatVersion);
    QCOMPARE(QJsonDocument::fromJson(stored).object().value(QStringLiteral("wallpaper"))
                 .toObject().value(QStringLiteral("folders")), QJsonValue(QJsonArray{}));
    QCOMPARE(store.load().state, previous);
    QCOMPARE(readFile(paths.activeFile), stored);
  }

  void wallpaperPairsResolveOnlyTheSuppliedAppearanceAndRetainOtherImages() {
    using namespace HyprShelld;
    WallpaperAssignment assignment{
        .path = QStringLiteral("/offline/single.png"),
        .fit = QStringLiteral("contain"),
        .mode = QStringLiteral("appearance"),
        .lightPath = QStringLiteral("/offline/雪, day.jpg"),
        .darkPath = QStringLiteral("/offline/moon.png")};
    QCOMPARE(wallpaperPathForAppearance(assignment, QStringLiteral("light")),
             assignment.lightPath);
    QCOMPARE(wallpaperPathForAppearance(assignment, QStringLiteral("dark")),
             assignment.darkPath);
    QVERIFY(wallpaperPathForAppearance(assignment, QStringLiteral("auto")).isEmpty());
    QVERIFY(wallpaperPathForAppearance(assignment, QString()).isEmpty());
    WallpaperConfig config{.enabled = true, .defaultAssignment = assignment};
    QString error;
    const auto parsed = wallpaperConfigFromJson(wallpaperConfigToJson(config), error);
    QVERIFY2(parsed.has_value(), qPrintable(error));
    QCOMPARE(*parsed, config);
    const auto pair = config.defaultAssignment;
    config.defaultAssignment.mode = QStringLiteral("static");
    QCOMPARE(wallpaperPathForAppearance(config.defaultAssignment, QString()), pair.path);
    const auto single = wallpaperConfigFromJson(wallpaperConfigToJson(config), error);
    QVERIFY(single.has_value());
    QCOMPARE(single->defaultAssignment.lightPath, pair.lightPath);
    QCOMPARE(single->defaultAssignment.darkPath, pair.darkPath);
    QCOMPARE(single->defaultAssignment.fit, pair.fit);
    config.defaultAssignment.mode = QStringLiteral("appearance");
    QCOMPARE(config.defaultAssignment, pair);
    config.defaultAssignment.mode = QStringLiteral("future");
    QVERIFY(!isValidWallpaperConfig(config));
    QVERIFY(wallpaperPathForAppearance(config.defaultAssignment, QStringLiteral("dark")).isEmpty());
  }

  void wallpaperPairsRequireCompleteActiveSelectionsButKeepDormantValues() {
    using namespace HyprShelld;
    WallpaperConfig config{
        .enabled = true,
        .defaultAssignment = {.mode = QStringLiteral("appearance"),
                              .lightPath = QStringLiteral("/light.png"),
                              .darkPath = QStringLiteral("/dark.png")}};
    QVERIFY(isValidWallpaperConfig(config));
    auto candidate = config;
    candidate.defaultAssignment.lightPath.clear();
    QVERIFY(!isValidWallpaperConfig(candidate));
    candidate.enabled = false;
    QVERIFY(isValidWallpaperConfig(candidate));
    candidate.defaultAssignment.darkPath.clear();
    QVERIFY(isValidWallpaperConfig(candidate));
    candidate.outputs.insert(QStringLiteral("DP-1"), candidate.defaultAssignment);
    QVERIFY(!isValidWallpaperConfig(candidate));
    candidate.outputs[QStringLiteral("DP-1")] = config.defaultAssignment;
    QVERIFY(isValidWallpaperConfig(candidate));
    candidate = config;
    candidate.defaultAssignment.mode = QStringLiteral("static");
    QVERIFY(!isValidWallpaperConfig(candidate));
    candidate.defaultAssignment.path = QStringLiteral("/single.png");
    QVERIFY(isValidWallpaperConfig(candidate));
    // Inactive selections still require well-formed absolute paths if present.
    candidate.defaultAssignment.lightPath = QStringLiteral("relative.png");
    QVERIFY(!isValidWallpaperConfig(candidate));
    candidate = config;
    candidate.defaultAssignment.path = QStringLiteral("relative.png");
    QVERIFY(!isValidWallpaperConfig(candidate));
    for (const auto &path : {QStringLiteral("/line\nbreak.png"),
                            QStringLiteral("/") + QString(2048, QChar(0x00e9)),
                            QStringLiteral("/") + QChar(0xd800)}) {
      candidate = config;
      candidate.defaultAssignment.darkPath = path;
      QVERIFY(!isValidWallpaperConfig(candidate));
    }
  }

  void wallpaperLegacyWireNormalizesButPartialAndAmbiguousPairsAreRejected() {
    using namespace HyprShelld;
    const QJsonObject legacy{{QStringLiteral("path"), QStringLiteral("/old.png")},
                             {QStringLiteral("fit"), QStringLiteral("tile")}};
    QJsonObject object{{QStringLiteral("enabled"), true},
                       {QStringLiteral("default"), legacy},
                       {QStringLiteral("outputs"),
                        QJsonObject{{QStringLiteral("DP-1"), legacy}}}};
    const auto asJson = [](const QJsonObject &value) {
      return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
    };
    QString error;
    const auto parsed = wallpaperConfigFromJson(asJson(object), error);
    QVERIFY2(parsed.has_value(), qPrintable(error));
    QCOMPARE(parsed->defaultAssignment.mode, QStringLiteral("static"));
    QCOMPARE(parsed->outputs.value(QStringLiteral("DP-1")), parsed->defaultAssignment);
    const auto canonical = wallpaperConfigToObject(*parsed);
    QCOMPARE(canonical.value(QStringLiteral("default")).toObject().size(), 6);
    const QStringList pairFields{QStringLiteral("mode"), QStringLiteral("lightPath"),
                                QStringLiteral("darkPath")};
    for (int subset = 1; subset < 7; ++subset) {
      auto incomplete = legacy;
      for (int bit = 0; bit < 3; ++bit) {
        if (subset & (1 << bit))
          incomplete.insert(pairFields.at(bit), QStringLiteral(""));
      }
      object.insert(QStringLiteral("default"), incomplete);
      QVERIFY(!wallpaperConfigFromJson(asJson(object), error));
    }
    for (const auto &field : pairFields) {
      auto invalid = canonical.value(QStringLiteral("default")).toObject();
      invalid.insert(field, false);
      object.insert(QStringLiteral("default"), invalid);
      QVERIFY(!wallpaperConfigFromJson(asJson(object), error));
      auto duplicate = asJson(canonical);
      const auto key = QStringLiteral("\"%1\":").arg(field);
      duplicate.insert(duplicate.indexOf(key), key + QStringLiteral("\"\","));
      QVERIFY(!wallpaperConfigFromJson(duplicate, error));
    }
    auto unknown = canonical.value(QStringLiteral("default")).toObject();
    unknown.remove(QStringLiteral("mode"));
    unknown.insert(QStringLiteral("future"), QStringLiteral("static"));
    object.insert(QStringLiteral("default"), unknown);
    QVERIFY(!wallpaperConfigFromJson(asJson(object), error));
  }

  void wallpaperMaximumRetainedPathsRoundTripWithinSnapshotBounds() {
    using namespace HyprShelld;
    // Every non-leading character expands to two bytes when JSON encoded.
    const auto path = QStringLiteral("/") + QString(4095, QLatin1Char('"'));
    WallpaperConfig config{
        .enabled = true,
        .defaultAssignment = {.path = path, .mode = QStringLiteral("appearance"),
                              .lightPath = path, .darkPath = path,
                              .rotation = {.folder = path}}};
    for (int index = 0; index < 32; ++index) {
      const auto connector = QStringLiteral("DP-%1-").arg(index) + QString(118, QLatin1Char('x'));
      config.outputs.insert(connector, config.defaultAssignment);
    }
    for (int index = 0; index < 16; ++index) {
      const auto prefix = QStringLiteral("/folder%1").arg(index);
      config.folders.append(prefix + QString(4096 - prefix.size(), QLatin1Char('"')));
    }
    QVERIFY(isValidWallpaperConfig(config));
    const auto json = wallpaperConfigToJson(config);
    QVERIFY(json.toUtf8().size() > 1024 * 1024);
    QVERIFY(json.toUtf8().size() <= WallpaperSettings::maximumJsonBytes);
    QString error;
    const auto parsed = wallpaperConfigFromJson(json, error);
    QVERIFY2(parsed.has_value(), qPrintable(error));
    QCOMPARE(*parsed, config);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const ConfigStore store(pathsFor(directory.path()));
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto next = initial.state;
    next.wallpaper = config;
    next.revision = 1;
    QVERIFY2(store.persist(initial.state, next, std::nullopt, error), qPrintable(error));
    QCOMPARE(store.load().state, next);
    config.defaultAssignment.darkPath += QLatin1Char('x');
    QVERIFY(!isValidWallpaperConfig(config));
    QVERIFY(!wallpaperConfigFromJson(QString(WallpaperSettings::maximumJsonBytes + 1,
                                            QLatin1Char(' ')), error));
  }

  void migratesFormatTenStaticWallpaperWithoutAdvancingRevision_data() {
    QTest::addColumn<bool>("recover");
    QTest::newRow("active") << false;
    QTest::newRow("recovery") << true;
  }

  void migratesFormatTenStaticWallpaperWithoutAdvancingRevision() {
    using namespace HyprShelld;
    QFETCH(bool, recover);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto initial = store.load();
    QVERIFY(initial.success);
    auto previous = initial.state;
    previous.timeHourCycle = QStringLiteral("12h");
    previous.barHeight = 57;
    previous.appearanceMode = QStringLiteral("light");
    previous.launcherFavoriteDesktopIds = {QStringLiteral("kept.desktop")};
    previous.wallpaper = {
        .enabled = true,
        .defaultAssignment = {.path = QStringLiteral("/offline/雪, \"day\".png"),
                              .fit = QStringLiteral("contain")},
        .outputs = {{QStringLiteral("DP-99"),
                     {.path = QStringLiteral("/disconnected/old.jpg"),
                      .fit = QStringLiteral("tile")}}}};
    previous.revision = 9007199254740993ULL;
    QString error;
    QVERIFY(store.persist(initial.state, previous, std::nullopt, error));
    auto snapshot = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    snapshot.insert(QStringLiteral("formatVersion"), 10);
    auto wallpaper = wallpaperConfigToObject(previous.wallpaper);
    wallpaper.remove(QStringLiteral("folders"));
    wallpaper.remove(QStringLiteral("transition"));
    const auto legacyAssignment = [](QJsonObject assignment) {
      assignment.remove(QStringLiteral("mode"));
      assignment.remove(QStringLiteral("lightPath"));
      assignment.remove(QStringLiteral("darkPath"));
      assignment.remove(QStringLiteral("rotation"));
      return assignment;
    };
    wallpaper.insert(QStringLiteral("default"),
                     legacyAssignment(wallpaper.value(QStringLiteral("default")).toObject()));
    wallpaper.insert(QStringLiteral("outputs"), QJsonObject{
        {QStringLiteral("DP-99"), legacyAssignment(WallpaperSettings::assignmentToObject(
                                      previous.wallpaper.outputs.first()))}});
    snapshot.insert(QStringLiteral("wallpaper"), wallpaper);
    const auto bytes = QJsonDocument(snapshot).toJson();
    QVERIFY(writeFile(paths.activeFile, recover ? QByteArrayLiteral("damaged") : bytes));
    QVERIFY(writeFile(paths.recoveryFile, bytes));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, previous);
    QCOMPARE(migrated.recoveryState, recover ? ConfigRecoveryState::Recovered
                                             : ConfigRecoveryState::Normal);
    const auto stored = readFile(paths.activeFile);
    QCOMPARE(stored, readFile(paths.recoveryFile));
    const auto object = QJsonDocument::fromJson(stored).object();
    QCOMPARE(object.value(QStringLiteral("formatVersion")).toInteger(), currentConfigFormatVersion);
    QCOMPARE(object.value(QStringLiteral("wallpaper")).toObject(),
             wallpaperConfigToObject(previous.wallpaper));
    QCOMPARE(store.load().state, previous);
    QCOMPARE(readFile(paths.activeFile), stored);
  }

  void migratesFormatNineWallpaperOffWithoutAdvancingRevision() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto defaults = store.load();
    QVERIFY(defaults.success);
    auto previous = defaults.state;
    previous.timeHourCycle = QStringLiteral("12h");
    previous.revision = 37;
    previous.barHeight = 57;
    previous.launcherFavoriteDesktopIds = {QStringLiteral("kept.desktop")};
    QString error;
    QVERIFY(store.persist(defaults.state, previous, std::nullopt, error));
    auto object = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    object.insert(QStringLiteral("formatVersion"), 9);
    object.remove(QStringLiteral("wallpaper"));
    QVERIFY(writeFile(paths.activeFile, QJsonDocument(object).toJson()));
    QVERIFY(QFile::remove(paths.recoveryFile));
    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, previous);
    QCOMPARE(migrated.state.wallpaper, HyprShelld::WallpaperConfig());
    QCOMPARE(migrated.recoveryState, ConfigRecoveryState::Normal);
    QCOMPARE(QJsonDocument::fromJson(readFile(paths.activeFile)).object()
                 .value(QStringLiteral("formatVersion")).toInteger(), currentConfigFormatVersion);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void malformedStoredWallpaperRecoversPreviousCompleteSnapshot() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    auto bytes = readFile(paths.activeFile);
    QVERIFY(bytes.contains("\"wallpaper\":{"));
    bytes.replace("\"wallpaper\":{", "\"wallpaper\":{\"enabled\":true,");
    QVERIFY(writeFile(paths.activeFile, bytes));
    const auto recovered = store.load();
    QVERIFY(recovered.success);
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(recovered.state.wallpaper, HyprShelld::WallpaperConfig());
  }

  void createsNormalCoreDefaultsOnFirstRun() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());

    const auto loaded = ConfigStore(paths).load();

    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.state, freshState());
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Normal);
    QVERIFY(!loaded.legacyWorkspaceSettings.has_value());
    QVERIFY(!loaded.legacyWorkspaceRetirementPending);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));

    const auto object =
        QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(object.size(), 55);
    QCOMPARE(object.value("applicationThemesEnabled"), QJsonValue(false));
    QCOMPARE(object.value(QStringLiteral("mapProvider")).toString(), QStringLiteral("ask"));
    QCOMPARE(object.value(QStringLiteral("controlStyle")).toString(), QStringLiteral("simple"));
    QCOMPARE(object.value(QStringLiteral("automaticTimeZone")), QJsonValue(false));
    QCOMPARE(object.value(QStringLiteral("timeFormatSharing")), QJsonValue(false));
    QCOMPARE(object.value(QStringLiteral("standaloneBarVisibilityMode")), QJsonValue("always"));
    QCOMPARE(object.value(QStringLiteral("standaloneDockOutput")), QJsonValue(QString()));
    QCOMPARE(object.value(QStringLiteral("standaloneDockEdge")).toString(), QStringLiteral("bottom"));
    QCOMPARE(object.value(QStringLiteral("connectedFrameOutput")), QJsonValue(QString()));
    QCOMPARE(object.value(QStringLiteral("dockItemSpacing")), QJsonValue(13));
    QCOMPARE(object.value(QStringLiteral("dockIconSize")), QJsonValue(48));
    QCOMPARE(object.value(QStringLiteral("hideLockScreenNotifications")), QJsonValue(true));
    QCOMPARE(object.value(QStringLiteral("dockEnabled")), QJsonValue(false));
    QCOMPARE(object.value(QStringLiteral("connectedFrameEnabled")), QJsonValue(false));
    QCOMPARE(object.value(QStringLiteral("frameRailThickness")), QJsonValue(8));
    QCOMPARE(object.value(QStringLiteral("frameInnerRadius")), QJsonValue(19));
    QCOMPARE(object.value(QStringLiteral("formatVersion")).toInteger(), currentConfigFormatVersion);
    QCOMPARE(object.value(QStringLiteral("wallpaper")).toObject(),
             HyprShelld::wallpaperConfigToObject(HyprShelld::WallpaperConfig()));
    QCOMPARE(object.value(QStringLiteral("revision")).toString(),
             QStringLiteral("0"));
    QCOMPARE(object.value(QStringLiteral("barHeight")).toInteger(), 46);
    QCOMPARE(object.value(QStringLiteral("shellBorderEnabled")).toBool(), true);
    QCOMPARE(object.value(QStringLiteral("shellBorderWidth")).toInteger(), 1);
    QCOMPARE(object.value(QStringLiteral("shellBorderRadius")).toInteger(), 19);
    QCOMPARE(object.value(QStringLiteral("syncHyprlandWindowBorders")).toBool(),
             true);
    QCOMPARE(object.value(QStringLiteral("shellInnerSpacing")).toInteger(), 8);
    QCOMPARE(object.value(QStringLiteral("shellOuterSpacing")).toInteger(), 12);
    QCOMPARE(object.value(QStringLiteral("syncHyprlandWindowSpacing")).toBool(),
             true);
    QCOMPARE(object.value(QStringLiteral("appearanceMode")).toString(),
             QStringLiteral("dark"));
    QCOMPARE(object.value(QStringLiteral("appearanceAutomation"))
                 .toObject()
                 .value(QStringLiteral("source"))
                 .toString(),
             QStringLiteral("desktop"));
    QCOMPARE(object.value(QStringLiteral("nightLight"))
                 .toObject()
                 .value(QStringLiteral("enabled"))
                 .toBool(),
             false);
    QCOMPARE(
        object.value(QStringLiteral("launcherFavoriteDesktopIds")).toArray(),
        QJsonArray());
    const auto searchExperience =
        object.value(QStringLiteral("searchExperience")).toObject();
    QCOMPARE(
        searchExperience.value(QStringLiteral("defaultSurfaceMode")).toString(),
        QStringLiteral("full-launcher"));
    QCOMPARE(searchExperience.value(QStringLiteral("applicationResultsEnabled"))
                 .toBool(),
             true);
    QCOMPARE(
        searchExperience.value(QStringLiteral("webResultsEnabled")).toBool(),
        true);
    QCOMPARE(searchExperience.value(QStringLiteral("webEngine")).toString(),
             QStringLiteral("duckduckgo"));
    const auto searchFilesystem =
        object.value(QStringLiteral("searchFilesystem")).toObject();
    QCOMPARE(searchFilesystem.value(QStringLiteral("enabled")).toBool(), false);
    QCOMPARE(searchFilesystem.value(QStringLiteral("roots")).toArray(),
             QJsonArray());
    QCOMPARE(searchFilesystem.value(QStringLiteral("includeHidden")).toBool(),
             false);
    QCOMPARE(searchFilesystem.value(QStringLiteral("followSymlinks")).toBool(),
             false);
    QCOMPARE(
        searchFilesystem.value(QStringLiteral("includeNestedMounts")).toBool(),
        false);
    QCOMPARE(searchFilesystem.value(QStringLiteral("allowRemoteFilesystems"))
                 .toBool(),
             false);
    QCOMPARE(
        searchFilesystem.value(QStringLiteral("searchTextAndMarkupContents"))
            .toBool(),
        false);
    QCOMPARE(searchFilesystem.value(QStringLiteral("searchSourceCodeContents"))
                 .toBool(),
             false);
    QCOMPARE(searchFilesystem.value(QStringLiteral("searchDocumentContents"))
                 .toBool(),
             false);
    QCOMPARE(searchFilesystem.value(QStringLiteral("searchDocumentProperties"))
                 .toBool(),
             false);
    QCOMPARE(
        searchFilesystem.value(QStringLiteral("searchMediaMetadata")).toBool(),
        false);
    QCOMPARE(searchFilesystem.value(QStringLiteral("searchEmbeddedGpsLocation"))
                 .toBool(),
             false);
    QCOMPARE(
        searchFilesystem.value(QStringLiteral("searchUserExtendedAttributes"))
            .toBool(),
        false);
    QCOMPARE(
        searchFilesystem.value(QStringLiteral("maximumExtractedInputSizeMiB"))
            .toInteger(),
        5);
    QCOMPARE(
        searchFilesystem.value(QStringLiteral("showMatchedExcerpts")).toBool(),
        false);
    QVERIFY(!object.contains(QStringLiteral("workspaceSwitcher")));
  }

  void persistsAndReloadsOnlyCoreState() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));

    auto next = loaded.state;
    next.barHeight = 64;
    next.shellBorderEnabled = false;
    next.shellBorderWidth = 7;
    next.shellBorderRadius = 3;
    next.syncHyprlandWindowBorders = false;
    next.shellInnerSpacing = 0;
    next.shellOuterSpacing = 32;
    next.syncHyprlandWindowSpacing = false;
    next.appearanceMode = QStringLiteral("light");
    next.appearanceAutomation.source = QStringLiteral("schedule");
    next.appearanceAutomation.schedule.mode = QStringLiteral("location");
    next.appearanceAutomation.schedule.darkStartMinute = 1190;
    next.appearanceAutomation.schedule.lightStartMinute = 415;
    next.appearanceAutomation.schedule.hasLocation = true;
    next.appearanceAutomation.schedule.latitude = 40.7128;
    next.appearanceAutomation.schedule.longitude = -74.0060;
    next.nightLight.enabled = true;
    next.nightLight.automatic = true;
    next.nightLight.schedule.mode = QStringLiteral("time");
    next.nightLight.schedule.darkStartMinute = 1230;
    next.nightLight.schedule.lightStartMinute = 390;
    next.nightLight.nightTemperature = 3600;
    next.nightLight.dayTemperature = 6800;
    next.nightLight.gradual = false;
    next.nightLight.nightBrightness = 80;
    next.nightLight.twilight = true;
    next.launcherFavoriteDesktopIds = {
        QStringLiteral("org.example.Missing.desktop"),
        QStringLiteral("org.example.Present.desktop"),
    };
    next.searchExperience = {
        .defaultSurfaceMode = QStringLiteral("search-bar"),
        .applicationResultsEnabled = false,
        .webResultsEnabled = false,
        .webEngine = QStringLiteral("brave"),
    };
    next.searchFilesystem = {
        .enabled = true,
        .roots =
            {
                {
                    .path = QStringLiteral("/home/example/Documents"),
                    .excludedRelativePathPrefixes =
                        {
                            QStringLiteral("Private"),
                            QStringLiteral("Projects/generated"),
                        },
                },
                {
                    .path = QStringLiteral("/srv/reference"),
                    .excludedRelativePathPrefixes = {},
                },
            },
        .includeHidden = true,
        .followSymlinks = true,
        .includeNestedMounts = true,
        .allowRemoteFilesystems = true,
        .searchTextAndMarkupContents = true,
        .searchSourceCodeContents = true,
        .searchDocumentContents = true,
        .searchDocumentProperties = true,
        .searchMediaMetadata = true,
        .searchEmbeddedGpsLocation = true,
        .searchUserExtendedAttributes = true,
        .maximumExtractedInputSize = SearchFilesystemInputSizeMiB::MiB25,
        .showMatchedExcerpts = true,
    };
    next.revision = 1;
    QString error;
    QVERIFY2(store.persist(loaded.state, next, loaded.legacyWorkspaceSettings,
                           error),
             qPrintable(error));

    const auto reloaded = ConfigStore(paths).load();
    QVERIFY2(reloaded.success, qPrintable(reloaded.error));
    QCOMPARE(reloaded.state, next);
    QCOMPARE(reloaded.recoveryState, ConfigRecoveryState::Normal);
    QVERIFY(!reloaded.legacyWorkspaceSettings.has_value());
    QVERIFY(!reloaded.legacyWorkspaceRetirementPending);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    const auto object =
        QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QVERIFY(!object.contains(QStringLiteral("workspaceSwitcher")));
    const auto favorites =
        object.value(QStringLiteral("launcherFavoriteDesktopIds")).toArray();
    QCOMPARE(favorites.size(), 2);
    QCOMPARE(favorites.at(0).toString(),
             QStringLiteral("org.example.Missing.desktop"));
    QCOMPARE(favorites.at(1).toString(),
             QStringLiteral("org.example.Present.desktop"));
    const auto searchExperience =
        object.value(QStringLiteral("searchExperience")).toObject();
    QCOMPARE(
        searchExperience.value(QStringLiteral("defaultSurfaceMode")).toString(),
        QStringLiteral("search-bar"));
    QCOMPARE(searchExperience.value(QStringLiteral("webEngine")).toString(),
             QStringLiteral("brave"));
    const auto roots = object.value(QStringLiteral("searchFilesystem"))
                           .toObject()
                           .value(QStringLiteral("roots"))
                           .toArray();
    QCOMPARE(roots.size(), 2);
    QCOMPARE(roots.at(0).toObject().value(QStringLiteral("path")).toString(),
             QStringLiteral("/home/example/Documents"));
    QCOMPARE(roots.at(0)
                 .toObject()
                 .value(QStringLiteral("excludedRelativePathPrefixes"))
                 .toArray(),
             QJsonArray({QStringLiteral("Private"),
                         QStringLiteral("Projects/generated")}));
    QCOMPARE(roots.at(1).toObject().value(QStringLiteral("path")).toString(),
             QStringLiteral("/srv/reference"));
  }

  void validatesCompleteSearchSettingsDomains() {
    using namespace HyprShelld::SearchSettings;

    QVERIFY(isValidSurfaceMode(u"full-launcher"));
    QVERIFY(isValidSurfaceMode(u"search-bar"));
    QVERIFY(!isValidSurfaceMode(u"launcher"));
    QCOMPARE(webEngines.size(), std::size_t(10));
    QCOMPARE(defaultWebEngine, QStringView(u"duckduckgo"));
    for (const auto engine : webEngines) {
      QVERIFY(isValidWebEngine(engine));
    }
    QVERIFY(!isValidWebEngine(u"custom"));

    SearchFilesystemRoots normalized;
    QVERIFY(normalizeFilesystemRoots(
        {{.path = QStringLiteral("/home/example/../user/Documents"),
          .excludedRelativePathPrefixes =
              {
                  QStringLiteral("Private"),
                  QStringLiteral("Projects/generated"),
              }}},
        normalized));
    QCOMPARE(normalized, (SearchFilesystemRoots{{
                             .path = QStringLiteral("/home/user/Documents"),
                             .excludedRelativePathPrefixes =
                                 {
                                     QStringLiteral("Private"),
                                     QStringLiteral("Projects/generated"),
                                 },
                         }}));

    QVERIFY(!normalizeFilesystemRoots({{.path = QStringLiteral("relative")}},
                                      normalized));
    QVERIFY(!normalizeFilesystemRoots({{.path = QStringLiteral("/same")},
                                       {.path = QStringLiteral("/same/.")}},
                                      normalized));
    for (const auto &invalidPrefix : {
             QString(),
             QStringLiteral("/absolute"),
             QStringLiteral("trailing/"),
             QStringLiteral("two//slashes"),
             QStringLiteral("."),
             QStringLiteral("a/../b"),
         }) {
      QVERIFY(!normalizeFilesystemRoots(
          {{.path = QStringLiteral("/root"),
            .excludedRelativePathPrefixes = {invalidPrefix}}},
          normalized));
    }
    QVERIFY(!normalizeFilesystemRoots(
        {{.path = QStringLiteral("/root"),
          .excludedRelativePathPrefixes = {QStringLiteral("same"),
                                           QStringLiteral("same")}}},
        normalized));

    const QString maximumExclusion(maximumFilesystemExclusionBytes,
                                   QLatin1Char('e'));
    QVERIFY(normalizeFilesystemRoots(
        {{.path = QStringLiteral("/root"),
          .excludedRelativePathPrefixes = {maximumExclusion}}},
        normalized));
    QVERIFY(!normalizeFilesystemRoots(
        {{.path = QStringLiteral("/root"),
          .excludedRelativePathPrefixes = {maximumExclusion +
                                           QLatin1Char('e')}}},
        normalized));

    QStringList maximumExclusions;
    for (qsizetype index = 0; index < maximumFilesystemExclusionsPerRoot;
         ++index) {
      maximumExclusions.append(QStringLiteral("excluded-%1").arg(index));
    }
    QVERIFY(normalizeFilesystemRoots(
        {{.path = QStringLiteral("/root"),
          .excludedRelativePathPrefixes = maximumExclusions}},
        normalized));
    maximumExclusions.append(QStringLiteral("overflow"));
    QVERIFY(!normalizeFilesystemRoots(
        {{.path = QStringLiteral("/root"),
          .excludedRelativePathPrefixes = maximumExclusions}},
        normalized));

    const QString maximumTextRoot =
        QStringLiteral("/") +
        QString(maximumFilesystemSettingsTextBytes - 1, QLatin1Char('r'));
    QVERIFY(normalizeFilesystemRoots({{.path = maximumTextRoot}}, normalized));
    QVERIFY(!normalizeFilesystemRoots(
        {{.path = maximumTextRoot + QLatin1Char('r')}}, normalized));

    SearchFilesystemConfig normalizedFilesystem;
    QVERIFY(
        normalizeFilesystem(SearchFilesystemConfig(), normalizedFilesystem));
    auto enabledWithoutRoots = SearchFilesystemConfig();
    enabledWithoutRoots.enabled = true;
    QVERIFY(!normalizeFilesystem(enabledWithoutRoots, normalizedFilesystem));
    auto invalidInputSize = SearchFilesystemConfig();
    invalidInputSize.maximumExtractedInputSize =
        static_cast<SearchFilesystemInputSizeMiB>(2);
    QVERIFY(!normalizeFilesystem(invalidInputSize, normalizedFilesystem));
    auto excerptsWithoutSource = SearchFilesystemConfig();
    excerptsWithoutSource.showMatchedExcerpts = true;
    QVERIFY(!normalizeFilesystem(excerptsWithoutSource, normalizedFilesystem));
    excerptsWithoutSource.searchDocumentProperties = true;
    QVERIFY(normalizeFilesystem(excerptsWithoutSource, normalizedFilesystem));
    auto locationWithoutMedia = SearchFilesystemConfig();
    locationWithoutMedia.searchEmbeddedGpsLocation = true;
    QVERIFY(!normalizeFilesystem(locationWithoutMedia, normalizedFilesystem));
    locationWithoutMedia.searchMediaMetadata = true;
    QVERIFY(normalizeFilesystem(locationWithoutMedia, normalizedFilesystem));

    SearchFilesystemRoots maximumRoots;
    for (qsizetype index = 0; index < maximumFilesystemRoots; ++index) {
      maximumRoots.append({.path = QStringLiteral("/root-%1").arg(index)});
    }
    QVERIFY(normalizeFilesystemRoots(maximumRoots, normalized));
    maximumRoots.append({.path = QStringLiteral("/overflow")});
    QVERIFY(!normalizeFilesystemRoots(maximumRoots, normalized));
  }

  void rejectsInvalidSearchSettingsBeforeAnyPersistentWrite() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    const auto active = readFile(paths.activeFile);
    const auto recovery = readFile(paths.recoveryFile);

    const auto verifyRejected = [&](const ConfigState &next) {
      QString error;
      QVERIFY(!store.persist(loaded.state, next, std::nullopt, error));
      QVERIFY(error.contains(QStringLiteral("Searchd")));
      QCOMPARE(readFile(paths.activeFile), active);
      QCOMPARE(readFile(paths.recoveryFile), recovery);
    };

    auto invalidExperience = loaded.state;
    invalidExperience.searchExperience.webEngine = QStringLiteral("custom");
    invalidExperience.revision = 1;
    verifyRejected(invalidExperience);

    auto nonCanonicalRoot = loaded.state;
    nonCanonicalRoot.searchFilesystem.roots = {
        {.path = QStringLiteral("/home/example/../user")},
    };
    nonCanonicalRoot.revision = 1;
    verifyRejected(nonCanonicalRoot);

    auto duplicateRoots = loaded.state;
    duplicateRoots.searchFilesystem.roots = {
        {.path = QStringLiteral("/same")},
        {.path = QStringLiteral("/same/.")},
    };
    duplicateRoots.revision = 1;
    verifyRejected(duplicateRoots);

    auto invalidInputSize = loaded.state;
    invalidInputSize.searchFilesystem.maximumExtractedInputSize =
        static_cast<SearchFilesystemInputSizeMiB>(2);
    invalidInputSize.revision = 1;
    verifyRejected(invalidInputSize);

    auto excerptsWithoutSource = loaded.state;
    excerptsWithoutSource.searchFilesystem.showMatchedExcerpts = true;
    excerptsWithoutSource.revision = 1;
    verifyRejected(excerptsWithoutSource);
  }

  void validatesCompleteLauncherFavoriteDomain() {
    using HyprShelld::LauncherFavorites::isValid;

    QVERIFY(isValid({}));
    QVERIFY(isValid({QStringLiteral("x")}));
    QVERIFY(isValid({QString(512, QLatin1Char('x'))}));

    QString astralAtBoundary(510, QLatin1Char('x'));
    astralAtBoundary.append(QChar::highSurrogate(0x1f680));
    astralAtBoundary.append(QChar::lowSurrogate(0x1f680));
    QCOMPARE(astralAtBoundary.size(), 512);
    QVERIFY(isValid({astralAtBoundary}));
    astralAtBoundary.prepend(QLatin1Char('x'));
    QCOMPARE(astralAtBoundary.size(), 513);
    QVERIFY(!isValid({astralAtBoundary}));

    QStringList maximumCount;
    for (qsizetype index = 0;
         index < HyprShelld::LauncherFavorites::maximumDesktopIds; ++index) {
      maximumCount.append(QStringLiteral("app-%1.desktop").arg(index));
    }
    QVERIFY(isValid(maximumCount));

    auto tooMany = maximumCount;
    tooMany.append(QStringLiteral("overflow.desktop"));
    QVERIFY(!isValid(tooMany));
    QVERIFY(!isValid({QString()}));
    QVERIFY(!isValid({QString(513, QLatin1Char('x'))}));
    QVERIFY(!isValid(
        {QStringLiteral("same.desktop"), QStringLiteral("same.desktop")}));

    auto control = QStringLiteral("control.desktop");
    control.append(QChar::Null);
    QVERIFY(!isValid({control}));

    QString unmatchedHigh;
    unmatchedHigh.append(QChar(0xd800));
    QVERIFY(!isValid({unmatchedHigh}));
    QString unmatchedLow;
    unmatchedLow.append(QChar(0xdc00));
    QVERIFY(!isValid({unmatchedLow}));
  }

  void rejectsInvalidFavoritesBeforeAnyPersistentWrite() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    const auto active = readFile(paths.activeFile);
    const auto recovery = readFile(paths.recoveryFile);

    auto next = loaded.state;
    next.launcherFavoriteDesktopIds = {QString(), QStringLiteral("valid")};
    next.revision = 1;
    QString error;
    QVERIFY(!store.persist(loaded.state, next, std::nullopt, error));
    QVERIFY(error.contains(QStringLiteral("Launcher favorites")));
    QCOMPARE(readFile(paths.activeFile), active);
    QCOMPARE(readFile(paths.recoveryFile), recovery);
  }

  void persistsMaximumLauncherFavoritesPayload() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));

    auto next = loaded.state;
    for (int index = 0; index < 64; ++index) {
      auto desktopId =
          QStringLiteral("%1-").arg(index, 2, 10, QLatin1Char('0'));
      desktopId.append(QString(512 - desktopId.size(), QChar(0x2028)));
      QCOMPARE(desktopId.size(), 512);
      next.launcherFavoriteDesktopIds.append(desktopId);
    }
    next.revision = 1;

    QString error;
    QVERIFY2(store.persist(loaded.state, next, std::nullopt, error),
             qPrintable(error));
    const auto reloaded = store.load();
    QVERIFY2(reloaded.success, qPrintable(reloaded.error));
    QCOMPARE(reloaded.state, next);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void loadsExistingFormatOneHeights_data() {
    QTest::addColumn<quint32>("height");

    QTest::newRow("previous-minimum") << quint32(32);
    QTest::newRow("previous-default") << quint32(48);
    QTest::newRow("current-minimum") << quint32(24);
    QTest::newRow("current-default") << quint32(40);
    QTest::newRow("maximum") << quint32(96);
  }

  void loadsExistingFormatOneHeights() {
    QFETCH(quint32, height);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const auto snapshot =
        QByteArrayLiteral(
            "{\"formatVersion\":1,\"revision\":\"7\",\"barHeight\":") +
        QByteArray::number(height) + QByteArrayLiteral("}\n");
    QVERIFY(writeFile(paths.activeFile, snapshot));

    const auto loaded = ConfigStore(paths).load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.state, migratedFormatOneState(height));
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Normal);
    QVERIFY(!loaded.legacyWorkspaceSettings.has_value());
    QVERIFY(!loaded.legacyWorkspaceRetirementPending);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    const auto migrated =
        QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    QCOMPARE(migrated.value(QStringLiteral("formatVersion")).toInteger(), currentConfigFormatVersion);
    QCOMPARE(migrated.value(QStringLiteral("revision")).toString(),
             QStringLiteral("7"));
    QCOMPARE(migrated.value(QStringLiteral("barHeight")).toInteger(), height);
    QCOMPARE(migrated.value(QStringLiteral("shellBorderEnabled")).toBool(),
             true);
    QCOMPARE(migrated.value(QStringLiteral("shellBorderWidth")).toInteger(), 1);
    QCOMPARE(migrated.value(QStringLiteral("shellBorderRadius")).toInteger(),
             std::min(16U, height * 3U / 8U));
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
    QCOMPARE(migrated.value(QStringLiteral("appearanceMode")).toString(),
             QStringLiteral("dark"));
    QCOMPARE(
        migrated.value(QStringLiteral("launcherFavoriteDesktopIds")).toArray(),
        QJsonArray());
  }

  void migratesFormatTwoSpacingWithoutAdvancingRevisionAndIsIdempotent() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const auto snapshot = QByteArrayLiteral(
        "{\"formatVersion\":2,\"revision\":\"9\",\"barHeight\":56,"
        "\"shellBorderEnabled\":false,\"shellBorderWidth\":7,"
        "\"shellBorderRadius\":3,\"syncHyprlandWindowBorders\":true}\n");
    QVERIFY(writeFile(paths.activeFile, snapshot));

    const auto loaded = ConfigStore(paths).load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.state.barHeight, 56U);
    QCOMPARE(loaded.state.shellBorderEnabled, false);
    QCOMPARE(loaded.state.shellBorderWidth, 7U);
    QCOMPARE(loaded.state.shellBorderRadius, 3U);
    QCOMPARE(loaded.state.syncHyprlandWindowBorders, true);
    QCOMPARE(loaded.state.shellInnerSpacing, 8U);
    QCOMPARE(loaded.state.shellOuterSpacing, 12U);
    QCOMPARE(loaded.state.syncHyprlandWindowSpacing, false);
    QCOMPARE(loaded.state.revision, quint64(9));
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Normal);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));

    const auto migratedBytes = readFile(paths.activeFile);
    const auto migrated = QJsonDocument::fromJson(migratedBytes).object();
    QCOMPARE(migrated.value(QStringLiteral("formatVersion")).toInteger(), currentConfigFormatVersion);
    QCOMPARE(migrated.value(QStringLiteral("revision")).toString(),
             QStringLiteral("9"));
    QCOMPARE(migrated.value(QStringLiteral("shellInnerSpacing")).toInteger(),
             8);
    QCOMPARE(migrated.value(QStringLiteral("shellOuterSpacing")).toInteger(),
             12);
    QCOMPARE(
        migrated.value(QStringLiteral("syncHyprlandWindowSpacing")).toBool(),
        false);
    QCOMPARE(migrated.value(QStringLiteral("appearanceMode")).toString(),
             QStringLiteral("dark"));

    const auto restarted = ConfigStore(paths).load();
    QVERIFY2(restarted.success, qPrintable(restarted.error));
    QCOMPARE(restarted.state, loaded.state);
    QCOMPARE(restarted.recoveryState, ConfigRecoveryState::Normal);
    QCOMPARE(readFile(paths.activeFile), migratedBytes);
    QCOMPARE(readFile(paths.recoveryFile), migratedBytes);
  }

  void migratesFormatFourAutomationDefaultsWithoutAdvancingRevision() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const auto snapshot = QByteArrayLiteral(
        "{\"formatVersion\":4,\"revision\":\"23\",\"barHeight\":56,"
        "\"shellBorderEnabled\":false,\"shellBorderWidth\":7,"
        "\"shellBorderRadius\":3,\"syncHyprlandWindowBorders\":true,"
        "\"shellInnerSpacing\":4,\"shellOuterSpacing\":22,"
        "\"syncHyprlandWindowSpacing\":false,"
        "\"appearanceMode\":\"light\"}\n");
    QVERIFY(writeFile(paths.activeFile, snapshot));

    const auto loaded = ConfigStore(paths).load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    ConfigState expected;
    expected.barHeight = 56;
    expected.shellBorderEnabled = false;
    expected.shellBorderWidth = 7;
    expected.shellBorderRadius = 3;
    expected.syncHyprlandWindowBorders = true;
    expected.shellInnerSpacing = 4;
    expected.shellOuterSpacing = 22;
    expected.syncHyprlandWindowSpacing = false;
    expected.appearanceMode = QStringLiteral("light");
    expected.revision = 23;
    QCOMPARE(loaded.state, expected);
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Normal);

    const QJsonObject defaultAppearanceSchedule{
        {QStringLiteral("mode"), QStringLiteral("time")},
        {QStringLiteral("darkStartMinute"), 1080},
        {QStringLiteral("lightStartMinute"), 360},
        {QStringLiteral("locationSource"), QStringLiteral("manual")},
        {QStringLiteral("hasLocation"), false},
        {QStringLiteral("latitude"), 0.0},
        {QStringLiteral("longitude"), 0.0},
    };
    const QJsonObject defaultNightLightSchedule{
        {QStringLiteral("mode"), QStringLiteral("time")},
        {QStringLiteral("darkStartMinute"), 1200},
        {QStringLiteral("lightStartMinute"), 360},
        {QStringLiteral("locationSource"), QStringLiteral("manual")},
        {QStringLiteral("hasLocation"), false},
        {QStringLiteral("latitude"), 0.0},
        {QStringLiteral("longitude"), 0.0},
    };
    const QJsonObject defaultAutomation{
        {QStringLiteral("source"), QStringLiteral("desktop")},
        {QStringLiteral("schedule"), defaultAppearanceSchedule},
    };
    const QJsonObject defaultNightLight{
        {QStringLiteral("enabled"), false},
        {QStringLiteral("automatic"), true},
        {QStringLiteral("schedule"), defaultNightLightSchedule},
        {QStringLiteral("nightTemperature"), 4000},
        {QStringLiteral("dayTemperature"), 6500},
        {QStringLiteral("gradual"), true},
        {QStringLiteral("nightBrightness"), 100},
        {QStringLiteral("twilight"), false},
    };

    const auto activeBytes = readFile(paths.activeFile);
    QCOMPARE(readFile(paths.recoveryFile), activeBytes);
    for (const auto &path : {paths.activeFile, paths.recoveryFile}) {
      const auto migrated = QJsonDocument::fromJson(readFile(path)).object();
      QCOMPARE(migrated.value(QStringLiteral("formatVersion")).toInteger(), currentConfigFormatVersion);
      QCOMPARE(migrated.value(QStringLiteral("revision")).toString(),
               QStringLiteral("23"));
      QCOMPARE(migrated.value(QStringLiteral("appearanceMode")).toString(),
               QStringLiteral("light"));
      QCOMPARE(
          migrated.value(QStringLiteral("appearanceAutomation")).toObject(),
          defaultAutomation);
      QCOMPARE(migrated.value(QStringLiteral("nightLight")).toObject(),
               defaultNightLight);
    }
  }

  void migratesFormatFiveLauncherFavoritesDefaultWithoutAdvancingRevision() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    QVERIFY(ConfigStore(paths).load().success);

    auto object = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    object.insert(QStringLiteral("formatVersion"), 5);
    object.insert(QStringLiteral("revision"), QStringLiteral("29"));
    object.insert(QStringLiteral("barHeight"), 72);
    object.remove(QStringLiteral("launcherFavoriteDesktopIds"));
    auto snapshot = QJsonDocument(object).toJson(QJsonDocument::Compact);
    snapshot.append('\n');
    QVERIFY(writeFile(paths.activeFile, snapshot));
    QVERIFY(QFile::remove(paths.recoveryFile));

    const auto loaded = ConfigStore(paths).load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.state.barHeight, 72U);
    QCOMPARE(loaded.state.revision, quint64(29));
    QVERIFY(loaded.state.launcherFavoriteDesktopIds.isEmpty());
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Normal);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));

    const auto migratedBytes = readFile(paths.activeFile);
    const auto migrated = QJsonDocument::fromJson(migratedBytes).object();
    QCOMPARE(migrated.value(QStringLiteral("formatVersion")).toInteger(), currentConfigFormatVersion);
    QCOMPARE(migrated.value(QStringLiteral("revision")).toString(),
             QStringLiteral("29"));
    QCOMPARE(
        migrated.value(QStringLiteral("launcherFavoriteDesktopIds")).toArray(),
        QJsonArray());

    const auto restarted = ConfigStore(paths).load();
    QVERIFY2(restarted.success, qPrintable(restarted.error));
    QCOMPARE(restarted.state, loaded.state);
    QCOMPARE(readFile(paths.activeFile), migratedBytes);
    QCOMPARE(readFile(paths.recoveryFile), migratedBytes);
  }

  void migratesFormatSixSearchDefaultsWithoutAdvancingRevision() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto defaults = store.load();
    QVERIFY2(defaults.success, qPrintable(defaults.error));

    auto previous = defaults.state;
    previous.timeHourCycle = QStringLiteral("12h");
    previous.barHeight = 72;
    previous.shellBorderEnabled = false;
    previous.shellBorderWidth = 7;
    previous.shellBorderRadius = 3;
    previous.syncHyprlandWindowBorders = false;
    previous.shellInnerSpacing = 0;
    previous.shellOuterSpacing = 32;
    previous.syncHyprlandWindowSpacing = false;
    previous.appearanceMode = QStringLiteral("light");
    previous.appearanceAutomation.source = QStringLiteral("schedule");
    previous.appearanceAutomation.schedule.darkStartMinute = 1110;
    previous.appearanceAutomation.schedule.lightStartMinute = 390;
    previous.nightLight.enabled = true;
    previous.nightLight.automatic = false;
    previous.nightLight.nightTemperature = 3400;
    previous.nightLight.dayTemperature = 6700;
    previous.launcherFavoriteDesktopIds = {
        QStringLiteral("org.example.One.desktop"),
        QStringLiteral("org.example.Two.desktop"),
    };
    previous.revision = 44;
    QString error;
    QVERIFY2(store.persist(defaults.state, previous, std::nullopt, error),
             qPrintable(error));

    auto formatSix =
        QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    formatSix.insert(QStringLiteral("formatVersion"), 6);
    formatSix.remove(QStringLiteral("searchExperience"));
    formatSix.remove(QStringLiteral("searchFilesystem"));
    auto snapshot = QJsonDocument(formatSix).toJson(QJsonDocument::Compact);
    snapshot.append('\n');
    QVERIFY(writeFile(paths.activeFile, snapshot));
    QVERIFY(QFile::remove(paths.recoveryFile));

    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, previous);
    QCOMPARE(migrated.state.searchExperience, SearchExperienceConfig());
    QCOMPARE(migrated.state.searchFilesystem, SearchFilesystemConfig());
    QCOMPARE(migrated.state.revision, quint64(44));
    QCOMPARE(migrated.recoveryState, ConfigRecoveryState::Normal);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));

    const auto migratedBytes = readFile(paths.activeFile);
    const auto migratedObject = QJsonDocument::fromJson(migratedBytes).object();
    QCOMPARE(migratedObject.value(QStringLiteral("formatVersion")).toInteger(),
             currentConfigFormatVersion);
    QCOMPARE(migratedObject.value(QStringLiteral("revision")).toString(),
             QStringLiteral("44"));
    QCOMPARE(migratedObject.value(QStringLiteral("launcherFavoriteDesktopIds"))
                 .toArray()
                 .size(),
             2);
    QCOMPARE(migratedObject.value(QStringLiteral("searchExperience"))
                 .toObject()
                 .value(QStringLiteral("defaultSurfaceMode"))
                 .toString(),
             QStringLiteral("full-launcher"));
    QCOMPARE(migratedObject.value(QStringLiteral("searchFilesystem"))
                 .toObject()
                 .value(QStringLiteral("roots"))
                 .toArray(),
             QJsonArray());

    const auto restarted = store.load();
    QVERIFY2(restarted.success, qPrintable(restarted.error));
    QCOMPARE(restarted.state, previous);
    QCOMPARE(readFile(paths.activeFile), migratedBytes);
    QCOMPARE(readFile(paths.recoveryFile), migratedBytes);
  }

  void migratesFormatSevenAdvancedSearchDefaultsWithoutAdvancingRevision() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto defaults = store.load();
    QVERIFY2(defaults.success, qPrintable(defaults.error));

    auto previous = defaults.state;
    previous.timeHourCycle = QStringLiteral("12h");
    previous.searchFilesystem.roots = {
        {.path = QStringLiteral("/home/example/Documents")}};
    previous.searchFilesystem.enabled = true;
    previous.searchFilesystem.includeHidden = true;
    previous.revision = 23;
    QString error;
    QVERIFY2(store.persist(defaults.state, previous, std::nullopt, error),
             qPrintable(error));

    auto formatSeven =
        QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    formatSeven.insert(QStringLiteral("formatVersion"), 7);
    auto filesystem =
        formatSeven.value(QStringLiteral("searchFilesystem")).toObject();
    for (const auto &name : {
             QStringLiteral("searchTextAndMarkupContents"),
             QStringLiteral("searchSourceCodeContents"),
             QStringLiteral("searchDocumentContents"),
             QStringLiteral("searchDocumentProperties"),
             QStringLiteral("maximumExtractedInputSizeMiB"),
             QStringLiteral("showMatchedExcerpts"),
         }) {
      filesystem.remove(name);
    }
    formatSeven.insert(QStringLiteral("searchFilesystem"), filesystem);
    auto bytes = QJsonDocument(formatSeven).toJson(QJsonDocument::Compact);
    bytes.append('\n');
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(QFile::remove(paths.recoveryFile));

    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, previous);
    QCOMPARE(migrated.state.searchFilesystem.searchTextAndMarkupContents,
             false);
    QCOMPARE(migrated.state.searchFilesystem.searchSourceCodeContents, false);
    QCOMPARE(migrated.state.searchFilesystem.searchDocumentContents, false);
    QCOMPARE(migrated.state.searchFilesystem.searchDocumentProperties, false);
    QCOMPARE(migrated.state.searchFilesystem.maximumExtractedInputSize,
             SearchFilesystemInputSizeMiB::MiB5);
    QCOMPARE(migrated.state.searchFilesystem.showMatchedExcerpts, false);
    QCOMPARE(migrated.state.revision, quint64(23));
    const auto migratedBytes = readFile(paths.activeFile);
    QCOMPARE(readFile(paths.recoveryFile), migratedBytes);
    QCOMPARE(QJsonDocument::fromJson(migratedBytes)
                 .object()
        .value(QStringLiteral("formatVersion"))
                 .toInteger(),
             currentConfigFormatVersion);
  }

  void migratesFormatEightMediaSearchDefaultsWithoutAdvancingRevision() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto defaults = store.load();
    QVERIFY2(defaults.success, qPrintable(defaults.error));

    auto previous = defaults.state;
    previous.timeHourCycle = QStringLiteral("12h");
    previous.searchFilesystem.searchTextAndMarkupContents = true;
    previous.searchFilesystem.searchSourceCodeContents = true;
    previous.searchFilesystem.searchDocumentContents = true;
    previous.searchFilesystem.searchDocumentProperties = true;
    previous.searchFilesystem.maximumExtractedInputSize =
        SearchFilesystemInputSizeMiB::MiB25;
    previous.searchFilesystem.showMatchedExcerpts = true;
    previous.revision = 31;
    QString error;
    QVERIFY2(store.persist(defaults.state, previous, std::nullopt, error),
             qPrintable(error));

    auto formatEight =
        QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    formatEight.insert(QStringLiteral("formatVersion"), 8);
    auto filesystem =
        formatEight.value(QStringLiteral("searchFilesystem")).toObject();
    filesystem.remove(QStringLiteral("searchMediaMetadata"));
    filesystem.remove(QStringLiteral("searchEmbeddedGpsLocation"));
    filesystem.remove(QStringLiteral("searchUserExtendedAttributes"));
    formatEight.insert(QStringLiteral("searchFilesystem"), filesystem);
    auto bytes = QJsonDocument(formatEight).toJson(QJsonDocument::Compact);
    bytes.append('\n');
    QVERIFY(writeFile(paths.activeFile, bytes));
    QVERIFY(QFile::remove(paths.recoveryFile));

    const auto migrated = store.load();
    QVERIFY2(migrated.success, qPrintable(migrated.error));
    QCOMPARE(migrated.state, previous);
    QCOMPARE(migrated.state.searchFilesystem.searchMediaMetadata, false);
    QCOMPARE(migrated.state.searchFilesystem.searchEmbeddedGpsLocation, false);
    QCOMPARE(migrated.state.searchFilesystem.searchUserExtendedAttributes,
             false);
    QCOMPARE(migrated.state.revision, quint64(31));
    const auto migratedBytes = readFile(paths.activeFile);
    QCOMPARE(readFile(paths.recoveryFile), migratedBytes);
    QCOMPARE(QJsonDocument::fromJson(migratedBytes)
                 .object()
        .value(QStringLiteral("formatVersion"))
                 .toInteger(),
             currentConfigFormatVersion);
  }

  void recoversAndMigratesFormatTwoSpacingWithoutAdvancingRevision() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    QVERIFY(writeFile(paths.activeFile, QByteArrayLiteral("not json\n")));
    QVERIFY(writeFile(
        paths.recoveryFile,
        QByteArrayLiteral(
            "{\"formatVersion\":2,\"revision\":\"11\",\"barHeight\":64,"
            "\"shellBorderEnabled\":true,\"shellBorderWidth\":2,"
            "\"shellBorderRadius\":6,\"syncHyprlandWindowBorders\":false}\n")));

    const auto recovered = ConfigStore(paths).load();
    QVERIFY2(recovered.success, qPrintable(recovered.error));
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(recovered.state.revision, quint64(11));
    QCOMPARE(recovered.state.shellInnerSpacing, 8U);
    QCOMPARE(recovered.state.shellOuterSpacing, 12U);
    QCOMPARE(recovered.state.syncHyprlandWindowSpacing, false);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    QCOMPARE(QJsonDocument::fromJson(readFile(paths.activeFile))
                 .object()
        .value(QStringLiteral("formatVersion"))
                 .toInteger(),
             currentConfigFormatVersion);
  }

  void extractsExactLegacyWorkspaceSettingsAndIgnoresRetiredPadding() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const auto snapshot = snapshotWithWorkspace(QByteArrayLiteral(
        "{\"labelMode\":\"names\",\"showApplications\":true,"
        "\"maximumApplications\":5,\"paddingEnabled\":true,"
        "\"occupiedOnly\":true,\"scrollMode\":\"reversed\"}"));
    QVERIFY(writeFile(paths.activeFile, snapshot));

    const auto loaded = ConfigStore(paths).load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.state, migratedFormatOneState(40));
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Normal);
    QVERIFY(loaded.legacyWorkspaceSettings.has_value());
    QVERIFY(loaded.legacyWorkspaceRetirementPending);
    QCOMPARE(*loaded.legacyWorkspaceSettings,
             (LegacyWorkspaceSettings{
                 .labelMode = QStringLiteral("names"),
                 .showApplications = true,
                 .maximumApplications = 5,
                 .occupiedOnly = true,
                 .scrollMode = QStringLiteral("reversed"),
             }));
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    QCOMPARE(QJsonDocument::fromJson(readFile(paths.activeFile))
                 .object()
        .value(QStringLiteral("formatVersion"))
                 .toInteger(),
             currentConfigFormatVersion);

    const auto repairedRecovery =
        QJsonDocument::fromJson(readFile(paths.recoveryFile)).object();
    const auto repairedWorkspace =
        repairedRecovery.value(QStringLiteral("workspaceSwitcher")).toObject();
    QCOMPARE(repairedWorkspace.size(), 5);
    QCOMPARE(repairedWorkspace.value(QStringLiteral("labelMode")).toString(),
             QStringLiteral("names"));
    QVERIFY(!repairedWorkspace.contains(QStringLiteral("paddingEnabled")));
  }

  void malformedLegacyWorkspaceDoesNotPoisonCoreSettings_data() {
    QTest::addColumn<QByteArray>("workspace");

    QTest::newRow("not-object") << QByteArrayLiteral("true");
    QTest::newRow("missing-field")
        << QByteArrayLiteral("{\"labelMode\":\"compact\"}");
    QTest::newRow("invalid-label") << QByteArrayLiteral(
        "{\"labelMode\":\"icons\",\"showApplications\":false,"
        "\"maximumApplications\":3,\"occupiedOnly\":false,"
        "\"scrollMode\":\"disabled\"}");
    QTest::newRow("wrong-boolean") << QByteArrayLiteral(
        "{\"labelMode\":\"numbers\",\"showApplications\":0,"
        "\"maximumApplications\":3,\"occupiedOnly\":false,"
        "\"scrollMode\":\"disabled\"}");
    QTest::newRow("fractional-maximum") << QByteArrayLiteral(
        "{\"labelMode\":\"numbers\",\"showApplications\":false,"
        "\"maximumApplications\":3.5,\"occupiedOnly\":false,"
        "\"scrollMode\":\"disabled\"}");
    QTest::newRow("maximum-too-small") << QByteArrayLiteral(
        "{\"labelMode\":\"numbers\",\"showApplications\":false,"
        "\"maximumApplications\":0,\"occupiedOnly\":false,"
        "\"scrollMode\":\"disabled\"}");
    QTest::newRow("maximum-too-large") << QByteArrayLiteral(
        "{\"labelMode\":\"numbers\",\"showApplications\":false,"
        "\"maximumApplications\":6,\"occupiedOnly\":false,"
        "\"scrollMode\":\"disabled\"}");
    QTest::newRow("invalid-scroll") << QByteArrayLiteral(
        "{\"labelMode\":\"numbers\",\"showApplications\":false,"
        "\"maximumApplications\":3,\"occupiedOnly\":false,"
        "\"scrollMode\":\"natural\"}");
  }

  void malformedLegacyWorkspaceDoesNotPoisonCoreSettings() {
    QFETCH(QByteArray, workspace);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    QVERIFY(writeFile(paths.activeFile, snapshotWithWorkspace(workspace, 56)));

    const auto loaded = ConfigStore(paths).load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.state.barHeight, 56U);
    QCOMPARE(loaded.state.revision, quint64(7));
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Normal);
    QVERIFY(!loaded.legacyWorkspaceSettings.has_value());
    QVERIFY(loaded.legacyWorkspaceRetirementPending);
  }

  void corePersistencePreservesLegacyWorkspaceUntilRetirement() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    QVERIFY(
        writeFile(paths.activeFile,
                  snapshotWithWorkspace(QByteArrayLiteral(
                      "{\"labelMode\":\"compact\",\"showApplications\":true,"
                      "\"maximumApplications\":4,\"occupiedOnly\":false,"
                      "\"scrollMode\":\"normal\"}"))));

    const ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY(loaded.legacyWorkspaceSettings.has_value());
    auto next = loaded.state;
    next.barHeight = 72;
    next.revision = 8;
    QString error;
    QVERIFY2(store.persist(loaded.state, next, loaded.legacyWorkspaceSettings,
                           error),
             qPrintable(error));

    for (const auto &path : {paths.activeFile, paths.recoveryFile}) {
      const auto object = QJsonDocument::fromJson(readFile(path)).object();
      QCOMPARE(object.value(QStringLiteral("barHeight")).toInteger(), 72);
      QCOMPARE(object.value(QStringLiteral("revision")).toString(),
               QStringLiteral("8"));
      QCOMPARE(object.value(QStringLiteral("workspaceSwitcher"))
                   .toObject()
                   .value(QStringLiteral("labelMode"))
                   .toString(),
               QStringLiteral("compact"));
    }

    const auto restarted = ConfigStore(paths).load();
    QVERIFY2(restarted.success, qPrintable(restarted.error));
    QCOMPARE(restarted.state, next);
    QVERIFY(restarted.legacyWorkspaceSettings.has_value());
    QVERIFY(restarted.legacyWorkspaceRetirementPending);
  }

  void recoversCoreAndLegacySettingsFromLastGood() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    QVERIFY(writeFile(paths.activeFile, QByteArrayLiteral("not json\n")));
    QVERIFY(writeFile(
        paths.recoveryFile,
        snapshotWithWorkspace(
            QByteArrayLiteral(
                "{\"labelMode\":\"compact\",\"showApplications\":true,"
                "\"maximumApplications\":4,\"occupiedOnly\":false,"
                "\"scrollMode\":\"normal\"}"),
            72)));

    const auto recovered = ConfigStore(paths).load();
    QVERIFY2(recovered.success, qPrintable(recovered.error));
    QCOMPARE(recovered.state, migratedFormatOneState(72));
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QVERIFY(recovered.legacyWorkspaceSettings.has_value());
    QVERIFY(recovered.legacyWorkspaceRetirementPending);
    QCOMPARE(recovered.legacyWorkspaceSettings->labelMode,
             QStringLiteral("compact"));
    QVERIFY(QJsonDocument::fromJson(readFile(paths.activeFile))
                .object()
                .contains(QStringLiteral("workspaceSwitcher")));

    const auto restarted = ConfigStore(paths).load();
    QVERIFY2(restarted.success, qPrintable(restarted.error));
    QCOMPARE(restarted.state, recovered.state);
    QVERIFY(restarted.legacyWorkspaceSettings.has_value());
    QCOMPARE(restarted.legacyWorkspaceSettings->labelMode,
             QStringLiteral("compact"));
  }

  void partialLegacyRetirementIsCrashSafeRetryableAndIdempotent() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    QVERIFY(writeFile(paths.activeFile,
                      snapshotWithWorkspace(QByteArrayLiteral(
                          "{\"labelMode\":\"names\",\"showApplications\":true,"
                          "\"maximumApplications\":5,\"occupiedOnly\":true,"
                          "\"scrollMode\":\"reversed\"}"))));

    const ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QVERIFY(loaded.legacyWorkspaceRetirementPending);

    const auto configDirectory = QFileInfo(paths.activeFile).absolutePath();
    const auto heldDirectory = configDirectory + QStringLiteral(".held");
    QVERIFY(QDir().rename(configDirectory, heldDirectory));
    QFile blocker(configDirectory);
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.close();

    QString error;
    QVERIFY(!store.retireLegacyWorkspaceSettings(loaded.state, error));
    QVERIFY(!error.isEmpty());

    QVERIFY(blocker.remove());
    QVERIFY(QDir().rename(heldDirectory, configDirectory));
    QVERIFY(QJsonDocument::fromJson(readFile(paths.activeFile))
                .object()
                .contains(QStringLiteral("workspaceSwitcher")));
    QVERIFY(!QJsonDocument::fromJson(readFile(paths.recoveryFile))
                 .object()
                 .contains(QStringLiteral("workspaceSwitcher")));

    const auto restarted = ConfigStore(paths).load();
    QVERIFY2(restarted.success, qPrintable(restarted.error));
    QVERIFY(restarted.legacyWorkspaceSettings.has_value());
    QVERIFY(restarted.legacyWorkspaceRetirementPending);
    for (const auto &path : {paths.activeFile, paths.recoveryFile}) {
      QVERIFY(QJsonDocument::fromJson(readFile(path))
                  .object()
                  .contains(QStringLiteral("workspaceSwitcher")));
    }

    error.clear();
    QVERIFY2(store.retireLegacyWorkspaceSettings(restarted.state, error),
             qPrintable(error));
    const auto retiredActive = readFile(paths.activeFile);
    const auto retiredRecovery = readFile(paths.recoveryFile);
    for (const auto &bytes : {retiredActive, retiredRecovery}) {
      QVERIFY(!QJsonDocument::fromJson(bytes).object().contains(
          QStringLiteral("workspaceSwitcher")));
    }

    error.clear();
    QVERIFY2(store.retireLegacyWorkspaceSettings(restarted.state, error),
             qPrintable(error));
    QCOMPARE(readFile(paths.activeFile), retiredActive);
    QCOMPARE(readFile(paths.recoveryFile), retiredRecovery);
  }

  void damagedSnapshotsArePreservedBeforeReset() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const auto bad = [](quint64 revision) {
      return QByteArray("{\"formatVersion\":17,\"revision\":\"") +
             QByteArray::number(revision) + "\",\"barHeight\":6}\n";
    };
    const auto first = bad(9007199254740993ULL);
    const auto last = bad(9007199254740995ULL);
    QVERIFY(writeFile(paths.activeFile, first));
    QVERIFY(writeFile(paths.recoveryFile, last));
    const ConfigStore store(paths);
    const auto loaded = store.load([](QString &error) -> std::optional<bool> {
      error = "Modern settings must not consult the legacy component file";
      return {};
    });
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Defaulted);
    QCOMPARE(loaded.state.revision, 9007199254740996ULL);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
    QCOMPARE(store.load().state, loaded.state);
    for (const auto &path : {paths.activeFile, paths.recoveryFile}) {
      const auto copies = backups(path);
      QCOMPARE(copies.size(), 1);
      QCOMPARE(readFile(copies.first()), path == paths.activeFile ? first : last);
      const auto permissions = QFileInfo(copies.first()).permissions();
      QVERIFY(permissions & QFile::ReadOwner);
      QVERIFY(permissions & QFile::WriteOwner);
      QVERIFY(!(permissions & (QFile::ReadGroup | QFile::ReadOther)));
    }
    auto next = loaded.state;
    ++next.revision;
    QString error;
    QVERIFY2(store.persist(loaded.state, next, {}, error), qPrintable(error));
  }

  void recoveryRetainsBytesBesideConfiguredPath() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    const auto other = directory.filePath("other/target.json");
    const QByteArray damaged("not\0json", 8);
    QVERIFY(writeFile(other, damaged));
    QVERIFY(QFile::remove(paths.activeFile));
    QVERIFY(QFile::link(other, paths.activeFile));
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Recovered);
    QVERIFY(QFileInfo(paths.activeFile).isSymLink());
    QCOMPARE(readFile(other), readFile(paths.recoveryFile));
    const auto copies = backups(paths.activeFile);
    QCOMPARE(copies.size(), 1);
    QCOMPARE(readFile(copies.first()), damaged);
    QVERIFY(backups(other).isEmpty());
    QVERIFY(backups(paths.recoveryFile).isEmpty());
  }

  void recoveryDeduplicatesAndPrunesPrivateBackups() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto unrelated = paths.activeFile + ".bak";
    QVERIFY(writeFile(unrelated, "leave this alone"));
    for (int index = 0; index < 8; ++index) {
      const auto bytes = "invalid " + QByteArray::number(index);
      QVERIFY(writeFile(paths.activeFile, bytes));
      QVERIFY(writeFile(paths.recoveryFile, bytes));
      QVERIFY(store.load().success);
      QVERIFY(backups(paths.recoveryFile).isEmpty());
      QCOMPARE(backups(paths.activeFile).size(), std::min(index + 1, 5));
      QList<QByteArray> kept;
      for (const auto &file : backups(paths.activeFile))
        kept.append(readFile(file));
      for (int i = std::max(0, index - 4); i <= index; ++i)
        QVERIFY(kept.contains("invalid " + QByteArray::number(i)));
    }
    QCOMPARE(readFile(unrelated), "leave this alone");
    const auto before = backups(paths.activeFile);
    QVERIFY(writeFile(paths.recoveryFile, readFile(before.first())));
    QVERIFY(QFile::remove(paths.activeFile));
    QVERIFY(store.load().success);
    QCOMPARE(backups(paths.activeFile), before);
    QVERIFY(backups(paths.recoveryFile).isEmpty());
  }

  void readOnlyGoodRecoveryDoesNotPreventActiveRepair() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    QVERIFY(store.load().success);
    const auto original = readFile(paths.recoveryFile);
    const auto folder = QFileInfo(paths.recoveryFile).absolutePath();
    QVERIFY(QFile::setPermissions(folder, QFile::ReadOwner | QFile::ExeOwner));
    QVERIFY(writeFile(paths.activeFile, "damaged"));
    const auto loaded = store.load();
    QVERIFY(QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(readFile(paths.activeFile), original);
    QCOMPARE(readFile(paths.recoveryFile), original);
    QVERIFY(backups(paths.recoveryFile).isEmpty());
    QCOMPARE(backups(paths.activeFile).size(), 1);
  }

  void backupRefusalDoesNotOverwriteEitherSnapshot() {
    if (geteuid() == 0) QSKIP("A privileged writer bypasses directory permissions");
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    QVERIFY(writeFile(paths.activeFile, "first"));
    QVERIFY(writeFile(paths.recoveryFile, "second"));
    const auto folder = QFileInfo(paths.recoveryFile).absolutePath();
    QVERIFY(QFile::setPermissions(folder, QFile::ReadOwner | QFile::ExeOwner));
    for (int i = 0; i < 2; ++i) {
      const auto result = ConfigStore(paths).load();
      QVERIFY(!result.success);
      QVERIFY(!result.error.isEmpty());
      QCOMPARE(readFile(paths.activeFile), "first");
      QCOMPARE(readFile(paths.recoveryFile), "second");
      QCOMPARE(backups(paths.activeFile).size(), 1);
    }
    QVERIFY(QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    QVERIFY(ConfigStore(paths).load().success);
    QCOMPARE(backups(paths.activeFile).size(), 1);
    QCOMPARE(backups(paths.recoveryFile).size(), 1);
  }

  void backupFailureProtectsWritableSymlinkTarget() {
    if (geteuid() == 0) QSKIP("A privileged writer bypasses directory permissions");
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const auto target = directory.filePath("writable/settings.json");
    QVERIFY(writeFile(target, "only copy"));
    const auto folder = QFileInfo(paths.activeFile).absolutePath();
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(QFile::link(target, paths.activeFile));
    QVERIFY(QFile::setPermissions(folder, QFile::ReadOwner | QFile::ExeOwner));
    const auto result = ConfigStore(paths).load();
    QVERIFY(QFile::setPermissions(folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    QCOMPARE(readFile(target), "only copy");
    QVERIFY(!result.success);
    QVERIFY(!QFileInfo::exists(paths.recoveryFile));
    QVERIFY(ConfigStore(paths).load().success);
    QVERIFY(readFile(target) != "only copy");
  }

  void pruningLeavesUnrelatedAndEditedFilesAlone() {
    QTemporaryDir directory;
    const auto paths = pathsFor(directory.path());
    const auto folder = QFileInfo(paths.activeFile).absoluteDir();
    const auto other = folder.filePath("settings.damaged-other.json");
    QVERIFY(writeFile(other, "unrelated"));
    QVERIFY(writeFile(paths.activeFile, "original"));
    QVERIFY(ConfigStore(paths).load().success);
    auto candidates = backups(paths.activeFile);
    candidates.removeAll(other);
    QCOMPARE(candidates.size(), 1);
    const auto edited = candidates.first();
    QVERIFY(writeFile(edited, "manually changed"));
    for (int index = 0; index < 8; ++index) {
      QVERIFY(writeFile(paths.activeFile, "damage " + QByteArray::number(index)));
      QVERIFY(ConfigStore(paths).load().success);
    }
    QCOMPARE(readFile(other), "unrelated");
    QCOMPARE(readFile(edited), "manually changed");
    QCOMPARE(backups(paths.activeFile).size(), 7);
  }

  void exhaustedDamagedRevisionNeverWraps() {
    for (const bool active : {true, false}) {
      QTemporaryDir directory;
      const auto paths = pathsFor(directory.path());
      const QByteArray bytes(R"({"formatVersion":1,"revision":"18446744073709551615","barHeight":1})");
      const auto path = active ? paths.activeFile : paths.recoveryFile;
      QVERIFY(writeFile(path, bytes));
      QVERIFY(writeFile(active ? paths.recoveryFile : paths.activeFile,
                        R"({"formatVersion":1,"revision":"89","barHeight":1})"));
      const auto result = ConfigStore(paths).load();
      QVERIFY2(result.success, qPrintable(result.error));
      QCOMPARE(result.recoveryState, ConfigRecoveryState::Defaulted);
      QCOMPARE(result.state.revision, 0);
      const auto saved = backups(path);
      QCOMPARE(saved.size(), 1);
      QCOMPARE(readFile(saved.first()), bytes);
      const auto next = ConfigStore(paths).load();
      QVERIFY(next.success);
      QCOMPARE(next.recoveryState, ConfigRecoveryState::Normal);
      QCOMPARE(next.state.revision, 0);
    }
  }

  void replacesDamagedCoreStateWithDefaults() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    QVERIFY(writeFile(paths.activeFile, QByteArrayLiteral("not json\n")));
    QVERIFY(
        writeFile(paths.recoveryFile, QByteArrayLiteral("also not json\n")));

    const auto defaulted = ConfigStore(paths).load();
    QVERIFY2(defaulted.success, qPrintable(defaulted.error));
    QCOMPARE(defaulted.state, freshState());
    QCOMPARE(defaulted.recoveryState, ConfigRecoveryState::Defaulted);
    QVERIFY(!defaulted.legacyWorkspaceSettings.has_value());
    QVERIFY(!defaulted.legacyWorkspaceRetirementPending);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));

    const auto reloaded = ConfigStore(paths).load();
    QCOMPARE(reloaded.recoveryState, ConfigRecoveryState::Normal);
  }

  void rejectsEveryMalformedFormatSixFavoritesShape() {
    struct InvalidFavorites final {
      bool omit = false;
      QJsonValue value;
    };

    QJsonArray duplicate;
    duplicate.append(QStringLiteral("same.desktop"));
    duplicate.append(QStringLiteral("same.desktop"));
    QJsonArray tooMany;
    for (int index = 0;
         index <= HyprShelld::LauncherFavorites::maximumDesktopIds; ++index) {
      tooMany.append(QStringLiteral("app-%1.desktop").arg(index));
    }
    auto control = QStringLiteral("control.desktop");
    control.append(QChar::Null);

    const QList<InvalidFavorites> invalidValues{
        {.omit = true},
        {.value = true},
        {.value = QJsonArray{1}},
        {.value = QJsonArray{QString()}},
        {.value = duplicate},
        {.value = tooMany},
        {.value = QJsonArray{QString(513, QLatin1Char('x'))}},
        {.value = QJsonArray{control}},
    };

    for (const auto &invalid : invalidValues) {
      QTemporaryDir directory;
      QVERIFY(directory.isValid());
      const auto paths = pathsFor(directory.path());
      QVERIFY(ConfigStore(paths).load().success);
      auto object =
          QJsonDocument::fromJson(readFile(paths.activeFile)).object();
      object.insert(QStringLiteral("barHeight"), 72);
      if (invalid.omit) {
        object.remove(QStringLiteral("launcherFavoriteDesktopIds"));
      } else {
        object.insert(QStringLiteral("launcherFavoriteDesktopIds"),
                      invalid.value);
      }
      auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
      bytes.append('\n');
      QVERIFY(writeFile(paths.activeFile, bytes));
      QVERIFY(writeFile(paths.recoveryFile, bytes));

      const auto loaded = ConfigStore(paths).load();
      QVERIFY2(loaded.success, qPrintable(loaded.error));
      QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Defaulted);
      auto expected = freshState();
      expected.revision = 1;
      QCOMPARE(loaded.state, expected);
    }
  }

  void rejectsMalformedCurrentSearchSettings() {
    QTemporaryDir sourceDirectory;
    QVERIFY(sourceDirectory.isValid());
    const auto sourcePaths = pathsFor(sourceDirectory.path());
    QVERIFY(ConfigStore(sourcePaths).load().success);
    const auto base =
        QJsonDocument::fromJson(readFile(sourcePaths.activeFile)).object();

    QList<QJsonObject> invalidObjects;
    auto missingExperience = base;
    missingExperience.remove(QStringLiteral("searchExperience"));
    invalidObjects.append(missingExperience);

    auto badMode = base;
    auto experience =
        badMode.value(QStringLiteral("searchExperience")).toObject();
    experience.insert(QStringLiteral("defaultSurfaceMode"),
                      QStringLiteral("launcher"));
    badMode.insert(QStringLiteral("searchExperience"), experience);
    invalidObjects.append(badMode);

    auto badEngine = base;
    experience = badEngine.value(QStringLiteral("searchExperience")).toObject();
    experience.insert(QStringLiteral("webEngine"), QStringLiteral("custom"));
    badEngine.insert(QStringLiteral("searchExperience"), experience);
    invalidObjects.append(badEngine);

    auto rootsNotArray = base;
    auto filesystem =
        rootsNotArray.value(QStringLiteral("searchFilesystem")).toObject();
    filesystem.insert(QStringLiteral("roots"), true);
    rootsNotArray.insert(QStringLiteral("searchFilesystem"), filesystem);
    invalidObjects.append(rootsNotArray);

    const auto rootObject = [](const QString &path,
                               const QJsonArray &exclusions = {}) {
      return QJsonObject{
          {QStringLiteral("path"), path},
          {QStringLiteral("excludedRelativePathPrefixes"), exclusions},
      };
    };
    auto relativeRoot = base;
    filesystem =
        relativeRoot.value(QStringLiteral("searchFilesystem")).toObject();
    filesystem.insert(QStringLiteral("roots"),
                      QJsonArray{rootObject(QStringLiteral("relative"))});
    relativeRoot.insert(QStringLiteral("searchFilesystem"), filesystem);
    invalidObjects.append(relativeRoot);

    auto duplicateCanonicalRoot = base;
    filesystem =
        duplicateCanonicalRoot.value(QStringLiteral("searchFilesystem"))
            .toObject();
    filesystem.insert(QStringLiteral("roots"),
                      QJsonArray{rootObject(QStringLiteral("/same")),
                                 rootObject(QStringLiteral("/same/."))});
    duplicateCanonicalRoot.insert(QStringLiteral("searchFilesystem"),
                                  filesystem);
    invalidObjects.append(duplicateCanonicalRoot);

    auto badExclusion = base;
    filesystem =
        badExclusion.value(QStringLiteral("searchFilesystem")).toObject();
    filesystem.insert(
        QStringLiteral("roots"),
        QJsonArray{rootObject(QStringLiteral("/root"),
                              QJsonArray{QStringLiteral("a/../b")})});
    badExclusion.insert(QStringLiteral("searchFilesystem"), filesystem);
    invalidObjects.append(badExclusion);

    auto enabledWithoutRoots = base;
    filesystem = enabledWithoutRoots.value(QStringLiteral("searchFilesystem"))
                     .toObject();
    filesystem.insert(QStringLiteral("enabled"), true);
    enabledWithoutRoots.insert(QStringLiteral("searchFilesystem"), filesystem);
    invalidObjects.append(enabledWithoutRoots);

    QJsonArray tooManyRoots;
    for (qsizetype index = 0;
         index <= HyprShelld::SearchSettings::maximumFilesystemRoots; ++index) {
      tooManyRoots.append(rootObject(QStringLiteral("/root-%1").arg(index)));
    }
    auto excessiveRoots = base;
    filesystem =
        excessiveRoots.value(QStringLiteral("searchFilesystem")).toObject();
    filesystem.insert(QStringLiteral("roots"), tooManyRoots);
    excessiveRoots.insert(QStringLiteral("searchFilesystem"), filesystem);
    invalidObjects.append(excessiveRoots);

    auto missingAdvancedField = base;
    filesystem = missingAdvancedField.value(QStringLiteral("searchFilesystem"))
                     .toObject();
    filesystem.remove(QStringLiteral("searchDocumentProperties"));
    missingAdvancedField.insert(QStringLiteral("searchFilesystem"), filesystem);
    invalidObjects.append(missingAdvancedField);

    auto missingMediaField = base;
    filesystem =
        missingMediaField.value(QStringLiteral("searchFilesystem")).toObject();
    filesystem.remove(QStringLiteral("searchUserExtendedAttributes"));
    missingMediaField.insert(QStringLiteral("searchFilesystem"), filesystem);
    invalidObjects.append(missingMediaField);

    auto locationWithoutMedia = base;
    filesystem = locationWithoutMedia.value(QStringLiteral("searchFilesystem"))
                     .toObject();
    filesystem.insert(QStringLiteral("searchMediaMetadata"), false);
    filesystem.insert(QStringLiteral("searchEmbeddedGpsLocation"), true);
    locationWithoutMedia.insert(QStringLiteral("searchFilesystem"), filesystem);
    invalidObjects.append(locationWithoutMedia);

    auto invalidInputSize = base;
    filesystem =
        invalidInputSize.value(QStringLiteral("searchFilesystem")).toObject();
    filesystem.insert(QStringLiteral("maximumExtractedInputSizeMiB"), 2);
    invalidInputSize.insert(QStringLiteral("searchFilesystem"), filesystem);
    invalidObjects.append(invalidInputSize);

    auto excerptsWithoutSource = base;
    filesystem = excerptsWithoutSource.value(QStringLiteral("searchFilesystem"))
                     .toObject();
    filesystem.insert(QStringLiteral("showMatchedExcerpts"), true);
    excerptsWithoutSource.insert(QStringLiteral("searchFilesystem"),
                                 filesystem);
    invalidObjects.append(excerptsWithoutSource);

    for (auto invalid : invalidObjects) {
      invalid.insert(QStringLiteral("barHeight"), 72);
      auto bytes = QJsonDocument(invalid).toJson(QJsonDocument::Compact);
      bytes.append('\n');
      QTemporaryDir directory;
      QVERIFY(directory.isValid());
      const auto paths = pathsFor(directory.path());
      QVERIFY(writeFile(paths.activeFile, bytes));
      QVERIFY(writeFile(paths.recoveryFile, bytes));

      const auto loaded = ConfigStore(paths).load();
      QVERIFY2(loaded.success, qPrintable(loaded.error));
      QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Defaulted);
      auto expected = freshState();
      expected.revision = 1;
      QCOMPARE(loaded.state, expected);
    }
  }

  void recoversOrderedLauncherFavoritesFromLastGood() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));

    auto next = loaded.state;
    next.launcherFavoriteDesktopIds = {
        QStringLiteral("missing.desktop"),
        QStringLiteral("present.desktop"),
        QStringLiteral("another-missing.desktop"),
    };
    next.revision = 1;
    QString error;
    QVERIFY2(store.persist(loaded.state, next, std::nullopt, error),
             qPrintable(error));

    auto damaged = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    damaged.insert(QStringLiteral("barHeight"), 80);
    damaged.insert(QStringLiteral("launcherFavoriteDesktopIds"),
                   QJsonArray{QStringLiteral("duplicate.desktop"),
                              QStringLiteral("duplicate.desktop")});
    auto damagedBytes = QJsonDocument(damaged).toJson(QJsonDocument::Compact);
    damagedBytes.append('\n');
    QVERIFY(writeFile(paths.activeFile, damagedBytes));

    const auto recovered = store.load();
    QVERIFY2(recovered.success, qPrintable(recovered.error));
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(recovered.state, next);
    QCOMPARE(recovered.state.launcherFavoriteDesktopIds,
             next.launcherFavoriteDesktopIds);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void recoversSearchSettingsFromLastGood() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));

    auto next = loaded.state;
    next.searchExperience = {
        .defaultSurfaceMode = QStringLiteral("search-bar"),
        .applicationResultsEnabled = false,
        .webResultsEnabled = true,
        .webEngine = QStringLiteral("qwant"),
    };
    next.searchFilesystem = {
        .enabled = true,
        .roots = {{
            .path = QStringLiteral("/home/example/Documents"),
            .excludedRelativePathPrefixes =
                {
                    QStringLiteral("Private"),
                    QStringLiteral("Build/output"),
                },
        }},
        .includeHidden = true,
        .followSymlinks = false,
        .includeNestedMounts = true,
        .allowRemoteFilesystems = false,
    };
    next.revision = 1;
    QString error;
    QVERIFY2(store.persist(loaded.state, next, std::nullopt, error),
             qPrintable(error));

    auto damaged = QJsonDocument::fromJson(readFile(paths.activeFile)).object();
    auto filesystem =
        damaged.value(QStringLiteral("searchFilesystem")).toObject();
    filesystem.insert(
        QStringLiteral("roots"),
        QJsonArray{
            QJsonObject{
                {QStringLiteral("path"), QStringLiteral("/same")},
                {QStringLiteral("excludedRelativePathPrefixes"), QJsonArray()}},
            QJsonObject{
                {QStringLiteral("path"), QStringLiteral("/same/.")},
                {QStringLiteral("excludedRelativePathPrefixes"), QJsonArray()}},
        });
    damaged.insert(QStringLiteral("searchFilesystem"), filesystem);
    auto damagedBytes = QJsonDocument(damaged).toJson(QJsonDocument::Compact);
    damagedBytes.append('\n');
    QVERIFY(writeFile(paths.activeFile, damagedBytes));

    const auto recovered = store.load();
    QVERIFY2(recovered.success, qPrintable(recovered.error));
    QCOMPARE(recovered.recoveryState, ConfigRecoveryState::Recovered);
    QCOMPARE(recovered.state, next);
    QCOMPARE(readFile(paths.activeFile), readFile(paths.recoveryFile));
  }

  void preservesUnsupportedFutureState() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    QVERIFY(ConfigStore(paths).load().success);

    const auto future = futureSnapshot();
    QVERIFY(writeFile(paths.activeFile, future));

    const auto loaded = ConfigStore(paths).load();
    QVERIFY(!loaded.success);
    QVERIFY(
        loaded.error.contains(QStringLiteral("Unsupported format version")));
    QCOMPARE(readFile(paths.activeFile), future);
  }

  void preservesUnsupportedFutureRecoveryState() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    QVERIFY(ConfigStore(paths).load().success);

    const auto active = readFile(paths.activeFile);
    const auto future = futureSnapshot();
    QVERIFY(writeFile(paths.recoveryFile, future));

    const auto loaded = ConfigStore(paths).load();
    QVERIFY(!loaded.success);
    QVERIFY(
        loaded.error.contains(QStringLiteral("Unsupported format version")));
    QCOMPARE(readFile(paths.activeFile), active);
    QCOMPARE(readFile(paths.recoveryFile), future);
  }

  void acceptsAndPreservesSharedSpacingBounds() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const auto snapshot = QByteArrayLiteral(
        "{\"formatVersion\":3,\"revision\":\"17\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":true,"
        "\"shellInnerSpacing\":0,\"shellOuterSpacing\":32,"
        "\"syncHyprlandWindowSpacing\":false}\n");
    QVERIFY(writeFile(paths.activeFile, snapshot));

    const auto loaded = ConfigStore(paths).load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.state.shellInnerSpacing, 0U);
    QCOMPARE(loaded.state.shellOuterSpacing, 32U);
    QCOMPARE(loaded.state.syncHyprlandWindowSpacing, false);
    QCOMPARE(loaded.state.appearanceMode, QStringLiteral("dark"));
    QCOMPARE(loaded.state.revision, quint64(17));
    QCOMPARE(QJsonDocument::fromJson(readFile(paths.activeFile)).object(),
             QJsonDocument::fromJson(readFile(paths.recoveryFile)).object());
    QCOMPARE(QJsonDocument::fromJson(readFile(paths.activeFile))
                 .object()
        .value(QStringLiteral("formatVersion"))
                 .toInteger(),
             currentConfigFormatVersion);
  }

  void defaultsSemanticallyDamagedCoreState_data() {
    QTest::addColumn<QByteArray>("data");

    QTest::newRow("missing-height")
        << QByteArrayLiteral("{\"formatVersion\":1,\"revision\":\"0\"}\n");
    QTest::newRow("fractional-version") << QByteArrayLiteral(
        "{\"formatVersion\":1.5,\"revision\":\"0\",\"barHeight\":48}\n");
    QTest::newRow("fractional-height") << QByteArrayLiteral(
        "{\"formatVersion\":1,\"revision\":\"0\",\"barHeight\":48.5}\n");
    QTest::newRow("leading-zero-revision") << QByteArrayLiteral(
        "{\"formatVersion\":1,\"revision\":\"01\",\"barHeight\":48}\n");
    QTest::newRow("overflowing-revision")
        << QByteArrayLiteral("{\"formatVersion\":1,\"revision\":"
                             "\"18446744073709551616\",\"barHeight\":48}\n");
    QTest::newRow("height-out-of-range") << QByteArrayLiteral(
        "{\"formatVersion\":1,\"revision\":\"0\",\"barHeight\":23}\n");
    QTest::newRow("version-two-missing-border") << QByteArrayLiteral(
        "{\"formatVersion\":2,\"revision\":\"0\",\"barHeight\":40}\n");
    QTest::newRow("border-enabled-not-boolean") << QByteArrayLiteral(
        "{\"formatVersion\":2,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":1,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":true}\n");
    QTest::newRow("border-width-out-of-range") << QByteArrayLiteral(
        "{\"formatVersion\":2,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":21,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":true}\n");
    QTest::newRow("border-radius-fractional") << QByteArrayLiteral(
        "{\"formatVersion\":2,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":2.5,\"syncHyprlandWindowBorders\":true}\n");
    QTest::newRow("border-sync-not-boolean") << QByteArrayLiteral(
        "{\"formatVersion\":2,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":\"yes\"}\n");
    QTest::newRow("version-three-missing-spacing") << QByteArrayLiteral(
        "{\"formatVersion\":3,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":true}\n");
    QTest::newRow("inner-spacing-fractional") << QByteArrayLiteral(
        "{\"formatVersion\":3,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":true,"
        "\"shellInnerSpacing\":8.5,\"shellOuterSpacing\":12,"
        "\"syncHyprlandWindowSpacing\":true}\n");
    QTest::newRow("inner-spacing-negative") << QByteArrayLiteral(
        "{\"formatVersion\":3,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":true,"
        "\"shellInnerSpacing\":-1,\"shellOuterSpacing\":12,"
        "\"syncHyprlandWindowSpacing\":true}\n");
    QTest::newRow("outer-spacing-too-large") << QByteArrayLiteral(
        "{\"formatVersion\":3,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":true,"
        "\"shellInnerSpacing\":8,\"shellOuterSpacing\":33,"
        "\"syncHyprlandWindowSpacing\":true}\n");
    QTest::newRow("spacing-sync-not-boolean") << QByteArrayLiteral(
        "{\"formatVersion\":3,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":true,"
        "\"shellInnerSpacing\":8,\"shellOuterSpacing\":12,"
        "\"syncHyprlandWindowSpacing\":\"yes\"}\n");
    QTest::newRow("version-four-missing-appearance-mode") << QByteArrayLiteral(
        "{\"formatVersion\":4,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":true,"
        "\"shellInnerSpacing\":8,\"shellOuterSpacing\":12,"
        "\"syncHyprlandWindowSpacing\":true}\n");
    QTest::newRow("appearance-mode-not-string") << QByteArrayLiteral(
        "{\"formatVersion\":4,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":true,"
        "\"shellInnerSpacing\":8,\"shellOuterSpacing\":12,"
        "\"syncHyprlandWindowSpacing\":true,\"appearanceMode\":1}\n");
    QTest::newRow("appearance-mode-unknown") << QByteArrayLiteral(
        "{\"formatVersion\":4,\"revision\":\"0\",\"barHeight\":40,"
        "\"shellBorderEnabled\":true,\"shellBorderWidth\":1,"
        "\"shellBorderRadius\":15,\"syncHyprlandWindowBorders\":true,"
        "\"shellInnerSpacing\":8,\"shellOuterSpacing\":12,"
        "\"syncHyprlandWindowSpacing\":true,\"appearanceMode\":\"system\"}\n");
  }

  void defaultsSemanticallyDamagedCoreState() {
    QFETCH(QByteArray, data);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    QVERIFY(writeFile(paths.activeFile, data));

    const auto loaded = ConfigStore(paths).load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    auto expected = freshState();
    if (QJsonDocument::fromJson(data).object().value("revision") == "0")
      expected.revision = 1;
    QCOMPARE(loaded.state, expected);
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Defaulted);
  }

  void boundsSnapshotBytesBeforeParsing() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    QVERIFY(writeFile(paths.activeFile, QByteArray(3 * 1024 * 1024 + 1, 'x')));

    const auto loaded = ConfigStore(paths).load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));
    QCOMPARE(loaded.recoveryState, ConfigRecoveryState::Defaulted);
    QCOMPARE(loaded.state, freshState());
    const auto copies = backups(paths.activeFile);
    QCOMPARE(copies.size(), 1);
    QCOMPARE(readFile(copies.first()), QByteArray(3 * 1024 * 1024 + 1, 'x'));
  }

  void failedWritePreservesActiveState() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto paths = pathsFor(directory.path());
    const ConfigStore store(paths);
    const auto loaded = store.load();
    QVERIFY2(loaded.success, qPrintable(loaded.error));

    const auto original = readFile(paths.activeFile);
    const auto configDirectory = QFileInfo(paths.activeFile).absolutePath();
    const auto heldDirectory = configDirectory + QStringLiteral(".held");
    QVERIFY(QDir().rename(configDirectory, heldDirectory));
    QFile blocker(configDirectory);
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.close();

    QString error;
    auto next = loaded.state;
    next.barHeight = 56;
    next.shellInnerSpacing = 0;
    next.shellOuterSpacing = 32;
    next.syncHyprlandWindowSpacing = false;
    next.launcherFavoriteDesktopIds = {QStringLiteral("missing.desktop")};
    next.revision = 1;
    const auto persisted = store.persist(loaded.state, next,
                                         loaded.legacyWorkspaceSettings, error);

    QVERIFY(blocker.remove());
    QVERIFY(QDir().rename(heldDirectory, configDirectory));
    QVERIFY(!persisted);
    QVERIFY(!error.isEmpty());
    QCOMPARE(readFile(paths.activeFile), original);
  }
};

QTEST_APPLESS_MAIN(ConfigStoreTest)

#include "config_store_test.moc"
