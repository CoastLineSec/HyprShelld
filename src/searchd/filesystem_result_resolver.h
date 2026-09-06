#pragma once

#include "config/search_settings.h"
#include "filesystem_name_index.h"

#include <QString>
#include <QUrl>

namespace HyprShelld::Searchd {

enum class FilesystemResultResolveStatus {
  Ready,
  InvalidEntry,
  RootUnavailable,
  EntryUnavailable,
  KindMismatch,
  PolicyRejected,
  FilesystemCapabilityUnavailable,
};

struct FilesystemResultResolution final {
  FilesystemResultResolveStatus status =
      FilesystemResultResolveStatus::EntryUnavailable;
  QUrl uri;
  QString configuredRootPath;
};

// Resolves only a row returned by the bound SQLite generation. The caller is
// responsible for capability ownership/generation checks before reaching this
// function. This function reopens a matching current configured root and then
// resolves the cached relative components beneath that descriptor.
[[nodiscard]] FilesystemResultResolution
resolveFilesystemResult(const SearchFilesystemConfig &config,
                        const FilesystemIndexEntry &entry);

} // namespace HyprShelld::Searchd
