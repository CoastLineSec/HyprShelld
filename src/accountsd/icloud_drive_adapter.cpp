#include "icloud_drive_adapter.h"

#include "component/strict_json.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <optional>
#include <utility>

#include <dirent.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/vfs.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

constexpr auto productionExecutable = "/usr/bin/rclone";
constexpr auto supportedVersion = "1.75.1";
constexpr auto remoteName = "hsd-icloud:";
constexpr auto runtimeBaseName = "hyprshelld-accountsd-icloud";
constexpr auto operationPrefix = "operation-";

class Descriptor final {
public:
  Descriptor() = default;
  explicit Descriptor(const int selected) : value_(selected) {}
  ~Descriptor() {
    if (value_ >= 0)
      ::close(value_);
  }

  Descriptor(const Descriptor &) = delete;
  Descriptor &operator=(const Descriptor &) = delete;
  Descriptor(Descriptor &&other) noexcept
      : value_(std::exchange(other.value_, -1)) {}
  Descriptor &operator=(Descriptor &&other) noexcept {
    if (this == &other)
      return *this;
    if (value_ >= 0)
      ::close(value_);
    value_ = std::exchange(other.value_, -1);
    return *this;
  }

  [[nodiscard]] int get() const { return value_; }
  [[nodiscard]] explicit operator bool() const { return value_ >= 0; }
  [[nodiscard]] int release() { return std::exchange(value_, -1); }

private:
  int value_ = -1;
};

struct DirectoryStream final {
  explicit DirectoryStream(DIR *selected) : value(selected) {}
  ~DirectoryStream() {
    if (value)
      ::closedir(value);
  }
  DirectoryStream(const DirectoryStream &) = delete;
  DirectoryStream &operator=(const DirectoryStream &) = delete;
  DIR *value = nullptr;
};

struct RuntimeBase final {
  QString path;
  Descriptor descriptor;
};

struct ExecutableIdentity final {
  quint64 device = 0;
  quint64 inode = 0;
  quint64 owner = 0;
  quint64 mode = 0;
  qint64 size = 0;
  timespec modified{};
  timespec changed{};

  friend bool operator==(const ExecutableIdentity &left,
                         const ExecutableIdentity &right) {
    const auto sameTime = [](const timespec &a, const timespec &b) {
      return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec;
    };
    return left.device == right.device && left.inode == right.inode &&
           left.owner == right.owner && left.mode == right.mode &&
           left.size == right.size && sameTime(left.modified, right.modified) &&
           sameTime(left.changed, right.changed);
  }
};

struct ParsedConfig final {
  QString appleId;
};

void wipe(QByteArray &bytes);

[[nodiscard]] bool pathTextIsSafe(const QString &path) {
  if (path.isEmpty() || !path.startsWith(u'/') || path.size() > 4096 ||
      QDir::cleanPath(path) != path || QString::fromUtf8(path.toUtf8()) != path)
    return false;
  for (const auto character : path) {
    if (character.isNull() || character.category() == QChar::Other_Control ||
        character.category() == QChar::Separator_Line ||
        character.category() == QChar::Separator_Paragraph)
      return false;
  }
  return true;
}

[[nodiscard]] bool privateDirectoryDescriptor(const int descriptor,
                                              const bool exactMode = true) {
  struct stat status{};
  return descriptor >= 0 && ::fstat(descriptor, &status) == 0 &&
         S_ISDIR(status.st_mode) && status.st_uid == ::geteuid() &&
         (exactMode ? (status.st_mode & 07777) == 0700
                    : (status.st_mode & 0077) == 0);
}

[[nodiscard]] bool privateLeaseDescriptor(const int descriptor) {
  struct stat status{};
  return descriptor >= 0 && ::fstat(descriptor, &status) == 0 &&
         S_ISREG(status.st_mode) && status.st_uid == ::geteuid() &&
         (status.st_mode & 07777) == 0600 && status.st_nlink == 1 &&
         status.st_size == 0;
}

[[nodiscard]] bool safeRuntimeAncestor(const int descriptor,
                                       const uid_t systemUid) {
  struct stat status{};
  if (descriptor < 0 || ::fstat(descriptor, &status) != 0 ||
      !S_ISDIR(status.st_mode) ||
      (status.st_uid != ::geteuid() && status.st_uid != systemUid))
    return false;
  const auto publiclyWritable = (status.st_mode & (S_IWGRP | S_IWOTH)) != 0;
  return !publiclyWritable ||
         (status.st_uid == systemUid && (status.st_mode & S_ISVTX) != 0);
}

[[nodiscard]] bool validOperationName(const QByteArrayView name) {
  constexpr qsizetype randomCharacters = 6;
  const QByteArrayView prefix(operationPrefix);
  if (name.size() != prefix.size() + randomCharacters ||
      !name.startsWith(prefix))
    return false;
  for (const auto character : name.sliced(prefix.size())) {
    if (!((character >= 'a' && character <= 'z') ||
          (character >= 'A' && character <= 'Z') ||
          (character >= '0' && character <= '9')))
      return false;
  }
  return true;
}

[[nodiscard]] std::optional<RuntimeBase> runtimeBase() {
  const auto encodedPath = qgetenv("XDG_RUNTIME_DIR");
  if (encodedPath.isEmpty() || encodedPath.size() > 4096 ||
      encodedPath.contains('\0'))
    return std::nullopt;
  const auto path = QString::fromUtf8(encodedPath);
  if (path.toUtf8() != encodedPath || path == QStringLiteral("/") ||
      QFile::encodeName(path) != encodedPath || !pathTextIsSafe(path))
    return std::nullopt;

  Descriptor current(
      ::open("/", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
  if (!current)
    return std::nullopt;
  struct stat rootStatus{};
  if (::fstat(current.get(), &rootStatus) != 0 ||
      !safeRuntimeAncestor(current.get(), rootStatus.st_uid))
    return std::nullopt;
  const auto parts = encodedPath.sliced(1).split('/');
  for (const auto &part : parts) {
    if (part.isEmpty() || part == "." || part == ".." || part.size() > 255)
      return std::nullopt;
    Descriptor next(::openat(current.get(), part.constData(),
                             O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (!next)
      return std::nullopt;
    current = std::move(next);
    if (!safeRuntimeAncestor(current.get(), rootStatus.st_uid))
      return std::nullopt;
  }
  if (!privateDirectoryDescriptor(current.get()))
    return std::nullopt;
  struct statfs filesystem{};
  if (::fstatfs(current.get(), &filesystem) != 0 ||
      static_cast<unsigned long>(filesystem.f_type) !=
          static_cast<unsigned long>(TMPFS_MAGIC))
    return std::nullopt;

  if (::mkdirat(current.get(), runtimeBaseName, 0700) != 0 && errno != EEXIST)
    return std::nullopt;
  Descriptor base(::openat(current.get(), runtimeBaseName,
                           O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
  if (!privateDirectoryDescriptor(base.get()))
    return std::nullopt;
  struct stat runtimeStatus{};
  struct stat baseStatus{};
  if (::fstat(current.get(), &runtimeStatus) != 0 ||
      ::fstat(base.get(), &baseStatus) != 0 ||
      runtimeStatus.st_dev != baseStatus.st_dev)
    return std::nullopt;
  return RuntimeBase{.path = path + u'/' + QString::fromLatin1(runtimeBaseName),
                     .descriptor = std::move(base)};
}

[[nodiscard]] bool removeDirectoryContents(const int directory,
                                           const dev_t expectedDevice,
                                           const int depth,
                                           qsizetype &remainingEntries) {
  if (depth > 32 || remainingEntries < 1)
    return false;
  Descriptor duplicate(::fcntl(directory, F_DUPFD_CLOEXEC, 0));
  if (!duplicate)
    return false;
  DirectoryStream stream(::fdopendir(duplicate.release()));
  if (!stream.value)
    return false;

  errno = 0;
  while (const auto *entry = ::readdir(stream.value)) {
    if (std::strcmp(entry->d_name, ".") == 0 ||
        std::strcmp(entry->d_name, "..") == 0)
      continue;
    // Keep the top-level lease until every other entry has been safely
    // removed. A bounded/validation failure can then be retried on the next
    // adapter operation instead of stranding an unrecognizable directory.
    if (depth == 0 && std::strcmp(entry->d_name, ".lease") == 0)
      continue;
    if (--remainingEntries < 0)
      return false;
    struct stat before{};
    if (::fstatat(directory, entry->d_name, &before, AT_SYMLINK_NOFOLLOW) !=
            0 ||
        before.st_uid != ::geteuid() || before.st_dev != expectedDevice)
      return false;
    if (S_ISDIR(before.st_mode)) {
      Descriptor child(
          ::openat(directory, entry->d_name,
                   O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
      struct stat opened{};
      if (!child || ::fstat(child.get(), &opened) != 0 ||
          opened.st_dev != before.st_dev || opened.st_ino != before.st_ino ||
          opened.st_uid != ::geteuid() || (opened.st_mode & 0077) != 0 ||
          !removeDirectoryContents(child.get(), expectedDevice, depth + 1,
                                   remainingEntries))
        return false;
      struct stat current{};
      if (::fstatat(directory, entry->d_name, &current, AT_SYMLINK_NOFOLLOW) !=
              0 ||
          current.st_dev != opened.st_dev || current.st_ino != opened.st_ino ||
          ::unlinkat(directory, entry->d_name, AT_REMOVEDIR) != 0)
        return false;
    } else if (::unlinkat(directory, entry->d_name, 0) != 0) {
      return false;
    }
    errno = 0;
  }
  return errno == 0;
}

void removeStaleOperations(const RuntimeBase &base) {
  Descriptor duplicate(::fcntl(base.descriptor.get(), F_DUPFD_CLOEXEC, 0));
  if (!duplicate)
    return;
  DirectoryStream stream(::fdopendir(duplicate.release()));
  if (!stream.value)
    return;

  errno = 0;
  while (const auto *entry = ::readdir(stream.value)) {
    const QByteArrayView name(entry->d_name);
    if (!validOperationName(name))
      continue;
    Descriptor operation(
        ::openat(base.descriptor.get(), entry->d_name,
                 O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (!privateDirectoryDescriptor(operation.get()))
      continue;
    struct stat operationStatus{};
    if (::fstat(operation.get(), &operationStatus) != 0)
      continue;
    Descriptor lease(
        ::openat(operation.get(), ".lease", O_RDWR | O_NOFOLLOW | O_CLOEXEC));
    if (!privateLeaseDescriptor(lease.get()) ||
        ::flock(lease.get(), LOCK_EX | LOCK_NB) != 0)
      continue;

    qsizetype remainingEntries = 8192;
    if (!removeDirectoryContents(operation.get(), operationStatus.st_dev, 0,
                                 remainingEntries))
      continue;
    if (::unlinkat(operation.get(), ".lease", 0) != 0)
      continue;
    struct stat current{};
    if (::fstatat(base.descriptor.get(), entry->d_name, &current,
                  AT_SYMLINK_NOFOLLOW) != 0 ||
        current.st_dev != operationStatus.st_dev ||
        current.st_ino != operationStatus.st_ino)
      continue;
    ::unlinkat(base.descriptor.get(), entry->d_name, AT_REMOVEDIR);
  }
}

[[nodiscard]] std::unique_ptr<ExecutableIdentity>
inspectExecutable(const QString &path) {
  if (!pathTextIsSafe(path))
    return {};
  const QFileInfo file(path);
  if (file.isSymLink() || file.canonicalFilePath() != path)
    return {};

  const auto encoded = QFile::encodeName(path);
  struct stat status{};
  if (::lstat(encoded.constData(), &status) != 0 || !S_ISREG(status.st_mode) ||
      (status.st_mode & (S_IWGRP | S_IWOTH)) != 0 ||
      ::access(encoded.constData(), X_OK) != 0)
    return {};

  struct stat rootStatus{};
  if (::lstat("/", &rootStatus) != 0)
    return {};
  const auto effectiveUid = ::geteuid();
  const auto safeOwner = [effectiveUid,
                          systemUid = rootStatus.st_uid](uid_t owner) {
    return owner == effectiveUid || owner == systemUid;
  };
  if (!safeOwner(status.st_uid))
    return {};

  auto parent = QFileInfo(path).absolutePath();
  while (true) {
    struct stat directoryStatus{};
    const auto encodedParent = QFile::encodeName(parent);
    if (::lstat(encodedParent.constData(), &directoryStatus) != 0 ||
        !S_ISDIR(directoryStatus.st_mode) ||
        (directoryStatus.st_mode & (S_IWGRP | S_IWOTH)) != 0 ||
        !safeOwner(directoryStatus.st_uid))
      return {};
    if (parent == QStringLiteral("/"))
      break;
    const auto next = QFileInfo(parent).absolutePath();
    if (next == parent)
      return {};
    parent = next;
  }

  auto identity = std::make_unique<ExecutableIdentity>();
  identity->device = status.st_dev;
  identity->inode = status.st_ino;
  identity->owner = status.st_uid;
  identity->mode = status.st_mode;
  identity->size = status.st_size;
  identity->modified = status.st_mtim;
  identity->changed = status.st_ctim;
  return identity;
}

[[nodiscard]] bool safeDirectory(const QString &path) {
  const auto encoded = QFile::encodeName(path);
  struct stat status{};
  return ::lstat(encoded.constData(), &status) == 0 &&
         S_ISDIR(status.st_mode) && status.st_uid == ::geteuid() &&
         (status.st_mode & 0777) == 0700;
}

[[nodiscard]] bool makePrivateDirectory(const QString &path) {
  const auto encoded = QFile::encodeName(path);
  if (::mkdir(encoded.constData(), 0700) != 0 ||
      ::chmod(encoded.constData(), 0700) != 0)
    return false;
  return safeDirectory(path);
}

[[nodiscard]] bool writeAll(const int descriptor, QByteArrayView bytes) {
  qsizetype offset = 0;
  while (offset < bytes.size()) {
    const auto written = ::write(descriptor, bytes.data() + offset,
                                 size_t(bytes.size() - offset));
    if (written < 0) {
      if (errno == EINTR)
        continue;
      return false;
    }
    if (written == 0)
      return false;
    offset += written;
  }
  return true;
}

[[nodiscard]] bool writeSecretFile(const QString &path, QByteArrayView bytes) {
  const auto encoded = QFile::encodeName(path);
  const auto descriptor =
      ::open(encoded.constData(),
             O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (descriptor < 0)
    return false;
  const auto success = writeAll(descriptor, bytes) && ::fsync(descriptor) == 0;
  struct stat status{};
  const auto safe = ::fstat(descriptor, &status) == 0 &&
                    S_ISREG(status.st_mode) && status.st_uid == ::geteuid() &&
                    (status.st_mode & 0777) == 0600 &&
                    status.st_size == bytes.size();
  const auto closed = ::close(descriptor) == 0;
  return success && safe && closed;
}

[[nodiscard]] bool rewriteSecretFile(const QString &path,
                                     QByteArrayView bytes) {
  const auto encoded = QFile::encodeName(path);
  const auto descriptor =
      ::open(encoded.constData(), O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
  if (descriptor < 0)
    return false;
  struct stat status{};
  const auto safe = ::fstat(descriptor, &status) == 0 &&
                    S_ISREG(status.st_mode) && status.st_uid == ::geteuid() &&
                    (status.st_mode & 0777) == 0600 && status.st_nlink == 1;
  const auto success =
      safe && ::ftruncate(descriptor, 0) == 0 && writeAll(descriptor, bytes) &&
      ::fsync(descriptor) == 0 && ::fstat(descriptor, &status) == 0 &&
      S_ISREG(status.st_mode) && status.st_uid == ::geteuid() &&
      (status.st_mode & 0777) == 0600 && status.st_nlink == 1 &&
      status.st_size == bytes.size();
  const auto closed = ::close(descriptor) == 0;
  return success && closed;
}

[[nodiscard]] std::optional<QByteArray>
readSecretFile(const QString &path, const qsizetype maximumBytes) {
  const auto encoded = QFile::encodeName(path);
  struct stat before{};
  if (::lstat(encoded.constData(), &before) != 0 || !S_ISREG(before.st_mode) ||
      before.st_uid != ::geteuid() || (before.st_mode & 0777) != 0600 ||
      before.st_size < 1 || before.st_size > maximumBytes)
    return std::nullopt;

  const auto descriptor =
      ::open(encoded.constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (descriptor < 0)
    return std::nullopt;
  struct stat opened{};
  if (::fstat(descriptor, &opened) != 0 || opened.st_dev != before.st_dev ||
      opened.st_ino != before.st_ino || opened.st_uid != before.st_uid ||
      opened.st_mode != before.st_mode || opened.st_size != before.st_size) {
    ::close(descriptor);
    return std::nullopt;
  }

  QByteArray bytes;
  bytes.resize(qsizetype(opened.st_size));
  qsizetype offset = 0;
  while (offset < bytes.size()) {
    const auto count = ::read(descriptor, bytes.data() + offset,
                              size_t(bytes.size() - offset));
    if (count < 0) {
      if (errno == EINTR)
        continue;
      offset = -1;
      break;
    }
    if (count == 0)
      break;
    offset += count;
  }
  struct stat after{};
  const auto stable =
      ::fstat(descriptor, &after) == 0 && after.st_dev == opened.st_dev &&
      after.st_ino == opened.st_ino && after.st_uid == opened.st_uid &&
      after.st_mode == opened.st_mode && after.st_size == opened.st_size &&
      after.st_mtim.tv_sec == opened.st_mtim.tv_sec &&
      after.st_mtim.tv_nsec == opened.st_mtim.tv_nsec &&
      after.st_ctim.tv_sec == opened.st_ctim.tv_sec &&
      after.st_ctim.tv_nsec == opened.st_ctim.tv_nsec;
  ::close(descriptor);
  if (offset != bytes.size() || !stable) {
    wipe(bytes);
    return std::nullopt;
  }
  return bytes;
}

[[nodiscard]] bool safeTextValue(const QString &value,
                                 const qsizetype maximumCharacters,
                                 const bool mayBeEmpty) {
  if ((!mayBeEmpty && value.isEmpty()) || value.size() > maximumCharacters ||
      QString::fromUtf8(value.toUtf8()) != value)
    return false;
  for (const auto character : value) {
    if (character.isNull() || character.category() == QChar::Other_Control ||
        character.category() == QChar::Separator_Line ||
        character.category() == QChar::Separator_Paragraph)
      return false;
  }
  return true;
}

[[nodiscard]] bool validAppleId(const QString &appleId) {
  if (appleId != appleId.trimmed() || !safeTextValue(appleId, 254, false) ||
      appleId.count(u'@') != 1)
    return false;
  const auto separator = appleId.indexOf(u'@');
  return separator > 0 && separator + 1 < appleId.size() &&
         !appleId.contains(u'[') && !appleId.contains(u']') &&
         !appleId.contains(u'=');
}

[[nodiscard]] bool validPassword(const QByteArray &password) {
  if (password.isEmpty() || password.size() > 1024 || password.contains('\0') ||
      password.contains('\r') || password.contains('\n'))
    return false;
  const auto decoded = QString::fromUtf8(password);
  return decoded.toUtf8() == password && safeTextValue(decoded, 1024, false);
}

[[nodiscard]] bool validObscuredPassword(const QString &value) {
  static const QRegularExpression pattern(
      QStringLiteral("\\A[A-Za-z0-9_-]{16,4096}\\z"));
  return pattern.match(value).hasMatch();
}

[[nodiscard]] std::optional<ParsedConfig>
parseConfig(const QByteArray &bytes, const bool requireAuthenticated,
            const bool requirePassword,
            const bool allowEmptyAuthenticationSession = false) {
  if (bytes.isEmpty() || bytes.contains('\0') ||
      QString::fromUtf8(bytes).toUtf8() != bytes)
    return std::nullopt;
  auto text = QString::fromUtf8(bytes);
  text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  if (text.contains(u'\r') || !text.endsWith(u'\n'))
    return std::nullopt;

  const auto lines = text.split(u'\n', Qt::KeepEmptyParts);
  if (lines.size() < 6 || lines.size() > 32 ||
      lines.front() != QStringLiteral("[hsd-icloud]"))
    return std::nullopt;
  static const QSet<QString> allowedKeys{
      QStringLiteral("type"),          QStringLiteral("service"),
      QStringLiteral("apple_id"),      QStringLiteral("password"),
      QStringLiteral("trust_token"),   QStringLiteral("cookies"),
      QStringLiteral("_auth_session"), QStringLiteral("client_id"),
      QStringLiteral("encoding"),
  };
  QHash<QString, QString> values;
  for (qsizetype index = 1; index + 1 < lines.size(); ++index) {
    const auto &line = lines[index];
    if (line.isEmpty())
      continue;
    if (line.size() > 256 * 1024 || line.startsWith(u'[') ||
        line.startsWith(u'#') || line.startsWith(u';'))
      return std::nullopt;
    const auto separator = line.indexOf(u'=');
    if (separator <= 0)
      return std::nullopt;
    const auto key = line.first(separator).trimmed();
    const auto value = line.sliced(separator + 1).trimmed();
    if (!allowedKeys.contains(key) || values.contains(key) ||
        !safeTextValue(value, 256 * 1024, true))
      return std::nullopt;
    values.insert(key, value);
  }
  if (lines.back() != QString{})
    return std::nullopt;
  const auto appleId = values.value(QStringLiteral("apple_id"));
  if (values.value(QStringLiteral("type")) != QStringLiteral("iclouddrive") ||
      values.value(QStringLiteral("service")) != QStringLiteral("drive") ||
      !validAppleId(appleId))
    return std::nullopt;
  const auto hasPassword = values.contains(QStringLiteral("password"));
  if (hasPassword != requirePassword ||
      (hasPassword &&
       !validObscuredPassword(values.value(QStringLiteral("password")))) ||
      (values.contains(QStringLiteral("_auth_session")) &&
       (!allowEmptyAuthenticationSession ||
        !values.value(QStringLiteral("_auth_session")).isEmpty())))
    return std::nullopt;
  if (requireAuthenticated &&
      (values.value(QStringLiteral("trust_token")).isEmpty() ||
       values.value(QStringLiteral("cookies")).isEmpty()))
    return std::nullopt;
  return ParsedConfig{.appleId = appleId};
}

// rclone's obscured value is reversible and therefore remains the user's
// primary Apple Account password.  It is needed only while reconnecting.  A
// successfully authenticated session must be proved usable after this field
// (and rclone's transient 2FA state) have been removed.
[[nodiscard]] std::optional<QByteArray>
passwordlessAuthenticatedConfig(const QByteArray &bytes,
                                const qsizetype maximumBytes) {
  if (!parseConfig(bytes, true, true, true))
    return std::nullopt;

  QByteArray sanitized;
  sanitized.reserve(bytes.size());
  qsizetype offset = 0;
  while (offset < bytes.size()) {
    const auto newline = bytes.indexOf('\n', offset);
    if (newline < 0) {
      wipe(sanitized);
      return std::nullopt;
    }
    const QByteArrayView line(bytes.constData() + offset, newline - offset);
    const auto separator = line.indexOf('=');
    const auto key = separator > 0 ? QByteArray(line.first(separator)).trimmed()
                                   : QByteArray{};
    if (key != QByteArrayLiteral("password") &&
        key != QByteArrayLiteral("_auth_session")) {
      sanitized.append(line.data(), line.size());
      sanitized.append('\n');
    }
    offset = newline + 1;
  }
  if (sanitized.size() > maximumBytes || !parseConfig(sanitized, true, false)) {
    wipe(sanitized);
    return std::nullopt;
  }
  return sanitized;
}

[[nodiscard]] bool validVersionOutput(QByteArray bytes) {
  if (bytes.isEmpty() || QString::fromUtf8(bytes).toUtf8() != bytes)
    return false;
  bytes.replace("\r\n", "\n");
  if (bytes.contains('\r') || !bytes.endsWith('\n'))
    return false;
  bytes.chop(1);
  const auto lines = QString::fromUtf8(bytes).split(u'\n', Qt::KeepEmptyParts);
  if (lines.size() < 2 || lines.size() > 16 ||
      lines.front() != QStringLiteral("rclone v1.75.1"))
    return false;
  static const QSet<QString> allowedFields{
      QStringLiteral("os/version"), QStringLiteral("os/kernel"),
      QStringLiteral("os/type"),    QStringLiteral("os/arch"),
      QStringLiteral("go/version"), QStringLiteral("go/linking"),
      QStringLiteral("go/tags"),
  };
  QSet<QString> seen;
  for (qsizetype index = 1; index < lines.size(); ++index) {
    const auto &line = lines[index];
    if (!line.startsWith(QStringLiteral("- ")) || line.size() > 512)
      return false;
    const auto separator = line.indexOf(QStringLiteral(": "), 2);
    if (separator < 3)
      return false;
    const auto key = line.sliced(2, separator - 2);
    const auto value = line.sliced(separator + 2);
    if (!allowedFields.contains(key) || seen.contains(key) ||
        !safeTextValue(value, 480, false))
      return false;
    seen.insert(key);
  }
  return seen.contains(QStringLiteral("os/type")) &&
         seen.contains(QStringLiteral("os/arch")) &&
         seen.contains(QStringLiteral("go/version"));
}

[[nodiscard]] ICloudDriveError
classifyDiagnostic(const QByteArray &standardOutput,
                   const QByteArray &standardError) {
  const auto text =
      QString::fromUtf8(standardOutput + '\n' + standardError).toLower();
  if (text.contains(QStringLiteral("missing pcs cookies")) ||
      text.contains(QStringLiteral("x-apple-webauth-token")) ||
      text.contains(QStringLiteral("requestpcs")) ||
      text.contains(QStringLiteral("access icloud data on the web")))
    return ICloudDriveError::AdpWebApprovalRequired;
  if (text.contains(QStringLiteral("terms and conditions")) ||
      text.contains(QStringLiteral("accept the terms")) ||
      text.contains(QStringLiteral("terms of service")) ||
      text.contains(QStringLiteral("agreement pending")))
    return ICloudDriveError::TermsRequired;
  if (text.contains(QStringLiteral("security key")) ||
      text.contains(QStringLiteral("webauthn")) ||
      text.contains(QStringLiteral("fido")))
    return ICloudDriveError::SecurityKeyUnsupported;
  if (text.contains(QStringLiteral("too many requests")) ||
      text.contains(QStringLiteral("rate limit")) ||
      text.contains(QStringLiteral("http 429")) ||
      text.contains(QStringLiteral("status code 429")))
    return ICloudDriveError::RateLimited;
  if (text.contains(QStringLiteral("trust token expired")) ||
      text.contains(QStringLiteral("please reauth")) ||
      text.contains(QStringLiteral("reauthenticate")) ||
      text.contains(QStringLiteral("config reconnect")))
    return ICloudDriveError::ReconnectRequired;
  if (text.contains(QStringLiteral("invalid password")) ||
      text.contains(QStringLiteral("invalid credentials")) ||
      text.contains(QStringLiteral("authentication failed")) ||
      text.contains(QStringLiteral("failed to authenticate")) ||
      text.contains(QStringLiteral("status code 401")) ||
      text.contains(QStringLiteral("status code 403")))
    return ICloudDriveError::AuthenticationFailed;
  return ICloudDriveError::ProtocolError;
}

[[nodiscard]] QString rootBinding(const QString &appleId) {
  const auto normalized = appleId.trimmed().toCaseFolded().toUtf8();
  return QString::fromLatin1(
      QCryptographicHash::hash(normalized, QCryptographicHash::Sha256).toHex());
}

void wipe(QByteArray &bytes) {
  if (!bytes.isEmpty()) {
    bytes.detach();
    bytes.fill('\0');
    bytes.clear();
    bytes.squeeze();
  }
}

struct WipedByteArray final {
  explicit WipedByteArray(QByteArray &&selectedBytes)
      : bytes(std::move(selectedBytes)) {}
  ~WipedByteArray() { wipe(bytes); }

  WipedByteArray(const WipedByteArray &) = delete;
  WipedByteArray &operator=(const WipedByteArray &) = delete;

  QByteArray bytes;
};

} // namespace

struct ICloudDriveAdapter::Private final {
  enum class Stage : quint8 { Idle, Version, Obscure, Reconnect, Probe };
  enum class Operation : quint8 { None, Begin, Check };

  explicit Private(ICloudDriveAdapter *owner, Options selectedOptions)
      : q(owner), options(std::move(selectedOptions)),
        timer(new QTimer(owner)) {
    options.versionTimeoutMs = qBound(1, options.versionTimeoutMs, 30000);
    options.obscureTimeoutMs = qBound(1, options.obscureTimeoutMs, 30000);
    options.authenticationTimeoutMs =
        qBound(1, options.authenticationTimeoutMs, 300000);
    options.probeTimeoutMs = qBound(1, options.probeTimeoutMs, 60000);
    options.maximumOutputBytes = qBound(
        qsizetype(256), options.maximumOutputBytes, qsizetype(512 * 1024));
    options.maximumStateBytes = qBound(
        qsizetype(1024), options.maximumStateBytes, qsizetype(16 * 1024));
    timer->setSingleShot(true);
    QObject::connect(timer, &QTimer::timeout, owner,
                     [this] { fail(ICloudDriveError::TimedOut); });

    const auto explicitlySelected = !options.executablePath.isEmpty();
    executablePath = QDir::cleanPath(
        explicitlySelected ? options.executablePath
                           : QString::fromLatin1(productionExecutable));
  }

  ~Private() {
    ++generation;
    stage = Stage::Idle;
    timer->stop();
    releaseProcess(true);
    for (auto *child :
         q->findChildren<QProcess *>(QString{}, Qt::FindDirectChildrenOnly)) {
      child->disconnect();
      if (child->state() != QProcess::NotRunning) {
        const auto pid = child->processId();
        if (pid > 1)
          ::kill(-pid_t(pid), SIGKILL);
        child->kill();
        child->waitForFinished(1000);
      }
      delete child;
    }
    clearOperation();
  }

  [[nodiscard]] bool executableStillQualified() const {
    if (!executableIdentity)
      return false;
    const auto current = inspectExecutable(executablePath);
    return current && *current == *executableIdentity;
  }

  [[nodiscard]] ICloudDriveAvailability availability() const {
    if (stage != Stage::Idle && !executableStillQualified())
      return {.available = false, .error = ICloudDriveError::ExecutableChanged};
    if (!inspectExecutable(executablePath))
      return {.available = false,
              .error = QFileInfo::exists(executablePath)
                           ? ICloudDriveError::UnsafeExecutable
                           : ICloudDriveError::CompanionUnavailable};
    return {.available = true, .error = ICloudDriveError::None};
  }

  [[nodiscard]] bool pinExecutable() {
    auto current = inspectExecutable(executablePath);
    if (!current)
      return false;
    executableIdentity = std::move(current);
    qualifiedVersion.clear();
    return true;
  }

  [[nodiscard]] ICloudDriveError unavailableError() const {
    return QFileInfo::exists(executablePath)
               ? ICloudDriveError::UnsafeExecutable
               : ICloudDriveError::CompanionUnavailable;
  }

  [[nodiscard]] bool prepareDirectory() {
    auto base = runtimeBase();
    if (!base)
      return false;
    removeStaleOperations(*base);
    operationDirectory = std::make_unique<QTemporaryDir>(
        base->path + QStringLiteral("/operation-XXXXXX"));
    if (!operationDirectory->isValid())
      return false;
    operationDirectory->setAutoRemove(true);
    const auto root = operationDirectory->path();
    const auto encodedRoot = QFile::encodeName(root);
    if (::chmod(encodedRoot.constData(), 0700) != 0 || !safeDirectory(root))
      return false;
    const auto leaf = QFileInfo(root).fileName().toUtf8();
    if (!validOperationName(leaf))
      return false;
    Descriptor operation(
        ::openat(base->descriptor.get(), leaf.constData(),
                 O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (!privateDirectoryDescriptor(operation.get()))
      return false;
    Descriptor lease(
        ::openat(operation.get(), ".lease",
                 O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (!privateLeaseDescriptor(lease.get()) ||
        ::flock(lease.get(), LOCK_EX | LOCK_NB) != 0)
      return false;
    operationLease = lease.release();
    configDirectory = root + QStringLiteral("/config");
    cacheDirectory = root + QStringLiteral("/cache");
    homeDirectory = root + QStringLiteral("/home");
    xdgConfigDirectory = root + QStringLiteral("/xdg-config");
    xdgDataDirectory = root + QStringLiteral("/xdg-data");
    xdgStateDirectory = root + QStringLiteral("/xdg-state");
    temporaryDirectory = root + QStringLiteral("/tmp");
    for (const auto &directory :
         {configDirectory, cacheDirectory, homeDirectory, xdgConfigDirectory,
          xdgDataDirectory, xdgStateDirectory, temporaryDirectory}) {
      if (!makePrivateDirectory(directory))
        return false;
    }
    configPath = configDirectory + QStringLiteral("/rclone.conf");
    return true;
  }

  void releaseOperationDirectory() {
    operationDirectory.reset();
    if (operationLease >= 0) {
      ::close(operationLease);
      operationLease = -1;
    }
  }

  [[nodiscard]] QProcessEnvironment processEnvironment() const {
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin"));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("HOME"), homeDirectory);
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"), xdgConfigDirectory);
    environment.insert(QStringLiteral("XDG_CACHE_HOME"), cacheDirectory);
    environment.insert(QStringLiteral("XDG_DATA_HOME"), xdgDataDirectory);
    environment.insert(QStringLiteral("XDG_STATE_HOME"), xdgStateDirectory);
    environment.insert(QStringLiteral("TMPDIR"), temporaryDirectory);
    return environment;
  }

  [[nodiscard]] QStringList command(QStringList arguments) const {
    arguments.append(QStringLiteral("--config"));
    arguments.append(configPath);
    arguments.append(QStringLiteral("--cache-dir"));
    arguments.append(cacheDirectory);
    arguments.append(QStringLiteral("--ask-password=false"));
    arguments.append(QStringLiteral("--color=NEVER"));
    return arguments;
  }

  void begin(QString selectedAppleId, QByteArray selectedPassword) {
    cancel();
    operation = Operation::Begin;
    stage = Stage::Version;
    if (!pinExecutable()) {
      scheduleFailure(unavailableError());
      wipe(selectedPassword);
      return;
    }
    if (!validAppleId(selectedAppleId) || !validPassword(selectedPassword)) {
      scheduleFailure(ICloudDriveError::InvalidInput);
      wipe(selectedPassword);
      return;
    }
    if (!prepareDirectory()) {
      scheduleFailure(ICloudDriveError::ProtocolError);
      wipe(selectedPassword);
      return;
    }
    appleId = std::move(selectedAppleId);
    password = std::move(selectedPassword);
    password.detach();
    start(Stage::Version, command({QStringLiteral("version")}),
          options.versionTimeoutMs);
  }

  void check(QByteArray selectedState) {
    cancel();
    operation = Operation::Check;
    stage = Stage::Version;
    if (!pinExecutable()) {
      scheduleFailure(unavailableError());
      wipe(selectedState);
      return;
    }
    if (selectedState.size() > options.maximumStateBytes) {
      scheduleFailure(ICloudDriveError::InvalidState);
      wipe(selectedState);
      return;
    }
    const auto parsed = parseConfig(selectedState, true, false);
    if (!parsed) {
      scheduleFailure(ICloudDriveError::InvalidState);
      wipe(selectedState);
      return;
    }
    if (!prepareDirectory()) {
      scheduleFailure(ICloudDriveError::InvalidState);
      wipe(selectedState);
      return;
    }
    appleId = parsed->appleId;
    // The executable's exact version is not trusted yet. Keep the protected
    // session only in this bounded, wiped member until version qualification
    // succeeds; in particular, do not expose it through --config to a
    // wrong-version executable during its version probe.
    pendingState = std::move(selectedState);
    pendingState.detach();
    start(Stage::Version, command({QStringLiteral("version")}),
          options.versionTimeoutMs);
  }

  void scheduleFailure(const ICloudDriveError error) {
    const auto selectedGeneration = generation;
    QTimer::singleShot(0, q, [this, selectedGeneration, error] {
      if (selectedGeneration == generation && stage != Stage::Idle)
        fail(error);
    });
  }

  void start(const Stage selectedStage, const QStringList &arguments,
             const int timeoutMs) {
    stage = selectedStage;
    wipe(standardOutput);
    wipe(standardError);
    challenge.reset();
    if (!executableStillQualified()) {
      fail(ICloudDriveError::ExecutableChanged);
      return;
    }

    auto *startedProcess = new QProcess(q);
    process = startedProcess;
    const auto selectedGeneration = generation;
    startedProcess->setProgram(executablePath);
    startedProcess->setArguments(arguments);
    startedProcess->setWorkingDirectory(operationDirectory->path());
    startedProcess->setProcessChannelMode(QProcess::SeparateChannels);
    startedProcess->setProcessEnvironment(processEnvironment());
    startedProcess->setUnixProcessParameters(
        QProcess::UnixProcessFlag::CloseFileDescriptors |
        QProcess::UnixProcessFlag::DisableCoreDumps);
    const auto parentPid = ::getpid();
    startedProcess->setChildProcessModifier([startedProcess, parentPid] {
      ::umask(S_IRWXG | S_IRWXO);
      if (::setpgid(0, 0) != 0 || ::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 ||
          ::getppid() != parentPid)
        startedProcess->failChildProcessModifier(
            "iCloud Drive adapter lifetime");
    });
    QObject::connect(startedProcess, &QProcess::started, q,
                     [this, startedProcess, selectedGeneration] {
                       if (selectedGeneration != generation ||
                           process != startedProcess || stage == Stage::Idle)
                         return;
                       processGroupId = startedProcess->processId();
                       if (stage != Stage::Obscure)
                         return;
                       const auto expected = password.size() + 1;
                       QByteArray input = password;
                       input.append('\n');
                       const auto written = startedProcess->write(input);
                       startedProcess->closeWriteChannel();
                       wipe(input);
                       wipe(password);
                       if (written != expected)
                         fail(ICloudDriveError::ProtocolError);
                     });
    QObject::connect(startedProcess, &QProcess::readyReadStandardOutput, q,
                     [this, startedProcess, selectedGeneration] {
                       readOutput(startedProcess, selectedGeneration, true);
                     });
    QObject::connect(startedProcess, &QProcess::readyReadStandardError, q,
                     [this, startedProcess, selectedGeneration] {
                       readOutput(startedProcess, selectedGeneration, false);
                     });
    QObject::connect(startedProcess, &QProcess::errorOccurred, q,
                     [this, startedProcess,
                      selectedGeneration](const QProcess::ProcessError error) {
                       if (selectedGeneration != generation ||
                           process != startedProcess || stage == Stage::Idle)
                         return;
                       if (error == QProcess::FailedToStart)
                         fail(ICloudDriveError::CompanionUnavailable);
                     });
    QObject::connect(
        startedProcess, &QProcess::finished, q,
        [this, startedProcess, selectedGeneration](
            const int exitCode, const QProcess::ExitStatus exitStatus) {
          processFinished(startedProcess, selectedGeneration, exitCode,
                          exitStatus);
        });
    const auto mode =
        selectedStage == Stage::Obscure || selectedStage == Stage::Reconnect
            ? QIODevice::ReadWrite
            : QIODevice::ReadOnly;
    startedProcess->start(mode);
    timer->start(timeoutMs);
  }

  void readOutput(QProcess *selectedProcess, const quint64 selectedGeneration,
                  const bool stdoutChannel) {
    if (selectedGeneration != generation || process != selectedProcess ||
        stage == Stage::Idle)
      return;
    auto &destination = stdoutChannel ? standardOutput : standardError;
    selectedProcess->setReadChannel(stdoutChannel ? QProcess::StandardOutput
                                                  : QProcess::StandardError);
    const auto remaining = options.maximumOutputBytes - standardOutput.size() -
                           standardError.size();
    destination.append(
        selectedProcess->read(std::max<qsizetype>(1, remaining + 1)));
    if (standardOutput.size() + standardError.size() >
        options.maximumOutputBytes) {
      fail(ICloudDriveError::InvalidResponse);
      return;
    }
    if (stage == Stage::Reconnect)
      inspectPrompt();
  }

  void inspectPrompt() {
    if (challenge || stage != Stage::Reconnect)
      return;
    const auto combined = standardOutput + standardError;
    const auto eitherEndsWith = [this](const QByteArrayView suffix) {
      return standardOutput.endsWith(suffix) || standardError.endsWith(suffix);
    };
    if (eitherEndsWith("config_2fa_phone> ")) {
      fail(ICloudDriveError::UnsupportedChallenge);
      return;
    }
    ICloudDriveChallenge emitted;
    if (eitherEndsWith("config_2fa> ")) {
      emitted.kind = ICloudDriveChallengeKind::TwoFactor;
      emitted.smsAlternativeAvailable = true;
    } else if (eitherEndsWith("config_2fa_sms> ")) {
      emitted.kind = ICloudDriveChallengeKind::Sms;
    } else {
      const auto classified = classifyDiagnostic({}, combined);
      if (classified == ICloudDriveError::AdpWebApprovalRequired ||
          classified == ICloudDriveError::TermsRequired ||
          classified == ICloudDriveError::SecurityKeyUnsupported ||
          classified == ICloudDriveError::RateLimited) {
        fail(classified);
        return;
      }
      if (eitherEndsWith("> "))
        fail(ICloudDriveError::UnsupportedChallenge);
      return;
    }
    challenge = emitted.kind;
    wipe(standardOutput);
    wipe(standardError);
    emit q->challengeRequested(emitted);
  }

  void submitChallenge(const ICloudDriveChallengeKind kind,
                       const QString &response) {
    if (stage != Stage::Reconnect || !process || !challenge) {
      if (stage != Stage::Idle)
        fail(ICloudDriveError::InvalidInput);
      return;
    }
    QByteArray input;
    if (kind == ICloudDriveChallengeKind::Sms &&
        *challenge == ICloudDriveChallengeKind::TwoFactor &&
        response.isEmpty()) {
      input = QByteArrayLiteral("sms\n");
    } else if ((kind == ICloudDriveChallengeKind::TwoFactor &&
                *challenge == ICloudDriveChallengeKind::TwoFactor) ||
               (kind == ICloudDriveChallengeKind::Sms &&
                *challenge == ICloudDriveChallengeKind::Sms)) {
      static const QRegularExpression codePattern(
          QStringLiteral("\\A[0-9]{6}\\z"));
      if (!codePattern.match(response).hasMatch()) {
        fail(ICloudDriveError::InvalidInput);
        return;
      }
      input = response.toLatin1() + '\n';
    } else {
      fail(ICloudDriveError::InvalidInput);
      return;
    }

    challenge.reset();
    wipe(standardOutput);
    wipe(standardError);
    const auto expected = input.size();
    const auto written = process->write(input);
    wipe(input);
    if (written != expected) {
      fail(ICloudDriveError::ProtocolError);
      return;
    }
    timer->start(options.authenticationTimeoutMs);
  }

  void processFinished(QProcess *selectedProcess,
                       const quint64 selectedGeneration, const int exitCode,
                       const QProcess::ExitStatus exitStatus) {
    if (selectedGeneration != generation || process != selectedProcess ||
        stage == Stage::Idle)
      return;
    readOutput(selectedProcess, selectedGeneration, true);
    if (process != selectedProcess)
      return;
    readOutput(selectedProcess, selectedGeneration, false);
    if (process != selectedProcess)
      return;

    timer->stop();
    const auto completedStage = stage;
    WipedByteArray capturedOutput(std::move(standardOutput));
    WipedByteArray capturedError(std::move(standardError));
    releaseProcess();
    if (!executableStillQualified()) {
      fail(ICloudDriveError::ExecutableChanged);
      return;
    }
    if (exitStatus != QProcess::NormalExit) {
      fail(ICloudDriveError::ProtocolError);
      return;
    }

    if (completedStage == Stage::Version) {
      if (exitCode != 0) {
        fail(ICloudDriveError::CompanionUnavailable);
        return;
      }
      if (!capturedError.bytes.isEmpty() ||
          !validVersionOutput(capturedOutput.bytes)) {
        fail(ICloudDriveError::UnsupportedVersion);
        return;
      }
      qualifiedVersion = QString::fromLatin1(supportedVersion);
      if (operation == Operation::Begin)
        start(Stage::Obscure,
              command({QStringLiteral("obscure"), QStringLiteral("-")}),
              options.obscureTimeoutMs);
      else {
        const auto stateAccepted = !pendingState.isEmpty() &&
                                   writeSecretFile(configPath, pendingState);
        wipe(pendingState);
        if (!stateAccepted) {
          fail(ICloudDriveError::InvalidState);
          return;
        }
        startProbe();
      }
      return;
    }

    if (completedStage == Stage::Obscure) {
      if (exitCode != 0 || !capturedError.bytes.isEmpty()) {
        fail(classifyDiagnostic(capturedOutput.bytes, capturedError.bytes));
        return;
      }
      auto obscured = capturedOutput.bytes;
      obscured.replace("\r\n", "\n");
      if (!obscured.endsWith('\n') || obscured.count('\n') != 1) {
        fail(ICloudDriveError::InvalidResponse);
        return;
      }
      obscured.chop(1);
      if (!validObscuredPassword(QString::fromLatin1(obscured))) {
        fail(ICloudDriveError::InvalidResponse);
        return;
      }
      auto config = QByteArrayLiteral("[hsd-icloud]\n"
                                      "type = iclouddrive\n"
                                      "service = drive\n"
                                      "apple_id = ") +
                    appleId.toUtf8() + QByteArrayLiteral("\npassword = ") +
                    obscured + '\n';
      wipe(obscured);
      const auto configAccepted =
          config.size() <= options.maximumStateBytes &&
          parseConfig(config, false, true).has_value() &&
          writeSecretFile(configPath, config);
      wipe(config);
      if (!configAccepted) {
        fail(ICloudDriveError::InvalidState);
        return;
      }
      start(Stage::Reconnect,
            command({QStringLiteral("config"), QStringLiteral("reconnect"),
                     QString::fromLatin1(remoteName)}),
            options.authenticationTimeoutMs);
      return;
    }

    if (completedStage == Stage::Reconnect) {
      if (exitCode != 0) {
        fail(classifyDiagnostic(capturedOutput.bytes, capturedError.bytes));
        return;
      }
      auto state = readSecretFile(configPath, options.maximumStateBytes);
      const auto parsed =
          state ? parseConfig(*state, true, true, true) : std::nullopt;
      if (!parsed || parsed->appleId != appleId) {
        if (state)
          wipe(*state);
        fail(ICloudDriveError::InvalidState);
        return;
      }
      auto sanitized =
          passwordlessAuthenticatedConfig(*state, options.maximumStateBytes);
      wipe(*state);
      if (!sanitized || !rewriteSecretFile(configPath, *sanitized)) {
        if (sanitized)
          wipe(*sanitized);
        fail(ICloudDriveError::InvalidState);
        return;
      }
      wipe(*sanitized);
      startProbe();
      return;
    }

    if (completedStage != Stage::Probe) {
      fail(ICloudDriveError::ProtocolError);
      return;
    }
    if (exitCode != 0) {
      fail(classifyDiagnostic(capturedOutput.bytes, capturedError.bytes));
      return;
    }
    if (!capturedError.bytes.isEmpty()) {
      fail(ICloudDriveError::InvalidResponse);
      return;
    }
    const auto metadata = Components::parseStrictJsonObject(
        capturedOutput.bytes, {options.maximumOutputBytes, 32});
    if (!metadata ||
        !metadata.value->value(QStringLiteral("Name")).isString() ||
        metadata.value->value(QStringLiteral("Name")).toString() !=
            QStringLiteral("hsd-icloud") ||
        !metadata.value->value(QStringLiteral("Root")).isString() ||
        !metadata.value->value(QStringLiteral("Root")).toString().isEmpty() ||
        !metadata.value->value(QStringLiteral("Features")).isObject()) {
      fail(ICloudDriveError::InvalidResponse);
      return;
    }
    auto state = readSecretFile(configPath, options.maximumStateBytes);
    const auto parsed = state ? parseConfig(*state, true, false) : std::nullopt;
    if (!parsed || parsed->appleId != appleId) {
      if (state)
        wipe(*state);
      fail(ICloudDriveError::InvalidState);
      return;
    }

    ICloudDriveResult result;
    result.version = qualifiedVersion;
    result.rootBinding = rootBinding(parsed->appleId);
    result.rootLabel = QStringLiteral("iCloud Drive");
    result.protectedConfigState = std::move(*state);
    stage = Stage::Idle;
    operation = Operation::None;
    wipe(standardOutput);
    wipe(standardError);
    appleId.clear();
    releaseOperationDirectory();
    emit q->completed(result);
    wipe(result.protectedConfigState);
  }

  void startProbe() {
    start(Stage::Probe,
          command({QStringLiteral("backend"), QStringLiteral("features"),
                   QString::fromLatin1(remoteName), QStringLiteral("--json")}),
          options.probeTimeoutMs);
  }

  void fail(const ICloudDriveError error) {
    if (stage == Stage::Idle)
      return;
    ++generation;
    stage = Stage::Idle;
    timer->stop();
    releaseProcess();
    clearOperation();
    emit q->failed(error);
  }

  void cancel() {
    ++generation;
    stage = Stage::Idle;
    timer->stop();
    releaseProcess();
    clearOperation();
  }

  void clearOperation() {
    operation = Operation::None;
    challenge.reset();
    wipe(password);
    wipe(pendingState);
    appleId.clear();
    wipe(standardOutput);
    wipe(standardError);
    configPath.clear();
    configDirectory.clear();
    cacheDirectory.clear();
    homeDirectory.clear();
    xdgConfigDirectory.clear();
    xdgDataDirectory.clear();
    xdgStateDirectory.clear();
    temporaryDirectory.clear();
    releaseOperationDirectory();
  }

  void releaseProcess(const bool waitForExit = false) {
    auto *released = std::exchange(process, nullptr);
    auto releasedGroup = std::exchange(processGroupId, 0);
    if (releasedGroup <= 1 && released &&
        released->state() != QProcess::NotRunning)
      releasedGroup = released->processId();
    if (releasedGroup > 1)
      ::kill(-pid_t(releasedGroup), SIGKILL);
    if (!released)
      return;
    released->disconnect(q);
    if (released->state() != QProcess::NotRunning) {
      released->kill();
      if (waitForExit)
        released->waitForFinished(1000);
    }
    if (waitForExit || released->state() == QProcess::NotRunning) {
      if (waitForExit)
        delete released;
      else
        released->deleteLater();
      return;
    }
    QObject::connect(released,
                     qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
                     released, &QObject::deleteLater);
  }

  ICloudDriveAdapter *q = nullptr;
  Options options;
  QTimer *timer = nullptr;
  QString executablePath;
  std::unique_ptr<ExecutableIdentity> executableIdentity;
  QString qualifiedVersion;
  QProcess *process = nullptr;
  qint64 processGroupId = 0;
  Stage stage = Stage::Idle;
  Operation operation = Operation::None;
  quint64 generation = 0;
  QByteArray standardOutput;
  QByteArray standardError;
  QString appleId;
  QByteArray password;
  QByteArray pendingState;
  std::optional<ICloudDriveChallengeKind> challenge;
  std::unique_ptr<QTemporaryDir> operationDirectory;
  int operationLease = -1;
  QString configPath;
  QString configDirectory;
  QString cacheDirectory;
  QString homeDirectory;
  QString xdgConfigDirectory;
  QString xdgDataDirectory;
  QString xdgStateDirectory;
  QString temporaryDirectory;
};

ICloudDriveAdapter::ICloudDriveAdapter(QObject *parent)
    : ICloudDriveAdapter(Options{}, parent) {}

ICloudDriveAdapter::ICloudDriveAdapter(const QString &executablePath,
                                       QObject *parent)
    : ICloudDriveAdapter(Options{.executablePath = executablePath}, parent) {}

ICloudDriveAdapter::ICloudDriveAdapter(Options options, QObject *parent)
    : QObject(parent), d_(std::make_unique<Private>(this, std::move(options))) {
  qRegisterMetaType<ICloudDriveError>();
  qRegisterMetaType<ICloudDriveChallengeKind>();
  qRegisterMetaType<ICloudDriveChallenge>();
  qRegisterMetaType<ICloudDriveAvailability>();
  qRegisterMetaType<ICloudDriveResult>();
}

ICloudDriveAdapter::~ICloudDriveAdapter() = default;

ICloudDriveAvailability ICloudDriveAdapter::availability() const {
  return d_->availability();
}

QString ICloudDriveAdapter::qualifiedVersion() const {
  return d_->executableStillQualified() ? d_->qualifiedVersion : QString{};
}

bool ICloudDriveAdapter::busy() const {
  return d_->stage != Private::Stage::Idle;
}

void ICloudDriveAdapter::begin(QString appleId, QByteArray password) {
  d_->begin(std::move(appleId), std::move(password));
}

void ICloudDriveAdapter::check(QByteArray protectedConfigState) {
  d_->check(std::move(protectedConfigState));
}

void ICloudDriveAdapter::submitChallenge(const ICloudDriveChallengeKind kind,
                                         const QString &response) {
  d_->submitChallenge(kind, response);
}

void ICloudDriveAdapter::cancel() { d_->cancel(); }

} // namespace HyprShelld
