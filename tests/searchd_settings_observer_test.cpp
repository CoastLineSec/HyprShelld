#include "searchd/launcher_core.h"
#include "searchd/search_service.h"
#include "searchd/search_settings_observer.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QVariantMap>
#include <QtTest>

#include <filesystem>
#include <memory>
#include <utility>

using namespace HyprShelld;
using namespace HyprShelld::Searchd;

namespace {

const QString configService = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString configInterface = QStringLiteral("org.hyprshelld.Config1");
const QString propertiesInterface =
    QStringLiteral("org.freedesktop.DBus.Properties");

class EmptyCatalog final : public ApplicationCatalogSource {
public:
  EmptyCatalog() {
    auto snapshot = ApplicationCatalogSnapshot::create(1, {});
    Q_ASSERT(snapshot.has_value());
    snapshot_ = std::make_shared<ApplicationCatalogSnapshot>(
        std::move(snapshot.value()));
  }

  [[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
  snapshot() const override {
    return snapshot_;
  }

private:
  std::shared_ptr<const ApplicationCatalogSnapshot> snapshot_;
};

class RejectingActivation final : public ApplicationActivationBackend {
public:
  [[nodiscard]] ApplicationActivationResult
  activate(const ApplicationActivationRequest &) override {
    return ApplicationActivationResult(
        ApplicationActivationStatus::LaunchRejected);
  }
};

[[nodiscard]] std::filesystem::path nativePath(const QString &path) {
  const auto encoded = QFile::encodeName(path);
  return std::filesystem::path(encoded.constData());
}

[[nodiscard]] QVariantMap
experienceProperties(const SearchExperienceConfig &experience) {
  return {
      {QStringLiteral("SearchDefaultSurfaceMode"),
       experience.defaultSurfaceMode},
      {QStringLiteral("SearchApplicationResultsEnabled"),
       experience.applicationResultsEnabled},
      {QStringLiteral("SearchWebResultsEnabled"), experience.webResultsEnabled},
      {QStringLiteral("SearchWebEngine"), experience.webEngine},
  };
}

[[nodiscard]] QVariantMap
filesystemProperties(const SearchFilesystemConfig &filesystem) {
  return {
      {QStringLiteral("SearchFilesystemEnabled"), filesystem.enabled},
      {QStringLiteral("SearchFilesystemRoots"),
       QVariant::fromValue(filesystem.roots)},
      {QStringLiteral("SearchFilesystemIncludeHidden"),
       filesystem.includeHidden},
      {QStringLiteral("SearchFilesystemFollowSymlinks"),
       filesystem.followSymlinks},
      {QStringLiteral("SearchFilesystemIncludeNestedMounts"),
       filesystem.includeNestedMounts},
      {QStringLiteral("SearchFilesystemAllowRemoteFilesystems"),
       filesystem.allowRemoteFilesystems},
      {QStringLiteral("SearchFilesystemSearchTextAndMarkupContents"),
       filesystem.searchTextAndMarkupContents},
      {QStringLiteral("SearchFilesystemSearchSourceCodeContents"),
       filesystem.searchSourceCodeContents},
      {QStringLiteral("SearchFilesystemSearchDocumentContents"),
       filesystem.searchDocumentContents},
      {QStringLiteral("SearchFilesystemSearchDocumentProperties"),
       filesystem.searchDocumentProperties},
      {QStringLiteral("SearchFilesystemSearchMediaMetadata"),
       filesystem.searchMediaMetadata},
      {QStringLiteral("SearchFilesystemSearchEmbeddedGpsLocation"),
       filesystem.searchEmbeddedGpsLocation},
      {QStringLiteral("SearchFilesystemSearchUserExtendedAttributes"),
       filesystem.searchUserExtendedAttributes},
      {QStringLiteral("SearchFilesystemMaximumExtractedInputSizeMiB"),
       static_cast<uint>(filesystem.maximumExtractedInputSize)},
      {QStringLiteral("SearchFilesystemShowMatchedExcerpts"),
       filesystem.showMatchedExcerpts},
  };
}

[[nodiscard]] QVariantMap
fullProperties(const SearchExperienceConfig &experience,
               const SearchFilesystemConfig &filesystem,
               const qulonglong revision) {
  auto result = experienceProperties(experience);
  const auto filesystemGroup = filesystemProperties(filesystem);
  for (auto iterator = filesystemGroup.cbegin();
       iterator != filesystemGroup.cend(); ++iterator) {
    result.insert(iterator.key(), iterator.value());
  }
  result.insert(QStringLiteral("Revision"),
                QVariant::fromValue<qulonglong>(revision));
  return result;
}

class FakeConfigObject final : public QDBusVirtualObject {
public:
  explicit FakeConfigObject(QDBusConnection connection)
      : connection_(std::move(connection)) {}

  QString introspect(const QString &) const override {
    return QStringLiteral(
        "<interface name=\"org.hyprshelld.Config1\">"
        "<property name=\"Revision\" type=\"t\" access=\"read\"/>"
        "</interface>");
  }

  bool handleMessage(const QDBusMessage &message,
                     const QDBusConnection &) override {
    if (message.interface() != propertiesInterface ||
        message.member() != QStringLiteral("GetAll")) {
      return false;
    }
    if (message.arguments() != QVariantList{configInterface}) {
      connection_.send(message.createErrorReply(
          QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs"),
          QStringLiteral("Unknown interface")));
      return true;
    }
    ++getAllCalls;
    if (holdReplies) {
      heldReplies_.append(message);
      return true;
    }
    return sendReply(message);
  }

  void setState(SearchExperienceConfig experience,
                SearchFilesystemConfig filesystem, const qulonglong revision) {
    experience_ = std::move(experience);
    filesystem_ = std::move(filesystem);
    revision_ = revision;
  }

  [[nodiscard]] bool announce(const QVariantMap &changed,
                              const QStringList &invalidated = {}) const {
    auto withRevision = changed;
    if (!withRevision.contains(QStringLiteral("Revision"))) {
      withRevision.insert(QStringLiteral("Revision"),
                          QVariant::fromValue<qulonglong>(revision_));
    }
    QDBusMessage signal = QDBusMessage::createSignal(
        configPath, propertiesInterface, QStringLiteral("PropertiesChanged"));
    signal.setArguments(
        {configInterface, std::move(withRevision), invalidated});
    return connection_.send(signal);
  }

  [[nodiscard]] bool announceFull() const {
    return announce(fullProperties(experience_, filesystem_, revision_));
  }

  [[nodiscard]] qsizetype heldReplyCount() const { return heldReplies_.size(); }

  [[nodiscard]] bool releaseFirstReply() {
    if (heldReplies_.isEmpty())
      return false;
    return sendReply(heldReplies_.takeFirst());
  }

  bool holdReplies = false;
  int getAllCalls = 0;

private:
  [[nodiscard]] bool sendReply(const QDBusMessage &message) const {
    return connection_.send(message.createReply(
        QVariantList{fullProperties(experience_, filesystem_, revision_)}));
  }

  QDBusConnection connection_;
  SearchExperienceConfig experience_;
  SearchFilesystemConfig filesystem_;
  qulonglong revision_ = 0;
  QList<QDBusMessage> heldReplies_;
};

class ConfigOwner final {
public:
  explicit ConfigOwner(QString connectionName)
      : connectionName_(std::move(connectionName)),
        connection_(QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                  connectionName_)),
        object_(connection_) {}

  ~ConfigOwner() {
    if (ownsName_)
      connection_.unregisterService(configService);
    if (objectRegistered_)
      connection_.unregisterObject(configPath);
    QDBusConnection::disconnectFromBus(connectionName_);
  }

  [[nodiscard]] bool start() {
    if (!connection_.isConnected())
      return false;
    objectRegistered_ = connection_.registerVirtualObject(configPath, &object_);
    if (!objectRegistered_)
      return false;
    ownsName_ = connection_.registerService(configService);
    return ownsName_;
  }

  [[nodiscard]] bool releaseName() {
    if (!ownsName_)
      return true;
    if (!connection_.unregisterService(configService))
      return false;
    ownsName_ = false;
    return true;
  }

  [[nodiscard]] FakeConfigObject &object() { return object_; }

private:
  QString connectionName_;
  QDBusConnection connection_;
  FakeConfigObject object_;
  bool objectRegistered_ = false;
  bool ownsName_ = false;
};

struct WebState final {
  QString status;
  bool enabled = false;
  QString engine;
  qulonglong revision = 0;
};

[[nodiscard]] WebState webState(SearchService &service) {
  WebState result;
  result.status =
      service.GetWebSearchState(result.enabled, result.engine, result.revision);
  return result;
}

struct FilesystemState final {
  QString status;
  qulonglong revision = 0;
  qulonglong generation = 0;
  qulonglong files = 0;
  qulonglong folders = 0;
  qulonglong contentFiles = 0;
  qulonglong metadataFiles = 0;
  qulonglong bytes = 0;
  qlonglong lastSuccess = -1;
  HyprShelld::Search1::FilesystemSkippedCounts skipped;
  HyprShelld::Search1::FilesystemRootHealthRows rootHealth;
  QString error;
};

[[nodiscard]] FilesystemState filesystemState(SearchService &service) {
  FilesystemState result;
  result.status = service.GetFilesystemIndexState(
      result.revision, result.generation, result.files, result.folders,
      result.contentFiles, result.metadataFiles, result.bytes,
      result.lastSuccess, result.skipped, result.rootHealth, result.error);
  return result;
}

[[nodiscard]] bool usable(const FilesystemState &state) {
  return (state.status == QStringLiteral("ready") ||
          state.status == QStringLiteral("changes-delayed") ||
          state.status == QStringLiteral("partial")) &&
         state.generation != 0;
}

} // namespace

class SearchdSettingsObserverTest final : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() {
    QVERIFY2(bus_.isConnected(), qPrintable(bus_.lastError().message()));
    qDBusRegisterMetaType<SearchFilesystemRoot>();
    qDBusRegisterMetaType<SearchFilesystemRoots>();
  }

  void exactCompleteGroupsAdvanceAndStaleRollbackIsIgnored() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    ConfigOwner config(QStringLiteral("searchd-settings-config-sequence"));
    SearchExperienceConfig initial;
    initial.webResultsEnabled = false;
    initial.webEngine = QStringLiteral("google");
    config.object().setState(initial, SearchFilesystemConfig{}, 7);
    QVERIFY(config.start());

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, bus_);
    QVERIFY(service.setFilesystemDatabasePath(nativePath(temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3")))));
    service.clearSearchConfiguration();
    SearchSettingsObserver observer(service, bus_);
    observer.start();

    QTRY_COMPARE_WITH_TIMEOUT(webState(service).status,
                              QStringLiteral("configured"), 3000);
    QCOMPARE(webState(service).revision, 7ULL);
    QCOMPARE(webState(service).engine, QStringLiteral("google"));
    QVERIFY(!webState(service).enabled);

    auto next = initial;
    next.webResultsEnabled = true;
    next.webEngine = QStringLiteral("brave");
    config.object().setState(next, SearchFilesystemConfig{}, 8);
    auto changed = experienceProperties(next);
    changed.insert(QStringLiteral("Revision"),
                   QVariant::fromValue<qulonglong>(8));
    QVERIFY(config.object().announce(changed));
    QTRY_COMPARE_WITH_TIMEOUT(webState(service).revision, 8ULL, 3000);
    QCOMPARE(webState(service).engine, QStringLiteral("brave"));
    QVERIFY(webState(service).enabled);

    auto stale = initial;
    stale.webEngine = QStringLiteral("bing");
    auto staleChanged = experienceProperties(stale);
    staleChanged.insert(QStringLiteral("Revision"),
                        QVariant::fromValue<qulonglong>(7));
    QVERIFY(config.object().announce(staleChanged));
    QTest::qWait(50);
    QCOMPARE(webState(service).revision, 8ULL);
    QCOMPARE(webState(service).engine, QStringLiteral("brave"));
    QVERIFY(webState(service).enabled);
  }

  void partialOrEqualRevisionConflictFailsClosedUntilExactRefresh() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    ConfigOwner config(QStringLiteral("searchd-settings-config-failclosed"));
    SearchExperienceConfig experience;
    experience.webResultsEnabled = true;
    experience.webEngine = QStringLiteral("duckduckgo");
    config.object().setState(experience, SearchFilesystemConfig{}, 3);
    QVERIFY(config.start());

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, bus_);
    QVERIFY(service.setFilesystemDatabasePath(nativePath(temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3")))));
    service.clearSearchConfiguration();
    SearchSettingsObserver observer(service, bus_);
    observer.start();
    QTRY_COMPARE_WITH_TIMEOUT(webState(service).revision, 3ULL, 3000);

    auto replacement = experience;
    replacement.webEngine = QStringLiteral("kagi");
    config.object().setState(replacement, SearchFilesystemConfig{}, 4);
    config.object().holdReplies = true;
    QVERIFY(config.object().announce(
        {{QStringLiteral("SearchWebEngine"), replacement.webEngine},
         {QStringLiteral("Revision"), QVariant::fromValue<qulonglong>(4)}}));
    QTRY_COMPARE_WITH_TIMEOUT(webState(service).status,
                              QStringLiteral("unavailable"), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(config.object().heldReplyCount(), qsizetype{1},
                              3000);
    config.object().holdReplies = false;
    QVERIFY(config.object().releaseFirstReply());
    QTRY_COMPARE_WITH_TIMEOUT(webState(service).revision, 4ULL, 3000);
    QCOMPARE(webState(service).engine, QStringLiteral("kagi"));

    auto conflict = replacement;
    conflict.webEngine = QStringLiteral("startpage");
    config.object().setState(conflict, SearchFilesystemConfig{}, 4);
    config.object().holdReplies = true;
    auto conflictChanged = experienceProperties(conflict);
    conflictChanged.insert(QStringLiteral("Revision"),
                           QVariant::fromValue<qulonglong>(4));
    QVERIFY(config.object().announce(conflictChanged));
    QTRY_COMPARE_WITH_TIMEOUT(webState(service).status,
                              QStringLiteral("unavailable"), 3000);
    QTRY_COMPARE_WITH_TIMEOUT(config.object().heldReplyCount(), qsizetype{1},
                              3000);

    config.object().setState(conflict, SearchFilesystemConfig{}, 5);
    config.object().holdReplies = false;
    QVERIFY(config.object().releaseFirstReply());
    QTRY_COMPARE_WITH_TIMEOUT(webState(service).revision, 5ULL, 3000);
    QCOMPARE(webState(service).engine, QStringLiteral("startpage"));
  }

  void advancedFilesystemProjectionIsAppliedAndInvalidDependencyFailsClosed() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    QVERIFY(QDir().mkpath(root));
    QFile fixture(root + QStringLiteral("/opaque.txt"));
    QVERIFY(fixture.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(fixture.write(QByteArrayLiteral(
                 "private observer content needle\nsecond line")),
             qint64{43});
    fixture.close();

    ConfigOwner config(QStringLiteral("searchd-settings-config-advanced"));
    SearchFilesystemConfig filesystem{
        .enabled = true,
        .roots = {{.path = root, .excludedRelativePathPrefixes = {}}},
        .searchTextAndMarkupContents = true,
        .maximumExtractedInputSize = SearchFilesystemInputSizeMiB::MiB1,
        .showMatchedExcerpts = true,
    };
    config.object().setState(SearchExperienceConfig{}, filesystem, 11);
    QVERIFY(config.start());

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, bus_);
    QVERIFY(service.setFilesystemDatabasePath(nativePath(temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3")))));
    service.clearSearchConfiguration();
    SearchSettingsObserver observer(service, bus_);
    observer.start();

    QTRY_VERIFY_WITH_TIMEOUT(usable(filesystemState(service)), 10000);
    const auto ready = filesystemState(service);
    QCOMPARE(ready.revision, 11ULL);
    qulonglong generation = 0;
    QString queryStatus;
    const auto rows = service.QueryFilesystem(
        QStringLiteral("observer-advanced"), ready.generation,
        QStringLiteral("file"), QStringLiteral("observer content needle"), 8,
        generation, queryStatus);
    QCOMPARE(generation, ready.generation);
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.first().matchField, QStringLiteral("text-markup-content"));
    QVERIFY(rows.first().excerpt.contains(
        QStringLiteral("observer content needle"), Qt::CaseInsensitive));
    QVERIFY(!rows.first().excerpt.contains(u'\n'));

    auto invalid = filesystem;
    invalid.searchTextAndMarkupContents = false;
    invalid.showMatchedExcerpts = true;
    config.object().setState(SearchExperienceConfig{}, invalid, 12);
    QVERIFY(config.object().announceFull());
    QTRY_COMPARE_WITH_TIMEOUT(filesystemState(service).status,
                              QStringLiteral("off"), 3000);
    QCOMPARE(filesystemState(service).generation, 0ULL);
    QCOMPARE(webState(service).status, QStringLiteral("unavailable"));
  }

  void ownerRestartRejectsDelayedPriorOwnerReply() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    ConfigOwner oldOwner(QStringLiteral("searchd-settings-config-old"));
    SearchExperienceConfig oldExperience;
    oldExperience.webEngine = QStringLiteral("google");
    oldOwner.object().setState(oldExperience, SearchFilesystemConfig{}, 91);
    oldOwner.object().holdReplies = true;
    QVERIFY(oldOwner.start());

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, bus_);
    QVERIFY(service.setFilesystemDatabasePath(nativePath(temporary.filePath(
        QStringLiteral("private/searchd/filesystem.sqlite3")))));
    service.clearSearchConfiguration();
    SearchSettingsObserver observer(service, bus_);
    observer.start();
    QTRY_COMPARE_WITH_TIMEOUT(oldOwner.object().heldReplyCount(), qsizetype{1},
                              3000);
    QCOMPARE(webState(service).status, QStringLiteral("unavailable"));

    QVERIFY(oldOwner.releaseName());
    ConfigOwner newOwner(QStringLiteral("searchd-settings-config-new"));
    SearchExperienceConfig newExperience;
    newExperience.webEngine = QStringLiteral("mojeek");
    newOwner.object().setState(newExperience, SearchFilesystemConfig{}, 1);
    QVERIFY(newOwner.start());
    QTRY_COMPARE_WITH_TIMEOUT(webState(service).status,
                              QStringLiteral("configured"), 3000);
    QCOMPARE(webState(service).revision, 1ULL);
    QCOMPARE(webState(service).engine, QStringLiteral("mojeek"));

    QVERIFY(oldOwner.object().releaseFirstReply());
    QTest::qWait(50);
    QCOMPARE(webState(service).revision, 1ULL);
    QCOMPARE(webState(service).engine, QStringLiteral("mojeek"));

    QVERIFY(newOwner.releaseName());
    QTRY_COMPARE_WITH_TIMEOUT(webState(service).status,
                              QStringLiteral("unavailable"), 3000);
  }

private:
  QDBusConnection bus_ = QDBusConnection::sessionBus();
};

QTEST_GUILESS_MAIN(SearchdSettingsObserverTest)

#include "searchd_settings_observer_test.moc"
