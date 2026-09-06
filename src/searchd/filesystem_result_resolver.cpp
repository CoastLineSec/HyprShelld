#include "filesystem_result_resolver.h"
#include "filesystem_target_policy.h"

#include <QFile>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <limits.h>
#include <linux/magic.h>
#include <optional>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/openat2.h>
#endif

namespace HyprShelld::Searchd {
namespace {

class UniqueFd final {
public:
  explicit UniqueFd(const int descriptor = -1) : descriptor_(descriptor) {}
  ~UniqueFd() {
    if (descriptor_ >= 0)
      ::close(descriptor_);
  }
  UniqueFd(const UniqueFd &) = delete;
  UniqueFd &operator=(const UniqueFd &) = delete;
  [[nodiscard]] int get() const { return descriptor_; }
  [[nodiscard]] explicit operator bool() const { return descriptor_ >= 0; }

private:
  int descriptor_;
};

[[nodiscard]] std::filesystem::path nativePath(const QString &path) {
  const auto bytes = QFile::encodeName(path);
  return std::filesystem::path(bytes.constData());
}

[[nodiscard]] bool validComponent(const QStringView component) {
  return !component.isEmpty() && component != u"." && component != u".." &&
         !component.contains(u'/') && !component.contains(QChar(0));
}

[[nodiscard]] bool validRelativeParent(const QStringView parent) {
  if (parent.isEmpty())
    return true;
  if (parent.startsWith(u'/') || parent.endsWith(u'/') ||
      parent.contains(u"//") || parent.contains(QChar(0))) {
    return false;
  }
  const auto components = parent.toString().split(u'/', Qt::KeepEmptyParts);
  return std::ranges::all_of(components, [](const QString &component) {
    return validComponent(component);
  });
}

[[nodiscard]] bool excluded(const SearchFilesystemRoot &root,
                            const QStringView relativePath) {
  return std::ranges::any_of(
      root.excludedRelativePathPrefixes, [&](const QString &prefix) {
        return relativePath == prefix ||
               (relativePath.startsWith(prefix) &&
                relativePath.size() > prefix.size() &&
                relativePath.at(prefix.size()) == QLatin1Char('/'));
      });
}

[[nodiscard]] int openAbsoluteRoot(const std::filesystem::path &path) {
#ifdef SYS_openat2
  const auto &native = path.native();
  if (native.empty() || native.find('\0') != std::string::npos)
    return -1;
  open_how how{};
  how.flags = O_PATH | O_DIRECTORY | O_CLOEXEC;
  how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
  return static_cast<int>(
      ::syscall(SYS_openat2, AT_FDCWD, native.c_str(), &how, sizeof(how)));
#else
  Q_UNUSED(path)
  errno = ENOSYS;
  return -1;
#endif
}

[[nodiscard]] int openTarget(const int root, const QByteArray &relativePath,
                             const SearchFilesystemConfig &config) {
#ifdef SYS_openat2
  if (relativePath.isEmpty() || relativePath.contains('\0'))
    return -1;
  open_how how{};
  how.flags = O_PATH | O_CLOEXEC;
  how.resolve = RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS;
  if (!config.followSymlinks)
    how.resolve |= RESOLVE_NO_SYMLINKS;
  if (!config.includeNestedMounts)
    how.resolve |= RESOLVE_NO_XDEV;
  return static_cast<int>(::syscall(SYS_openat2, root, relativePath.constData(),
                                    &how, sizeof(how)));
#else
  Q_UNUSED(root)
  Q_UNUSED(relativePath)
  Q_UNUSED(config)
  errno = ENOSYS;
  return -1;
#endif
}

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
  return false;
}

} // namespace

FilesystemResultResolution
resolveFilesystemResult(const SearchFilesystemConfig &config,
                        const FilesystemIndexEntry &entry) {
  if (!config.enabled || !validComponent(entry.basename) ||
      !validRelativeParent(entry.relativeParent) ||
      entry.rootIdentity.isEmpty()) {
    return {.status = FilesystemResultResolveStatus::InvalidEntry};
  }
  const auto relativePath =
      entry.relativeParent.isEmpty()
          ? entry.basename
          : entry.relativeParent + QLatin1Char('/') + entry.basename;

  for (const auto &root : config.roots) {
    const auto identity = FilesystemNameIndex::identifyRoot(
        nativePath(root.path), config.allowRemoteFilesystems);
    if (identity.status ==
        FilesystemRootIdentityStatus::FilesystemCapabilityUnavailable) {
      return {
          .status =
              FilesystemResultResolveStatus::FilesystemCapabilityUnavailable};
    }
    if (identity.status != FilesystemRootIdentityStatus::Ready ||
        identity.rootIdentity != entry.rootIdentity) {
      continue;
    }
    if (excluded(root, relativePath))
      return {.status = FilesystemResultResolveStatus::PolicyRejected};

    UniqueFd rootDescriptor(openAbsoluteRoot(nativePath(root.path)));
    if (!rootDescriptor) {
      return {.status = errno == ENOSYS
                            ? FilesystemResultResolveStatus::
                                  FilesystemCapabilityUnavailable
                            : FilesystemResultResolveStatus::RootUnavailable};
    }
    UniqueFd target(openTarget(rootDescriptor.get(),
                               QFile::encodeName(relativePath), config));
    if (!target) {
      return {.status = errno == ENOSYS
                            ? FilesystemResultResolveStatus::
                                  FilesystemCapabilityUnavailable
                            : FilesystemResultResolveStatus::EntryUnavailable};
    }

    struct stat attributes{};
    if (::fstat(target.get(), &attributes) != 0)
      return {.status = FilesystemResultResolveStatus::EntryUnavailable};
    const auto kindMatches = (entry.kind == FilesystemEntryKind::File &&
                              S_ISREG(attributes.st_mode)) ||
                             (entry.kind == FilesystemEntryKind::Folder &&
                              S_ISDIR(attributes.st_mode));
    if (!kindMatches)
      return {.status = FilesystemResultResolveStatus::KindMismatch};
    if (!config.allowRemoteFilesystems) {
      struct statfs filesystem{};
      if (::fstatfs(target.get(), &filesystem) != 0 ||
          unsupportedFilesystem(filesystem.f_type)) {
        return {.status = FilesystemResultResolveStatus::PolicyRejected};
      }
    }

    if (!filesystemTargetAllowed(rootDescriptor.get(), target.get(),
                                 config.includeHidden,
                                 root.excludedRelativePathPrefixes))
      return {.status = FilesystemResultResolveStatus::PolicyRejected};
    const auto resolved = filesystemDescriptorPath(target.get());
    if (!resolved)
      return {.status = FilesystemResultResolveStatus::EntryUnavailable};
    const auto uri = QUrl::fromLocalFile(*resolved);
    if (!uri.isValid() || uri.scheme() != QStringLiteral("file"))
      return {.status = FilesystemResultResolveStatus::EntryUnavailable};
    return {
        .status = FilesystemResultResolveStatus::Ready,
        .uri = uri,
        .configuredRootPath = root.path,
    };
  }
  return {.status = FilesystemResultResolveStatus::RootUnavailable};
}

} // namespace HyprShelld::Searchd
