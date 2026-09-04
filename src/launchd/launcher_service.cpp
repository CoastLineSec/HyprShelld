#include "launcher_service.h"

#include <QDBusMessage>
#include <QDBusMetaType>
#include <QMetaObject>
#include <QRegularExpression>
#include <QThreadPool>
#include <QVariant>

#include <algorithm>
#include <atomic>
#include <limits>
#include <optional>
#include <utility>

namespace HyprShelld::Launchd {
namespace {

const QString invalidArgumentError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.InvalidRequest");
const QString catalogUnavailableError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.CatalogUnavailable");
const QString staleCatalogError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.StaleCatalog");
const QString entryUnavailableError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.EntryUnavailable");
const QString requestConflictError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.RequestAlreadyActive");
const QString tooManyRequestsError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.TooManyRequests");
const QString requestCanceledError =
    QStringLiteral("org.hyprshelld.Launcher1.Error.RequestCanceled");

constexpr qsizetype maximumWireNameCodeUnits = 512;
constexpr qsizetype maximumWireCommentCodeUnits = 2048;
constexpr qsizetype maximumWireIconCodeUnits = 512;
constexpr qsizetype maximumPendingQueries = 16;
constexpr qsizetype maximumPendingQueriesPerCaller = 4;
constexpr qsizetype maximumPendingActivations = 8;
constexpr qsizetype maximumWireActions = 64;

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

[[nodiscard]] std::optional<HyprShelld::Launcher1::ApplicationRow>
applicationRow(const ApplicationRecord &application) {
  if (!boundedDisplayText(application.desktopId(), maximumDesktopIdCodeUnits,
                          false) ||
      !boundedDisplayText(application.name(), maximumWireNameCodeUnits,
                          false)) {
    return std::nullopt;
  }
  const auto hasActions =
      std::ranges::any_of(application.actions(), wireActionAvailable);
  return HyprShelld::Launcher1::ApplicationRow{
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

[[nodiscard]] std::optional<HyprShelld::Launcher1::QueryRow>
queryRow(const RankedApplication &ranked) {
  const auto projected = applicationRow(ranked.application());
  if (!projected)
    return std::nullopt;
  return HyprShelld::Launcher1::QueryRow{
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

[[nodiscard]] QString requestKey(const QString &caller,
                                 const QString &requestId) {
  return caller + QChar(0x001f) + requestId;
}

} // namespace

struct LauncherService::Impl final {
  struct PendingQuery final {
    QDBusMessage request;
    std::atomic_bool canceled = false;
  };

  QThreadPool queryWorkers;
  QThreadPool activationWorkers;
  QHash<QString, std::shared_ptr<PendingQuery>> pendingQueries;
  QHash<QString, qsizetype> activeQueryWorkByCaller;
  qsizetype activeQueryWork = 0;
  qsizetype pendingActivations = 0;
  std::atomic<qulonglong> projectionGeneration = 0;
  std::shared_ptr<std::atomic<qsizetype>> pendingRefreshes =
      std::make_shared<std::atomic<qsizetype>>(0);
  CatalogRefreshRequester refreshRequester;

  Impl() {
    queryWorkers.setMaxThreadCount(2);
    queryWorkers.setExpiryTimeout(30000);
    activationWorkers.setMaxThreadCount(2);
    activationWorkers.setExpiryTimeout(30000);
  }

  [[nodiscard]] bool hasQueryCapacity(const QString &caller) const {
    return activeQueryWork < maximumPendingQueries &&
           activeQueryWorkByCaller.value(caller) <
               maximumPendingQueriesPerCaller;
  }

  void reserveQueryWork(const QString &caller) {
    ++activeQueryWork;
    ++activeQueryWorkByCaller[caller];
  }

  void retireQueryWork(const QString &caller) {
    Q_ASSERT(activeQueryWork > 0);
    --activeQueryWork;
    const auto found = activeQueryWorkByCaller.find(caller);
    Q_ASSERT(found != activeQueryWorkByCaller.end());
    Q_ASSERT(found.value() > 0);
    if (--found.value() == 0)
      activeQueryWorkByCaller.erase(found);
  }
};

LauncherService::LauncherService(LauncherCore &core, QDBusConnection connection,
                                 QStringList favoriteDesktopIds,
                                 QObject *parent)
    : QObject(parent), impl_(std::make_unique<Impl>()), core_(core),
      connection_(std::move(connection)) {
  qDBusRegisterMetaType<HyprShelld::Launcher1::ApplicationRow>();
  qDBusRegisterMetaType<HyprShelld::Launcher1::ApplicationRows>();
  qDBusRegisterMetaType<HyprShelld::Launcher1::QueryRow>();
  qDBusRegisterMetaType<HyprShelld::Launcher1::QueryRows>();
  qDBusRegisterMetaType<HyprShelld::Launcher1::ActionRow>();
  qDBusRegisterMetaType<HyprShelld::Launcher1::ActionRows>();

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

LauncherService::~LauncherService() {
  for (const auto &pending : std::as_const(impl_->pendingQueries)) {
    pending->canceled.store(true, std::memory_order_release);
  }
  impl_->queryWorkers.clear();
  impl_->activationWorkers.clear();
  impl_->queryWorkers.waitForDone();
  impl_->activationWorkers.waitForDone();
}

QString LauncherService::catalogStatus() const { return catalogStatus_; }

qulonglong LauncherService::catalogGeneration() const {
  return catalogGeneration_;
}

QString LauncherService::catalogError() const { return catalogError_; }

bool LauncherService::replaceFavoriteDesktopIds(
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
      emit CatalogChanged(catalogStatus_, catalogGeneration_, catalogError_);
    }
    return false;
  }

  favoriteDesktopIds_ = favoriteDesktopIds;
  catalogGeneration_ = ++lastProjectionGeneration_;
  impl_->projectionGeneration.store(catalogGeneration_,
                                    std::memory_order_release);
  emit CatalogChanged(catalogStatus_, catalogGeneration_, catalogError_);
  return true;
}

bool LauncherService::projectionStillCurrent(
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

bool LauncherService::applyCatalogState(const QString &status,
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
    emit CatalogChanged(catalogStatus_, catalogGeneration_, catalogError_);
  }
  return true;
}

void LauncherService::setCatalogRefreshRequester(
    CatalogRefreshRequester requester) {
  impl_->refreshRequester = std::move(requester);
}

QString LauncherService::GetCatalogState(qulonglong &generation,
                                         QString &errorCode) const {
  generation = catalogGeneration_;
  errorCode = catalogError_;
  return catalogStatus_;
}

QString LauncherService::RefreshCatalog(qulonglong &generation,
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
                QStringLiteral("The bounded Launcher1 refresh queue is full"));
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

HyprShelld::Launcher1::ApplicationRows
LauncherService::ListApplications(const qulonglong expectedGeneration,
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
    reportError(
        invalidArgumentError,
        QStringLiteral("The browse request is outside Launcher1 bounds"));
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
                QStringLiteral("The expected Launcher projection is stale"));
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
        QStringLiteral("The Launcher projection changed during browse"));
    return {};
  }

  HyprShelld::Launcher1::ApplicationRows rows;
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
        QStringLiteral("The Launcher projection changed during browse"));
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

HyprShelld::Launcher1::QueryRows LauncherService::QueryApplications(
    const QString &requestId, const qulonglong expectedGeneration,
    const QString &query, const QString &category, const uint limit,
    qulonglong &generation) {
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
        QStringLiteral("The application query is outside Launcher1 bounds"));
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
                QStringLiteral("The expected Launcher projection is stale"));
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
          QStringLiteral("The Launcher projection changed during query"));
      return {};
    }
    HyprShelld::Launcher1::QueryRows rows;
    rows.reserve(result->applications().size());
    for (const auto &application : result->applications()) {
      if (const auto row = queryRow(application))
        rows.append(*row);
    }
    if (!projectionStillCurrent(projectionGeneration, sourceCatalogGeneration,
                                favoriteDesktopIds)) {
      reportError(
          staleCatalogError,
          QStringLiteral("The Launcher projection changed during query"));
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
  const auto key = requestKey(caller, requestId);
  if (impl_->pendingQueries.contains(key)) {
    reportError(
        requestConflictError,
        QStringLiteral("The caller already owns this pending request ID"));
    return {};
  }
  if (!impl_->hasQueryCapacity(caller)) {
    reportError(tooManyRequestsError,
                QStringLiteral("The bounded Launcher1 query queue is full"));
    return {};
  }

  auto pending = std::make_shared<Impl::PendingQuery>();
  pending->request = request;
  impl_->pendingQueries.insert(key, pending);
  impl_->reserveQueryWork(caller);
  setDelayedReply(true);

  const auto parsed = *parsedCategory;
  auto *const service = this;
  impl_->queryWorkers.start([service, pending, key, caller,
                             projectionGeneration, sourceCatalogGeneration,
                             query, parsed, favoriteDesktopIds, limit]() {
    std::optional<ApplicationQueryResult> result;
    if (!pending->canceled.load(std::memory_order_acquire) &&
        service->impl_->projectionGeneration.load(std::memory_order_acquire) ==
            projectionGeneration) {
      result = service->core_.query(query, parsed, favoriteDesktopIds, limit);
    }
    QMetaObject::invokeMethod(
        service,
        [service, pending, key, caller, projectionGeneration,
         sourceCatalogGeneration, favoriteDesktopIds,
         result = std::move(result)]() mutable {
          service->impl_->retireQueryWork(caller);
          const auto current = service->impl_->pendingQueries.find(key);
          if (current == service->impl_->pendingQueries.end() ||
              current.value() != pending) {
            return;
          }
          service->impl_->pendingQueries.erase(current);
          if (pending->canceled.load(std::memory_order_acquire)) {
            return;
          }
          if (!result &&
              service->impl_->projectionGeneration.load(
                  std::memory_order_acquire) != projectionGeneration) {
            service->connection_.send(pending->request.createErrorReply(
                staleCatalogError,
                QStringLiteral(
                    "The Launcher projection changed during query")));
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
                    "The Launcher projection changed during query")));
            return;
          }

          HyprShelld::Launcher1::QueryRows rows;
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

void LauncherService::CancelQuery(const QString &requestId) {
  if (!validRequestId(requestId)) {
    reportError(invalidArgumentError,
                QStringLiteral("The request ID is outside Launcher1 bounds"));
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
  const auto key = requestKey(caller, requestId);
  const auto found = impl_->pendingQueries.find(key);
  if (found == impl_->pendingQueries.end())
    return;
  const auto pending = found.value();
  impl_->pendingQueries.erase(found);
  pending->canceled.store(true, std::memory_order_release);
  connection_.send(pending->request.createErrorReply(
      requestCanceledError,
      QStringLiteral("The application query was canceled")));
}

HyprShelld::Launcher1::ActionRows
LauncherService::ListActions(const qulonglong expectedGeneration,
                             const QString &desktopId,
                             qulonglong &generation) const {
  generation = 0;
  if (expectedGeneration == 0 ||
      !boundedDisplayText(desktopId, maximumDesktopIdCodeUnits, false)) {
    reportError(
        invalidArgumentError,
        QStringLiteral("The action-list request is outside Launcher1 bounds"));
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
                QStringLiteral("The expected Launcher projection is stale"));
    return {};
  }
  const auto *application = snapshot->application(desktopId);
  if (!application) {
    reportError(
        entryUnavailableError,
        QStringLiteral("The application is not in this catalog generation"));
    return {};
  }

  HyprShelld::Launcher1::ActionRows rows;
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
        QStringLiteral("The Launcher projection changed during actions"));
    return {};
  }
  generation = projectionGeneration;
  return rows;
}

QString LauncherService::Activate(const qulonglong expectedGeneration,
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
        QStringLiteral("The activation request is outside Launcher1 bounds"));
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
  if (impl_->pendingActivations >= maximumPendingActivations) {
    reportError(
        tooManyRequestsError,
        QStringLiteral("The bounded Launcher1 activation queue is full"));
    return {};
  }

  const auto request = message();
  ++impl_->pendingActivations;
  setDelayedReply(true);
  auto *const service = this;
  impl_->activationWorkers.start([service, request, activationRequest,
                                  projectionGeneration]() {
    const auto result = service->impl_->projectionGeneration.load(
                            std::memory_order_acquire) == projectionGeneration
                            ? service->core_.activate(activationRequest)
                            : ApplicationActivationResult(
                                  ApplicationActivationStatus::StaleCatalog);
    QMetaObject::invokeMethod(
        service,
        [service, request, result]() {
          Q_ASSERT(service->impl_->pendingActivations > 0);
          --service->impl_->pendingActivations;
          auto reply = request.createReply();
          reply.setArguments({
              activationStatusName(result.status()),
          });
          service->connection_.send(reply);
        },
        Qt::QueuedConnection);
  });
  return {};
}

void LauncherService::reportError(const QString &name,
                                  const QString &message) const {
  if (calledFromDBus())
    sendErrorReply(name, message);
}

} // namespace HyprShelld::Launchd
