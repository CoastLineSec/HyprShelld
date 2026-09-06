#pragma once

#include "extraction_deadline.h"

#include <QString>
#include <QtTypes>

#include <stop_token>

namespace HyprShelld::Searchd {

inline constexpr quint32 userExtendedAttributeAllowlistVersion = 1;
inline constexpr qsizetype maximumUserExtendedAttributeCount = 64;
inline constexpr qsizetype maximumUserExtendedAttributeListBytes = 16 * 1'024;
inline constexpr qsizetype maximumUserExtendedAttributeNameBytes = 255;
inline constexpr qsizetype maximumUserExtendedAttributeValueBytes = 4 * 1'024;
inline constexpr qsizetype maximumUserExtendedAttributeTotalValueBytes =
    64 * 1'024;
inline constexpr qsizetype maximumUserExtendedAttributeTextCodeUnits = 65'536;

enum class UserExtendedAttributeExtractionStatus : quint8 {
  Disabled,
  Complete,
  CompleteWithSkips,
  TimeBudgetExceeded,
  Cancelled,
  Unsupported,
  AccessFailed,
  Failed,
};

enum class UserExtendedAttributeExtractionError : quint8 {
  None,
  DescriptorDuplicationFailed,
  DescriptorInspectionFailed,
  NotRegularFile,
  ListFailed,
  ValueReadFailed,
  FileChanged,
  MalformedNameList,
  ResourceLimitExceeded,
  TimeBudgetExceeded,
  Cancelled,
  HelperFailed,
};

struct UserExtendedAttributeExtractionResult final {
  UserExtendedAttributeExtractionStatus status =
      UserExtendedAttributeExtractionStatus::Failed;
  UserExtendedAttributeExtractionError error =
      UserExtendedAttributeExtractionError::None;
  QString text;
  quint64 bytesRead = 0;
  quint64 invalidTextValues = 0;
  quint64 resourceLimitedValues = 0;
  bool truncated = false;
};

// Only textual values whose descriptor-relative, strict-UTF-8, control-free
// name begins with the literal user. namespace are admitted. Attribute names
// and values are independently bounded and sorted bytewise before flattening;
// no path is accepted.
[[nodiscard]] UserExtendedAttributeExtractionResult
extractUserExtendedAttributesFromFileDescriptor(
    int fileDescriptor, bool enabled, std::stop_token cancellation = {},
    const ExtractionDeadline &deadline = ExtractionDeadline::unlimited());

} // namespace HyprShelld::Searchd
