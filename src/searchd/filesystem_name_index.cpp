#include "filesystem_name_index.h"
#include "extraction_process.h"
#include "filesystem_target_policy.h"
#include "user_xattr_extractor.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QStringConverter>

#include <sqlite3.h>

#include <dirent.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <linux/openat2.h>
#include <linux/stat.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace HyprShelld::Searchd {
namespace {

constexpr std::size_t maximumDirectoryNameBytes =
    std::size_t{64} * 1024U * 1024U;
constexpr quint64 maximumFilesystemExtractedCandidates = 4'096;
constexpr qsizetype excerptHydrationWindowCodeUnits = 480;
constexpr auto schemaIdentity = "filesystem-index-v3-media-xattrs";
constexpr auto normalizedNameCollation = "searchd_nfkc_casefold_v1";

class UniqueFd final {
public:
  UniqueFd() = default;
  explicit UniqueFd(const int fd) : fd_(fd) {}
  ~UniqueFd() {
    if (fd_ >= 0)
      ::close(fd_);
  }

  UniqueFd(const UniqueFd &) = delete;
  UniqueFd &operator=(const UniqueFd &) = delete;

  UniqueFd(UniqueFd &&other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
  UniqueFd &operator=(UniqueFd &&other) noexcept {
    if (this == &other)
      return *this;
    if (fd_ >= 0)
      ::close(fd_);
    fd_ = std::exchange(other.fd_, -1);
    return *this;
  }

  [[nodiscard]] int get() const { return fd_; }
  [[nodiscard]] explicit operator bool() const { return fd_ >= 0; }

private:
  int fd_ = -1;
};

// SQLite can truncate a partial database on rollback before the caller
// sees SQLITE_FULL. Observe this writer's file only, never the shared VFS.
struct BuildFileMethods final : sqlite3_io_methods {
  const sqlite3_io_methods *original = nullptr;
  quint64 *peak = nullptr;

  void observe(sqlite3 *database, quint64 &bytes) {
    sqlite3_file *file = nullptr;
    if (sqlite3_file_control(database, "main", SQLITE_FCNTL_FILE_POINTER,
                             &file) != SQLITE_OK ||
        !file || !file->pMethods)
      return;
    original = file->pMethods;
    peak = &bytes;
    static_cast<sqlite3_io_methods &>(*this) = *original;
    xTruncate = [](sqlite3_file *writer, sqlite3_int64 size) {
      const auto *methods =
          static_cast<const BuildFileMethods *>(writer->pMethods);
      sqlite3_int64 length = 0;
      if (methods->original->xFileSize(writer, &length) == SQLITE_OK &&
          length > 0)
        *methods->peak = std::max(*methods->peak, static_cast<quint64>(length));
      return methods->original->xTruncate(writer, size);
    };
    file->pMethods = this;
  }
};

class SqliteDatabase final {
public:
  SqliteDatabase() = default;
  ~SqliteDatabase() {
    if (database_)
      sqlite3_close(database_);
  }

  SqliteDatabase(const SqliteDatabase &) = delete;
  SqliteDatabase &operator=(const SqliteDatabase &) = delete;

  [[nodiscard]] bool open(const std::string &path, const int flags) {
    return sqlite3_open_v2(path.c_str(), &database_, flags, nullptr) ==
           SQLITE_OK;
  }

  [[nodiscard]] sqlite3 *get() const { return database_; }

  [[nodiscard]] bool close() {
    if (!database_)
      return true;
    const auto result = sqlite3_close(database_);
    if (result != SQLITE_OK)
      return false;
    database_ = nullptr;
    return true;
  }

private:
  sqlite3 *database_ = nullptr;
};

class SqliteStatement final {
public:
  SqliteStatement() = default;
  ~SqliteStatement() {
    if (statement_)
      sqlite3_finalize(statement_);
  }

  SqliteStatement(const SqliteStatement &) = delete;
  SqliteStatement &operator=(const SqliteStatement &) = delete;

  [[nodiscard]] bool prepare(sqlite3 *database, const char *sql) {
    return sqlite3_prepare_v2(database, sql, -1, &statement_, nullptr) ==
           SQLITE_OK;
  }

  [[nodiscard]] sqlite3_stmt *get() const { return statement_; }

private:
  sqlite3_stmt *statement_ = nullptr;
};

[[nodiscard]] int compareNormalizedNames(void *, const int leftSize,
                                         const void *leftValue,
                                         const int rightSize,
                                         const void *rightValue) noexcept {
  const auto left =
      QString::fromUtf8(static_cast<const char *>(leftValue), leftSize)
          .normalized(QString::NormalizationForm_KC)
          .toCaseFolded();
  const auto right =
      QString::fromUtf8(static_cast<const char *>(rightValue), rightSize)
          .normalized(QString::NormalizationForm_KC)
          .toCaseFolded();
  const auto comparison = QString::compare(left, right, Qt::CaseSensitive);
  if (comparison < 0)
    return -1;
  if (comparison > 0)
    return 1;
  return 0;
}

[[nodiscard]] bool registerNormalizedNameCollation(sqlite3 *database) {
  return sqlite3_create_collation_v2(
             database, normalizedNameCollation, SQLITE_UTF8, nullptr,
             &compareNormalizedNames, nullptr) == SQLITE_OK;
}

struct DirectoryCloser final {
  void operator()(DIR *directory) const {
    if (directory)
      ::closedir(directory);
  }
};

struct DatabaseLocation final {
  UniqueFd directory;
  std::string filename;
  std::string descriptorPath;
};

struct ResolvedRoot final {
  UniqueFd descriptor;
  QString identity;
  std::vector<QString> exclusions;
  qsizetype configuredRootIndex = -1;
  quint64 mountId = 0;
  quint32 deviceMajor = 0;
  quint32 deviceMinor = 0;
  quint64 inode = 0;
};

enum class PolicyResolutionStatus {
  Ready,
  Disabled,
  NoAcceptedRoots,
  Invalid,
  CapabilityUnavailable,
};

struct PolicyResolution final {
  PolicyResolutionStatus status = PolicyResolutionStatus::Invalid;
  std::vector<ResolvedRoot> roots;
  QString digest;
  FilesystemIndexSkippedCounts skipped;
  QVector<FilesystemIndexRootBuildHealth> rootHealth;
};

enum class ExistingIndexStatus {
  Missing,
  Valid,
  Invalid,
};

struct ExistingIndex final {
  ExistingIndexStatus status = ExistingIndexStatus::Missing;
  quint64 generation = 0;
  QString policyDigest;
};

[[nodiscard]] bool validUnicodeText(const QString &text);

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
  Q_UNUSED(path);
  Q_UNUSED(flags);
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
  Q_UNUSED(root);
  Q_UNUSED(relativePath);
  Q_UNUSED(flags);
  Q_UNUSED(preventMountCrossing);
  errno = ENOSYS;
  return -1;
#endif
}

[[nodiscard]] bool hasPrivateFileMode(const struct stat &attributes) {
  return S_ISREG(attributes.st_mode) && attributes.st_uid == ::geteuid() &&
         (attributes.st_mode & 0777) == 0600;
}

[[nodiscard]] std::optional<DatabaseLocation>
prepareDatabaseLocation(const std::filesystem::path &activeDatabase,
                        FilesystemIndexError &error) {
  if (!activeDatabase.is_absolute() || activeDatabase.filename().empty() ||
      activeDatabase.filename() == "." || activeDatabase.filename() == "..") {
    error = FilesystemIndexError::DatabaseLocationRejected;
    return std::nullopt;
  }

  const auto filename = activeDatabase.filename().native();
  if (filename.empty() || filename.size() > 255 ||
      filename.find('\0') != std::string::npos ||
      filename.find('/') != std::string::npos) {
    error = FilesystemIndexError::DatabaseLocationRejected;
    return std::nullopt;
  }

  const auto parent = activeDatabase.parent_path();
  const auto directoryFd =
      openSymlinkFree(parent, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  if (directoryFd < 0) {
    if (errno == EMFILE || errno == ENFILE || errno == ENOMEM)
      error = FilesystemIndexError::ResourceLimitReached;
    else
      error = errno == ENOSYS
                  ? FilesystemIndexError::FilesystemCapabilityUnavailable
                  : FilesystemIndexError::DatabaseLocationRejected;
    return std::nullopt;
  }

  UniqueFd directory(directoryFd);
  struct stat attributes{};
  if (::fstat(directory.get(), &attributes) != 0 ||
      !S_ISDIR(attributes.st_mode) || attributes.st_uid != ::geteuid() ||
      ((attributes.st_mode & 07777) != 0700 &&
       ::fchmod(directory.get(), 0700) != 0)) {
    error = FilesystemIndexError::DatabaseLocationRejected;
    return std::nullopt;
  }

  return DatabaseLocation{
      .directory = std::move(directory),
      .filename = filename,
      .descriptorPath =
          "/proc/self/fd/" + std::to_string(directoryFd) + "/" + filename,
  };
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

[[nodiscard]] bool readStatx(const int descriptor, struct statx &attributes) {
  constexpr auto mask =
      STATX_TYPE | STATX_INO | STATX_SIZE | STATX_MTIME | STATX_MNT_ID;
  if (::statx(descriptor, "", AT_EMPTY_PATH | AT_STATX_SYNC_AS_STAT, mask,
              &attributes) != 0) {
    return false;
  }
  return (attributes.stx_mask & mask) == mask;
}

[[nodiscard]] bool readStatxAt(const int directory, const char *name,
                               struct statx &attributes) {
  constexpr auto mask =
      STATX_TYPE | STATX_INO | STATX_SIZE | STATX_MTIME | STATX_MNT_ID;
  if (::statx(directory, name,
              AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT | AT_STATX_SYNC_AS_STAT,
              mask, &attributes) != 0) {
    return false;
  }
  return (attributes.stx_mask & mask) == mask;
}

[[nodiscard]] QString rootIdentity(const struct statx &attributes) {
  QByteArray identityBytes("searchd-root-v1\n");
  identityBytes.append(QByteArray::number(attributes.stx_dev_major));
  identityBytes.append('\n');
  identityBytes.append(QByteArray::number(attributes.stx_dev_minor));
  identityBytes.append('\n');
  identityBytes.append(QByteArray::number(attributes.stx_ino));
  identityBytes.append('\n');
  return QStringLiteral("r1-") +
         QString::fromLatin1(
             QCryptographicHash::hash(identityBytes, QCryptographicHash::Sha256)
                 .toHex());
}

[[nodiscard]] QString policyDigest(const FilesystemIndexPolicy &policy,
                                   const std::vector<ResolvedRoot> &roots) {
  QByteArray canonical("searchd-filesystem-policy-v5\n");
  canonical.append("enabled=1\n");
  canonical.append("include-hidden=");
  canonical.append(policy.includeHidden ? '1' : '0');
  canonical.append("\nfollow-symlinks=");
  canonical.append(policy.followSymlinks ? '1' : '0');
  canonical.append("\ninclude-nested-mounts=");
  canonical.append(policy.includeNestedMounts ? '1' : '0');
  canonical.append("\nallow-remote-filesystems=");
  canonical.append(policy.allowRemoteFilesystems ? '1' : '0');
  canonical.append("\nextract-text-markup=");
  canonical.append(policy.extraction.includeTextAndMarkupContents ? '1' : '0');
  canonical.append("\nextract-source-code=");
  canonical.append(policy.extraction.includeSourceCodeContents ? '1' : '0');
  canonical.append("\nextract-document-contents=");
  canonical.append(policy.extraction.includeDocumentContents ? '1' : '0');
  canonical.append("\nextract-document-properties=");
  canonical.append(policy.extraction.includeDocumentMetadata ? '1' : '0');
  canonical.append("\nextract-media-metadata=");
  canonical.append(policy.mediaMetadata.includeDescriptiveMetadata ? '1' : '0');
  canonical.append("\nextract-embedded-location=");
  canonical.append(policy.mediaMetadata.includeEmbeddedLocation ? '1' : '0');
  canonical.append("\nextract-user-xattrs=");
  canonical.append(policy.includeUserExtendedAttributes ? '1' : '0');
  canonical.append("\nmaximum-extracted-input-mib=");
  canonical.append(QByteArray::number(
      static_cast<quint8>(policy.extraction.maximumInputSize)));
  canonical.append("\nshow-matched-excerpts=");
  canonical.append(policy.showMatchedExcerpts ? '1' : '0');
  canonical.append('\n');
  canonical.append(
      "fields=basename,parent,kind,size,mtime,source-family,extracted-text,"
      "document-title,document-author,document-subject,document-keywords,"
      "media-metadata,embedded-location,user-extended-attributes\n");
  canonical.append("operational-index=nfkc-casefold-trigram-kind-v3\n");
  canonical.append("document-extraction-allowlist-version=");
  canonical.append(QByteArray::number(documentExtractionAllowlistVersion));
  canonical.append("\nmaximum-extracted-text-code-units=");
  canonical.append(QByteArray::number(maximumExtractedTextCodeUnits));
  canonical.append("\nmaximum-document-metadata-field-code-units=");
  canonical.append(QByteArray::number(maximumDocumentMetadataFieldCodeUnits));
  canonical.append("\nmedia-type-allowlist-version=");
  canonical.append(QByteArray::number(mediaMetadataTypeAllowlistVersion));
  canonical.append("\nmedia-field-allowlist-version=");
  canonical.append(QByteArray::number(mediaMetadataFieldAllowlistVersion));
  canonical.append("\nmedia-backends=");
  canonical.append(mediaMetadataBackendIdentity().toUtf8());
  canonical.append("\nmaximum-media-value-code-units=");
  canonical.append(QByteArray::number(maximumMediaMetadataValueCodeUnits));
  canonical.append("\nmaximum-media-text-code-units=");
  canonical.append(QByteArray::number(maximumMediaMetadataTextCodeUnits));
  canonical.append("\nuser-xattr-allowlist-version=");
  canonical.append(QByteArray::number(userExtendedAttributeAllowlistVersion));
  canonical.append("\nmaximum-user-xattr-count=");
  canonical.append(QByteArray::number(maximumUserExtendedAttributeCount));
  canonical.append("\nmaximum-user-xattr-list-bytes=");
  canonical.append(QByteArray::number(maximumUserExtendedAttributeListBytes));
  canonical.append("\nmaximum-user-xattr-name-bytes=");
  canonical.append(QByteArray::number(maximumUserExtendedAttributeNameBytes));
  canonical.append("\nmaximum-user-xattr-value-bytes=");
  canonical.append(QByteArray::number(maximumUserExtendedAttributeValueBytes));
  canonical.append("\nmaximum-user-xattr-total-value-bytes=");
  canonical.append(
      QByteArray::number(maximumUserExtendedAttributeTotalValueBytes));
  canonical.append("\nmaximum-user-xattr-text-code-units=");
  canonical.append(
      QByteArray::number(maximumUserExtendedAttributeTextCodeUnits));
  canonical.append("\nper-item-extraction-budget-ms=");
  canonical.append(
      QByteArray::number(std::chrono::duration_cast<std::chrono::milliseconds>(
                             filesystemExtractionTimeBudget)
                             .count()));
  canonical.append("\nmaximum-excerpt-code-units=");
  canonical.append(QByteArray::number(maximumFilesystemExcerptCodeUnits));
  canonical.append('\n');
  canonical.append("qt-normalization-version=" QT_VERSION_STR "\n");
  canonical.append("sqlite-version=");
  canonical.append(sqlite3_libversion());
  canonical.append('\n');
  canonical.append("maximum-entries=");
  canonical.append(QByteArray::number(maximumFilesystemIndexEntries));
  canonical.append("\nmaximum-depth=");
  canonical.append(QByteArray::number(maximumFilesystemTraversalDepth));
  canonical.append("\nmaximum-name-bytes=");
  canonical.append(QByteArray::number(maximumFilesystemNameBytes));
  canonical.append("\nmaximum-parent-bytes=");
  canonical.append(QByteArray::number(maximumFilesystemRelativeParentBytes));
  canonical.append("\nmaximum-substring-candidates=");
  canonical.append(QByteArray::number(maximumFilesystemSubstringCandidates));
  canonical.append("\nmaximum-subsequence-scan=");
  canonical.append(QByteArray::number(maximumFilesystemSubsequenceScanEntries));
  canonical.append('\n');
  for (const auto &root : roots) {
    canonical.append("root=");
    canonical.append(root.identity.toLatin1());
    canonical.append('\n');
    for (const auto &exclusion : root.exclusions) {
      canonical.append("exclude=");
      canonical.append(exclusion.toUtf8());
      canonical.append('\n');
    }
  }
  return QString::fromLatin1(
      QCryptographicHash::hash(canonical, QCryptographicHash::Sha256).toHex());
}

[[nodiscard]] bool exclusionContains(const QString &ancestor,
                                     const QString &candidate) {
  return candidate == ancestor ||
         (candidate.startsWith(ancestor) &&
          candidate.size() > ancestor.size() &&
          candidate.at(ancestor.size()) == QLatin1Char('/'));
}

[[nodiscard]] std::optional<std::vector<QString>>
canonicalExclusions(const std::vector<QString> &input) {
  if (std::cmp_greater(input.size(), maximumFilesystemExclusionsPerRoot))
    return std::nullopt;

  std::vector<QString> sorted;
  sorted.reserve(input.size());
  for (const auto &prefix : input) {
    if (prefix.isEmpty() || prefix.startsWith(QLatin1Char('/')) ||
        prefix.endsWith(QLatin1Char('/')) ||
        prefix.contains(QStringLiteral("//")) ||
        prefix.toUtf8().size() > maximumFilesystemRelativeParentBytes ||
        !validUnicodeText(prefix)) {
      return std::nullopt;
    }
    const auto components = prefix.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    if (std::any_of(components.cbegin(), components.cend(),
                    [](const QString &component) {
                      return component.isEmpty() ||
                             component == QLatin1String(".") ||
                             component == QLatin1String("..");
                    })) {
      return std::nullopt;
    }
    sorted.push_back(prefix);
  }
  std::sort(sorted.begin(), sorted.end(),
            [](const QString &left, const QString &right) {
              return QString::compare(left, right, Qt::CaseSensitive) < 0;
            });
  sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());

  std::vector<QString> canonical;
  canonical.reserve(sorted.size());
  for (const auto &prefix : sorted) {
    if (std::any_of(canonical.cbegin(), canonical.cend(),
                    [&](const QString &retained) {
                      return exclusionContains(retained, prefix);
                    })) {
      continue;
    }
    canonical.push_back(prefix);
  }
  return canonical;
}

[[nodiscard]] std::optional<std::vector<QString>>
mergeExclusions(const std::vector<QString> &left,
                const std::vector<QString> &right) {
  auto merged = left;
  merged.insert(merged.end(), right.cbegin(), right.cend());
  std::sort(merged.begin(), merged.end(),
            [](const QString &a, const QString &b) {
              return QString::compare(a, b, Qt::CaseSensitive) < 0;
            });
  merged.erase(std::unique(merged.begin(), merged.end()), merged.end());
  std::vector<QString> result;
  for (const auto &prefix : merged) {
    if (std::any_of(result.cbegin(), result.cend(),
                    [&](const QString &retained) {
                      return exclusionContains(retained, prefix);
                    })) {
      continue;
    }
    result.push_back(prefix);
  }
  if (std::cmp_greater(result.size(), maximumFilesystemExclusionsPerRoot))
    return std::nullopt;
  return result;
}

[[nodiscard]] PolicyResolution
resolvePolicy(const FilesystemIndexPolicy &policy,
              const std::stop_token cancellation) {
  PolicyResolution result;
  const auto hasExtractedSource =
      policy.extraction.includeTextAndMarkupContents ||
      policy.extraction.includeSourceCodeContents ||
      policy.extraction.includeDocumentContents ||
      policy.extraction.includeDocumentMetadata ||
      policy.mediaMetadata.includeDescriptiveMetadata ||
      policy.mediaMetadata.includeEmbeddedLocation ||
      policy.includeUserExtendedAttributes;
  if (documentInputSizeLimitBytes(policy.extraction.maximumInputSize) == 0 ||
      (policy.mediaMetadata.includeEmbeddedLocation &&
       !policy.mediaMetadata.includeDescriptiveMetadata) ||
      (policy.showMatchedExcerpts && !hasExtractedSource)) {
    result.status = PolicyResolutionStatus::Invalid;
    return result;
  }
  if (!policy.enabled) {
    result.status = PolicyResolutionStatus::Disabled;
    return result;
  }
  if (policy.roots.empty()) {
    result.status = PolicyResolutionStatus::NoAcceptedRoots;
    return result;
  }
  if (std::cmp_greater(policy.roots.size(), maximumFilesystemRoots)) {
    result.status = PolicyResolutionStatus::Invalid;
    return result;
  }

  result.rootHealth.reserve(static_cast<qsizetype>(policy.roots.size()));
  for (qsizetype index = 0;
       std::cmp_less(index, static_cast<qsizetype>(policy.roots.size()));
       ++index) {
    result.rootHealth.append(FilesystemIndexRootBuildHealth{
        .configuredRootIndex = index,
        .status = FilesystemIndexRootBuildStatus::InvalidRoot,
    });
  }

  std::map<QString, std::size_t> identityPositions;
  for (qsizetype configuredRootIndex = 0; std::cmp_less(
           configuredRootIndex, static_cast<qsizetype>(policy.roots.size()));
       ++configuredRootIndex) {
    const auto &configuredRoot =
        policy.roots.at(static_cast<std::size_t>(configuredRootIndex));
    auto &health = result.rootHealth[configuredRootIndex];
    if (cancellation.stop_requested()) {
      result.status = PolicyResolutionStatus::Invalid;
      return result;
    }
    const auto exclusions =
        canonicalExclusions(configuredRoot.excludedRelativePathPrefixes);
    if (!exclusions) {
      health.status = FilesystemIndexRootBuildStatus::InvalidRoot;
      result.status = PolicyResolutionStatus::Invalid;
      return result;
    }
    const auto &path = configuredRoot.path;
    if (!path.is_absolute() || path.native().empty() ||
        path.native().find('\0') != std::string::npos) {
      ++result.skipped.invalidRoots;
      continue;
    }

    const auto descriptor =
        openSymlinkFree(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (descriptor < 0) {
      if (errno == ENOSYS) {
        health.status =
            FilesystemIndexRootBuildStatus::FilesystemCapabilityUnavailable;
        result.status = PolicyResolutionStatus::CapabilityUnavailable;
        return result;
      }
      ++result.skipped.invalidRoots;
      continue;
    }
    UniqueFd rootDescriptor(descriptor);
    const auto location = filesystemDescriptorPath(descriptor);
    if (!location || SecretPaths::Snapshot{}.excludes(*location)) {
      ++result.skipped.invalidRoots;
      continue;
    }

    struct statx attributes{};
    if (!readStatx(rootDescriptor.get(), attributes)) {
      if (errno == ENOSYS) {
        health.status =
            FilesystemIndexRootBuildStatus::FilesystemCapabilityUnavailable;
        result.status = PolicyResolutionStatus::CapabilityUnavailable;
        return result;
      }
      ++result.skipped.invalidRoots;
      continue;
    }
    if ((attributes.stx_mode & S_IFMT) != S_IFDIR) {
      ++result.skipped.invalidRoots;
      continue;
    }

    struct statfs filesystem{};
    if (::fstatfs(rootDescriptor.get(), &filesystem) != 0) {
      ++result.skipped.invalidRoots;
      continue;
    }
    if (!policy.allowRemoteFilesystems &&
        unsupportedFilesystem(filesystem.f_type)) {
      ++result.skipped.unsupportedFilesystemRoots;
      health.status = FilesystemIndexRootBuildStatus::UnsupportedFilesystem;
      continue;
    }

    auto identity = rootIdentity(attributes);
    const auto existing = identityPositions.find(identity);
    if (existing != identityPositions.end()) {
      ++result.skipped.duplicateRoots;
      health.status = FilesystemIndexRootBuildStatus::DuplicateRoot;
      auto &retained = result.roots.at(existing->second);
      auto merged = mergeExclusions(retained.exclusions, *exclusions);
      if (!merged) {
        result.status = PolicyResolutionStatus::Invalid;
        return result;
      }
      retained.exclusions = std::move(*merged);
      continue;
    }
    identityPositions.emplace(identity, result.roots.size());
    result.roots.push_back(ResolvedRoot{
        .descriptor = std::move(rootDescriptor),
        .identity = std::move(identity),
        .exclusions = *exclusions,
        .configuredRootIndex = configuredRootIndex,
        .mountId = attributes.stx_mnt_id,
        .deviceMajor = attributes.stx_dev_major,
        .deviceMinor = attributes.stx_dev_minor,
        .inode = attributes.stx_ino,
    });
    health.status = FilesystemIndexRootBuildStatus::Ready;
  }

  if (result.roots.empty()) {
    result.status = PolicyResolutionStatus::NoAcceptedRoots;
    return result;
  }
  std::sort(result.roots.begin(), result.roots.end(),
            [](const ResolvedRoot &left, const ResolvedRoot &right) {
              return QString::compare(left.identity, right.identity,
                                      Qt::CaseSensitive) < 0;
            });
  result.digest = policyDigest(policy, result.roots);
  result.status = PolicyResolutionStatus::Ready;
  return result;
}

[[nodiscard]] bool executeSql(sqlite3 *database, const char *sql) {
  return sqlite3_exec(database, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

[[nodiscard]] bool integrityCheck(sqlite3 *database) {
  SqliteStatement statement;
  if (!statement.prepare(database, "PRAGMA integrity_check"))
    return false;
  if (sqlite3_step(statement.get()) != SQLITE_ROW)
    return false;
  const auto *value = sqlite3_column_text(statement.get(), 0);
  if (!value || std::string_view(reinterpret_cast<const char *>(value)) !=
                    std::string_view("ok")) {
    return false;
  }
  return sqlite3_step(statement.get()) == SQLITE_DONE;
}

[[nodiscard]] bool searchIndexIntegrityCheck(sqlite3 *database) {
  // FTS5's integrity-check command validates the virtual table's internal
  // term/doclist structure. It is intentionally run only on the writable
  // temporary generation; SQLite rejects this control command on a read-only
  // connection even though it does not add user content.
  return executeSql(database, "INSERT INTO entry_search(entry_search, rank) "
                              "VALUES('integrity-check', 1)");
}

[[nodiscard]] std::optional<QString> readMeta(sqlite3 *database,
                                              const char *key) {
  SqliteStatement statement;
  if (!statement.prepare(
          database,
          "SELECT value FROM meta WHERE key = ?1 AND typeof(value) = 'text'")) {
    return std::nullopt;
  }
  if (sqlite3_bind_text(statement.get(), 1, key, -1, SQLITE_STATIC) !=
      SQLITE_OK) {
    return std::nullopt;
  }
  if (sqlite3_step(statement.get()) != SQLITE_ROW)
    return std::nullopt;
  const auto *value = sqlite3_column_text(statement.get(), 0);
  const auto size = sqlite3_column_bytes(statement.get(), 0);
  if (!value || size < 0)
    return std::nullopt;
  auto result = QString::fromUtf8(reinterpret_cast<const char *>(value),
                                  static_cast<qsizetype>(size));
  if (sqlite3_step(statement.get()) != SQLITE_DONE)
    return std::nullopt;
  return result;
}

[[nodiscard]] std::optional<quint64> parseGeneration(QStringView value) {
  const auto bytes = value.toLatin1();
  quint64 generation = 0;
  const auto parse = std::from_chars(
      bytes.constData(), bytes.constData() + bytes.size(), generation, 10);
  if (parse.ec != std::errc{} ||
      parse.ptr != bytes.constData() + bytes.size() || generation == 0) {
    return std::nullopt;
  }
  return generation;
}

[[nodiscard]] ExistingIndex inspectExisting(const DatabaseLocation &location,
                                            const bool verifyIntegrity) {
  struct stat attributes{};
  if (::fstatat(location.directory.get(), location.filename.c_str(),
                &attributes, AT_SYMLINK_NOFOLLOW) != 0) {
    return {
        .status = errno == ENOENT ? ExistingIndexStatus::Missing
                                  : ExistingIndexStatus::Invalid,
        .generation = 0,
        .policyDigest = {},
    };
  }
  if (!hasPrivateFileMode(attributes))
    return {.status = ExistingIndexStatus::Invalid,
            .generation = 0,
            .policyDigest = {}};

  SqliteDatabase database;
  if (!database.open(location.descriptorPath,
                     SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX) ||
      !registerNormalizedNameCollation(database.get()) ||
      !executeSql(database.get(), "PRAGMA query_only = ON") ||
      (verifyIntegrity && !integrityCheck(database.get()))) {
    return {.status = ExistingIndexStatus::Invalid,
            .generation = 0,
            .policyDigest = {}};
  }

  const auto schema = readMeta(database.get(), "schema");
  const auto generationText = readMeta(database.get(), "generation");
  const auto digest = readMeta(database.get(), "policy_digest");
  if (!schema || *schema != QString::fromLatin1(schemaIdentity) ||
      !generationText || !digest || digest->size() != 64) {
    return {.status = ExistingIndexStatus::Invalid,
            .generation = 0,
            .policyDigest = {}};
  }
  const auto generation = parseGeneration(*generationText);
  if (!generation)
    return {.status = ExistingIndexStatus::Invalid,
            .generation = 0,
            .policyDigest = {}};
  return {
      .status = ExistingIndexStatus::Valid,
      .generation = *generation,
      .policyDigest = *digest,
  };
}

[[nodiscard]] std::optional<std::string>
createTemporaryDatabase(const DatabaseLocation &location) {
  for (auto attempt = 0; attempt < 128; ++attempt) {
    const auto suffix = QRandomGenerator::system()->generate64();
    auto filename = location.filename + ".new." + std::to_string(suffix);
    const auto descriptor =
        ::openat(location.directory.get(), filename.c_str(),
                 O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (descriptor >= 0) {
      UniqueFd temporary(descriptor);
      if (::fchmod(temporary.get(), 0600) != 0) {
        ::unlinkat(location.directory.get(), filename.c_str(), 0);
        return std::nullopt;
      }
      return filename;
    }
    if (errno != EEXIST)
      return std::nullopt;
  }
  return std::nullopt;
}

[[nodiscard]] std::string descriptorPath(const DatabaseLocation &location,
                                         const std::string &filename) {
  return "/proc/self/fd/" + std::to_string(location.directory.get()) + "/" +
         filename;
}

[[nodiscard]] bool validUnicodeText(const QString &text) {
  for (qsizetype index = 0; index < text.size(); ++index) {
    const auto codeUnit = text.at(index);
    if (codeUnit.isHighSurrogate()) {
      if (index + 1 >= text.size() || !text.at(index + 1).isLowSurrogate())
        return false;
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
  return !text.contains(QChar::Null);
}

[[nodiscard]] std::optional<QString> decodeName(const std::string &name) {
  if (name.empty() ||
      std::cmp_greater(name.size(), maximumFilesystemNameBytes)) {
    return std::nullopt;
  }
  QStringDecoder decoder(QStringDecoder::Utf8);
  QString decoded = decoder.decode(
      QByteArrayView(name.data(), static_cast<qsizetype>(name.size())));
  if (decoder.hasError() || decoded.isEmpty() || !validUnicodeText(decoded))
    return std::nullopt;
  return decoded;
}

[[nodiscard]] bool rawNameLess(const std::string &left,
                               const std::string &right) {
  return std::lexicographical_compare(
      left.begin(), left.end(), right.begin(), right.end(),
      [](const char leftByte, const char rightByte) {
        return static_cast<unsigned char>(leftByte) <
               static_cast<unsigned char>(rightByte);
      });
}

[[nodiscard]] std::optional<qint64>
modificationTimeNanoseconds(const struct statx_timestamp &timestamp) {
  qint64 seconds = timestamp.tv_sec;
  qint64 base = 0;
  qint64 value = 0;
  if (timestamp.tv_nsec >= 1'000'000'000 ||
      __builtin_mul_overflow(seconds, qint64{1'000'000'000}, &base) ||
      __builtin_add_overflow(base, static_cast<qint64>(timestamp.tv_nsec),
                             &value)) {
    return std::nullopt;
  }
  return value;
}

[[nodiscard]] bool bindText(sqlite3_stmt *statement, const int parameter,
                            const QString &value) {
  const auto bytes = value.toUtf8();
  if (bytes.size() > std::numeric_limits<int>::max())
    return false;
  return sqlite3_bind_text(statement, parameter, bytes.constData(),
                           static_cast<int>(bytes.size()),
                           SQLITE_TRANSIENT) == SQLITE_OK;
}

[[nodiscard]] const DocumentTypeDescriptor *
extractionTypeForBasename(const QStringView basename) {
  const auto &types = documentExtractionTypesV1();
  const auto found =
      std::ranges::find_if(types, [&](const DocumentTypeDescriptor &type) {
        return basename.endsWith(type.extension, Qt::CaseInsensitive);
      });
  return found == types.cend() ? nullptr : &*found;
}

[[nodiscard]] bool
extractionFamilyEnabled(const DocumentSourceFamily family,
                        const DocumentExtractionPolicy &policy) {
  switch (family) {
  case DocumentSourceFamily::TextAndMarkup:
    return policy.includeTextAndMarkupContents;
  case DocumentSourceFamily::SourceCode:
    return policy.includeSourceCodeContents;
  case DocumentSourceFamily::Pdf:
  case DocumentSourceFamily::OpenDocument:
  case DocumentSourceFamily::OpenXml:
    return policy.includeDocumentContents || policy.includeDocumentMetadata;
  case DocumentSourceFamily::Unknown:
    return false;
  }
  return false;
}

struct EntryExtraction final {
  DocumentExtractionResult document;
  MediaMetadataExtractionResult media;
  UserExtendedAttributeExtractionResult extendedAttributes;

  [[nodiscard]] bool hasContent() const { return !document.text.isEmpty(); }
  [[nodiscard]] bool hasMetadata() const {
    return !document.metadata.title.isEmpty() ||
           !document.metadata.author.isEmpty() ||
           !document.metadata.subject.isEmpty() ||
           !document.metadata.keywords.isEmpty() ||
           !media.descriptiveText.isEmpty() || !media.locationText.isEmpty() ||
           !extendedAttributes.text.isEmpty();
  }
};

[[nodiscard]] quint64
unexpectedRootFailureCount(const FilesystemIndexSkippedCounts &skipped) {
  return skipped.invalidNames + skipped.invalidAttributes +
         skipped.overDepthLimit + skipped.overPathLimit +
         skipped.accessFailures + skipped.entryLimit +
         skipped.extractionChangedFiles + skipped.extractionResourceLimits +
         skipped.extractionFailures + skipped.extractionTimeBudgetExceeded +
         skipped.mediaTimeBudgetExceeded + skipped.mediaResourceLimits +
         skipped.mediaFailures + skipped.xattrUnsupportedFilesystems +
         skipped.xattrAccessFailures + skipped.xattrResourceLimits +
         skipped.xattrTimeBudgetExceeded + skipped.xattrFailures;
}

class Crawler final {
public:
  Crawler(sqlite3 *database, const FilesystemIndexPolicy &policy,
          FilesystemIndexBuildReport &report,
          const std::stop_token cancellation,
          const FilesystemIndexLimits limits)
      : database_(database), privatePaths_{policy.cacheDirectory},
        policy_(policy), report_(report), cancellation_(cancellation),
        limits_{std::min(limits.directoryChildren,
                         maximumFilesystemDirectoryChildren),
                std::min(limits.entries, maximumFilesystemIndexEntries)} {}

  [[nodiscard]] FilesystemIndexError
  run(const std::vector<ResolvedRoot> &roots) {
    if (!rootInsert_.prepare(database_,
                             "INSERT INTO roots(identity) VALUES(?1)") ||
        !entryInsert_.prepare(
            database_,
            "INSERT INTO entries(root_identity, relative_parent, basename, "
            "normalized_parent, normalized_basename, kind, size_bytes, "
            "mtime_ns, source_family, extracted_text, "
            "normalized_extracted_text, document_title, "
            "normalized_document_title, document_author, "
            "normalized_document_author, document_subject, "
            "normalized_document_subject, document_keywords, "
            "normalized_document_keywords, media_metadata, "
            "normalized_media_metadata, embedded_location, "
            "normalized_embedded_location, user_extended_attributes, "
            "normalized_user_extended_attributes) VALUES(?1, ?2, ?3, ?4, "
            "?5, ?6, "
            "?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16, ?17, ?18, "
            "?19, ?20, ?21, ?22, ?23, ?24, ?25)") ||
        !searchInsert_.prepare(
            database_,
            "INSERT INTO entry_search(rowid, normalized_basename, "
            "normalized_parent, kind_token, normalized_extracted_text, "
            "normalized_document_title, normalized_document_author, "
            "normalized_document_subject, normalized_document_keywords, "
            "normalized_media_metadata, normalized_embedded_location, "
            "normalized_user_extended_attributes) VALUES(?1, ?2, ?3, ?4, "
            "?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12)")) {
      return FilesystemIndexError::DatabaseFailure;
    }

    for (const auto &root : roots) {
      if (cancellation_.stop_requested())
        return FilesystemIndexError::Cancelled;
      if (!insertRoot(root.identity))
        return FilesystemIndexError::DatabaseFailure;

      if (root.configuredRootIndex < 0 ||
          root.configuredRootIndex >= report_.rootHealth.size())
        return FilesystemIndexError::InvalidPolicy;
      currentRootHealth_ = &report_.rootHealth[root.configuredRootIndex];
      const auto unexpectedFailuresBefore =
          unexpectedRootFailureCount(report_.skipped);

      std::set<std::tuple<quint32, quint32, quint64, quint64>> traversed;
      std::set<std::tuple<quint32, quint32, quint64, quint64>> active;
      const auto rootDirectoryIdentity = std::tuple{
          root.deviceMajor, root.deviceMinor, root.inode, root.mountId};
      traversed.insert(rootDirectoryIdentity);
      active.insert(rootDirectoryIdentity);
      const auto result =
          walk(root.descriptor.get(), root, QString{}, 0, traversed, active);
      if (result == FilesystemIndexError::ResourceLimitReached) {
        ++report_.skipped.entryLimit;
        currentRootHealth_->status =
            FilesystemIndexRootBuildStatus::ResourceLimitReached;
      } else if (result ==
                 FilesystemIndexError::FilesystemCapabilityUnavailable) {
        currentRootHealth_->status =
            FilesystemIndexRootBuildStatus::FilesystemCapabilityUnavailable;
      } else if (result == FilesystemIndexError::None &&
                 unexpectedRootFailureCount(report_.skipped) !=
                     unexpectedFailuresBefore) {
        currentRootHealth_->status = FilesystemIndexRootBuildStatus::Partial;
      }
      currentRootHealth_ = nullptr;
      if (result != FilesystemIndexError::None &&
          result != FilesystemIndexError::ResourceLimitReached)
        return result;
    }
    return FilesystemIndexError::None;
  }

private:
  [[nodiscard]] bool insertRoot(const QString &identity) {
    sqlite3_reset(rootInsert_.get());
    sqlite3_clear_bindings(rootInsert_.get());
    return bindText(rootInsert_.get(), 1, identity) &&
           sqlite3_step(rootInsert_.get()) == SQLITE_DONE;
  }

  [[nodiscard]] bool insertEntry(const ResolvedRoot &root,
                                 const QString &parent, const QString &name,
                                 const FilesystemEntryKind kind,
                                 const qint64 sizeBytes,
                                 const qint64 modificationTime,
                                 const EntryExtraction &extraction = {}) {
    sqlite3_reset(entryInsert_.get());
    sqlite3_clear_bindings(entryInsert_.get());
    const auto normalizedParent =
        parent.normalized(QString::NormalizationForm_KC).toCaseFolded();
    const auto normalizedName =
        name.normalized(QString::NormalizationForm_KC).toCaseFolded();
    const auto normalizedExtractedText =
        extraction.document.text.normalized(QString::NormalizationForm_KC)
            .toCaseFolded();
    const auto normalizedTitle = extraction.document.metadata.title
                                     .normalized(QString::NormalizationForm_KC)
                                     .toCaseFolded();
    const auto normalizedAuthor = extraction.document.metadata.author
                                      .normalized(QString::NormalizationForm_KC)
                                      .toCaseFolded();
    const auto normalizedSubject =
        extraction.document.metadata.subject
            .normalized(QString::NormalizationForm_KC)
            .toCaseFolded();
    const auto normalizedKeywords =
        extraction.document.metadata.keywords
            .normalized(QString::NormalizationForm_KC)
            .toCaseFolded();
    const auto normalizedMedia = extraction.media.descriptiveText
                                     .normalized(QString::NormalizationForm_KC)
                                     .toCaseFolded();
    const auto normalizedLocation =
        extraction.media.locationText.normalized(QString::NormalizationForm_KC)
            .toCaseFolded();
    const auto normalizedExtendedAttributes =
        extraction.extendedAttributes.text
            .normalized(QString::NormalizationForm_KC)
            .toCaseFolded();
    if (!bindText(entryInsert_.get(), 1, root.identity) ||
        !bindText(entryInsert_.get(), 2, parent) ||
        !bindText(entryInsert_.get(), 3, name) ||
        !bindText(entryInsert_.get(), 4, normalizedParent) ||
        !bindText(entryInsert_.get(), 5, normalizedName) ||
        sqlite3_bind_int(entryInsert_.get(), 6, static_cast<int>(kind)) !=
            SQLITE_OK ||
        sqlite3_bind_int64(entryInsert_.get(), 7, sizeBytes) != SQLITE_OK ||
        sqlite3_bind_int64(entryInsert_.get(), 8, modificationTime) !=
            SQLITE_OK ||
        sqlite3_bind_int(entryInsert_.get(), 9,
                         static_cast<int>(extraction.document.family)) !=
            SQLITE_OK ||
        !bindText(entryInsert_.get(), 10, extraction.document.text) ||
        !bindText(entryInsert_.get(), 11, normalizedExtractedText) ||
        !bindText(entryInsert_.get(), 12, extraction.document.metadata.title) ||
        !bindText(entryInsert_.get(), 13, normalizedTitle) ||
        !bindText(entryInsert_.get(), 14,
                  extraction.document.metadata.author) ||
        !bindText(entryInsert_.get(), 15, normalizedAuthor) ||
        !bindText(entryInsert_.get(), 16,
                  extraction.document.metadata.subject) ||
        !bindText(entryInsert_.get(), 17, normalizedSubject) ||
        !bindText(entryInsert_.get(), 18,
                  extraction.document.metadata.keywords) ||
        !bindText(entryInsert_.get(), 19, normalizedKeywords) ||
        !bindText(entryInsert_.get(), 20, extraction.media.descriptiveText) ||
        !bindText(entryInsert_.get(), 21, normalizedMedia) ||
        !bindText(entryInsert_.get(), 22, extraction.media.locationText) ||
        !bindText(entryInsert_.get(), 23, normalizedLocation) ||
        !bindText(entryInsert_.get(), 24, extraction.extendedAttributes.text) ||
        !bindText(entryInsert_.get(), 25, normalizedExtendedAttributes) ||
        sqlite3_step(entryInsert_.get()) != SQLITE_DONE) {
      return false;
    }

    const auto rowId = sqlite3_last_insert_rowid(database_);
    sqlite3_reset(searchInsert_.get());
    sqlite3_clear_bindings(searchInsert_.get());
    return sqlite3_bind_int64(searchInsert_.get(), 1, rowId) == SQLITE_OK &&
           bindText(searchInsert_.get(), 2, normalizedName) &&
           bindText(searchInsert_.get(), 3, normalizedParent) &&
           sqlite3_bind_text(searchInsert_.get(), 4,
                             kind == FilesystemEntryKind::File ? "file"
                                                               : "folder",
                             -1, SQLITE_STATIC) == SQLITE_OK &&
           bindText(searchInsert_.get(), 5, normalizedExtractedText) &&
           bindText(searchInsert_.get(), 6, normalizedTitle) &&
           bindText(searchInsert_.get(), 7, normalizedAuthor) &&
           bindText(searchInsert_.get(), 8, normalizedSubject) &&
           bindText(searchInsert_.get(), 9, normalizedKeywords) &&
           bindText(searchInsert_.get(), 10, normalizedMedia) &&
           bindText(searchInsert_.get(), 11, normalizedLocation) &&
           bindText(searchInsert_.get(), 12, normalizedExtendedAttributes) &&
           sqlite3_step(searchInsert_.get()) == SQLITE_DONE && ([&] {
             if (kind == FilesystemEntryKind::File) {
               report_.indexedContentFiles += extraction.hasContent() ? 1 : 0;
               report_.indexedMetadataFiles += extraction.hasMetadata() ? 1 : 0;
             }
             return true;
           })();
  }

  [[nodiscard]] FilesystemIndexError
  extractEntry(const int directory, const ResolvedRoot &root,
               const std::string &rawName, const QString &relativePath,
               const QString &name, const struct statx &attributes,
               const bool followedSymlink, EntryExtraction &result) {
    const auto hasDocumentSource =
        policy_.extraction.includeTextAndMarkupContents ||
        policy_.extraction.includeSourceCodeContents ||
        policy_.extraction.includeDocumentContents ||
        policy_.extraction.includeDocumentMetadata;
    auto hasMediaSource =
        policy_.mediaMetadata.includeDescriptiveMetadata;
    const auto hasXattrSource = policy_.includeUserExtendedAttributes;
    if (!hasDocumentSource && !hasMediaSource && !hasXattrSource)
      return FilesystemIndexError::None;

    auto documentEligible = false;
    if (hasDocumentSource) {
      const auto *type = extractionTypeForBasename(name);
      if (!type) {
        ++report_.skipped.extractionUnsupportedTypes;
      } else if (!extractionFamilyEnabled(type->family, policy_.extraction)) {
        ++report_.skipped.extractionSourceDisabled;
      } else {
        documentEligible = true;
      }
    }
    if (hasMediaSource &&
        !std::ranges::any_of(mediaMetadataTypesV1(),
                            [&](const MediaMetadataTypeDescriptor &type) {
                              return name.endsWith(type.extension,
                                                   Qt::CaseInsensitive);
                            })) {
      ++report_.skipped.mediaUnsupportedTypes;
      hasMediaSource = false;
    }
    if (!documentEligible && !hasMediaSource && !hasXattrSource)
      return FilesystemIndexError::None;

    UniqueFd fileDescriptor(
        followedSymlink
            ? openRelativeBeneath(root.descriptor.get(), relativePath.toUtf8(),
                                  O_RDONLY | O_CLOEXEC | O_NONBLOCK,
                                  !policy_.includeNestedMounts)
            : ::openat(directory, rawName.c_str(),
                       O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (!fileDescriptor) {
      report_.skipped.extractionFailures += documentEligible ? 1 : 0;
      report_.skipped.mediaFailures += hasMediaSource ? 1 : 0;
      report_.skipped.xattrFailures += hasXattrSource ? 1 : 0;
      return FilesystemIndexError::None;
    }
    if (policy_.followSymlinks &&
        !filesystemTargetAllowed(root.descriptor.get(), fileDescriptor.get(),
                                 policy_.includeHidden, root.exclusions, privatePaths_)) {
      ++report_.skipped.rejectedSymlinkTargets;
      return FilesystemIndexError::None;
    }
    struct statx opened{};
    if (!readStatx(fileDescriptor.get(), opened)) {
      if (errno == ENOSYS)
        return FilesystemIndexError::FilesystemCapabilityUnavailable;
      report_.skipped.extractionFailures += documentEligible ? 1 : 0;
      report_.skipped.mediaFailures += hasMediaSource ? 1 : 0;
      report_.skipped.xattrFailures += hasXattrSource ? 1 : 0;
      return FilesystemIndexError::None;
    }
    if ((opened.stx_mode & S_IFMT) != S_IFREG ||
        opened.stx_dev_major != attributes.stx_dev_major ||
        opened.stx_dev_minor != attributes.stx_dev_minor ||
        opened.stx_ino != attributes.stx_ino ||
        opened.stx_mnt_id != attributes.stx_mnt_id ||
        opened.stx_size != attributes.stx_size ||
        opened.stx_mtime.tv_sec != attributes.stx_mtime.tv_sec ||
        opened.stx_mtime.tv_nsec != attributes.stx_mtime.tv_nsec) {
      report_.skipped.extractionChangedFiles += documentEligible ? 1 : 0;
      report_.skipped.mediaFailures += hasMediaSource ? 1 : 0;
      report_.skipped.xattrFailures += hasXattrSource ? 1 : 0;
      return FilesystemIndexError::None;
    }

    const auto deadline =
        ExtractionDeadline::after(filesystemExtractionTimeBudget);
    if (documentEligible) {
      result.document = extractDocumentIsolated(
          fileDescriptor.get(), name, attributes.stx_size, policy_.extraction,
          cancellation_, deadline);
      if (result.document.status == DocumentExtractionStatus::Cancelled)
        return FilesystemIndexError::Cancelled;
      if (result.document.status ==
          DocumentExtractionStatus::TimeBudgetExceeded) {
        ++report_.skipped.extractionTimeBudgetExceeded;
      } else if (result.document.status ==
                 DocumentExtractionStatus::CompleteWithTruncation) {
        ++report_.skipped.extractionResourceLimits;
      } else if (result.document.status == DocumentExtractionStatus::Skipped) {
        switch (result.document.skipped) {
        case DocumentExtractionSkipped::UnsupportedType:
          ++report_.skipped.extractionUnsupportedTypes;
          break;
        case DocumentExtractionSkipped::SourceDisabled:
          ++report_.skipped.extractionSourceDisabled;
          break;
        case DocumentExtractionSkipped::SizeLimitExceeded:
          ++report_.skipped.extractionSizeLimitExceeded;
          break;
        case DocumentExtractionSkipped::EncryptedDocument:
          ++report_.skipped.extractionEncryptedDocuments;
          break;
        case DocumentExtractionSkipped::None:
        case DocumentExtractionSkipped::NoEnabledSources:
          ++report_.skipped.extractionFailures;
          break;
        }
      } else if (result.document.status == DocumentExtractionStatus::Failed) {
        if (result.document.error == DocumentExtractionError::FileChanged ||
            result.document.error == DocumentExtractionError::SizeMismatch) {
          ++report_.skipped.extractionChangedFiles;
        } else if (result.document.error ==
                   DocumentExtractionError::ResourceLimitExceeded) {
          ++report_.skipped.extractionResourceLimits;
        } else {
          ++report_.skipped.extractionFailures;
        }
      }
    }

    if (hasMediaSource) {
      auto mediaPolicy = policy_.mediaMetadata;
      mediaPolicy.maximumInputSize = policy_.extraction.maximumInputSize;
      result.media = extractMediaMetadataIsolated(
          fileDescriptor.get(), name, attributes.stx_size, mediaPolicy,
          cancellation_, deadline);
      if (result.media.status == MediaMetadataExtractionStatus::Cancelled)
        return FilesystemIndexError::Cancelled;
      if (result.media.status ==
          MediaMetadataExtractionStatus::TimeBudgetExceeded) {
        ++report_.skipped.mediaTimeBudgetExceeded;
      } else if (result.media.status ==
                 MediaMetadataExtractionStatus::CompleteWithTruncation) {
        ++report_.skipped.mediaResourceLimits;
      } else if (result.media.status ==
                 MediaMetadataExtractionStatus::Skipped) {
        if (result.media.skipped ==
            MediaMetadataExtractionSkipped::UnsupportedType)
          ++report_.skipped.mediaUnsupportedTypes;
        else if (result.media.skipped ==
                 MediaMetadataExtractionSkipped::SizeLimitExceeded)
          ++report_.skipped.mediaSizeLimitExceeded;
        else
          ++report_.skipped.mediaFailures;
      } else if (result.media.status == MediaMetadataExtractionStatus::Failed) {
        if (result.media.error ==
            MediaMetadataExtractionError::ResourceLimitExceeded)
          ++report_.skipped.mediaResourceLimits;
        else
          ++report_.skipped.mediaFailures;
      }
    }

    if (hasXattrSource) {
      result.extendedAttributes =
          extractUserExtendedAttributesIsolated(
              fileDescriptor.get(), true, cancellation_, deadline);
      switch (result.extendedAttributes.status) {
      case UserExtendedAttributeExtractionStatus::Cancelled:
        return FilesystemIndexError::Cancelled;
      case UserExtendedAttributeExtractionStatus::TimeBudgetExceeded:
        ++report_.skipped.xattrTimeBudgetExceeded;
        break;
      case UserExtendedAttributeExtractionStatus::Unsupported:
        ++report_.skipped.xattrUnsupportedFilesystems;
        break;
      case UserExtendedAttributeExtractionStatus::AccessFailed:
        ++report_.skipped.xattrAccessFailures;
        break;
      case UserExtendedAttributeExtractionStatus::CompleteWithSkips:
        report_.skipped.xattrInvalidTextValues +=
            result.extendedAttributes.invalidTextValues;
        report_.skipped.xattrResourceLimits +=
            result.extendedAttributes.resourceLimitedValues;
        report_.skipped.xattrResourceLimits +=
            result.extendedAttributes.truncated ? 1 : 0;
        break;
      case UserExtendedAttributeExtractionStatus::Failed:
        if (result.extendedAttributes.error ==
            UserExtendedAttributeExtractionError::ResourceLimitExceeded)
          ++report_.skipped.xattrResourceLimits;
        else
          ++report_.skipped.xattrFailures;
        break;
      case UserExtendedAttributeExtractionStatus::Disabled:
        ++report_.skipped.xattrFailures;
        break;
      case UserExtendedAttributeExtractionStatus::Complete:
        break;
      }
    }
    return FilesystemIndexError::None;
  }

  [[nodiscard]] bool atEntryLimit() const {
    return report_.indexedFiles + report_.indexedFolders >= limits_.entries;
  }

  [[nodiscard]] FilesystemIndexError
  walk(const int directory, const ResolvedRoot &root, const QString &parent,
       const quint32 depth,
       std::set<std::tuple<quint32, quint32, quint64, quint64>> &traversed,
       std::set<std::tuple<quint32, quint32, quint64, quint64>> &active) {
    if (cancellation_.stop_requested())
      return FilesystemIndexError::Cancelled;

    // Keep every accepted root in the database and mark unreached roots
    // explicitly, without reading any more directories after the global cap.
    if (atEntryLimit())
      return FilesystemIndexError::ResourceLimitReached;

    const auto location = filesystemDescriptorPath(directory);
    if (!location || privatePaths_.excludes(*location)) {
      ++report_.skipped.excludedEntries;
      return FilesystemIndexError::None;
    }
    const QDir physical(*location);
    const auto duplicate = ::dup(directory);
    if (duplicate < 0) {
      ++report_.skipped.accessFailures;
      return FilesystemIndexError::None;
    }
    std::unique_ptr<DIR, DirectoryCloser> stream(::fdopendir(duplicate));
    if (!stream) {
      ::close(duplicate);
      ++report_.skipped.accessFailures;
      return FilesystemIndexError::None;
    }

    std::vector<std::string> names;
    std::size_t nameBytes = 0;
    errno = 0;
    while (const auto *entry = ::readdir(stream.get())) {
      if (cancellation_.stop_requested())
        return FilesystemIndexError::Cancelled;
      const std::string_view name(entry->d_name);
      if (name == "." || name == "..")
        continue;
      if (names.size() == limits_.directoryChildren ||
          nameBytes > maximumDirectoryNameBytes - name.size()) {
        // Drop the entire unsorted list, not an arbitrary prefix of it.
        ++report_.skipped.entryLimit;
        return FilesystemIndexError::None;
      }
      nameBytes += name.size();
      names.emplace_back(name);
    }
    if (errno != 0)
      ++report_.skipped.accessFailures;

    std::sort(names.begin(), names.end(), rawNameLess);
    for (const auto &rawName : names) {
      if (cancellation_.stop_requested())
        return FilesystemIndexError::Cancelled;
      if (atEntryLimit())
        return FilesystemIndexError::ResourceLimitReached;
      if (!policy_.includeHidden && !rawName.empty() &&
          rawName.front() == '.') {
        ++report_.skipped.hiddenEntries;
        continue;
      }

      const auto name = decodeName(rawName);
      if (!name) {
        ++report_.skipped.invalidNames;
        continue;
      }
      const auto relativePath =
          parent.isEmpty() ? *name : parent + QLatin1Char('/') + *name;
      if (privatePaths_.excludes(physical.filePath(*name)) ||
          std::any_of(root.exclusions.cbegin(), root.exclusions.cend(),
                      [&](const QString &prefix) {
                        return exclusionContains(prefix, relativePath);
                      })) {
        ++report_.skipped.excludedEntries;
        continue;
      }

      struct statx attributes{};
      if (!readStatxAt(directory, rawName.c_str(), attributes)) {
        if (errno == ENOSYS)
          return FilesystemIndexError::FilesystemCapabilityUnavailable;
        ++report_.skipped.accessFailures;
        continue;
      }
      auto type = attributes.stx_mode & S_IFMT;
      UniqueFd resolvedDescriptor;
      bool followedSymlink = false;
      if (type == S_IFLNK) {
        if (!policy_.followSymlinks) {
          ++report_.skipped.symbolicLinks;
          continue;
        }
        const auto relativeBytes = relativePath.toUtf8();
        resolvedDescriptor = UniqueFd(openRelativeBeneath(
            root.descriptor.get(), relativeBytes, O_PATH | O_CLOEXEC,
            !policy_.includeNestedMounts));
        if (!resolvedDescriptor) {
          if (errno == ENOSYS)
            return FilesystemIndexError::FilesystemCapabilityUnavailable;
          if (errno == ELOOP)
            ++report_.skipped.loops;
          else
            ++report_.skipped.rejectedSymlinkTargets;
          continue;
        }
        if (!readStatx(resolvedDescriptor.get(), attributes)) {
          if (errno == ENOSYS)
            return FilesystemIndexError::FilesystemCapabilityUnavailable;
          ++report_.skipped.rejectedSymlinkTargets;
          continue;
        }
        followedSymlink = true;
        type = attributes.stx_mode & S_IFMT;
      }
      if (attributes.stx_mnt_id != root.mountId &&
          !policy_.includeNestedMounts) {
        ++report_.skipped.mountBoundaries;
        continue;
      }
      if (type != S_IFREG && type != S_IFDIR) {
        ++report_.skipped.specialEntries;
        continue;
      }
      // A regular child of an aliased directory can also resolve beneath an
      // excluded target path. Apply the target policy before indexing names,
      // even when no content extractor is enabled.
      if (policy_.followSymlinks) {
        if (!resolvedDescriptor) {
          resolvedDescriptor = UniqueFd(::openat(
              directory, rawName.c_str(), O_PATH | O_CLOEXEC | O_NOFOLLOW));
        }
        if (!resolvedDescriptor ||
            !filesystemTargetAllowed(root.descriptor.get(),
                                     resolvedDescriptor.get(),
                                     policy_.includeHidden, root.exclusions, privatePaths_)) {
          ++report_.skipped.rejectedSymlinkTargets;
          continue;
        }
      }
      if (attributes.stx_mnt_id != root.mountId &&
          !policy_.allowRemoteFilesystems) {
        if (!resolvedDescriptor) {
          resolvedDescriptor = UniqueFd(::openat(
              directory, rawName.c_str(), O_PATH | O_CLOEXEC | O_NOFOLLOW));
        }
        struct statfs filesystem{};
        if (!resolvedDescriptor ||
            ::fstatfs(resolvedDescriptor.get(), &filesystem) != 0) {
          ++report_.skipped.accessFailures;
          continue;
        }
        if (unsupportedFilesystem(filesystem.f_type)) {
          ++report_.skipped.unsupportedFilesystemEntries;
          continue;
        }
      }
      if (attributes.stx_size >
          static_cast<quint64>(std::numeric_limits<qint64>::max())) {
        ++report_.skipped.invalidAttributes;
        continue;
      }
      const auto modificationTime =
          modificationTimeNanoseconds(attributes.stx_mtime);
      if (!modificationTime) {
        ++report_.skipped.invalidAttributes;
        continue;
      }
      const auto entryIdentity =
          std::tuple{attributes.stx_dev_major, attributes.stx_dev_minor,
                     attributes.stx_ino, attributes.stx_mnt_id};
      if (type == S_IFDIR && followedSymlink) {
        if (active.contains(entryIdentity)) {
          ++report_.skipped.loops;
          continue;
        }
        if (traversed.contains(entryIdentity)) {
          ++report_.skipped.duplicateDirectoryTargets;
          continue;
        }
      }

      if (type == S_IFREG) {
        EntryExtraction extraction;
        const auto extractionResult =
            extractEntry(directory, root, rawName, relativePath, *name,
                         attributes, followedSymlink, extraction);
        if (extractionResult != FilesystemIndexError::None)
          return extractionResult;
        if (!insertEntry(root, parent, *name, FilesystemEntryKind::File,
                         static_cast<qint64>(attributes.stx_size),
                         *modificationTime, extraction)) {
          return FilesystemIndexError::DatabaseFailure;
        }
        ++report_.indexedFiles;
        if (currentRootHealth_)
          ++currentRootHealth_->indexedFiles;
        continue;
      }

      if (!insertEntry(root, parent, *name, FilesystemEntryKind::Folder,
                       static_cast<qint64>(attributes.stx_size),
                       *modificationTime)) {
        return FilesystemIndexError::DatabaseFailure;
      }
      ++report_.indexedFolders;
      if (currentRootHealth_)
        ++currentRootHealth_->indexedFolders;
      if (atEntryLimit())
        return FilesystemIndexError::ResourceLimitReached;

      if (depth == maximumFilesystemTraversalDepth) {
        ++report_.skipped.overDepthLimit;
        continue;
      }
      const auto &nextParent = relativePath;
      if (nextParent.toUtf8().size() > maximumFilesystemRelativeParentBytes) {
        ++report_.skipped.overPathLimit;
        continue;
      }

      UniqueFd child(
          resolvedDescriptor
              ? ::openat(resolvedDescriptor.get(), ".",
                         O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW)
              : ::openat(directory, rawName.c_str(),
                         O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
      if (!child) {
        ++report_.skipped.accessFailures;
        continue;
      }
      struct statx openedAttributes{};
      if (!readStatx(child.get(), openedAttributes)) {
        if (errno == ENOSYS)
          return FilesystemIndexError::FilesystemCapabilityUnavailable;
        ++report_.skipped.accessFailures;
        continue;
      }
      if ((openedAttributes.stx_mode & S_IFMT) != S_IFDIR ||
          openedAttributes.stx_dev_major != attributes.stx_dev_major ||
          openedAttributes.stx_dev_minor != attributes.stx_dev_minor ||
          openedAttributes.stx_ino != attributes.stx_ino ||
          openedAttributes.stx_mnt_id != attributes.stx_mnt_id) {
        ++report_.skipped.accessFailures;
        continue;
      }

      const auto identity = std::tuple{
          openedAttributes.stx_dev_major, openedAttributes.stx_dev_minor,
          openedAttributes.stx_ino, openedAttributes.stx_mnt_id};
      if (active.contains(identity)) {
        ++report_.skipped.loops;
        continue;
      }
      if (!traversed.insert(identity).second) {
        ++report_.skipped.duplicateDirectoryTargets;
        continue;
      }
      active.insert(identity);
      const auto result =
          walk(child.get(), root, nextParent, depth + 1, traversed, active);
      active.erase(identity);
      if (result != FilesystemIndexError::None)
        return result;
    }
    return FilesystemIndexError::None;
  }

  sqlite3 *database_ = nullptr;
  const FilesystemPrivatePaths privatePaths_;
  const FilesystemIndexPolicy &policy_;
  FilesystemIndexBuildReport &report_;
  std::stop_token cancellation_;
  const FilesystemIndexLimits limits_;
  SqliteStatement rootInsert_;
  SqliteStatement entryInsert_;
  SqliteStatement searchInsert_;
  FilesystemIndexRootBuildHealth *currentRootHealth_ = nullptr;
};

[[nodiscard]] bool insertMeta(sqlite3 *database, const char *key,
                              const QString &value) {
  SqliteStatement statement;
  if (!statement.prepare(database,
                         "INSERT INTO meta(key, value) VALUES(?1, ?2)")) {
    return false;
  }
  return sqlite3_bind_text(statement.get(), 1, key, -1, SQLITE_STATIC) ==
             SQLITE_OK &&
         bindText(statement.get(), 2, value) &&
         sqlite3_step(statement.get()) == SQLITE_DONE;
}

[[nodiscard]] bool createSchema(sqlite3 *database) {
  // normalized_* and the contentless FTS table are generation-local search
  // derivatives. Raw extracted fields exist only when their exact policy
  // source is enabled. Excerpts and user query strings are never persisted.
  return executeSql(database, "PRAGMA journal_mode = MEMORY") &&
         executeSql(database, "PRAGMA synchronous = OFF") &&
         executeSql(database, "PRAGMA temp_store = MEMORY") &&
         executeSql(database, "PRAGMA foreign_keys = ON") &&
         executeSql(database, "BEGIN IMMEDIATE") &&
         executeSql(
             database,
             "CREATE TABLE meta(key TEXT PRIMARY KEY, value TEXT NOT NULL) "
             "WITHOUT ROWID") &&
         executeSql(database,
                    "CREATE TABLE roots(identity TEXT PRIMARY KEY) WITHOUT "
                    "ROWID") &&
         executeSql(database,
                    "CREATE TABLE entries("
                    "entry_id INTEGER PRIMARY KEY,"
                    "root_identity TEXT NOT NULL REFERENCES roots(identity),"
                    "relative_parent TEXT NOT NULL,"
                    "basename TEXT NOT NULL,"
                    "normalized_parent TEXT NOT NULL,"
                    "normalized_basename TEXT NOT NULL,"
                    "kind INTEGER NOT NULL CHECK(kind IN (1, 2)),"
                    "size_bytes INTEGER NOT NULL CHECK(size_bytes >= 0),"
                    "mtime_ns INTEGER NOT NULL,"
                    "source_family INTEGER NOT NULL CHECK(source_family "
                    "BETWEEN 0 AND 5),"
                    "extracted_text TEXT NOT NULL,"
                    "normalized_extracted_text TEXT NOT NULL,"
                    "document_title TEXT NOT NULL,"
                    "normalized_document_title TEXT NOT NULL,"
                    "document_author TEXT NOT NULL,"
                    "normalized_document_author TEXT NOT NULL,"
                    "document_subject TEXT NOT NULL,"
                    "normalized_document_subject TEXT NOT NULL,"
                    "document_keywords TEXT NOT NULL,"
                    "normalized_document_keywords TEXT NOT NULL,"
                    "media_metadata TEXT NOT NULL,"
                    "normalized_media_metadata TEXT NOT NULL,"
                    "embedded_location TEXT NOT NULL,"
                    "normalized_embedded_location TEXT NOT NULL,"
                    "user_extended_attributes TEXT NOT NULL,"
                    "normalized_user_extended_attributes TEXT NOT NULL,"
                    "UNIQUE(root_identity, relative_parent, basename))") &&
         executeSql(
             database,
             "CREATE INDEX entries_by_kind ON entries("
             "kind, normalized_basename COLLATE "
             "searchd_nfkc_casefold_v1, "
             "basename COLLATE BINARY, relative_parent, root_identity)") &&
         executeSql(database,
                    "CREATE VIRTUAL TABLE entry_search USING fts5("
                    "normalized_basename, normalized_parent, kind_token, "
                    "normalized_extracted_text, normalized_document_title, "
                    "normalized_document_author, normalized_document_subject, "
                    "normalized_document_keywords, normalized_media_metadata, "
                    "normalized_embedded_location, "
                    "normalized_user_extended_attributes, content='', "
                    "tokenize='trigram case_sensitive 1')");
}

[[nodiscard]] QString normalizeQueryText(QStringView text) {
  return text.toString()
      .normalized(QString::NormalizationForm_KC)
      .toCaseFolded()
      .trimmed();
}

[[nodiscard]] bool validQueryText(QStringView input,
                                  const QString &normalized) {
  if (input.isEmpty())
    return normalized.isEmpty();
  return input.size() <= maximumFilesystemQueryCodeUnits &&
         !normalized.isEmpty() &&
         normalized.size() <= maximumFilesystemQueryCodeUnits &&
         validUnicodeText(normalized);
}

struct MatchRank final {
  int band = 0;
  qsizetype position = 0;
  qsizetype span = 0;
  FilesystemMatchField field = FilesystemMatchField::Basename;
};

[[nodiscard]] std::optional<MatchRank>
matchRank(const QString &name, const QString &parent, const QString &query) {
  if (name == query)
    return MatchRank{.band = 0,
                     .position = 0,
                     .span = query.size(),
                     .field = FilesystemMatchField::Basename};
  if (name.startsWith(query))
    return MatchRank{.band = 1,
                     .position = 0,
                     .span = query.size(),
                     .field = FilesystemMatchField::Basename};

  auto position = name.indexOf(query);
  while (position >= 0) {
    if (position == 0 || !name.at(position - 1).isLetterOrNumber()) {
      return MatchRank{.band = 2,
                       .position = position,
                       .span = query.size(),
                       .field = FilesystemMatchField::Basename};
    }
    position = name.indexOf(query, position + 1);
  }
  position = name.indexOf(query);
  if (position >= 0)
    return MatchRank{.band = 3,
                     .position = position,
                     .span = query.size(),
                     .field = FilesystemMatchField::Basename};

  const auto fullPath =
      parent.isEmpty() ? name : parent + QLatin1Char('/') + name;
  position = fullPath.indexOf(query);
  if (position >= 0)
    return MatchRank{.band = 4,
                     .position = position,
                     .span = query.size(),
                     .field = FilesystemMatchField::RelativeParent};

  qsizetype queryPosition = 0;
  qsizetype firstPosition = -1;
  qsizetype lastPosition = -1;
  for (qsizetype namePosition = 0;
       namePosition < name.size() && queryPosition < query.size();
       ++namePosition) {
    if (name.at(namePosition) != query.at(queryPosition))
      continue;
    if (firstPosition < 0)
      firstPosition = namePosition;
    lastPosition = namePosition;
    ++queryPosition;
  }
  if (queryPosition == query.size()) {
    return MatchRank{.band = 5,
                     .position = firstPosition,
                     .span = lastPosition - firstPosition + 1,
                     .field = FilesystemMatchField::Basename};
  }
  return std::nullopt;
}

struct RankedFilesystemEntry final {
  FilesystemIndexEntry entry;
  MatchRank rank;
  QString normalizedName;
};

[[nodiscard]] int compareUtf8(QStringView left, QStringView right) {
  return left.toString().toUtf8().compare(right.toString().toUtf8());
}

[[nodiscard]] bool rankedEntryLess(const RankedFilesystemEntry &left,
                                   const RankedFilesystemEntry &right) {
  if (left.rank.band != right.rank.band)
    return left.rank.band < right.rank.band;
  if (left.rank.position != right.rank.position)
    return left.rank.position < right.rank.position;
  if (left.rank.span != right.rank.span)
    return left.rank.span < right.rank.span;
  auto comparison = QString::compare(left.normalizedName, right.normalizedName,
                                     Qt::CaseSensitive);
  if (comparison != 0)
    return comparison < 0;
  if (left.normalizedName.size() != right.normalizedName.size())
    return left.normalizedName.size() < right.normalizedName.size();
  comparison = compareUtf8(left.entry.basename, right.entry.basename);
  if (comparison != 0)
    return comparison < 0;
  comparison =
      compareUtf8(left.entry.relativeParent, right.entry.relativeParent);
  if (comparison != 0)
    return comparison < 0;
  return compareUtf8(left.entry.rootIdentity, right.entry.rootIdentity) < 0;
}

using RankedEntrySet =
    std::multiset<RankedFilesystemEntry, decltype(&rankedEntryLess)>;
using FilesystemEntryKey = std::tuple<QString, QString, QString>;

[[nodiscard]] bool validStoredRootIdentity(QStringView identity) {
  if (identity.size() != 67 || !identity.startsWith(QLatin1String("r1-")))
    return false;
  for (qsizetype index = 3; index < identity.size(); ++index) {
    const auto value = identity.at(index).unicode();
    if (!((value >= '0' && value <= '9') || (value >= 'a' && value <= 'f'))) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool validStoredBasename(QStringView basename) {
  return !basename.isEmpty() && basename != QLatin1String(".") &&
         basename != QLatin1String("..") &&
         !basename.contains(QLatin1Char('/')) &&
         basename.toUtf8().size() <= maximumFilesystemNameBytes;
}

[[nodiscard]] bool validStoredParent(QStringView parent) {
  if (parent.isEmpty())
    return true;
  if (parent.startsWith(QLatin1Char('/')) ||
      parent.endsWith(QLatin1Char('/')) ||
      parent.contains(QLatin1String("//")) ||
      parent.toUtf8().size() > maximumFilesystemRelativeParentBytes) {
    return false;
  }
  const auto components = parent.split(QLatin1Char('/'), Qt::KeepEmptyParts);
  return std::all_of(
      components.cbegin(), components.cend(),
      [](QStringView component) { return validStoredBasename(component); });
}

[[nodiscard]] std::optional<QString> columnText(sqlite3_stmt *statement,
                                                const int column) {
  if (sqlite3_column_type(statement, column) != SQLITE_TEXT)
    return std::nullopt;
  const auto *value = sqlite3_column_text(statement, column);
  const auto size = sqlite3_column_bytes(statement, column);
  if (!value || size < 0)
    return std::nullopt;
  QStringDecoder decoder(QStringDecoder::Utf8);
  QString text = decoder.decode(QByteArrayView(
      reinterpret_cast<const char *>(value), static_cast<qsizetype>(size)));
  if (decoder.hasError() || !validUnicodeText(text))
    return std::nullopt;
  return text;
}

[[nodiscard]] std::optional<QString>
columnExcerptSource(sqlite3_stmt *statement, const int column) {
  if (sqlite3_column_type(statement, column) != SQLITE_TEXT)
    return std::nullopt;
  const auto *value = sqlite3_column_text(statement, column);
  const auto size = sqlite3_column_bytes(statement, column);
  if (!value || size < 0)
    return std::nullopt;
  QStringDecoder decoder(QStringDecoder::Utf8);
  QString text = decoder.decode(QByteArrayView(
      reinterpret_cast<const char *>(value), static_cast<qsizetype>(size)));
  if (decoder.hasError())
    return std::nullopt;
  for (qsizetype index = 0; index < text.size(); ++index) {
    const auto character = text.at(index);
    if (character.isHighSurrogate()) {
      if (index + 1 >= text.size() || !text.at(index + 1).isLowSurrogate())
        return std::nullopt;
      ++index;
    } else if (character.isLowSurrogate()) {
      return std::nullopt;
    }
  }
  return text;
}

[[nodiscard]] std::optional<QString>
asciiPrefixUpperBound(const QString &normalizedQuery) {
  const auto bytes = normalizedQuery.toLatin1();
  if (QString::fromLatin1(bytes) != normalizedQuery || bytes.isEmpty())
    return std::nullopt;
  auto upper = bytes;
  for (qsizetype index = upper.size(); index-- > 0;) {
    const auto value = static_cast<unsigned char>(upper.at(index));
    if (value > 0x7e)
      return std::nullopt;
    upper.resize(index + 1);
    upper[index] = static_cast<char>(value + 1);
    return QString::fromLatin1(upper);
  }
  return std::nullopt;
}

[[nodiscard]] QString ftsPhrase(const QString &normalizedQuery) {
  auto escaped = normalizedQuery;
  escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
  return QLatin1Char('"') + escaped + QLatin1Char('"');
}

[[nodiscard]] QString ftsExpression(const QString &normalizedQuery,
                                    const FilesystemEntryKind kind) {
  return QStringLiteral("{normalized_basename normalized_parent}: ") +
         ftsPhrase(normalizedQuery) + QStringLiteral(" AND kind_token: ") +
         ftsPhrase(kind == FilesystemEntryKind::File
                       ? QStringLiteral("file")
                       : QStringLiteral("folder"));
}

[[nodiscard]] QString extractedFtsExpression(const QString &normalizedQuery) {
  return QStringLiteral(
             "{normalized_extracted_text normalized_document_title "
             "normalized_document_author normalized_document_subject "
             "normalized_document_keywords normalized_media_metadata "
             "normalized_embedded_location "
             "normalized_user_extended_attributes}: ") +
         ftsPhrase(normalizedQuery) +
         QStringLiteral(" AND kind_token: \"file\"");
}

enum class QueryScanResult {
  Complete,
  Cancelled,
  DatabaseFailure,
};

[[nodiscard]] QueryScanResult
scanQueryRows(sqlite3_stmt *statement, const FilesystemEntryKind kind,
              const QString &normalizedQuery, const qsizetype limit,
              const bool prefixOnly, const std::stop_token cancellation,
              RankedEntrySet &ranked, std::set<FilesystemEntryKey> &seen,
              const std::set<QString> &acceptedRootIdentities,
              const quint64 maximumRowsToRank, quint64 &examinedRows,
              qsizetype &matchingRows) {
  while (true) {
    if (cancellation.stop_requested())
      return QueryScanResult::Cancelled;
    const auto step = sqlite3_step(statement);
    if (step == SQLITE_DONE)
      return QueryScanResult::Complete;
    if (step != SQLITE_ROW)
      return QueryScanResult::DatabaseFailure;
    ++examinedRows;
    // LIMIT + 1 lets callers report truncation without admitting the sentinel
    // row into the candidate set.
    if (examinedRows > maximumRowsToRank)
      continue;
    if (sqlite3_column_count(statement) != 6 ||
        sqlite3_column_type(statement, 3) != SQLITE_INTEGER ||
        sqlite3_column_type(statement, 4) != SQLITE_INTEGER ||
        sqlite3_column_type(statement, 5) != SQLITE_INTEGER) {
      return QueryScanResult::DatabaseFailure;
    }

    const auto rootIdentityValue = columnText(statement, 0);
    const auto parent = columnText(statement, 1);
    const auto basename = columnText(statement, 2);
    const auto storedKind = sqlite3_column_int(statement, 3);
    const auto sizeBytes = sqlite3_column_int64(statement, 4);
    const auto modificationTime = sqlite3_column_int64(statement, 5);
    if (!rootIdentityValue || !parent || !basename ||
        !validStoredRootIdentity(*rootIdentityValue) ||
        !acceptedRootIdentities.contains(*rootIdentityValue) ||
        !validStoredParent(*parent) || !validStoredBasename(*basename) ||
        storedKind != static_cast<int>(kind) || sizeBytes < 0) {
      return QueryScanResult::DatabaseFailure;
    }

    const auto normalizedName =
        basename->normalized(QString::NormalizationForm_KC).toCaseFolded();
    const auto normalizedParent =
        parent->normalized(QString::NormalizationForm_KC).toCaseFolded();
    const auto rank =
        matchRank(normalizedName, normalizedParent, normalizedQuery);
    if (!rank || (prefixOnly && rank->band > 1))
      continue;
    if (!seen.emplace(*rootIdentityValue, *parent, *basename).second)
      continue;
    ++matchingRows;

    RankedFilesystemEntry candidate{
        .entry =
            FilesystemIndexEntry{
                .rootIdentity = *rootIdentityValue,
                .relativeParent = *parent,
                .basename = *basename,
                .kind = kind,
                .sizeBytes = sizeBytes,
                .modificationTimeNanoseconds = modificationTime,
                .matchField = rank->field,
                .matchPosition = rank->position,
            },
        .rank = *rank,
        .normalizedName = normalizedName,
    };
    ranked.insert(std::move(candidate));
    if (std::cmp_greater(ranked.size(), limit))
      ranked.erase(std::prev(ranked.end()));
  }
}

[[nodiscard]] std::optional<FilesystemMatchField>
contentFieldForFamily(const DocumentSourceFamily family,
                      const DocumentExtractionPolicy &policy) {
  switch (family) {
  case DocumentSourceFamily::TextAndMarkup:
    return policy.includeTextAndMarkupContents
               ? std::optional(FilesystemMatchField::TextAndMarkupContent)
               : std::nullopt;
  case DocumentSourceFamily::SourceCode:
    return policy.includeSourceCodeContents
               ? std::optional(FilesystemMatchField::SourceCodeContent)
               : std::nullopt;
  case DocumentSourceFamily::Pdf:
  case DocumentSourceFamily::OpenDocument:
  case DocumentSourceFamily::OpenXml:
    return policy.includeDocumentContents
               ? std::optional(FilesystemMatchField::DocumentContent)
               : std::nullopt;
  case DocumentSourceFamily::Unknown:
    return std::nullopt;
  }
  return std::nullopt;
}

[[nodiscard]] QueryScanResult
scanExtractedRows(sqlite3_stmt *statement, const FilesystemIndexPolicy &policy,
                  const QString &normalizedQuery, const qsizetype limit,
                  const std::stop_token cancellation, RankedEntrySet &ranked,
                  std::set<FilesystemEntryKey> &seen,
                  const std::set<QString> &acceptedRootIdentities,
                  quint64 &examinedRows, bool &truncated) {
  while (true) {
    if (cancellation.stop_requested())
      return QueryScanResult::Cancelled;
    const auto step = sqlite3_step(statement);
    if (step == SQLITE_DONE)
      return QueryScanResult::Complete;
    if (step != SQLITE_ROW)
      return QueryScanResult::DatabaseFailure;
    ++examinedRows;
    if (examinedRows > maximumFilesystemExtractedCandidates) {
      truncated = true;
      continue;
    }
    if (sqlite3_column_count(statement) != 16 ||
        sqlite3_column_type(statement, 0) != SQLITE_INTEGER ||
        sqlite3_column_type(statement, 4) != SQLITE_INTEGER ||
        sqlite3_column_type(statement, 5) != SQLITE_INTEGER ||
        sqlite3_column_type(statement, 6) != SQLITE_INTEGER ||
        sqlite3_column_type(statement, 7) != SQLITE_INTEGER) {
      return QueryScanResult::DatabaseFailure;
    }
    for (auto column = 8; column <= 15; ++column) {
      if (sqlite3_column_type(statement, column) != SQLITE_INTEGER)
        return QueryScanResult::DatabaseFailure;
    }

    const auto storageId = sqlite3_column_int64(statement, 0);
    const auto rootIdentityValue = columnText(statement, 1);
    const auto parent = columnText(statement, 2);
    const auto basename = columnText(statement, 3);
    const auto storedKind = sqlite3_column_int(statement, 4);
    const auto sizeBytes = sqlite3_column_int64(statement, 5);
    const auto modificationTime = sqlite3_column_int64(statement, 6);
    const auto family =
        static_cast<DocumentSourceFamily>(sqlite3_column_int(statement, 7));
    if (storageId <= 0 || !rootIdentityValue || !parent || !basename ||
        !validStoredRootIdentity(*rootIdentityValue) ||
        !acceptedRootIdentities.contains(*rootIdentityValue) ||
        !validStoredParent(*parent) || !validStoredBasename(*basename) ||
        storedKind != static_cast<int>(FilesystemEntryKind::File) ||
        sizeBytes < 0) {
      return QueryScanResult::DatabaseFailure;
    }

    FilesystemMatchField field{};
    qint64 position = 0;
    int band = 0;
    if (policy.extraction.includeDocumentMetadata &&
        sqlite3_column_int64(statement, 8) > 0) {
      field = FilesystemMatchField::DocumentTitle;
      position = sqlite3_column_int64(statement, 8) - 1;
      band = 6;
    } else if (policy.extraction.includeDocumentMetadata &&
               sqlite3_column_int64(statement, 9) > 0) {
      field = FilesystemMatchField::DocumentAuthor;
      position = sqlite3_column_int64(statement, 9) - 1;
      band = 7;
    } else if (policy.extraction.includeDocumentMetadata &&
               sqlite3_column_int64(statement, 10) > 0) {
      field = FilesystemMatchField::DocumentSubject;
      position = sqlite3_column_int64(statement, 10) - 1;
      band = 8;
    } else if (policy.extraction.includeDocumentMetadata &&
               sqlite3_column_int64(statement, 11) > 0) {
      field = FilesystemMatchField::DocumentKeywords;
      position = sqlite3_column_int64(statement, 11) - 1;
      band = 9;
    } else if (policy.mediaMetadata.includeDescriptiveMetadata &&
               sqlite3_column_int64(statement, 12) > 0) {
      field = FilesystemMatchField::MediaMetadata;
      position = sqlite3_column_int64(statement, 12) - 1;
      band = 10;
    } else if (policy.mediaMetadata.includeEmbeddedLocation &&
               sqlite3_column_int64(statement, 13) > 0) {
      field = FilesystemMatchField::EmbeddedLocation;
      position = sqlite3_column_int64(statement, 13) - 1;
      band = 11;
    } else if (policy.includeUserExtendedAttributes &&
               sqlite3_column_int64(statement, 14) > 0) {
      field = FilesystemMatchField::UserExtendedAttribute;
      position = sqlite3_column_int64(statement, 14) - 1;
      band = 12;
    } else if (sqlite3_column_int64(statement, 15) > 0) {
      const auto contentField =
          contentFieldForFamily(family, policy.extraction);
      if (!contentField)
        continue;
      field = *contentField;
      position = sqlite3_column_int64(statement, 15) - 1;
      band = 13;
    } else {
      continue;
    }
    if (!seen.emplace(*rootIdentityValue, *parent, *basename).second)
      continue;

    const auto normalizedName =
        basename->normalized(QString::NormalizationForm_KC).toCaseFolded();
    RankedFilesystemEntry candidate{
        .entry =
            FilesystemIndexEntry{
                .rootIdentity = *rootIdentityValue,
                .relativeParent = *parent,
                .basename = *basename,
                .kind = FilesystemEntryKind::File,
                .sizeBytes = sizeBytes,
                .modificationTimeNanoseconds = modificationTime,
                .matchField = field,
                .storageId = storageId,
                .matchPosition = position,
            },
        .rank = MatchRank{.band = band,
                          .position = static_cast<qsizetype>(std::min<qint64>(
                              position, std::numeric_limits<qsizetype>::max())),
                          .span = normalizedQuery.size(),
                          .field = field},
        .normalizedName = normalizedName,
    };
    ranked.insert(std::move(candidate));
    if (std::cmp_greater(ranked.size(), limit))
      ranked.erase(std::prev(ranked.end()));
  }
}

[[nodiscard]] QString sanitizeExcerpt(QString value) {
  value = value.simplified();
  QString sanitized;
  sanitized.reserve(std::min(value.size(), maximumFilesystemExcerptCodeUnits));
  for (qsizetype index = 0; index < value.size(); ++index) {
    const auto character = value.at(index);
    if (character.isHighSurrogate()) {
      if (index + 1 >= value.size() || !value.at(index + 1).isLowSurrogate())
        continue;
      if (sanitized.size() + 2 > maximumFilesystemExcerptCodeUnits)
        break;
      sanitized.append(character);
      sanitized.append(value.at(++index));
      continue;
    }
    if (character.isLowSurrogate() ||
        QChar::category(character.unicode()) == QChar::Other_Control)
      continue;
    if (sanitized.size() == maximumFilesystemExcerptCodeUnits)
      break;
    sanitized.append(character);
  }
  if (sanitized.size() < value.size() && !sanitized.isEmpty()) {
    if (sanitized.size() == maximumFilesystemExcerptCodeUnits)
      sanitized.chop(1);
    sanitized.append(QChar(0x2026));
  }
  return sanitized;
}

[[nodiscard]] bool hydrateExcerpts(sqlite3 *database,
                                   QVector<FilesystemIndexEntry> &entries) {
  SqliteStatement statement;
  if (!statement.prepare(
          database, "SELECT substr(CASE ?2 "
                    "WHEN 3 THEN extracted_text WHEN 4 THEN extracted_text "
                    "WHEN 5 THEN extracted_text WHEN 6 THEN document_title "
                    "WHEN 7 THEN document_author WHEN 8 THEN document_subject "
                    "WHEN 9 THEN document_keywords WHEN 10 THEN media_metadata "
                    "WHEN 11 THEN embedded_location "
                    "WHEN 12 THEN user_extended_attributes ELSE '' END, ?3, "
                    "?4) "
                    "FROM entries WHERE entry_id = ?1")) {
    return false;
  }
  for (auto &entry : entries) {
    if (entry.storageId <= 0 ||
        entry.matchField == FilesystemMatchField::Basename ||
        entry.matchField == FilesystemMatchField::RelativeParent) {
      continue;
    }
    sqlite3_reset(statement.get());
    sqlite3_clear_bindings(statement.get());
    const auto start = std::max<qint64>(1, entry.matchPosition - 120 + 1);
    if (sqlite3_bind_int64(statement.get(), 1, entry.storageId) != SQLITE_OK ||
        sqlite3_bind_int(statement.get(), 2,
                         static_cast<int>(entry.matchField)) != SQLITE_OK ||
        sqlite3_bind_int64(statement.get(), 3, start) != SQLITE_OK ||
        sqlite3_bind_int64(statement.get(), 4,
                           excerptHydrationWindowCodeUnits) != SQLITE_OK ||
        sqlite3_step(statement.get()) != SQLITE_ROW) {
      return false;
    }
    const auto value = columnExcerptSource(statement.get(), 0);
    if (!value || sqlite3_step(statement.get()) != SQLITE_DONE)
      return false;
    entry.excerpt = sanitizeExcerpt(*value);
  }
  return true;
}

[[nodiscard]] bool fsyncTemporary(const DatabaseLocation &location,
                                  const std::string &filename) {
  UniqueFd descriptor(::openat(location.directory.get(), filename.c_str(),
                               O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
  if (!descriptor)
    return false;
  struct stat attributes{};
  return ::fstat(descriptor.get(), &attributes) == 0 &&
         hasPrivateFileMode(attributes) && ::fsync(descriptor.get()) == 0;
}

} // namespace

QString filesystemMatchFieldName(const FilesystemMatchField field) {
  switch (field) {
  case FilesystemMatchField::Basename:
    return QStringLiteral("basename");
  case FilesystemMatchField::RelativeParent:
    return QStringLiteral("relative-parent");
  case FilesystemMatchField::TextAndMarkupContent:
    return QStringLiteral("text-markup-content");
  case FilesystemMatchField::SourceCodeContent:
    return QStringLiteral("source-code-content");
  case FilesystemMatchField::DocumentContent:
    return QStringLiteral("document-content");
  case FilesystemMatchField::DocumentTitle:
    return QStringLiteral("document-title");
  case FilesystemMatchField::DocumentAuthor:
    return QStringLiteral("document-author");
  case FilesystemMatchField::DocumentSubject:
    return QStringLiteral("document-subject");
  case FilesystemMatchField::DocumentKeywords:
    return QStringLiteral("document-keywords");
  case FilesystemMatchField::MediaMetadata:
    return QStringLiteral("media-metadata");
  case FilesystemMatchField::EmbeddedLocation:
    return QStringLiteral("embedded-location");
  case FilesystemMatchField::UserExtendedAttribute:
    return QStringLiteral("user-extended-attribute");
  }
  return {};
}

quint64 FilesystemIndexSkippedCounts::total() const {
  return invalidRoots + duplicateRoots + unsupportedFilesystemRoots +
         hiddenEntries + symbolicLinks + rejectedSymlinkTargets +
         mountBoundaries + unsupportedFilesystemEntries + specialEntries +
         invalidNames + invalidAttributes + excludedEntries + overDepthLimit +
         overPathLimit + accessFailures + loops + duplicateDirectoryTargets +
         entryLimit + extractionSizeLimitExceeded +
         extractionEncryptedDocuments + extractionChangedFiles +
         extractionResourceLimits + extractionFailures +
         extractionTimeBudgetExceeded + mediaSizeLimitExceeded +
         mediaTimeBudgetExceeded + mediaResourceLimits + mediaFailures +
         xattrUnsupportedFilesystems + xattrAccessFailures +
         xattrInvalidTextValues + xattrResourceLimits +
         xattrTimeBudgetExceeded + xattrFailures;
}

FilesystemRootIdentityReport
FilesystemNameIndex::identifyRoot(const std::filesystem::path &root,
                                  const bool allowRemoteFilesystems) {
  const FilesystemIndexPolicy policy{
      .enabled = true,
      .roots = {FilesystemIndexRoot{
          .path = root,
          .excludedRelativePathPrefixes = {},
      }},
      .includeHidden = false,
      .followSymlinks = false,
      .includeNestedMounts = false,
      .allowRemoteFilesystems = allowRemoteFilesystems,
  };
  const auto resolved = resolvePolicy(policy, {});
  if (resolved.status == PolicyResolutionStatus::Ready &&
      resolved.roots.size() == 1) {
    return {
        .status = FilesystemRootIdentityStatus::Ready,
        .rootIdentity = resolved.roots.front().identity,
    };
  }
  if (resolved.status == PolicyResolutionStatus::CapabilityUnavailable) {
    return {
        .status = FilesystemRootIdentityStatus::FilesystemCapabilityUnavailable,
        .rootIdentity = {},
    };
  }
  if (resolved.skipped.unsupportedFilesystemRoots != 0) {
    return {
        .status = FilesystemRootIdentityStatus::UnsupportedFilesystem,
        .rootIdentity = {},
    };
  }
  return {
      .status = FilesystemRootIdentityStatus::InvalidRoot,
      .rootIdentity = {},
  };
}

FilesystemIndexBuildReport
FilesystemNameIndex::rebuild(const std::filesystem::path &activeDatabase,
                             const FilesystemIndexPolicy &policy,
                             const std::stop_token cancellation,
                             const std::function<bool()> &beforePromotion,
                             const FilesystemIndexLimits limits) {
  FilesystemIndexBuildReport report;
  const auto resolved = resolvePolicy(policy, cancellation);
  report.skipped = resolved.skipped;
  report.acceptedRoots = resolved.roots.size();
  report.policyDigest = resolved.digest;
  report.rootHealth = resolved.rootHealth;

  if (cancellation.stop_requested()) {
    report.status = FilesystemIndexBuildStatus::Cancelled;
    report.error = FilesystemIndexError::Cancelled;
    return report;
  }
  if (resolved.status == PolicyResolutionStatus::Disabled) {
    report.status = FilesystemIndexBuildStatus::Disabled;
    return report;
  }
  if (resolved.status == PolicyResolutionStatus::NoAcceptedRoots) {
    report.status = FilesystemIndexBuildStatus::NoAcceptedRoots;
    return report;
  }
  if (resolved.status == PolicyResolutionStatus::CapabilityUnavailable) {
    report.status = FilesystemIndexBuildStatus::Failed;
    report.error = FilesystemIndexError::FilesystemCapabilityUnavailable;
    return report;
  }
  if (resolved.status != PolicyResolutionStatus::Ready) {
    report.status = FilesystemIndexBuildStatus::Failed;
    report.error = FilesystemIndexError::InvalidPolicy;
    return report;
  }

  FilesystemIndexError locationError = FilesystemIndexError::None;
  auto location = prepareDatabaseLocation(activeDatabase, locationError);
  if (!location) {
    report.status = FilesystemIndexBuildStatus::Failed;
    report.error = locationError;
    return report;
  }

  // Private session buses can share one cache. Hold the directory until
  // promotion or cleanup so a second owner cannot collect this build.
  if (::flock(location->directory.get(), LOCK_SH | LOCK_NB) != 0 &&
      errno != ENOSYS && errno != EOPNOTSUPP) {
    report.error = FilesystemIndexError::StorageFailure;
    return report;
  }

  const auto existing = inspectExisting(*location, true);
  report.replacedCorruptIndex = existing.status == ExistingIndexStatus::Invalid;
  if (existing.status == ExistingIndexStatus::Valid &&
      existing.generation == std::numeric_limits<quint64>::max()) {
    report.status = FilesystemIndexBuildStatus::Failed;
    report.error = FilesystemIndexError::GenerationExhausted;
    return report;
  }
  report.generation = existing.status == ExistingIndexStatus::Valid
                          ? existing.generation + 1
                          : 1;

  struct statvfs space{};
  if (::fstatvfs(location->directory.get(), &space) == 0)
    report.availableBefore =
        static_cast<quint64>(space.f_bavail) * space.f_frsize;
  auto temporaryFilename = createTemporaryDatabase(*location);
  if (!temporaryFilename) {
    report.status = FilesystemIndexBuildStatus::Failed;
    report.error = FilesystemIndexError::StorageFailure;
    report.generation = 0;
    return report;
  }
  const auto removeTemporary = [&] {
    struct stat attributes{};
    if (::fstatat(location->directory.get(), temporaryFilename->c_str(),
                  &attributes, AT_SYMLINK_NOFOLLOW) == 0 &&
        S_ISREG(attributes.st_mode) && attributes.st_size > 0)
      report.temporaryBytes = std::max(
          report.temporaryBytes, static_cast<quint64>(attributes.st_size));
    ::unlinkat(location->directory.get(), temporaryFilename->c_str(), 0);
  };

  BuildFileMethods methods{};
  SqliteDatabase database;
  const auto temporaryPath = descriptorPath(*location, *temporaryFilename);
  const bool opened =
      database.open(temporaryPath, SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX);
  if (opened)
    methods.observe(database.get(), report.temporaryBytes);
  if (!opened || !registerNormalizedNameCollation(database.get()) ||
      !createSchema(database.get())) {
    removeTemporary();
    report.status = FilesystemIndexBuildStatus::Failed;
    report.error = FilesystemIndexError::DatabaseFailure;
    report.generation = 0;
    return report;
  }

  FilesystemIndexError crawlResult = FilesystemIndexError::None;
  {
    Crawler crawler(database.get(), policy, report, cancellation, limits);
    crawlResult = crawler.run(resolved.roots);
  }
  if (crawlResult != FilesystemIndexError::None) {
    static_cast<void>(executeSql(database.get(), "ROLLBACK"));
    static_cast<void>(database.close());
    removeTemporary();
    report.status = crawlResult == FilesystemIndexError::Cancelled
                        ? FilesystemIndexBuildStatus::Cancelled
                        : FilesystemIndexBuildStatus::Failed;
    report.error = crawlResult;
    report.generation = 0;
    return report;
  }

  if (!insertMeta(database.get(), "schema",
                  QString::fromLatin1(schemaIdentity)) ||
      !insertMeta(database.get(), "generation",
                  QString::number(report.generation)) ||
      !insertMeta(database.get(), "policy_digest", report.policyDigest) ||
      !searchIndexIntegrityCheck(database.get()) ||
      !executeSql(database.get(), "COMMIT") ||
      !integrityCheck(database.get()) || !database.close() ||
      !fsyncTemporary(*location, *temporaryFilename)) {
    removeTemporary();
    report.status = FilesystemIndexBuildStatus::Failed;
    report.error = FilesystemIndexError::DatabaseFailure;
    report.generation = 0;
    return report;
  }

  if (cancellation.stop_requested()) {
    removeTemporary();
    report.status = FilesystemIndexBuildStatus::Cancelled;
    report.error = FilesystemIndexError::Cancelled;
    report.generation = 0;
    return report;
  }

  // Stale SQLite sidecars must be removed before the atomic replacement. No
  // fallible cleanup is allowed after rename to turn a completed promotion
  // into an apparent failure while callers still advertise the old identity.
  for (const auto suffix : {"-wal", "-shm", "-journal"}) {
    const auto sidecar = location->filename + suffix;
    if (::unlinkat(location->directory.get(), sidecar.c_str(), 0) != 0 &&
        errno != ENOENT) {
      removeTemporary();
      report.status = FilesystemIndexBuildStatus::Failed;
      report.error = FilesystemIndexError::StorageFailure;
      report.generation = 0;
      return report;
    }
  }

  if (beforePromotion && !beforePromotion()) {
    removeTemporary();
    report.status = FilesystemIndexBuildStatus::Cancelled;
    report.error = FilesystemIndexError::Cancelled;
    report.generation = 0;
    return report;
  }

  if (::renameat(location->directory.get(), temporaryFilename->c_str(),
                 location->directory.get(), location->filename.c_str()) != 0) {
    removeTemporary();
    report.status = FilesystemIndexBuildStatus::Failed;
    report.error = FilesystemIndexError::StorageFailure;
    report.generation = 0;
    return report;
  }
  report.promoted = true;
  if (::fsync(location->directory.get()) != 0) {
    report.status = FilesystemIndexBuildStatus::Failed;
    report.error = FilesystemIndexError::StorageFailure;
    return report;
  }

  report.status = report.skipped.total() == 0
                      ? FilesystemIndexBuildStatus::Complete
                      : FilesystemIndexBuildStatus::CompleteWithSkips;
  report.error = FilesystemIndexError::None;
  return report;
}

FilesystemIndexQueryReport
FilesystemNameIndex::query(const std::filesystem::path &activeDatabase,
                           const FilesystemIndexPolicy &policy,
                           const FilesystemEntryKind kind,
                           const QStringView text, const qsizetype limit,
                           const std::stop_token cancellation) {
  FilesystemIndexQueryReport report;
  if (kind != FilesystemEntryKind::File &&
      kind != FilesystemEntryKind::Folder) {
    report.status = FilesystemIndexQueryStatus::Failed;
    report.error = FilesystemIndexError::InvalidPolicy;
    return report;
  }
  if (limit <= 0 || limit > maximumFilesystemQueryResults) {
    report.status = FilesystemIndexQueryStatus::InvalidLimit;
    report.error = FilesystemIndexError::InvalidPolicy;
    return report;
  }
  const auto normalizedQuery = normalizeQueryText(text);
  if (!validQueryText(text, normalizedQuery)) {
    report.status = FilesystemIndexQueryStatus::InvalidQuery;
    report.error = FilesystemIndexError::InvalidPolicy;
    return report;
  }

  const auto resolved = resolvePolicy(policy, cancellation);
  report.policySkipped = resolved.skipped;
  report.policyDigest = resolved.digest;
  if (cancellation.stop_requested()) {
    report.status = FilesystemIndexQueryStatus::Cancelled;
    report.error = FilesystemIndexError::Cancelled;
    return report;
  }
  if (resolved.status == PolicyResolutionStatus::Disabled) {
    report.status = FilesystemIndexQueryStatus::Disabled;
    return report;
  }
  if (resolved.status == PolicyResolutionStatus::NoAcceptedRoots) {
    report.status = FilesystemIndexQueryStatus::NoAcceptedRoots;
    return report;
  }
  if (resolved.status == PolicyResolutionStatus::CapabilityUnavailable) {
    report.status = FilesystemIndexQueryStatus::Failed;
    report.error = FilesystemIndexError::FilesystemCapabilityUnavailable;
    return report;
  }
  if (resolved.status != PolicyResolutionStatus::Ready) {
    report.status = FilesystemIndexQueryStatus::Failed;
    report.error = FilesystemIndexError::InvalidPolicy;
    return report;
  }

  FilesystemIndexError locationError = FilesystemIndexError::None;
  auto location = prepareDatabaseLocation(activeDatabase, locationError);
  if (!location) {
    report.status = FilesystemIndexQueryStatus::Failed;
    report.error = locationError;
    return report;
  }
  const auto existing = inspectExisting(*location, false);
  if (existing.status == ExistingIndexStatus::Missing) {
    report.status = FilesystemIndexQueryStatus::MissingIndex;
    return report;
  }
  if (existing.status != ExistingIndexStatus::Valid) {
    report.status = FilesystemIndexQueryStatus::Failed;
    report.error = FilesystemIndexError::DatabaseFailure;
    return report;
  }
  report.generation = existing.generation;
  if (existing.policyDigest != report.policyDigest) {
    report.status = FilesystemIndexQueryStatus::PolicyMismatch;
    return report;
  }

  SqliteDatabase database;
  if (!database.open(location->descriptorPath,
                     SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX) ||
      !registerNormalizedNameCollation(database.get()) ||
      !executeSql(database.get(), "PRAGMA query_only = ON")) {
    report.status = FilesystemIndexQueryStatus::Failed;
    report.error = FilesystemIndexError::DatabaseFailure;
    return report;
  }
  RankedEntrySet ranked(&rankedEntryLess);
  std::set<FilesystemEntryKey> seen;
  std::set<QString> acceptedRootIdentities;
  for (const auto &root : resolved.roots)
    acceptedRootIdentities.insert(root.identity);
  if (normalizedQuery.isEmpty()) {
    SqliteStatement browseStatement;
    if (!browseStatement.prepare(
            database.get(),
            "SELECT root_identity, relative_parent, basename, kind, "
            "size_bytes, mtime_ns FROM entries WHERE kind = ?1 ORDER BY "
            "normalized_basename COLLATE searchd_nfkc_casefold_v1, basename "
            "COLLATE BINARY, relative_parent, root_identity LIMIT ?2") ||
        sqlite3_bind_int(browseStatement.get(), 1, static_cast<int>(kind)) !=
            SQLITE_OK ||
        sqlite3_bind_int64(browseStatement.get(), 2, limit + 1) != SQLITE_OK) {
      report.status = FilesystemIndexQueryStatus::Failed;
      report.error = FilesystemIndexError::DatabaseFailure;
      return report;
    }
    quint64 examinedRows = 0;
    qsizetype matchingRows = 0;
    const auto scan =
        scanQueryRows(browseStatement.get(), kind, normalizedQuery, limit, true,
                      cancellation, ranked, seen, acceptedRootIdentities,
                      static_cast<quint64>(limit), examinedRows, matchingRows);
    if (scan == QueryScanResult::Cancelled) {
      report.status = FilesystemIndexQueryStatus::Cancelled;
      report.error = FilesystemIndexError::Cancelled;
      return report;
    }
    if (scan == QueryScanResult::DatabaseFailure) {
      report.status = FilesystemIndexQueryStatus::Failed;
      report.error = FilesystemIndexError::DatabaseFailure;
      return report;
    }
    report.browseResultsTruncated = examinedRows > static_cast<quint64>(limit);
    report.entries.reserve(static_cast<qsizetype>(ranked.size()));
    for (const auto &candidate : ranked)
      report.entries.append(candidate.entry);
    report.status = FilesystemIndexQueryStatus::Ready;
    report.error = FilesystemIndexError::None;
    return report;
  }
  const auto upperBound = asciiPrefixUpperBound(normalizedQuery);
  if (!upperBound) {
    // The optimized prefix range deliberately uses a conservative upper-bound
    // encoding. Always preserve exact Unicode hits when no safe range can be
    // formed, including one- and two-scalar queries that FTS5 cannot tokenize.
    SqliteStatement exactStatement;
    if (!exactStatement.prepare(
            database.get(),
            "SELECT root_identity, relative_parent, basename, kind, "
            "size_bytes, mtime_ns FROM entries WHERE kind = ?1 AND "
            "normalized_basename COLLATE searchd_nfkc_casefold_v1 = ?2 "
            "ORDER BY normalized_basename COLLATE "
            "searchd_nfkc_casefold_v1, basename COLLATE BINARY, "
            "relative_parent, root_identity LIMIT ?3") ||
        sqlite3_bind_int(exactStatement.get(), 1, static_cast<int>(kind)) !=
            SQLITE_OK ||
        !bindText(exactStatement.get(), 2, normalizedQuery) ||
        sqlite3_bind_int64(exactStatement.get(), 3, limit) != SQLITE_OK) {
      report.status = FilesystemIndexQueryStatus::Failed;
      report.error = FilesystemIndexError::DatabaseFailure;
      return report;
    }
    qsizetype exactMatches = 0;
    quint64 exactRows = 0;
    const auto scan =
        scanQueryRows(exactStatement.get(), kind, normalizedQuery, limit, true,
                      cancellation, ranked, seen, acceptedRootIdentities,
                      static_cast<quint64>(limit), exactRows, exactMatches);
    if (scan == QueryScanResult::Cancelled) {
      report.status = FilesystemIndexQueryStatus::Cancelled;
      report.error = FilesystemIndexError::Cancelled;
      return report;
    }
    if (scan == QueryScanResult::DatabaseFailure) {
      report.status = FilesystemIndexQueryStatus::Failed;
      report.error = FilesystemIndexError::DatabaseFailure;
      return report;
    }
    if (exactMatches >= limit) {
      report.entries.reserve(static_cast<qsizetype>(ranked.size()));
      for (const auto &candidate : ranked)
        report.entries.append(candidate.entry);
      report.status = FilesystemIndexQueryStatus::Ready;
      return report;
    }
  } else {
    SqliteStatement prefixStatement;
    if (!prefixStatement.prepare(
            database.get(),
            "SELECT root_identity, relative_parent, basename, kind, "
            "size_bytes, mtime_ns FROM entries WHERE kind = ?1 AND "
            "normalized_basename COLLATE searchd_nfkc_casefold_v1 >= ?2 AND "
            "normalized_basename COLLATE searchd_nfkc_casefold_v1 < ?3 "
            "ORDER BY normalized_basename COLLATE "
            "searchd_nfkc_casefold_v1, "
            "basename COLLATE BINARY, relative_parent, root_identity "
            "LIMIT ?4") ||
        sqlite3_bind_int(prefixStatement.get(), 1, static_cast<int>(kind)) !=
            SQLITE_OK ||
        !bindText(prefixStatement.get(), 2, normalizedQuery) ||
        !bindText(prefixStatement.get(), 3, *upperBound) ||
        sqlite3_bind_int64(prefixStatement.get(), 4, limit) != SQLITE_OK) {
      report.status = FilesystemIndexQueryStatus::Failed;
      report.error = FilesystemIndexError::DatabaseFailure;
      return report;
    }
    qsizetype prefixMatches = 0;
    quint64 prefixRows = 0;
    const auto scan =
        scanQueryRows(prefixStatement.get(), kind, normalizedQuery, limit, true,
                      cancellation, ranked, seen, acceptedRootIdentities,
                      static_cast<quint64>(limit), prefixRows, prefixMatches);
    if (scan == QueryScanResult::Cancelled) {
      report.status = FilesystemIndexQueryStatus::Cancelled;
      report.error = FilesystemIndexError::Cancelled;
      return report;
    }
    if (scan == QueryScanResult::DatabaseFailure) {
      report.status = FilesystemIndexQueryStatus::Failed;
      report.error = FilesystemIndexError::DatabaseFailure;
      return report;
    }
    if (prefixMatches >= limit) {
      report.entries.reserve(static_cast<qsizetype>(ranked.size()));
      for (const auto &candidate : ranked)
        report.entries.append(candidate.entry);
      report.status = FilesystemIndexQueryStatus::Ready;
      return report;
    }
  }

  if (normalizedQuery.toUcs4().size() >= 3) {
    SqliteStatement substringStatement;
    if (!substringStatement.prepare(
            database.get(),
            "SELECT entries.root_identity, entries.relative_parent, "
            "entries.basename, entries.kind, entries.size_bytes, "
            "entries.mtime_ns FROM entry_search JOIN entries ON "
            "entries.entry_id = entry_search.rowid WHERE entry_search MATCH "
            "?1 AND entries.kind = ?2 ORDER BY entry_search.rowid LIMIT ?3") ||
        !bindText(substringStatement.get(), 1,
                  ftsExpression(normalizedQuery, kind)) ||
        sqlite3_bind_int(substringStatement.get(), 2, static_cast<int>(kind)) !=
            SQLITE_OK ||
        sqlite3_bind_int64(substringStatement.get(), 3,
                           maximumFilesystemSubstringCandidates + 1) !=
            SQLITE_OK) {
      report.status = FilesystemIndexQueryStatus::Failed;
      report.error = FilesystemIndexError::DatabaseFailure;
      return report;
    }
    qsizetype substringMatches = 0;
    const auto scan =
        scanQueryRows(substringStatement.get(), kind, normalizedQuery, limit,
                      false, cancellation, ranked, seen, acceptedRootIdentities,
                      maximumFilesystemSubstringCandidates,
                      report.examinedSubstringCandidates, substringMatches);
    if (scan == QueryScanResult::Cancelled) {
      report.status = FilesystemIndexQueryStatus::Cancelled;
      report.error = FilesystemIndexError::Cancelled;
      return report;
    }
    if (scan == QueryScanResult::DatabaseFailure) {
      report.status = FilesystemIndexQueryStatus::Failed;
      report.error = FilesystemIndexError::DatabaseFailure;
      return report;
    }
    report.substringCandidatesTruncated = report.examinedSubstringCandidates >
                                          maximumFilesystemSubstringCandidates;
    if (report.substringCandidatesTruncated) {
      report.examinedSubstringCandidates = maximumFilesystemSubstringCandidates;
    }
    if (std::cmp_greater_equal(ranked.size(), limit)) {
      report.entries.reserve(static_cast<qsizetype>(ranked.size()));
      for (const auto &candidate : ranked)
        report.entries.append(candidate.entry);
      report.status = FilesystemIndexQueryStatus::Ready;
      return report;
    }
  }

  SqliteStatement fullStatement;
  if (!fullStatement.prepare(
          database.get(),
          "SELECT root_identity, relative_parent, basename, kind, size_bytes, "
          "mtime_ns FROM entries WHERE kind = ?1 ORDER BY "
          "normalized_basename COLLATE searchd_nfkc_casefold_v1, basename "
          "COLLATE BINARY, relative_parent, root_identity LIMIT ?2") ||
      sqlite3_bind_int(fullStatement.get(), 1, static_cast<int>(kind)) !=
          SQLITE_OK ||
      sqlite3_bind_int64(fullStatement.get(), 2,
                         maximumFilesystemSubsequenceScanEntries + 1) !=
          SQLITE_OK) {
    report.status = FilesystemIndexQueryStatus::Failed;
    report.error = FilesystemIndexError::DatabaseFailure;
    return report;
  }
  qsizetype matchingRows = 0;
  const auto scan =
      scanQueryRows(fullStatement.get(), kind, normalizedQuery, limit, false,
                    cancellation, ranked, seen, acceptedRootIdentities,
                    maximumFilesystemSubsequenceScanEntries,
                    report.examinedSubsequenceEntries, matchingRows);
  if (scan == QueryScanResult::Cancelled) {
    report.status = FilesystemIndexQueryStatus::Cancelled;
    report.error = FilesystemIndexError::Cancelled;
    return report;
  }
  if (scan == QueryScanResult::DatabaseFailure) {
    report.status = FilesystemIndexQueryStatus::Failed;
    report.error = FilesystemIndexError::DatabaseFailure;
    return report;
  }
  report.subsequenceScanTruncated = report.examinedSubsequenceEntries >
                                    maximumFilesystemSubsequenceScanEntries;
  if (report.subsequenceScanTruncated) {
    report.examinedSubsequenceEntries = maximumFilesystemSubsequenceScanEntries;
  }

  const auto hasExtractedSource =
      policy.extraction.includeTextAndMarkupContents ||
      policy.extraction.includeSourceCodeContents ||
      policy.extraction.includeDocumentContents ||
      policy.extraction.includeDocumentMetadata ||
      policy.mediaMetadata.includeDescriptiveMetadata ||
      policy.mediaMetadata.includeEmbeddedLocation ||
      policy.includeUserExtendedAttributes;
  if (kind == FilesystemEntryKind::File && hasExtractedSource &&
      normalizedQuery.toUcs4().size() >= 3 &&
      std::cmp_less(ranked.size(), limit)) {
    SqliteStatement extractedStatement;
    if (!extractedStatement.prepare(
            database.get(),
            "SELECT entries.entry_id, entries.root_identity, "
            "entries.relative_parent, entries.basename, entries.kind, "
            "entries.size_bytes, entries.mtime_ns, entries.source_family, "
            "instr(entries.normalized_document_title, ?2), "
            "instr(entries.normalized_document_author, ?2), "
            "instr(entries.normalized_document_subject, ?2), "
            "instr(entries.normalized_document_keywords, ?2), "
            "instr(entries.normalized_media_metadata, ?2), "
            "instr(entries.normalized_embedded_location, ?2), "
            "instr(entries.normalized_user_extended_attributes, ?2), "
            "instr(entries.normalized_extracted_text, ?2) "
            "FROM entry_search JOIN entries ON entries.entry_id = "
            "entry_search.rowid WHERE entry_search MATCH ?1 AND "
            "entries.kind = 1 ORDER BY entry_search.rowid LIMIT ?3") ||
        !bindText(extractedStatement.get(), 1,
                  extractedFtsExpression(normalizedQuery)) ||
        !bindText(extractedStatement.get(), 2, normalizedQuery) ||
        sqlite3_bind_int64(extractedStatement.get(), 3,
                           maximumFilesystemExtractedCandidates + 1) !=
            SQLITE_OK) {
      report.status = FilesystemIndexQueryStatus::Failed;
      report.error = FilesystemIndexError::DatabaseFailure;
      return report;
    }
    const auto scan = scanExtractedRows(extractedStatement.get(), policy,
                                        normalizedQuery, limit, cancellation,
                                        ranked, seen, acceptedRootIdentities,
                                        report.examinedExtractedCandidates,
                                        report.extractedCandidatesTruncated);
    if (scan == QueryScanResult::Cancelled) {
      report.status = FilesystemIndexQueryStatus::Cancelled;
      report.error = FilesystemIndexError::Cancelled;
      return report;
    }
    if (scan == QueryScanResult::DatabaseFailure) {
      report.status = FilesystemIndexQueryStatus::Failed;
      report.error = FilesystemIndexError::DatabaseFailure;
      return report;
    }
    if (report.extractedCandidatesTruncated)
      report.examinedExtractedCandidates = maximumFilesystemExtractedCandidates;
  }

  report.entries.reserve(static_cast<qsizetype>(ranked.size()));
  for (const auto &candidate : ranked)
    report.entries.append(candidate.entry);
  if (policy.showMatchedExcerpts &&
      !hydrateExcerpts(database.get(), report.entries)) {
    report.entries.clear();
    report.status = FilesystemIndexQueryStatus::Failed;
    report.error = FilesystemIndexError::DatabaseFailure;
    return report;
  }
  report.status = FilesystemIndexQueryStatus::Ready;
  report.error = FilesystemIndexError::None;
  return report;
}

} // namespace HyprShelld::Searchd
