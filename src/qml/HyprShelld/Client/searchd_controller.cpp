#include "searchd_controller.h"

#include "config/search_settings.h"
#include "search1_interface.h"
#include "searchd/search1_dbus_types.h"
#include "searchd/settings_route_catalog.h"

#include <QChar>
#include <QDBusError>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QSet>
#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <memory>
#include <mutex>
#include <utility>

namespace HyprShelld {
namespace {

const QString serviceName = QStringLiteral("org.hyprshelld.Search1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Search1");

constexpr int callTimeoutMilliseconds = 5000;
constexpr int queryDebounceMilliseconds = 60;
constexpr uint compactApplicationLimit = 12;
constexpr uint compactFilesystemLimit = 12;
constexpr uint fullFilesystemLimit = 64;
constexpr uint fullSettingsLimit = Searchd::maximumSettingsRouteResults;
constexpr qsizetype maximumQueryCodeUnits = 256;
constexpr qsizetype maximumNormalizedQueryScalars = 64;
constexpr qsizetype maximumResultIdCodeUnits = 128;
constexpr qsizetype maximumTitleCodeUnits = 512;
constexpr qsizetype maximumSubtitleCodeUnits = 4096;
constexpr qsizetype maximumExcerptCodeUnits = 240;
constexpr qsizetype maximumIconNameCodeUnits = 512;
constexpr qsizetype maximumActivationTokenCodeUnits = 4096;

enum class QuerySurface : std::uint8_t {
  Full,
  Compact,
};

[[nodiscard]] bool validSource(const QStringView source) {
  return source == u"applications" || source == u"files" ||
         source == u"folders" || source == u"settings" || source == u"web";
}

[[nodiscard]] bool validDisplayText(const QStringView value,
                                    const qsizetype maximumCodeUnits,
                                    const bool allowEmpty) {
  if ((!allowEmpty && value.isEmpty()) || value.size() > maximumCodeUnits)
    return false;
  for (qsizetype index = 0; index < value.size(); ++index) {
    char32_t scalar = value.at(index).unicode();
    if (value.at(index).isHighSurrogate()) {
      if (index + 1 >= value.size() || !value.at(index + 1).isLowSurrogate())
        return false;
      const auto high = value.at(index++);
      scalar = QChar::surrogateToUcs4(high, value.at(index));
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

[[nodiscard]] bool validQuery(const QStringView query) {
  return validDisplayText(query, maximumQueryCodeUnits, false) &&
         !query.trimmed().isEmpty() &&
         query.toString()
                 .normalized(QString::NormalizationForm_KC)
                 .toCaseFolded()
                 .normalized(QString::NormalizationForm_KC)
                 .toUcs4()
                 .size() <= maximumNormalizedQueryScalars;
}

[[nodiscard]] bool validOpaqueCapabilityId(const QStringView value) {
  if (value.isEmpty() || value.size() > maximumResultIdCodeUnits)
    return false;
  return std::ranges::all_of(value, [](const QChar character) {
    const auto scalar = character.unicode();
    return (scalar >= u'a' && scalar <= u'z') ||
           (scalar >= u'A' && scalar <= u'Z') ||
           (scalar >= u'0' && scalar <= u'9') || scalar == u'-' ||
           scalar == u'_' || scalar == u'.' || scalar == u'~';
  });
}

[[nodiscard]] bool validSettingsQuery(const QStringView query) {
  return query.isEmpty() || validQuery(query);
}

[[nodiscard]] bool validFilesystemQuery(const QStringView query) {
  return query.isEmpty() || validQuery(query);
}

[[nodiscard]] bool fullSourceBrowsesBlank(const QStringView source) {
  return source == u"files" || source == u"folders" || source == u"settings";
}

[[nodiscard]] bool safeIconName(const QStringView iconName) {
  return validDisplayText(iconName, maximumIconNameCodeUnits, true) &&
         !iconName.contains(u'/') && !iconName.contains(u'\\') &&
         !iconName.contains(u':');
}

[[nodiscard]] bool usableApplicationState(const QStringView status,
                                          const qulonglong generation) {
  return (status == u"ready" || status == u"degraded") && generation != 0;
}

[[nodiscard]] bool queryableFilesystemState(const QStringView status,
                                            const qulonglong generation) {
  return (status == u"ready" || status == u"changes-delayed" ||
          status == u"partial" || status == u"updating" ||
          status == u"failed") &&
         generation != 0;
}

[[nodiscard]] bool validApplicationState(const QStringView status,
                                         const qulonglong generation,
                                         const QStringView errorCode) {
  static const QSet<QString> statuses{
      QStringLiteral("initializing"), QStringLiteral("ready"),
      QStringLiteral("degraded"), QStringLiteral("unavailable")};
  static const QSet<QString> errors{
      QStringLiteral("none"), QStringLiteral("source-unavailable"),
      QStringLiteral("invalid-catalog"), QStringLiteral("generation-exhausted"),
      QStringLiteral("monitor-unavailable")};
  if (!statuses.contains(status.toString()) ||
      !errors.contains(errorCode.toString())) {
    return false;
  }
  return usableApplicationState(status, generation) == (generation != 0) &&
         (status != u"ready" || errorCode == u"none");
}

[[nodiscard]] bool validFilesystemState(const QStringView status,
                                        const qulonglong generation,
                                        const QStringView errorCode) {
  static const QSet<QString> statuses{
      QStringLiteral("off"),      QStringLiteral("needs-folders"),
      QStringLiteral("building"), QStringLiteral("ready"),
      QStringLiteral("updating"), QStringLiteral("changes-delayed"),
      QStringLiteral("partial"),  QStringLiteral("failed"),
      QStringLiteral("deleting"), QStringLiteral("unavailable")};
  static const QSet<QString> errorCodes{
      QStringLiteral("none"),
      QStringLiteral("invalid-policy"),
      QStringLiteral("database-location-rejected"),
      QStringLiteral("filesystem-capability-unavailable"),
      QStringLiteral("resource-limit-reached"),
      QStringLiteral("storage-failure"),
      QStringLiteral("database-failure"),
      QStringLiteral("generation-exhausted"),
      QStringLiteral("cancelled"),
      QStringLiteral("configuration-unavailable"),
      QStringLiteral("no-accepted-roots"),
      QStringLiteral("index-deleted"),
      QStringLiteral("service-unavailable")};
  return statuses.contains(status.toString()) &&
         errorCodes.contains(errorCode.toString()) &&
         (generation == 0 || queryableFilesystemState(status, generation));
}

[[nodiscard]] bool
validFilesystemSkippedCounts(const Search1::FilesystemSkippedCounts &counts) {
  static const QSet<QString> expectedCodes{
      QStringLiteral("invalid-roots"),
      QStringLiteral("duplicate-roots"),
      QStringLiteral("unsupported-filesystem-roots"),
      QStringLiteral("hidden-entries"),
      QStringLiteral("symbolic-links"),
      QStringLiteral("rejected-symlink-targets"),
      QStringLiteral("mount-boundaries"),
      QStringLiteral("unsupported-filesystem-entries"),
      QStringLiteral("special-entries"),
      QStringLiteral("invalid-names"),
      QStringLiteral("invalid-attributes"),
      QStringLiteral("excluded-entries"),
      QStringLiteral("over-depth-limit"),
      QStringLiteral("over-path-limit"),
      QStringLiteral("access-failures"),
      QStringLiteral("loops"),
      QStringLiteral("duplicate-directory-targets"),
      QStringLiteral("entry-limit"),
      QStringLiteral("extraction-unsupported-types"),
      QStringLiteral("extraction-source-disabled"),
      QStringLiteral("extraction-size-limit-exceeded"),
      QStringLiteral("extraction-encrypted-documents"),
      QStringLiteral("extraction-changed-files"),
      QStringLiteral("extraction-resource-limits"),
      QStringLiteral("extraction-failures"),
      QStringLiteral("extraction-time-budget-exceeded"),
      QStringLiteral("media-unsupported-types"),
      QStringLiteral("media-size-limit-exceeded"),
      QStringLiteral("media-time-budget-exceeded"),
      QStringLiteral("media-resource-limits"),
      QStringLiteral("media-failures"),
      QStringLiteral("xattr-unsupported-filesystems"),
      QStringLiteral("xattr-access-failures"),
      QStringLiteral("xattr-invalid-text-values"),
      QStringLiteral("xattr-resource-limits"),
      QStringLiteral("xattr-time-budget-exceeded"),
      QStringLiteral("xattr-failures")};
  if (counts.size() != expectedCodes.size())
    return false;
  QSet<QString> actualCodes;
  actualCodes.reserve(counts.size());
  for (const auto &count : counts) {
    if (!expectedCodes.contains(count.code) || actualCodes.contains(count.code))
      return false;
    actualCodes.insert(count.code);
  }
  return actualCodes == expectedCodes;
}

[[nodiscard]] QVariantList
filesystemSkippedCountsForQml(const Search1::FilesystemSkippedCounts &counts) {
  QVariantList projected;
  projected.reserve(counts.size());
  for (const auto &count : counts) {
    projected.append(QVariantMap{{QStringLiteral("code"), count.code},
                                 {QStringLiteral("count"), count.count}});
  }
  return projected;
}

[[nodiscard]] bool
validFilesystemRootHealth(const Search1::FilesystemRootHealthRows &rows) {
  static const QSet<QString> statuses{
      QStringLiteral("ready"),
      QStringLiteral("partial"),
      QStringLiteral("invalid-root"),
      QStringLiteral("duplicate-root"),
      QStringLiteral("unsupported-filesystem"),
      QStringLiteral("watch-unavailable"),
      QStringLiteral("resource-limit"),
  };
  if (rows.size() > SearchSettings::maximumFilesystemRoots)
    return false;
  QSet<uint> configuredRootIndices;
  configuredRootIndices.reserve(rows.size());
  for (const auto &row : rows) {
    if (row.configuredRootIndex >=
            static_cast<uint>(SearchSettings::maximumFilesystemRoots) ||
        !statuses.contains(row.status) ||
        configuredRootIndices.contains(row.configuredRootIndex)) {
      return false;
    }
    configuredRootIndices.insert(row.configuredRootIndex);
  }
  return true;
}

[[nodiscard]] QVariantList
filesystemRootHealthForQml(const Search1::FilesystemRootHealthRows &rows) {
  QVariantList projected;
  projected.reserve(rows.size());
  for (const auto &row : rows) {
    projected.append(QVariantMap{
        {QStringLiteral("configuredRootIndex"), row.configuredRootIndex},
        {QStringLiteral("status"), row.status},
        {QStringLiteral("indexedFiles"), row.indexedFiles},
        {QStringLiteral("indexedFolders"), row.indexedFolders},
        {QStringLiteral("watchedDirectories"), row.watchedDirectories}});
  }
  return projected;
}

[[nodiscard]] bool
validApplicationRow(const Search1::ApplicationQueryRow &row) {
  static const QSet<QString> matchClasses{
      QStringLiteral("exact-name"),
      QStringLiteral("name-prefix"),
      QStringLiteral("name-word-prefix"),
      QStringLiteral("name-substring"),
      QStringLiteral("generic-or-keyword-prefix"),
      QStringLiteral("generic-or-keyword-substring"),
      QStringLiteral("ordered-subsequence")};
  static const QSet<QString> matchFields{QStringLiteral("name"),
                                         QStringLiteral("generic-name"),
                                         QStringLiteral("keyword")};
  return validDisplayText(row.desktopId, 512, false) &&
         validDisplayText(row.name, maximumTitleCodeUnits, false) &&
         validDisplayText(row.genericName, 512, true) &&
         validDisplayText(row.comment, 2048, true) &&
         safeIconName(row.iconName) && matchClasses.contains(row.matchClass) &&
         matchFields.contains(row.matchField);
}

[[nodiscard]] bool validFilesystemRow(const Search1::FilesystemResultRow &row,
                                      const QStringView expectedKind) {
  static const QSet<QString> matchFields{
      QStringLiteral("basename"),
      QStringLiteral("relative-parent"),
      QStringLiteral("text-markup-content"),
      QStringLiteral("source-code-content"),
      QStringLiteral("document-content"),
      QStringLiteral("document-title"),
      QStringLiteral("document-author"),
      QStringLiteral("document-subject"),
      QStringLiteral("document-keywords"),
      QStringLiteral("media-metadata"),
      QStringLiteral("embedded-location"),
      QStringLiteral("user-extended-attribute")};
  const auto extractedMatch =
      row.matchField != QStringLiteral("basename") &&
      row.matchField != QStringLiteral("relative-parent");
  return row.kind == expectedKind && validOpaqueCapabilityId(row.resultId) &&
         validDisplayText(row.name, maximumTitleCodeUnits, false) &&
         validDisplayText(row.displayLocation, maximumSubtitleCodeUnits,
                          false) &&
         validDisplayText(row.relativeParent, maximumSubtitleCodeUnits, true) &&
         matchFields.contains(row.matchField) &&
         validDisplayText(row.excerpt, maximumExcerptCodeUnits, true) &&
         (row.kind != QStringLiteral("folder") || !extractedMatch) &&
         (row.kind != QStringLiteral("folder") || row.sizeBytes == 0) &&
         (extractedMatch || row.excerpt.isEmpty()) && row.sizeBytes >= 0 &&
         row.modificationTimeNanoseconds >= 0;
}

[[nodiscard]] QString filesystemMatchBadge(const QStringView matchField,
                                           const bool folder) {
  if (matchField == u"text-markup-content")
    return SearchdController::tr("Text");
  if (matchField == u"source-code-content")
    return SearchdController::tr("Source");
  if (matchField == u"document-content")
    return SearchdController::tr("Document");
  if (matchField == u"document-title")
    return SearchdController::tr("Title");
  if (matchField == u"document-author")
    return SearchdController::tr("Author");
  if (matchField == u"document-subject")
    return SearchdController::tr("Subject");
  if (matchField == u"document-keywords")
    return SearchdController::tr("Keywords");
  if (matchField == u"media-metadata")
    return SearchdController::tr("Media");
  if (matchField == u"embedded-location")
    return SearchdController::tr("Location");
  if (matchField == u"user-extended-attribute")
    return SearchdController::tr("Metadata");
  return folder ? SearchdController::tr("Folder")
                : SearchdController::tr("File");
}

[[nodiscard]] bool validFilesystemQueryStatus(const QStringView status) {
  return status == u"complete" || status == u"truncated" ||
         status == u"partial" || status == u"partial-truncated";
}

[[nodiscard]] QString filesystemQueryNotice(const QStringView status,
                                            const QStringView kind) {
  if (status == u"complete")
    return {};
  const auto noun = kind == u"file" ? SearchdController::tr("file")
                                    : SearchdController::tr("folder");
  if (status == u"partial-truncated") {
    return SearchdController::tr(
               "Some indexed %1s and additional matches are unavailable.")
        .arg(noun);
  }
  if (status == u"partial") {
    return SearchdController::tr("Some indexed %1s are unavailable.").arg(noun);
  }
  return SearchdController::tr(
             "More %1 matches exist than can be shown safely.")
      .arg(noun);
}

[[nodiscard]] bool validSettingsRow(const Search1::SettingsResultRow &row) {
  static const QSet<QString> matchClasses{
      QStringLiteral("exact-title"),
      QStringLiteral("title-prefix"),
      QStringLiteral("title-word-prefix"),
      QStringLiteral("title-substring"),
      QStringLiteral("keyword-exact"),
      QStringLiteral("keyword-prefix"),
      QStringLiteral("keyword-substring"),
      QStringLiteral("subtitle-word-prefix"),
      QStringLiteral("subtitle-substring"),
      QStringLiteral("route-id-prefix"),
      QStringLiteral("route-id-substring"),
      QStringLiteral("ordered-subsequence"),
      QStringLiteral("browse")};
  static const QSet<QString> matchFields{
      QStringLiteral("title"), QStringLiteral("keyword"),
      QStringLiteral("subtitle"), QStringLiteral("route-id"),
      QStringLiteral("none")};
  return validOpaqueCapabilityId(row.resultId) &&
         validDisplayText(row.title, maximumTitleCodeUnits, false) &&
         validDisplayText(row.subtitle, maximumSubtitleCodeUnits, true) &&
         safeIconName(row.iconName) && matchClasses.contains(row.matchClass) &&
         matchFields.contains(row.matchField) &&
         ((row.matchClass == QStringLiteral("browse")) ==
          (row.matchField == QStringLiteral("none")));
}

[[nodiscard]] QString webEngineDisplayName(const QStringView engine) {
  if (engine == u"duckduckgo")
    return SearchdController::tr("DuckDuckGo");
  if (engine == u"google")
    return SearchdController::tr("Google");
  if (engine == u"bing")
    return SearchdController::tr("Microsoft Bing");
  if (engine == u"brave")
    return SearchdController::tr("Brave Search");
  if (engine == u"startpage")
    return SearchdController::tr("Startpage");
  if (engine == u"ecosia")
    return SearchdController::tr("Ecosia");
  if (engine == u"yahoo")
    return SearchdController::tr("Yahoo");
  if (engine == u"qwant")
    return SearchdController::tr("Qwant");
  if (engine == u"kagi")
    return SearchdController::tr("Kagi");
  if (engine == u"mojeek")
    return SearchdController::tr("Mojeek");
  return {};
}

[[nodiscard]] QString queryErrorMessage(const QDBusError &error,
                                        const QStringView provider) {
  if (error.name() ==
      QStringLiteral("org.hyprshelld.Search1.Error.RequestCanceled")) {
    return {};
  }
  if (provider == u"applications")
    return SearchdController::tr("Applications could not be searched safely.");
  if (provider == u"files")
    return SearchdController::tr("Files could not be searched safely.");
  if (provider == u"folders")
    return SearchdController::tr("Folders could not be searched safely.");
  if (provider == u"settings")
    return SearchdController::tr("Settings could not be searched safely.");
  return SearchdController::tr("This source could not be searched safely.");
}

[[nodiscard]] QString normalizedActivationStatus(const QStringView provider,
                                                 const QString &status) {
  static const QSet<QString> applicationStatuses{
      QStringLiteral("accepted"),
      QStringLiteral("catalog-unavailable"),
      QStringLiteral("stale-catalog"),
      QStringLiteral("entry-unavailable"),
      QStringLiteral("action-unavailable"),
      QStringLiteral("terminal-unavailable"),
      QStringLiteral("activation-context-unavailable"),
      QStringLiteral("launch-rejected")};
  static const QSet<QString> filesystemStatuses{
      QStringLiteral("accepted"),
      QStringLiteral("result-unavailable"),
      QStringLiteral("entry-unavailable"),
      QStringLiteral("root-unavailable"),
      QStringLiteral("policy-rejected"),
      QStringLiteral("filesystem-capability-unavailable"),
      QStringLiteral("handler-unavailable"),
      QStringLiteral("rejected")};
  static const QSet<QString> settingsStatuses{
      QStringLiteral("accepted"), QStringLiteral("result-unavailable"),
      QStringLiteral("handler-unavailable"), QStringLiteral("rejected")};
  static const QSet<QString> webStatuses{
      QStringLiteral("accepted"),
      QStringLiteral("configuration-unavailable"),
      QStringLiteral("disabled"),
      QStringLiteral("provider-mismatch"),
      QStringLiteral("configuration-changed"),
      QStringLiteral("handler-unavailable"),
      QStringLiteral("rejected")};
  const QSet<QString> *allowed = &webStatuses;
  if (provider == u"application")
    allowed = &applicationStatuses;
  else if (provider == u"file" || provider == u"folder")
    allowed = &filesystemStatuses;
  else if (provider == u"settings")
    allowed = &settingsStatuses;
  return allowed->contains(status) ? status
                                   : QStringLiteral("invalid-response");
}

[[nodiscard]] QString activationErrorMessage(const QStringView kind,
                                             const QStringView status) {
  if (status == u"idle" || status == u"pending" || status == u"accepted")
    return {};
  if (status == u"activation-pending") {
    return SearchdController::tr(
        "Another result is still opening. Wait a moment and try again.");
  }
  if (status == u"service-unavailable") {
    return SearchdController::tr(
        "Searchd became unavailable before this result could be opened.");
  }
  if (status == u"invalid-response") {
    return SearchdController::tr(
        "Searchd returned an invalid activation response.");
  }
  if (status == u"handler-unavailable") {
    return kind == u"web"
               ? SearchdController::tr(
                     "No safe default browser is available for Web search.")
               : SearchdController::tr("No safe default application is "
                                       "available for this result.");
  }
  if (status == u"stale-catalog" || status == u"configuration-changed" ||
      status == u"provider-mismatch" || status == u"policy-rejected" ||
      status == u"filesystem-capability-unavailable") {
    return SearchdController::tr("This result changed before it could be "
                                 "opened. Search again and retry.");
  }
  if (status == u"entry-unavailable" || status == u"root-unavailable" ||
      status == u"result-unavailable" || status == u"action-unavailable") {
    return SearchdController::tr(
        "This result is no longer available. Search again and retry.");
  }
  if (status == u"catalog-unavailable" ||
      status == u"configuration-unavailable" || status == u"disabled") {
    return SearchdController::tr(
        "This search source is unavailable right now.");
  }
  if (status == u"terminal-unavailable") {
    return SearchdController::tr(
        "A terminal application is required but is unavailable.");
  }
  if (status == u"activation-context-unavailable") {
    return SearchdController::tr(
        "The desktop could not provide a safe activation context.");
  }
  if (status == u"launch-rejected" || status == u"rejected") {
    return SearchdController::tr("This result could not be opened.");
  }
  return SearchdController::tr("This result could not be opened safely.");
}

void registerSearchTypes() {
  static std::once_flag once;
  std::call_once(once, [] {
    qDBusRegisterMetaType<Search1::ApplicationRow>();
    qDBusRegisterMetaType<Search1::ApplicationRows>();
    qDBusRegisterMetaType<Search1::ApplicationQueryRow>();
    qDBusRegisterMetaType<Search1::ApplicationQueryRows>();
    qDBusRegisterMetaType<Search1::ApplicationActionRow>();
    qDBusRegisterMetaType<Search1::ApplicationActionRows>();
    qDBusRegisterMetaType<Search1::FilesystemSkippedCount>();
    qDBusRegisterMetaType<Search1::FilesystemSkippedCounts>();
    qDBusRegisterMetaType<Search1::FilesystemRootHealthRow>();
    qDBusRegisterMetaType<Search1::FilesystemRootHealthRows>();
    qDBusRegisterMetaType<Search1::FilesystemResultRow>();
    qDBusRegisterMetaType<Search1::FilesystemResultRows>();
    qDBusRegisterMetaType<Search1::FilesystemActionRow>();
    qDBusRegisterMetaType<Search1::FilesystemActionRows>();
    qDBusRegisterMetaType<Search1::SettingsResultRow>();
    qDBusRegisterMetaType<Search1::SettingsResultRows>();
  });
}

[[nodiscard]] QString nextOpaqueId() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

} // namespace

class SearchdControllerPrivate final {
public:
  struct ApplicationCapability final {
    QuerySurface surface = QuerySurface::Compact;
    quint64 ownerEpoch = 0;
    QString resultId;
    QString desktopId;
    qulonglong generation = 0;
  };

  struct FilesystemCapability final {
    QuerySurface surface = QuerySurface::Compact;
    quint64 ownerEpoch = 0;
    QString requestId;
    QString resultId;
    QString kind;
    qulonglong configRevision = 0;
    qulonglong generation = 0;
  };

  struct SettingsCapability final {
    QuerySurface surface = QuerySurface::Full;
    quint64 ownerEpoch = 0;
    QString requestId;
    QString resultId;
  };

  struct WebCapability final {
    QuerySurface surface = QuerySurface::Compact;
    quint64 ownerEpoch = 0;
    QString resultId;
    QString engine;
    QString query;
    qulonglong configRevision = 0;
  };

  SearchdControllerPrivate(SearchdController *controller,
                           QDBusConnection connection)
      : q(controller), connection(std::move(connection)) {
    registerSearchTypes();
    interface = new OrgHyprshelldSearch1Interface(serviceName, objectPath,
                                                  this->connection, q);
    interface->setTimeout(callTimeoutMilliseconds);

    serviceWatcher =
        new QDBusServiceWatcher(serviceName, this->connection,
                                QDBusServiceWatcher::WatchForOwnerChange, q);
    QObject::connect(serviceWatcher, &QDBusServiceWatcher::serviceOwnerChanged,
                     q,
                     [this](const QString &, const QString &, const QString &) {
                       serviceOwnerChanged();
                     });

    QObject::connect(
        interface, &OrgHyprshelldSearch1Interface::ApplicationCatalogChanged, q,
        [this](const QString &status, const qulonglong generation,
               const QString &errorCode) {
          applyApplicationState(status, generation, errorCode);
        });
    QObject::connect(
        interface, &OrgHyprshelldSearch1Interface::FilesystemIndexChanged, q,
        [this](const QString &status, const qulonglong configRevision,
               const qulonglong generation, const qulonglong indexedFiles,
               const qulonglong indexedFolders,
               const qulonglong indexedContentFiles,
               const qulonglong indexedMetadataFiles,
               const qulonglong indexSizeBytes,
               const qlonglong lastSuccessMilliseconds,
               const Search1::FilesystemSkippedCounts &skippedCounts,
               const Search1::FilesystemRootHealthRows &rootHealth,
               const QString &errorCode) {
          applyFilesystemState(
              status, configRevision, generation, indexedFiles, indexedFolders,
              indexedContentFiles, indexedMetadataFiles, indexSizeBytes,
              lastSuccessMilliseconds, skippedCounts, rootHealth, errorCode);
        });
    QObject::connect(interface,
                     &OrgHyprshelldSearch1Interface::WebSearchChanged, q,
                     [this](const QString &status, const bool enabled,
                            const QString &engine, const qulonglong revision) {
                       applyWebState(status, enabled, engine, revision);
                     });

    fullDebounce = new QTimer(q);
    fullDebounce->setSingleShot(true);
    fullDebounce->setInterval(queryDebounceMilliseconds);
    QObject::connect(fullDebounce, &QTimer::timeout, q,
                     [this] { startFullQuery(); });

    compactDebounce = new QTimer(q);
    compactDebounce->setSingleShot(true);
    compactDebounce->setInterval(queryDebounceMilliseconds);
    QObject::connect(compactDebounce, &QTimer::timeout, q,
                     [this] { startCompactQuery(); });

    refreshStates();
  }

  SearchdController *q = nullptr;
  QDBusConnection connection;
  OrgHyprshelldSearch1Interface *interface = nullptr;
  QDBusServiceWatcher *serviceWatcher = nullptr;
  QTimer *fullDebounce = nullptr;
  QTimer *compactDebounce = nullptr;

  bool sessionActive = false;
  bool applicationResultsEnabled = true;
  bool applicationRefreshPending = false;
  quint64 ownerEpoch = 0;
  quint64 stateSerial = 0;
  quint64 fullSerial = 0;
  quint64 compactSerial = 0;
  quint64 activationSerial = 0;
  quint64 maintenanceSerial = 0;
  quint64 requestSequence = 0;

  QString selectedFullSource = QStringLiteral("applications");
  QString fullQuery;
  QString selectedFullResult;
  QString compactQuery;
  QString selectedCompactResult;
  QString selectedCompactKind;

  QString applicationStatus = QStringLiteral("initializing");
  QString applicationErrorCode = QStringLiteral("none");
  qulonglong applicationGeneration = 0;
  QString filesystemStatus = QStringLiteral("off");
  QString filesystemErrorCode;
  qulonglong filesystemConfigRevision = 0;
  qulonglong filesystemGeneration = 0;
  qulonglong filesystemIndexedFiles = 0;
  qulonglong filesystemIndexedFolders = 0;
  qulonglong filesystemIndexedContentFiles = 0;
  qulonglong filesystemIndexedMetadataFiles = 0;
  qulonglong filesystemIndexSizeBytes = 0;
  qlonglong filesystemLastSuccessMilliseconds = -1;
  QVariantList filesystemSkippedCounts;
  QVariantList filesystemRootHealth;
  QString settingsStatus = QStringLiteral("ready");
  QString webStatus = QStringLiteral("unavailable");
  bool webEnabled = false;
  QString webEngine;
  qulonglong webConfigRevision = 0;

  QString activeFullRequestId;
  QString activeCompactRequestId;
  bool fullFilePending = false;
  bool fullFolderPending = false;
  bool fullSettingsPending = false;
  bool fullWebPending = false;
  bool compactApplicationPending = false;
  bool compactFilePending = false;
  bool compactFolderPending = false;
  bool compactWebPending = false;
  QString fullFileError;
  QString fullFolderError;
  QString fullSettingsError;
  QString fullWebError;
  QString compactApplicationError;
  QString compactFileError;
  QString compactFolderError;
  QString compactWebError;
  QString activationPendingResultId;
  QuerySurface activationPendingSurface = QuerySurface::Compact;
  QString activationPendingKind;
  QString activationPendingAction;
  QString fullActivationStatus = QStringLiteral("idle");
  QString fullActivationError;
  QString compactActivationStatus = QStringLiteral("idle");
  QString compactActivationError;
  bool filesystemMaintenancePending = false;
  QString filesystemMaintenanceAction;
  QString filesystemMaintenanceStatus = QStringLiteral("idle");
  QString filesystemMaintenanceError;

  QHash<QString, ApplicationCapability> applicationCapabilities;
  QHash<QString, FilesystemCapability> filesystemCapabilities;
  QHash<QString, SettingsCapability> settingsCapabilities;
  QHash<QString, WebCapability> webCapabilities;

  [[nodiscard]] QString requestId(const QStringView surface) {
    return QStringLiteral("surface-%1-%2")
        .arg(surface.toString())
        .arg(++requestSequence);
  }

  [[nodiscard]] QString &activationStatus(const QuerySurface surface) {
    return surface == QuerySurface::Full ? fullActivationStatus
                                         : compactActivationStatus;
  }

  [[nodiscard]] QString &activationError(const QuerySurface surface) {
    return surface == QuerySurface::Full ? fullActivationError
                                         : compactActivationError;
  }

  void setActivationState(const QuerySurface surface, const QString &status,
                          const QStringView kind) {
    auto &currentStatus = activationStatus(surface);
    auto &currentError = activationError(surface);
    const auto nextError = activationErrorMessage(kind, status);
    if (currentStatus == status && currentError == nextError)
      return;
    currentStatus = status;
    currentError = nextError;
    emit q->activationStateChanged();
  }

  void clearActivationState(const QuerySurface surface) {
    if (!activationPendingResultId.isEmpty() &&
        activationPendingSurface == surface) {
      return;
    }
    setActivationState(surface, QStringLiteral("idle"), {});
  }

  void clearAllActivationState() {
    const auto changed = fullActivationStatus != QStringLiteral("idle") ||
                         !fullActivationError.isEmpty() ||
                         compactActivationStatus != QStringLiteral("idle") ||
                         !compactActivationError.isEmpty();
    fullActivationStatus = QStringLiteral("idle");
    fullActivationError.clear();
    compactActivationStatus = QStringLiteral("idle");
    compactActivationError.clear();
    if (changed)
      emit q->activationStateChanged();
  }

  void reportActivationFailure(const QuerySurface surface,
                               const QString &resultId, const QString &kind,
                               const QString &actionId, const QString &status) {
    setActivationState(surface, status, kind);
    emit q->activationFailed(resultId, kind, actionId, status);
  }

  void beginActivation(const QuerySurface surface, const QString &resultId,
                       const QString &kind, const QString &actionId) {
    activationPendingResultId = resultId;
    activationPendingSurface = surface;
    activationPendingKind = kind;
    activationPendingAction = actionId;
    setActivationState(surface, QStringLiteral("pending"), kind);
  }

  void finishActivation(const QuerySurface surface, const QString &resultId,
                        const QString &kind, const QString &actionId,
                        const QString &status) {
    activationPendingResultId.clear();
    activationPendingKind.clear();
    activationPendingAction.clear();
    if (status == QStringLiteral("accepted")) {
      setActivationState(surface, status, kind);
      emit q->activationAccepted(resultId, kind, actionId);
      return;
    }
    reportActivationFailure(surface, resultId, kind, actionId, status);
  }

  [[nodiscard]] QuerySurface
  surfaceForUnknownActivation(const QString &resultId,
                              const QStringView kind) const {
    if (kind == u"application")
      return QuerySurface::Compact;
    if (kind == u"settings")
      return QuerySurface::Full;
    if (selectedFullResult == resultId)
      return QuerySurface::Full;
    if (selectedCompactResult == resultId)
      return QuerySurface::Compact;
    if ((kind == u"file" && q->fullFileModel_.indexOfResultId(resultId) >= 0) ||
        (kind == u"folder" &&
         q->fullFolderModel_.indexOfResultId(resultId) >= 0) ||
        (kind == u"web" && q->fullWebModel_.indexOfResultId(resultId) >= 0)) {
      return QuerySurface::Full;
    }
    const auto fullSourceForKind = kind == u"file" ? QStringLiteral("files")
                                   : kind == u"folder"
                                       ? QStringLiteral("folders")
                                   : kind == u"web" ? QStringLiteral("web")
                                                    : QString();
    return !fullSourceForKind.isEmpty() &&
                   selectedFullSource == fullSourceForKind
               ? QuerySurface::Full
               : QuerySurface::Compact;
  }

  void clearCapabilities(const QuerySurface surface) {
    for (auto iterator = applicationCapabilities.begin();
         iterator != applicationCapabilities.end();) {
      iterator = iterator->surface == surface
                     ? applicationCapabilities.erase(iterator)
                     : std::next(iterator);
    }
    for (auto iterator = filesystemCapabilities.begin();
         iterator != filesystemCapabilities.end();) {
      iterator = iterator->surface == surface
                     ? filesystemCapabilities.erase(iterator)
                     : std::next(iterator);
    }
    for (auto iterator = settingsCapabilities.begin();
         iterator != settingsCapabilities.end();) {
      iterator = iterator->surface == surface
                     ? settingsCapabilities.erase(iterator)
                     : std::next(iterator);
    }
    for (auto iterator = webCapabilities.begin();
         iterator != webCapabilities.end();) {
      iterator = iterator->surface == surface ? webCapabilities.erase(iterator)
                                              : std::next(iterator);
    }
  }

  void cancelRequest(QString &requestId) {
    if (!requestId.isEmpty()) {
      interface->CancelQuery(requestId);
      requestId.clear();
    }
  }

  void clearFullProjection() {
    cancelRequest(activeFullRequestId);
    ++fullSerial;
    fullFilePending = false;
    fullFolderPending = false;
    fullSettingsPending = false;
    fullWebPending = false;
    fullFileError.clear();
    fullFolderError.clear();
    fullSettingsError.clear();
    fullWebError.clear();
    q->fullFileModel_.clear();
    q->fullFolderModel_.clear();
    q->fullSettingsModel_.clear();
    q->fullWebModel_.clear();
    selectedFullResult.clear();
    clearCapabilities(QuerySurface::Full);
    clearActivationState(QuerySurface::Full);
  }

  void clearCompactProjection() {
    cancelRequest(activeCompactRequestId);
    ++compactSerial;
    compactApplicationPending = false;
    compactFilePending = false;
    compactFolderPending = false;
    compactWebPending = false;
    compactApplicationError.clear();
    compactFileError.clear();
    compactFolderError.clear();
    compactWebError.clear();
    q->compactApplicationModel_.clear();
    q->compactFileModel_.clear();
    q->compactFolderModel_.clear();
    q->compactWebModel_.clear();
    selectedCompactResult.clear();
    selectedCompactKind.clear();
    clearCapabilities(QuerySurface::Compact);
    clearActivationState(QuerySurface::Compact);
  }

  void serviceOwnerChanged() {
    const auto pendingResultId = activationPendingResultId;
    const auto pendingSurface = activationPendingSurface;
    const auto pendingKind = activationPendingKind;
    const auto pendingAction = activationPendingAction;
    ++ownerEpoch;
    applicationRefreshPending = false;
    ++stateSerial;
    fullDebounce->stop();
    compactDebounce->stop();
    clearFullProjection();
    clearCompactProjection();
    applicationStatus = QStringLiteral("initializing");
    applicationErrorCode = QStringLiteral("none");
    applicationGeneration = 0;
    filesystemStatus = QStringLiteral("off");
    filesystemErrorCode.clear();
    filesystemConfigRevision = 0;
    filesystemGeneration = 0;
    filesystemIndexedFiles = 0;
    filesystemIndexedFolders = 0;
    filesystemIndexedContentFiles = 0;
    filesystemIndexedMetadataFiles = 0;
    filesystemIndexSizeBytes = 0;
    filesystemLastSuccessMilliseconds = -1;
    filesystemSkippedCounts.clear();
    filesystemRootHealth.clear();
    settingsStatus = QStringLiteral("ready");
    webStatus = QStringLiteral("unavailable");
    webEnabled = false;
    webEngine.clear();
    webConfigRevision = 0;
    if (!activationPendingResultId.isEmpty()) {
      ++activationSerial;
      activationPendingResultId.clear();
      activationPendingKind.clear();
      activationPendingAction.clear();
      reportActivationFailure(pendingSurface, pendingResultId, pendingKind,
                              pendingAction,
                              QStringLiteral("service-unavailable"));
    }
    ++maintenanceSerial;
    const auto maintenanceWasPending = filesystemMaintenancePending;
    const auto maintenanceChanged =
        maintenanceWasPending || !filesystemMaintenanceAction.isEmpty() ||
        filesystemMaintenanceStatus != QStringLiteral("idle") ||
        !filesystemMaintenanceError.isEmpty();
    filesystemMaintenancePending = false;
    if (maintenanceWasPending) {
      filesystemMaintenanceStatus = QStringLiteral("service-unavailable");
      filesystemMaintenanceError = SearchdController::tr(
          "The filesystem search service became unavailable.");
    } else {
      filesystemMaintenanceAction.clear();
      filesystemMaintenanceStatus = QStringLiteral("idle");
      filesystemMaintenanceError.clear();
    }
    if (maintenanceChanged)
      emit q->filesystemMaintenanceChanged();
    emit q->fullStateChanged();
    emit q->compactStateChanged();
    emit q->providerStateChanged();
    refreshStates();
  }

  void applyApplicationState(const QString &status, const qulonglong generation,
                             const QString &errorCode) {
    const auto previousGeneration = applicationGeneration;
    if (!validApplicationState(status, generation, errorCode)) {
      applicationStatus = QStringLiteral("unavailable");
      applicationErrorCode = QStringLiteral("invalid-state");
      applicationGeneration = 0;
    } else {
      applicationStatus = status;
      applicationErrorCode = errorCode;
      applicationGeneration = generation;
    }
    if (previousGeneration != applicationGeneration ||
        !usableApplicationState(applicationStatus, applicationGeneration)) {
      for (auto iterator = applicationCapabilities.begin();
           iterator != applicationCapabilities.end();) {
        iterator = iterator->surface == QuerySurface::Compact
                       ? applicationCapabilities.erase(iterator)
                       : std::next(iterator);
      }
      q->compactApplicationModel_.clear();
      if (selectedCompactKind == QStringLiteral("application")) {
        selectedCompactResult.clear();
        selectedCompactKind.clear();
      }
      compactApplicationPending = false;
      emit q->compactStateChanged();
    }
    emit q->providerStateChanged();
    if (sessionActive && applicationResultsEnabled &&
        !compactQuery.trimmed().isEmpty())
      compactDebounce->start();
  }

  void applyFilesystemState(
      const QString &status, const qulonglong configRevision,
      const qulonglong generation, const qulonglong indexedFiles,
      const qulonglong indexedFolders, const qulonglong indexedContentFiles,
      const qulonglong indexedMetadataFiles, const qulonglong indexSizeBytes,
      const qlonglong lastSuccessMilliseconds,
      const Search1::FilesystemSkippedCounts &skipped,
      const Search1::FilesystemRootHealthRows &rootHealth,
      const QString &errorCode) {
    const auto previousConfigRevision = filesystemConfigRevision;
    const auto previousGeneration = filesystemGeneration;
    if (!validFilesystemState(status, generation, errorCode) ||
        lastSuccessMilliseconds < -1 || indexedContentFiles > indexedFiles ||
        indexedMetadataFiles > indexedFiles ||
        (status != QStringLiteral("unavailable") &&
         (!validFilesystemSkippedCounts(skipped) ||
          !validFilesystemRootHealth(rootHealth)))) {
      filesystemStatus = QStringLiteral("unavailable");
      filesystemErrorCode = QStringLiteral("invalid-state");
      filesystemConfigRevision = 0;
      filesystemGeneration = 0;
      filesystemIndexedFiles = 0;
      filesystemIndexedFolders = 0;
      filesystemIndexedContentFiles = 0;
      filesystemIndexedMetadataFiles = 0;
      filesystemIndexSizeBytes = 0;
      filesystemLastSuccessMilliseconds = -1;
      filesystemSkippedCounts.clear();
      filesystemRootHealth.clear();
    } else {
      filesystemStatus = status;
      filesystemErrorCode = errorCode;
      filesystemConfigRevision = configRevision;
      filesystemGeneration = generation;
      filesystemIndexedFiles = indexedFiles;
      filesystemIndexedFolders = indexedFolders;
      filesystemIndexedContentFiles = indexedContentFiles;
      filesystemIndexedMetadataFiles = indexedMetadataFiles;
      filesystemIndexSizeBytes = indexSizeBytes;
      filesystemLastSuccessMilliseconds = lastSuccessMilliseconds;
      filesystemSkippedCounts = filesystemSkippedCountsForQml(skipped);
      filesystemRootHealth = filesystemRootHealthForQml(rootHealth);
    }
    if (previousGeneration != filesystemGeneration ||
        previousConfigRevision != filesystemConfigRevision ||
        !queryableFilesystemState(filesystemStatus, filesystemGeneration)) {
      filesystemCapabilities.clear();
      q->fullFileModel_.clear();
      q->fullFolderModel_.clear();
      q->compactFileModel_.clear();
      q->compactFolderModel_.clear();
      if (selectedCompactKind == QStringLiteral("file") ||
          selectedCompactKind == QStringLiteral("folder")) {
        selectedCompactResult.clear();
        selectedCompactKind.clear();
      }
      if (selectedFullSource == QStringLiteral("files") ||
          selectedFullSource == QStringLiteral("folders")) {
        selectedFullResult.clear();
      }
      emit q->fullStateChanged();
      emit q->compactStateChanged();
    }
    emit q->providerStateChanged();
    if (sessionActive && (selectedFullSource == QStringLiteral("files") ||
                          selectedFullSource == QStringLiteral("folders"))) {
      fullDebounce->start();
    }
    if (sessionActive && !compactQuery.trimmed().isEmpty())
      compactDebounce->start();
  }

  void applyWebState(const QString &status, const bool enabled,
                     const QString &engine, const qulonglong revision) {
    const auto previousEnabled = webEnabled;
    const auto previousEngine = webEngine;
    const auto previousRevision = webConfigRevision;
    if (status != QStringLiteral("configured") ||
        !SearchSettings::isValidWebEngine(engine) || revision == 0) {
      webStatus = QStringLiteral("unavailable");
      webEnabled = false;
      webEngine.clear();
      webConfigRevision = 0;
    } else {
      webStatus = enabled ? QStringLiteral("ready") : QStringLiteral("off");
      webEnabled = enabled;
      webEngine = engine;
      webConfigRevision = revision;
    }
    if (previousEnabled != webEnabled || previousEngine != webEngine ||
        previousRevision != webConfigRevision) {
      webCapabilities.clear();
      q->fullWebModel_.clear();
      q->compactWebModel_.clear();
      if (selectedCompactKind == QStringLiteral("web")) {
        selectedCompactResult.clear();
        selectedCompactKind.clear();
      }
      if (selectedFullSource == QStringLiteral("web"))
        selectedFullResult.clear();
      emit q->fullStateChanged();
      emit q->compactStateChanged();
    }
    emit q->providerStateChanged();
    if (sessionActive && selectedFullSource == QStringLiteral("web") &&
        !fullQuery.trimmed().isEmpty()) {
      fullDebounce->start();
    }
    if (sessionActive && !compactQuery.trimmed().isEmpty())
      compactDebounce->start();
  }

  void refreshStates() {
    const auto serial = ++stateSerial;
    const auto epoch = ownerEpoch;

    auto *applicationWatcher =
        new QDBusPendingCallWatcher(interface->GetApplicationCatalogState(), q);
    QObject::connect(
        applicationWatcher, &QDBusPendingCallWatcher::finished, q,
        [this, applicationWatcher, serial, epoch] {
          applicationWatcher->deleteLater();
          if (serial != stateSerial || epoch != ownerEpoch)
            return;
          const QDBusPendingReply<QString, qulonglong, QString> reply =
              *applicationWatcher;
          if (reply.isError()) {
            applyApplicationState(QStringLiteral("unavailable"), 0,
                                  QStringLiteral("source-unavailable"));
            return;
          }
          applyApplicationState(reply.argumentAt<0>(), reply.argumentAt<1>(),
                                reply.argumentAt<2>());
        });

    auto *filesystemWatcher =
        new QDBusPendingCallWatcher(interface->GetFilesystemIndexState(), q);
    QObject::connect(
        filesystemWatcher, &QDBusPendingCallWatcher::finished, q,
        [this, filesystemWatcher, serial, epoch] {
          filesystemWatcher->deleteLater();
          if (serial != stateSerial || epoch != ownerEpoch)
            return;
          const QDBusPendingReply<QString, qulonglong, qulonglong, qulonglong,
                                  qulonglong, qulonglong, qulonglong,
                                  qulonglong, qlonglong,
                                  Search1::FilesystemSkippedCounts,
                                  Search1::FilesystemRootHealthRows, QString>
              reply = *filesystemWatcher;
          if (reply.isError()) {
            applyFilesystemState(QStringLiteral("unavailable"), 0, 0, 0, 0, 0,
                                 0, 0, -1, {}, {},
                                 QStringLiteral("service-unavailable"));
            return;
          }
          applyFilesystemState(reply.argumentAt<0>(), reply.argumentAt<1>(),
                               reply.argumentAt<2>(), reply.argumentAt<3>(),
                               reply.argumentAt<4>(), reply.argumentAt<5>(),
                               reply.argumentAt<6>(), reply.argumentAt<7>(),
                               reply.argumentAt<8>(), reply.argumentAt<9>(),
                               reply.argumentAt<10>(), reply.argumentAt<11>());
        });

    auto *webWatcher =
        new QDBusPendingCallWatcher(interface->GetWebSearchState(), q);
    QObject::connect(
        webWatcher, &QDBusPendingCallWatcher::finished, q,
        [this, webWatcher, serial, epoch] {
          webWatcher->deleteLater();
          if (serial != stateSerial || epoch != ownerEpoch)
            return;
          const QDBusPendingReply<QString, bool, QString, qulonglong> reply =
              *webWatcher;
          if (reply.isError()) {
            applyWebState(QStringLiteral("unavailable"), false, {}, 0);
            return;
          }
          applyWebState(reply.argumentAt<0>(), reply.argumentAt<1>(),
                        reply.argumentAt<2>(), reply.argumentAt<3>());
        });
  }

  void refreshApplicationCatalog() {
    if (applicationRefreshPending || !applicationResultsEnabled)
      return;
    const auto epoch = ownerEpoch;
    applicationRefreshPending = true;
    compactApplicationError.clear();
    emit q->compactStateChanged();
    auto *watcher = new QDBusPendingCallWatcher(
        interface->RefreshApplicationCatalog(), q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, epoch] {
          watcher->deleteLater();
          if (epoch != ownerEpoch)
            return;
          applicationRefreshPending = false;
          const QDBusPendingReply<QString, qulonglong, QString> reply = *watcher;
          if (reply.isError()) {
            compactApplicationError = SearchdController::tr(
                "The application catalog could not be refreshed. Try again.");
            emit q->compactStateChanged();
            return;
          }
          applyApplicationState(reply.argumentAt<0>(), reply.argumentAt<1>(),
                                reply.argumentAt<2>());
          emit q->compactStateChanged();
        });
  }

  void requestFilesystemMaintenance(const QString &action) {
    if (filesystemMaintenancePending || (action != QStringLiteral("rescan") &&
                                         action != QStringLiteral("rebuild") &&
                                         action != QStringLiteral("delete"))) {
      return;
    }

    filesystemMaintenancePending = true;
    filesystemMaintenanceAction = action;
    filesystemMaintenanceStatus = QStringLiteral("pending");
    filesystemMaintenanceError.clear();
    emit q->filesystemMaintenanceChanged();

    const auto serial = ++maintenanceSerial;
    const auto epoch = ownerEpoch;
    const QDBusPendingCall call =
        action == QStringLiteral("rescan")
            ? interface->RescanFilesystemIndex()
            : (action == QStringLiteral("rebuild")
                   ? interface->RebuildFilesystemIndex()
                   : interface->DeleteFilesystemIndex());
    auto *watcher = new QDBusPendingCallWatcher(call, q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, serial, epoch, action] {
          watcher->deleteLater();
          if (serial != maintenanceSerial || epoch != ownerEpoch)
            return;
          filesystemMaintenancePending = false;
          const QDBusPendingReply<QString> reply = *watcher;
          if (reply.isError()) {
            filesystemMaintenanceStatus = QStringLiteral("service-unavailable");
            filesystemMaintenanceError = SearchdController::tr(
                "The filesystem search service did not accept the request.");
          } else if (reply.argumentAt<0>() == QStringLiteral("accepted")) {
            filesystemMaintenanceStatus = QStringLiteral("accepted");
            filesystemMaintenanceError.clear();
          } else if (reply.argumentAt<0>() == QStringLiteral("unavailable")) {
            filesystemMaintenanceStatus = QStringLiteral("unavailable");
            filesystemMaintenanceError =
                action == QStringLiteral("delete")
                    ? SearchdController::tr(
                          "The stored index cannot be deleted right now.")
                    : SearchdController::tr(
                          "The local index cannot be rebuilt right now.");
          } else {
            filesystemMaintenanceStatus = QStringLiteral("invalid-response");
            filesystemMaintenanceError = SearchdController::tr(
                "The filesystem search service returned an invalid response.");
          }
          emit q->filesystemMaintenanceChanged();
          refreshStates();
        });
  }

  [[nodiscard]] SearchResultItem
  applicationItem(const Search1::ApplicationQueryRow &row,
                  const QuerySurface surface, const quint64 epoch,
                  const qulonglong generation) {
    const auto resultId = nextOpaqueId();
    applicationCapabilities.insert(resultId, {.surface = surface,
                                              .ownerEpoch = epoch,
                                              .resultId = resultId,
                                              .desktopId = row.desktopId,
                                              .generation = generation});
    auto subtitle = row.genericName;
    if (subtitle.isEmpty())
      subtitle = row.comment;
    return {.resultId = resultId,
            .resultKind = QStringLiteral("application"),
            .title = row.name,
            .subtitle = std::move(subtitle),
            .iconName = row.iconName,
            .primaryActionId = QStringLiteral("open"),
            .primaryActionLabel = SearchdController::tr("Open"),
            .secondaryActionId = {},
            .secondaryActionLabel = {},
            .badgeText = SearchdController::tr("Application")};
  }

  [[nodiscard]] SearchResultItem
  filesystemItem(const Search1::FilesystemResultRow &row,
                 const QuerySurface surface, const quint64 epoch,
                 const QString &requestId, const qulonglong configRevision,
                 const qulonglong generation) {
    filesystemCapabilities.insert(row.resultId,
                                  {.surface = surface,
                                   .ownerEpoch = epoch,
                                   .requestId = requestId,
                                   .resultId = row.resultId,
                                   .kind = row.kind,
                                   .configRevision = configRevision,
                                   .generation = generation});
    const auto folder = row.kind == QStringLiteral("folder");
    return {.resultId = row.resultId,
            .resultKind = row.kind,
            .title = row.name,
            .subtitle = row.displayLocation,
            .excerptText = row.excerpt,
            .iconName = folder ? QStringLiteral("folder-symbolic")
                               : QStringLiteral("text-x-generic-symbolic"),
            .primaryActionId = QStringLiteral("open"),
            .primaryActionLabel = SearchdController::tr("Open"),
            .secondaryActionId = QStringLiteral("reveal"),
            .secondaryActionLabel = SearchdController::tr("Show in Folder"),
            .badgeText = filesystemMatchBadge(row.matchField, folder)};
  }

  [[nodiscard]] SearchResultItem
  settingsItem(const Search1::SettingsResultRow &row, const quint64 epoch,
               const QString &requestId) {
    settingsCapabilities.insert(row.resultId, {.surface = QuerySurface::Full,
                                               .ownerEpoch = epoch,
                                               .requestId = requestId,
                                               .resultId = row.resultId});
    return {.resultId = row.resultId,
            .resultKind = QStringLiteral("settings"),
            .title = row.title,
            .subtitle = row.subtitle,
            .iconName = row.iconName,
            .primaryActionId = QStringLiteral("open"),
            .primaryActionLabel = SearchdController::tr("Open Settings"),
            .secondaryActionId = {},
            .secondaryActionLabel = {},
            .badgeText = SearchdController::tr("Settings")};
  }

  [[nodiscard]] SearchResultItem webItem(const QuerySurface surface,
                                         const QString &query) {
    const auto resultId = nextOpaqueId();
    const auto engineName = webEngineDisplayName(webEngine);
    webCapabilities.insert(resultId, {.surface = surface,
                                      .ownerEpoch = ownerEpoch,
                                      .resultId = resultId,
                                      .engine = webEngine,
                                      .query = query,
                                      .configRevision = webConfigRevision});
    return {
        .resultId = resultId,
        .resultKind = QStringLiteral("web"),
        .title =
            SearchdController::tr("Search %1 for “%2”").arg(engineName, query),
        .subtitle = SearchdController::tr("Open in your default web browser"),
        .iconName = QStringLiteral("web-browser-symbolic"),
        .primaryActionId = QStringLiteral("search"),
        .primaryActionLabel = SearchdController::tr("Search the Web"),
        .secondaryActionId = {},
        .secondaryActionLabel = {},
        .badgeText = engineName};
  }

  void startFullQuery() {
    clearFullProjection();
    const auto query = fullQuery;
    const auto source = selectedFullSource;
    const auto queryValid = source == QStringLiteral("settings")
                                ? validSettingsQuery(query)
                                : ((source == QStringLiteral("files") ||
                                    source == QStringLiteral("folders"))
                                       ? validFilesystemQuery(query)
                                       : validQuery(query));
    if (!sessionActive || source == QStringLiteral("applications") ||
        !queryValid) {
      emit q->fullStateChanged();
      return;
    }

    const auto serial = fullSerial;
    const auto epoch = ownerEpoch;
    activeFullRequestId = requestId(u"full");
    const auto request = activeFullRequestId;

    if (source == QStringLiteral("web")) {
      if (webStatus == QStringLiteral("ready") && webEnabled &&
          SearchSettings::isValidWebEngine(webEngine)) {
        q->fullWebModel_.replace({webItem(QuerySurface::Full, query)});
      } else if (webStatus == QStringLiteral("unavailable")) {
        fullWebError =
            SearchdController::tr("Web search configuration is unavailable.");
      }
      activeFullRequestId.clear();
      emit q->fullStateChanged();
      return;
    }

    if (source == QStringLiteral("settings")) {
      fullSettingsPending = true;
      emit q->fullStateChanged();
      auto *watcher = new QDBusPendingCallWatcher(
          interface->QuerySettings(request, query, fullSettingsLimit), q);
      QObject::connect(
          watcher, &QDBusPendingCallWatcher::finished, q,
          [this, watcher, serial, epoch, request] {
            watcher->deleteLater();
            if (serial != fullSerial || epoch != ownerEpoch ||
                request != activeFullRequestId) {
              return;
            }
            fullSettingsPending = false;
            const QDBusPendingReply<Search1::SettingsResultRows> reply =
                *watcher;
            if (reply.isError()) {
              settingsStatus = QStringLiteral("unavailable");
              fullSettingsError = queryErrorMessage(reply.error(), u"settings");
              activeFullRequestId.clear();
              emit q->providerStateChanged();
              emit q->fullStateChanged();
              return;
            }

            const auto &rows = reply.argumentAt<0>();
            QSet<QString> resultIds;
            QList<SearchResultItem> projected;
            projected.reserve(
                std::min<qsizetype>(rows.size(), fullSettingsLimit));
            if (rows.size() > fullSettingsLimit) {
              fullSettingsError = SearchdController::tr(
                  "Settings returned too many results to use safely.");
              activeFullRequestId.clear();
              emit q->fullStateChanged();
              return;
            }
            for (const auto &row : rows) {
              if (!validSettingsRow(row) || resultIds.contains(row.resultId)) {
                fullSettingsError = SearchdController::tr(
                    "Settings returned an invalid result.");
                activeFullRequestId.clear();
                emit q->fullStateChanged();
                return;
              }
              resultIds.insert(row.resultId);
            }
            for (const auto &row : rows)
              projected.append(settingsItem(row, epoch, request));
            q->fullSettingsModel_.replace(std::move(projected));
            if (settingsStatus != QStringLiteral("ready")) {
              settingsStatus = QStringLiteral("ready");
              emit q->providerStateChanged();
            }
            emit q->fullStateChanged();
          });
      return;
    }

    if (!queryableFilesystemState(filesystemStatus, filesystemGeneration)) {
      if (source == QStringLiteral("files")) {
        fullFileError = SearchdController::tr(
            "The local file index is not ready to search.");
      } else {
        fullFolderError = SearchdController::tr(
            "The local folder index is not ready to search.");
      }
      activeFullRequestId.clear();
      emit q->fullStateChanged();
      return;
    }

    const auto kind = source == QStringLiteral("files")
                          ? QStringLiteral("file")
                          : QStringLiteral("folder");
    const auto configRevision = filesystemConfigRevision;
    const auto generation = filesystemGeneration;
    if (kind == QStringLiteral("file"))
      fullFilePending = true;
    else
      fullFolderPending = true;
    emit q->fullStateChanged();

    auto *watcher = new QDBusPendingCallWatcher(
        interface->QueryFilesystem(request, generation, kind, query,
                                   fullFilesystemLimit),
        q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, serial, epoch, request, kind, configRevision,
         generation] {
          watcher->deleteLater();
          if (serial != fullSerial || epoch != ownerEpoch ||
              request != activeFullRequestId) {
            return;
          }
          if (kind == QStringLiteral("file"))
            fullFilePending = false;
          else
            fullFolderPending = false;
          const QDBusPendingReply<Search1::FilesystemResultRows, qulonglong,
                                  QString>
              reply = *watcher;
          if (reply.isError() || reply.argumentAt<1>() != generation ||
              generation != filesystemGeneration ||
              configRevision != filesystemConfigRevision) {
            auto &error = kind == QStringLiteral("file") ? fullFileError
                                                         : fullFolderError;
            error = reply.isError()
                        ? queryErrorMessage(reply.error(),
                                            kind == QStringLiteral("file")
                                                ? u"files"
                                                : u"folders")
                        : SearchdController::tr(
                              "The local index changed during search.");
            activeFullRequestId.clear();
            emit q->fullStateChanged();
            return;
          }
          const auto &rows = reply.argumentAt<0>();
          const auto queryStatus = reply.argumentAt<2>();
          QSet<QString> resultIds;
          if (rows.size() > fullFilesystemLimit ||
              !validFilesystemQueryStatus(queryStatus)) {
            auto &error = kind == QStringLiteral("file") ? fullFileError
                                                         : fullFolderError;
            error = SearchdController::tr(
                "The local index returned an invalid result.");
            activeFullRequestId.clear();
            emit q->fullStateChanged();
            return;
          }
          for (const auto &row : rows) {
            if (!validFilesystemRow(row, kind) ||
                resultIds.contains(row.resultId)) {
              auto &error = kind == QStringLiteral("file") ? fullFileError
                                                           : fullFolderError;
              error = SearchdController::tr(
                  "The local index returned an invalid result.");
              activeFullRequestId.clear();
              emit q->fullStateChanged();
              return;
            }
            resultIds.insert(row.resultId);
          }
          QList<SearchResultItem> projected;
          projected.reserve(rows.size());
          for (const auto &row : rows) {
            projected.append(filesystemItem(row, QuerySurface::Full, epoch,
                                            request, configRevision,
                                            generation));
          }
          auto &notice =
              kind == QStringLiteral("file") ? fullFileError : fullFolderError;
          notice = filesystemQueryNotice(queryStatus, kind);
          if (kind == QStringLiteral("file"))
            q->fullFileModel_.replace(std::move(projected));
          else
            q->fullFolderModel_.replace(std::move(projected));
          emit q->fullStateChanged();
        });
  }

  void startCompactQuery() {
    clearCompactProjection();
    const auto query = compactQuery;
    if (!sessionActive || !validQuery(query)) {
      emit q->compactStateChanged();
      return;
    }

    const auto serial = compactSerial;
    const auto epoch = ownerEpoch;
    activeCompactRequestId = requestId(u"compact");
    const auto request = activeCompactRequestId;

    if (applicationResultsEnabled &&
        usableApplicationState(applicationStatus, applicationGeneration)) {
      const auto generation = applicationGeneration;
      compactApplicationPending = true;
      auto *watcher = new QDBusPendingCallWatcher(
          interface->QueryApplications(request, generation, query,
                                       QStringLiteral("all"),
                                       compactApplicationLimit),
          q);
      QObject::connect(
          watcher, &QDBusPendingCallWatcher::finished, q,
          [this, watcher, serial, epoch, request, generation] {
            watcher->deleteLater();
            if (serial != compactSerial || epoch != ownerEpoch ||
                request != activeCompactRequestId ||
                !applicationResultsEnabled) {
              return;
            }
            compactApplicationPending = false;
            const QDBusPendingReply<Search1::ApplicationQueryRows, qulonglong>
                reply = *watcher;
            if (reply.isError() || reply.argumentAt<1>() != generation ||
                generation != applicationGeneration) {
              compactApplicationError =
                  reply.isError()
                      ? queryErrorMessage(reply.error(), u"applications")
                      : SearchdController::tr(
                            "Applications changed during search.");
              emit q->compactStateChanged();
              return;
            }
            const auto &rows = reply.argumentAt<0>();
            QSet<QString> desktopIds;
            if (rows.size() > static_cast<qsizetype>(compactApplicationLimit)) {
              compactApplicationError = SearchdController::tr(
                  "Applications returned too many results to use safely.");
              emit q->compactStateChanged();
              return;
            }
            for (const auto &row : rows) {
              if (!validApplicationRow(row) ||
                  desktopIds.contains(row.desktopId)) {
                compactApplicationError = SearchdController::tr(
                    "Applications returned an invalid result.");
                emit q->compactStateChanged();
                return;
              }
              desktopIds.insert(row.desktopId);
            }
            QList<SearchResultItem> projected;
            projected.reserve(rows.size());
            for (const auto &row : rows) {
              projected.append(applicationItem(row, QuerySurface::Compact,
                                               epoch, generation));
            }
            q->compactApplicationModel_.replace(std::move(projected));
            emit q->compactStateChanged();
          });
    }

    if (queryableFilesystemState(filesystemStatus, filesystemGeneration)) {
      startCompactFilesystemQuery(QStringLiteral("file"), query, request,
                                  serial, epoch, filesystemConfigRevision,
                                  filesystemGeneration);
      startCompactFilesystemQuery(QStringLiteral("folder"), query, request,
                                  serial, epoch, filesystemConfigRevision,
                                  filesystemGeneration);
    }

    if (webStatus == QStringLiteral("ready") && webEnabled &&
        SearchSettings::isValidWebEngine(webEngine)) {
      q->compactWebModel_.replace({webItem(QuerySurface::Compact, query)});
    } else if (webStatus == QStringLiteral("unavailable")) {
      compactWebError =
          SearchdController::tr("Web search configuration is unavailable.");
    }
    emit q->compactStateChanged();
  }

  void startCompactFilesystemQuery(const QString &kind, const QString &query,
                                   const QString &request, const quint64 serial,
                                   const quint64 epoch,
                                   const qulonglong configRevision,
                                   const qulonglong generation) {
    if (kind == QStringLiteral("file"))
      compactFilePending = true;
    else
      compactFolderPending = true;
    auto *watcher = new QDBusPendingCallWatcher(
        interface->QueryFilesystem(request, generation, kind, query,
                                   compactFilesystemLimit),
        q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, serial, epoch, request, kind, configRevision,
         generation] {
          watcher->deleteLater();
          if (serial != compactSerial || epoch != ownerEpoch ||
              request != activeCompactRequestId) {
            return;
          }
          if (kind == QStringLiteral("file"))
            compactFilePending = false;
          else
            compactFolderPending = false;
          const QDBusPendingReply<Search1::FilesystemResultRows, qulonglong,
                                  QString>
              reply = *watcher;
          if (reply.isError() || reply.argumentAt<1>() != generation ||
              generation != filesystemGeneration ||
              configRevision != filesystemConfigRevision) {
            auto &error = kind == QStringLiteral("file") ? compactFileError
                                                         : compactFolderError;
            error = reply.isError()
                        ? queryErrorMessage(reply.error(),
                                            kind == QStringLiteral("file")
                                                ? u"files"
                                                : u"folders")
                        : SearchdController::tr(
                              "The local index changed during search.");
            emit q->compactStateChanged();
            return;
          }
          const auto &rows = reply.argumentAt<0>();
          const auto queryStatus = reply.argumentAt<2>();
          QSet<QString> resultIds;
          if (rows.size() > static_cast<qsizetype>(compactFilesystemLimit) ||
              !validFilesystemQueryStatus(queryStatus)) {
            auto &error = kind == QStringLiteral("file") ? compactFileError
                                                         : compactFolderError;
            error = SearchdController::tr(
                "The local index returned an invalid result.");
            emit q->compactStateChanged();
            return;
          }
          for (const auto &row : rows) {
            if (!validFilesystemRow(row, kind) ||
                resultIds.contains(row.resultId)) {
              auto &error = kind == QStringLiteral("file") ? compactFileError
                                                           : compactFolderError;
              error = SearchdController::tr(
                  "The local index returned an invalid result.");
              emit q->compactStateChanged();
              return;
            }
            resultIds.insert(row.resultId);
          }
          QList<SearchResultItem> projected;
          projected.reserve(rows.size());
          for (const auto &row : rows) {
            projected.append(filesystemItem(row, QuerySurface::Compact, epoch,
                                            request, configRevision,
                                            generation));
          }
          auto &notice = kind == QStringLiteral("file") ? compactFileError
                                                        : compactFolderError;
          notice = filesystemQueryNotice(queryStatus, kind);
          if (kind == QStringLiteral("file"))
            q->compactFileModel_.replace(std::move(projected));
          else
            q->compactFolderModel_.replace(std::move(projected));
          emit q->compactStateChanged();
        });
  }

  void activateApplication(const ApplicationCapability &capability,
                           const QString &actionId,
                           const QString &activationToken) {
    if (capability.ownerEpoch != ownerEpoch ||
        capability.generation != applicationGeneration ||
        !usableApplicationState(applicationStatus, applicationGeneration) ||
        actionId != QStringLiteral("open") ||
        !validDisplayText(activationToken, maximumActivationTokenCodeUnits,
                          true)) {
      reportActivationFailure(capability.surface, capability.resultId,
                              QStringLiteral("application"), actionId,
                              QStringLiteral("result-unavailable"));
      return;
    }
    if (!activationPendingResultId.isEmpty()) {
      reportActivationFailure(capability.surface, capability.resultId,
                              QStringLiteral("application"), actionId,
                              QStringLiteral("activation-pending"));
      return;
    }
    beginActivation(capability.surface, capability.resultId,
                    QStringLiteral("application"), actionId);
    const auto serial = ++activationSerial;
    auto *watcher = new QDBusPendingCallWatcher(
        interface->ActivateApplication(capability.generation,
                                       capability.desktopId, QString(),
                                       activationToken),
        q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, serial, capability, actionId] {
          watcher->deleteLater();
          if (serial != activationSerial ||
              capability.ownerEpoch != ownerEpoch) {
            return;
          }
          const QDBusPendingReply<QString> reply = *watcher;
          const auto status = reply.isError()
                                  ? QStringLiteral("service-unavailable")
                                  : normalizedActivationStatus(
                                        u"application", reply.argumentAt<0>());
          finishActivation(capability.surface, capability.resultId,
                           QStringLiteral("application"), actionId, status);
        });
  }

  void activateFilesystem(const FilesystemCapability &capability,
                          const QString &actionId) {
    if (capability.ownerEpoch != ownerEpoch ||
        capability.configRevision != filesystemConfigRevision ||
        capability.generation != filesystemGeneration ||
        !queryableFilesystemState(filesystemStatus, filesystemGeneration) ||
        (actionId != QStringLiteral("open") &&
         actionId != QStringLiteral("reveal"))) {
      reportActivationFailure(capability.surface, capability.resultId,
                              capability.kind, actionId,
                              QStringLiteral("result-unavailable"));
      return;
    }
    if (!activationPendingResultId.isEmpty()) {
      reportActivationFailure(capability.surface, capability.resultId,
                              capability.kind, actionId,
                              QStringLiteral("activation-pending"));
      return;
    }
    beginActivation(capability.surface, capability.resultId, capability.kind,
                    actionId);
    const auto serial = ++activationSerial;
    auto *watcher = new QDBusPendingCallWatcher(
        interface->ActivateFilesystemResult(capability.requestId,
                                            capability.resultId,
                                            capability.generation, actionId),
        q);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, q,
                     [this, watcher, serial, capability, actionId] {
                       watcher->deleteLater();
                       if (serial != activationSerial ||
                           capability.ownerEpoch != ownerEpoch) {
                         return;
                       }
                       const QDBusPendingReply<QString> reply = *watcher;
                       const auto status =
                           reply.isError()
                               ? QStringLiteral("service-unavailable")
                               : normalizedActivationStatus(
                                     capability.kind, reply.argumentAt<0>());
                       finishActivation(capability.surface, capability.resultId,
                                        capability.kind, actionId, status);
                     });
  }

  void activateSettings(const SettingsCapability &capability,
                        const QString &actionId) {
    if (capability.ownerEpoch != ownerEpoch ||
        actionId != QStringLiteral("open")) {
      reportActivationFailure(capability.surface, capability.resultId,
                              QStringLiteral("settings"), actionId,
                              QStringLiteral("result-unavailable"));
      return;
    }
    if (!activationPendingResultId.isEmpty()) {
      reportActivationFailure(capability.surface, capability.resultId,
                              QStringLiteral("settings"), actionId,
                              QStringLiteral("activation-pending"));
      return;
    }
    beginActivation(capability.surface, capability.resultId,
                    QStringLiteral("settings"), actionId);
    const auto serial = ++activationSerial;
    auto *watcher = new QDBusPendingCallWatcher(
        interface->ActivateSettingsResult(capability.requestId,
                                          capability.resultId),
        q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, serial, capability, actionId] {
          watcher->deleteLater();
          if (serial != activationSerial ||
              capability.ownerEpoch != ownerEpoch) {
            return;
          }
          const QDBusPendingReply<QString> reply = *watcher;
          const auto status = reply.isError()
                                  ? QStringLiteral("service-unavailable")
                                  : normalizedActivationStatus(
                                        u"settings", reply.argumentAt<0>());
          finishActivation(capability.surface, capability.resultId,
                           QStringLiteral("settings"), actionId, status);
        });
  }

  void activateWeb(const WebCapability &capability, const QString &actionId) {
    if (capability.ownerEpoch != ownerEpoch ||
        actionId != QStringLiteral("search") || !webEnabled ||
        capability.engine != webEngine ||
        capability.configRevision != webConfigRevision) {
      reportActivationFailure(capability.surface, capability.resultId,
                              QStringLiteral("web"), actionId,
                              QStringLiteral("result-unavailable"));
      return;
    }
    if (!activationPendingResultId.isEmpty()) {
      reportActivationFailure(capability.surface, capability.resultId,
                              QStringLiteral("web"), actionId,
                              QStringLiteral("activation-pending"));
      return;
    }
    beginActivation(capability.surface, capability.resultId,
                    QStringLiteral("web"), actionId);
    const auto serial = ++activationSerial;
    auto *watcher = new QDBusPendingCallWatcher(
        interface->ActivateWebSearch(capability.engine, capability.query), q);
    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, q,
        [this, watcher, serial, capability, actionId] {
          watcher->deleteLater();
          if (serial != activationSerial ||
              capability.ownerEpoch != ownerEpoch) {
            return;
          }
          const QDBusPendingReply<QString> reply = *watcher;
          const auto status =
              reply.isError()
                  ? QStringLiteral("service-unavailable")
                  : normalizedActivationStatus(u"web", reply.argumentAt<0>());
          finishActivation(capability.surface, capability.resultId,
                           QStringLiteral("web"), actionId, status);
        });
  }
};

SearchdController::SearchdController(QObject *parent)
    : SearchdController(QDBusConnection::sessionBus(), parent) {}

SearchdController::SearchdController(QDBusConnection connection,
                                     QObject *parent)
    : QObject(parent), fullFileModel_(this), fullFolderModel_(this),
      fullSettingsModel_(this), fullWebModel_(this),
      compactApplicationModel_(this), compactFileModel_(this),
      compactFolderModel_(this), compactWebModel_(this),
      impl_(std::make_unique<SearchdControllerPrivate>(this,
                                                       std::move(connection))) {
}

SearchdController::~SearchdController() = default;

SearchResultModel *SearchdController::fullFileModel() {
  return &fullFileModel_;
}
SearchResultModel *SearchdController::fullFolderModel() {
  return &fullFolderModel_;
}
SearchResultModel *SearchdController::fullSettingsModel() {
  return &fullSettingsModel_;
}
SearchResultModel *SearchdController::fullWebModel() { return &fullWebModel_; }
SearchResultModel *SearchdController::compactApplicationModel() {
  return &compactApplicationModel_;
}
SearchResultModel *SearchdController::compactFileModel() {
  return &compactFileModel_;
}
SearchResultModel *SearchdController::compactFolderModel() {
  return &compactFolderModel_;
}
SearchResultModel *SearchdController::compactWebModel() {
  return &compactWebModel_;
}

QString SearchdController::selectedFullSourceId() const {
  return impl_->selectedFullSource;
}
QString SearchdController::fullQueryText() const { return impl_->fullQuery; }
QString SearchdController::selectedFullResultId() const {
  return impl_->selectedFullResult;
}
bool SearchdController::fullFileQueryPending() const {
  return impl_->fullFilePending;
}
bool SearchdController::fullFolderQueryPending() const {
  return impl_->fullFolderPending;
}
bool SearchdController::fullSettingsQueryPending() const {
  return impl_->fullSettingsPending;
}
bool SearchdController::fullWebQueryPending() const {
  return impl_->fullWebPending;
}
QString SearchdController::fullFileErrorText() const {
  return impl_->fullFileError;
}
QString SearchdController::fullFolderErrorText() const {
  return impl_->fullFolderError;
}
QString SearchdController::fullSettingsErrorText() const {
  return impl_->fullSettingsError;
}
QString SearchdController::fullWebErrorText() const {
  return impl_->fullWebError;
}

QString SearchdController::compactQueryText() const {
  return impl_->compactQuery;
}
QString SearchdController::selectedCompactResultId() const {
  return impl_->selectedCompactResult;
}
QString SearchdController::selectedCompactResultKind() const {
  return impl_->selectedCompactKind;
}
bool SearchdController::compactApplicationQueryPending() const {
  return impl_->compactApplicationPending || impl_->applicationRefreshPending;
}
bool SearchdController::compactFileQueryPending() const {
  return impl_->compactFilePending;
}
bool SearchdController::compactFolderQueryPending() const {
  return impl_->compactFolderPending;
}
bool SearchdController::compactWebQueryPending() const {
  return impl_->compactWebPending;
}
QString SearchdController::compactApplicationErrorText() const {
  return impl_->compactApplicationError;
}
QString SearchdController::compactFileErrorText() const {
  return impl_->compactFileError;
}
QString SearchdController::compactFolderErrorText() const {
  return impl_->compactFolderError;
}
QString SearchdController::compactWebErrorText() const {
  return impl_->compactWebError;
}

QString SearchdController::applicationStatus() const {
  return impl_->applicationResultsEnabled ? impl_->applicationStatus
                                          : QStringLiteral("off");
}
QString SearchdController::filesystemStatus() const {
  return impl_->filesystemStatus;
}
QString SearchdController::filesystemErrorCode() const {
  return impl_->filesystemErrorCode;
}
qulonglong SearchdController::filesystemConfigRevision() const {
  return impl_->filesystemConfigRevision;
}
QString SearchdController::filesystemConfigRevisionToken() const {
  return QString::number(impl_->filesystemConfigRevision);
}
qulonglong SearchdController::filesystemGeneration() const {
  return impl_->filesystemGeneration;
}
qulonglong SearchdController::filesystemIndexedFiles() const {
  return impl_->filesystemIndexedFiles;
}
qulonglong SearchdController::filesystemIndexedFolders() const {
  return impl_->filesystemIndexedFolders;
}
qulonglong SearchdController::filesystemIndexedContentFiles() const {
  return impl_->filesystemIndexedContentFiles;
}
qulonglong SearchdController::filesystemIndexedMetadataFiles() const {
  return impl_->filesystemIndexedMetadataFiles;
}
qulonglong SearchdController::filesystemIndexSizeBytes() const {
  return impl_->filesystemIndexSizeBytes;
}
qlonglong SearchdController::filesystemLastSuccessMilliseconds() const {
  return impl_->filesystemLastSuccessMilliseconds;
}
QVariantList SearchdController::filesystemSkippedCounts() const {
  return impl_->filesystemSkippedCounts;
}
QVariantList SearchdController::filesystemRootHealth() const {
  return impl_->filesystemRootHealth;
}
bool SearchdController::filesystemResultsEnabled() const {
  return queryableFilesystemState(impl_->filesystemStatus,
                                  impl_->filesystemGeneration);
}
QString SearchdController::settingsStatus() const {
  return impl_->settingsStatus;
}
QString SearchdController::webStatus() const { return impl_->webStatus; }
bool SearchdController::webResultsEnabled() const { return impl_->webEnabled; }
QString SearchdController::webEngine() const { return impl_->webEngine; }
bool SearchdController::applicationResultsEnabled() const {
  return impl_->applicationResultsEnabled;
}
QString SearchdController::activationPendingResultId() const {
  return impl_->activationPendingResultId;
}
QString SearchdController::fullActivationStatus() const {
  return impl_->fullActivationStatus;
}
QString SearchdController::fullActivationErrorText() const {
  return impl_->fullActivationError;
}
QString SearchdController::compactActivationStatus() const {
  return impl_->compactActivationStatus;
}
QString SearchdController::compactActivationErrorText() const {
  return impl_->compactActivationError;
}
bool SearchdController::filesystemMaintenancePending() const {
  return impl_->filesystemMaintenancePending;
}
QString SearchdController::filesystemMaintenanceAction() const {
  return impl_->filesystemMaintenanceAction;
}
QString SearchdController::filesystemMaintenanceStatus() const {
  return impl_->filesystemMaintenanceStatus;
}
QString SearchdController::filesystemMaintenanceErrorText() const {
  return impl_->filesystemMaintenanceError;
}

void SearchdController::setApplicationResultsEnabled(const bool enabled) {
  if (impl_->applicationResultsEnabled == enabled)
    return;
  impl_->applicationResultsEnabled = enabled;
  impl_->compactDebounce->stop();
  if (!enabled) {
    impl_->compactApplicationPending = false;
    impl_->compactApplicationError.clear();
    compactApplicationModel_.clear();
    for (auto iterator = impl_->applicationCapabilities.begin();
         iterator != impl_->applicationCapabilities.end();) {
      iterator = iterator->surface == QuerySurface::Compact
                     ? impl_->applicationCapabilities.erase(iterator)
                     : std::next(iterator);
    }
    if (impl_->selectedCompactKind == QStringLiteral("application")) {
      impl_->selectedCompactResult.clear();
      impl_->selectedCompactKind.clear();
    }
  } else {
    impl_->clearCompactProjection();
  }
  emit applicationResultsEnabledChanged();
  emit providerStateChanged();
  emit compactStateChanged();
  if (impl_->sessionActive && !impl_->compactQuery.trimmed().isEmpty())
    impl_->compactDebounce->start();
}

void SearchdController::beginSession() {
  if (impl_->sessionActive)
    return;
  impl_->sessionActive = true;
  impl_->refreshStates();
  if (fullSourceBrowsesBlank(impl_->selectedFullSource) ||
      !impl_->fullQuery.trimmed().isEmpty())
    impl_->fullDebounce->start();
  if (!impl_->compactQuery.trimmed().isEmpty())
    impl_->compactDebounce->start();
}

void SearchdController::endSession() {
  if (!impl_->sessionActive)
    return;
  impl_->sessionActive = false;
  impl_->fullDebounce->stop();
  impl_->compactDebounce->stop();
  impl_->clearFullProjection();
  impl_->clearCompactProjection();
  impl_->selectedFullSource = QStringLiteral("applications");
  impl_->fullQuery.clear();
  impl_->selectedFullResult.clear();
  impl_->compactQuery.clear();
  impl_->selectedCompactResult.clear();
  impl_->selectedCompactKind.clear();
  if (!impl_->activationPendingResultId.isEmpty()) {
    ++impl_->activationSerial;
    impl_->activationPendingResultId.clear();
    impl_->activationPendingKind.clear();
    impl_->activationPendingAction.clear();
  }
  impl_->clearAllActivationState();
  emit fullStateChanged();
  emit compactStateChanged();
}

void SearchdController::refreshProviderStates() { impl_->refreshStates(); }

void SearchdController::selectFullSource(const QString &sourceId) {
  if (!validSource(sourceId) || impl_->selectedFullSource == sourceId)
    return;
  impl_->clearFullProjection();
  impl_->selectedFullSource = sourceId;
  impl_->selectedFullResult.clear();
  emit fullStateChanged();
  if (impl_->sessionActive && (fullSourceBrowsesBlank(sourceId) ||
                               !impl_->fullQuery.trimmed().isEmpty()))
    impl_->fullDebounce->start();
}

void SearchdController::requestFullQuery(const QString &text) {
  if (impl_->fullQuery == text)
    return;
  impl_->fullQuery = text;
  impl_->selectedFullResult.clear();
  impl_->fullDebounce->stop();
  impl_->clearFullProjection();
  emit fullStateChanged();
  if (impl_->sessionActive &&
      (fullSourceBrowsesBlank(impl_->selectedFullSource) ||
       !text.trimmed().isEmpty()))
    impl_->fullDebounce->start();
}

void SearchdController::selectFullResult(const QString &resultId,
                                         const QString &resultKind) {
  const auto valid = (resultKind == QStringLiteral("file") &&
                      fullFileModel_.indexOfResultId(resultId) >= 0) ||
                     (resultKind == QStringLiteral("folder") &&
                      fullFolderModel_.indexOfResultId(resultId) >= 0) ||
                     (resultKind == QStringLiteral("settings") &&
                      fullSettingsModel_.indexOfResultId(resultId) >= 0) ||
                     (resultKind == QStringLiteral("web") &&
                      fullWebModel_.indexOfResultId(resultId) >= 0);
  const auto selected = valid ? resultId : QString();
  if (impl_->selectedFullResult == selected)
    return;
  impl_->selectedFullResult = selected;
  emit fullStateChanged();
}

void SearchdController::requestCompactQuery(const QString &text) {
  if (impl_->compactQuery == text)
    return;
  impl_->compactQuery = text;
  impl_->selectedCompactResult.clear();
  impl_->selectedCompactKind.clear();
  impl_->compactDebounce->stop();
  impl_->clearCompactProjection();
  emit compactStateChanged();
  if (impl_->sessionActive && !text.trimmed().isEmpty())
    impl_->compactDebounce->start();
}

void SearchdController::selectCompactResult(const QString &resultId,
                                            const QString &resultKind) {
  const auto valid =
      (resultKind == QStringLiteral("application") &&
       compactApplicationModel_.indexOfResultId(resultId) >= 0) ||
      (resultKind == QStringLiteral("file") &&
       compactFileModel_.indexOfResultId(resultId) >= 0) ||
      (resultKind == QStringLiteral("folder") &&
       compactFolderModel_.indexOfResultId(resultId) >= 0) ||
      (resultKind == QStringLiteral("web") &&
       compactWebModel_.indexOfResultId(resultId) >= 0);
  const auto selectedId = valid ? resultId : QString();
  const auto selectedKind = valid ? resultKind : QString();
  if (impl_->selectedCompactResult == selectedId &&
      impl_->selectedCompactKind == selectedKind) {
    return;
  }
  impl_->selectedCompactResult = selectedId;
  impl_->selectedCompactKind = selectedKind;
  emit compactStateChanged();
}

void SearchdController::activateResult(const QString &resultId,
                                       const QString &resultKind,
                                       const QString &actionId,
                                       const QString &activationToken) {
  if (resultKind == QStringLiteral("application")) {
    const auto found = impl_->applicationCapabilities.constFind(resultId);
    if (found != impl_->applicationCapabilities.cend()) {
      impl_->activateApplication(*found, actionId, activationToken);
      return;
    }
  } else if (resultKind == QStringLiteral("file") ||
             resultKind == QStringLiteral("folder")) {
    const auto found = impl_->filesystemCapabilities.constFind(resultId);
    if (found != impl_->filesystemCapabilities.cend() &&
        found->kind == resultKind) {
      impl_->activateFilesystem(*found, actionId);
      return;
    }
  } else if (resultKind == QStringLiteral("settings")) {
    const auto found = impl_->settingsCapabilities.constFind(resultId);
    if (found != impl_->settingsCapabilities.cend()) {
      impl_->activateSettings(*found, actionId);
      return;
    }
  } else if (resultKind == QStringLiteral("web")) {
    const auto found = impl_->webCapabilities.constFind(resultId);
    if (found != impl_->webCapabilities.cend()) {
      impl_->activateWeb(*found, actionId);
      return;
    }
  }
  impl_->reportActivationFailure(
      impl_->surfaceForUnknownActivation(resultId, resultKind), resultId,
      resultKind, actionId, QStringLiteral("result-unavailable"));
}

void SearchdController::rescanFilesystemIndex() {
  impl_->requestFilesystemMaintenance(QStringLiteral("rescan"));
}

void SearchdController::rebuildFilesystemIndex() {
  impl_->requestFilesystemMaintenance(QStringLiteral("rebuild"));
}

void SearchdController::deleteFilesystemIndex() {
  impl_->requestFilesystemMaintenance(QStringLiteral("delete"));
}

void SearchdController::retryProvider(const QString &providerId) {
  if (providerId == QStringLiteral("applications")) {
    impl_->refreshApplicationCatalog();
    return;
  }
  if (providerId == QStringLiteral("files") ||
      providerId == QStringLiteral("folders")) {
    rescanFilesystemIndex();
    return;
  }
  if (providerId != QStringLiteral("settings") &&
      providerId != QStringLiteral("web"))
    return;
  impl_->refreshStates();
  if (providerId == QStringLiteral("settings") && impl_->sessionActive &&
      impl_->selectedFullSource == QStringLiteral("settings")) {
    impl_->fullDebounce->start();
  }
}

} // namespace HyprShelld
