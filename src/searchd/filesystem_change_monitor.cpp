#include "filesystem_change_monitor.h"
#include "filesystem_target_policy.h"

#include <QByteArray>
#include <QStringConverter>

#include <dirent.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <linux/openat2.h>
#include <linux/stat.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace HyprShelld::Searchd {
namespace {

constexpr std::size_t maximumDirectoryChildren = 250'000;
constexpr std::size_t maximumDirectoryNameBytes =
    std::size_t{64} * 1024U * 1024U;
constexpr std::size_t eventBufferBytes = std::size_t{64} * 1024U;
constexpr std::uint32_t watchedEventMask =
    IN_ATTRIB | IN_CLOSE_WRITE | IN_CREATE | IN_DELETE | IN_DELETE_SELF |
    IN_MOVE_SELF | IN_MOVED_FROM | IN_MOVED_TO | IN_UNMOUNT | IN_EXCL_UNLINK |
    IN_ONLYDIR;

class UniqueFd final {
public:
  UniqueFd() = default;
  explicit UniqueFd(const int descriptor) : descriptor_(descriptor) {}
  ~UniqueFd() {
    if (descriptor_ >= 0)
      ::close(descriptor_);
  }

  UniqueFd(const UniqueFd &) = delete;
  UniqueFd &operator=(const UniqueFd &) = delete;
  UniqueFd(UniqueFd &&other) noexcept
      : descriptor_(std::exchange(other.descriptor_, -1)) {}
  UniqueFd &operator=(UniqueFd &&other) noexcept {
    if (this == &other)
      return *this;
    if (descriptor_ >= 0)
      ::close(descriptor_);
    descriptor_ = std::exchange(other.descriptor_, -1);
    return *this;
  }

  [[nodiscard]] int get() const { return descriptor_; }
  [[nodiscard]] explicit operator bool() const { return descriptor_ >= 0; }

private:
  int descriptor_ = -1;
};

struct DirectoryCloser final {
  void operator()(DIR *directory) const {
    if (directory)
      ::closedir(directory);
  }
};

struct DirectoryIdentity final {
  quint32 deviceMajor = 0;
  quint32 deviceMinor = 0;
  quint64 inode = 0;
  quint64 mountId = 0;

  friend auto operator<=>(const DirectoryIdentity &,
                          const DirectoryIdentity &) = default;
};

struct PreparedRoot final {
  UniqueFd descriptor;
  quint64 mountId = 0;
  std::vector<QString> exclusions;
};

[[nodiscard]] bool unsupportedFilesystem(const long type) {
#ifdef NFS_SUPER_MAGIC
  if (type == NFS_SUPER_MAGIC)
    return true;
#endif
#ifdef SMB2_SUPER_MAGIC
  if (type == SMB2_SUPER_MAGIC)
    return true;
#endif
#ifdef CIFS_SUPER_MAGIC
  if (type == CIFS_SUPER_MAGIC)
    return true;
#endif
#ifdef CEPH_SUPER_MAGIC
  if (type == CEPH_SUPER_MAGIC)
    return true;
#endif
#ifdef CODA_SUPER_MAGIC
  if (type == CODA_SUPER_MAGIC)
    return true;
#endif
#ifdef AFS_SUPER_MAGIC
  if (type == AFS_SUPER_MAGIC)
    return true;
#endif
#ifdef NCP_SUPER_MAGIC
  if (type == NCP_SUPER_MAGIC)
    return true;
#endif
#ifdef V9FS_MAGIC
  if (type == V9FS_MAGIC)
    return true;
#endif
#ifdef FUSE_SUPER_MAGIC
  if (type == FUSE_SUPER_MAGIC)
    return true;
#endif
#ifdef AUTOFS_SUPER_MAGIC
  if (type == AUTOFS_SUPER_MAGIC)
    return true;
#endif
#ifdef PROC_SUPER_MAGIC
  if (type == PROC_SUPER_MAGIC)
    return true;
#endif
#ifdef SYSFS_MAGIC
  if (type == SYSFS_MAGIC)
    return true;
#endif
#ifdef CGROUP_SUPER_MAGIC
  if (type == CGROUP_SUPER_MAGIC)
    return true;
#endif
#ifdef CGROUP2_SUPER_MAGIC
  if (type == CGROUP2_SUPER_MAGIC)
    return true;
#endif
#ifdef SECURITYFS_MAGIC
  if (type == SECURITYFS_MAGIC)
    return true;
#endif
#ifdef DEBUGFS_MAGIC
  if (type == DEBUGFS_MAGIC)
    return true;
#endif
#ifdef TRACEFS_MAGIC
  if (type == TRACEFS_MAGIC)
    return true;
#endif
#ifdef BPF_FS_MAGIC
  if (type == BPF_FS_MAGIC)
    return true;
#endif
#ifdef NSFS_MAGIC
  if (type == NSFS_MAGIC)
    return true;
#endif
  return false;
}

[[nodiscard]] int openSymlinkFree(const std::filesystem::path &path,
                                  const int flags) {
#ifdef SYS_openat2
  const auto &native = path.native();
  if (native.empty() || native.find('\0') != std::string::npos) {
    errno = EINVAL;
    return -1;
  }
  open_how how{};
  how.flags = static_cast<quint64>(flags);
  how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
  return static_cast<int>(
      ::syscall(SYS_openat2, AT_FDCWD, native.c_str(), &how, sizeof(how)));
#else
  Q_UNUSED(path)
  Q_UNUSED(flags)
  errno = ENOSYS;
  return -1;
#endif
}

[[nodiscard]] int openRelativeBeneath(const int root,
                                      const QByteArray &relativePath,
                                      const int flags,
                                      const bool preventMountCrossing) {
#ifdef SYS_openat2
  if (relativePath.isEmpty() || relativePath.contains('\0')) {
    errno = EINVAL;
    return -1;
  }
  open_how how{};
  how.flags = static_cast<quint64>(flags);
  how.resolve = RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS;
  if (preventMountCrossing)
    how.resolve |= RESOLVE_NO_XDEV;
  return static_cast<int>(::syscall(SYS_openat2, root, relativePath.constData(),
                                    &how, sizeof(how)));
#else
  Q_UNUSED(root)
  Q_UNUSED(relativePath)
  Q_UNUSED(flags)
  Q_UNUSED(preventMountCrossing)
  errno = ENOSYS;
  return -1;
#endif
}

[[nodiscard]] bool readStatx(const int descriptor, struct statx &attributes) {
  constexpr auto mask = STATX_TYPE | STATX_INO | STATX_MNT_ID;
  return ::statx(descriptor, "", AT_EMPTY_PATH | AT_STATX_SYNC_AS_STAT, mask,
                 &attributes) == 0 &&
         (attributes.stx_mask & mask) == mask;
}

[[nodiscard]] bool readStatxAt(const int directory, const char *name,
                               struct statx &attributes) {
  constexpr auto mask = STATX_TYPE | STATX_INO | STATX_MNT_ID;
  return ::statx(directory, name,
                 AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT | AT_STATX_SYNC_AS_STAT,
                 mask, &attributes) == 0 &&
         (attributes.stx_mask & mask) == mask;
}

[[nodiscard]] DirectoryIdentity identityFor(const struct statx &attributes) {
  return {
      .deviceMajor = attributes.stx_dev_major,
      .deviceMinor = attributes.stx_dev_minor,
      .inode = attributes.stx_ino,
      .mountId = attributes.stx_mnt_id,
  };
}

[[nodiscard]] std::optional<QString> decodeName(const std::string &name) {
  QStringDecoder decoder(QStringDecoder::Utf8);
  QString decoded = decoder.decode(
      QByteArrayView(name.data(), static_cast<qsizetype>(name.size())));
  if (decoder.hasError() || decoded.isEmpty() || decoded == u"." ||
      decoded == u".." || decoded.contains(u'/') || decoded.contains(u'\0')) {
    return std::nullopt;
  }
  return decoded;
}

[[nodiscard]] bool validExclusion(const QStringView prefix) {
  if (prefix.isEmpty() || prefix.startsWith(u'/') || prefix.endsWith(u'/') ||
      prefix.toUtf8().size() > maximumFilesystemRelativeParentBytes) {
    return false;
  }
  const auto components = prefix.split(u'/', Qt::KeepEmptyParts);
  return std::ranges::all_of(components, [](const QStringView component) {
    return !component.isEmpty() && component != u"." && component != u".." &&
           !component.contains(u'\0');
  });
}

[[nodiscard]] bool exclusionContains(const QStringView exclusion,
                                     const QStringView relativePath) {
  return relativePath == exclusion ||
         (relativePath.startsWith(exclusion) &&
          relativePath.size() > exclusion.size() &&
          relativePath.at(exclusion.size()) == u'/');
}

[[nodiscard]] int addWatch(const int inotifyDescriptor,
                           const int directoryDescriptor) {
  QByteArray descriptorPath("/proc/self/fd/");
  descriptorPath.append(QByteArray::number(directoryDescriptor));
  return ::inotify_add_watch(inotifyDescriptor, descriptorPath.constData(),
                             watchedEventMask);
}

class WatchPlanBuilder final {
public:
  WatchPlanBuilder(const FilesystemIndexPolicy &policy,
                   const std::stop_token cancellation,
                   FilesystemWatchPlan &plan)
      : privatePaths_{policy.cacheDirectory}, policy_(policy),
        cancellation_(cancellation), plan_(plan) {}

  void run() {
    plan_.roots.reserve(static_cast<qsizetype>(policy_.roots.size()));
    if (!policy_.enabled) {
      plan_.status = FilesystemWatchSetupStatus::Disabled;
      return;
    }
    if (policy_.roots.empty()) {
      plan_.status = FilesystemWatchSetupStatus::NoAcceptedRoots;
      return;
    }
    if (std::cmp_greater(policy_.roots.size(), maximumFilesystemRoots)) {
      plan_.status = FilesystemWatchSetupStatus::InvalidPolicy;
      return;
    }
    for (const auto &root : policy_.roots) {
      if (std::cmp_greater(root.excludedRelativePathPrefixes.size(),
                           maximumFilesystemExclusionsPerRoot) ||
          !std::ranges::all_of(root.excludedRelativePathPrefixes,
                               &validExclusion)) {
        plan_.status = FilesystemWatchSetupStatus::InvalidPolicy;
        return;
      }
    }

    const auto descriptor = ::inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (descriptor < 0) {
      plan_.resourceLimited = exhausted(errno);
      plan_.status =
          errno == ENOSYS
              ? FilesystemWatchSetupStatus::FilesystemCapabilityUnavailable
              : FilesystemWatchSetupStatus::ResourceLimitReached;
      return;
    }
    plan_.descriptor = descriptor;

    std::set<DirectoryIdentity> configuredRootIdentities;
    bool hasAcceptedRoot = false;
    bool partial = false;
    for (std::size_t index = 0; index < policy_.roots.size(); ++index) {
      if (cancellation_.stop_requested()) {
        plan_.status = FilesystemWatchSetupStatus::Cancelled;
        return;
      }

      FilesystemRootWatchReport rootReport{
          .configuredRootIndex = static_cast<qsizetype>(index),
      };
      const auto prepared = prepareRoot(policy_.roots.at(index), rootReport);
      if (!prepared) {
        partial = true;
        plan_.roots.append(rootReport);
        if (rootReport.status ==
            FilesystemRootWatchStatus::FilesystemCapabilityUnavailable) {
          plan_.status =
              FilesystemWatchSetupStatus::FilesystemCapabilityUnavailable;
          return;
        }
        continue;
      }

      struct statx attributes{};
      if (!readStatx(prepared->descriptor.get(), attributes)) {
        rootReport.status =
            errno == ENOSYS
                ? FilesystemRootWatchStatus::FilesystemCapabilityUnavailable
                : FilesystemRootWatchStatus::InvalidRoot;
        plan_.roots.append(rootReport);
        partial = true;
        if (errno == ENOSYS) {
          plan_.status =
              FilesystemWatchSetupStatus::FilesystemCapabilityUnavailable;
          return;
        }
        continue;
      }
      const auto rootIdentity = identityFor(attributes);
      if (!configuredRootIdentities.insert(rootIdentity).second) {
        rootReport.status = FilesystemRootWatchStatus::DuplicateRoot;
        plan_.roots.append(rootReport);
        partial = true;
        continue;
      }

      hasAcceptedRoot = true;
      std::set<DirectoryIdentity> traversed{rootIdentity};
      std::set<DirectoryIdentity> active{rootIdentity};
      const auto before = plan_.watchedDirectories;
      rootReport.status = FilesystemRootWatchStatus::Ready;
      walk(prepared->descriptor.get(), prepared->descriptor.get(),
           prepared->mountId, prepared->exclusions, QString{}, 0, traversed,
           active, rootReport);
      rootReport.watchedDirectories = plan_.watchedDirectories - before;
      partial =
          partial || rootReport.status != FilesystemRootWatchStatus::Ready;
      plan_.roots.append(rootReport);
    }

    if (cancellation_.stop_requested()) {
      plan_.status = FilesystemWatchSetupStatus::Cancelled;
    } else if (!hasAcceptedRoot) {
      plan_.status = FilesystemWatchSetupStatus::NoAcceptedRoots;
    } else if (plan_.watchedDirectories == 0) {
      plan_.status = FilesystemWatchSetupStatus::ResourceLimitReached;
    } else {
      plan_.status = partial || plan_.failedDirectories != 0
                         ? FilesystemWatchSetupStatus::Partial
                         : FilesystemWatchSetupStatus::Ready;
    }
  }

private:
  [[nodiscard]] std::optional<PreparedRoot>
  prepareRoot(const FilesystemIndexRoot &configuredRoot,
              FilesystemRootWatchReport &report) const {
    const auto &path = configuredRoot.path;
    if (!path.is_absolute() || path.native().empty() ||
        path.native().find('\0') != std::string::npos) {
      report.status = FilesystemRootWatchStatus::InvalidRoot;
      return std::nullopt;
    }
    UniqueFd descriptor(openSymlinkFree(
        path, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (!descriptor) {
      report.status =
          errno == ENOSYS
              ? FilesystemRootWatchStatus::FilesystemCapabilityUnavailable
              : FilesystemRootWatchStatus::InvalidRoot;
      return std::nullopt;
    }
    struct statx attributes{};
    if (!readStatx(descriptor.get(), attributes) ||
        (attributes.stx_mode & S_IFMT) != S_IFDIR) {
      report.status =
          errno == ENOSYS
              ? FilesystemRootWatchStatus::FilesystemCapabilityUnavailable
              : FilesystemRootWatchStatus::InvalidRoot;
      return std::nullopt;
    }
    struct statfs filesystem{};
    if (::fstatfs(descriptor.get(), &filesystem) != 0) {
      report.status = FilesystemRootWatchStatus::InvalidRoot;
      return std::nullopt;
    }
    if (!policy_.allowRemoteFilesystems &&
        unsupportedFilesystem(filesystem.f_type)) {
      report.status = FilesystemRootWatchStatus::UnsupportedFilesystem;
      return std::nullopt;
    }

    auto exclusions = configuredRoot.excludedRelativePathPrefixes;
    std::sort(exclusions.begin(), exclusions.end(),
              [](const QString &left, const QString &right) {
                return QString::compare(left, right, Qt::CaseSensitive) < 0;
              });
    exclusions.erase(std::unique(exclusions.begin(), exclusions.end()),
                     exclusions.end());
    return PreparedRoot{
        .descriptor = std::move(descriptor),
        .mountId = attributes.stx_mnt_id,
        .exclusions = std::move(exclusions),
    };
  }

  static bool exhausted(int error) {
    return error == ENOSPC || error == EMFILE || error == ENFILE ||
           error == ENOMEM;
  }

  void markFailure(FilesystemRootWatchReport &report, const int error) {
    ++plan_.failedDirectories;
    plan_.resourceLimited |= exhausted(error);
    report.status = exhausted(error)
                        ? FilesystemRootWatchStatus::ResourceLimitReached
                        : FilesystemRootWatchStatus::Partial;
  }

  void walk(const int directory, const int root, const quint64 rootMountId,
            const std::vector<QString> &exclusions, const QString &parent,
            const quint32 depth, std::set<DirectoryIdentity> &traversed,
            std::set<DirectoryIdentity> &active,
            FilesystemRootWatchReport &report) {
    if (cancellation_.stop_requested())
      return;
    const auto location = filesystemDescriptorPath(directory);
    if (!location || privatePaths_.excludes(*location))
      return;
    if (plan_.watchedDirectories == maximumFilesystemWatchDirectories) {
      markFailure(report, ENOSPC);
      return;
    }
    const auto watch = addWatch(plan_.descriptor, directory);
    if (watch < 0) {
      markFailure(report, errno);
      return;
    }
    if (depth == 0)
      plan_.rootWatches.append(watch);
    ++plan_.watchedDirectories;

    const auto duplicate = ::dup(directory);
    if (duplicate < 0) {
      markFailure(report, errno);
      return;
    }
    std::unique_ptr<DIR, DirectoryCloser> stream(::fdopendir(duplicate));
    if (!stream) {
      ::close(duplicate);
      markFailure(report, errno);
      return;
    }

    std::vector<std::string> names;
    std::size_t nameBytes = 0;
    errno = 0;
    while (const auto *entry = ::readdir(stream.get())) {
      if (cancellation_.stop_requested())
        return;
      const std::string_view name(entry->d_name);
      if (name == "." || name == "..")
        continue;
      if (names.size() == maximumDirectoryChildren ||
          nameBytes > maximumDirectoryNameBytes - name.size()) {
        markFailure(report, EOVERFLOW);
        return;
      }
      nameBytes += name.size();
      names.emplace_back(name);
    }
    if (errno != 0)
      markFailure(report, errno);

    std::sort(names.begin(), names.end());
    for (const auto &rawName : names) {
      if (cancellation_.stop_requested())
        return;
      if (!policy_.includeHidden && !rawName.empty() && rawName.front() == '.')
        continue;
      const auto name = decodeName(rawName);
      if (!name)
        continue;
      const auto relativePath =
          parent.isEmpty() ? *name : parent + QLatin1Char('/') + *name;
      if (std::ranges::any_of(exclusions, [&](const QString &exclusion) {
            return exclusionContains(exclusion, relativePath);
          })) {
        continue;
      }

      struct statx attributes{};
      if (!readStatxAt(directory, rawName.c_str(), attributes)) {
        if (errno == ENOSYS) {
          report.status =
              FilesystemRootWatchStatus::FilesystemCapabilityUnavailable;
          return;
        }
        markFailure(report, errno);
        continue;
      }
      auto type = attributes.stx_mode & S_IFMT;
      UniqueFd child;
      if (type == S_IFLNK) {
        if (!policy_.followSymlinks)
          continue;
        child = UniqueFd(
            openRelativeBeneath(root, relativePath.toUtf8(),
                                O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NONBLOCK,
                                !policy_.includeNestedMounts));
        if (!child) {
          if (exhausted(errno))
            markFailure(report, errno);
          continue;
        }
        if (!readStatx(child.get(), attributes)) {
          if (errno == ENOSYS) {
            report.status =
                FilesystemRootWatchStatus::FilesystemCapabilityUnavailable;
            return;
          }
          markFailure(report, errno);
          continue;
        }
        type = attributes.stx_mode & S_IFMT;
      } else if (type == S_IFDIR) {
        child = UniqueFd(::openat(directory, rawName.c_str(),
                                  O_RDONLY | O_DIRECTORY | O_CLOEXEC |
                                      O_NOFOLLOW | O_NONBLOCK));
        if (!child && exhausted(errno))
          markFailure(report, errno);
      }
      if (type != S_IFDIR || !child)
        continue;
      if (policy_.followSymlinks &&
          !filesystemTargetAllowed(root, child.get(), policy_.includeHidden,
                                   exclusions, privatePaths_))
        continue;
      if (attributes.stx_mnt_id != rootMountId &&
          !policy_.includeNestedMounts) {
        continue;
      }
      if (attributes.stx_mnt_id != rootMountId &&
          !policy_.allowRemoteFilesystems) {
        struct statfs filesystem{};
        if (::fstatfs(child.get(), &filesystem) != 0) {
          markFailure(report, errno);
          continue;
        }
        if (unsupportedFilesystem(filesystem.f_type))
          continue;
      }
      struct statx opened{};
      if (!readStatx(child.get(), opened) ||
          (opened.stx_mode & S_IFMT) != S_IFDIR ||
          identityFor(opened) != identityFor(attributes)) {
        if (errno == ENOSYS) {
          report.status =
              FilesystemRootWatchStatus::FilesystemCapabilityUnavailable;
          return;
        }
        markFailure(report, errno);
        continue;
      }
      const auto identity = identityFor(opened);
      if (active.contains(identity) || !traversed.insert(identity).second)
        continue;
      if (depth == maximumFilesystemTraversalDepth ||
          relativePath.toUtf8().size() > maximumFilesystemRelativeParentBytes) {
        markFailure(report, EOVERFLOW);
        continue;
      }
      active.insert(identity);
      walk(child.get(), root, rootMountId, exclusions, relativePath, depth + 1,
           traversed, active, report);
      active.erase(identity);
      if (report.status ==
          FilesystemRootWatchStatus::FilesystemCapabilityUnavailable) {
        return;
      }
    }
  }

  const FilesystemPrivatePaths privatePaths_;
  const FilesystemIndexPolicy &policy_;
  std::stop_token cancellation_;
  FilesystemWatchPlan &plan_;
};

} // namespace

FilesystemWatchPlan::~FilesystemWatchPlan() {
  if (descriptor >= 0)
    ::close(descriptor);
}

FilesystemWatchPlan::FilesystemWatchPlan(FilesystemWatchPlan &&other) noexcept
    : status(other.status), roots(std::move(other.roots)),
      watchedDirectories(other.watchedDirectories),
      failedDirectories(other.failedDirectories),
      resourceLimited(other.resourceLimited),
      rootWatches(std::move(other.rootWatches)),
      descriptor(std::exchange(other.descriptor, -1)) {}

FilesystemWatchPlan &
FilesystemWatchPlan::operator=(FilesystemWatchPlan &&other) noexcept {
  if (this == &other)
    return *this;
  if (descriptor >= 0)
    ::close(descriptor);
  status = other.status;
  roots = std::move(other.roots);
  watchedDirectories = other.watchedDirectories;
  failedDirectories = other.failedDirectories;
  resourceLimited = other.resourceLimited;
  rootWatches = std::move(other.rootWatches);
  descriptor = std::exchange(other.descriptor, -1);
  return *this;
}

bool FilesystemWatchPlan::usable() const {
  return descriptor >= 0 && watchedDirectories != 0 &&
         (status == FilesystemWatchSetupStatus::Ready ||
          status == FilesystemWatchSetupStatus::Partial);
}

FilesystemChangeMonitor::FilesystemChangeMonitor(QObject *parent)
    : QObject(parent) {}

FilesystemChangeMonitor::~FilesystemChangeMonitor() { stop(); }

FilesystemWatchPlan
FilesystemChangeMonitor::prepare(const FilesystemIndexPolicy &policy,
                                 const std::stop_token cancellation) {
  FilesystemWatchPlan plan;
  WatchPlanBuilder(policy, cancellation, plan).run();
  return plan;
}

bool FilesystemChangeMonitor::install(FilesystemWatchPlan plan) {
  stop();
  status_ = plan.status;
  watchedDirectories_ = plan.watchedDirectories;
  if (!plan.usable())
    return false;
  rootWatches_ = std::move(plan.rootWatches);
  notified_ = false;
  descriptor_ = std::exchange(plan.descriptor, -1);
  notifier_ = std::make_unique<QSocketNotifier>(
      descriptor_, QSocketNotifier::Type::Read, this);
  connect(notifier_.get(), &QSocketNotifier::activated, this,
          [this](QSocketDescriptor, QSocketNotifier::Type) { drainEvents(); });
  return true;
}

void FilesystemChangeMonitor::stop() {
  if (notifier_) {
    notifier_->setEnabled(false);
    notifier_.reset();
  }
  if (descriptor_ >= 0) {
    ::close(descriptor_);
    descriptor_ = -1;
  }
  watchedDirectories_ = 0;
}

bool FilesystemChangeMonitor::active() const {
  return !notified_ && descriptor_ >= 0 && notifier_ && notifier_->isEnabled();
}

FilesystemWatchSetupStatus FilesystemChangeMonitor::status() const {
  return status_;
}

quint64 FilesystemChangeMonitor::watchedDirectories() const {
  return watchedDirectories_;
}

void FilesystemChangeMonitor::drainEvents() {
  if (descriptor_ < 0 || !notifier_)
    return;

  alignas(inotify_event) std::array<std::byte, eventBufferBytes> buffer{};
  bool rootChangedNow = false;
  bool changed = false;
  bool failed = false;
  while (true) {
    const auto bytes = ::read(descriptor_, buffer.data(), buffer.size());
    if (bytes < 0) {
      if (errno == EINTR)
        continue;
      if (errno != EAGAIN && errno != EWOULDBLOCK)
        failed = true;
      break;
    }
    if (bytes == 0) {
      failed = true;
      break;
    }

    std::size_t offset = 0;
    while (offset + sizeof(inotify_event) <= static_cast<std::size_t>(bytes)) {
      const auto *event = reinterpret_cast<const inotify_event *>(
          buffer.data() + static_cast<std::ptrdiff_t>(offset));
      const auto eventSize = sizeof(inotify_event) + event->len;
      if (eventSize > static_cast<std::size_t>(bytes) - offset) {
        failed = true;
        break;
      }
      if ((event->mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_UNMOUNT)) &&
          rootWatches_.contains(event->wd))
        rootChangedNow = true;
      if ((event->mask & IN_Q_OVERFLOW) != 0)
        failed = true;
      if ((event->mask & (IN_ATTRIB | IN_CLOSE_WRITE | IN_CREATE | IN_DELETE |
                          IN_DELETE_SELF | IN_MOVE_SELF | IN_MOVED_FROM |
                          IN_MOVED_TO | IN_UNMOUNT)) != 0) {
        changed = true;
      }
      offset += eventSize;
    }
    if (failed)
      break;
  }

  if (!changed && !failed)
    return;
  // Coalesce ordinary writes, but a selected root disappearing during a
  // long cooldown must still be able to bring the deadline forward.
  if (failed || rootChangedNow)
    notifier_->setEnabled(false);
  const bool first = !std::exchange(notified_, true);
  if (failed)
    emit monitoringFailed();
  if (rootChangedNow)
    emit rootChanged();
  if (first)
    emit changeDetected();
}

} // namespace HyprShelld::Searchd
