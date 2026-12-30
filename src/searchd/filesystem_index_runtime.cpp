#include "filesystem_index_runtime.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>

#include <algorithm>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <shared_mutex>
#include <string_view>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>

#ifdef __linux__
#include <linux/openat2.h>
#endif

namespace HyprShelld::Searchd {

struct FilesystemPromotionGuard final {
  FilesystemPromotionGuard(std::shared_mutex &databaseIdentity,
                           std::mutex &state)
      : databaseLock(databaseIdentity), stateLock(state) {}

  std::unique_lock<std::shared_mutex> databaseLock;
  std::unique_lock<std::mutex> stateLock;
};

namespace {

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

[[nodiscard]] QString buildErrorCode(const FilesystemIndexError error) {
  switch (error) {
  case FilesystemIndexError::None:
    return QStringLiteral("none");
  case FilesystemIndexError::InvalidPolicy:
    return QStringLiteral("invalid-policy");
  case FilesystemIndexError::DatabaseLocationRejected:
    return QStringLiteral("database-location-rejected");
  case FilesystemIndexError::FilesystemCapabilityUnavailable:
    return QStringLiteral("filesystem-capability-unavailable");
  case FilesystemIndexError::ResourceLimitReached:
    return QStringLiteral("resource-limit-reached");
  case FilesystemIndexError::StorageFailure:
    return QStringLiteral("storage-failure");
  case FilesystemIndexError::DatabaseFailure:
    return QStringLiteral("database-failure");
  case FilesystemIndexError::GenerationExhausted:
    return QStringLiteral("generation-exhausted");
  case FilesystemIndexError::Cancelled:
    return QStringLiteral("cancelled");
  }
  return QStringLiteral("database-failure");
}

[[nodiscard]] int openPrivateDirectory(const std::filesystem::path &path) {
#ifdef SYS_openat2
  const auto &native = path.native();
  if (native.empty() || native.find('\0') != std::string::npos)
    return -1;
  open_how how{};
  how.flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW;
  how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
  return static_cast<int>(
      ::syscall(SYS_openat2, AT_FDCWD, native.c_str(), &how, sizeof(how)));
#else
  Q_UNUSED(path)
  errno = ENOSYS;
  return -1;
#endif
}

[[nodiscard]] bool
ensurePrivateDatabaseDirectory(const std::filesystem::path &databasePath) {
  const auto parent = databasePath.parent_path().lexically_normal();
  if (parent.empty() || !parent.is_absolute() || parent == "/")
    return false;

  auto current = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (current < 0)
    return false;
  bool trustedOwnedAnchor = false;
  for (const auto &part : parent.relative_path()) {
    const auto &name = part.native();
    if (name.empty() || name == "." || name == ".." ||
        name.find('/') != std::string::npos ||
        name.find('\0') != std::string::npos) {
      ::close(current);
      return false;
    }
    auto next = ::openat(current, name.c_str(),
                         O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    bool created = false;
    if (next < 0 && errno == ENOENT) {
      // Creation is permitted only below an already-opened, non-writable,
      // caller-owned anchor (normally the user's home/cache directory). This
      // prevents a startup path from creating an arbitrary tree directly
      // beneath a broad root-owned location such as /tmp.
      if (!trustedOwnedAnchor) {
        ::close(current);
        return false;
      }
      if (::mkdirat(current, name.c_str(), 0700) != 0 && errno != EEXIST) {
        ::close(current);
        return false;
      }
      next = ::openat(current, name.c_str(),
                      O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
      created = true;
    }
    if (next < 0) {
      ::close(current);
      return false;
    }

    struct stat attributes{};
    if (::fstat(next, &attributes) != 0 || !S_ISDIR(attributes.st_mode)) {
      ::close(next);
      ::close(current);
      return false;
    }
    const auto ownedAndNotWritableByOthers =
        attributes.st_uid == ::geteuid() &&
        (attributes.st_mode & (S_IWGRP | S_IWOTH)) == 0;
    if (trustedOwnedAnchor && !ownedAndNotWritableByOthers) {
      ::close(next);
      ::close(current);
      return false;
    }
    if (!trustedOwnedAnchor && ownedAndNotWritableByOthers)
      trustedOwnedAnchor = true;
    if (created &&
        (!ownedAndNotWritableByOthers || ::fchmod(next, 0700) != 0)) {
      ::close(next);
      ::close(current);
      return false;
    }
    ::close(current);
    current = next;
  }

  struct stat attributes{};
  const auto accepted =
      trustedOwnedAnchor && ::fstat(current, &attributes) == 0 &&
      S_ISDIR(attributes.st_mode) && attributes.st_uid == ::geteuid() &&
      ((attributes.st_mode & 07777) == 0700 || ::fchmod(current, 0700) == 0);
  ::close(current);
  return accepted;
}

enum class Cleanup { Interrupted, Delete };

[[nodiscard]] bool interruptedMember(std::string_view name,
                                     const std::string_view prefix) {
  if (!name.starts_with(prefix))
    return false;
  name.remove_prefix(prefix.size());
  const auto digits = name.find_first_not_of("0123456789");
  if (digits == 0 || name.empty())
    return false;
  if (digits == std::string_view::npos)
    return true;
  const auto tail = name.substr(digits);
  return tail == "-wal" || tail == "-shm" || tail == "-journal";
}

[[nodiscard]] bool cleanupDatabase(const std::filesystem::path &databasePath,
                                   const Cleanup mode, QString &errorCode) {
  const auto parent = databasePath.parent_path();
  const auto filename = databasePath.filename().native();
  if (parent.empty() || !parent.is_absolute() || filename.empty() ||
      filename.find('/') != std::string::npos ||
      filename.find('\0') != std::string::npos) {
    errorCode = QStringLiteral("database-location-rejected");
    return false;
  }

  const auto directory = openPrivateDirectory(parent);
  if (directory < 0) {
    if (errno == ENOENT) {
      errorCode = QStringLiteral("none");
      return true;
    }
    errorCode = errno == ENOSYS
                    ? QStringLiteral("filesystem-capability-unavailable")
                    : QStringLiteral("database-location-rejected");
    return false;
  }

  struct stat attributes{};
  if (::fstat(directory, &attributes) != 0 || !S_ISDIR(attributes.st_mode) ||
      attributes.st_uid != ::geteuid() ||
      (mode == Cleanup::Interrupted
           ? (attributes.st_mode & (S_IWGRP | S_IWOTH)) != 0
           : ::fchmod(directory, 0700) != 0)) {
    ::close(directory);
    errorCode = QStringLiteral("database-location-rejected");
    return false;
  }

  // Use the already verified descriptor throughout. Never follow a link,
  // descend into a subdirectory or remove a different user's cache member.
  auto *stream = ::flock(directory, LOCK_EX | LOCK_NB) == 0
                     ? ::fdopendir(directory)
                     : nullptr;
  if (!stream) {
    ::close(directory);
    errorCode = QStringLiteral("storage-failure");
    return false;
  }
  const auto prefix = filename + ".new.";
  const auto wal = filename + "-wal";
  const auto shm = filename + "-shm";
  const auto journal = filename + "-journal";
  bool accepted = true;
  for (;;) {
    errno = 0;
    const auto *entry = ::readdir(stream);
    if (!entry) {
      if (errno != 0)
        accepted = false;
      break;
    }
    const std::string_view name(entry->d_name);
    const bool committed =
        mode == Cleanup::Delete &&
        (name == filename || name == wal || name == shm || name == journal);
    if (!committed && !interruptedMember(name, prefix))
      continue;
    struct stat member{};
    if (::fstatat(directory, entry->d_name, &member, AT_SYMLINK_NOFOLLOW) !=
        0) {
      if (errno != ENOENT)
        accepted = false;
      continue;
    }
    if (!S_ISREG(member.st_mode) || member.st_uid != ::geteuid()) {
      if (committed)
        accepted = false;
      continue;
    }
    if (::unlinkat(directory, entry->d_name, 0) != 0 && errno != ENOENT)
      accepted = false;
  }
  if (mode == Cleanup::Delete && ::fsync(directory) != 0)
    accepted = false;
  if (::closedir(stream) != 0)
    accepted = false;
  errorCode =
      accepted ? QStringLiteral("none") : QStringLiteral("storage-failure");
  return accepted;
}

[[nodiscard]] qulonglong saturatingSize(const std::filesystem::path &path) {
  std::error_code error;
  const auto bytes = std::filesystem::file_size(path, error);
  if (error)
    return 0;
  return bytes > std::numeric_limits<qulonglong>::max()
             ? std::numeric_limits<qulonglong>::max()
             : static_cast<qulonglong>(bytes);
}

// Read-only restart recovery for Settings' separate Delete action. This does
// not trust a pathname lookup: both the parent and database member are opened
// or inspected without following symlinks, and only Searchd's exact private
// regular-file shape is reported. A disabled policy never opens the database
// or restores a queryable generation.
[[nodiscard]] qulonglong
privateDatabaseSize(const std::filesystem::path &databasePath) {
  const auto parent = databasePath.parent_path();
  const auto filename = databasePath.filename().native();
  if (parent.empty() || !parent.is_absolute() || filename.empty() ||
      filename.find('/') != std::string::npos ||
      filename.find('\0') != std::string::npos) {
    return 0;
  }

  const auto directory = openPrivateDirectory(parent);
  if (directory < 0)
    return 0;
  struct stat directoryAttributes{};
  struct stat databaseAttributes{};
  const auto accepted =
      ::fstat(directory, &directoryAttributes) == 0 &&
      S_ISDIR(directoryAttributes.st_mode) &&
      directoryAttributes.st_uid == ::geteuid() &&
      (directoryAttributes.st_mode & (S_IWGRP | S_IWOTH)) == 0 &&
      ::fstatat(directory, filename.c_str(), &databaseAttributes,
                AT_SYMLINK_NOFOLLOW) == 0 &&
      S_ISREG(databaseAttributes.st_mode) &&
      databaseAttributes.st_uid == ::geteuid() &&
      (databaseAttributes.st_mode & 0777) == 0600 &&
      databaseAttributes.st_size > 0;
  ::close(directory);
  return accepted ? static_cast<qulonglong>(databaseAttributes.st_size) : 0;
}

[[nodiscard]] QString
runtimeRootStatus(const FilesystemIndexRootBuildStatus status) {
  switch (status) {
  case FilesystemIndexRootBuildStatus::Ready:
    return QStringLiteral("ready");
  case FilesystemIndexRootBuildStatus::Partial:
    return QStringLiteral("partial");
  case FilesystemIndexRootBuildStatus::InvalidRoot:
    return QStringLiteral("invalid-root");
  case FilesystemIndexRootBuildStatus::DuplicateRoot:
    return QStringLiteral("duplicate-root");
  case FilesystemIndexRootBuildStatus::UnsupportedFilesystem:
    return QStringLiteral("unsupported-filesystem");
  case FilesystemIndexRootBuildStatus::FilesystemCapabilityUnavailable:
    return QStringLiteral("watch-unavailable");
  case FilesystemIndexRootBuildStatus::ResourceLimitReached:
    return QStringLiteral("resource-limit");
  }
  return QStringLiteral("invalid-root");
}

[[nodiscard]] bool
buildHasIncompleteScope(const FilesystemIndexBuildReport &report) {
  return std::ranges::any_of(report.rootHealth, [](const auto &root) {
    return root.status != FilesystemIndexRootBuildStatus::Ready;
  });
}

[[nodiscard]] const FilesystemRootWatchReport *
watchReportFor(const FilesystemWatchPlan &plan,
               const qsizetype configuredRootIndex) {
  const auto found = std::ranges::find_if(
      plan.roots, [configuredRootIndex](const auto &report) {
        return report.configuredRootIndex == configuredRootIndex;
      });
  return found == plan.roots.cend() ? nullptr : &*found;
}

[[nodiscard]] QVector<FilesystemRuntimeRootHealth>
mergeRootHealth(const FilesystemIndexBuildReport &build,
                const FilesystemWatchPlan &watchPlan) {
  QVector<FilesystemRuntimeRootHealth> merged;
  merged.reserve(build.rootHealth.size());
  for (const auto &root : build.rootHealth) {
    const auto *watch = watchReportFor(watchPlan, root.configuredRootIndex);
    auto status = runtimeRootStatus(root.status);
    qulonglong watchedDirectories = 0;
    if (watch) {
      watchedDirectories = watch->watchedDirectories;
      if (root.status == FilesystemIndexRootBuildStatus::Ready) {
        switch (watch->status) {
        case FilesystemRootWatchStatus::Ready:
          status = QStringLiteral("ready");
          break;
        case FilesystemRootWatchStatus::Partial:
          status = QStringLiteral("watch-unavailable");
          break;
        case FilesystemRootWatchStatus::ResourceLimitReached:
          status = QStringLiteral("resource-limit");
          break;
        case FilesystemRootWatchStatus::DuplicateRoot:
          status = QStringLiteral("duplicate-root");
          break;
        case FilesystemRootWatchStatus::UnsupportedFilesystem:
          status = QStringLiteral("unsupported-filesystem");
          break;
        case FilesystemRootWatchStatus::InvalidRoot:
        case FilesystemRootWatchStatus::FilesystemCapabilityUnavailable:
          status = QStringLiteral("watch-unavailable");
          break;
        }
      } else if (root.status == FilesystemIndexRootBuildStatus::Partial &&
                 watch->status ==
                     FilesystemRootWatchStatus::ResourceLimitReached) {
        status = QStringLiteral("resource-limit");
      }
    } else if (root.status == FilesystemIndexRootBuildStatus::Ready) {
      status = QStringLiteral("watch-unavailable");
    }

    merged.append({
        .configuredRootIndex = root.configuredRootIndex,
        .status = std::move(status),
        .indexedFiles = root.indexedFiles,
        .indexedFolders = root.indexedFolders,
        .watchedDirectories = watchedDirectories,
    });
  }
  return merged;
}

[[nodiscard]] bool
exclusionCoveredBy(const QStringView candidate,
                   const QStringList &previouslyExcludedPrefixes) {
  return std::ranges::any_of(
      previouslyExcludedPrefixes, [candidate](const QString &previous) {
        return candidate == previous || candidate.startsWith(previous + u'/');
      });
}

void markMonitoringUnavailable(
    QVector<FilesystemRuntimeRootHealth> &rootHealth) {
  for (auto &root : rootHealth) {
    if (root.status == QStringLiteral("ready"))
      root.status = QStringLiteral("watch-unavailable");
    root.watchedDirectories = 0;
  }
}

// A pending index may keep serving the committed policy only when every row
// visible under that policy remains visible under the replacement. Anything
// restrictive or mixed revokes the committed generation before work starts.
[[nodiscard]] bool isSafeBroadening(const SearchFilesystemConfig &committed,
                                    const SearchFilesystemConfig &desired) {
  if (!committed.enabled || !desired.enabled ||
      (committed.includeHidden && !desired.includeHidden) ||
      (committed.followSymlinks && !desired.followSymlinks) ||
      (committed.includeNestedMounts && !desired.includeNestedMounts) ||
      (committed.allowRemoteFilesystems && !desired.allowRemoteFilesystems) ||
      (committed.searchTextAndMarkupContents &&
       !desired.searchTextAndMarkupContents) ||
      (committed.searchSourceCodeContents &&
       !desired.searchSourceCodeContents) ||
      (committed.searchDocumentContents && !desired.searchDocumentContents) ||
      (committed.searchDocumentProperties &&
       !desired.searchDocumentProperties) ||
      (committed.searchMediaMetadata && !desired.searchMediaMetadata) ||
      (committed.searchEmbeddedGpsLocation &&
       !desired.searchEmbeddedGpsLocation) ||
      (committed.searchUserExtendedAttributes &&
       !desired.searchUserExtendedAttributes) ||
      (committed.showMatchedExcerpts && !desired.showMatchedExcerpts) ||
      std::to_underlying(desired.maximumExtractedInputSize) <
          std::to_underlying(committed.maximumExtractedInputSize)) {
    return false;
  }

  for (const auto &oldRoot : committed.roots) {
    const auto found = std::ranges::find_if(
        desired.roots, [&oldRoot](const SearchFilesystemRoot &candidate) {
          return candidate.path == oldRoot.path;
        });
    if (found == desired.roots.cend())
      return false;
    for (const auto &newExclusion : found->excludedRelativePathPrefixes) {
      if (!exclusionCoveredBy(newExclusion,
                              oldRoot.excludedRelativePathPrefixes)) {
        return false;
      }
    }
  }
  return true;
}

} // namespace

FilesystemIndexRuntime::FilesystemIndexRuntime(QObject *parent)
    : FilesystemIndexRuntime(FilesystemIndexRuntimeHooks{}, parent) {}

FilesystemIndexRuntime::FilesystemIndexRuntime(
    FilesystemIndexRuntimeHooks hooks, QObject *parent)
    : QObject(parent), hooks_(std::move(hooks)) {
  maintenanceWorkers_.setMaxThreadCount(1);
  maintenanceWorkers_.setExpiryTimeout(30000);
  automaticTimer_.setSingleShot(true);
  automaticTimer_.setTimerType(Qt::PreciseTimer);
  connect(&automaticTimer_, &QTimer::timeout, this,
          &FilesystemIndexRuntime::runScheduledWork);
  connect(&changeMonitor_, &FilesystemChangeMonitor::rootChanged, this,
          [this] { handleFilesystemChange(false, true); });
  connect(&changeMonitor_, &FilesystemChangeMonitor::monitoringFailed, this,
          [this] { handleFilesystemChange(true); });
  connect(&changeMonitor_, &FilesystemChangeMonitor::changeDetected, this,
          [this] { handleFilesystemChange(false); });
}

FilesystemIndexRuntime::~FilesystemIndexRuntime() {
  resetSchedule();
  changeMonitor_.stop();
  {
    std::scoped_lock lock(mutex_);
    stopping_ = true;
    maintenanceStop_.request_stop();
  }
  maintenanceWorkers_.clear();
  maintenanceWorkers_.waitForDone();
}

bool FilesystemIndexRuntime::setDatabasePath(
    std::filesystem::path databasePath) {
  databasePath = databasePath.lexically_normal();
  if (!databasePath.is_absolute() || databasePath.filename().empty() ||
      databasePath.parent_path().empty() || databasePath.parent_path() == "/")
    return false;
  std::scoped_lock lock(mutex_);
  if (databasePathSet_)
    return databasePath_ == databasePath;
  if (configurationAvailable_ || maintenanceEpoch_ != 0 || identityEpoch_ != 0)
    return false;
  databasePath_ = std::move(databasePath);
  databasePathSet_ = true;
  return true;
}

void FilesystemIndexRuntime::cleanupInterruptedBuilds() {
  // This queue has one worker. Even a cancelled rebuild has released its
  // staging file before cleanup can run, and startup never waits on I/O.
  maintenanceWorkers_.start([path = databasePath_] {
    QString ignored;
    static_cast<void>(cleanupDatabase(path, Cleanup::Interrupted, ignored));
  });
}

FilesystemIndexPolicy
FilesystemIndexRuntime::policyFor(const SearchFilesystemConfig &config) {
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

bool FilesystemIndexRuntime::applyConfiguration(
    const SearchFilesystemConfig &config, const qulonglong revision) {
  SearchFilesystemConfig normalized;
  if (!SearchSettings::normalizeFilesystem(config, normalized))
    return false;

  bool needsBuild = false;
  bool identityChanged = false;
  bool policyChanged = false;
  bool didStateChange = false;
  bool stopMonitoring = false;
  {
    std::scoped_lock lock(mutex_);
    if (stopping_ || !databasePathSet_)
      return false;
    if (configurationAvailable_ && revision < desiredRevision_)
      return false;
    if (configurationAvailable_ && revision == desiredRevision_ &&
        normalized != config_) {
      return false;
    }

    const auto rootsChanged =
        !configurationAvailable_ ||
        normalized.roots !=
            (committedConfig_ ? committedConfig_->roots : config_.roots);
    if (deletedConfig_ && *deletedConfig_ != normalized)
      deletedConfig_.reset();
    policyChanged = !configurationAvailable_ || normalized != config_;
    configurationAvailable_ = true;
    config_ = normalized;
    desiredRevision_ = revision;
    auto next = state_;
    if (!policyChanged) {
      if (committedConfig_ && normalized == *committedConfig_) {
        committedRevision_ = revision;
        next.configRevision = revision;
        if (retainedState_)
          retainedState_->configRevision = revision;
      } else if (next.generation == 0) {
        next.configRevision = revision;
      }
      didStateChange = next != state_;
      state_ = std::move(next);
    } else {
      maintenanceStop_.request_stop();
      maintenanceStop_ = std::stop_source();
      ++maintenanceEpoch_;

      const auto hasCommittedGeneration =
          committedConfig_.has_value() && state_.generation != 0;
      if (hasCommittedGeneration && normalized == *committedConfig_) {
        if (retainedState_)
          next = *retainedState_;
        committedRevision_ = revision;
        next.configRevision = revision;
        retainedState_.reset();
        // A cancelled broadening may have consumed the only watch event.
        next.status = QStringLiteral("updating");
        next.errorCode = QStringLiteral("none");
        needsBuild = true;
      } else if (hasCommittedGeneration &&
                 isSafeBroadening(*committedConfig_, normalized)) {
        if (!retainedState_)
          retainedState_ = state_;
        next.status = QStringLiteral("updating");
        next.configRevision = committedRevision_;
        next.errorCode = QStringLiteral("none");
        needsBuild = true;
      } else {
        const auto retainedDatabaseSize =
            std::max(next.indexSizeBytes, privateDatabaseSize(databasePath_));
        ++identityEpoch_;
        identityChanged = true;
        stopMonitoring = true;
        committedConfig_.reset();
        committedRevision_ = 0;
        retainedState_.reset();
        next.configRevision = revision;
        next.status = !config_.enabled ? QStringLiteral("off")
                      : config_.roots.isEmpty()
                          ? QStringLiteral("needs-folders")
                          : QStringLiteral("building");
        next.generation = 0;
        if (!config_.enabled) {
          // Master-off revokes results and monitoring immediately, while the
          // last derived-index diagnostics remain visible so users can still
          // choose the distinct confirmed Delete operation. On a fresh
          // process, the securely detected private database size provides the
          // same stored-index evidence even though detailed counters are not
          // reconstructed.
          next.indexSizeBytes = retainedDatabaseSize;
          // Per-root rows use positions in the configuration reported above.
          // A changed root list must not relabel the retained index's counters
          // as health for different folders or exclusion scopes.
          if (rootsChanged)
            next.rootHealth.clear();
          else
            markMonitoringUnavailable(next.rootHealth);
        } else {
          next.indexedFiles = 0;
          next.indexedFolders = 0;
          next.indexedContentFiles = 0;
          next.indexedMetadataFiles = 0;
          next.rootHealth.clear();
          // The withdrawn generation is not queryable, but its private file
          // remains on disk until atomic replacement or explicit deletion.
          // Keep exact size evidence so a failed tightening cannot make that
          // sensitive stored data (and the Delete action) disappear.
          next.indexSizeBytes = retainedDatabaseSize;
          next.lastSuccessMilliseconds = -1;
          next.skipped = {};
        }
        next.errorCode = QStringLiteral("none");
        needsBuild = config_.enabled && !config_.roots.isEmpty();
      }
      if (deletedConfig_ && needsBuild) {
        next.status = QStringLiteral("failed");
        next.errorCode = QStringLiteral("index-deleted");
        needsBuild = false;
      }
      didStateChange = next != state_;
      state_ = std::move(next);
    }
  }

  if (policyChanged)
    resetSchedule();
  if (stopMonitoring)
    changeMonitor_.stop();
  if (didStateChange)
    emit stateChanged();
  if (identityChanged)
    emit indexIdentityChanged();
  if (needsBuild)
    startMaintenance(MaintenanceKind::Rebuild);
  return true;
}

void FilesystemIndexRuntime::clearConfiguration() {
  resetSchedule();
  changeMonitor_.stop();
  bool changed = false;
  {
    std::scoped_lock lock(mutex_);
    if (stopping_)
      return;
    maintenanceStop_.request_stop();
    maintenanceStop_ = std::stop_source();
    ++maintenanceEpoch_;
    ++identityEpoch_;
    configurationAvailable_ = false;
    config_ = SearchFilesystemConfig();
    committedConfig_.reset();
    retainedState_.reset();
    desiredRevision_ = 0;
    committedRevision_ = 0;
    auto next = state_;
    next.status = QStringLiteral("off");
    next.configRevision = 0;
    next.generation = 0;
    next.indexSizeBytes =
        std::max(next.indexSizeBytes, privateDatabaseSize(databasePath_));
    markMonitoringUnavailable(next.rootHealth);
    next.errorCode = QStringLiteral("configuration-unavailable");
    changed = next != state_;
    state_ = std::move(next);
  }
  if (changed)
    emit stateChanged();
  emit indexIdentityChanged();
}

FilesystemRuntimeState FilesystemIndexRuntime::state() const {
  std::scoped_lock lock(mutex_);
  return state_;
}

std::optional<FilesystemQueryContext>
FilesystemIndexRuntime::queryContext() const {
  std::scoped_lock lock(mutex_);
  if (stopping_ || !configurationAvailable_ || !committedConfig_ ||
      !committedConfig_->enabled || committedConfig_->roots.isEmpty() ||
      state_.generation == 0 ||
      (state_.status != QStringLiteral("changes-delayed") &&
       state_.status != QStringLiteral("partial") &&
       state_.status != QStringLiteral("ready") &&
       state_.status != QStringLiteral("updating") &&
       state_.status != QStringLiteral("failed"))) {
    return std::nullopt;
  }
  return FilesystemQueryContext{
      .config = *committedConfig_,
      .databasePath = databasePath_,
      .configRevision = committedRevision_,
      .policyEpoch = identityEpoch_,
      .generation = state_.generation,
  };
}

FilesystemIndexQueryReport FilesystemIndexRuntime::query(
    const FilesystemQueryContext &context, const FilesystemIndexPolicy &policy,
    const FilesystemEntryKind kind, const QStringView text,
    const qsizetype limit, const std::stop_token cancellation) const {
  // Promotion holds the exclusive side of this barrier from immediately
  // before rename until the state tuple and capability identity are published.
  // A query therefore sees either the complete old pair or the complete new
  // pair, never an old context pointed at the replacement database.
  const std::shared_lock databaseLock(databaseIdentityMutex_);
  if (!contextStillCurrent(context)) {
    return {
        .status = FilesystemIndexQueryStatus::PolicyMismatch,
        .error = FilesystemIndexError::InvalidPolicy,
    };
  }
  return FilesystemNameIndex::query(context.databasePath, policy, kind, text,
                                    limit, cancellation);
}

bool FilesystemIndexRuntime::contextStillCurrent(
    const FilesystemQueryContext &context) const {
  std::scoped_lock lock(mutex_);
  return !stopping_ && configurationAvailable_ && committedConfig_ &&
         committedConfig_->enabled && *committedConfig_ == context.config &&
         identityEpoch_ == context.policyEpoch &&
         state_.generation == context.generation;
}

void FilesystemIndexRuntime::reportQueryFailure(
    const FilesystemQueryContext &context,
    const FilesystemIndexQueryReport &report) {
  if (report.status == FilesystemIndexQueryStatus::PolicyMismatch ||
      report.status == FilesystemIndexQueryStatus::NoAcceptedRoots) {
    // A mount or an ancestor can change without a direct root watch event.
    if (!building_ && !lostRoot_ && contextStillCurrent(context)) {
      requiredSpace_ = 0;
      handleFilesystemChange(false, true);
    }
    return;
  }
  bool changed = false;
  {
    std::scoped_lock lock(mutex_);
    if (stopping_ || !configurationAvailable_ || !committedConfig_ ||
        *committedConfig_ != context.config ||
        identityEpoch_ != context.policyEpoch ||
        state_.generation != context.generation) {
      return;
    }
    if (report.status != FilesystemIndexQueryStatus::MissingIndex &&
        (report.status != FilesystemIndexQueryStatus::Failed ||
         (report.error != FilesystemIndexError::DatabaseFailure &&
          report.error != FilesystemIndexError::StorageFailure &&
          report.error != FilesystemIndexError::DatabaseLocationRejected))) {
      return;
    }
    state_.status = QStringLiteral("failed");
    state_.generation = 0;
    state_.errorCode = buildErrorCode(report.error);
    maintenanceStop_.request_stop();
    maintenanceStop_ = std::stop_source();
    ++maintenanceEpoch_;
    ++identityEpoch_;
    committedConfig_.reset();
    committedRevision_ = 0;
    retainedState_.reset();
    changed = true;
  }
  if (changed) {
    automaticTimer_.stop();
    building_ = dirty_ = lostRoot_ = false;
    missingRoots_.clear();
    changeMonitor_.stop();
    retryMs_ = 0;
    requiredSpace_ = 0;
    scheduleRetry();
    emit stateChanged();
    emit indexIdentityChanged();
  }
}

void FilesystemIndexRuntime::resetSchedule() {
  automaticTimer_.stop();
  sinceBuild_.invalidate();
  retryMs_ = watchRetryMs_ = 0;
  requiredSpace_ = 0;
  missingRoots_.clear();
  building_ = automaticBuild_ = dirty_ = lostRoot_ = false;
}

void FilesystemIndexRuntime::scheduleChange() {
  if (building_)
    return;
  const auto pause = lostRoot_ ? hooks_.minimumPauseMs : cooldownMs_;
  const auto remaining =
      sinceBuild_.isValid() ? pause - sinceBuild_.elapsed() : 0;
  automaticTimer_.start(
      std::chrono::milliseconds(std::max<qint64>(350, remaining)));
}

void FilesystemIndexRuntime::scheduleRetry(const qint64 watchPause) {
  auto &delay = watchPause >= 0 ? watchRetryMs_ : retryMs_;
  delay = delay ? std::min(2 * delay, 30 * 60 * 1000) : hooks_.initialRetryMs;
  const auto remaining =
      sinceBuild_.isValid() ? cooldownMs_ - sinceBuild_.elapsed() : 0;
  automaticTimer_.start(std::chrono::milliseconds(
      std::max<qint64>({delay, remaining, watchPause})));
}

void FilesystemIndexRuntime::buildFinished(
    const FilesystemIndexBuildReport &report, const bool incompleteWatch) {
  building_ = false;
  sinceBuild_.start();
  const auto duration = report.durationMs;
  cooldownMs_ =
      std::max(duration, std::min<qint64>(10 * duration, 30 * 60 * 1000));
  if (automaticBuild_)
    cooldownMs_ = std::max<qint64>(cooldownMs_, hooks_.minimumPauseMs);

  if (report.status == FilesystemIndexBuildStatus::Failed ||
      report.status == FilesystemIndexBuildStatus::NoAcceptedRoots) {
    dirty_ = lostRoot_ = false;
    if (report.error != FilesystemIndexError::InvalidPolicy &&
        report.error != FilesystemIndexError::FilesystemCapabilityUnavailable &&
        report.error != FilesystemIndexError::GenerationExhausted) {
      if (report.error == FilesystemIndexError::StorageFailure ||
          report.error == FilesystemIndexError::DatabaseFailure) {
        const auto used =
            std::min(report.availableBefore, report.temporaryBytes);
        requiredSpace_ =
            used + std::max<quint64>((used + 9) / 10, 16 * 1024 * 1024);
      }
      scheduleRetry();
    }
    return;
  }

  retryMs_ = 0;
  releaseLimitedWatches_ = incompleteWatch;
  if (!incompleteWatch)
    watchRetryMs_ = 0;
  for (const auto &root : report.rootHealth) {
    if (root.status == FilesystemIndexRootBuildStatus::InvalidRoot ||
        root.status == FilesystemIndexRootBuildStatus::UnsupportedFilesystem)
      missingRoots_.append(root.configuredRootIndex);
  }
  if (incompleteWatch)
    missingRoots_.clear(); // Rebuild to repair the previously incomplete watch.
  if (dirty_)
    scheduleChange();
  else if (incompleteWatch)
    scheduleRetry(10 * duration);
  else if (!missingRoots_.isEmpty())
    scheduleRetry();
}

void FilesystemIndexRuntime::runScheduledWork() {
  if (building_)
    return;
  if (dirty_ || (missingRoots_.isEmpty() && !requiredSpace_)) {
    static_cast<void>(beginRescan(true));
    return;
  }

  // Availability and free space can involve a slow mount. Probe on the
  // serial maintenance pool without disturbing the served generation.
  maintenanceWorkers_.start(
      [this, epoch = maintenanceEpoch_, stop = maintenanceStop_.get_token(),
       missing = missingRoots_, config = config_, required = requiredSpace_] {
        bool ready = false;
        if (required) {
          if (hooks_.hasSpace) {
            ready = hooks_.hasSpace(required);
          } else {
            const int directory =
                openPrivateDirectory(databasePath_.parent_path());
            if (directory >= 0) {
              struct statvfs space{};
              ready = ::fstatvfs(directory, &space) == 0 && space.f_frsize &&
                      space.f_bavail > (required - 1) / space.f_frsize;
              ::close(directory);
            } else {
              ready = errno == ENOENT;
            }
          }
        }
        for (const auto index : missing) {
          if (stop.stop_requested())
            return;
          const auto root = FilesystemNameIndex::identifyRoot(
              nativePath(config.roots.at(index).path),
              config.allowRemoteFilesystems);
          if (root.status == FilesystemRootIdentityStatus::Ready) {
            ready = true;
            break;
          }
        }
        QMetaObject::invokeMethod(
            this,
            [this, epoch, ready] {
              if (epoch != maintenanceEpoch_ || stopping_ || dirty_)
                return;
              if (ready)
                static_cast<void>(beginRescan(true));
              else
                scheduleRetry();
            },
            Qt::QueuedConnection);
      });
}

void FilesystemIndexRuntime::handleFilesystemChange(const bool monitoringFailed,
                                                    const bool lostRoot) {
  bool changed = false;
  {
    std::scoped_lock lock(mutex_);
    if (stopping_ || !configurationAvailable_ || !config_.enabled ||
        config_.roots.isEmpty() || state_.generation == 0 ||
        (state_.status != QStringLiteral("ready") &&
         state_.status != QStringLiteral("updating") &&
         state_.status != QStringLiteral("changes-delayed") &&
         state_.status != QStringLiteral("partial"))) {
      return;
    }

    auto next = state_;
    if (next.status == QStringLiteral("ready"))
      next.status = QStringLiteral("changes-delayed");
    if (retainedState_ && retainedState_->status == QStringLiteral("ready")) {
      retainedState_->status = QStringLiteral("changes-delayed");
    }
    if (monitoringFailed) {
      for (auto &root : next.rootHealth) {
        if (root.status == QStringLiteral("ready")) {
          root.status = QStringLiteral("watch-unavailable");
          root.watchedDirectories = 0;
        }
      }
      if (retainedState_) {
        for (auto &root : retainedState_->rootHealth) {
          if (root.status == QStringLiteral("ready")) {
            root.status = QStringLiteral("watch-unavailable");
            root.watchedDirectories = 0;
          }
        }
      }
    }
    changed = next != state_;
    state_ = std::move(next);
  }
  dirty_ = true;
  lostRoot_ |= lostRoot;
  scheduleChange();
  if (changed)
    emit stateChanged();
}

bool FilesystemIndexRuntime::requestRescan() { return beginRescan(false); }

bool FilesystemIndexRuntime::beginRescan(const bool automatic) {
  bool changed = false;
  {
    std::scoped_lock lock(mutex_);
    if (stopping_ || !databasePathSet_ || !configurationAvailable_ ||
        !config_.enabled || config_.roots.isEmpty()) {
      return false;
    }
    maintenanceStop_.request_stop();
    maintenanceStop_ = std::stop_source();
    ++maintenanceEpoch_;
    deletedConfig_.reset();
    auto next = state_;
    if (next.generation == 0) {
      next.status = QStringLiteral("building");
    } else {
      if (!retainedState_)
        retainedState_ = next;
      next.status = QStringLiteral("updating");
    }
    next.errorCode = QStringLiteral("none");
    changed = next != state_;
    state_ = std::move(next);
  }
  if (!automatic)
    resetSchedule();
  automaticTimer_.stop();
  automaticBuild_ = automatic;
  dirty_ = lostRoot_ = false;
  missingRoots_.clear();
  requiredSpace_ = 0;
  if (changed)
    emit stateChanged();
  startMaintenance(MaintenanceKind::Rebuild);
  return true;
}

bool FilesystemIndexRuntime::requestRebuild() { return requestRescan(); }

bool FilesystemIndexRuntime::requestDelete() {
  {
    std::scoped_lock lock(mutex_);
    if (stopping_ || !databasePathSet_ ||
        state_.status == QStringLiteral("deleting")) {
      return false;
    }
    maintenanceStop_.request_stop();
    maintenanceStop_ = std::stop_source();
    ++maintenanceEpoch_;
    ++identityEpoch_;
    committedConfig_.reset();
    committedRevision_ = 0;
    retainedState_.reset();
    state_.status = QStringLiteral("deleting");
    state_.generation = 0;
    markMonitoringUnavailable(state_.rootHealth);
    state_.errorCode = QStringLiteral("none");
  }
  resetSchedule();
  changeMonitor_.stop();
  emit stateChanged();
  emit indexIdentityChanged();
  startMaintenance(MaintenanceKind::Delete);
  return true;
}

void FilesystemIndexRuntime::startMaintenance(const MaintenanceKind kind) {
  qulonglong epoch = 0;
  SearchFilesystemConfig config;
  std::filesystem::path databasePath;
  std::stop_token stopToken;
  {
    std::scoped_lock lock(mutex_);
    if (stopping_)
      return;
    epoch = maintenanceEpoch_;
    config = config_;
    databasePath = databasePath_;
    stopToken = maintenanceStop_.get_token();
  }

  building_ = kind == MaintenanceKind::Rebuild;
  // A partial set can otherwise consume the entire next generation's quota.
  if (building_ && releaseLimitedWatches_)
    changeMonitor_.stop();
  auto *const runtime = this;
  maintenanceWorkers_.start([runtime, kind, epoch, config = std::move(config),
                             databasePath = std::move(databasePath),
                             stopToken]() mutable {
    if (stopToken.stop_requested())
      return;
    if (kind == MaintenanceKind::Delete) {
      QString errorCode;
      const auto removed =
          !stopToken.stop_requested() &&
          cleanupDatabase(databasePath, Cleanup::Delete, errorCode);
      if (stopToken.stop_requested())
        return;
      QMetaObject::invokeMethod(
          runtime,
          [runtime, epoch, removed,
           errorCode = std::move(errorCode)]() mutable {
            runtime->finishDelete(epoch, removed, errorCode);
          },
          Qt::QueuedConnection);
      return;
    }

    QElapsedTimer duration;
    duration.start();
    if (runtime->hooks_.beforeRebuild)
      runtime->hooks_.beforeRebuild(stopToken);
    if (stopToken.stop_requested())
      return;

    auto watchPlan = std::make_shared<FilesystemWatchPlan>();
    std::shared_ptr<FilesystemPromotionGuard> promotionGuard;
    FilesystemIndexBuildReport report;
    if (!ensurePrivateDatabaseDirectory(databasePath)) {
      report.status = FilesystemIndexBuildStatus::Failed;
      report.error = FilesystemIndexError::DatabaseLocationRejected;
    } else {
      auto policy = policyFor(config);
      policy.cacheDirectory =
          QFile::decodeName(databasePath.parent_path().c_str());
      // Prepare after creating the cache, but before enumerating any names.
      *watchPlan = FilesystemChangeMonitor::prepare(policy, stopToken);
      if (stopToken.stop_requested())
        return;
      report = FilesystemNameIndex::rebuild(
          databasePath, policy, stopToken,
          [&] {
            auto candidate = std::make_shared<FilesystemPromotionGuard>(
                runtime->databaseIdentityMutex_, runtime->mutex_);
            if (runtime->stopping_ || epoch != runtime->maintenanceEpoch_ ||
                !runtime->configurationAvailable_ ||
                config != runtime->config_ || stopToken.stop_requested()) {
              return false;
            }
            promotionGuard = std::move(candidate);
            return true;
          },
          runtime->hooks_.indexLimits);
    }

    report.durationMs = duration.elapsed();
    if (promotionGuard && report.promoted) {
      // The promotion callback still owns both the database-identity barrier
      // and state lock here. Commit the new served identity before either can
      // become observable, then keep queries behind the barrier until the main
      // thread has installed its matching watch plan and published signals.
      auto next = runtime->state_;
      next.status = report.status == FilesystemIndexBuildStatus::Failed
                        ? QStringLiteral("failed")
                    : buildHasIncompleteScope(report)
                        ? QStringLiteral("partial")
                        : QStringLiteral("changes-delayed");
      next.configRevision = runtime->desiredRevision_;
      next.generation = report.generation;
      next.indexedFiles = report.indexedFiles;
      next.indexedFolders = report.indexedFolders;
      next.indexedContentFiles = report.indexedContentFiles;
      next.indexedMetadataFiles = report.indexedMetadataFiles;
      next.rootHealth = mergeRootHealth(report, *watchPlan);
      next.indexSizeBytes = saturatingSize(databasePath);
      next.lastSuccessMilliseconds = QDateTime::currentMSecsSinceEpoch();
      next.skipped = report.skipped;
      next.errorCode = report.status == FilesystemIndexBuildStatus::Failed
                           ? buildErrorCode(report.error)
                           : QStringLiteral("none");
      runtime->committedConfig_ = config;
      runtime->committedRevision_ = runtime->desiredRevision_;
      runtime->retainedState_.reset();
      ++runtime->identityEpoch_;
      runtime->state_ = std::move(next);
      promotionGuard->stateLock.unlock();

      // The replacement database and its matching served identity are now one
      // atomic pair. Release the database barrier on this worker before
      // posting back to the runtime thread: keeping it captured by the queued
      // callback can deadlock a synchronous query on that thread before the
      // callback gets a chance to run. contextStillCurrent() already rejects
      // every capability from the retired identity during this short handoff.
      promotionGuard.reset();

      QMetaObject::invokeMethod(
          runtime,
          [runtime, epoch, config = std::move(config),
           report = std::move(report),
           watchPlan = std::move(watchPlan)]() mutable {
            runtime->finishPromotedRebuild(epoch, config, report,
                                           std::move(*watchPlan));
          },
          Qt::QueuedConnection);
      return;
    }
    if (promotionGuard) {
      promotionGuard->stateLock.unlock();
      promotionGuard.reset();
    }
    if (stopToken.stop_requested())
      return;
    QMetaObject::invokeMethod(
        runtime,
        [runtime, epoch, config = std::move(config), report = std::move(report),
         watchPlan = std::move(watchPlan)]() mutable {
          runtime->finishRebuild(epoch, config, report, std::move(*watchPlan));
        },
        Qt::QueuedConnection);
  });
}

void FilesystemIndexRuntime::finishRebuild(
    const qulonglong epoch, const SearchFilesystemConfig &config,
    const FilesystemIndexBuildReport &report, FilesystemWatchPlan watchPlan) {
  FilesystemRuntimeState next;
  bool identityChanged = false;
  auto mergedRootHealth = mergeRootHealth(report, watchPlan);
  const auto completeWatchPlan =
      watchPlan.status == FilesystemWatchSetupStatus::Ready &&
      watchPlan.usable();
  {
    std::scoped_lock lock(mutex_);
    if (stopping_ || epoch != maintenanceEpoch_ || !configurationAvailable_ ||
        config != config_) {
      return;
    }
    next = state_;
    next.skipped = report.skipped;
    if (report.status == FilesystemIndexBuildStatus::Complete ||
        report.status == FilesystemIndexBuildStatus::CompleteWithSkips) {
      const auto monitorInstalled =
          watchPlan.usable() && changeMonitor_.install(std::move(watchPlan));
      next.status = buildHasIncompleteScope(report) ? QStringLiteral("partial")
                    : completeWatchPlan && monitorInstalled && !dirty_
                        ? QStringLiteral("ready")
                        : QStringLiteral("changes-delayed");
      next.generation = report.generation;
      next.configRevision = desiredRevision_;
      next.indexedFiles = report.indexedFiles;
      next.indexedFolders = report.indexedFolders;
      next.indexedContentFiles = report.indexedContentFiles;
      next.indexedMetadataFiles = report.indexedMetadataFiles;
      next.rootHealth = std::move(mergedRootHealth);
      next.indexSizeBytes = saturatingSize(databasePath_);
      next.lastSuccessMilliseconds = QDateTime::currentMSecsSinceEpoch();
      next.errorCode = QStringLiteral("none");
      committedConfig_ = config;
      committedRevision_ = desiredRevision_;
      retainedState_.reset();
      ++identityEpoch_;
      identityChanged = true;
    } else if (report.status == FilesystemIndexBuildStatus::NoAcceptedRoots) {
      if (retainedState_ && committedConfig_) {
        next = *retainedState_;
        next.status = QStringLiteral("failed");
        next.errorCode = QStringLiteral("no-accepted-roots");
        retainedState_.reset();
      } else {
        next.status = QStringLiteral("needs-folders");
        next.generation = 0;
        next.errorCode = QStringLiteral("no-accepted-roots");
        next.rootHealth = std::move(mergedRootHealth);
      }
    } else if (report.status != FilesystemIndexBuildStatus::Cancelled) {
      if (retainedState_ && committedConfig_) {
        next = *retainedState_;
        next.status = QStringLiteral("failed");
        next.errorCode = buildErrorCode(report.error);
        retainedState_.reset();
      } else {
        next.status = QStringLiteral("failed");
        next.generation = 0;
        next.errorCode = buildErrorCode(report.error);
        next.rootHealth = std::move(mergedRootHealth);
        markMonitoringUnavailable(next.rootHealth);
      }
    } else if (retainedState_ && committedConfig_) {
      next = *retainedState_;
      next.status = QStringLiteral("failed");
      next.errorCode = QStringLiteral("cancelled");
      retainedState_.reset();
    } else {
      return;
    }
    state_ = next;
  }
  buildFinished(report, !completeWatchPlan);
  emit stateChanged();
  if (identityChanged)
    emit indexIdentityChanged();
}

void FilesystemIndexRuntime::finishPromotedRebuild(
    const qulonglong epoch, const SearchFilesystemConfig &config,
    const FilesystemIndexBuildReport &report, FilesystemWatchPlan watchPlan) {
  bool current = false;
  bool incompleteWatch = false;
  {
    std::scoped_lock lock(mutex_);
    current = !stopping_ && epoch == maintenanceEpoch_ &&
              configurationAvailable_ && config == config_ &&
              committedConfig_ && *committedConfig_ == config &&
              state_.generation == report.generation;
    if (current) {
      const auto completeWatchPlan =
          watchPlan.status == FilesystemWatchSetupStatus::Ready &&
          watchPlan.usable();
      // A folder can return between watch preparation and the crawl. In
      // that case probing only the still-missing roots would never cover it.
      const bool watchSupported =
          watchPlan.status !=
          FilesystemWatchSetupStatus::FilesystemCapabilityUnavailable;
      incompleteWatch =
          watchSupported &&
          (watchPlan.resourceLimited ||
           std::ranges::any_of(report.rootHealth, [&](const auto &root) {
             if (root.status != FilesystemIndexRootBuildStatus::Ready &&
                 root.status != FilesystemIndexRootBuildStatus::Partial &&
                 root.status !=
                     FilesystemIndexRootBuildStatus::ResourceLimitReached)
               return false;
             const auto *watch =
                 watchReportFor(watchPlan, root.configuredRootIndex);
             return !watch ||
                    watch->status == FilesystemRootWatchStatus::InvalidRoot ||
                    watch->status ==
                        FilesystemRootWatchStatus::UnsupportedFilesystem;
           }));
      const auto monitorInstalled =
          watchPlan.usable() && changeMonitor_.install(std::move(watchPlan));
      if (report.status != FilesystemIndexBuildStatus::Failed) {
        state_.status = buildHasIncompleteScope(report)
                            ? QStringLiteral("partial")
                        : completeWatchPlan && monitorInstalled && !dirty_
                            ? QStringLiteral("ready")
                            : QStringLiteral("changes-delayed");
      }
      if (!monitorInstalled) {
        for (auto &root : state_.rootHealth) {
          if (root.status == QStringLiteral("ready")) {
            root.status = QStringLiteral("watch-unavailable");
            root.watchedDirectories = 0;
          }
        }
      }
    }
  }
  if (current) {
    buildFinished(report, incompleteWatch);
    emit stateChanged();
  }
  // The worker committed a new database/state identity while holding the
  // promotion barrier even if a newer desired policy superseded it before its
  // watch plan reached the main thread. Retire all old capabilities before
  // queries are released in either case.
  emit indexIdentityChanged();
}

void FilesystemIndexRuntime::finishDelete(const qulonglong epoch,
                                          const bool removed,
                                          const QString &errorCode) {
  {
    std::scoped_lock lock(mutex_);
    if (stopping_ || epoch != maintenanceEpoch_)
      return;
    state_.generation = 0;
    if (!removed) {
      state_.indexSizeBytes =
          std::max(state_.indexSizeBytes, privateDatabaseSize(databasePath_));
      state_.status = QStringLiteral("failed");
      state_.errorCode = errorCode;
    } else {
      state_.indexedFiles = 0;
      state_.indexedFolders = 0;
      state_.indexedContentFiles = 0;
      state_.indexedMetadataFiles = 0;
      state_.rootHealth.clear();
      state_.indexSizeBytes = 0;
      state_.lastSuccessMilliseconds = -1;
      state_.skipped = {};
    }
    if (removed && (!configurationAvailable_ || !config_.enabled)) {
      state_.status = QStringLiteral("off");
      state_.errorCode = configurationAvailable_
                             ? QStringLiteral("none")
                             : QStringLiteral("configuration-unavailable");
    } else if (removed && config_.roots.isEmpty()) {
      state_.status = QStringLiteral("needs-folders");
      state_.errorCode = QStringLiteral("none");
    } else if (removed) {
      deletedConfig_ = config_;
      state_.status = QStringLiteral("failed");
      state_.errorCode = QStringLiteral("index-deleted");
    }
  }
  emit stateChanged();
  emit indexIdentityChanged();
}

} // namespace HyprShelld::Searchd
