#pragma once

#include "document_extractor.h"
#include "media_metadata_extractor.h"
#include "user_xattr_extractor.h"

namespace HyprShelld::Searchd {

inline constexpr quint64 maximumExtractionAddressSpaceBytes =
    512ULL * 1024 * 1024;
inline constexpr qsizetype maximumExtractionResponseBytes = 8 * 1024 * 1024;

// Configure once, before starting workers. Production uses the installed
// libexec path; isolated tests supply their build-tree helper explicitly.
void setExtractionHelperExecutable(QString executable);

[[nodiscard]] DocumentExtractionResult extractDocumentIsolated(
    int descriptor, QStringView basename, quint64 size,
    const DocumentExtractionPolicy &policy, std::stop_token cancellation = {},
    const ExtractionDeadline &deadline = ExtractionDeadline::unlimited(),
    const QString &helperExecutable = {});
[[nodiscard]] MediaMetadataExtractionResult extractMediaMetadataIsolated(
    int descriptor, QStringView basename, quint64 size,
    const MediaMetadataExtractionPolicy &policy,
    std::stop_token cancellation = {},
    const ExtractionDeadline &deadline = ExtractionDeadline::unlimited(),
    const QString &helperExecutable = {});
[[nodiscard]] UserExtendedAttributeExtractionResult
extractUserExtendedAttributesIsolated(
    int descriptor, bool enabled, std::stop_token cancellation = {},
    const ExtractionDeadline &deadline = ExtractionDeadline::unlimited(),
    const QString &helperExecutable = {});

} // namespace HyprShelld::Searchd
