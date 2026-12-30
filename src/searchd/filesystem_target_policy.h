#pragma once

#include "files/secret_paths.h"
#include <QFile>
#include <QString>

#include <limits.h>
#include <optional>
#include <unistd.h>

namespace HyprShelld::Searchd {

// Authorize the opened object, not just a user-visible symlink alias.
// Descriptor paths also let us fail closed if a target has moved outside the
// accepted root.
[[nodiscard]] inline std::optional<QString>
filesystemDescriptorPath(const int descriptor) {
  const auto link =
      QByteArray("/proc/self/fd/") + QByteArray::number(descriptor);
  QByteArray target(PATH_MAX + 1, Qt::Uninitialized);
  const auto size = ::readlink(link.constData(), target.data(), target.size());
  if (size <= 0 || size >= target.size())
    return std::nullopt;
  target.resize(size);
  const auto decoded = QFile::decodeName(target);
  if (!target.startsWith('/') ||
      decoded.endsWith(QStringLiteral(" (deleted)")) ||
      QFile::encodeName(decoded) != target)
    return std::nullopt;
  return decoded;
}

struct FilesystemPrivatePaths final {
  QString cacheDirectory;
  SecretPaths::Snapshot secrets = {};

  [[nodiscard]] bool excludes(const QString &path) const {
    return secrets.excludes(path) ||
           (!cacheDirectory.isEmpty() &&
            (path == cacheDirectory || path.startsWith(cacheDirectory + u'/')));
  }
};

template <typename Exclusions>
[[nodiscard]] bool
filesystemTargetAllowed(const int root, const int target,
                        const bool includeHidden, const Exclusions &exclusions,
                        const FilesystemPrivatePaths &privatePaths = {}) {
  const auto rootPath = filesystemDescriptorPath(root);
  const auto targetPath = filesystemDescriptorPath(target);
  if (!rootPath || !targetPath || privatePaths.excludes(*targetPath))
    return false;
  if (*rootPath == *targetPath)
    return true; // Directory traversal separately rejects ancestor loops.
  const auto prefix = rootPath->endsWith(u'/') ? *rootPath : *rootPath + u'/';
  if (!targetPath->startsWith(prefix))
    return false;
  const auto relative = targetPath->mid(prefix.size());
  if (relative.isEmpty())
    return false;
  if (!includeHidden) {
    for (const auto &component : relative.split(u'/')) {
      if (component.startsWith(u'.'))
        return false;
    }
  }
  for (const auto &exclusion : exclusions) {
    if (relative == exclusion || relative.startsWith(exclusion + u'/'))
      return false;
  }
  return true;
}

} // namespace HyprShelld::Searchd
