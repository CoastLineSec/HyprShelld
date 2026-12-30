#pragma once

#include "config/search_settings.h"
#include "filesystem_change_monitor.h"
#include "filesystem_name_index.h"

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include <QtTypes>

#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <stop_token>

namespace HyprShelld::Searchd {

struct FilesystemPromotionGuard;

struct FilesystemRuntimeRootHealth final {
  qsizetype configuredRootIndex = -1;
  QString status = QStringLiteral("invalid-root");
  qulonglong indexedFiles = 0;
  qulonglong indexedFolders = 0;
  qulonglong watchedDirectories = 0;

  friend bool operator==(const FilesystemRuntimeRootHealth &,
                         const FilesystemRuntimeRootHealth &) = default;
};

struct FilesystemRuntimeState final {
  QString status = QStringLiteral("off");
  qulonglong configRevision = 0;
  qulonglong generation = 0;
  qulonglong indexedFiles = 0;
  qulonglong indexedFolders = 0;
  qulonglong indexedContentFiles = 0;
  qulonglong indexedMetadataFiles = 0;
  QVector<FilesystemRuntimeRootHealth> rootHealth;
  qulonglong indexSizeBytes = 0;
  qlonglong lastSuccessMilliseconds = -1;
  FilesystemIndexSkippedCounts skipped;
  QString errorCode = QStringLiteral("none");

  friend bool operator==(const FilesystemRuntimeState &left,
                         const FilesystemRuntimeState &right) {
    const auto &a = left.skipped;
    const auto &b = right.skipped;
    return left.status == right.status &&
           left.configRevision == right.configRevision &&
           left.generation == right.generation &&
           left.indexedFiles == right.indexedFiles &&
           left.indexedFolders == right.indexedFolders &&
           left.indexedContentFiles == right.indexedContentFiles &&
           left.indexedMetadataFiles == right.indexedMetadataFiles &&
           left.rootHealth == right.rootHealth &&
           left.indexSizeBytes == right.indexSizeBytes &&
           left.lastSuccessMilliseconds == right.lastSuccessMilliseconds &&
           a.invalidRoots == b.invalidRoots &&
           a.duplicateRoots == b.duplicateRoots &&
           a.unsupportedFilesystemRoots == b.unsupportedFilesystemRoots &&
           a.hiddenEntries == b.hiddenEntries &&
           a.symbolicLinks == b.symbolicLinks &&
           a.rejectedSymlinkTargets == b.rejectedSymlinkTargets &&
           a.mountBoundaries == b.mountBoundaries &&
           a.unsupportedFilesystemEntries == b.unsupportedFilesystemEntries &&
           a.specialEntries == b.specialEntries &&
           a.invalidNames == b.invalidNames &&
           a.invalidAttributes == b.invalidAttributes &&
           a.excludedEntries == b.excludedEntries &&
           a.overDepthLimit == b.overDepthLimit &&
           a.overPathLimit == b.overPathLimit &&
           a.accessFailures == b.accessFailures && a.loops == b.loops &&
           a.duplicateDirectoryTargets == b.duplicateDirectoryTargets &&
           a.entryLimit == b.entryLimit &&
           a.extractionUnsupportedTypes == b.extractionUnsupportedTypes &&
           a.extractionSourceDisabled == b.extractionSourceDisabled &&
           a.extractionSizeLimitExceeded == b.extractionSizeLimitExceeded &&
           a.extractionEncryptedDocuments == b.extractionEncryptedDocuments &&
           a.extractionChangedFiles == b.extractionChangedFiles &&
           a.extractionResourceLimits == b.extractionResourceLimits &&
           a.extractionFailures == b.extractionFailures &&
           a.extractionTimeBudgetExceeded == b.extractionTimeBudgetExceeded &&
           a.mediaUnsupportedTypes == b.mediaUnsupportedTypes &&
           a.mediaSizeLimitExceeded == b.mediaSizeLimitExceeded &&
           a.mediaTimeBudgetExceeded == b.mediaTimeBudgetExceeded &&
           a.mediaResourceLimits == b.mediaResourceLimits &&
           a.mediaFailures == b.mediaFailures &&
           a.xattrUnsupportedFilesystems == b.xattrUnsupportedFilesystems &&
           a.xattrAccessFailures == b.xattrAccessFailures &&
           a.xattrInvalidTextValues == b.xattrInvalidTextValues &&
           a.xattrResourceLimits == b.xattrResourceLimits &&
           a.xattrTimeBudgetExceeded == b.xattrTimeBudgetExceeded &&
           a.xattrFailures == b.xattrFailures &&
           left.errorCode == right.errorCode;
  }
};

struct FilesystemQueryContext final {
  SearchFilesystemConfig config;
  std::filesystem::path databasePath;
  qulonglong configRevision = 0;
  qulonglong policyEpoch = 0;
  qulonglong generation = 0;
};

struct FilesystemIndexRuntimeHooks final {
  std::function<void(std::stop_token)> beforeRebuild;
  int minimumPauseMs = 5'000;
  int initialRetryMs = 30'000;
  std::function<bool(quint64)> hasSpace = {};
  FilesystemIndexLimits indexLimits{};
};

class FilesystemIndexRuntime final : public QObject {
  Q_OBJECT

public:
  explicit FilesystemIndexRuntime(QObject *parent = nullptr);
  explicit FilesystemIndexRuntime(FilesystemIndexRuntimeHooks hooks,
                                  QObject *parent = nullptr);
  ~FilesystemIndexRuntime() override;

  FilesystemIndexRuntime(const FilesystemIndexRuntime &) = delete;
  FilesystemIndexRuntime &operator=(const FilesystemIndexRuntime &) = delete;

  // The database location is configured once during service startup. Merely
  // selecting a path creates no directory or file.
  [[nodiscard]] bool setDatabasePath(std::filesystem::path databasePath);
  void cleanupInterruptedBuilds();

  // The caller supplies a complete Config1 SearchFilesystem tuple. A
  // restrictive or mixed change withdraws the served identity before work
  // starts; a safe broadening keeps the committed policy queryable until its
  // replacement is atomically promoted.
  [[nodiscard]] bool applyConfiguration(const SearchFilesystemConfig &config,
                                        qulonglong revision);
  void clearConfiguration();

  [[nodiscard]] FilesystemRuntimeState state() const;
  [[nodiscard]] std::optional<FilesystemQueryContext> queryContext() const;
  [[nodiscard]] FilesystemIndexQueryReport
  query(const FilesystemQueryContext &context,
        const FilesystemIndexPolicy &policy, FilesystemEntryKind kind,
        QStringView text, qsizetype limit,
        std::stop_token cancellation = {}) const;
  [[nodiscard]] bool
  contextStillCurrent(const FilesystemQueryContext &context) const;
  void reportQueryFailure(const FilesystemQueryContext &context,
                          const FilesystemIndexQueryReport &report);

  [[nodiscard]] bool requestRescan();
  [[nodiscard]] bool requestRebuild();
  [[nodiscard]] bool requestDelete();

signals:
  void stateChanged();
  void indexIdentityChanged();

private:
  enum class MaintenanceKind { Rebuild, Delete };

  [[nodiscard]] static FilesystemIndexPolicy
  policyFor(const SearchFilesystemConfig &config);
  void startMaintenance(MaintenanceKind kind);
  void handleFilesystemChange(bool monitoringFailed, bool lostRoot = false);
  [[nodiscard]] bool beginRescan(bool automatic);
  void resetSchedule();
  void scheduleChange();
  void scheduleRetry(qint64 watchPause = -1);
  void runScheduledWork();
  void buildFinished(const FilesystemIndexBuildReport &report,
                     bool incompleteWatch);
  void finishRebuild(qulonglong epoch, const SearchFilesystemConfig &config,
                     const FilesystemIndexBuildReport &report,
                     FilesystemWatchPlan watchPlan);
  void finishPromotedRebuild(qulonglong epoch,
                             const SearchFilesystemConfig &config,
                             const FilesystemIndexBuildReport &report,
                             FilesystemWatchPlan watchPlan);
  void finishDelete(qulonglong epoch, bool removed, const QString &errorCode);

  mutable std::mutex mutex_;
  mutable std::shared_mutex databaseIdentityMutex_;
  QThreadPool maintenanceWorkers_;
  FilesystemChangeMonitor changeMonitor_;
  // Owned exclusively by the runtime thread. Workers only return results
  // tagged with their maintenance epoch.
  QTimer automaticTimer_;
  QElapsedTimer sinceBuild_;
  qint64 cooldownMs_ = 0;
  int retryMs_ = 0;
  int watchRetryMs_ = 0;
  bool releaseLimitedWatches_ = false;
  quint64 requiredSpace_ = 0;
  QVector<qsizetype> missingRoots_;
  bool building_ = false;
  bool automaticBuild_ = false;
  bool dirty_ = false;
  bool lostRoot_ = false;
  std::filesystem::path databasePath_;
  FilesystemIndexRuntimeHooks hooks_;
  SearchFilesystemConfig config_;
  std::optional<SearchFilesystemConfig> committedConfig_;
  std::optional<SearchFilesystemConfig> deletedConfig_;
  FilesystemRuntimeState state_;
  std::optional<FilesystemRuntimeState> retainedState_;
  std::stop_source maintenanceStop_;
  qulonglong desiredRevision_ = 0;
  qulonglong committedRevision_ = 0;
  qulonglong maintenanceEpoch_ = 0;
  qulonglong identityEpoch_ = 0;
  bool configurationAvailable_ = false;
  bool databasePathSet_ = false;
  bool stopping_ = false;
};

} // namespace HyprShelld::Searchd
