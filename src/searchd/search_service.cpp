#include "search_service.h"

#include "filesystem_result_resolver.h"
#include "settings_route_catalog.h"
#include "web_search_provider.h"

#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QFile>
#include <QMetaObject>
#include <QQueue>
#include <QRegularExpression>
#include <QThreadPool>
#include <QUuid>
#include <QVariant>

#include <algorithm>
#include <atomic>
#include <limits>
#include <map>
#include <optional>
#include <utility>

namespace HyprShelld::Searchd {
namespace {

const QString invalidArgumentError =
    QStringLiteral("org.hyprshelld.Search1.Error.InvalidRequest");
const QString catalogUnavailableError =
    QStringLiteral("org.hyprshelld.Search1.Error.CatalogUnavailable");
const QString staleCatalogError =
    QStringLiteral("org.hyprshelld.Search1.Error.StaleCatalog");
const QString entryUnavailableError =
    QStringLiteral("org.hyprshelld.Search1.Error.EntryUnavailable");
const QString requestConflictError =
    QStringLiteral("org.hyprshelld.Search1.Error.RequestAlreadyActive");
const QString tooManyRequestsError =
    QStringLiteral("org.hyprshelld.Search1.Error.TooManyRequests");
const QString requestCanceledError =
    QStringLiteral("org.hyprshelld.Search1.Error.RequestCanceled");
const QString filesystemUnavailableError =
    QStringLiteral("org.hyprshelld.Search1.Error.FilesystemUnavailable");
const QString staleFilesystemError =
    QStringLiteral("org.hyprshelld.Search1.Error.StaleFilesystemIndex");
const QString resultUnavailableError =
    QStringLiteral("org.hyprshelld.Search1.Error.ResultUnavailable");
const QString settingsUnavailableError =
    QStringLiteral("org.hyprshelld.Search1.Error.SettingsUnavailable");
constexpr qsizetype maximumWireNameCodeUnits = 512;
constexpr qsizetype maximumWireCommentCodeUnits = 2048;
constexpr qsizetype maximumWireIconCodeUnits = 512;
constexpr qsizetype maximumPendingQueriesPerProvider = 8;
constexpr qsizetype maximumPendingQueriesPerCaller = 4;
constexpr qsizetype maximumPendingActivations = 8;
constexpr qsizetype maximumWireActions = 64;
constexpr qsizetype maximumFilesystemWireNameCodeUnits = 512;
constexpr qsizetype maximumFilesystemWireParentCodeUnits = 8192;
constexpr qsizetype maximumFilesystemWireLocationCodeUnits = 8192;
constexpr qsizetype maximumFilesystemCapabilities = 256;
constexpr qsizetype maximumFilesystemCapabilitiesPerCaller = 128;
constexpr qint64 maximumFilesystemCapabilityLifetimeMilliseconds = 60000;
constexpr qsizetype maximumSettingsCapabilities = 256;
constexpr qsizetype maximumSettingsCapabilitiesPerCaller = 128;
constexpr qsizetype maximumSettingsResultIdCodeUnits = 128;
constexpr qint64 maximumSettingsCapabilityLifetimeMilliseconds = 60000;

[[nodiscard]] bool boundedDisplayText(const QStringView value,
                                      const qsizetype maximumCodeUnits,
                                      const bool allowEmpty) {
  if ((!allowEmpty && value.isEmpty()) || value.size() > maximumCodeUnits) {
    return false;
  }
  for (qsizetype index = 0; index < value.size(); ++index) {
    char32_t scalar = value.at(index).unicode();
    if (value.at(index).isHighSurrogate()) {
      if (index + 1 >= value.size() || !value.at(index + 1).isLowSurrogate()) {
        return false;
      }
      const auto highSurrogate = value.at(index);
      ++index;
      scalar = QChar::surrogateToUcs4(highSurrogate, value.at(index));
    } else if (value.at(index).isLowSurrogate()) {
      return false;
    }
    const auto category = QChar::category(scalar);
    if (category == QChar::Other_Control || category == QChar::Other_Format ||
        category == QChar::Separator_Line ||
        category == QChar::Separator_Paragraph) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] QString optionalDisplayText(const QString &value,
                                          const qsizetype maximumCodeUnits) {
  return boundedDisplayText(value, maximumCodeUnits, true) ? value : QString();
}

[[nodiscard]] QString safeThemedIconName(const QString &value) {
  if (!boundedDisplayText(value, maximumWireIconCodeUnits, true) ||
      value.contains(QLatin1Char('/')) || value.contains(QLatin1Char('\\')) ||
      value.contains(QLatin1Char(':'))) {
    return {};
  }
  return value;
}

[[nodiscard]] bool validRequestId(const QString &requestId) {
  static const QRegularExpression pattern(
      QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._:-]{0,127}$"));
  return requestId.size() <= maximumLauncherRequestIdCodeUnits &&
         pattern.match(requestId).hasMatch();
}

[[nodiscard]] std::optional<ApplicationCategory>
parseCategory(const QStringView value) {
  if (value == u"all")
    return ApplicationCategory::All;
  if (value == u"favorites")
    return ApplicationCategory::Favorites;
  if (value == u"development")
    return ApplicationCategory::Development;
  if (value == u"internet")
    return ApplicationCategory::Internet;
  if (value == u"office")
    return ApplicationCategory::Office;
  if (value == u"graphics")
    return ApplicationCategory::Graphics;
  if (value == u"audio-video")
    return ApplicationCategory::AudioVideo;
  if (value == u"games")
    return ApplicationCategory::Games;
  if (value == u"system")
    return ApplicationCategory::System;
  if (value == u"utilities")
    return ApplicationCategory::Utilities;
  if (value == u"other")
    return ApplicationCategory::Other;
  return std::nullopt;
}

[[nodiscard]] QString matchClassName(const ApplicationMatchClass value) {
  switch (value) {
  case ApplicationMatchClass::ExactName:
    return QStringLiteral("exact-name");
  case ApplicationMatchClass::NamePrefix:
    return QStringLiteral("name-prefix");
  case ApplicationMatchClass::NameWordPrefix:
    return QStringLiteral("name-word-prefix");
  case ApplicationMatchClass::NameSubstring:
    return QStringLiteral("name-substring");
  case ApplicationMatchClass::GenericOrKeywordPrefix:
    return QStringLiteral("generic-or-keyword-prefix");
  case ApplicationMatchClass::GenericOrKeywordSubstring:
    return QStringLiteral("generic-or-keyword-substring");
  case ApplicationMatchClass::OrderedSubsequence:
    return QStringLiteral("ordered-subsequence");
  }
  return {};
}

[[nodiscard]] QString matchFieldName(const ApplicationMatchField value) {
  switch (value) {
  case ApplicationMatchField::Name:
    return QStringLiteral("name");
  case ApplicationMatchField::GenericName:
    return QStringLiteral("generic-name");
  case ApplicationMatchField::Keyword:
    return QStringLiteral("keyword");
  }
  return {};
}

[[nodiscard]] bool wireActionAvailable(const ApplicationAction &action) {
  return boundedDisplayText(action.id(), maximumActionIdCodeUnits, false) &&
         boundedDisplayText(action.name(), maximumWireNameCodeUnits, false);
}

[[nodiscard]] std::optional<HyprShelld::Search1::ApplicationRow>
applicationRow(const ApplicationRecord &application) {
  if (!boundedDisplayText(application.desktopId(), maximumDesktopIdCodeUnits,
                          false) ||
      !boundedDisplayText(application.name(), maximumWireNameCodeUnits,
                          false)) {
    return std::nullopt;
  }
  const auto hasActions =
      std::ranges::any_of(application.actions(), wireActionAvailable);
  return HyprShelld::Search1::ApplicationRow{
      .desktopId = application.desktopId(),
      .name = application.name(),
      .genericName = optionalDisplayText(application.genericName(),
                                         maximumWireNameCodeUnits),
      .comment = optionalDisplayText(application.comment(),
                                     maximumWireCommentCodeUnits),
      .iconName = safeThemedIconName(application.iconName()),
      .hasActions = hasActions,
  };
}

[[nodiscard]] std::optional<HyprShelld::Search1::ApplicationQueryRow>
queryRow(const RankedApplication &ranked) {
  const auto projected = applicationRow(ranked.application());
  if (!projected)
    return std::nullopt;
  return HyprShelld::Search1::ApplicationQueryRow{
      .desktopId = projected->desktopId,
      .name = projected->name,
      .genericName = projected->genericName,
      .comment = projected->comment,
      .iconName = projected->iconName,
      .hasActions = projected->hasActions,
      .matchClass = matchClassName(ranked.matchClass()),
      .matchField = matchFieldName(ranked.matchField()),
  };
}

[[nodiscard]] QString
activationStatusName(const ApplicationActivationStatus status) {
  switch (status) {
  case ApplicationActivationStatus::Accepted:
    return QStringLiteral("accepted");
  case ApplicationActivationStatus::CatalogUnavailable:
    return QStringLiteral("catalog-unavailable");
  case ApplicationActivationStatus::StaleCatalog:
    return QStringLiteral("stale-catalog");
  case ApplicationActivationStatus::EntryUnavailable:
    return QStringLiteral("entry-unavailable");
  case ApplicationActivationStatus::ActionUnavailable:
    return QStringLiteral("action-unavailable");
  case ApplicationActivationStatus::TerminalUnavailable:
    return QStringLiteral("terminal-unavailable");
  case ApplicationActivationStatus::ActivationContextUnavailable:
    return QStringLiteral("activation-context-unavailable");
  case ApplicationActivationStatus::LaunchRejected:
    return QStringLiteral("launch-rejected");
  }
  return QStringLiteral("launch-rejected");
}

[[nodiscard]] QString requestKey(const QString &caller, const QString &provider,
                                 const QString &requestId) {
  return caller + QChar(0x001f) + provider + QChar(0x001f) + requestId;
}

[[nodiscard]] std::optional<FilesystemEntryKind>
parseFilesystemKind(const QStringView kind) {
  if (kind == u"file")
    return FilesystemEntryKind::File;
  if (kind == u"folder")
    return FilesystemEntryKind::Folder;
  return std::nullopt;
}

[[nodiscard]] QString filesystemKindName(const FilesystemEntryKind kind) {
  return kind == FilesystemEntryKind::File ? QStringLiteral("file")
                                           : QStringLiteral("folder");
}

[[nodiscard]] std::filesystem::path nativePath(const QString &path) {
  const auto bytes = QFile::encodeName(path);
  return std::filesystem::path(bytes.constData());
}

[[nodiscard]] DocumentInputSizeLimit
extractionInputSize(const SearchFilesystemInputSizeMiB size) {
  switch (size) {
  case SearchFilesystemInputSizeMiB::MiB1:
    return DocumentInputSizeLimit::MiB1;
  case SearchFilesystemInputSizeMiB::MiB5:
    return DocumentInputSizeLimit::MiB5;
  case SearchFilesystemInputSizeMiB::MiB10:
    return DocumentInputSizeLimit::MiB10;
  case SearchFilesystemInputSizeMiB::MiB25:
    return DocumentInputSizeLimit::MiB25;
  }
  return static_cast<DocumentInputSizeLimit>(0);
}

[[nodiscard]] FilesystemIndexPolicy
filesystemPolicy(const SearchFilesystemConfig &config) {
  FilesystemIndexPolicy policy{
      .enabled = config.enabled,
      .roots = {},
      .includeHidden = config.includeHidden,
      .followSymlinks = config.followSymlinks,
      .includeNestedMounts = config.includeNestedMounts,
      .allowRemoteFilesystems = config.allowRemoteFilesystems,
      .extraction =
          {
              .includeTextAndMarkupContents =
                  config.searchTextAndMarkupContents,
              .includeSourceCodeContents = config.searchSourceCodeContents,
              .includeDocumentContents = config.searchDocumentContents,
              .includeDocumentMetadata = config.searchDocumentProperties,
              .maximumInputSize =
                  extractionInputSize(config.maximumExtractedInputSize),
          },
      .mediaMetadata =
          {
              .includeDescriptiveMetadata = config.searchMediaMetadata,
              .includeEmbeddedLocation = config.searchEmbeddedGpsLocation,
              .maximumInputSize =
                  extractionInputSize(config.maximumExtractedInputSize),
          },
      .includeUserExtendedAttributes = config.searchUserExtendedAttributes,
      .showMatchedExcerpts = config.showMatchedExcerpts,
  };
  policy.roots.reserve(static_cast<std::size_t>(config.roots.size()));
  for (const auto &root : config.roots) {
    FilesystemIndexRoot projected{.path = nativePath(root.path)};
    projected.excludedRelativePathPrefixes.reserve(
        static_cast<std::size_t>(root.excludedRelativePathPrefixes.size()));
    for (const auto &exclusion : root.excludedRelativePathPrefixes)
      projected.excludedRelativePathPrefixes.push_back(exclusion);
    policy.roots.push_back(std::move(projected));
  }
  return policy;
}

[[nodiscard]] HyprShelld::Search1::FilesystemSkippedCounts
wireSkippedCounts(const FilesystemIndexSkippedCounts &counts) {
  using Row = HyprShelld::Search1::FilesystemSkippedCount;
  return {
      Row{QStringLiteral("invalid-roots"), counts.invalidRoots},
      Row{QStringLiteral("duplicate-roots"), counts.duplicateRoots},
      Row{QStringLiteral("unsupported-filesystem-roots"),
          counts.unsupportedFilesystemRoots},
      Row{QStringLiteral("hidden-entries"), counts.hiddenEntries},
      Row{QStringLiteral("symbolic-links"), counts.symbolicLinks},
      Row{QStringLiteral("rejected-symlink-targets"),
          counts.rejectedSymlinkTargets},
      Row{QStringLiteral("mount-boundaries"), counts.mountBoundaries},
      Row{QStringLiteral("unsupported-filesystem-entries"),
          counts.unsupportedFilesystemEntries},
      Row{QStringLiteral("special-entries"), counts.specialEntries},
      Row{QStringLiteral("invalid-names"), counts.invalidNames},
      Row{QStringLiteral("invalid-attributes"), counts.invalidAttributes},
      Row{QStringLiteral("excluded-entries"), counts.excludedEntries},
      Row{QStringLiteral("over-depth-limit"), counts.overDepthLimit},
      Row{QStringLiteral("over-path-limit"), counts.overPathLimit},
      Row{QStringLiteral("access-failures"), counts.accessFailures},
      Row{QStringLiteral("loops"), counts.loops},
      Row{QStringLiteral("duplicate-directory-targets"),
          counts.duplicateDirectoryTargets},
      Row{QStringLiteral("entry-limit"), counts.entryLimit},
      Row{QStringLiteral("extraction-unsupported-types"),
          counts.extractionUnsupportedTypes},
      Row{QStringLiteral("extraction-source-disabled"),
          counts.extractionSourceDisabled},
      Row{QStringLiteral("extraction-size-limit-exceeded"),
          counts.extractionSizeLimitExceeded},
      Row{QStringLiteral("extraction-encrypted-documents"),
          counts.extractionEncryptedDocuments},
      Row{QStringLiteral("extraction-changed-files"),
          counts.extractionChangedFiles},
      Row{QStringLiteral("extraction-resource-limits"),
          counts.extractionResourceLimits},
      Row{QStringLiteral("extraction-failures"), counts.extractionFailures},
      Row{QStringLiteral("extraction-time-budget-exceeded"),
          counts.extractionTimeBudgetExceeded},
      Row{QStringLiteral("media-unsupported-types"),
          counts.mediaUnsupportedTypes},
      Row{QStringLiteral("media-size-limit-exceeded"),
          counts.mediaSizeLimitExceeded},
      Row{QStringLiteral("media-time-budget-exceeded"),
          counts.mediaTimeBudgetExceeded},
      Row{QStringLiteral("media-resource-limits"), counts.mediaResourceLimits},
      Row{QStringLiteral("media-failures"), counts.mediaFailures},
      Row{QStringLiteral("xattr-unsupported-filesystems"),
          counts.xattrUnsupportedFilesystems},
      Row{QStringLiteral("xattr-access-failures"), counts.xattrAccessFailures},
      Row{QStringLiteral("xattr-invalid-text-values"),
          counts.xattrInvalidTextValues},
      Row{QStringLiteral("xattr-resource-limits"), counts.xattrResourceLimits},
      Row{QStringLiteral("xattr-time-budget-exceeded"),
          counts.xattrTimeBudgetExceeded},
      Row{QStringLiteral("xattr-failures"), counts.xattrFailures},
  };
}

[[nodiscard]] HyprShelld::Search1::FilesystemRootHealthRows
wireRootHealth(const QVector<FilesystemRuntimeRootHealth> &roots) {
  HyprShelld::Search1::FilesystemRootHealthRows projected;
  projected.reserve(roots.size());
  for (const auto &root : roots) {
    Q_ASSERT(root.configuredRootIndex >= 0);
    Q_ASSERT(root.configuredRootIndex < maximumFilesystemRoots);
    projected.append({
        .configuredRootIndex = static_cast<uint>(root.configuredRootIndex),
        .status = root.status,
        .indexedFiles = root.indexedFiles,
        .indexedFolders = root.indexedFolders,
        .watchedDirectories = root.watchedDirectories,
    });
  }
  return projected;
}

struct PreparedFilesystemRow final {
  FilesystemIndexEntry entry;
  QString displayLocation;
};

[[nodiscard]] QVector<PreparedFilesystemRow>
prepareFilesystemRows(const SearchFilesystemConfig &config,
                      const QVector<FilesystemIndexEntry> &entries) {
  std::map<QString, QString> rootPaths;
  for (const auto &root : config.roots) {
    const auto identity = FilesystemNameIndex::identifyRoot(
        nativePath(root.path), config.allowRemoteFilesystems);
    if (identity.status == FilesystemRootIdentityStatus::Ready)
      rootPaths.try_emplace(identity.rootIdentity, root.path);
  }

  QVector<PreparedFilesystemRow> rows;
  rows.reserve(entries.size());
  for (const auto &entry : entries) {
    const auto root = rootPaths.find(entry.rootIdentity);
    if (root == rootPaths.end() ||
        !boundedDisplayText(entry.basename, maximumFilesystemWireNameCodeUnits,
                            false) ||
        !boundedDisplayText(entry.relativeParent,
                            maximumFilesystemWireParentCodeUnits, true) ||
        filesystemMatchFieldName(entry.matchField).isEmpty() ||
        !boundedDisplayText(entry.excerpt, maximumFilesystemExcerptCodeUnits,
                            true) ||
        (!config.showMatchedExcerpts && !entry.excerpt.isEmpty())) {
      continue;
    }
    auto displayLocation = root->second;
    if (!entry.relativeParent.isEmpty()) {
      if (!displayLocation.endsWith(QLatin1Char('/')))
        displayLocation += QLatin1Char('/');
      displayLocation += entry.relativeParent;
    }
    if (!boundedDisplayText(displayLocation,
                            maximumFilesystemWireLocationCodeUnits, false)) {
      continue;
    }
    rows.append(
        {.entry = entry, .displayLocation = std::move(displayLocation)});
  }
  return rows;
}

[[nodiscard]] QString
queryStatusName(const FilesystemRuntimeState &state,
                const FilesystemIndexQueryReport &report) {
  const auto truncated =
      report.substringCandidatesTruncated || report.subsequenceScanTruncated ||
      report.extractedCandidatesTruncated || report.browseResultsTruncated;
  const auto partial = state.status == QStringLiteral("partial");
  if (partial && truncated)
    return QStringLiteral("partial-truncated");
  if (partial)
    return QStringLiteral("partial");
  return truncated ? QStringLiteral("truncated") : QStringLiteral("complete");
}

[[nodiscard]] QString uriOpenStatusName(const SearchUriOpenStatus status) {
  switch (status) {
  case SearchUriOpenStatus::Accepted:
    return QStringLiteral("accepted");
  case SearchUriOpenStatus::HandlerUnavailable:
    return QStringLiteral("handler-unavailable");
  case SearchUriOpenStatus::Rejected:
    return QStringLiteral("rejected");
  }
  return QStringLiteral("rejected");
}

[[nodiscard]] QString
settingsMatchClassName(const SettingsRouteMatchClass matchClass) {
  switch (matchClass) {
  case SettingsRouteMatchClass::ExactTitle:
    return QStringLiteral("exact-title");
  case SettingsRouteMatchClass::TitlePrefix:
    return QStringLiteral("title-prefix");
  case SettingsRouteMatchClass::TitleWordPrefix:
    return QStringLiteral("title-word-prefix");
  case SettingsRouteMatchClass::TitleSubstring:
    return QStringLiteral("title-substring");
  case SettingsRouteMatchClass::KeywordExact:
    return QStringLiteral("keyword-exact");
  case SettingsRouteMatchClass::KeywordPrefix:
    return QStringLiteral("keyword-prefix");
  case SettingsRouteMatchClass::KeywordSubstring:
    return QStringLiteral("keyword-substring");
  case SettingsRouteMatchClass::SubtitleWordPrefix:
    return QStringLiteral("subtitle-word-prefix");
  case SettingsRouteMatchClass::SubtitleSubstring:
    return QStringLiteral("subtitle-substring");
  case SettingsRouteMatchClass::RouteIdPrefix:
    return QStringLiteral("route-id-prefix");
  case SettingsRouteMatchClass::RouteIdSubstring:
    return QStringLiteral("route-id-substring");
  case SettingsRouteMatchClass::OrderedSubsequence:
    return QStringLiteral("ordered-subsequence");
  case SettingsRouteMatchClass::Browse:
    return QStringLiteral("browse");
  }
  return {};
}

[[nodiscard]] QString
settingsMatchFieldName(const SettingsRouteMatchField matchField) {
  switch (matchField) {
  case SettingsRouteMatchField::Title:
    return QStringLiteral("title");
  case SettingsRouteMatchField::Keyword:
    return QStringLiteral("keyword");
  case SettingsRouteMatchField::Subtitle:
    return QStringLiteral("subtitle");
  case SettingsRouteMatchField::RouteId:
    return QStringLiteral("route-id");
  case SettingsRouteMatchField::None:
    return QStringLiteral("none");
  }
  return {};
}

[[nodiscard]] QString
settingsOpenStatusName(const SearchSettingsOpenStatus status) {
  switch (status) {
  case SearchSettingsOpenStatus::Accepted:
    return QStringLiteral("accepted");
  case SearchSettingsOpenStatus::HandlerUnavailable:
    return QStringLiteral("handler-unavailable");
  case SearchSettingsOpenStatus::Rejected:
    return QStringLiteral("rejected");
  }
  return QStringLiteral("rejected");
}

[[nodiscard]] QString
resolveStatusName(const FilesystemResultResolveStatus status) {
  switch (status) {
  case FilesystemResultResolveStatus::Ready:
    return QStringLiteral("accepted");
  case FilesystemResultResolveStatus::InvalidEntry:
  case FilesystemResultResolveStatus::EntryUnavailable:
  case FilesystemResultResolveStatus::KindMismatch:
    return QStringLiteral("entry-unavailable");
  case FilesystemResultResolveStatus::RootUnavailable:
    return QStringLiteral("root-unavailable");
  case FilesystemResultResolveStatus::PolicyRejected:
    return QStringLiteral("policy-rejected");
  case FilesystemResultResolveStatus::FilesystemCapabilityUnavailable:
    return QStringLiteral("filesystem-capability-unavailable");
  }
  return QStringLiteral("entry-unavailable");
}

} // namespace

struct SearchService::Impl final {
  enum class QueryDomain : quint8 {
    Applications,
    Filesystem,
    Settings,
  };

  struct ProviderQueryRuntime final {
    explicit ProviderQueryRuntime(const int maximumThreads) {
      workers.setMaxThreadCount(maximumThreads);
      workers.setExpiryTimeout(30000);
    }

    [[nodiscard]] bool hasCapacity(const QString &caller) const {
      return activeWork < maximumPendingQueriesPerProvider &&
             activeWorkByCaller.value(caller) < maximumPendingQueriesPerCaller;
    }

    void reserve(const QString &caller) {
      ++activeWork;
      ++activeWorkByCaller[caller];
    }

    void retire(const QString &caller) {
      Q_ASSERT(activeWork > 0);
      --activeWork;
      const auto found = activeWorkByCaller.find(caller);
      Q_ASSERT(found != activeWorkByCaller.end());
      Q_ASSERT(found.value() > 0);
      if (--found.value() == 0)
        activeWorkByCaller.erase(found);
    }

    QThreadPool workers;
    QHash<QString, qsizetype> activeWorkByCaller;
    qsizetype activeWork = 0;
  };

  struct PendingQuery final {
    QDBusMessage request;
    QString owner;
    QString requestId;
    QString provider;
    QueryDomain domain = QueryDomain::Applications;
    std::atomic_bool canceled = false;
    std::stop_source stop;
  };

  struct ProviderActivationRuntime final {
    ProviderActivationRuntime() {
      workers.setMaxThreadCount(2);
      workers.setExpiryTimeout(30000);
    }

    [[nodiscard]] bool hasCapacity() const {
      return pending < maximumPendingActivations;
    }

    void reserve() { ++pending; }
    void retire() {
      Q_ASSERT(pending > 0);
      --pending;
    }

    QThreadPool workers;
    qsizetype pending = 0;
  };

  struct FilesystemCapability final {
    QString owner;
    QString requestId;
    QString provider;
    QString resultId;
    FilesystemQueryContext context;
    FilesystemIndexEntry entry;
    QDeadlineTimer expiry;
  };

  struct SettingsCapability final {
    QString owner;
    QString requestId;
    QString resultId;
    QString routeId;
    QString anchorId;
    QDeadlineTimer expiry;
  };

  ProviderQueryRuntime applicationQueries{2};
  ProviderQueryRuntime filesystemQueries{2};
  ProviderQueryRuntime settingsQueries{1};
  ProviderActivationRuntime applicationActivations;
  ProviderActivationRuntime filesystemActivations;
  ProviderActivationRuntime settingsActivations;
  ProviderActivationRuntime webActivations;
  QHash<QString, std::shared_ptr<PendingQuery>> pendingQueries;
  std::atomic<qulonglong> projectionGeneration = 0;
  std::atomic<qulonglong> applicationConfigurationEpoch = 0;
  std::atomic<qulonglong> webConfigurationEpoch = 0;
  std::shared_ptr<std::atomic<qsizetype>> pendingRefreshes =
      std::make_shared<std::atomic<qsizetype>>(0);
  CatalogRefreshRequester refreshRequester;
  QHash<QString, FilesystemCapability> filesystemCapabilities;
  QQueue<QString> filesystemCapabilityOrder;
  QHash<QString, SettingsCapability> settingsCapabilities;
  QQueue<QString> settingsCapabilityOrder;
  qint64 filesystemCapabilityLifetimeMilliseconds =
      maximumFilesystemCapabilityLifetimeMilliseconds;
  qint64 settingsCapabilityLifetimeMilliseconds =
      maximumSettingsCapabilityLifetimeMilliseconds;
  std::function<void(const QString &, std::stop_token)> queryWorkerHook;

  explicit Impl(const SearchServiceRuntimeLimits &runtimeLimits) {
    filesystemCapabilityLifetimeMilliseconds = std::clamp<qint64>(
        runtimeLimits.filesystemCapabilityLifetimeMilliseconds, 1,
        maximumFilesystemCapabilityLifetimeMilliseconds);
    settingsCapabilityLifetimeMilliseconds =
        std::clamp<qint64>(runtimeLimits.settingsCapabilityLifetimeMilliseconds,
                           1, maximumSettingsCapabilityLifetimeMilliseconds);
    queryWorkerHook = runtimeLimits.queryWorkerHook;
  }

  [[nodiscard]] ProviderQueryRuntime &queries(const QueryDomain domain) {
    switch (domain) {
    case QueryDomain::Applications:
      return applicationQueries;
    case QueryDomain::Filesystem:
      return filesystemQueries;
    case QueryDomain::Settings:
      return settingsQueries;
    }
    Q_UNREACHABLE_RETURN(applicationQueries);
  }

  [[nodiscard]] bool hasQueryCapacity(const QueryDomain domain,
                                      const QString &caller) {
    return queries(domain).hasCapacity(caller);
  }

  void reserveQueryWork(const QueryDomain domain, const QString &caller) {
    queries(domain).reserve(caller);
  }

  void retireQueryWork(const QueryDomain domain, const QString &caller) {
    queries(domain).retire(caller);
  }

  void runQueryWorkerHook(const QString &provider,
                          const std::stop_token cancellation) const {
    if (queryWorkerHook)
      queryWorkerHook(provider, cancellation);
  }

  void purgeExpiredCapabilities() {
    while (!filesystemCapabilityOrder.isEmpty()) {
      const auto &id = filesystemCapabilityOrder.head();
      const auto found = filesystemCapabilities.constFind(id);
      if (found == filesystemCapabilities.cend()) {
        filesystemCapabilityOrder.dequeue();
        continue;
      }
      if (!found->expiry.hasExpired())
        break;
      filesystemCapabilities.remove(id);
      filesystemCapabilityOrder.dequeue();
    }
  }

  void clearCapabilities() {
    filesystemCapabilities.clear();
    filesystemCapabilityOrder.clear();
  }

  void clearCapabilitiesForRequest(const QString &owner,
                                   const QString &requestId,
                                   const QString &provider) {
    for (auto iterator = filesystemCapabilities.begin();
         iterator != filesystemCapabilities.end();) {
      if (iterator->owner == owner && iterator->requestId == requestId &&
          iterator->provider == provider)
        iterator = filesystemCapabilities.erase(iterator);
      else
        ++iterator;
    }
  }

  void enforceCapabilityBounds(const QString &owner) {
    auto callerCount = [&] {
      return std::ranges::count_if(filesystemCapabilities,
                                   [&](const FilesystemCapability &capability) {
                                     return capability.owner == owner;
                                   });
    };
    while (filesystemCapabilities.size() >= maximumFilesystemCapabilities ||
           callerCount() >= maximumFilesystemCapabilitiesPerCaller) {
      if (filesystemCapabilityOrder.isEmpty()) {
        filesystemCapabilities.clear();
        return;
      }
      filesystemCapabilities.remove(filesystemCapabilityOrder.dequeue());
    }
  }

  [[nodiscard]] QString insertCapability(const QString &owner,
                                         const QString &requestId,
                                         const QString &provider,
                                         const FilesystemQueryContext &context,
                                         const FilesystemIndexEntry &entry) {
    purgeExpiredCapabilities();
    enforceCapabilityBounds(owner);
    QString resultId;
    do {
      resultId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    } while (filesystemCapabilities.contains(resultId));
    filesystemCapabilities.insert(
        resultId,
        FilesystemCapability{
            .owner = owner,
            .requestId = requestId,
            .provider = provider,
            .resultId = resultId,
            .context = context,
            .entry = entry,
            .expiry = QDeadlineTimer(filesystemCapabilityLifetimeMilliseconds),
        });
    filesystemCapabilityOrder.enqueue(resultId);
    return resultId;
  }

  [[nodiscard]] std::optional<FilesystemCapability>
  capability(const QString &owner, const QString &requestId,
             const QString &resultId, const qulonglong generation) {
    purgeExpiredCapabilities();
    const auto found = filesystemCapabilities.constFind(resultId);
    if (found == filesystemCapabilities.cend() || found->owner != owner ||
        found->requestId != requestId ||
        found->context.generation != generation) {
      return std::nullopt;
    }
    return *found;
  }

  void purgeExpiredSettingsCapabilities() {
    while (!settingsCapabilityOrder.isEmpty()) {
      const auto &id = settingsCapabilityOrder.head();
      const auto found = settingsCapabilities.constFind(id);
      if (found == settingsCapabilities.cend()) {
        settingsCapabilityOrder.dequeue();
        continue;
      }
      if (!found->expiry.hasExpired())
        break;
      settingsCapabilities.remove(id);
      settingsCapabilityOrder.dequeue();
    }
  }

  void clearSettingsCapabilitiesForRequest(const QString &owner,
                                           const QString &requestId) {
    for (auto iterator = settingsCapabilities.begin();
         iterator != settingsCapabilities.end();) {
      if (iterator->owner == owner && iterator->requestId == requestId)
        iterator = settingsCapabilities.erase(iterator);
      else
        ++iterator;
    }
  }

  void enforceSettingsCapabilityBounds(const QString &owner) {
    auto callerCount = [&] {
      return std::ranges::count_if(settingsCapabilities,
                                   [&](const SettingsCapability &capability) {
                                     return capability.owner == owner;
                                   });
    };
    while (settingsCapabilities.size() >= maximumSettingsCapabilities ||
           callerCount() >= maximumSettingsCapabilitiesPerCaller) {
      if (settingsCapabilityOrder.isEmpty()) {
        settingsCapabilities.clear();
        return;
      }
      settingsCapabilities.remove(settingsCapabilityOrder.dequeue());
    }
  }

  [[nodiscard]] QString
  insertSettingsCapability(const QString &owner, const QString &requestId,
                           const SettingsRouteEntry &route) {
    purgeExpiredSettingsCapabilities();
    enforceSettingsCapabilityBounds(owner);
    QString resultId;
    do {
      resultId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    } while (settingsCapabilities.contains(resultId));
    settingsCapabilities.insert(
        resultId,
        SettingsCapability{
            .owner = owner,
            .requestId = requestId,
            .resultId = resultId,
            .routeId = route.routeId,
            .anchorId = route.anchorId,
            .expiry = QDeadlineTimer(settingsCapabilityLifetimeMilliseconds),
        });
    settingsCapabilityOrder.enqueue(resultId);
    return resultId;
  }

  [[nodiscard]] std::optional<SettingsCapability>
  settingsCapability(const QString &owner, const QString &requestId,
                     const QString &resultId) {
    purgeExpiredSettingsCapabilities();
    const auto found = settingsCapabilities.constFind(resultId);
    if (found == settingsCapabilities.cend() || found->owner != owner ||
        found->requestId != requestId) {
      return std::nullopt;
    }
    return *found;
  }
};

SearchService::SearchService(LauncherCore &core, QDBusConnection connection,
                             QStringList favoriteDesktopIds, QObject *parent)
    : SearchService(core, std::move(connection), std::move(favoriteDesktopIds),
                    SearchServiceRuntimeLimits{}, parent) {}

SearchService::SearchService(LauncherCore &core, QDBusConnection connection,
                             QStringList favoriteDesktopIds,
                             const SearchServiceRuntimeLimits runtimeLimits,
                             QObject *parent)
    : QObject(parent), impl_(std::make_unique<Impl>(runtimeLimits)),
      filesystemRuntime_(
          std::make_unique<FilesystemIndexRuntime>(FilesystemIndexRuntimeHooks{
              .beforeRebuild = runtimeLimits.filesystemRebuildHook,
          })),
      core_(core), connection_(std::move(connection)) {
  qDBusRegisterMetaType<HyprShelld::Search1::ApplicationRow>();
  qDBusRegisterMetaType<HyprShelld::Search1::ApplicationRows>();
  qDBusRegisterMetaType<HyprShelld::Search1::ApplicationQueryRow>();
  qDBusRegisterMetaType<HyprShelld::Search1::ApplicationQueryRows>();
  qDBusRegisterMetaType<HyprShelld::Search1::ApplicationActionRow>();
  qDBusRegisterMetaType<HyprShelld::Search1::ApplicationActionRows>();
  qDBusRegisterMetaType<HyprShelld::Search1::FilesystemSkippedCount>();
  qDBusRegisterMetaType<HyprShelld::Search1::FilesystemSkippedCounts>();
  qDBusRegisterMetaType<HyprShelld::Search1::FilesystemRootHealthRow>();
  qDBusRegisterMetaType<HyprShelld::Search1::FilesystemRootHealthRows>();
  qDBusRegisterMetaType<HyprShelld::Search1::FilesystemResultRow>();
  qDBusRegisterMetaType<HyprShelld::Search1::FilesystemResultRows>();
  qDBusRegisterMetaType<HyprShelld::Search1::FilesystemActionRow>();
  qDBusRegisterMetaType<HyprShelld::Search1::FilesystemActionRows>();
  qDBusRegisterMetaType<HyprShelld::Search1::SettingsResultRow>();
  qDBusRegisterMetaType<HyprShelld::Search1::SettingsResultRows>();

  connect(filesystemRuntime_.get(), &FilesystemIndexRuntime::stateChanged, this,
          &SearchService::publishFilesystemState);
  connect(filesystemRuntime_.get(),
          &FilesystemIndexRuntime::indexIdentityChanged, this,
          [this] { impl_->clearCapabilities(); });

  if (LauncherFavorites::isValid(favoriteDesktopIds)) {
    favoriteDesktopIds_ = std::move(favoriteDesktopIds);
  }

  if (const auto snapshot = core_.catalogSnapshot();
      snapshot && snapshot->generation() != 0) {
    catalogStatus_ = QStringLiteral("ready");
    catalogGeneration_ = snapshot->generation();
    sourceCatalogGeneration_ = snapshot->generation();
    lastProjectionGeneration_ = catalogGeneration_;
    projectionUsable_ = true;
  }
  impl_->projectionGeneration.store(catalogGeneration_,
                                    std::memory_order_release);
}

SearchService::~SearchService() {
  for (const auto &pending : std::as_const(impl_->pendingQueries)) {
    pending->canceled.store(true, std::memory_order_release);
    pending->stop.request_stop();
  }
  impl_->applicationQueries.workers.clear();
  impl_->filesystemQueries.workers.clear();
  impl_->settingsQueries.workers.clear();
  impl_->applicationActivations.workers.clear();
  impl_->filesystemActivations.workers.clear();
  impl_->settingsActivations.workers.clear();
  impl_->webActivations.workers.clear();
  impl_->applicationQueries.workers.waitForDone();
  impl_->filesystemQueries.workers.waitForDone();
  impl_->settingsQueries.workers.waitForDone();
  impl_->applicationActivations.workers.waitForDone();
  impl_->filesystemActivations.workers.waitForDone();
  impl_->settingsActivations.workers.waitForDone();
  impl_->webActivations.workers.waitForDone();
}

QString SearchService::catalogStatus() const { return catalogStatus_; }

qulonglong SearchService::catalogGeneration() const {
  return catalogGeneration_;
}

QString SearchService::catalogError() const { return catalogError_; }

bool SearchService::replaceFavoriteDesktopIds(
    const QStringList &favoriteDesktopIds) {
  if (!LauncherFavorites::isValid(favoriteDesktopIds))
    return false;
  if (favoriteDesktopIds_ == favoriteDesktopIds)
    return true;

  if (!projectionUsable_ || catalogGeneration_ == 0) {
    favoriteDesktopIds_ = favoriteDesktopIds;
    return true;
  }
  if (lastProjectionGeneration_ == std::numeric_limits<qulonglong>::max()) {
    if (catalogStatus_ != QStringLiteral("degraded") ||
        catalogError_ != QStringLiteral("generation-exhausted")) {
      catalogStatus_ = QStringLiteral("degraded");
      catalogError_ = QStringLiteral("generation-exhausted");
      emit ApplicationCatalogChanged(catalogStatus_, catalogGeneration_,
                                     catalogError_);
    }
    return false;
  }

  favoriteDesktopIds_ = favoriteDesktopIds;
  catalogGeneration_ = ++lastProjectionGeneration_;
  impl_->projectionGeneration.store(catalogGeneration_,
                                    std::memory_order_release);
  emit ApplicationCatalogChanged(catalogStatus_, catalogGeneration_,
                                 catalogError_);
  return true;
}

bool SearchService::setFilesystemDatabasePath(
    std::filesystem::path databasePath) {
  return filesystemRuntime_->setDatabasePath(std::move(databasePath));
}

void SearchService::cleanupInterruptedFilesystemBuilds() {
  filesystemRuntime_->cleanupInterruptedBuilds();
}

void SearchService::setUriOpener(SearchUriOpener *opener) {
  uriOpener_ = opener;
}

void SearchService::setSettingsOpener(SearchSettingsOpener *opener) {
  settingsOpener_ = opener;
}

bool SearchService::applySearchConfiguration(
    const SearchExperienceConfig &experience,
    const SearchFilesystemConfig &filesystem, const qulonglong revision) {
  SearchFilesystemConfig normalizedFilesystem;
  if (!SearchSettings::isValidExperience(experience) ||
      !SearchSettings::normalizeFilesystem(filesystem, normalizedFilesystem)) {
    return false;
  }
  if (searchConfigurationAvailable_ && revision < searchConfigRevision_)
    return false;
  if (searchConfigurationAvailable_ && revision == searchConfigRevision_ &&
      (experience != searchExperience_ ||
       normalizedFilesystem != searchFilesystem_)) {
    return false;
  }

  const auto webChanged = !searchConfigurationAvailable_ ||
                          experience != searchExperience_ ||
                          revision != searchConfigRevision_;
  const auto applicationAuthorityChanged =
      !searchConfigurationAvailable_ ||
      experience.applicationResultsEnabled !=
          searchExperience_.applicationResultsEnabled;
  const auto webAuthorityChanged =
      !searchConfigurationAvailable_ ||
      experience.webResultsEnabled != searchExperience_.webResultsEnabled ||
      experience.webEngine != searchExperience_.webEngine;
  if (!filesystemRuntime_->applyConfiguration(normalizedFilesystem, revision))
    return false;
  searchExperience_ = experience;
  searchFilesystem_ = normalizedFilesystem;
  searchConfigRevision_ = revision;
  searchConfigurationAvailable_ = true;
  if (applicationAuthorityChanged) {
    impl_->applicationConfigurationEpoch.fetch_add(1,
                                                   std::memory_order_acq_rel);
  }
  if (webAuthorityChanged)
    impl_->webConfigurationEpoch.fetch_add(1, std::memory_order_acq_rel);
  if (webChanged) {
    emit WebSearchChanged(QStringLiteral("configured"),
                          searchExperience_.webResultsEnabled,
                          searchExperience_.webEngine, searchConfigRevision_);
  }
  return true;
}

void SearchService::clearSearchConfiguration() {
  const auto wasAvailable = searchConfigurationAvailable_;
  searchConfigurationAvailable_ = false;
  searchExperience_ = SearchExperienceConfig();
  searchFilesystem_ = SearchFilesystemConfig();
  searchConfigRevision_ = 0;
  impl_->applicationConfigurationEpoch.fetch_add(1, std::memory_order_acq_rel);
  impl_->webConfigurationEpoch.fetch_add(1, std::memory_order_acq_rel);
  impl_->clearCapabilities();
  filesystemRuntime_->clearConfiguration();
  if (wasAvailable) {
    emit WebSearchChanged(QStringLiteral("unavailable"), false, QString(), 0);
  }
}

bool SearchService::projectionStillCurrent(
    const qulonglong generation, const qulonglong sourceCatalogGeneration,
    const QStringList &favoriteDesktopIds) const {
  if (!projectionUsable_ || generation == 0 ||
      catalogGeneration_ != generation ||
      sourceCatalogGeneration_ != sourceCatalogGeneration ||
      favoriteDesktopIds_ != favoriteDesktopIds) {
    return false;
  }
  const auto snapshot = core_.catalogSnapshot();
  return snapshot && snapshot->generation() == sourceCatalogGeneration;
}

bool SearchService::applyCatalogState(const QString &status,
                                      const qulonglong generation,
                                      const QString &errorCode) {
  const auto statusValid = status == QStringLiteral("initializing") ||
                           status == QStringLiteral("ready") ||
                           status == QStringLiteral("degraded") ||
                           status == QStringLiteral("unavailable");
  const auto errorValid = errorCode == QStringLiteral("none") ||
                          errorCode == QStringLiteral("source-unavailable") ||
                          errorCode == QStringLiteral("invalid-catalog") ||
                          errorCode == QStringLiteral("generation-exhausted") ||
                          errorCode == QStringLiteral("monitor-unavailable");
  if (!statusValid || !errorValid)
    return false;

  const auto snapshot = core_.catalogSnapshot();
  const auto usable =
      status == QStringLiteral("ready") || status == QStringLiteral("degraded");
  if (usable) {
    if (!snapshot || generation == 0 || snapshot->generation() != generation) {
      return false;
    }
  } else if (snapshot || generation != 0) {
    return false;
  }
  if (status == QStringLiteral("ready") &&
      errorCode != QStringLiteral("none")) {
    return false;
  }
  if ((status == QStringLiteral("degraded") ||
       status == QStringLiteral("unavailable")) &&
      errorCode == QStringLiteral("none")) {
    return false;
  }
  if (status == QStringLiteral("initializing") &&
      errorCode != QStringLiteral("none")) {
    return false;
  }

  auto nextStatus = status;
  auto nextError = errorCode;
  auto nextGeneration = catalogGeneration_;
  auto nextSourceGeneration = sourceCatalogGeneration_;
  auto nextProjectionUsable = projectionUsable_;

  if (!usable) {
    nextGeneration = 0;
    nextSourceGeneration = 0;
    nextProjectionUsable = false;
  } else if (!projectionUsable_ || sourceCatalogGeneration_ != generation) {
    nextSourceGeneration = generation;
    if (lastProjectionGeneration_ == 0) {
      nextGeneration = generation;
      lastProjectionGeneration_ = nextGeneration;
      nextProjectionUsable = true;
    } else if (lastProjectionGeneration_ ==
               std::numeric_limits<qulonglong>::max()) {
      nextStatus = QStringLiteral("unavailable");
      nextGeneration = 0;
      nextError = QStringLiteral("generation-exhausted");
      nextProjectionUsable = false;
    } else {
      nextGeneration = ++lastProjectionGeneration_;
      nextProjectionUsable = true;
    }
  }

  const auto wireChanged = catalogStatus_ != nextStatus ||
                           catalogGeneration_ != nextGeneration ||
                           catalogError_ != nextError;
  const auto internalChanged =
      sourceCatalogGeneration_ != nextSourceGeneration ||
      projectionUsable_ != nextProjectionUsable;
  if (!wireChanged && !internalChanged) {
    return true;
  }
  catalogStatus_ = std::move(nextStatus);
  catalogGeneration_ = nextGeneration;
  sourceCatalogGeneration_ = nextSourceGeneration;
  projectionUsable_ = nextProjectionUsable;
  catalogError_ = std::move(nextError);
  impl_->projectionGeneration.store(catalogGeneration_,
                                    std::memory_order_release);
  if (wireChanged) {
    emit ApplicationCatalogChanged(catalogStatus_, catalogGeneration_,
                                   catalogError_);
  }
  return true;
}

void SearchService::setCatalogRefreshRequester(
    CatalogRefreshRequester requester) {
  impl_->refreshRequester = std::move(requester);
}

QString SearchService::GetApplicationCatalogState(qulonglong &generation,
                                                  QString &errorCode) const {
  generation = catalogGeneration_;
  errorCode = catalogError_;
  return catalogStatus_;
}

QString SearchService::RefreshApplicationCatalog(qulonglong &generation,
                                                 QString &errorCode) {
  generation = 0;
  errorCode.clear();
  if (!impl_->refreshRequester) {
    reportError(
        catalogUnavailableError,
        QStringLiteral("The application catalog worker is unavailable"));
    return {};
  }

  if (!calledFromDBus()) {
    static_cast<void>(impl_->refreshRequester({}));
    generation = catalogGeneration_;
    errorCode = catalogError_;
    return catalogStatus_;
  }
  if (impl_->pendingRefreshes->load(std::memory_order_acquire) >=
      maximumPendingActivations) {
    reportError(tooManyRequestsError,
                QStringLiteral("The bounded Search1 refresh queue is full"));
    return {};
  }

  const auto request = message();
  setDelayedReply(true);
  impl_->pendingRefreshes->fetch_add(1, std::memory_order_acq_rel);
  const auto pendingRefreshes = impl_->pendingRefreshes;
  auto *const service = this;
  const auto accepted = impl_->refreshRequester(
      [service, request, pendingRefreshes](QString status,
                                           const qulonglong completedGeneration,
                                           QString completedError) mutable {
        const auto queued = QMetaObject::invokeMethod(
            service,
            [service, request, pendingRefreshes, status = std::move(status),
             completedGeneration,
             completedError = std::move(completedError)]() mutable {
              static_cast<void>(service->applyCatalogState(
                  status, completedGeneration, completedError));
              pendingRefreshes->fetch_sub(1, std::memory_order_acq_rel);
              auto reply = request.createReply();
              reply.setArguments({
                  service->catalogStatus_,
                  QVariant::fromValue<qulonglong>(service->catalogGeneration_),
                  service->catalogError_,
              });
              service->connection_.send(reply);
            },
            Qt::QueuedConnection);
        if (!queued) {
          pendingRefreshes->fetch_sub(1, std::memory_order_acq_rel);
        }
      });
  if (!accepted) {
    impl_->pendingRefreshes->fetch_sub(1, std::memory_order_acq_rel);
    connection_.send(request.createErrorReply(
        catalogUnavailableError,
        QStringLiteral("The application catalog worker is stopping")));
  }
  return {};
}

HyprShelld::Search1::ApplicationRows
SearchService::ListApplications(const qulonglong expectedGeneration,
                                const QString &category, const uint offset,
                                const uint limit, qulonglong &generation,
                                uint &nextOffset, bool &hasMore) const {
  generation = 0;
  nextOffset = 0;
  hasMore = false;
  const auto parsedCategory = parseCategory(category);
  if (expectedGeneration == 0 || !parsedCategory ||
      offset > maximumLauncherPageOffset || limit == 0 ||
      limit > maximumLauncherPageSize) {
    reportError(invalidArgumentError,
                QStringLiteral("The browse request is outside Search1 bounds"));
    return {};
  }
  const auto projectionGeneration = catalogGeneration_;
  const auto sourceCatalogGeneration = sourceCatalogGeneration_;
  const auto favoriteDesktopIds = favoriteDesktopIds_;
  const auto snapshot = core_.catalogSnapshot();
  if (!projectionUsable_ || !snapshot) {
    reportError(catalogUnavailableError,
                QStringLiteral("No complete application catalog is available"));
    return {};
  }
  if (projectionGeneration != expectedGeneration ||
      snapshot->generation() != sourceCatalogGeneration) {
    reportError(staleCatalogError,
                QStringLiteral("The expected application projection is stale"));
    return {};
  }

  const auto prefixLimit =
      static_cast<qsizetype>(offset) + static_cast<qsizetype>(limit) + 1;
  const auto result =
      core_.applications(*parsedCategory, favoriteDesktopIds, prefixLimit);
  if (!result) {
    reportError(catalogUnavailableError,
                QStringLiteral("No complete application catalog is available"));
    return {};
  }
  if (result->catalogGeneration() != sourceCatalogGeneration ||
      !projectionStillCurrent(projectionGeneration, sourceCatalogGeneration,
                              favoriteDesktopIds)) {
    reportError(
        staleCatalogError,
        QStringLiteral("The application projection changed during browse"));
    return {};
  }

  HyprShelld::Search1::ApplicationRows rows;
  const auto &applications = result->applications();
  const auto first = std::min<qsizetype>(offset, applications.size());
  const auto last = std::min<qsizetype>(first + static_cast<qsizetype>(limit),
                                        applications.size());
  rows.reserve(last - first);
  for (auto index = first; index < last; ++index) {
    if (const auto row = applicationRow(applications.at(index))) {
      rows.append(*row);
    }
  }
  if (!projectionStillCurrent(projectionGeneration, sourceCatalogGeneration,
                              favoriteDesktopIds)) {
    reportError(
        staleCatalogError,
        QStringLiteral("The application projection changed during browse"));
    return {};
  }
  generation = projectionGeneration;
  // Advance by consumed source positions, not projected row count. Invalid
  // display records are deliberately omitted and must not trap pagination
  // on the same source record forever.
  nextOffset = static_cast<uint>(last);
  hasMore = applications.size() > last;
  return rows;
}

HyprShelld::Search1::ApplicationQueryRows
SearchService::QueryApplications(const QString &requestId,
                                 const qulonglong expectedGeneration,
                                 const QString &query, const QString &category,
                                 const uint limit, qulonglong &generation) {
  generation = 0;
  const auto parsedCategory = parseCategory(category);
  if (!validRequestId(requestId) || expectedGeneration == 0 ||
      !boundedDisplayText(query, maximumLauncherQueryCodeUnits, false) ||
      normalizeApplicationSearchText(query).toUcs4().size() >
          maximumSubsequenceQueryScalars ||
      query.trimmed().isEmpty() || !parsedCategory || limit == 0 ||
      limit > maximumLauncherPageSize) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The application query is outside Search1 bounds"));
    return {};
  }
  if (searchConfigurationAvailable_ &&
      !searchExperience_.applicationResultsEnabled) {
    reportError(catalogUnavailableError,
                QStringLiteral("Application results are disabled"));
    return {};
  }
  const auto projectionGeneration = catalogGeneration_;
  const auto sourceCatalogGeneration = sourceCatalogGeneration_;
  const auto applicationConfigurationEpoch =
      impl_->applicationConfigurationEpoch.load(std::memory_order_acquire);
  const auto favoriteDesktopIds = favoriteDesktopIds_;
  const auto snapshot = core_.catalogSnapshot();
  if (!projectionUsable_ || !snapshot) {
    reportError(catalogUnavailableError,
                QStringLiteral("No complete application catalog is available"));
    return {};
  }
  if (projectionGeneration != expectedGeneration ||
      snapshot->generation() != sourceCatalogGeneration) {
    reportError(staleCatalogError,
                QStringLiteral("The expected application projection is stale"));
    return {};
  }

  if (!calledFromDBus()) {
    const auto result =
        core_.query(query, *parsedCategory, favoriteDesktopIds, limit);
    if (!result) {
      reportError(
          catalogUnavailableError,
          QStringLiteral("No complete application catalog is available"));
      return {};
    }
    if (result->catalogGeneration() != sourceCatalogGeneration ||
        !projectionStillCurrent(projectionGeneration, sourceCatalogGeneration,
                                favoriteDesktopIds)) {
      reportError(
          staleCatalogError,
          QStringLiteral("The application projection changed during query"));
      return {};
    }
    HyprShelld::Search1::ApplicationQueryRows rows;
    rows.reserve(result->applications().size());
    for (const auto &application : result->applications()) {
      if (const auto row = queryRow(application))
        rows.append(*row);
    }
    if (!projectionStillCurrent(projectionGeneration, sourceCatalogGeneration,
                                favoriteDesktopIds)) {
      reportError(
          staleCatalogError,
          QStringLiteral("The application projection changed during query"));
      return {};
    }
    generation = projectionGeneration;
    return rows;
  }

  const auto request = message();
  const auto caller = request.service();
  if (!caller.startsWith(QLatin1Char(':'))) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The D-Bus caller has no unique sender identity"));
    return {};
  }
  const auto key =
      requestKey(caller, QStringLiteral("applications"), requestId);
  if (impl_->pendingQueries.contains(key)) {
    reportError(
        requestConflictError,
        QStringLiteral("The caller already owns this pending request ID"));
    return {};
  }
  if (!impl_->hasQueryCapacity(Impl::QueryDomain::Applications, caller)) {
    reportError(tooManyRequestsError,
                QStringLiteral("The bounded Search1 query queue is full"));
    return {};
  }

  auto pending = std::make_shared<Impl::PendingQuery>();
  pending->request = request;
  pending->owner = caller;
  pending->requestId = requestId;
  pending->provider = QStringLiteral("applications");
  pending->domain = Impl::QueryDomain::Applications;
  impl_->pendingQueries.insert(key, pending);
  impl_->reserveQueryWork(pending->domain, caller);
  setDelayedReply(true);

  const auto parsed = *parsedCategory;
  auto *const service = this;
  impl_->applicationQueries.workers.start([service, pending, key, caller,
                                           projectionGeneration,
                                           sourceCatalogGeneration,
                                           applicationConfigurationEpoch, query,
                                           parsed, favoriteDesktopIds,
                                           limit]() {
    service->impl_->runQueryWorkerHook(QStringLiteral("applications"),
                                       pending->stop.get_token());
    std::optional<ApplicationQueryResult> result;
    if (!pending->canceled.load(std::memory_order_acquire) &&
        service->impl_->applicationConfigurationEpoch.load(
            std::memory_order_acquire) == applicationConfigurationEpoch &&
        service->impl_->projectionGeneration.load(std::memory_order_acquire) ==
            projectionGeneration) {
      result = service->core_.query(query, parsed, favoriteDesktopIds, limit);
    }
    QMetaObject::invokeMethod(
        service,
        [service, pending, key, caller, projectionGeneration,
         sourceCatalogGeneration, applicationConfigurationEpoch,
         favoriteDesktopIds, result = std::move(result)]() mutable {
          service->impl_->retireQueryWork(pending->domain, caller);
          const auto current = service->impl_->pendingQueries.find(key);
          if (current == service->impl_->pendingQueries.end() ||
              current.value() != pending) {
            return;
          }
          service->impl_->pendingQueries.erase(current);
          if (pending->canceled.load(std::memory_order_acquire)) {
            return;
          }
          if (service->impl_->applicationConfigurationEpoch.load(
                  std::memory_order_acquire) != applicationConfigurationEpoch ||
              (service->searchConfigurationAvailable_ &&
               !service->searchExperience_.applicationResultsEnabled)) {
            service->connection_.send(pending->request.createErrorReply(
                catalogUnavailableError,
                QStringLiteral("Application result authority changed during "
                               "query")));
            return;
          }
          if (!result &&
              service->impl_->projectionGeneration.load(
                  std::memory_order_acquire) != projectionGeneration) {
            service->connection_.send(pending->request.createErrorReply(
                staleCatalogError,
                QStringLiteral(
                    "The application projection changed during query")));
            return;
          }
          if (!result) {
            service->connection_.send(pending->request.createErrorReply(
                catalogUnavailableError,
                QStringLiteral(
                    "No complete application catalog is available")));
            return;
          }
          if (result->catalogGeneration() != sourceCatalogGeneration ||
              !service->projectionStillCurrent(projectionGeneration,
                                               sourceCatalogGeneration,
                                               favoriteDesktopIds)) {
            service->connection_.send(pending->request.createErrorReply(
                staleCatalogError,
                QStringLiteral(
                    "The application projection changed during query")));
            return;
          }

          HyprShelld::Search1::ApplicationQueryRows rows;
          rows.reserve(result->applications().size());
          for (const auto &application : result->applications()) {
            if (const auto row = queryRow(application)) {
              rows.append(*row);
            }
          }
          auto reply = pending->request.createReply();
          reply.setArguments({
              QVariant::fromValue(rows),
              QVariant::fromValue<qulonglong>(projectionGeneration),
          });
          service->connection_.send(reply);
        },
        Qt::QueuedConnection);
  });
  return {};
}

void SearchService::CancelQuery(const QString &requestId) {
  if (!validRequestId(requestId)) {
    reportError(invalidArgumentError,
                QStringLiteral("The request ID is outside Search1 bounds"));
    return;
  }
  if (!calledFromDBus())
    return;

  const auto caller = message().service();
  if (!caller.startsWith(QLatin1Char(':'))) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The D-Bus caller has no unique sender identity"));
    return;
  }
  QList<std::shared_ptr<Impl::PendingQuery>> canceled;
  for (auto iterator = impl_->pendingQueries.begin();
       iterator != impl_->pendingQueries.end();) {
    if (iterator.value()->owner == caller &&
        iterator.value()->requestId == requestId) {
      canceled.append(iterator.value());
      iterator = impl_->pendingQueries.erase(iterator);
    } else {
      ++iterator;
    }
  }
  for (const auto &pending : canceled) {
    pending->canceled.store(true, std::memory_order_release);
    pending->stop.request_stop();
    connection_.send(pending->request.createErrorReply(
        requestCanceledError,
        QStringLiteral("The Search1 query was canceled")));
  }
}

HyprShelld::Search1::ApplicationActionRows
SearchService::ListApplicationActions(const qulonglong expectedGeneration,
                                      const QString &desktopId,
                                      qulonglong &generation) const {
  generation = 0;
  if (expectedGeneration == 0 ||
      !boundedDisplayText(desktopId, maximumDesktopIdCodeUnits, false)) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The action-list request is outside Search1 bounds"));
    return {};
  }
  const auto projectionGeneration = catalogGeneration_;
  const auto sourceCatalogGeneration = sourceCatalogGeneration_;
  const auto favoriteDesktopIds = favoriteDesktopIds_;
  const auto snapshot = core_.catalogSnapshot();
  if (!projectionUsable_ || !snapshot) {
    reportError(catalogUnavailableError,
                QStringLiteral("No complete application catalog is available"));
    return {};
  }
  if (projectionGeneration != expectedGeneration ||
      snapshot->generation() != sourceCatalogGeneration) {
    reportError(staleCatalogError,
                QStringLiteral("The expected application projection is stale"));
    return {};
  }
  const auto *application = snapshot->application(desktopId);
  if (!application) {
    reportError(
        entryUnavailableError,
        QStringLiteral("The application is not in this catalog generation"));
    return {};
  }

  HyprShelld::Search1::ApplicationActionRows rows;
  rows.reserve(
      std::min<qsizetype>(application->actions().size(), maximumWireActions));
  for (const auto &action : application->actions()) {
    if (rows.size() >= maximumWireActions)
      break;
    if (!wireActionAvailable(action))
      continue;
    rows.append({
        .id = action.id(),
        .name = action.name(),
        .iconName = safeThemedIconName(action.iconName()),
    });
  }
  if (!projectionStillCurrent(projectionGeneration, sourceCatalogGeneration,
                              favoriteDesktopIds)) {
    reportError(
        staleCatalogError,
        QStringLiteral("The application projection changed during actions"));
    return {};
  }
  generation = projectionGeneration;
  return rows;
}

QString SearchService::ActivateApplication(const qulonglong expectedGeneration,
                                           const QString &desktopId,
                                           const QString &actionId,
                                           const QString &activationToken) {
  if (expectedGeneration == 0 ||
      !boundedDisplayText(desktopId, maximumDesktopIdCodeUnits, false) ||
      !boundedDisplayText(actionId, maximumActionIdCodeUnits, true) ||
      !boundedDisplayText(activationToken, maximumActivationTokenCodeUnits,
                          true)) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The activation request is outside Search1 bounds"));
    return {};
  }
  const auto projectionGeneration = catalogGeneration_;
  const auto sourceCatalogGeneration = sourceCatalogGeneration_;
  const auto snapshot = core_.catalogSnapshot();
  if (!projectionUsable_ || !snapshot) {
    return activationStatusName(
        ApplicationActivationStatus::CatalogUnavailable);
  }
  if (projectionGeneration != expectedGeneration ||
      snapshot->generation() != sourceCatalogGeneration) {
    return activationStatusName(ApplicationActivationStatus::StaleCatalog);
  }

  const ApplicationActivationRequest activationRequest(
      sourceCatalogGeneration, desktopId,
      actionId.isEmpty() ? std::nullopt : std::optional<QString>(actionId),
      activationToken);
  if (!calledFromDBus()) {
    const auto result = core_.activate(activationRequest);
    return activationStatusName(result.status());
  }
  if (!impl_->applicationActivations.hasCapacity()) {
    reportError(tooManyRequestsError,
                QStringLiteral("The bounded Search1 activation queue is full"));
    return {};
  }

  const auto request = message();
  impl_->applicationActivations.reserve();
  setDelayedReply(true);
  auto *const service = this;
  impl_->applicationActivations.workers.start([service, request, activationRequest,
                                  projectionGeneration]() {
    const auto result = service->impl_->projectionGeneration.load(
                            std::memory_order_acquire) == projectionGeneration
                            ? service->core_.activate(activationRequest)
                            : ApplicationActivationResult(
                                  ApplicationActivationStatus::StaleCatalog);
    QMetaObject::invokeMethod(
        service,
        [service, request, result]() {
          service->impl_->applicationActivations.retire();
          auto reply = request.createReply();
          reply.setArguments({activationStatusName(result.status())});
          service->connection_.send(reply);
        },
        Qt::QueuedConnection);
  });
  return {};
}

QString SearchService::GetFilesystemIndexState(
    qulonglong &configRevision, qulonglong &generation,
    qulonglong &indexedFiles, qulonglong &indexedFolders,
    qulonglong &indexedContentFiles, qulonglong &indexedMetadataFiles,
    qulonglong &indexSizeBytes, qlonglong &lastSuccessMilliseconds,
    HyprShelld::Search1::FilesystemSkippedCounts &skippedCounts,
    HyprShelld::Search1::FilesystemRootHealthRows &rootHealth,
    QString &errorCode) const {
  const auto snapshot = filesystemRuntime_->state();
  configRevision = snapshot.configRevision;
  generation = snapshot.generation;
  indexedFiles = snapshot.indexedFiles;
  indexedFolders = snapshot.indexedFolders;
  indexedContentFiles = snapshot.indexedContentFiles;
  indexedMetadataFiles = snapshot.indexedMetadataFiles;
  indexSizeBytes = snapshot.indexSizeBytes;
  lastSuccessMilliseconds = snapshot.lastSuccessMilliseconds;
  skippedCounts = wireSkippedCounts(snapshot.skipped);
  rootHealth = wireRootHealth(snapshot.rootHealth);
  errorCode = snapshot.errorCode;
  return snapshot.status;
}

QString SearchService::RescanFilesystemIndex() {
  return filesystemRuntime_->requestRescan() ? QStringLiteral("accepted")
                                             : QStringLiteral("unavailable");
}

QString SearchService::RebuildFilesystemIndex() {
  return filesystemRuntime_->requestRebuild() ? QStringLiteral("accepted")
                                              : QStringLiteral("unavailable");
}

QString SearchService::DeleteFilesystemIndex() {
  return filesystemRuntime_->requestDelete() ? QStringLiteral("accepted")
                                             : QStringLiteral("unavailable");
}

HyprShelld::Search1::FilesystemResultRows SearchService::QueryFilesystem(
    const QString &requestId, const qulonglong expectedGeneration,
    const QString &kind, const QString &query, const uint limit,
    qulonglong &generation, QString &queryStatus) {
  generation = 0;
  queryStatus.clear();
  const auto parsedKind = parseFilesystemKind(kind);
  const auto validQuery =
      query.isEmpty() ||
      (boundedDisplayText(query, maximumFilesystemQueryCodeUnits, false) &&
       !query.trimmed().isEmpty());
  if (!validRequestId(requestId) || expectedGeneration == 0 || !parsedKind ||
      !validQuery || limit == 0 || limit > maximumFilesystemPageSize) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The filesystem query is outside Search1 bounds"));
    return {};
  }

  const auto context = filesystemRuntime_->queryContext();
  if (!context) {
    reportError(filesystemUnavailableError,
                QStringLiteral("No usable filesystem index is available"));
    return {};
  }
  if (context->generation != expectedGeneration) {
    reportError(staleFilesystemError,
                QStringLiteral("The expected filesystem index is stale"));
    return {};
  }

  const auto buildRows = [this, &requestId](
                             const QString &owner,
                             const FilesystemQueryContext &boundContext,
                             const QVector<PreparedFilesystemRow> &prepared) {
    HyprShelld::Search1::FilesystemResultRows rows;
    rows.reserve(prepared.size());
    for (const auto &candidate : prepared) {
      const auto resultId = impl_->insertCapability(
          owner, requestId, filesystemKindName(candidate.entry.kind),
          boundContext, candidate.entry);
      rows.append({
          .resultId = resultId,
          .name = candidate.entry.basename,
          .displayLocation = candidate.displayLocation,
          .relativeParent = candidate.entry.relativeParent,
          .kind = filesystemKindName(candidate.entry.kind),
          .sizeBytes = candidate.entry.sizeBytes,
          .modificationTimeNanoseconds =
              candidate.entry.modificationTimeNanoseconds,
          .matchField = filesystemMatchFieldName(candidate.entry.matchField),
          .excerpt = candidate.entry.excerpt,
      });
    }
    return rows;
  };

  if (!calledFromDBus()) {
    const auto report = filesystemRuntime_->query(
        *context, filesystemPolicy(context->config), *parsedKind, query, limit);
    if (report.status != FilesystemIndexQueryStatus::Ready ||
        report.generation != context->generation ||
        !filesystemRuntime_->contextStillCurrent(*context)) {
      filesystemRuntime_->reportQueryFailure(*context, report);
      reportError(
          report.status == FilesystemIndexQueryStatus::PolicyMismatch
              ? staleFilesystemError
              : filesystemUnavailableError,
          QStringLiteral("The filesystem index cannot answer this query"));
      return {};
    }
    const auto prepared =
        prepareFilesystemRows(context->config, report.entries);
    impl_->clearCapabilitiesForRequest(QStringLiteral(":local"), requestId,
                                       filesystemKindName(*parsedKind));
    auto rows = buildRows(QStringLiteral(":local"), *context, prepared);
    generation = report.generation;
    queryStatus = queryStatusName(filesystemRuntime_->state(), report);
    return rows;
  }

  const auto request = message();
  const auto caller = request.service();
  if (!caller.startsWith(QLatin1Char(':'))) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The D-Bus caller has no unique sender identity"));
    return {};
  }
  const auto provider = filesystemKindName(*parsedKind);
  const auto key = requestKey(caller, provider, requestId);
  if (impl_->pendingQueries.contains(key)) {
    reportError(
        requestConflictError,
        QStringLiteral("The caller already owns this pending request ID"));
    return {};
  }
  if (!impl_->hasQueryCapacity(Impl::QueryDomain::Filesystem, caller)) {
    reportError(tooManyRequestsError,
                QStringLiteral("The bounded Search1 query queue is full"));
    return {};
  }

  auto pending = std::make_shared<Impl::PendingQuery>();
  pending->request = request;
  pending->owner = caller;
  pending->requestId = requestId;
  pending->provider = provider;
  pending->domain = Impl::QueryDomain::Filesystem;
  impl_->clearCapabilitiesForRequest(caller, requestId, provider);
  impl_->pendingQueries.insert(key, pending);
  impl_->reserveQueryWork(pending->domain, caller);
  setDelayedReply(true);

  auto *const service = this;
  const auto boundContext = *context;
  const auto selectedKind = *parsedKind;
  impl_->filesystemQueries.workers.start([service, pending, key, caller,
                                          requestId, boundContext, selectedKind,
                                          query, limit]() mutable {
    service->impl_->runQueryWorkerHook(QStringLiteral("filesystem"),
                                       pending->stop.get_token());
    FilesystemIndexQueryReport report;
    QVector<PreparedFilesystemRow> prepared;
    if (!pending->canceled.load(std::memory_order_acquire) &&
        service->filesystemRuntime_->contextStillCurrent(boundContext)) {
      report = service->filesystemRuntime_->query(
          boundContext, filesystemPolicy(boundContext.config), selectedKind,
          query, limit, pending->stop.get_token());
      if (report.status == FilesystemIndexQueryStatus::Ready)
        prepared = prepareFilesystemRows(boundContext.config, report.entries);
    } else {
      report.status = FilesystemIndexQueryStatus::Cancelled;
      report.error = FilesystemIndexError::Cancelled;
    }

    QMetaObject::invokeMethod(
        service,
        [service, pending, key, caller, requestId, boundContext,
         report = std::move(report), prepared = std::move(prepared)]() mutable {
          service->impl_->retireQueryWork(pending->domain, caller);
          const auto current = service->impl_->pendingQueries.find(key);
          if (current == service->impl_->pendingQueries.end() ||
              current.value() != pending) {
            return;
          }
          service->impl_->pendingQueries.erase(current);
          if (pending->canceled.load(std::memory_order_acquire))
            return;

          if (!service->filesystemRuntime_->contextStillCurrent(boundContext) ||
              report.status == FilesystemIndexQueryStatus::PolicyMismatch ||
              (report.status == FilesystemIndexQueryStatus::Ready &&
               report.generation != boundContext.generation)) {
            if (report.status == FilesystemIndexQueryStatus::PolicyMismatch)
              service->filesystemRuntime_->reportQueryFailure(boundContext,
                                                              report);
            service->connection_.send(pending->request.createErrorReply(
                staleFilesystemError,
                QStringLiteral("The filesystem policy changed during query")));
            return;
          }
          if (report.status != FilesystemIndexQueryStatus::Ready) {
            service->filesystemRuntime_->reportQueryFailure(boundContext,
                                                            report);
            service->connection_.send(pending->request.createErrorReply(
                filesystemUnavailableError,
                QStringLiteral(
                    "The filesystem index cannot answer this query")));
            return;
          }

          HyprShelld::Search1::FilesystemResultRows rows;
          rows.reserve(prepared.size());
          for (const auto &candidate : prepared) {
            const auto resultId = service->impl_->insertCapability(
                caller, requestId, filesystemKindName(candidate.entry.kind),
                boundContext, candidate.entry);
            rows.append({
                .resultId = resultId,
                .name = candidate.entry.basename,
                .displayLocation = candidate.displayLocation,
                .relativeParent = candidate.entry.relativeParent,
                .kind = filesystemKindName(candidate.entry.kind),
                .sizeBytes = candidate.entry.sizeBytes,
                .modificationTimeNanoseconds =
                    candidate.entry.modificationTimeNanoseconds,
                .matchField =
                    filesystemMatchFieldName(candidate.entry.matchField),
                .excerpt = candidate.entry.excerpt,
            });
          }
          auto reply = pending->request.createReply();
          reply.setArguments({
              QVariant::fromValue(rows),
              QVariant::fromValue<qulonglong>(report.generation),
              queryStatusName(service->filesystemRuntime_->state(), report),
          });
          service->connection_.send(reply);
        },
        Qt::QueuedConnection);
  });
  return {};
}

HyprShelld::Search1::FilesystemActionRows SearchService::ListFilesystemActions(
    const QString &requestId, const QString &resultId,
    const qulonglong expectedGeneration) const {
  if (!validRequestId(requestId) || resultId.size() > 128 ||
      expectedGeneration == 0) {
    reportError(invalidArgumentError,
                QStringLiteral(
                    "The filesystem action request is outside Search1 bounds"));
    return {};
  }
  const auto caller =
      calledFromDBus() ? message().service() : QStringLiteral(":local");
  if (!caller.startsWith(QLatin1Char(':'))) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The D-Bus caller has no unique sender identity"));
    return {};
  }
  const auto capability =
      impl_->capability(caller, requestId, resultId, expectedGeneration);
  if (!capability ||
      !filesystemRuntime_->contextStillCurrent(capability->context)) {
    reportError(resultUnavailableError,
                QStringLiteral("The filesystem result is no longer available"));
    return {};
  }
  return {
      {QStringLiteral("open"), QStringLiteral("Open")},
      {QStringLiteral("reveal"), QStringLiteral("Show in Folder")},
  };
}

QString SearchService::ActivateFilesystemResult(
    const QString &requestId, const QString &resultId,
    const qulonglong expectedGeneration, const QString &actionId) {
  if (!validRequestId(requestId) || resultId.size() > 128 ||
      expectedGeneration == 0 ||
      (actionId != QStringLiteral("open") &&
       actionId != QStringLiteral("reveal"))) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The filesystem activation is outside Search1 bounds"));
    return {};
  }
  const auto caller =
      calledFromDBus() ? message().service() : QStringLiteral(":local");
  if (!caller.startsWith(QLatin1Char(':'))) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The D-Bus caller has no unique sender identity"));
    return {};
  }
  const auto capability =
      impl_->capability(caller, requestId, resultId, expectedGeneration);
  if (!capability ||
      !filesystemRuntime_->contextStillCurrent(capability->context)) {
    return QStringLiteral("result-unavailable");
  }
  if (!uriOpener_)
    return QStringLiteral("handler-unavailable");

  const auto activate = [this, capability = *capability, actionId] {
    if (!filesystemRuntime_->contextStillCurrent(capability.context))
      return QStringLiteral("result-unavailable");
    const auto resolution =
        resolveFilesystemResult(capability.context.config, capability.entry);
    if (resolution.status != FilesystemResultResolveStatus::Ready)
      return resolveStatusName(resolution.status);
    if (!filesystemRuntime_->contextStillCurrent(capability.context))
      return QStringLiteral("result-unavailable");
    const auto status = actionId == QStringLiteral("open")
                            ? uriOpener_->open(resolution.uri)
                            : uriOpener_->reveal(resolution.uri);
    return uriOpenStatusName(status);
  };

  if (!calledFromDBus())
    return activate();
  if (!impl_->filesystemActivations.hasCapacity()) {
    reportError(tooManyRequestsError,
                QStringLiteral("The bounded Search1 activation queue is full"));
    return {};
  }
  const auto request = message();
  impl_->filesystemActivations.reserve();
  setDelayedReply(true);
  auto *const service = this;
  impl_->filesystemActivations.workers.start(
      [service, request, activate = std::move(activate)]() mutable {
        const auto status = activate();
        QMetaObject::invokeMethod(
            service,
            [service, request, status] {
              service->impl_->filesystemActivations.retire();
              auto reply = request.createReply();
              reply.setArguments({status});
              service->connection_.send(reply);
            },
            Qt::QueuedConnection);
      });
  return {};
}

HyprShelld::Search1::SettingsResultRows
SearchService::QuerySettings(const QString &requestId, const QString &query,
                             const uint limit) {
  if (!validRequestId(requestId) || !isValidSettingsRouteQuery(query) ||
      limit == 0 || limit > static_cast<uint>(maximumSettingsRouteResults)) {
    reportError(invalidArgumentError,
                QStringLiteral("The Settings query is outside Search1 bounds"));
    return {};
  }

  const auto &catalog = SettingsRouteCatalog::builtIn();
  if (catalog.status() != SettingsRouteCatalogStatus::Ready) {
    reportError(
        settingsUnavailableError,
        QStringLiteral("The authored Settings route catalog is invalid"));
    return {};
  }

  const auto caller =
      calledFromDBus() ? message().service() : QStringLiteral(":local");
  if (!caller.startsWith(QLatin1Char(':'))) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The D-Bus caller has no unique sender identity"));
    return {};
  }

  const auto buildRows = [this, &requestId,
                          &caller](const SettingsRouteQueryResult &result) {
    impl_->clearSettingsCapabilitiesForRequest(caller, requestId);
    HyprShelld::Search1::SettingsResultRows rows;
    rows.reserve(result.matches.size());
    for (const auto &match : result.matches) {
      const auto resultId =
          impl_->insertSettingsCapability(caller, requestId, match.route);
      rows.append({
          .resultId = resultId,
          .title = match.route.title,
          .subtitle = match.route.subtitle,
          .iconName = match.route.iconName,
          .matchClass = settingsMatchClassName(match.matchClass),
          .matchField = settingsMatchFieldName(match.matchField),
      });
    }
    return rows;
  };

  if (!calledFromDBus()) {
    const auto result = catalog.query(query, static_cast<qsizetype>(limit));
    if (result.status != SettingsRouteQueryStatus::Ready) {
      reportError(settingsUnavailableError,
                  QStringLiteral("The Settings route catalog cannot answer"));
      return {};
    }
    return buildRows(result);
  }

  const auto request = message();
  const auto key = requestKey(caller, QStringLiteral("settings"), requestId);
  if (impl_->pendingQueries.contains(key)) {
    reportError(
        requestConflictError,
        QStringLiteral("The caller already owns this pending request ID"));
    return {};
  }
  if (!impl_->hasQueryCapacity(Impl::QueryDomain::Settings, caller)) {
    reportError(tooManyRequestsError,
                QStringLiteral("The bounded Settings query queue is full"));
    return {};
  }

  auto pending = std::make_shared<Impl::PendingQuery>();
  pending->request = request;
  pending->owner = caller;
  pending->requestId = requestId;
  pending->provider = QStringLiteral("settings");
  pending->domain = Impl::QueryDomain::Settings;
  impl_->clearSettingsCapabilitiesForRequest(caller, requestId);
  impl_->pendingQueries.insert(key, pending);
  impl_->reserveQueryWork(pending->domain, caller);
  setDelayedReply(true);

  auto *const service = this;
  impl_->settingsQueries.workers.start([service, pending, key, caller,
                                        requestId, query, limit]() mutable {
    service->impl_->runQueryWorkerHook(QStringLiteral("settings"),
                                       pending->stop.get_token());
    SettingsRouteQueryResult result;
    if (pending->canceled.load(std::memory_order_acquire)) {
      result.status = SettingsRouteQueryStatus::Cancelled;
    } else {
      result = SettingsRouteCatalog::builtIn().query(
          query, static_cast<qsizetype>(limit), pending->stop.get_token());
    }

    QMetaObject::invokeMethod(
        service,
        [service, pending, key, caller, requestId,
         result = std::move(result)]() mutable {
          service->impl_->retireQueryWork(pending->domain, caller);
          const auto current = service->impl_->pendingQueries.find(key);
          if (current == service->impl_->pendingQueries.end() ||
              current.value() != pending) {
            return;
          }
          service->impl_->pendingQueries.erase(current);
          if (pending->canceled.load(std::memory_order_acquire))
            return;
          if (result.status != SettingsRouteQueryStatus::Ready) {
            const auto canceled =
                result.status == SettingsRouteQueryStatus::Cancelled;
            service->connection_.send(pending->request.createErrorReply(
                canceled ? requestCanceledError : settingsUnavailableError,
                canceled ? QStringLiteral("The Search1 query was canceled")
                         : QStringLiteral(
                               "The Settings route catalog cannot answer")));
            return;
          }

          service->impl_->clearSettingsCapabilitiesForRequest(caller,
                                                              requestId);
          HyprShelld::Search1::SettingsResultRows rows;
          rows.reserve(result.matches.size());
          for (const auto &match : result.matches) {
            const auto resultId = service->impl_->insertSettingsCapability(
                caller, requestId, match.route);
            rows.append({
                .resultId = resultId,
                .title = match.route.title,
                .subtitle = match.route.subtitle,
                .iconName = match.route.iconName,
                .matchClass = settingsMatchClassName(match.matchClass),
                .matchField = settingsMatchFieldName(match.matchField),
            });
          }
          auto reply = pending->request.createReply();
          reply.setArguments({QVariant::fromValue(rows)});
          service->connection_.send(reply);
        },
        Qt::QueuedConnection);
  });
  return {};
}

QString SearchService::ActivateSettingsResult(const QString &requestId,
                                              const QString &resultId) {
  if (!validRequestId(requestId) ||
      !boundedDisplayText(resultId, maximumSettingsResultIdCodeUnits, false)) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The Settings activation is outside Search1 bounds"));
    return {};
  }
  const auto caller =
      calledFromDBus() ? message().service() : QStringLiteral(":local");
  if (!caller.startsWith(QLatin1Char(':'))) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The D-Bus caller has no unique sender identity"));
    return {};
  }

  const auto capability =
      impl_->settingsCapability(caller, requestId, resultId);
  if (!capability)
    return QStringLiteral("result-unavailable");
  if (!settingsOpener_)
    return QStringLiteral("handler-unavailable");

  const auto activate = [this, capability = *capability] {
    const auto &catalog = SettingsRouteCatalog::builtIn();
    if (catalog.status() != SettingsRouteCatalogStatus::Ready ||
        !catalog.exactRoute(capability.routeId, capability.anchorId)) {
      return QStringLiteral("result-unavailable");
    }
    return settingsOpenStatusName(
        settingsOpener_->open(capability.routeId, capability.anchorId));
  };

  if (!calledFromDBus())
    return activate();
  if (!impl_->settingsActivations.hasCapacity()) {
    reportError(tooManyRequestsError,
                QStringLiteral("The bounded Search1 activation queue is full"));
    return {};
  }
  const auto request = message();
  impl_->settingsActivations.reserve();
  setDelayedReply(true);
  auto *const service = this;
  impl_->settingsActivations.workers.start(
      [service, request, activate = std::move(activate)]() mutable {
        const auto status = activate();
        QMetaObject::invokeMethod(
            service,
            [service, request, status] {
              service->impl_->settingsActivations.retire();
              auto reply = request.createReply();
              reply.setArguments({status});
              service->connection_.send(reply);
            },
            Qt::QueuedConnection);
      });
  return {};
}

QString SearchService::GetWebSearchState(bool &enabled, QString &engine,
                                         qulonglong &configRevision) const {
  if (!searchConfigurationAvailable_) {
    enabled = false;
    engine.clear();
    configRevision = 0;
    return QStringLiteral("unavailable");
  }
  enabled = searchExperience_.webResultsEnabled;
  engine = searchExperience_.webEngine;
  configRevision = searchConfigRevision_;
  return QStringLiteral("configured");
}

QString SearchService::ActivateWebSearch(const QString &engine,
                                         const QString &query) {
  if (!SearchSettings::isValidWebEngine(engine) ||
      !boundedDisplayText(query, maximumWebSearchQueryCodeUnits, false) ||
      query.trimmed().isEmpty()) {
    reportError(invalidArgumentError,
                QStringLiteral("The Web search is outside Search1 bounds"));
    return {};
  }
  if (!searchConfigurationAvailable_)
    return QStringLiteral("configuration-unavailable");
  if (!searchExperience_.webResultsEnabled)
    return QStringLiteral("disabled");
  if (engine != searchExperience_.webEngine)
    return QStringLiteral("provider-mismatch");
  const auto built = buildWebSearchUrl(engine, query);
  if (!built.accepted()) {
    reportError(invalidArgumentError,
                QStringLiteral("The Web search query is invalid"));
    return {};
  }
  if (!uriOpener_)
    return QStringLiteral("handler-unavailable");

  const auto configurationEpoch =
      impl_->webConfigurationEpoch.load(std::memory_order_acquire);
  const auto activate = [this, configurationEpoch, url = built.url] {
    if (impl_->webConfigurationEpoch.load(std::memory_order_acquire) !=
        configurationEpoch) {
      return QStringLiteral("configuration-changed");
    }
    return uriOpenStatusName(uriOpener_->open(url));
  };
  if (!calledFromDBus())
    return activate();
  if (!impl_->webActivations.hasCapacity()) {
    reportError(tooManyRequestsError,
                QStringLiteral("The bounded Search1 activation queue is full"));
    return {};
  }
  const auto request = message();
  impl_->webActivations.reserve();
  setDelayedReply(true);
  auto *const service = this;
  impl_->webActivations.workers.start(
      [service, request, activate = std::move(activate)]() mutable {
        const auto status = activate();
        QMetaObject::invokeMethod(
            service,
            [service, request, status] {
              service->impl_->webActivations.retire();
              auto reply = request.createReply();
              reply.setArguments({status});
              service->connection_.send(reply);
            },
            Qt::QueuedConnection);
      });
  return {};
}

void SearchService::publishFilesystemState() {
  const auto snapshot = filesystemRuntime_->state();
  emit FilesystemIndexChanged(
      snapshot.status, snapshot.configRevision, snapshot.generation,
      snapshot.indexedFiles, snapshot.indexedFolders,
      snapshot.indexedContentFiles, snapshot.indexedMetadataFiles,
      snapshot.indexSizeBytes, snapshot.lastSuccessMilliseconds,
      wireSkippedCounts(snapshot.skipped), wireRootHealth(snapshot.rootHealth),
      snapshot.errorCode);
}

void SearchService::reportError(const QString &name,
                                const QString &message) const {
  if (calledFromDBus())
    sendErrorReply(name, message);
}

} // namespace HyprShelld::Searchd
