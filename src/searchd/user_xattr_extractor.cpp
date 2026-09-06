#include "user_xattr_extractor.h"

#include <QByteArray>
#include <QChar>
#include <QStringDecoder>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <optional>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <vector>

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

[[nodiscard]] bool timesEqual(const timespec &left, const timespec &right) {
  return left.tv_sec == right.tv_sec && left.tv_nsec == right.tv_nsec;
}

[[nodiscard]] bool sameFileSnapshot(const struct stat &left,
                                    const struct stat &right) {
  return left.st_dev == right.st_dev && left.st_ino == right.st_ino &&
         left.st_mode == right.st_mode && left.st_size == right.st_size &&
         timesEqual(left.st_mtim, right.st_mtim) &&
         timesEqual(left.st_ctim, right.st_ctim);
}

struct ExtractionControl final {
  std::stop_token cancellation;
  const ExtractionDeadline &deadline;

  [[nodiscard]] bool
  interrupted(UserExtendedAttributeExtractionError &error) const {
    if (cancellation.stop_requested()) {
      error = UserExtendedAttributeExtractionError::Cancelled;
      return true;
    }
    if (deadline.expired()) {
      error = UserExtendedAttributeExtractionError::TimeBudgetExceeded;
      return true;
    }
    return false;
  }
};

[[nodiscard]] bool unsupportedErrno(const int value) {
  return value == ENOTSUP || value == EOPNOTSUPP;
}

[[nodiscard]] bool accessErrno(const int value) {
  return value == EACCES || value == EPERM;
}

[[nodiscard]] std::optional<QString> decodeTextValue(const QByteArray &bytes) {
  if (bytes.contains('\0'))
    return std::nullopt;
  QStringDecoder decoder(QStringDecoder::Utf8,
                         QStringConverter::Flag::Stateless);
  const QString decoded = decoder.decode(bytes);
  if (decoder.hasError())
    return std::nullopt;

  QString safe;
  safe.reserve(decoded.size());
  for (qsizetype index = 0; index < decoded.size(); ++index) {
    const auto character = decoded.at(index);
    if (character.isHighSurrogate()) {
      if (index + 1 >= decoded.size() ||
          !decoded.at(index + 1).isLowSurrogate())
        return std::nullopt;
      safe.append(character);
      safe.append(decoded.at(++index));
    } else if (character.isLowSurrogate()) {
      return std::nullopt;
    } else if (QChar::category(character.unicode()) == QChar::Other_Control) {
      safe.append(u' ');
    } else {
      safe.append(character);
    }
  }
  safe = safe.simplified();
  return safe.isEmpty() ? std::nullopt : std::optional(std::move(safe));
}

[[nodiscard]] std::optional<QString>
decodeAttributeName(const QByteArray &bytes) {
  QStringDecoder decoder(QStringDecoder::Utf8,
                         QStringConverter::Flag::Stateless);
  const QString decoded = decoder.decode(bytes);
  if (decoder.hasError() || decoded.isEmpty() || decoded.contains(QChar::Null))
    return std::nullopt;
  for (qsizetype index = 0; index < decoded.size(); ++index) {
    const auto character = decoded.at(index);
    if (character.isHighSurrogate()) {
      if (++index >= decoded.size() || !decoded.at(index).isLowSurrogate())
        return std::nullopt;
    } else if (character.isLowSurrogate() ||
               QChar::category(character.unicode()) == QChar::Other_Control) {
      return std::nullopt;
    }
  }
  return decoded;
}

struct AttributeName final {
  QByteArray encoded;
  QString display;
};

void appendBounded(QString &destination, const QString &name,
                   const QString &value, bool &truncated) {
  const auto line = name + QStringLiteral(": ") + value + QLatin1Char('\n');
  const auto remaining =
      maximumUserExtendedAttributeTextCodeUnits - destination.size();
  if (remaining <= 0) {
    truncated = true;
    return;
  }
  destination.append(line.left(remaining));
  if (line.size() > remaining)
    truncated = true;
}

[[nodiscard]] UserExtendedAttributeExtractionStatus
statusForError(const UserExtendedAttributeExtractionError error) {
  if (error == UserExtendedAttributeExtractionError::Cancelled)
    return UserExtendedAttributeExtractionStatus::Cancelled;
  if (error == UserExtendedAttributeExtractionError::TimeBudgetExceeded)
    return UserExtendedAttributeExtractionStatus::TimeBudgetExceeded;
  return UserExtendedAttributeExtractionStatus::Failed;
}

} // namespace

UserExtendedAttributeExtractionResult
extractUserExtendedAttributesFromFileDescriptor(
    const int fileDescriptor, const bool enabled,
    const std::stop_token cancellation, const ExtractionDeadline &deadline) {
  UserExtendedAttributeExtractionResult result;
  if (!enabled) {
    result.status = UserExtendedAttributeExtractionStatus::Disabled;
    return result;
  }
  const ExtractionControl control{cancellation, deadline};
  if (control.interrupted(result.error)) {
    result.status = statusForError(result.error);
    return result;
  }

  const UniqueFd descriptor(::fcntl(fileDescriptor, F_DUPFD_CLOEXEC, 3));
  if (!descriptor) {
    result.error =
        UserExtendedAttributeExtractionError::DescriptorDuplicationFailed;
    return result;
  }
  struct stat before{};
  if (::fstat(descriptor.get(), &before) != 0) {
    result.error =
        UserExtendedAttributeExtractionError::DescriptorInspectionFailed;
    return result;
  }
  if (!S_ISREG(before.st_mode)) {
    result.error = UserExtendedAttributeExtractionError::NotRegularFile;
    return result;
  }

  errno = 0;
  const auto listSize = ::flistxattr(descriptor.get(), nullptr, 0);
  if (listSize < 0) {
    if (unsupportedErrno(errno)) {
      result.status = UserExtendedAttributeExtractionStatus::Unsupported;
      return result;
    }
    if (accessErrno(errno)) {
      result.status = UserExtendedAttributeExtractionStatus::AccessFailed;
      return result;
    }
    result.error = UserExtendedAttributeExtractionError::ListFailed;
    return result;
  }
  if (listSize == 0) {
    result.status = UserExtendedAttributeExtractionStatus::Complete;
    return result;
  }
  if (listSize > maximumUserExtendedAttributeListBytes) {
    result.error = UserExtendedAttributeExtractionError::ResourceLimitExceeded;
    return result;
  }
  if (control.interrupted(result.error)) {
    result.status = statusForError(result.error);
    return result;
  }

  QByteArray list(static_cast<qsizetype>(listSize), Qt::Uninitialized);
  const auto received =
      ::flistxattr(descriptor.get(), list.data(), list.size());
  if (received < 0) {
    if (unsupportedErrno(errno)) {
      result.status = UserExtendedAttributeExtractionStatus::Unsupported;
      return result;
    }
    if (accessErrno(errno)) {
      result.status = UserExtendedAttributeExtractionStatus::AccessFailed;
      return result;
    }
    result.error = UserExtendedAttributeExtractionError::ListFailed;
    return result;
  }
  if (received > list.size()) {
    result.error = UserExtendedAttributeExtractionError::ResourceLimitExceeded;
    return result;
  }
  list.resize(static_cast<qsizetype>(received));

  std::vector<AttributeName> names;
  qsizetype offset = 0;
  while (offset < list.size()) {
    if (control.interrupted(result.error)) {
      result.status = statusForError(result.error);
      return result;
    }
    const auto end = list.indexOf('\0', offset);
    if (end < offset) {
      result.error = UserExtendedAttributeExtractionError::MalformedNameList;
      return result;
    }
    const auto name = list.sliced(offset, end - offset);
    if (name.isEmpty() || name.size() > maximumUserExtendedAttributeNameBytes) {
      result.error = UserExtendedAttributeExtractionError::MalformedNameList;
      return result;
    }
    if (name.startsWith("user.")) {
      const auto decodedName = decodeAttributeName(name);
      if (!decodedName) {
        ++result.invalidTextValues;
        offset = end + 1;
        continue;
      }
      if (names.size() >=
          static_cast<std::size_t>(maximumUserExtendedAttributeCount)) {
        result.error =
            UserExtendedAttributeExtractionError::ResourceLimitExceeded;
        return result;
      }
      names.push_back({.encoded = name, .display = *decodedName});
    }
    offset = end + 1;
  }
  std::ranges::sort(names, {}, &AttributeName::encoded);
  if (std::ranges::adjacent_find(names, {}, &AttributeName::encoded) !=
      names.cend()) {
    result.error = UserExtendedAttributeExtractionError::MalformedNameList;
    return result;
  }

  quint64 totalValueBytes = 0;
  for (const auto &name : names) {
    if (control.interrupted(result.error)) {
      result.status = statusForError(result.error);
      result.text.clear();
      return result;
    }
    errno = 0;
    const auto valueSize =
        ::fgetxattr(descriptor.get(), name.encoded.constData(), nullptr, 0);
    if (valueSize < 0) {
      if (errno == ENODATA)
        continue;
      if (unsupportedErrno(errno)) {
        result.status = UserExtendedAttributeExtractionStatus::Unsupported;
        result.text.clear();
        return result;
      }
      if (accessErrno(errno)) {
        result.status = UserExtendedAttributeExtractionStatus::AccessFailed;
        result.text.clear();
        return result;
      }
      result.error = UserExtendedAttributeExtractionError::ValueReadFailed;
      result.text.clear();
      return result;
    }
    if (valueSize > maximumUserExtendedAttributeValueBytes ||
        totalValueBytes + static_cast<quint64>(valueSize) >
            maximumUserExtendedAttributeTotalValueBytes) {
      ++result.resourceLimitedValues;
      continue;
    }
    QByteArray value(static_cast<qsizetype>(valueSize), Qt::Uninitialized);
    const auto valueReceived = ::fgetxattr(
        descriptor.get(), name.encoded.constData(), value.data(), value.size());
    if (valueReceived < 0 || valueReceived > value.size()) {
      result.error = UserExtendedAttributeExtractionError::ValueReadFailed;
      result.text.clear();
      return result;
    }
    value.resize(static_cast<qsizetype>(valueReceived));
    totalValueBytes += static_cast<quint64>(value.size());
    result.bytesRead += static_cast<quint64>(value.size());
    const auto decoded = decodeTextValue(value);
    if (!decoded) {
      ++result.invalidTextValues;
      continue;
    }
    appendBounded(result.text, name.display, *decoded, result.truncated);
  }

  struct stat after{};
  if (::fstat(descriptor.get(), &after) != 0) {
    result.error =
        UserExtendedAttributeExtractionError::DescriptorInspectionFailed;
    result.text.clear();
    return result;
  }
  if (!sameFileSnapshot(before, after)) {
    result.error = UserExtendedAttributeExtractionError::FileChanged;
    result.text.clear();
    return result;
  }
  if (control.interrupted(result.error)) {
    result.status = statusForError(result.error);
    result.text.clear();
    return result;
  }
  result.status = result.invalidTextValues != 0 ||
                          result.resourceLimitedValues != 0 || result.truncated
                      ? UserExtendedAttributeExtractionStatus::CompleteWithSkips
                      : UserExtendedAttributeExtractionStatus::Complete;
  result.error = UserExtendedAttributeExtractionError::None;
  return result;
}

} // namespace HyprShelld::Searchd
