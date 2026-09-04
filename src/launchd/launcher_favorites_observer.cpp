#include "launcher_favorites_observer.h"

#include "config/launcher_favorites.h"
#include "launcher_service.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QMetaType>

#include <optional>
#include <utility>

namespace HyprShelld::Launchd {
namespace {

const QString serviceName = QStringLiteral("org.hyprshelld.Config1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Config1");
const QString interfaceName = QStringLiteral("org.hyprshelld.Config1");
const QString propertiesInterface =
    QStringLiteral("org.freedesktop.DBus.Properties");
const QString busService = QStringLiteral("org.freedesktop.DBus");
const QString busPath = QStringLiteral("/org/freedesktop/DBus");
const QString busInterface = QStringLiteral("org.freedesktop.DBus");
const QString favoritesProperty = QStringLiteral("LauncherFavoriteDesktopIds");
const QString revisionProperty = QStringLiteral("Revision");
constexpr int callTimeoutMs = 3000;

struct Projection final {
  QStringList desktopIds;
  qulonglong revision = 0;
};

[[nodiscard]] QVariant unwrapped(const QVariant &value) {
  if (value.metaType() == QMetaType::fromType<QDBusVariant>()) {
    return value.value<QDBusVariant>().variant();
  }
  return value;
}

[[nodiscard]] std::optional<qulonglong>
decodeRevision(const QVariantMap &properties) {
  const auto found = properties.constFind(revisionProperty);
  if (found == properties.cend())
    return std::nullopt;
  const auto value = unwrapped(*found);
  if (value.metaType().id() != QMetaType::ULongLong) {
    return std::nullopt;
  }
  return value.toULongLong();
}

[[nodiscard]] std::optional<Projection>
decodeProjection(const QVariantMap &properties) {
  const auto favorites = properties.constFind(favoritesProperty);
  const auto revision = decodeRevision(properties);
  if (favorites == properties.cend() || !revision)
    return std::nullopt;

  const auto value = unwrapped(*favorites);
  if (value.metaType() != QMetaType::fromType<QStringList>()) {
    return std::nullopt;
  }
  const auto desktopIds = value.toStringList();
  if (!LauncherFavorites::isValid(desktopIds))
    return std::nullopt;
  return Projection{desktopIds, *revision};
}

[[nodiscard]] bool isUniqueBusName(const QStringView name) {
  return name.startsWith(u':') && name.size() > 1;
}

} // namespace

LauncherFavoritesObserver::LauncherFavoritesObserver(LauncherService &service,
                                                     QDBusConnection connection,
                                                     QObject *parent)
    : QObject(parent), service_(service), connection_(std::move(connection)) {
  serviceWatcher_ = new QDBusServiceWatcher(
      serviceName, connection_, QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(serviceWatcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
          &LauncherFavoritesObserver::serviceOwnerChanged);
  connection_.connect(
      serviceName, objectPath, propertiesInterface,
      QStringLiteral("PropertiesChanged"), this,
      SLOT(propertiesChanged(QString, QVariantMap, QStringList)));
}

void LauncherFavoritesObserver::start() {
  if (started_)
    return;
  started_ = true;
  resolveOwner();
}

void LauncherFavoritesObserver::serviceOwnerChanged(const QString &name,
                                                    const QString &oldOwner,
                                                    const QString &newOwner) {
  Q_UNUSED(name)
  Q_UNUSED(oldOwner)
  if (!started_)
    return;

  ++generation_;
  owner_ = newOwner;
  clearProjection(true);
  if (!owner_.isEmpty())
    refresh();
}

void LauncherFavoritesObserver::propertiesChanged(
    const QString &changedInterface, const QVariantMap &changed,
    const QStringList &invalidated) {
  if (!started_ || changedInterface != interfaceName)
    return;
  if (!calledFromDBus() || message().service() != owner_)
    return;

  const auto favoritesChanged = changed.contains(favoritesProperty);
  const auto revisionChanged = changed.contains(revisionProperty);
  const auto favoritesInvalidated = invalidated.contains(favoritesProperty);
  const auto revisionInvalidated = invalidated.contains(revisionProperty);
  if (!favoritesChanged && !revisionChanged && !favoritesInvalidated &&
      !revisionInvalidated) {
    return;
  }
  if (favoritesInvalidated || revisionInvalidated) {
    invalidateAndRefresh();
    return;
  }

  const auto incomingRevision = decodeRevision(changed);
  if (revisionChanged && !incomingRevision) {
    invalidateAndRefresh();
    return;
  }

  if (!favoritesChanged) {
    if (projectionEstablished_ && incomingRevision &&
        (!revisionKnown_ || *incomingRevision >= revision_)) {
      revision_ = *incomingRevision;
      revisionKnown_ = true;
    }
    return;
  }

  if (!incomingRevision) {
    invalidateAndRefresh();
    return;
  }
  if (revisionKnown_ && *incomingRevision < revision_)
    return;

  const auto projection = decodeProjection(changed);
  if (!projection) {
    if (!revisionKnown_ || *incomingRevision > revision_) {
      revision_ = *incomingRevision;
      revisionKnown_ = true;
    }
    invalidateAndRefresh();
    return;
  }
  if (revisionKnown_ && projection->revision == revision_ &&
      projectionEstablished_ && projection->desktopIds != desktopIds_) {
    invalidateAndRefresh();
    return;
  }

  ++generation_;
  if (!applyProjection(projection->desktopIds, projection->revision)) {
    clearProjection(false);
  }
}

void LauncherFavoritesObserver::resolveOwner() {
  auto request = QDBusMessage::createMethodCall(
      busService, busPath, busInterface, QStringLiteral("GetNameOwner"));
  request.setArguments({serviceName});

  const auto generation = ++generation_;
  auto *watcher = new QDBusPendingCallWatcher(
      connection_.asyncCall(request, callTimeoutMs), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, watcher, generation] {
            const QDBusPendingReply<QString> reply = *watcher;
            watcher->deleteLater();
            if (generation != generation_)
              return;

            if (reply.isError() || !isUniqueBusName(reply.value())) {
              owner_.clear();
              clearProjection(true);
              refresh();
              return;
            }
            owner_ = reply.value();
            refresh();
          });
}

void LauncherFavoritesObserver::refresh() {
  const auto expectedOwner = owner_;
  auto request = QDBusMessage::createMethodCall(
      expectedOwner.isEmpty() ? serviceName : expectedOwner, objectPath,
      propertiesInterface, QStringLiteral("GetAll"));
  request.setArguments({interfaceName});

  const auto generation = ++generation_;
  auto *watcher = new QDBusPendingCallWatcher(
      connection_.asyncCall(request, callTimeoutMs), this);
  connect(
      watcher, &QDBusPendingCallWatcher::finished, this,
      [this, watcher, generation, expectedOwner] {
        const QDBusPendingReply<QVariantMap> reply = *watcher;
        watcher->deleteLater();
        if (generation != generation_)
          return;
        if (reply.isError()) {
          clearProjection(false);
          return;
        }

        if (expectedOwner.isEmpty() || owner_ != expectedOwner) {
          clearProjection(false);
          return;
        }

        const auto projection = decodeProjection(reply.value());
        if (!projection) {
          if (const auto revision = decodeRevision(reply.value());
              revision && (!revisionKnown_ || *revision > revision_)) {
            revision_ = *revision;
            revisionKnown_ = true;
          }
          clearProjection(false);
          return;
        }
        if (revisionKnown_ && projection->revision < revision_)
          return;
        if (revisionKnown_ && projection->revision == revision_ &&
            projectionEstablished_ && projection->desktopIds != desktopIds_) {
          clearProjection(false);
          return;
        }
        if (!applyProjection(projection->desktopIds, projection->revision)) {
          clearProjection(false);
        }
      });
}

void LauncherFavoritesObserver::invalidateAndRefresh() {
  ++generation_;
  clearProjection(false);
  if (!owner_.isEmpty())
    refresh();
}

void LauncherFavoritesObserver::clearProjection(const bool resetRevision) {
  static_cast<void>(service_.replaceFavoriteDesktopIds({}));
  desktopIds_.clear();
  projectionEstablished_ = false;
  if (resetRevision) {
    revision_ = 0;
    revisionKnown_ = false;
  }
}

bool LauncherFavoritesObserver::applyProjection(const QStringList &desktopIds,
                                                const qulonglong revision) {
  if (!service_.replaceFavoriteDesktopIds(desktopIds))
    return false;
  desktopIds_ = desktopIds;
  revision_ = revision;
  revisionKnown_ = true;
  projectionEstablished_ = true;
  return true;
}

} // namespace HyprShelld::Launchd
