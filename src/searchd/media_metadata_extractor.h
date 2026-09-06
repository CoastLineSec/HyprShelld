#pragma once

#include "document_extractor.h"
#include "extraction_deadline.h"

#include <QString>
#include <QVector>
#include <QtTypes>

#include <stop_token>

namespace HyprShelld::Searchd {

inline constexpr quint32 mediaMetadataTypeAllowlistVersion = 1;
inline constexpr quint32 mediaMetadataFieldAllowlistVersion = 1;
inline constexpr qsizetype maximumMediaMetadataValueCodeUnits = 4'096;
inline constexpr qsizetype maximumMediaMetadataTextCodeUnits = 32'768;

enum class MediaMetadataFamily : quint8 {
  Unknown = 0,
  Photo = 1,
  Music = 2,
  Video = 3,
};

struct MediaMetadataTypeDescriptor final {
  QString extension;
  QString mediaType;
  MediaMetadataFamily family = MediaMetadataFamily::Unknown;

  friend bool operator==(const MediaMetadataTypeDescriptor &,
                         const MediaMetadataTypeDescriptor &) = default;
};

enum class MediaMetadataFieldGroup : quint8 {
  Descriptive = 1,
  Location = 2,
};

struct MediaMetadataFieldDescriptor final {
  QString id;
  MediaMetadataFieldGroup group = MediaMetadataFieldGroup::Descriptive;

  friend bool operator==(const MediaMetadataFieldDescriptor &,
                         const MediaMetadataFieldDescriptor &) = default;
};

[[nodiscard]] const QVector<MediaMetadataTypeDescriptor> &
mediaMetadataTypesV1();
[[nodiscard]] const QVector<MediaMetadataFieldDescriptor> &
mediaMetadataFieldsV1();
[[nodiscard]] QString mediaMetadataBackendIdentity();

struct MediaMetadataExtractionPolicy final {
  bool includeDescriptiveMetadata = false;
  bool includeEmbeddedLocation = false;
  DocumentInputSizeLimit maximumInputSize = DocumentInputSizeLimit::MiB5;
};

enum class MediaMetadataExtractionStatus : quint8 {
  Disabled,
  Skipped,
  Complete,
  CompleteWithTruncation,
  TimeBudgetExceeded,
  Cancelled,
  Failed,
};

enum class MediaMetadataExtractionSkipped : quint8 {
  None,
  NoEnabledSources,
  UnsupportedType,
  SizeLimitExceeded,
};

enum class MediaMetadataExtractionError : quint8 {
  None,
  InvalidPolicy,
  InvalidBasename,
  DescriptorDuplicationFailed,
  DescriptorInspectionFailed,
  NotRegularFile,
  SizeMismatch,
  ReadFailed,
  FileChanged,
  InvalidMediaType,
  MalformedMetadata,
  ResourceLimitExceeded,
  TimeBudgetExceeded,
  Cancelled,
  HelperFailed,
};

struct MediaMetadataExtractionResult final {
  MediaMetadataExtractionStatus status = MediaMetadataExtractionStatus::Failed;
  MediaMetadataExtractionSkipped skipped = MediaMetadataExtractionSkipped::None;
  MediaMetadataExtractionError error = MediaMetadataExtractionError::None;
  MediaMetadataFamily family = MediaMetadataFamily::Unknown;
  QString mediaType;
  QString descriptiveText;
  QString locationText;
  quint64 bytesRead = 0;
  bool descriptiveTruncated = false;
  bool locationTruncated = false;
};

// Descriptor-only, in-memory extraction. No pathname, URL, subprocess, shell,
// network, archive recursion, or executable-content parser crosses this API.
[[nodiscard]] MediaMetadataExtractionResult
extractMediaMetadataFromFileDescriptor(
    int fileDescriptor, QStringView safeBasename, quint64 declaredSizeBytes,
    const MediaMetadataExtractionPolicy &policy,
    std::stop_token cancellation = {},
    const ExtractionDeadline &deadline = ExtractionDeadline::unlimited());

} // namespace HyprShelld::Searchd
