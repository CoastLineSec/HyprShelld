#pragma once

#include "application_category.h"
#include "application_ranker.h"

#include <QString>
#include <QVector>
#include <QtTypes>

#include <expected>
#include <memory>
#include <optional>

namespace HyprShelld::Searchd {

inline constexpr qsizetype maximumDesktopIdCodeUnits = 512;
inline constexpr qsizetype maximumActionIdCodeUnits = 256;
inline constexpr qsizetype maximumActivationTokenCodeUnits = 4096;

enum class ApplicationCatalogValidationError {
  InvalidDesktopId,
  DuplicateDesktopId,
  InvalidActionId,
  DuplicateActionId,
};

class ApplicationCatalogSnapshot final {
public:
  [[nodiscard]] static std::expected<ApplicationCatalogSnapshot,
                                     ApplicationCatalogValidationError>
  create(quint64 generation, QVector<ApplicationRecord> applications);

  [[nodiscard]] quint64 generation() const;
  [[nodiscard]] const QVector<ApplicationRecord> &applications() const;
  [[nodiscard]] const ApplicationRecord *
  application(QStringView desktopId) const;

private:
  ApplicationCatalogSnapshot(quint64 generation,
                             QVector<ApplicationRecord> applications);

  quint64 generation_ = 0;
  QVector<ApplicationRecord> applications_;
};

class ApplicationCatalogSource {
public:
  virtual ~ApplicationCatalogSource() = default;

  [[nodiscard]] virtual std::shared_ptr<const ApplicationCatalogSnapshot>
  snapshot() const = 0;
};

class ApplicationActivationRequest final {
public:
  ApplicationActivationRequest(quint64 catalogGeneration, QString desktopId,
                               std::optional<QString> actionId = std::nullopt,
                               QString activationToken = {});

  [[nodiscard]] quint64 catalogGeneration() const;
  [[nodiscard]] const QString &desktopId() const;
  [[nodiscard]] const std::optional<QString> &actionId() const;
  [[nodiscard]] const QString &activationToken() const;

  friend bool operator==(const ApplicationActivationRequest &,
                         const ApplicationActivationRequest &) = default;

private:
  quint64 catalogGeneration_ = 0;
  QString desktopId_;
  std::optional<QString> actionId_;
  QString activationToken_;
};

enum class ApplicationActivationStatus {
  Accepted,
  CatalogUnavailable,
  StaleCatalog,
  EntryUnavailable,
  ActionUnavailable,
  TerminalUnavailable,
  ActivationContextUnavailable,
  LaunchRejected,
};

class ApplicationActivationResult final {
public:
  explicit ApplicationActivationResult(ApplicationActivationStatus status,
                                       QString diagnostic = {});

  [[nodiscard]] ApplicationActivationStatus status() const;
  [[nodiscard]] const QString &diagnostic() const;

  friend bool operator==(const ApplicationActivationResult &,
                         const ApplicationActivationResult &) = default;

private:
  ApplicationActivationStatus status_ =
      ApplicationActivationStatus::LaunchRejected;
  QString diagnostic_;
};

class ApplicationActivationBackend {
public:
  virtual ~ApplicationActivationBackend() = default;

  [[nodiscard]] virtual ApplicationActivationResult
  activate(const ApplicationActivationRequest &request) = 0;
};

class ApplicationBrowseResult final {
public:
  ApplicationBrowseResult(quint64 catalogGeneration,
                          QVector<ApplicationRecord> applications);

  [[nodiscard]] quint64 catalogGeneration() const;
  [[nodiscard]] const QVector<ApplicationRecord> &applications() const;

  friend bool operator==(const ApplicationBrowseResult &,
                         const ApplicationBrowseResult &) = default;

private:
  quint64 catalogGeneration_ = 0;
  QVector<ApplicationRecord> applications_;
};

class ApplicationQueryResult final {
public:
  ApplicationQueryResult(quint64 catalogGeneration,
                         QVector<RankedApplication> applications);

  [[nodiscard]] quint64 catalogGeneration() const;
  [[nodiscard]] const QVector<RankedApplication> &applications() const;

  friend bool operator==(const ApplicationQueryResult &,
                         const ApplicationQueryResult &) = default;

private:
  quint64 catalogGeneration_ = 0;
  QVector<RankedApplication> applications_;
};

// Selection is retained by stable desktop ID. If it disappeared, the first
// current result is selected; an empty result set has no selection.
[[nodiscard]] QString
selectedApplicationDesktopId(QStringView previousDesktopId,
                             const QVector<ApplicationRecord> &applications);

[[nodiscard]] QString
selectedApplicationDesktopId(QStringView previousDesktopId,
                             const QVector<RankedApplication> &applications);

[[nodiscard]] QStringList
missingFavoriteDesktopIds(const QStringList &favoriteDesktopIds,
                          const ApplicationCatalogSnapshot &snapshot);

class LauncherCore final {
public:
  LauncherCore(ApplicationCatalogSource &catalog,
               ApplicationActivationBackend &activation);

  [[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
  catalogSnapshot() const;

  [[nodiscard]] std::optional<ApplicationBrowseResult>
  applications(ApplicationCategory category,
               const QStringList &favoriteDesktopIds = {},
               qsizetype limit = -1) const;

  [[nodiscard]] std::optional<ApplicationQueryResult>
  query(QStringView text,
        ApplicationCategory category = ApplicationCategory::All,
        const QStringList &favoriteDesktopIds = {}, qsizetype limit = 32) const;

  [[nodiscard]] ApplicationActivationResult
  activate(const ApplicationActivationRequest &request);

private:
  ApplicationCatalogSource &catalog_;
  ApplicationActivationBackend &activation_;
};

} // namespace HyprShelld::Searchd
