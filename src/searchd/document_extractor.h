#pragma once

#include "extraction_deadline.h"

#include <QString>
#include <QVector>
#include <QtTypes>

#include <stop_token>

namespace HyprShelld::Searchd {

inline constexpr quint32 documentExtractionAllowlistVersion = 1;
inline constexpr qsizetype maximumDocumentBasenameUtf8Bytes = 4'096;
inline constexpr qsizetype maximumExtractedTextCodeUnits = 1'048'576;
inline constexpr qsizetype maximumDocumentMetadataFieldCodeUnits = 4'096;
inline constexpr quint32 maximumPdfPageCount = 2'048;
inline constexpr quint64 maximumDocumentArchiveEntryBytes =
    8ULL * 1'024ULL * 1'024ULL;
inline constexpr quint64 maximumDocumentArchiveExpandedBytes =
    32ULL * 1'024ULL * 1'024ULL;
inline constexpr quint64 maximumDocumentArchiveEntryCount = 4'096;
inline constexpr quint64 maximumRelevantDocumentArchiveEntryCount = 512;

enum class DocumentSourceFamily : quint8 {
  Unknown = 0,
  TextAndMarkup = 1,
  SourceCode = 2,
  Pdf = 3,
  OpenDocument = 4,
  OpenXml = 5,
};

struct DocumentTypeDescriptor final {
  QString extension;
  QString mediaType;
  DocumentSourceFamily family = DocumentSourceFamily::Unknown;

  friend bool operator==(const DocumentTypeDescriptor &,
                         const DocumentTypeDescriptor &) = default;
};

// This is the complete version-one allowlist. Extensions include the leading
// dot and are matched ASCII-case-insensitively against the supplied basename.
// The extractor never sniffs an unlisted file into an enabled type.
[[nodiscard]] const QVector<DocumentTypeDescriptor> &
documentExtractionTypesV1();

enum class DocumentInputSizeLimit : quint8 {
  MiB1 = 1,
  MiB5 = 5,
  MiB10 = 10,
  MiB25 = 25,
};

[[nodiscard]] quint64 documentInputSizeLimitBytes(DocumentInputSizeLimit limit);

struct DocumentExtractionPolicy final {
  bool includeTextAndMarkupContents = false;
  bool includeSourceCodeContents = false;
  bool includeDocumentContents = false;
  bool includeDocumentMetadata = false;
  DocumentInputSizeLimit maximumInputSize = DocumentInputSizeLimit::MiB5;
};

enum class DocumentExtractionStatus : quint8 {
  Disabled,
  Skipped,
  Complete,
  CompleteWithTruncation,
  TimeBudgetExceeded,
  Cancelled,
  Failed,
};

enum class DocumentExtractionSkipped : quint8 {
  None,
  NoEnabledSources,
  UnsupportedType,
  SourceDisabled,
  SizeLimitExceeded,
  EncryptedDocument,
};

enum class DocumentExtractionError : quint8 {
  None,
  InvalidPolicy,
  InvalidBasename,
  DescriptorDuplicationFailed,
  DescriptorInspectionFailed,
  NotRegularFile,
  SizeMismatch,
  ReadFailed,
  FileChanged,
  InvalidEncoding,
  InvalidDocumentType,
  MalformedTextMarkup,
  MalformedPdf,
  MalformedZip,
  MalformedXml,
  ResourceLimitExceeded,
  TimeBudgetExceeded,
  Cancelled,
  HelperFailed,
};

struct DocumentMetadata final {
  QString title;
  QString author;
  QString subject;
  QString keywords;

  friend bool operator==(const DocumentMetadata &,
                         const DocumentMetadata &) = default;
};

struct DocumentExtractionResult final {
  DocumentExtractionStatus status = DocumentExtractionStatus::Failed;
  DocumentExtractionSkipped skipped = DocumentExtractionSkipped::None;
  DocumentExtractionError error = DocumentExtractionError::None;
  DocumentSourceFamily family = DocumentSourceFamily::Unknown;
  QString mediaType;
  QString text;
  DocumentMetadata metadata;
  quint64 bytesRead = 0;
  bool textTruncated = false;
  bool metadataTruncated = false;
};

// The caller resolves policy and traversal before this boundary, then passes
// an already-open file. The extractor duplicates the descriptor and uses
// descriptor-relative reads only; safeBasename is a single filename used
// solely for the closed extension allowlist, and declaredSizeBytes must match
// the regular file observed through the descriptor. No pathname is accepted
// or reopened.
[[nodiscard]] DocumentExtractionResult extractDocumentFromFileDescriptor(
    int fileDescriptor, QStringView safeBasename, quint64 declaredSizeBytes,
    const DocumentExtractionPolicy &policy, std::stop_token cancellation = {},
    const ExtractionDeadline &deadline = ExtractionDeadline::unlimited());

} // namespace HyprShelld::Searchd
