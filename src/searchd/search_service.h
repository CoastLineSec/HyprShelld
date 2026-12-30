#pragma once

#include "config/launcher_favorites.h"
#include "config/search_settings.h"
#include "filesystem_index_runtime.h"
#include "launcher_core.h"
#include "search1_dbus_types.h"
#include "search_settings_opener.h"
#include "search_uri_opener.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtTypes>

#include <filesystem>
#include <functional>
#include <memory>
#include <stop_token>

namespace HyprShelld::Searchd {

inline constexpr uint maximumLauncherPageSize = 64;
inline constexpr uint maximumLauncherPageOffset = 65535;
inline constexpr qsizetype maximumLauncherFavoriteDesktopIds =
    LauncherFavorites::maximumDesktopIds;
inline constexpr qsizetype maximumLauncherRequestIdCodeUnits = 128;
inline constexpr qsizetype maximumLauncherQueryCodeUnits = 256;
inline constexpr uint maximumFilesystemPageSize = 64;
inline constexpr qsizetype maximumFilesystemRequestIdCodeUnits = 128;

// Internal construction limits are injectable so capability expiry and hard
// bounds can be exercised without weakening or delaying production tests.
struct SearchServiceRuntimeLimits final {
  qint64 filesystemCapabilityLifetimeMilliseconds = 60000;
  qint64 settingsCapabilityLifetimeMilliseconds = 60000;

  // Empty in production. Focused private-bus tests use this worker-side hook
  // to hold one provider without weakening the service's independent queue
  // bounds or relying on scheduler timing.
  std::function<void(const QString &provider, std::stop_token cancellation)>
      queryWorkerHook;
  std::function<void(std::stop_token cancellation)> filesystemRebuildHook;
};

class SearchService final : public QObject, protected QDBusContext {
  Q_OBJECT

public:
  using CatalogRefreshCompletion = std::function<void(
      QString status, qulonglong generation, QString errorCode)>;
  using CatalogRefreshRequester =
      std::function<bool(CatalogRefreshCompletion completion)>;

  SearchService(LauncherCore &core, QDBusConnection connection,
                QStringList favoriteDesktopIds = {}, QObject *parent = nullptr);
  SearchService(LauncherCore &core, QDBusConnection connection,
                QStringList favoriteDesktopIds,
                SearchServiceRuntimeLimits runtimeLimits,
                QObject *parent = nullptr);
  ~SearchService() override;

  SearchService(const SearchService &) = delete;
  SearchService &operator=(const SearchService &) = delete;

  [[nodiscard]] QString catalogStatus() const;
  [[nodiscard]] qulonglong catalogGeneration() const;
  [[nodiscard]] QString catalogError() const;

  // Replaces the complete ordered configuration projection. Missing catalog
  // identities are valid and remain retained for Settings to repair. Invalid
  // or duplicate identities leave the current projection unchanged.
  [[nodiscard]] bool
  replaceFavoriteDesktopIds(const QStringList &favoriteDesktopIds);

  [[nodiscard]] bool
  setFilesystemDatabasePath(std::filesystem::path databasePath);
  void cleanupInterruptedFilesystemBuilds();
  void setUriOpener(SearchUriOpener *opener);
  void setSettingsOpener(SearchSettingsOpener *opener);

  [[nodiscard]] bool
  applySearchConfiguration(const SearchExperienceConfig &experience,
                           const SearchFilesystemConfig &filesystem,
                           qulonglong revision);
  void clearSearchConfiguration();

  // Accepts only coherent closed states. Ready/degraded must identify the
  // exact immutable snapshot currently owned by LauncherCore.
  [[nodiscard]] bool applyCatalogState(const QString &status,
                                       qulonglong generation,
                                       const QString &errorCode);

  void setCatalogRefreshRequester(CatalogRefreshRequester requester);

public slots:
  QString GetApplicationCatalogState(qulonglong &generation,
                                     QString &errorCode) const;

  QString RefreshApplicationCatalog(qulonglong &generation, QString &errorCode);

  HyprShelld::Search1::ApplicationRows
  ListApplications(qulonglong expectedGeneration, const QString &category,
                   uint offset, uint limit, qulonglong &generation,
                   uint &nextOffset, bool &hasMore) const;

  HyprShelld::Search1::ApplicationQueryRows
  QueryApplications(const QString &requestId, qulonglong expectedGeneration,
                    const QString &query, const QString &category, uint limit,
                    qulonglong &generation);

  void CancelQuery(const QString &requestId);

  HyprShelld::Search1::ApplicationActionRows
  ListApplicationActions(qulonglong expectedGeneration,
                         const QString &desktopId,
                         qulonglong &generation) const;

  QString ActivateApplication(qulonglong expectedGeneration,
                              const QString &desktopId, const QString &actionId,
                              const QString &activationToken);

  QString GetFilesystemIndexState(
      qulonglong &configRevision, qulonglong &generation,
      qulonglong &indexedFiles, qulonglong &indexedFolders,
      qulonglong &indexedContentFiles, qulonglong &indexedMetadataFiles,
      qulonglong &indexSizeBytes, qlonglong &lastSuccessMilliseconds,
      HyprShelld::Search1::FilesystemSkippedCounts &skippedCounts,
      HyprShelld::Search1::FilesystemRootHealthRows &rootHealth,
      QString &errorCode) const;

  QString RescanFilesystemIndex();
  QString RebuildFilesystemIndex();
  QString DeleteFilesystemIndex();

  HyprShelld::Search1::FilesystemResultRows
  QueryFilesystem(const QString &requestId, qulonglong expectedGeneration,
                  const QString &kind, const QString &query, uint limit,
                  qulonglong &generation, QString &queryStatus);

  HyprShelld::Search1::FilesystemActionRows
  ListFilesystemActions(const QString &requestId, const QString &resultId,
                        qulonglong expectedGeneration) const;

  QString ActivateFilesystemResult(const QString &requestId,
                                   const QString &resultId,
                                   qulonglong expectedGeneration,
                                   const QString &actionId);

  HyprShelld::Search1::SettingsResultRows
  QuerySettings(const QString &requestId, const QString &query, uint limit);

  QString ActivateSettingsResult(const QString &requestId,
                                 const QString &resultId);

  QString GetWebSearchState(bool &enabled, QString &engine,
                            qulonglong &configRevision) const;
  QString ActivateWebSearch(const QString &engine, const QString &query);

signals:
  void ApplicationCatalogChanged(const QString &status, qulonglong generation,
                                 const QString &errorCode);
  void FilesystemIndexChanged(
      const QString &status, qulonglong configRevision, qulonglong generation,
      qulonglong indexedFiles, qulonglong indexedFolders,
      qulonglong indexedContentFiles, qulonglong indexedMetadataFiles,
      qulonglong indexSizeBytes, qlonglong lastSuccessMilliseconds,
      const HyprShelld::Search1::FilesystemSkippedCounts &skippedCounts,
      const HyprShelld::Search1::FilesystemRootHealthRows &rootHealth,
      const QString &errorCode);
  void WebSearchChanged(const QString &status, bool enabled,
                        const QString &engine, qulonglong configRevision);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  std::unique_ptr<FilesystemIndexRuntime> filesystemRuntime_;
  LauncherCore &core_;
  QDBusConnection connection_;
  QStringList favoriteDesktopIds_;
  QString catalogStatus_ = QStringLiteral("initializing");
  // Search1 exposes a revision of the complete visible application projection.
  // The source catalog revision remains private and is used only for core
  // calls.
  qulonglong catalogGeneration_ = 0;
  qulonglong sourceCatalogGeneration_ = 0;
  qulonglong lastProjectionGeneration_ = 0;
  bool projectionUsable_ = false;
  QString catalogError_ = QStringLiteral("none");
  SearchExperienceConfig searchExperience_;
  SearchFilesystemConfig searchFilesystem_;
  qulonglong searchConfigRevision_ = 0;
  // Direct service fixtures retain the reset defaults. The production entry
  // point explicitly clears this before exporting Search1 and then lets the
  // exact-owner Config1 observer establish authority.
  bool searchConfigurationAvailable_ = true;
  SearchUriOpener *uriOpener_ = nullptr;
  SearchSettingsOpener *settingsOpener_ = nullptr;

  [[nodiscard]] bool
  projectionStillCurrent(qulonglong generation,
                         qulonglong sourceCatalogGeneration,
                         const QStringList &favoriteDesktopIds) const;
  void publishFilesystemState();
  void reportError(const QString &name, const QString &message) const;
};

} // namespace HyprShelld::Searchd
