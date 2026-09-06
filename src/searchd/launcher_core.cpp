#include "launcher_core.h"

#include <QChar>
#include <QSet>

#include <algorithm>
#include <limits>
#include <utility>

namespace HyprShelld::Searchd {
namespace {

[[nodiscard]] bool boundedNonControlText(const QStringView value,
                                         const qsizetype maximum,
                                         const bool allowEmpty) {
  if ((!allowEmpty && value.isEmpty()) || value.size() > maximum) {
    return false;
  }

  const auto text = value.toString();
  for (qsizetype index = 0; index < text.size(); ++index) {
    const auto codeUnit = text.at(index);
    if (codeUnit.isHighSurrogate()) {
      if (index + 1 >= text.size() || !text.at(index + 1).isLowSurrogate()) {
        return false;
      }
      ++index;
    } else if (codeUnit.isLowSurrogate()) {
      return false;
    }
  }

  for (const auto scalar : text.toUcs4()) {
    if (QChar::category(static_cast<char32_t>(scalar)) ==
        QChar::Other_Control) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool applicationLess(const ApplicationRecord &left,
                                   const ApplicationRecord &right) {
  const auto nameOrder = QString::compare(
      left.normalizedName(), right.normalizedName(), Qt::CaseSensitive);
  if (nameOrder != 0)
    return nameOrder < 0;
  return QString::compare(left.desktopId(), right.desktopId(),
                          Qt::CaseSensitive) < 0;
}

[[nodiscard]] QVector<ApplicationRecord>
browseSnapshot(const ApplicationCatalogSnapshot &snapshot,
               const ApplicationCategory category,
               const QStringList &favoriteDesktopIds, const qsizetype limit) {
  const auto maximum =
      limit < 0 ? std::numeric_limits<qsizetype>::max() : limit;
  if (maximum == 0)
    return {};

  QVector<ApplicationRecord> result;
  if (category == ApplicationCategory::Favorites) {
    QSet<QString> emitted;
    for (const auto &desktopId : favoriteDesktopIds) {
      if (emitted.contains(desktopId))
        continue;
      const auto *application = snapshot.application(desktopId);
      if (!application)
        continue;
      result.append(*application);
      emitted.insert(desktopId);
      if (result.size() == maximum)
        break;
    }
    return result;
  }

  for (const auto &application : snapshot.applications()) {
    if (applicationBelongsToCategory(application, category)) {
      result.append(application);
    }
  }
  std::sort(result.begin(), result.end(), applicationLess);
  if (result.size() > maximum) {
    result.erase(result.begin() + maximum, result.end());
  }
  return result;
}

[[nodiscard]] QVector<ApplicationRecord>
queryCandidates(const ApplicationCatalogSnapshot &snapshot,
                const ApplicationCategory category,
                const QStringList &favoriteDesktopIds) {
  QVector<ApplicationRecord> result;
  if (category == ApplicationCategory::Favorites) {
    QSet<QString> emitted;
    for (const auto &desktopId : favoriteDesktopIds) {
      if (emitted.contains(desktopId))
        continue;
      const auto *application = snapshot.application(desktopId);
      if (!application)
        continue;
      result.append(*application);
      emitted.insert(desktopId);
    }
    return result;
  }

  result.reserve(snapshot.applications().size());
  for (const auto &application : snapshot.applications()) {
    if (applicationBelongsToCategory(application, category)) {
      result.append(application);
    }
  }
  return result;
}

} // namespace

std::expected<ApplicationCatalogSnapshot, ApplicationCatalogValidationError>
ApplicationCatalogSnapshot::create(const quint64 generation,
                                   QVector<ApplicationRecord> applications) {
  QSet<QString> desktopIds;
  desktopIds.reserve(applications.size());
  for (const auto &application : applications) {
    if (!boundedNonControlText(application.desktopId(),
                               maximumDesktopIdCodeUnits, false)) {
      return std::unexpected(
          ApplicationCatalogValidationError::InvalidDesktopId);
    }
    if (desktopIds.contains(application.desktopId())) {
      return std::unexpected(
          ApplicationCatalogValidationError::DuplicateDesktopId);
    }
    desktopIds.insert(application.desktopId());

    QSet<QString> actionIds;
    actionIds.reserve(application.actions().size());
    for (const auto &action : application.actions()) {
      if (!boundedNonControlText(action.id(), maximumActionIdCodeUnits,
                                 false)) {
        return std::unexpected(
            ApplicationCatalogValidationError::InvalidActionId);
      }
      if (actionIds.contains(action.id())) {
        return std::unexpected(
            ApplicationCatalogValidationError::DuplicateActionId);
      }
      actionIds.insert(action.id());
    }
  }
  return ApplicationCatalogSnapshot(generation, std::move(applications));
}

ApplicationCatalogSnapshot::ApplicationCatalogSnapshot(
    const quint64 generation, QVector<ApplicationRecord> applications)
    : generation_(generation), applications_(std::move(applications)) {}

quint64 ApplicationCatalogSnapshot::generation() const { return generation_; }

const QVector<ApplicationRecord> &
ApplicationCatalogSnapshot::applications() const {
  return applications_;
}

const ApplicationRecord *
ApplicationCatalogSnapshot::application(const QStringView desktopId) const {
  for (const auto &candidate : applications_) {
    if (candidate.desktopId() == desktopId)
      return &candidate;
  }
  return nullptr;
}

ApplicationActivationRequest::ApplicationActivationRequest(
    const quint64 catalogGeneration, QString desktopId,
    std::optional<QString> actionId, QString activationToken)
    : catalogGeneration_(catalogGeneration), desktopId_(std::move(desktopId)),
      actionId_(std::move(actionId)),
      activationToken_(std::move(activationToken)) {}

quint64 ApplicationActivationRequest::catalogGeneration() const {
  return catalogGeneration_;
}

const QString &ApplicationActivationRequest::desktopId() const {
  return desktopId_;
}

const std::optional<QString> &ApplicationActivationRequest::actionId() const {
  return actionId_;
}

const QString &ApplicationActivationRequest::activationToken() const {
  return activationToken_;
}

ApplicationActivationResult::ApplicationActivationResult(
    const ApplicationActivationStatus status, QString diagnostic)
    : status_(status), diagnostic_(std::move(diagnostic)) {}

ApplicationActivationStatus ApplicationActivationResult::status() const {
  return status_;
}

const QString &ApplicationActivationResult::diagnostic() const {
  return diagnostic_;
}

QString
selectedApplicationDesktopId(const QStringView previousDesktopId,
                             const QVector<ApplicationRecord> &applications) {
  for (const auto &application : applications) {
    if (application.desktopId() == previousDesktopId) {
      return application.desktopId();
    }
  }
  return applications.isEmpty() ? QString{} : applications.first().desktopId();
}

QString
selectedApplicationDesktopId(const QStringView previousDesktopId,
                             const QVector<RankedApplication> &applications) {
  for (const auto &application : applications) {
    if (application.application().desktopId() == previousDesktopId) {
      return application.application().desktopId();
    }
  }
  return applications.isEmpty()
             ? QString{}
             : applications.first().application().desktopId();
}

QStringList
missingFavoriteDesktopIds(const QStringList &favoriteDesktopIds,
                          const ApplicationCatalogSnapshot &snapshot) {
  QStringList result;
  QSet<QString> seen;
  for (const auto &desktopId : favoriteDesktopIds) {
    if (seen.contains(desktopId))
      continue;
    seen.insert(desktopId);
    if (!snapshot.application(desktopId))
      result.append(desktopId);
  }
  return result;
}

ApplicationBrowseResult::ApplicationBrowseResult(
    const quint64 catalogGeneration, QVector<ApplicationRecord> applications)
    : catalogGeneration_(catalogGeneration),
      applications_(std::move(applications)) {}

quint64 ApplicationBrowseResult::catalogGeneration() const {
  return catalogGeneration_;
}

const QVector<ApplicationRecord> &
ApplicationBrowseResult::applications() const {
  return applications_;
}

ApplicationQueryResult::ApplicationQueryResult(
    const quint64 catalogGeneration, QVector<RankedApplication> applications)
    : catalogGeneration_(catalogGeneration),
      applications_(std::move(applications)) {}

quint64 ApplicationQueryResult::catalogGeneration() const {
  return catalogGeneration_;
}

const QVector<RankedApplication> &ApplicationQueryResult::applications() const {
  return applications_;
}

LauncherCore::LauncherCore(ApplicationCatalogSource &catalog,
                           ApplicationActivationBackend &activation)
    : catalog_(catalog), activation_(activation) {}

std::shared_ptr<const ApplicationCatalogSnapshot>
LauncherCore::catalogSnapshot() const {
  return catalog_.snapshot();
}

std::optional<ApplicationBrowseResult>
LauncherCore::applications(const ApplicationCategory category,
                           const QStringList &favoriteDesktopIds,
                           const qsizetype limit) const {
  const auto snapshot = catalog_.snapshot();
  if (!snapshot)
    return std::nullopt;
  return ApplicationBrowseResult(
      snapshot->generation(),
      browseSnapshot(*snapshot, category, favoriteDesktopIds, limit));
}

std::optional<ApplicationQueryResult>
LauncherCore::query(const QStringView text, const ApplicationCategory category,
                    const QStringList &favoriteDesktopIds,
                    const qsizetype limit) const {
  const auto snapshot = catalog_.snapshot();
  if (!snapshot)
    return std::nullopt;
  const auto normalizedQuery = normalizeApplicationSearchText(text);
  if (normalizedQuery.isEmpty()) {
    return ApplicationQueryResult(snapshot->generation(), {});
  }

  const auto candidates =
      queryCandidates(*snapshot, category, favoriteDesktopIds);
  return ApplicationQueryResult(
      snapshot->generation(),
      ApplicationRanker::rank(candidates, normalizedQuery, favoriteDesktopIds,
                              limit));
}

ApplicationActivationResult
LauncherCore::activate(const ApplicationActivationRequest &request) {
  if (!boundedNonControlText(request.desktopId(), maximumDesktopIdCodeUnits,
                             false)) {
    return ApplicationActivationResult(
        ApplicationActivationStatus::EntryUnavailable);
  }
  if (request.actionId() &&
      !boundedNonControlText(*request.actionId(), maximumActionIdCodeUnits,
                             false)) {
    return ApplicationActivationResult(
        ApplicationActivationStatus::ActionUnavailable);
  }
  if (!boundedNonControlText(request.activationToken(),
                             maximumActivationTokenCodeUnits, true)) {
    return ApplicationActivationResult(
        ApplicationActivationStatus::ActivationContextUnavailable);
  }

  const auto snapshot = catalog_.snapshot();
  if (!snapshot) {
    return ApplicationActivationResult(
        ApplicationActivationStatus::CatalogUnavailable);
  }
  if (request.catalogGeneration() != snapshot->generation()) {
    return ApplicationActivationResult(
        ApplicationActivationStatus::StaleCatalog);
  }
  const auto *application = snapshot->application(request.desktopId());
  if (!application) {
    return ApplicationActivationResult(
        ApplicationActivationStatus::EntryUnavailable);
  }
  if (request.actionId() && (!application->action(*request.actionId()) ||
                             request.actionId()->isEmpty())) {
    return ApplicationActivationResult(
        ApplicationActivationStatus::ActionUnavailable);
  }
  return activation_.activate(request);
}

} // namespace HyprShelld::Searchd
