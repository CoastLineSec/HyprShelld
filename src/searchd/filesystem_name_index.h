#pragma once

#include "document_extractor.h"
#include "media_metadata_extractor.h"

#include <QString>
#include <QVector>
#include <QtTypes>

#include <cstddef>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <vector>

namespace HyprShelld::Searchd {

inline constexpr qsizetype maximumFilesystemRoots = 64;
inline constexpr qsizetype maximumFilesystemExclusionsPerRoot = 256;
inline constexpr qsizetype maximumFilesystemQueryCodeUnits = 256;
inline constexpr qsizetype maximumFilesystemQueryResults = 256;
inline constexpr quint64 maximumFilesystemIndexEntries = 2'000'000;
inline constexpr std::size_t maximumFilesystemDirectoryChildren = 250'000;
inline constexpr quint64 maximumFilesystemSubstringCandidates = 4'096;
inline constexpr quint64 maximumFilesystemSubsequenceScanEntries = 16'384;
inline constexpr quint32 maximumFilesystemTraversalDepth = 128;
inline constexpr qsizetype maximumFilesystemNameBytes = 4'096;
inline constexpr qsizetype maximumFilesystemRelativeParentBytes = 32'768;
inline constexpr qsizetype maximumFilesystemExcerptCodeUnits = 240;

enum class FilesystemEntryKind : quint8 {
  File = 1,
  Folder = 2,
};

struct FilesystemIndexRoot final {
  // Must be an existing absolute directory whose path components are not
  // symlinks. The absolute spelling is never persisted in the index.
  std::filesystem::path path;

  // Exact root-relative path prefixes. Each value is a canonical sequence of
  // slash-separated filename components: it has no leading/trailing slash,
  // empty component, or dot component. Matching is component-boundary aware;
  // these strings are never interpreted as patterns.
  std::vector<QString> excludedRelativePathPrefixes;
};

struct FilesystemIndexPolicy final {
  bool enabled = false;
  std::vector<FilesystemIndexRoot> roots;

  // These traversal expansions are all deliberately opt-in. Symlink targets
  // remain beneath the configured root and loop-checked even when enabled.
  // allowRemoteFilesystems also admits the explicit virtual/pseudo-filesystem
  // denylist used to prevent accidental crawls of /proc, FUSE, NFS, and peers.
  bool includeHidden = false;
  bool followSymlinks = false;
  bool includeNestedMounts = false;
  bool allowRemoteFilesystems = false;
  DocumentExtractionPolicy extraction;
  MediaMetadataExtractionPolicy mediaMetadata;
  bool includeUserExtendedAttributes = false;
  bool showMatchedExcerpts = false;
  // Runtime-only exclusion, independent of the configured policy digest.
  QString cacheDirectory = {};
};

struct FilesystemIndexLimits final {
  std::size_t directoryChildren = maximumFilesystemDirectoryChildren;
  quint64 entries = maximumFilesystemIndexEntries;
};

struct FilesystemIndexSkippedCounts final {
  quint64 invalidRoots = 0;
  quint64 duplicateRoots = 0;
  quint64 unsupportedFilesystemRoots = 0;
  quint64 hiddenEntries = 0;
  quint64 symbolicLinks = 0;
  quint64 rejectedSymlinkTargets = 0;
  quint64 mountBoundaries = 0;
  quint64 unsupportedFilesystemEntries = 0;
  quint64 specialEntries = 0;
  quint64 invalidNames = 0;
  quint64 invalidAttributes = 0;
  quint64 excludedEntries = 0;
  quint64 overDepthLimit = 0;
  quint64 overPathLimit = 0;
  quint64 accessFailures = 0;
  quint64 loops = 0;
  quint64 duplicateDirectoryTargets = 0;
  quint64 entryLimit = 0;
  quint64 extractionUnsupportedTypes = 0;
  quint64 extractionSourceDisabled = 0;
  quint64 extractionSizeLimitExceeded = 0;
  quint64 extractionEncryptedDocuments = 0;
  quint64 extractionChangedFiles = 0;
  quint64 extractionResourceLimits = 0;
  quint64 extractionFailures = 0;
  quint64 extractionTimeBudgetExceeded = 0;
  quint64 mediaUnsupportedTypes = 0;
  quint64 mediaSizeLimitExceeded = 0;
  quint64 mediaTimeBudgetExceeded = 0;
  quint64 mediaResourceLimits = 0;
  quint64 mediaFailures = 0;
  quint64 xattrUnsupportedFilesystems = 0;
  quint64 xattrAccessFailures = 0;
  quint64 xattrInvalidTextValues = 0;
  quint64 xattrResourceLimits = 0;
  quint64 xattrTimeBudgetExceeded = 0;
  quint64 xattrFailures = 0;

  [[nodiscard]] quint64 total() const;
};

enum class FilesystemMatchField : quint8 {
  Basename = 1,
  RelativeParent = 2,
  TextAndMarkupContent = 3,
  SourceCodeContent = 4,
  DocumentContent = 5,
  DocumentTitle = 6,
  DocumentAuthor = 7,
  DocumentSubject = 8,
  DocumentKeywords = 9,
  MediaMetadata = 10,
  EmbeddedLocation = 11,
  UserExtendedAttribute = 12,
};

[[nodiscard]] QString filesystemMatchFieldName(FilesystemMatchField field);

enum class FilesystemIndexError {
  None,
  InvalidPolicy,
  DatabaseLocationRejected,
  FilesystemCapabilityUnavailable,
  ResourceLimitReached,
  StorageFailure,
  DatabaseFailure,
  GenerationExhausted,
  Cancelled,
};

enum class FilesystemIndexBuildStatus {
  Disabled,
  NoAcceptedRoots,
  Complete,
  CompleteWithSkips,
  Cancelled,
  Failed,
};

enum class FilesystemIndexRootBuildStatus : quint8 {
  Ready,
  Partial,
  InvalidRoot,
  DuplicateRoot,
  UnsupportedFilesystem,
  FilesystemCapabilityUnavailable,
  ResourceLimitReached,
};

struct FilesystemIndexRootBuildHealth final {
  qsizetype configuredRootIndex = -1;
  FilesystemIndexRootBuildStatus status =
      FilesystemIndexRootBuildStatus::InvalidRoot;
  quint64 indexedFiles = 0;
  quint64 indexedFolders = 0;

  friend bool operator==(const FilesystemIndexRootBuildHealth &,
                         const FilesystemIndexRootBuildHealth &) = default;
};

struct FilesystemIndexBuildReport final {
  FilesystemIndexBuildStatus status = FilesystemIndexBuildStatus::Failed;
  FilesystemIndexError error = FilesystemIndexError::None;
  quint64 generation = 0;
  QString policyDigest;
  quint64 acceptedRoots = 0;
  quint64 indexedFiles = 0;
  quint64 indexedFolders = 0;
  quint64 indexedContentFiles = 0;
  quint64 indexedMetadataFiles = 0;
  QVector<FilesystemIndexRootBuildHealth> rootHealth;
  FilesystemIndexSkippedCounts skipped;
  bool replacedCorruptIndex = false;
  bool promoted = false;
  quint64 availableBefore = 0;
  quint64 temporaryBytes = 0;
  qint64 durationMs = 0;
};

struct FilesystemIndexEntry final {
  QString rootIdentity;
  QString relativeParent;
  QString basename;
  FilesystemEntryKind kind = FilesystemEntryKind::File;
  qint64 sizeBytes = 0;
  qint64 modificationTimeNanoseconds = 0;
  FilesystemMatchField matchField = FilesystemMatchField::Basename;
  QString excerpt;
  // Private generation-local values used only to hydrate a bounded matched
  // excerpt after ranking. They are never placed on Search1.
  qint64 storageId = 0;
  qint64 matchPosition = 0;

  friend bool operator==(const FilesystemIndexEntry &,
                         const FilesystemIndexEntry &) = default;
};

enum class FilesystemIndexQueryStatus {
  Disabled,
  NoAcceptedRoots,
  Ready,
  MissingIndex,
  PolicyMismatch,
  InvalidQuery,
  InvalidLimit,
  Cancelled,
  Failed,
};

enum class FilesystemRootIdentityStatus {
  Ready,
  InvalidRoot,
  UnsupportedFilesystem,
  FilesystemCapabilityUnavailable,
};

struct FilesystemRootIdentityReport final {
  FilesystemRootIdentityStatus status =
      FilesystemRootIdentityStatus::InvalidRoot;
  QString rootIdentity;
};

struct FilesystemIndexQueryReport final {
  FilesystemIndexQueryStatus status = FilesystemIndexQueryStatus::Failed;
  FilesystemIndexError error = FilesystemIndexError::None;
  quint64 generation = 0;
  QString policyDigest;
  QVector<FilesystemIndexEntry> entries;
  FilesystemIndexSkippedCounts policySkipped;

  // Name/parent substring candidates come from the SQLite trigram index. A
  // subsequence fallback scans a deterministic prefix of the selected kind's
  // normalized-name index. Both paths are deliberately bounded so a query can
  // never degrade into a per-keystroke scan of the complete catalog. A true
  // truncation flag means results are deterministic but may not be exhaustive.
  quint64 examinedSubstringCandidates = 0;
  quint64 examinedSubsequenceEntries = 0;
  quint64 examinedExtractedCandidates = 0;
  bool browseResultsTruncated = false;
  bool substringCandidatesTruncated = false;
  bool subsequenceScanTruncated = false;
  bool extractedCandidatesTruncated = false;
};

class FilesystemNameIndex final {
public:
  // The service can use this to map an indexed opaque identity back to one of
  // its current configured roots without storing absolute paths in SQLite.
  // Activation must still resolve the returned relative path beneath a freshly
  // opened matching root rather than trusting a concatenated path.
  [[nodiscard]] static FilesystemRootIdentityReport
  identifyRoot(const std::filesystem::path &root,
               bool allowRemoteFilesystems = false);

  // activeDatabase must be an absolute path inside an existing, caller-owned
  // directory. The directory is verified symlink-free and set to mode 0700;
  // each promoted SQLite generation is mode 0600.
  [[nodiscard]] static FilesystemIndexBuildReport
  rebuild(const std::filesystem::path &activeDatabase,
          const FilesystemIndexPolicy &policy,
          std::stop_token cancellation = {},
          const std::function<bool()> &beforePromotion = {},
          FilesystemIndexLimits limits = {});

  // Query never emits paths, names, or search text to a logger. It opens the
  // configured roots only to bind the active policy digest and fails closed if
  // the current roots or policy no longer match the promoted generation. The
  // SQLite rows contain the baseline fields plus only those extracted fields
  // enabled by this exact generation's policy. NFKC/casefold columns and the
  // contentless trigram term index are generation-bound mechanical derivatives.
  // Query exposes only baseline fields, closed match provenance, and an
  // optional bounded excerpt; it never returns stored document content or
  // metadata.
  [[nodiscard]] static FilesystemIndexQueryReport
  query(const std::filesystem::path &activeDatabase,
        const FilesystemIndexPolicy &policy, FilesystemEntryKind kind,
        QStringView text, qsizetype limit, std::stop_token cancellation = {});
};

} // namespace HyprShelld::Searchd
