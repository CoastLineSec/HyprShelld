#include "search_settings_observer.h"

#include "search_service.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QMetaType>

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <utility>

namespace HyprShelld::Searchd {
namespace {

const QString serviceName = QStringLiteral("org.hyprshelld.Config1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Config1");
const QString interfaceName = QStringLiteral("org.hyprshelld.Config1");
const QString propertiesInterface =
    QStringLiteral("org.freedesktop.DBus.Properties");
const QString busService = QStringLiteral("org.freedesktop.DBus");
const QString busPath = QStringLiteral("/org/freedesktop/DBus");
const QString busInterface = QStringLiteral("org.freedesktop.DBus");
const QString revisionProperty = QStringLiteral("Revision");
constexpr int callTimeoutMs = 3000;

const std::array<QString, 19> searchProperties{
    QStringLiteral("SearchDefaultSurfaceMode"),
    QStringLiteral("SearchApplicationResultsEnabled"),
    QStringLiteral("SearchWebResultsEnabled"),
    QStringLiteral("SearchWebEngine"),
    QStringLiteral("SearchFilesystemEnabled"),
    QStringLiteral("SearchFilesystemRoots"),
    QStringLiteral("SearchFilesystemIncludeHidden"),
    QStringLiteral("SearchFilesystemFollowSymlinks"),
    QStringLiteral("SearchFilesystemIncludeNestedMounts"),
    QStringLiteral("SearchFilesystemAllowRemoteFilesystems"),
    QStringLiteral("SearchFilesystemSearchTextAndMarkupContents"),
    QStringLiteral("SearchFilesystemSearchSourceCodeContents"),
    QStringLiteral("SearchFilesystemSearchDocumentContents"),
    QStringLiteral("SearchFilesystemSearchDocumentProperties"),
    QStringLiteral("SearchFilesystemSearchMediaMetadata"),
    QStringLiteral("SearchFilesystemSearchEmbeddedGpsLocation"),
    QStringLiteral("SearchFilesystemSearchUserExtendedAttributes"),
    QStringLiteral("SearchFilesystemMaximumExtractedInputSizeMiB"),
    QStringLiteral("SearchFilesystemShowMatchedExcerpts"),
};

struct Projection final {
  SearchExperienceConfig experience;
  SearchFilesystemConfig filesystem;
  qulonglong revision = 0;
};

[[nodiscard]] QVariant unwrapped(const QVariant &value) {
  if (value.metaType() == QMetaType::fromType<QDBusVariant>())
    return value.value<QDBusVariant>().variant();
  return value;
}

[[nodiscard]] std::optional<QString> readString(const QVariantMap &properties,
                                                const QString &name) {
  const auto found = properties.constFind(name);
  if (found == properties.cend())
    return std::nullopt;
  const auto value = unwrapped(*found);
  if (value.metaType().id() != QMetaType::QString)
    return std::nullopt;
  return value.toString();
}

[[nodiscard]] std::optional<bool> readBool(const QVariantMap &properties,
                                           const QString &name) {
  const auto found = properties.constFind(name);
  if (found == properties.cend())
    return std::nullopt;
  const auto value = unwrapped(*found);
  if (value.metaType().id() != QMetaType::Bool)
    return std::nullopt;
  return value.toBool();
}

[[nodiscard]] std::optional<uint> readUInt(const QVariantMap &properties,
                                           const QString &name) {
  const auto found = properties.constFind(name);
  if (found == properties.cend())
    return std::nullopt;
  const auto value = unwrapped(*found);
  if (value.metaType().id() != QMetaType::UInt)
    return std::nullopt;
  return value.toUInt();
}

[[nodiscard]] std::optional<qulonglong>
decodeRevision(const QVariantMap &properties) {
  const auto found = properties.constFind(revisionProperty);
  if (found == properties.cend())
    return std::nullopt;
  const auto value = unwrapped(*found);
  if (value.metaType().id() != QMetaType::ULongLong)
    return std::nullopt;
  return value.toULongLong();
}

[[nodiscard]] std::optional<SearchFilesystemRoots>
decodeRoots(const QVariantMap &properties) {
  const auto found =
      properties.constFind(QStringLiteral("SearchFilesystemRoots"));
  if (found == properties.cend())
    return std::nullopt;
  const auto value = unwrapped(*found);
  SearchFilesystemRoots roots;
  if (value.metaType() == QMetaType::fromType<SearchFilesystemRoots>()) {
    roots = value.value<SearchFilesystemRoots>();
  } else if (value.metaType() == QMetaType::fromType<QDBusArgument>()) {
    const auto argument = value.value<QDBusArgument>();
    if (argument.currentSignature() != QStringLiteral("a(sas)"))
      return std::nullopt;
    roots = qdbus_cast<SearchFilesystemRoots>(argument);
  } else {
    return std::nullopt;
  }
  SearchFilesystemRoots normalized;
  if (!SearchSettings::normalizeFilesystemRoots(roots, normalized))
    return std::nullopt;
  return normalized;
}

[[nodiscard]] std::optional<Projection>
decodeProjection(const QVariantMap &properties) {
  const auto defaultSurfaceMode =
      readString(properties, QStringLiteral("SearchDefaultSurfaceMode"));
  const auto applications =
      readBool(properties, QStringLiteral("SearchApplicationResultsEnabled"));
  const auto web =
      readBool(properties, QStringLiteral("SearchWebResultsEnabled"));
  const auto webEngine =
      readString(properties, QStringLiteral("SearchWebEngine"));
  const auto filesystemEnabled =
      readBool(properties, QStringLiteral("SearchFilesystemEnabled"));
  const auto roots = decodeRoots(properties);
  const auto includeHidden =
      readBool(properties, QStringLiteral("SearchFilesystemIncludeHidden"));
  const auto followSymlinks =
      readBool(properties, QStringLiteral("SearchFilesystemFollowSymlinks"));
  const auto includeNestedMounts = readBool(
      properties, QStringLiteral("SearchFilesystemIncludeNestedMounts"));
  const auto allowRemote = readBool(
      properties, QStringLiteral("SearchFilesystemAllowRemoteFilesystems"));
  const auto textAndMarkup =
      readBool(properties,
               QStringLiteral("SearchFilesystemSearchTextAndMarkupContents"));
  const auto sourceCode = readBool(
      properties, QStringLiteral("SearchFilesystemSearchSourceCodeContents"));
  const auto documentContents = readBool(
      properties, QStringLiteral("SearchFilesystemSearchDocumentContents"));
  const auto documentProperties = readBool(
      properties, QStringLiteral("SearchFilesystemSearchDocumentProperties"));
  const auto mediaMetadata = readBool(
      properties, QStringLiteral("SearchFilesystemSearchMediaMetadata"));
  const auto embeddedLocation = readBool(
      properties, QStringLiteral("SearchFilesystemSearchEmbeddedGpsLocation"));
  const auto extendedAttributes =
      readBool(properties,
               QStringLiteral("SearchFilesystemSearchUserExtendedAttributes"));
  const auto maximumInputSize =
      readUInt(properties,
               QStringLiteral("SearchFilesystemMaximumExtractedInputSizeMiB"));
  const auto excerpts = readBool(
      properties, QStringLiteral("SearchFilesystemShowMatchedExcerpts"));
  const auto revision = decodeRevision(properties);
  if (!defaultSurfaceMode || !applications || !web || !webEngine ||
      !filesystemEnabled || !roots || !includeHidden || !followSymlinks ||
      !includeNestedMounts || !allowRemote || !textAndMarkup || !sourceCode ||
      !documentContents || !documentProperties || !mediaMetadata ||
      !embeddedLocation || !extendedAttributes || !maximumInputSize ||
      !excerpts || !revision) {
    return std::nullopt;
  }

  Projection projection{
      .experience =
          SearchExperienceConfig{
              .defaultSurfaceMode = *defaultSurfaceMode,
              .applicationResultsEnabled = *applications,
              .webResultsEnabled = *web,
              .webEngine = *webEngine,
          },
      .filesystem =
          SearchFilesystemConfig{
              .enabled = *filesystemEnabled,
              .roots = *roots,
              .includeHidden = *includeHidden,
              .followSymlinks = *followSymlinks,
              .includeNestedMounts = *includeNestedMounts,
              .allowRemoteFilesystems = *allowRemote,
              .searchTextAndMarkupContents = *textAndMarkup,
              .searchSourceCodeContents = *sourceCode,
              .searchDocumentContents = *documentContents,
              .searchDocumentProperties = *documentProperties,
              .searchMediaMetadata = *mediaMetadata,
              .searchEmbeddedGpsLocation = *embeddedLocation,
              .searchUserExtendedAttributes = *extendedAttributes,
              .maximumExtractedInputSize =
                  static_cast<SearchFilesystemInputSizeMiB>(*maximumInputSize),
              .showMatchedExcerpts = *excerpts,
          },
      .revision = *revision,
  };
  SearchFilesystemConfig normalizedFilesystem;
  if (!SearchSettings::isValidExperience(projection.experience) ||
      !SearchSettings::normalizeFilesystem(projection.filesystem,
                                           normalizedFilesystem)) {
    return std::nullopt;
  }
  projection.filesystem = std::move(normalizedFilesystem);
  return projection;
}

[[nodiscard]] bool isUniqueBusName(const QStringView name) {
  return name.startsWith(u':') && name.size() > 1;
}

[[nodiscard]] bool touchesSearchSettings(const QVariantMap &changed,
                                         const QStringList &invalidated) {
  for (const auto &property : searchProperties) {
    if (changed.contains(property) || invalidated.contains(property))
      return true;
  }
  return false;
}

[[nodiscard]] bool containsAny(const QVariantMap &properties,
                               const std::span<const QString> names) {
  return std::ranges::any_of(
      names, [&](const QString &name) { return properties.contains(name); });
}

[[nodiscard]] std::optional<SearchExperienceConfig>
decodeExperienceGroup(const QVariantMap &properties) {
  const auto mode =
      readString(properties, QStringLiteral("SearchDefaultSurfaceMode"));
  const auto applications =
      readBool(properties, QStringLiteral("SearchApplicationResultsEnabled"));
  const auto web =
      readBool(properties, QStringLiteral("SearchWebResultsEnabled"));
  const auto engine = readString(properties, QStringLiteral("SearchWebEngine"));
  if (!mode || !applications || !web || !engine)
    return std::nullopt;
  SearchExperienceConfig result{
      .defaultSurfaceMode = *mode,
      .applicationResultsEnabled = *applications,
      .webResultsEnabled = *web,
      .webEngine = *engine,
  };
  return SearchSettings::isValidExperience(result)
             ? std::optional<SearchExperienceConfig>(std::move(result))
             : std::nullopt;
}

[[nodiscard]] std::optional<SearchFilesystemConfig>
decodeFilesystemGroup(const QVariantMap &properties) {
  const auto enabled =
      readBool(properties, QStringLiteral("SearchFilesystemEnabled"));
  const auto roots = decodeRoots(properties);
  const auto hidden =
      readBool(properties, QStringLiteral("SearchFilesystemIncludeHidden"));
  const auto symlinks =
      readBool(properties, QStringLiteral("SearchFilesystemFollowSymlinks"));
  const auto mounts = readBool(
      properties, QStringLiteral("SearchFilesystemIncludeNestedMounts"));
  const auto remote = readBool(
      properties, QStringLiteral("SearchFilesystemAllowRemoteFilesystems"));
  const auto textAndMarkup =
      readBool(properties,
               QStringLiteral("SearchFilesystemSearchTextAndMarkupContents"));
  const auto sourceCode = readBool(
      properties, QStringLiteral("SearchFilesystemSearchSourceCodeContents"));
  const auto documentContents = readBool(
      properties, QStringLiteral("SearchFilesystemSearchDocumentContents"));
  const auto documentProperties = readBool(
      properties, QStringLiteral("SearchFilesystemSearchDocumentProperties"));
  const auto mediaMetadata = readBool(
      properties, QStringLiteral("SearchFilesystemSearchMediaMetadata"));
  const auto embeddedLocation = readBool(
      properties, QStringLiteral("SearchFilesystemSearchEmbeddedGpsLocation"));
  const auto extendedAttributes =
      readBool(properties,
               QStringLiteral("SearchFilesystemSearchUserExtendedAttributes"));
  const auto maximumInputSize =
      readUInt(properties,
               QStringLiteral("SearchFilesystemMaximumExtractedInputSizeMiB"));
  const auto excerpts = readBool(
      properties, QStringLiteral("SearchFilesystemShowMatchedExcerpts"));
  if (!enabled || !roots || !hidden || !symlinks || !mounts || !remote ||
      !textAndMarkup || !sourceCode || !documentContents ||
      !documentProperties || !mediaMetadata || !embeddedLocation ||
      !extendedAttributes || !maximumInputSize || !excerpts)
    return std::nullopt;
  SearchFilesystemConfig result{
      .enabled = *enabled,
      .roots = *roots,
      .includeHidden = *hidden,
      .followSymlinks = *symlinks,
      .includeNestedMounts = *mounts,
      .allowRemoteFilesystems = *remote,
      .searchTextAndMarkupContents = *textAndMarkup,
      .searchSourceCodeContents = *sourceCode,
      .searchDocumentContents = *documentContents,
      .searchDocumentProperties = *documentProperties,
      .searchMediaMetadata = *mediaMetadata,
      .searchEmbeddedGpsLocation = *embeddedLocation,
      .searchUserExtendedAttributes = *extendedAttributes,
      .maximumExtractedInputSize =
          static_cast<SearchFilesystemInputSizeMiB>(*maximumInputSize),
      .showMatchedExcerpts = *excerpts,
  };
  SearchFilesystemConfig normalized;
  return SearchSettings::normalizeFilesystem(result, normalized)
             ? std::optional<SearchFilesystemConfig>(std::move(normalized))
             : std::nullopt;
}

} // namespace

SearchSettingsObserver::SearchSettingsObserver(SearchService &service,
                                               QDBusConnection connection,
                                               QObject *parent)
    : QObject(parent), service_(service), connection_(std::move(connection)) {
  qDBusRegisterMetaType<SearchFilesystemRoot>();
  qDBusRegisterMetaType<SearchFilesystemRoots>();
  serviceWatcher_ = new QDBusServiceWatcher(
      serviceName, connection_, QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(serviceWatcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
          &SearchSettingsObserver::serviceOwnerChanged);
  connection_.connect(
      serviceName, objectPath, propertiesInterface,
      QStringLiteral("PropertiesChanged"), this,
      SLOT(propertiesChanged(QString, QVariantMap, QStringList)));
}

void SearchSettingsObserver::start() {
  if (started_)
    return;
  started_ = true;
  resolveOwner();
}

void SearchSettingsObserver::serviceOwnerChanged(const QString &name,
                                                 const QString &oldOwner,
                                                 const QString &newOwner) {
  Q_UNUSED(name)
  Q_UNUSED(oldOwner)
  if (!started_)
    return;
  ++requestGeneration_;
  owner_ = newOwner;
  clearProjection(true);
  if (!owner_.isEmpty())
    refresh();
}

void SearchSettingsObserver::propertiesChanged(const QString &changedInterface,
                                               const QVariantMap &changed,
                                               const QStringList &invalidated) {
  if (!started_ || changedInterface != interfaceName ||
      !touchesSearchSettings(changed, invalidated)) {
    return;
  }
  if (!calledFromDBus() || message().service() != owner_)
    return;

  if (std::ranges::any_of(searchProperties, [&](const QString &property) {
        return invalidated.contains(property);
      })) {
    invalidateAndRefresh();
    return;
  }
  const auto incomingRevision = decodeRevision(changed);
  if (!incomingRevision) {
    invalidateAndRefresh();
    return;
  }
  if (revisionKnown_ && *incomingRevision < revision_)
    return;
  if (!projectionEstablished_) {
    invalidateAndRefresh();
    return;
  }

  const auto experienceNames =
      std::span<const QString>(searchProperties.data(), 4);
  const auto filesystemNames =
      std::span<const QString>(searchProperties.data() + 4, 15);
  const auto experienceTouched = containsAny(changed, experienceNames);
  const auto filesystemTouched = containsAny(changed, filesystemNames);
  auto nextExperience = experience_;
  auto nextFilesystem = filesystem_;
  if (experienceTouched) {
    const auto decoded = decodeExperienceGroup(changed);
    if (!decoded) {
      invalidateAndRefresh();
      return;
    }
    nextExperience = *decoded;
  }
  if (filesystemTouched) {
    const auto decoded = decodeFilesystemGroup(changed);
    if (!decoded) {
      invalidateAndRefresh();
      return;
    }
    nextFilesystem = *decoded;
  }
  if (revisionKnown_ && *incomingRevision == revision_ &&
      (nextExperience != experience_ || nextFilesystem != filesystem_)) {
    invalidateAndRefresh();
    return;
  }
  if (!applyProjection(nextExperience, nextFilesystem, *incomingRevision))
    invalidateAndRefresh();
}

void SearchSettingsObserver::resolveOwner() {
  auto request = QDBusMessage::createMethodCall(
      busService, busPath, busInterface, QStringLiteral("GetNameOwner"));
  request.setArguments({serviceName});
  const auto generation = ++requestGeneration_;
  auto *watcher = new QDBusPendingCallWatcher(
      connection_.asyncCall(request, callTimeoutMs), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, watcher, generation] {
            const QDBusPendingReply<QString> reply = *watcher;
            watcher->deleteLater();
            if (generation != requestGeneration_)
              return;
            if (reply.isError() || !isUniqueBusName(reply.value())) {
              owner_.clear();
              clearProjection(true);
              return;
            }
            owner_ = reply.value();
            refresh();
          });
}

void SearchSettingsObserver::refresh() {
  const auto expectedOwner = owner_;
  auto request = QDBusMessage::createMethodCall(
      expectedOwner.isEmpty() ? serviceName : expectedOwner, objectPath,
      propertiesInterface, QStringLiteral("GetAll"));
  request.setArguments({interfaceName});
  const auto generation = ++requestGeneration_;
  auto *watcher = new QDBusPendingCallWatcher(
      connection_.asyncCall(request, callTimeoutMs), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this,
          [this, watcher, generation, expectedOwner] {
            const QDBusPendingReply<QVariantMap> reply = *watcher;
            watcher->deleteLater();
            if (generation != requestGeneration_)
              return;
            if (reply.isError() || expectedOwner.isEmpty() ||
                owner_ != expectedOwner) {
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
                projectionEstablished_ &&
                (projection->experience != experience_ ||
                 projection->filesystem != filesystem_)) {
              clearProjection(false);
              return;
            }
            if (!applyProjection(projection->experience, projection->filesystem,
                                 projection->revision)) {
              clearProjection(false);
            }
          });
}

void SearchSettingsObserver::invalidateAndRefresh() {
  ++requestGeneration_;
  clearProjection(false);
  if (!owner_.isEmpty())
    refresh();
}

void SearchSettingsObserver::clearProjection(const bool resetRevision) {
  service_.clearSearchConfiguration();
  projectionEstablished_ = false;
  if (resetRevision) {
    revision_ = 0;
    revisionKnown_ = false;
  }
}

bool SearchSettingsObserver::applyProjection(
    const SearchExperienceConfig &experience,
    const SearchFilesystemConfig &filesystem, const qulonglong revision) {
  if (!service_.applySearchConfiguration(experience, filesystem, revision))
    return false;
  experience_ = experience;
  filesystem_ = filesystem;
  revision_ = revision;
  revisionKnown_ = true;
  projectionEstablished_ = true;
  return true;
}

} // namespace HyprShelld::Searchd
