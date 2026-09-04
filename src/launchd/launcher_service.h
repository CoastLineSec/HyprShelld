#pragma once

#include "config/launcher_favorites.h"
#include "launcher1_dbus_types.h"
#include "launcher_core.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtTypes>

#include <functional>
#include <memory>

namespace HyprShelld::Launchd {

inline constexpr uint maximumLauncherPageSize = 64;
inline constexpr uint maximumLauncherPageOffset = 65535;
inline constexpr qsizetype maximumLauncherFavoriteDesktopIds =
    LauncherFavorites::maximumDesktopIds;
inline constexpr qsizetype maximumLauncherRequestIdCodeUnits = 128;
inline constexpr qsizetype maximumLauncherQueryCodeUnits = 256;

class LauncherService final : public QObject, protected QDBusContext {
  Q_OBJECT

public:
  using CatalogRefreshCompletion = std::function<void(
      QString status, qulonglong generation, QString errorCode)>;
  using CatalogRefreshRequester =
      std::function<bool(CatalogRefreshCompletion completion)>;

  LauncherService(LauncherCore &core, QDBusConnection connection,
                  QStringList favoriteDesktopIds = {},
                  QObject *parent = nullptr);
  ~LauncherService() override;

  LauncherService(const LauncherService &) = delete;
  LauncherService &operator=(const LauncherService &) = delete;

  [[nodiscard]] QString catalogStatus() const;
  [[nodiscard]] qulonglong catalogGeneration() const;
  [[nodiscard]] QString catalogError() const;

  // Replaces the complete ordered configuration projection. Missing catalog
  // identities are valid and remain retained for Settings to repair. Invalid
  // or duplicate identities leave the current projection unchanged.
  [[nodiscard]] bool
  replaceFavoriteDesktopIds(const QStringList &favoriteDesktopIds);

  // Accepts only coherent closed states. Ready/degraded must identify the
  // exact immutable snapshot currently owned by LauncherCore.
  [[nodiscard]] bool applyCatalogState(const QString &status,
                                       qulonglong generation,
                                       const QString &errorCode);

  void setCatalogRefreshRequester(CatalogRefreshRequester requester);

public slots:
  QString GetCatalogState(qulonglong &generation, QString &errorCode) const;

  QString RefreshCatalog(qulonglong &generation, QString &errorCode);

  HyprShelld::Launcher1::ApplicationRows
  ListApplications(qulonglong expectedGeneration, const QString &category,
                   uint offset, uint limit, qulonglong &generation,
                   uint &nextOffset, bool &hasMore) const;

  HyprShelld::Launcher1::QueryRows
  QueryApplications(const QString &requestId, qulonglong expectedGeneration,
                    const QString &query, const QString &category, uint limit,
                    qulonglong &generation);

  void CancelQuery(const QString &requestId);

  HyprShelld::Launcher1::ActionRows ListActions(qulonglong expectedGeneration,
                                                const QString &desktopId,
                                                qulonglong &generation) const;

  QString Activate(qulonglong expectedGeneration, const QString &desktopId,
                   const QString &actionId, const QString &activationToken);

signals:
  void CatalogChanged(const QString &status, qulonglong generation,
                      const QString &errorCode);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  LauncherCore &core_;
  QDBusConnection connection_;
  QStringList favoriteDesktopIds_;
  QString catalogStatus_ = QStringLiteral("initializing");
  // Launcher1 exposes a revision of the complete visible projection. The
  // source catalog revision remains private and is used only for core calls.
  qulonglong catalogGeneration_ = 0;
  qulonglong sourceCatalogGeneration_ = 0;
  qulonglong lastProjectionGeneration_ = 0;
  bool projectionUsable_ = false;
  QString catalogError_ = QStringLiteral("none");

  [[nodiscard]] bool
  projectionStillCurrent(qulonglong generation,
                         qulonglong sourceCatalogGeneration,
                         const QStringList &favoriteDesktopIds) const;
  void reportError(const QString &name, const QString &message) const;
};

} // namespace HyprShelld::Launchd
