#include "email_storage.h"
#include "outbound_message.h"
#include "camel_imap_adapter.h"
#include "email_attachment.h"
#include "email_formatting.h"
#include "email_html.h"
#include "email_mailbox_options.h"
#include "email_organization.h"
#include "email_recipients.h"
#include "email_search.h"
#include "email_signature.h"
#include "email_thread.h"
#include "note_mailbox.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QScopeGuard>
#include <QSet>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUuid>

#include <sqlite3.h>

#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <limits>
#include <optional>
#include <utility>

namespace HyprShelld::Emaild {
namespace {

constexpr auto catalogFileName = "catalog.sqlite";
constexpr auto profilesDirectoryName = "profiles";
constexpr auto profileDatabaseName = "mail.sqlite";
constexpr auto currentCatalogSchema = 10;
constexpr int currentProfileSchema = emailStorageSchemaVersion;
constexpr auto maximumStoredText = 1024 * 1024;
constexpr auto maximumImapFolderIdentity = 1024;
constexpr auto maximumImapFolderAttribute = 128;
constexpr auto maximumImapCursor = 4096;
constexpr auto maximumImapAddress = 8192;
constexpr auto maximumImapHeader = 8192;
constexpr auto maximumImapRecipientCount = 256;
constexpr auto maximumImapKeyword = 255;
constexpr quint64 maximumImapRfcSize = quint64{1} << 40U;
constexpr auto maximumDraftHistory = 8;
// Retirement receipts are a bounded replay cache, not part of the active
// profile limit. Keeping the newest receipt per completed retirement preserves
// exact retry acknowledgement while preventing lifetime account churn from
// making an otherwise valid catalog impossible to reopen.
constexpr auto maximumEmailRetirementReceipts = maximumEmailProfiles;

class FileDescriptor final {
public:
  FileDescriptor() = default;
  explicit FileDescriptor(const int descriptor) : descriptor_(descriptor) {}
  ~FileDescriptor() {
    if (descriptor_ >= 0)
      ::close(descriptor_);
  }
  FileDescriptor(const FileDescriptor &) = delete;
  FileDescriptor &operator=(const FileDescriptor &) = delete;
  FileDescriptor(FileDescriptor &&other) noexcept
      : descriptor_(std::exchange(other.descriptor_, -1)) {}
  FileDescriptor &operator=(FileDescriptor &&other) noexcept {
    if (this == &other)
      return *this;
    if (descriptor_ >= 0)
      ::close(descriptor_);
    descriptor_ = std::exchange(other.descriptor_, -1);
    return *this;
  }
  [[nodiscard]] int get() const { return descriptor_; }
  [[nodiscard]] explicit operator bool() const { return descriptor_ >= 0; }

private:
  int descriptor_ = -1;
};

class Database final {
public:
  Database() = default;
  ~Database() {
    if (database_)
      sqlite3_close(database_);
  }
  Database(const Database &) = delete;
  Database &operator=(const Database &) = delete;
  Database(Database &&other) noexcept
      : database_(std::exchange(other.database_, nullptr)) {}
  Database &operator=(Database &&other) noexcept {
    if (this == &other)
      return *this;
    if (database_)
      sqlite3_close(database_);
    database_ = std::exchange(other.database_, nullptr);
    return *this;
  }
  [[nodiscard]] sqlite3 *get() const { return database_; }
  [[nodiscard]] sqlite3 **put() { return &database_; }
  [[nodiscard]] explicit operator bool() const { return database_; }

private:
  sqlite3 *database_ = nullptr;
};

class Statement final {
public:
  Statement() = default;
  ~Statement() {
    if (statement_)
      sqlite3_finalize(statement_);
  }
  Statement(const Statement &) = delete;
  Statement &operator=(const Statement &) = delete;
  [[nodiscard]] bool prepare(sqlite3 *database, const char *sql) {
    return sqlite3_prepare_v2(database, sql, -1, &statement_, nullptr) ==
           SQLITE_OK;
  }
  [[nodiscard]] sqlite3_stmt *get() const { return statement_; }

private:
  sqlite3_stmt *statement_ = nullptr;
};

[[nodiscard]] bool execute(sqlite3 *database, const char *sql) {
  return sqlite3_exec(database, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

[[nodiscard]] QString sqliteDetail(sqlite3 *database) {
  if (!database)
    return QStringLiteral("database-open-failed");
  const auto *message = sqlite3_errmsg(database);
  if (!message)
    return QStringLiteral("database-failed");
  const auto value = QString::fromUtf8(message);
  return value.left(160);
}

[[nodiscard]] bool begin(sqlite3 *database) {
  return execute(database, "BEGIN IMMEDIATE");
}
[[nodiscard]] bool commit(sqlite3 *database) {
  return execute(database, "COMMIT");
}
void rollback(sqlite3 *database) { static_cast<void>(execute(database, "ROLLBACK")); }

[[nodiscard]] bool validUuid(QStringView value) {
  if (value.size() != 36 || value != value.toString().toLower())
    return false;
  const QUuid uuid(value.toString());
  return !uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == value;
}

[[nodiscard]] bool validBoundedText(QStringView value, const qsizetype maximum,
                                    const bool allowEmpty = false) {
  if ((!allowEmpty && value.isEmpty()) || value.size() > maximum ||
      value.contains(QChar::Null))
    return false;
  for (qsizetype index = 0; index < value.size(); ++index) {
    const auto character = value.at(index);
    if (character.isHighSurrogate()) {
      if (++index >= value.size() || !value.at(index).isLowSurrogate())
        return false;
      continue;
    }
    if (character.isLowSurrogate())
      return false;
    if (character.category() == QChar::Other_Control && character != u'\n' &&
        character != u'\r' && character != u'\t')
      return false;
  }
  return true;
}

[[nodiscard]] bool validAdapter(QStringView value) {
  static const QStringList adapters{
      QStringLiteral("imap-smtp"), QStringLiteral("proton-mail-bridge"),
      QStringLiteral("gmail-api"), QStringLiteral("microsoft-graph-mail"),
      QStringLiteral("fastmail-jmap-mail")};
  return adapters.contains(value.toString());
}

[[nodiscard]] bool validProviderId(QStringView value) {
  if (value.isEmpty() || value.size() > 64)
    return false;
  return std::ranges::all_of(value, [](const QChar character) {
    const auto code = character.unicode();
    return (code >= 'a' && code <= 'z') || (code >= '0' && code <= '9') ||
           character == u'-' || character == u'_' || character == u'.';
  });
}

[[nodiscard]] bool validActivationState(QStringView value) {
  static const QStringList states{
      QStringLiteral("active"), QStringLiteral("paused"),
      QStringLiteral("pause-unconfirmed"), QStringLiteral("off-retained")};
  return states.contains(value.toString());
}

[[nodiscard]] bool validOpaqueIdList(const QStringList &values) {
  if (values.size() > 256)
    return false;
  QSet<QString> unique;
  for (const auto &value : values) {
    if (!validUuid(value) || unique.contains(value))
      return false;
    unique.insert(value);
  }
  return true;
}

[[nodiscard]] QString encodeStringList(const QStringList &values) {
  return QString::fromUtf8(
      QJsonDocument(QJsonArray::fromStringList(values)).toJson(
          QJsonDocument::Compact));
}

[[nodiscard]] bool decodeStringList(QStringView encoded, QStringList &values,
                                    const qsizetype maximumCount) {
  QJsonParseError error;
  const auto document = QJsonDocument::fromJson(encoded.toUtf8(), &error);
  if (error.error != QJsonParseError::NoError || !document.isArray() ||
      document.array().size() > maximumCount)
    return false;
  values.clear();
  for (const auto &item : document.array()) {
    if (!item.isString())
      return false;
    values.push_back(item.toString());
  }
  return true;
}

[[nodiscard]] bool decodeOpaqueIdList(QStringView encoded, QStringList &values) {
  return decodeStringList(encoded, values, 256) && validOpaqueIdList(values);
}

[[nodiscard]] bool validSingleLine(QStringView value, qsizetype maximum) {
  return validBoundedText(value, maximum, true) &&
         !value.contains(u'\t') && !value.contains(u'\r') &&
         !value.contains(u'\n') && !value.contains(QChar::LineSeparator) &&
         !value.contains(QChar::ParagraphSeparator);
}

[[nodiscard]] bool validSqliteUnsigned(const quint64 value) {
  return value <=
         static_cast<quint64>(std::numeric_limits<sqlite3_int64>::max());
}

[[nodiscard]] bool validImapDelimiter(QStringView value) {
  if (value.isEmpty())
    return true;
  if (value.size() == 1)
    return !value.front().isSurrogate() && !value.front().isNull();
  return value.size() == 2 && value.front().isHighSurrogate() &&
         value.back().isLowSurrogate();
}

[[nodiscard]] bool validImapSpecialUse(QStringView value) {
  static const QStringList roles{
      QStringLiteral("none"),      QStringLiteral("inbox"),
      QStringLiteral("all"),       QStringLiteral("archive"),
      QStringLiteral("drafts"),    QStringLiteral("flagged"),
      QStringLiteral("important"), QStringLiteral("junk"),
      QStringLiteral("sent"),      QStringLiteral("trash")};
  return roles.contains(value.toString());
}

[[nodiscard]] bool validImapTextList(const QStringList &values,
                                     const qsizetype maximumCount,
                                     const qsizetype maximumItem,
                                     const bool rejectWhitespace,
                                     const bool caseInsensitiveUnique) {
  if (values.size() > maximumCount)
    return false;
  QSet<QString> unique;
  for (const auto &value : values) {
    if (!validBoundedText(value, maximumItem) ||
        (rejectWhitespace &&
         std::ranges::any_of(value, [](const QChar character) {
           return character.isSpace() || character == u'\\';
         })))
      return false;
    if (!caseInsensitiveUnique)
      continue;
    const auto key = value.toCaseFolded();
    if (unique.contains(key))
      return false;
    unique.insert(key);
  }
  return true;
}

[[nodiscard]] bool validImapFolder(
    const ImapFolderInventoryEntry &folder) {
  return validUuid(folder.folderId) &&
         !folder.serverIdentity.isEmpty() &&
         validSingleLine(folder.serverIdentity, maximumImapFolderIdentity) &&
         validSingleLine(folder.displayPath, maximumImapFolderIdentity) &&
         validImapDelimiter(folder.delimiter) &&
         validImapTextList(folder.attributes, maximumImapFolderAttributes,
                           maximumImapFolderAttribute, false, true) &&
         validImapSpecialUse(folder.specialUse) &&
         validSqliteUnsigned(folder.uidValidity) &&
         validSqliteUnsigned(folder.uidNext) &&
         validSqliteUnsigned(folder.highestModSequence) &&
         (!folder.totalMessages ||
          validSqliteUnsigned(*folder.totalMessages)) &&
         (!folder.unreadMessages ||
          validSqliteUnsigned(*folder.unreadMessages)) &&
         (!folder.totalMessages || !folder.unreadMessages ||
          *folder.unreadMessages <= *folder.totalMessages) &&
         (folder.uidValidity != 0 ||
          (folder.uidNext == 0 && folder.highestModSequence == 0));
}

bool validReplyHeaders(const ReplyHeaders &headers) {
  qsizetype total = 0;
  for (const auto *list : {&headers.to, &headers.cc, &headers.replyTo, &headers.references}) {
    const bool ids = list == &headers.references;
    if (list->size() > (ids ? 32 : maximumImapRecipientCount))
      return false;
    for (const auto &value : *list) {
      if (value.isEmpty() || !validSingleLine(value, ids ? 998 : maximumImapAddress))
        return false;
      total += value.size();
    }
  }
  return total <= 32 * 1024;
}

[[nodiscard]] bool validImapEnvelope(const ImapMessageEnvelope &message) {
  return validUuid(message.messageId) && message.uid != 0 &&
         validSqliteUnsigned(message.uid) &&
         validSqliteUnsigned(message.modSequence) &&
         message.internalDateUtcMs >= 0 &&
         message.rfcSize <= maximumImapRfcSize &&
         validBoundedText(message.rfcMessageId, maximumImapHeader, true) &&
         validBoundedText(message.threadId, maximumImapHeader, true) &&
         validSingleLine(message.sender, maximumImapAddress) &&
         validImapTextList(message.recipients, maximumImapRecipientCount,
                           maximumImapAddress, false, false) &&
         validSingleLine(message.subject, maximumImapHeader) &&
         validSingleLine(message.nativeId, 1024) &&
         (!message.replyHeaders || validReplyHeaders(*message.replyHeaders)) &&
         (message.systemFlags & ~imapMessageFlagsMask) == 0 &&
         validImapTextList(message.keywords, maximumImapKeywordsPerMessage,
                           maximumImapKeyword, true, true);
}

[[nodiscard]] QByteArray encodedName(QStringView name) {
  if (name.isEmpty() || name == u"." || name == u".." ||
      name.contains(u'/') || name.contains(QChar::Null))
    return {};
  const auto encoded = QFile::encodeName(name.toString());
  return encoded.size() <= 255 ? encoded : QByteArray{};
}

[[nodiscard]] bool privateDirectory(const int descriptor) {
  struct stat attributes {};
  return ::fstat(descriptor, &attributes) == 0 &&
         S_ISDIR(attributes.st_mode) && attributes.st_uid == ::geteuid() &&
         ::fchmod(descriptor, 0700) == 0;
}

[[nodiscard]] std::optional<FileDescriptor>
openAbsoluteDirectory(const QString &path, const bool create) {
  if (!QDir::isAbsolutePath(path))
    return std::nullopt;
  const auto clean = QDir::cleanPath(path);
  if (clean == QStringLiteral("/"))
    return std::nullopt;

  FileDescriptor current(::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!current)
    return std::nullopt;
  const auto components = clean.split(u'/', Qt::SkipEmptyParts);
  for (const auto &component : components) {
    const auto name = encodedName(component);
    if (name.isEmpty())
      return std::nullopt;
    int next = ::openat(current.get(), name.constData(),
                        O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (next < 0 && errno == ENOENT && create) {
      if (::mkdirat(current.get(), name.constData(), 0700) != 0 &&
          errno != EEXIST)
        return std::nullopt;
      next = ::openat(current.get(), name.constData(),
                      O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    }
    if (next < 0)
      return std::nullopt;
    current = FileDescriptor(next);
  }
  if (!privateDirectory(current.get()))
    return std::nullopt;
  return current;
}

[[nodiscard]] std::optional<FileDescriptor>
openChildDirectory(const int parent, QStringView name, const bool create) {
  const auto encoded = encodedName(name);
  if (encoded.isEmpty())
    return std::nullopt;
  int descriptor = ::openat(parent, encoded.constData(),
                            O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  if (descriptor < 0 && errno == ENOENT && create) {
    if (::mkdirat(parent, encoded.constData(), 0700) != 0 && errno != EEXIST)
      return std::nullopt;
    descriptor = ::openat(parent, encoded.constData(),
                          O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  }
  if (descriptor < 0)
    return std::nullopt;
  FileDescriptor result(descriptor);
  if (!privateDirectory(result.get()))
    return std::nullopt;
  return result;
}

[[nodiscard]] bool countRegularTreeObjects(const int directory,
                                           quint64 &count) {
  const int duplicate = ::dup(directory);
  if (duplicate < 0)
    return false;
  DIR *stream = ::fdopendir(duplicate);
  if (!stream) {
    ::close(duplicate);
    return false;
  }
  bool okay = true;
  while (true) {
    errno = 0;
    const auto *entry = ::readdir(stream);
    if (!entry) {
      if (errno != 0)
        okay = false;
      break;
    }
    const QByteArray name(entry->d_name);
    if (name == "." || name == "..")
      continue;
    struct stat attributes {};
    if (::fstatat(directory, name.constData(), &attributes,
                  AT_SYMLINK_NOFOLLOW) != 0) {
      okay = false;
      break;
    }
    if (S_ISREG(attributes.st_mode)) {
      if (count == std::numeric_limits<quint64>::max()) {
        okay = false;
        break;
      }
      ++count;
      continue;
    }
    if (!S_ISDIR(attributes.st_mode)) {
      okay = false;
      break;
    }
    FileDescriptor child(::openat(directory, name.constData(),
                                  O_RDONLY | O_DIRECTORY | O_CLOEXEC |
                                      O_NOFOLLOW));
    if (!child || !privateDirectory(child.get()) ||
        !countRegularTreeObjects(child.get(), count)) {
      okay = false;
      break;
    }
  }
  ::closedir(stream);
  return okay;
}

[[nodiscard]] bool removeEmptyDirectoryTree(const int parent,
                                            const QByteArray &name) {
  FileDescriptor directory(::openat(parent, name.constData(),
                                    O_RDONLY | O_DIRECTORY | O_CLOEXEC |
                                        O_NOFOLLOW));
  if (!directory)
    return errno == ENOENT;
  if (!privateDirectory(directory.get()))
    return false;
  const int duplicate = ::dup(directory.get());
  if (duplicate < 0)
    return false;
  DIR *stream = ::fdopendir(duplicate);
  if (!stream) {
    ::close(duplicate);
    return false;
  }
  bool okay = true;
  while (true) {
    errno = 0;
    const auto *entry = ::readdir(stream);
    if (!entry) {
      if (errno != 0)
        okay = false;
      break;
    }
    const QByteArray childName(entry->d_name);
    if (childName == "." || childName == "..")
      continue;
    struct stat attributes {};
    if (::fstatat(directory.get(), childName.constData(), &attributes,
                  AT_SYMLINK_NOFOLLOW) != 0 ||
        !S_ISDIR(attributes.st_mode) ||
        !removeEmptyDirectoryTree(directory.get(), childName)) {
      okay = false;
      break;
    }
  }
  ::closedir(stream);
  directory = FileDescriptor{};
  if (!okay)
    return false;
  if (::unlinkat(parent, name.constData(), AT_REMOVEDIR) == 0)
    return true;
  return errno == ENOENT;
}

[[nodiscard]] bool unlinkRegularIfPresent(const int directory,
                                          const QByteArray &name) {
  struct stat attributes {};
  if (::fstatat(directory, name.constData(), &attributes,
                AT_SYMLINK_NOFOLLOW) != 0)
    return errno == ENOENT;
  if (!S_ISREG(attributes.st_mode) || attributes.st_uid != ::geteuid() ||
      attributes.st_nlink != 1)
    return false;
  return ::unlinkat(directory, name.constData(), 0) == 0;
}

[[nodiscard]] bool ownedRegularFile(const int directory, const char *name,
                                    const bool create) {
  const int flags = O_RDWR | O_CLOEXEC | O_NOFOLLOW |
                    (create ? O_CREAT : 0);
  FileDescriptor file(::openat(directory, name, flags, 0600));
  if (!file)
    return false;
  struct stat attributes {};
  return ::fstat(file.get(), &attributes) == 0 &&
         S_ISREG(attributes.st_mode) && attributes.st_uid == ::geteuid() &&
         attributes.st_nlink == 1 && ::fchmod(file.get(), 0600) == 0;
}

[[nodiscard]] bool safeSidecar(const int directory, const QByteArray &name) {
  struct stat attributes {};
  if (::fstatat(directory, name.constData(), &attributes,
                AT_SYMLINK_NOFOLLOW) != 0)
    return errno == ENOENT;
  if (!S_ISREG(attributes.st_mode) || attributes.st_uid != ::geteuid() ||
      attributes.st_nlink != 1)
    return false;
  return ::fchmodat(directory, name.constData(), 0600, 0) == 0;
}

[[nodiscard]] bool openDatabase(const int directory, const char *name,
                                const bool create, Database &database,
                                QString &error) {
  if (!safeSidecar(directory, QByteArray(name) + "-wal") ||
      !safeSidecar(directory, QByteArray(name) + "-shm") ||
      !ownedRegularFile(directory, name, create)) {
    error = QStringLiteral("unsafe-database-file");
    return false;
  }
  const auto path = QByteArray("/proc/self/fd/") +
                    QByteArray::number(directory) + '/' + name;
  if (sqlite3_open_v2(path.constData(), database.put(),
                      SQLITE_OPEN_READWRITE | SQLITE_OPEN_FULLMUTEX, nullptr) !=
      SQLITE_OK) {
    error = sqliteDetail(database.get());
    return false;
  }
  sqlite3_busy_timeout(database.get(), 5000);
  if (!execute(database.get(), "PRAGMA foreign_keys=ON") ||
      !execute(database.get(), "PRAGMA trusted_schema=OFF") ||
      !execute(database.get(), "PRAGMA synchronous=FULL")) {
    error = sqliteDetail(database.get());
    return false;
  }
  Statement journal;
  if (!journal.prepare(database.get(), "PRAGMA journal_mode=WAL") ||
      sqlite3_step(journal.get()) != SQLITE_ROW ||
      QString::fromUtf8(reinterpret_cast<const char *>(
          sqlite3_column_text(journal.get(), 0))).compare(
              QStringLiteral("wal"), Qt::CaseInsensitive) != 0) {
    error = QStringLiteral("wal-unavailable");
    return false;
  }
  if (!safeSidecar(directory, QByteArray(name) + "-wal") ||
      !safeSidecar(directory, QByteArray(name) + "-shm")) {
    error = QStringLiteral("unsafe-database-sidecar");
    return false;
  }
  return true;
}

[[nodiscard]] int schemaVersion(sqlite3 *database) {
  Statement statement;
  if (!statement.prepare(database, "PRAGMA user_version") ||
      sqlite3_step(statement.get()) != SQLITE_ROW)
    return -1;
  return sqlite3_column_int(statement.get(), 0);
}

[[nodiscard]] bool integrityOkay(sqlite3 *database) {
  Statement statement;
  if (!statement.prepare(database, "PRAGMA quick_check(1)") ||
      sqlite3_step(statement.get()) != SQLITE_ROW)
    return false;
  const auto *value = sqlite3_column_text(statement.get(), 0);
  return value && QByteArray(reinterpret_cast<const char *>(value)) == "ok";
}

[[nodiscard]] bool createCatalogSchema(sqlite3 *database) {
  constexpr auto sql = R"SQL(
CREATE TABLE engine_state (
  singleton INTEGER PRIMARY KEY CHECK(singleton=1),
  revision INTEGER NOT NULL CHECK(revision>=1),
  quiesced INTEGER NOT NULL CHECK(quiesced IN (0,1)),
  quiesce_generation INTEGER NOT NULL CHECK(quiesce_generation>=0),
  quiesce_request_id TEXT NOT NULL
);
INSERT INTO engine_state VALUES(1,1,0,0,'');
CREATE TABLE app_preferences (
  singleton INTEGER PRIMARY KEY CHECK(singleton=1),
  background_enabled INTEGER NOT NULL CHECK(background_enabled IN (0,1)),
  remote_images_default INTEGER NOT NULL CHECK(remote_images_default IN (0,1)),
  notification_preview TEXT NOT NULL CHECK(notification_preview IN ('count','sender','sender-subject')),
  message_list_density TEXT NOT NULL CHECK(message_list_density IN ('compact','comfortable')),
  reading_pane TEXT NOT NULL CHECK(reading_pane IN ('right','hidden')),
  conversation_view INTEGER NOT NULL CHECK(conversation_view IN (0,1))
);
INSERT INTO app_preferences VALUES(1,1,0,'sender','comfortable','right',1);
CREATE TABLE profiles (
  profile_id TEXT PRIMARY KEY,
  account_id TEXT NOT NULL,
  connection_id TEXT NOT NULL,
  provider_id TEXT NOT NULL,
  display_name TEXT NOT NULL,
  adapter_kind TEXT NOT NULL,
  binding_receipt TEXT NOT NULL,
  binding_generation INTEGER NOT NULL CHECK(binding_generation>=0),
  consumer_enabled INTEGER NOT NULL CHECK(consumer_enabled IN (0,1)),
  background_enabled INTEGER NOT NULL CHECK(background_enabled IN (0,1)),
  pause_generation INTEGER NOT NULL DEFAULT 0 CHECK(pause_generation>=0),
  activation_state TEXT NOT NULL,
  allowed_resource_ids TEXT NOT NULL DEFAULT '[]',
  sending_identity_ids TEXT NOT NULL DEFAULT '[]',
  UNIQUE(account_id, connection_id)
);
CREATE TABLE profile_retirements (
  profile_id TEXT PRIMARY KEY,
  account_id TEXT NOT NULL,
  connection_id TEXT NOT NULL,
  binding_receipt TEXT NOT NULL,
  pause_generation INTEGER NOT NULL CHECK(pause_generation>=1),
  retired_utc_ms INTEGER NOT NULL
);
PRAGMA user_version=4;
)SQL";
  return execute(database, sql);
}

[[nodiscard]] bool migrateCatalog(sqlite3 *database, int version) {
  if (version == 0) {
    if (!begin(database))
      return false;
    if (!createCatalogSchema(database) || !commit(database)) {
      rollback(database);
      return false;
    }
    version = 4;
  }
  if (version == 1) {
    if (!begin(database))
      return false;
    const bool okay =
        execute(database,
                "ALTER TABLE app_preferences ADD COLUMN message_list_density "
                "TEXT NOT NULL DEFAULT 'comfortable' CHECK(message_list_density "
                "IN ('compact','comfortable'))") &&
        execute(database,
                "ALTER TABLE app_preferences ADD COLUMN reading_pane "
                "TEXT NOT NULL DEFAULT 'right' CHECK(reading_pane IN "
                "('right','hidden'))") &&
        execute(database,
                "ALTER TABLE app_preferences ADD COLUMN conversation_view "
                "INTEGER NOT NULL DEFAULT 1 CHECK(conversation_view IN (0,1))") &&
        execute(database,
                "ALTER TABLE profiles ADD COLUMN pause_generation INTEGER NOT "
                "NULL DEFAULT 0 CHECK(pause_generation>=0)") &&
        execute(database, "PRAGMA user_version=2") && commit(database);
    if (!okay) {
      rollback(database);
      return false;
    }
    version = 2;
  }
  if (version == 2) {
    if (!begin(database))
      return false;
    const bool okay =
        execute(database,
                "ALTER TABLE profiles ADD COLUMN activation_state TEXT NOT "
                "NULL DEFAULT 'paused'") &&
        execute(database,
                "UPDATE profiles SET activation_state=CASE WHEN "
                "consumer_enabled=1 THEN 'active' ELSE 'paused' END") &&
        execute(database,
                "ALTER TABLE profiles ADD COLUMN allowed_resource_ids TEXT "
                "NOT NULL DEFAULT '[]'") &&
        execute(database,
                "ALTER TABLE profiles ADD COLUMN sending_identity_ids TEXT "
                "NOT NULL DEFAULT '[]'") &&
        execute(database,
                "CREATE TABLE profile_retirements(profile_id TEXT PRIMARY KEY,"
                "account_id TEXT NOT NULL,connection_id TEXT NOT NULL,"
                "binding_receipt TEXT NOT NULL,pause_generation INTEGER NOT "
                "NULL CHECK(pause_generation>=1),retired_utc_ms INTEGER NOT "
                "NULL)") &&
        execute(database, "PRAGMA user_version=3") && commit(database);
    if (!okay) {
      rollback(database);
      return false;
    }
    version = 3;
  }
  if (version == 3) {
    if (!begin(database))
      return false;
    // Version 3 predates exact disable transaction identity. A quiesced legacy
    // catalog receives a valid, non-user request marker so authority recovery
    // can still clear it without weakening new CancelDisable matching.
    const bool okay =
        execute(database,
                "ALTER TABLE engine_state ADD COLUMN quiesce_request_id "
                "TEXT NOT NULL DEFAULT ''") &&
        execute(database,
                "UPDATE engine_state SET quiesce_request_id="
                "'00000000-0000-4000-8000-000000000000' WHERE quiesced=1") &&
        execute(database, "PRAGMA user_version=4") && commit(database);
    if (!okay) {
      rollback(database);
      return false;
    }
    version = 4;
  }
  if (version == 4) {
    // A background grant only authorizes scheduling. Existing accounts
    // remain manual until the user chooses an interval for this binding.
    constexpr auto settings = R"SQL(
CREATE TABLE sync_settings (
  profile_id TEXT PRIMARY KEY REFERENCES profiles(profile_id) ON DELETE CASCADE,
  interval_minutes INTEGER NOT NULL CHECK(interval_minutes IN (0,5,15,30,60)),
  allow_metered INTEGER NOT NULL CHECK(allow_metered IN (0,1)),
  pause_on_battery INTEGER NOT NULL CHECK(pause_on_battery IN (0,1))
);
CREATE TRIGGER reset_sync_settings AFTER UPDATE ON profiles
WHEN NEW.background_enabled=0 OR NEW.activation_state<>'active'
  OR OLD.binding_receipt<>NEW.binding_receipt OR OLD.binding_generation<>NEW.binding_generation
  OR OLD.connection_id<>NEW.connection_id OR OLD.provider_id<>NEW.provider_id
  OR OLD.adapter_kind<>NEW.adapter_kind
BEGIN
  DELETE FROM sync_settings WHERE profile_id=NEW.profile_id;
END;
PRAGMA user_version=5;
)SQL";
    if (!begin(database))
      return false;
    if (!execute(database, settings) || !commit(database)) {
      rollback(database);
      return false;
    }
    version = 5;
  }
  if (version == 5) {
    // An existing refresh schedule never implies consent to desktop previews.
    constexpr auto notifications = R"SQL(
ALTER TABLE sync_settings ADD COLUMN notifications_enabled INTEGER NOT NULL DEFAULT 0
  CHECK(notifications_enabled IN (0,1));
ALTER TABLE sync_settings ADD COLUMN preview TEXT NOT NULL DEFAULT 'count'
  CHECK(preview IN ('count','sender','subject','message'));
PRAGMA user_version=6;
)SQL";
    if (!begin(database))
      return false;
    if (!execute(database, notifications) || !commit(database)) {
      rollback(database);
      return false;
    }
    version = 6;
  }
  if (version == 6) {
    // A null override inherits the existing application preference. Reading
    // conversations is independent of the background scheduling grant.
    if (!begin(database))
      return false;
    if (!execute(database, "ALTER TABLE profiles ADD COLUMN conversation_view INTEGER "
                           "CHECK(conversation_view IN (0,1)); PRAGMA user_version=7;") ||
        !commit(database)) {
      rollback(database);
      return false;
    }
    version = 7;
  }
  if (version == 7) {
    if (!begin(database))
      return false;
    if (!execute(database, "ALTER TABLE app_preferences ADD COLUMN undo_send_seconds "
                           "INTEGER NOT NULL DEFAULT 10 CHECK(undo_send_seconds IN "
                           "(0,5,10,20,30)); PRAGMA user_version=8;") ||
        !commit(database)) {
      rollback(database);
      return false;
    }
    version = 8;
  }
  if (version == 8) {
    if (!begin(database))
      return false;
    if (!execute(database, "ALTER TABLE app_preferences ADD COLUMN attachment_reminders "
                           "INTEGER NOT NULL DEFAULT 1 CHECK(attachment_reminders IN (0,1)); "
                           "PRAGMA user_version=9;") ||
        !commit(database)) {
      rollback(database);
      return false;
    }
    version = 9;
  }
  if (version == 9) {
    constexpr auto mailboxes = R"SQL(
CREATE TABLE smart_mailboxes (
  id TEXT PRIMARY KEY,
  revision INTEGER NOT NULL CHECK(revision >= 1),
  name TEXT NOT NULL,
  name_key TEXT NOT NULL UNIQUE,
  profile_id TEXT REFERENCES profiles(profile_id) ON DELETE CASCADE,
  query TEXT NOT NULL
);
PRAGMA user_version=10;
)SQL";
    if (!begin(database))
      return false;
    if (!execute(database, mailboxes) || !commit(database)) {
      rollback(database);
      return false;
    }
    version = 10;
  }
  return version == currentCatalogSchema;
}

[[nodiscard]] bool validUndoSendSeconds(qint64 seconds) {
  return seconds == 0 || seconds == 5 || seconds == 10 || seconds == 20 || seconds == 30;
}

[[nodiscard]] bool validSyncInterval(qint64 minutes) {
  return minutes == 0 || minutes == 5 || minutes == 15 || minutes == 30 || minutes == 60;
}

[[nodiscard]] bool validPreview(QStringView preview) {
  return preview == u"count" || preview == u"sender" ||
         preview == u"subject" || preview == u"message";
}

[[nodiscard]] bool createProfileSchema(sqlite3 *database) {
  constexpr auto sql = R"SQL(
CREATE TABLE sending_identities (
  identity_id TEXT PRIMARY KEY,
  display_name TEXT NOT NULL,
  address TEXT NOT NULL,
  signature TEXT NOT NULL DEFAULT ''
);
CREATE TABLE folders (
  folder_id TEXT PRIMARY KEY,
  provider_id TEXT NOT NULL,
  server_name TEXT NOT NULL,
  local_alias TEXT NOT NULL DEFAULT '',
  special_use TEXT NOT NULL DEFAULT 'none'
);
CREATE TABLE messages (
  message_id TEXT PRIMARY KEY,
  provider_id TEXT NOT NULL,
  folder_id TEXT,
  thread_id TEXT NOT NULL DEFAULT '',
  rfc_message_id TEXT NOT NULL DEFAULT '',
  sender TEXT NOT NULL DEFAULT '',
  recipients TEXT NOT NULL DEFAULT '',
  subject TEXT NOT NULL DEFAULT '',
  received_utc_ms INTEGER NOT NULL DEFAULT 0,
  flags INTEGER NOT NULL DEFAULT 0,
  junk_origin TEXT NOT NULL DEFAULT 'unclassified',
  notification_state TEXT NOT NULL DEFAULT 'none',
  FOREIGN KEY(folder_id) REFERENCES folders(folder_id)
);
CREATE TABLE mime_parts (
  part_id TEXT PRIMARY KEY,
  message_id TEXT NOT NULL,
  parent_part_id TEXT,
  media_type TEXT NOT NULL,
  content_object TEXT NOT NULL DEFAULT '',
  attachment_name TEXT NOT NULL DEFAULT '',
  FOREIGN KEY(message_id) REFERENCES messages(message_id) ON DELETE CASCADE
);
CREATE TABLE sync_state (
  resource_id TEXT PRIMARY KEY,
  cursor TEXT NOT NULL DEFAULT '',
  capabilities TEXT NOT NULL DEFAULT '',
  updated_utc_ms INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE drafts (
  draft_id TEXT PRIMARY KEY,
  revision INTEGER NOT NULL CHECK(revision>=1),
  subject TEXT NOT NULL,
  plain_body TEXT NOT NULL,
  dirty INTEGER NOT NULL CHECK(dirty IN (0,1)),
  updated_utc_ms INTEGER NOT NULL
);
CREATE TABLE draft_revisions (
  draft_id TEXT NOT NULL,
  revision INTEGER NOT NULL CHECK(revision>=1),
  subject TEXT NOT NULL,
  plain_body TEXT NOT NULL,
  updated_utc_ms INTEGER NOT NULL,
  PRIMARY KEY(draft_id,revision),
  FOREIGN KEY(draft_id) REFERENCES drafts(draft_id) ON DELETE CASCADE
);
CREATE TABLE outbox (
  outbox_id TEXT PRIMARY KEY,
  draft_id TEXT NOT NULL,
  binding_receipt TEXT NOT NULL,
  state TEXT NOT NULL CHECK(state IN ('queued','preparing','submitting','accepted','filing','complete','retryable','user-action','unknown')),
  created_utc_ms INTEGER NOT NULL,
  updated_utc_ms INTEGER NOT NULL,
  FOREIGN KEY(draft_id) REFERENCES drafts(draft_id)
);
CREATE TABLE outbox_recipients (
  outbox_id TEXT NOT NULL,
  recipient_id TEXT NOT NULL,
  state TEXT NOT NULL,
  PRIMARY KEY(outbox_id,recipient_id),
  FOREIGN KEY(outbox_id) REFERENCES outbox(outbox_id) ON DELETE CASCADE
);
CREATE TABLE offline_mutations (
  mutation_id TEXT PRIMARY KEY,
  kind TEXT NOT NULL,
  state TEXT NOT NULL CHECK(state IN ('pending','admitted','unknown','complete')),
  created_utc_ms INTEGER NOT NULL,
  updated_utc_ms INTEGER NOT NULL
);
)SQL";
  return execute(database, sql);
}

[[nodiscard]] bool hasColumns(sqlite3 *database, QStringView table,
                              const QStringList &required);

[[nodiscard]] bool protectCachedNotes(sqlite3 *database);

[[nodiscard]] bool migrateProfile(sqlite3 *database, const int version) {
  // These secondary indexes apply to existing caches as well as new ones.
  // The last accepted References ID is the direct parent, including the
  // In-Reply-To fallback already normalized during header ingestion.
  constexpr auto conversationIndexes = R"SQL(
CREATE INDEX IF NOT EXISTS messages_by_thread
 ON messages(thread_id,binding_generation,internal_date_utc_ms DESC,message_id)
 WHERE thread_id<>'';
CREATE INDEX IF NOT EXISTS messages_by_rfc_id ON messages(rfc_message_id,binding_generation);
CREATE INDEX IF NOT EXISTS replies_by_parent ON message_reply_headers(
 CASE WHEN json_valid(thread_refs) THEN json_extract(thread_refs,'$[#-1]') END);
)SQL";
  if (version == currentProfileSchema)
    return execute(database, conversationIndexes);
  if (version < 0 || version > currentProfileSchema || !begin(database))
    return false;
  constexpr auto additionalTables = R"SQL(
CREATE TABLE IF NOT EXISTS sending_identities (
 identity_id TEXT PRIMARY KEY, display_name TEXT NOT NULL,
 address TEXT NOT NULL, signature TEXT NOT NULL DEFAULT '');
CREATE TABLE IF NOT EXISTS folders (
 folder_id TEXT PRIMARY KEY, provider_id TEXT NOT NULL,
 server_name TEXT NOT NULL, local_alias TEXT NOT NULL DEFAULT '',
 special_use TEXT NOT NULL DEFAULT 'none');
CREATE TABLE IF NOT EXISTS messages (
 message_id TEXT PRIMARY KEY, provider_id TEXT NOT NULL, folder_id TEXT,
 thread_id TEXT NOT NULL DEFAULT '', rfc_message_id TEXT NOT NULL DEFAULT '',
 sender TEXT NOT NULL DEFAULT '', recipients TEXT NOT NULL DEFAULT '',
 subject TEXT NOT NULL DEFAULT '', received_utc_ms INTEGER NOT NULL DEFAULT 0,
 flags INTEGER NOT NULL DEFAULT 0,
 junk_origin TEXT NOT NULL DEFAULT 'unclassified',
 notification_state TEXT NOT NULL DEFAULT 'none');
CREATE TABLE IF NOT EXISTS mime_parts (
 part_id TEXT PRIMARY KEY, message_id TEXT NOT NULL, parent_part_id TEXT,
 media_type TEXT NOT NULL, content_object TEXT NOT NULL DEFAULT '',
 attachment_name TEXT NOT NULL DEFAULT '');
CREATE TABLE IF NOT EXISTS sync_state (
 resource_id TEXT PRIMARY KEY, cursor TEXT NOT NULL DEFAULT '',
 capabilities TEXT NOT NULL DEFAULT '', updated_utc_ms INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS outbox_recipients (
 outbox_id TEXT NOT NULL, recipient_id TEXT NOT NULL, state TEXT NOT NULL,
 PRIMARY KEY(outbox_id,recipient_id));
CREATE TABLE IF NOT EXISTS offline_mutations (
 mutation_id TEXT PRIMARY KEY, kind TEXT NOT NULL,
 state TEXT NOT NULL CHECK(state IN ('pending','admitted','unknown','complete')),
 created_utc_ms INTEGER NOT NULL, updated_utc_ms INTEGER NOT NULL);
)SQL";
  constexpr auto draftColumns = R"SQL(
ALTER TABLE drafts ADD COLUMN recipients_to TEXT NOT NULL DEFAULT '';
ALTER TABLE drafts ADD COLUMN recipients_cc TEXT NOT NULL DEFAULT '';
ALTER TABLE drafts ADD COLUMN recipients_bcc TEXT NOT NULL DEFAULT '';
ALTER TABLE drafts ADD COLUMN interrupted INTEGER NOT NULL DEFAULT 0 CHECK(interrupted IN (0,1));
ALTER TABLE draft_revisions ADD COLUMN recipients_to TEXT NOT NULL DEFAULT '';
ALTER TABLE draft_revisions ADD COLUMN recipients_cc TEXT NOT NULL DEFAULT '';
ALTER TABLE draft_revisions ADD COLUMN recipients_bcc TEXT NOT NULL DEFAULT '';
CREATE INDEX drafts_recent ON drafts(updated_utc_ms DESC, draft_id);
CREATE INDEX outbox_draft ON outbox(draft_id);
)SQL";
  // Keep one copy per file alongside the current draft. Text revisions never
  // duplicate the payload or retain a file the user has removed.
  constexpr auto draftAttachments = R"SQL(
CREATE TABLE draft_attachments (
  draft_id TEXT NOT NULL,
  attachment_id TEXT NOT NULL,
  position INTEGER NOT NULL CHECK(position>=0),
  name TEXT NOT NULL,
  data BLOB NOT NULL CHECK(typeof(data)='blob'),
  PRIMARY KEY(draft_id,attachment_id),
  FOREIGN KEY(draft_id) REFERENCES drafts(draft_id) ON DELETE CASCADE
);
CREATE INDEX draft_attachments_order ON draft_attachments(draft_id,position);
)SQL";
  // Older profiles only keep a bounded revision history. Use the earliest
  // surviving timestamp once, before any further edits can trim it.
  constexpr auto draftCreation = R"SQL(
ALTER TABLE drafts ADD COLUMN created_utc_ms INTEGER NOT NULL DEFAULT 0;
UPDATE drafts SET created_utc_ms=coalesce(
  (SELECT min(updated_utc_ms) FROM draft_revisions
   WHERE draft_id=drafts.draft_id AND updated_utc_ms>0), updated_utc_ms);
CREATE INDEX drafts_created ON drafts(created_utc_ms DESC, draft_id);
)SQL";
  // A legacy message has no binding receipt. Keep it invisible until a
  // successful inventory from the current binding replaces legacy rows.
  constexpr auto imapMetadata = R"SQL(
ALTER TABLE folders ADD COLUMN binding_generation INTEGER NOT NULL DEFAULT 0 CHECK(binding_generation>=0);
ALTER TABLE folders ADD COLUMN delimiter TEXT NOT NULL DEFAULT '';
ALTER TABLE folders ADD COLUMN attributes TEXT NOT NULL DEFAULT '[]';
ALTER TABLE folders ADD COLUMN selectable INTEGER NOT NULL DEFAULT 1 CHECK(selectable IN (0,1));
ALTER TABLE folders ADD COLUMN subscribed INTEGER NOT NULL DEFAULT 0 CHECK(subscribed IN (0,1));
ALTER TABLE folders ADD COLUMN uid_validity INTEGER NOT NULL DEFAULT 0 CHECK(uid_validity>=0);
ALTER TABLE folders ADD COLUMN uid_next INTEGER NOT NULL DEFAULT 0 CHECK(uid_next>=0);
ALTER TABLE folders ADD COLUMN highest_mod_sequence INTEGER NOT NULL DEFAULT 0 CHECK(highest_mod_sequence>=0);
ALTER TABLE folders ADD COLUMN message_count INTEGER CHECK(message_count IS NULL OR message_count>=0);
ALTER TABLE folders ADD COLUMN unread_count INTEGER CHECK(unread_count IS NULL OR unread_count>=0);
ALTER TABLE folders ADD COLUMN sync_cursor TEXT NOT NULL DEFAULT '';
ALTER TABLE folders ADD COLUMN updated_utc_ms INTEGER NOT NULL DEFAULT 0;
ALTER TABLE messages ADD COLUMN binding_generation INTEGER NOT NULL DEFAULT 0 CHECK(binding_generation>=0);
ALTER TABLE messages ADD COLUMN imap_uid INTEGER NOT NULL DEFAULT 0 CHECK(imap_uid>=0);
ALTER TABLE messages ADD COLUMN mod_sequence INTEGER NOT NULL DEFAULT 0 CHECK(mod_sequence>=0);
ALTER TABLE messages ADD COLUMN internal_date_utc_ms INTEGER NOT NULL DEFAULT 0 CHECK(internal_date_utc_ms>=0);
ALTER TABLE messages ADD COLUMN rfc_size INTEGER NOT NULL DEFAULT 0 CHECK(rfc_size>=0);
CREATE UNIQUE INDEX messages_imap_uid
 ON messages(folder_id,binding_generation,imap_uid)
 WHERE binding_generation>0 AND imap_uid>0;
CREATE TABLE message_keywords (
 message_id TEXT NOT NULL, keyword TEXT NOT NULL,
 PRIMARY KEY(message_id,keyword),
 FOREIGN KEY(message_id) REFERENCES messages(message_id) ON DELETE CASCADE);
CREATE INDEX messages_recent
 ON messages(folder_id,binding_generation,internal_date_utc_ms DESC,imap_uid DESC,message_id);
PRAGMA user_version=6;
)SQL";
  constexpr auto mailboxPages = R"SQL(
ALTER TABLE folders ADD COLUMN display_path TEXT NOT NULL DEFAULT '';
ALTER TABLE folders ADD COLUMN included_in_inbox INTEGER NOT NULL DEFAULT 0 CHECK(included_in_inbox IN (0,1));
ALTER TABLE folders ADD COLUMN oldest_uid INTEGER NOT NULL DEFAULT 0 CHECK(oldest_uid>=0);
UPDATE folders SET oldest_uid=COALESCE((SELECT MIN(imap_uid) FROM messages
 WHERE messages.folder_id=folders.folder_id AND messages.binding_generation=folders.binding_generation),0);
CREATE INDEX messages_page ON messages(binding_generation,folder_id,internal_date_utc_ms DESC,message_id);
PRAGMA user_version=7;
)SQL";
  constexpr auto messageText = R"SQL(
ALTER TABLE messages ADD COLUMN native_id TEXT NOT NULL DEFAULT '';
CREATE TABLE message_text (
  message_id TEXT PRIMARY KEY REFERENCES messages(message_id) ON DELETE CASCADE,
  plain_text TEXT NOT NULL CHECK(length(CAST(plain_text AS BLOB))<=524288)
);
CREATE TRIGGER discard_changed_message_text AFTER UPDATE ON messages
WHEN OLD.native_id<>NEW.native_id OR OLD.rfc_message_id<>NEW.rfc_message_id
  OR OLD.rfc_size<>NEW.rfc_size OR OLD.binding_generation<>NEW.binding_generation
BEGIN
  DELETE FROM message_text WHERE message_id=OLD.message_id;
END;
PRAGMA user_version=8;
)SQL";
  constexpr auto formattedText = R"SQL(
ALTER TABLE message_text ADD COLUMN html_text TEXT NOT NULL DEFAULT ''
  CHECK(length(CAST(html_text AS BLOB))<=524288);
PRAGMA user_version=9;
)SQL";
  constexpr auto attachmentInventory = R"SQL(
ALTER TABLE message_text ADD COLUMN attachment_info TEXT NOT NULL DEFAULT ''
  CHECK(length(CAST(attachment_info AS BLOB))<=16384);
PRAGMA user_version=10;
)SQL";
  constexpr auto replyMetadata = R"SQL(
CREATE TABLE IF NOT EXISTS message_reply_headers (
  message_id TEXT PRIMARY KEY REFERENCES messages(message_id) ON DELETE CASCADE,
  recipients_to TEXT NOT NULL, recipients_cc TEXT NOT NULL,
  reply_to TEXT NOT NULL, thread_refs TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS draft_threads (
  draft_id TEXT PRIMARY KEY REFERENCES drafts(draft_id) ON DELETE CASCADE,
  in_reply_to TEXT NOT NULL, thread_refs TEXT NOT NULL
);
-- Graph's saved page URLs select the old fields. A normal refresh obtains
-- a fresh cursor with Reply-To without relaxing the adapter's URL checks.
UPDATE folders SET sync_cursor='api:' WHERE sync_cursor LIKE 'api:https://graph.microsoft.com/%';
PRAGMA user_version=11;
)SQL";
  // Legacy sending_identities may contain local signatures and has no proof
  // of provider authorization. Only an authenticated refresh fills this cache.
  constexpr auto senderMetadata = R"SQL(
CREATE TABLE IF NOT EXISTS sender_settings (
  singleton INTEGER PRIMARY KEY CHECK(singleton=1),
  binding_receipt TEXT NOT NULL,
  binding_generation INTEGER NOT NULL,
  available INTEGER NOT NULL CHECK(available IN (0,1)),
  default_id TEXT NOT NULL DEFAULT ''
);
CREATE TABLE IF NOT EXISTS verified_senders (
  identity_id TEXT PRIMARY KEY,
  address TEXT NOT NULL,
  display_name TEXT NOT NULL,
  preferred INTEGER NOT NULL CHECK(preferred IN (0,1))
);
CREATE TABLE IF NOT EXISTS draft_senders (
  draft_id TEXT PRIMARY KEY REFERENCES drafts(draft_id) ON DELETE CASCADE,
  identity_id TEXT NOT NULL,
  address TEXT NOT NULL
);
PRAGMA user_version=12;
)SQL";
  // Older queues have no evidence of a reviewed revision or grant. Keep
  // them recoverable without silently approving them on upgrade.
  constexpr auto outboxReviews = R"SQL(
CREATE TABLE IF NOT EXISTS outbox_reviews (
  outbox_id TEXT PRIMARY KEY REFERENCES outbox(outbox_id) ON DELETE CASCADE,
  binding_generation INTEGER NOT NULL CHECK(binding_generation>0),
  draft_revision INTEGER NOT NULL CHECK(draft_revision>0),
  issue TEXT NOT NULL DEFAULT ''
);
CREATE INDEX IF NOT EXISTS outbox_recent ON outbox(created_utc_ms DESC,outbox_id);
CREATE TRIGGER IF NOT EXISTS prevent_duplicate_queue BEFORE INSERT ON outbox
WHEN EXISTS (SELECT 1 FROM outbox WHERE draft_id=NEW.draft_id)
BEGIN SELECT RAISE(ABORT,'draft already queued'); END;
PRAGMA user_version=13;
)SQL";
  // Existing local queues have no approved wire representation. They stay
  // recoverable, but migration cannot authorize them for submission.
  constexpr auto preparations = R"SQL(
CREATE TABLE IF NOT EXISTS outbox_preparations (
  outbox_id TEXT PRIMARY KEY REFERENCES outbox_reviews(outbox_id) ON DELETE CASCADE,
  digest BLOB NOT NULL CHECK(length(digest)=32),
  attempt_id TEXT NOT NULL DEFAULT ''
);
PRAGMA user_version=14;
)SQL";
  constexpr auto submissions = R"SQL(
CREATE TABLE IF NOT EXISTS provider_submissions (
  outbox_id TEXT PRIMARY KEY REFERENCES outbox_preparations(outbox_id) ON DELETE CASCADE,
  adapter TEXT NOT NULL CHECK(adapter IN ('fastmail-jmap-mail','gmail-api','microsoft-graph-mail',
                                            'imap-smtp','proton-mail-bridge')),
  message_id TEXT NOT NULL,
  email_id TEXT NOT NULL DEFAULT '',
  checkpointed INTEGER NOT NULL DEFAULT 0 CHECK(checkpointed IN (0,1)),
  uncertain INTEGER NOT NULL DEFAULT 0 CHECK(uncertain IN (0,1)),
  append_claimed INTEGER NOT NULL DEFAULT 0 CHECK(append_claimed IN (0,1)),
  CHECK(append_claimed=0 OR (adapter IN ('imap-smtp','proton-mail-bridge') AND checkpointed=1)),
  CHECK(adapter NOT IN ('imap-smtp','proton-mail-bridge') OR checkpointed=0 OR email_id=message_id),
  CHECK(uncertain<=checkpointed AND (checkpointed OR email_id='')),
  CHECK(adapter='gmail-api' OR checkpointed=(email_id<>''))
);
CREATE TABLE IF NOT EXISTS sent_drafts (draft_id TEXT PRIMARY KEY);
PRAGMA user_version=18;
)SQL";
  // Only Fastmail could submit under schema 15. Its nonempty import ID
  // was the durable boundary between local preparation and a possible send.
  constexpr auto migrateFastmail = R"SQL(
INSERT INTO provider_submissions(outbox_id,adapter,message_id,email_id,checkpointed,uncertain)
SELECT outbox_id,'fastmail-jmap-mail',message_id,email_id,email_id<>'',uncertain
FROM fastmail_submissions;
DROP TABLE fastmail_submissions;
)SQL";
  // Preserve every v16/v17 attempt, including Gmail checkpoints without
  // a provider ID. No previous adapter could have claimed a Sent append.
  const bool rebuildSubmissions = version == 16 || version == 17;
  constexpr auto renameSubmissions =
      "ALTER TABLE provider_submissions RENAME TO previous_submissions";
  constexpr auto migrateSubmissions = R"SQL(
INSERT INTO provider_submissions(outbox_id,adapter,message_id,email_id,checkpointed,uncertain)
SELECT outbox_id,adapter,message_id,email_id,checkpointed,uncertain
FROM previous_submissions;
DROP TABLE previous_submissions;
)SQL";
  // -1 means this folder has no arrival baseline yet. Do not derive one
  // from the cache on upgrade, since it can contain only an older page.
  constexpr auto arrivals = R"SQL(
CREATE TABLE IF NOT EXISTS recent_arrivals (
  digest BLOB PRIMARY KEY NOT NULL CHECK(length(digest)=32),
  binding_generation INTEGER NOT NULL CHECK(binding_generation>0)
);
PRAGMA user_version=19;
)SQL";
  // Local signatures require an explicit choice on a verified sender. Never
  // import a legacy sending_identities signature or infer ranges in old mail.
  constexpr auto signatures = R"SQL(
CREATE TABLE IF NOT EXISTS identity_signatures (
  identity_id TEXT PRIMARY KEY,
  address TEXT NOT NULL COLLATE NOCASE,
  binding_receipt TEXT NOT NULL,
  binding_generation INTEGER NOT NULL,
  signature TEXT NOT NULL CHECK(length(signature) BETWEEN 1 AND 4096),
  new_messages INTEGER NOT NULL CHECK(new_messages IN (0,1)),
  replies INTEGER NOT NULL CHECK(replies IN (0,1)),
  placement TEXT NOT NULL CHECK(placement IN ('beforeQuote','afterQuote'))
);
CREATE TABLE IF NOT EXISTS draft_signature_ranges (
  draft_id TEXT PRIMARY KEY REFERENCES drafts(draft_id) ON DELETE CASCADE,
  block_start INTEGER NOT NULL CHECK(block_start BETWEEN 0 AND 1048576),
  block_length INTEGER NOT NULL CHECK(block_length BETWEEN 7 AND 4102),
  quote_start INTEGER NOT NULL CHECK(quote_start BETWEEN -1 AND 1048576)
);
PRAGMA user_version=20;
)SQL";
  // Only future confirmed submissions contribute. In particular, cached
  // server envelopes do not reliably distinguish visible and blind recipients.
  constexpr auto recipients = R"SQL(
CREATE TABLE IF NOT EXISTS recipient_settings (
  singleton INTEGER PRIMARY KEY CHECK(singleton=1),
  enabled INTEGER NOT NULL CHECK(enabled IN (0,1))
);
INSERT OR IGNORE INTO recipient_settings(singleton,enabled) VALUES(1,1);
CREATE TABLE IF NOT EXISTS recipient_history (
  position INTEGER PRIMARY KEY,
  binding_receipt TEXT NOT NULL,
  binding_generation INTEGER NOT NULL CHECK(binding_generation>0),
  recipient_key TEXT NOT NULL UNIQUE,
  mailbox TEXT NOT NULL CHECK(length(mailbox) BETWEEN 1 AND 512)
);
PRAGMA user_version=21;
)SQL";
  // Templates are authored separately from drafts. Never infer reusable
  // text from existing messages or copy their private envelope fields.
  constexpr auto templates = R"SQL(
CREATE TABLE IF NOT EXISTS mail_templates (
  template_id TEXT PRIMARY KEY NOT NULL CHECK(length(template_id)=36),
  revision INTEGER NOT NULL CHECK(revision>0),
  name TEXT NOT NULL CHECK(length(name) BETWEEN 1 AND 80),
  name_key TEXT NOT NULL UNIQUE,
  subject TEXT NOT NULL CHECK(length(subject)<=998),
  plain_body TEXT NOT NULL CHECK(length(plain_body)<=32768)
);
PRAGMA user_version=22;
)SQL";
  // Only a fresh approval creates a schedule. Existing queued messages
  // have no unattended delivery authority after migration.
  constexpr auto schedules = R"SQL(
CREATE TABLE IF NOT EXISTS outbox_schedules (
  outbox_id TEXT PRIMARY KEY NOT NULL REFERENCES outbox_preparations(outbox_id) ON DELETE CASCADE,
  schedule_id TEXT NOT NULL CHECK(length(schedule_id)=36),
  scheduled_utc_ms INTEGER NOT NULL CHECK(scheduled_utc_ms BETWEEN 1 AND 253402300799999
                                           AND scheduled_utc_ms%60000=0),
  time_zone TEXT NOT NULL CHECK(length(time_zone) BETWEEN 1 AND 128),
  held INTEGER NOT NULL DEFAULT 0 CHECK(held IN (0,1)),
  identity_id TEXT NOT NULL,
  digest BLOB NOT NULL CHECK(length(digest)=32)
);
CREATE INDEX IF NOT EXISTS outbox_schedule_due
 ON outbox_schedules(scheduled_utc_ms, outbox_id) WHERE held=0;
PRAGMA user_version=23;
)SQL";
  // The snooze belongs to one cached source. A native provider can project
  // that source into other labels. Ordinary IMAP UIDs are folder-local.
  static_assert((imapMessageFlagDeleted | imapMessageFlagDraft | imapMessageFlagJunk) == 38);
  constexpr auto snoozes = R"SQL(
CREATE TABLE IF NOT EXISTS message_snoozes (
  message_id TEXT PRIMARY KEY NOT NULL REFERENCES messages(message_id) ON DELETE CASCADE,
  binding_generation INTEGER NOT NULL,
  native_id TEXT NOT NULL,
  until_utc_ms INTEGER NOT NULL CHECK(until_utc_ms BETWEEN 1 AND 253402300799999
                                      AND until_utc_ms%60000=0)
);
CREATE INDEX IF NOT EXISTS snooze_deadline ON message_snoozes(binding_generation,until_utc_ms);
CREATE UNIQUE INDEX IF NOT EXISTS snooze_native ON message_snoozes(native_id) WHERE native_id<>'';
CREATE INDEX IF NOT EXISTS messages_by_native ON messages(native_id) WHERE native_id<>'';
CREATE VIEW IF NOT EXISTS snoozed_members AS
  SELECT message_id,until_utc_ms FROM message_snoozes
  UNION ALL
  SELECT m.message_id,s.until_utc_ms FROM message_snoozes s
  CROSS JOIN messages m ON m.native_id=s.native_id AND m.binding_generation=s.binding_generation
  WHERE s.native_id<>'' AND m.native_id<>'' AND m.message_id<>s.message_id;
CREATE TRIGGER IF NOT EXISTS discard_changed_snooze AFTER UPDATE ON messages
WHEN OLD.native_id<>NEW.native_id OR OLD.rfc_message_id<>NEW.rfc_message_id
  OR OLD.imap_uid<>NEW.imap_uid OR OLD.binding_generation<>NEW.binding_generation
  OR OLD.folder_id<>NEW.folder_id OR (NEW.flags & 38)<>0
BEGIN
  DELETE FROM message_snoozes WHERE message_id=OLD.message_id;
END;
CREATE TRIGGER IF NOT EXISTS discard_folder_snoozes AFTER UPDATE ON folders
WHEN (OLD.special_use='inbox' OR OLD.included_in_inbox=1)
  AND NOT (NEW.special_use='inbox' OR (NEW.special_use='none' AND NEW.included_in_inbox=1))
BEGIN
  DELETE FROM message_snoozes WHERE message_id IN
    (SELECT message_id FROM messages WHERE folder_id=OLD.folder_id);
END;
PRAGMA user_version=24;
)SQL";
  constexpr auto mailboxOptions = R"SQL(
CREATE TABLE IF NOT EXISTS mailbox_options (
  singleton INTEGER PRIMARY KEY CHECK(singleton=1),
  revision INTEGER NOT NULL CHECK(revision>=1),
  color_slot TEXT NOT NULL,
  cache_limit INTEGER NOT NULL CHECK(cache_limit IN (16,64,128,256,512)),
  quiet_start INTEGER NOT NULL,
  quiet_end INTEGER NOT NULL,
  CHECK((quiet_start=-1 AND quiet_end=-1) OR
        (quiet_start BETWEEN 0 AND 1439 AND quiet_end BETWEEN 0 AND 1439 AND quiet_start<>quiet_end))
);
INSERT OR IGNORE INTO mailbox_options VALUES(1,1,'auto',128,-1,-1);
DROP TRIGGER IF EXISTS limit_message_text;
CREATE TRIGGER limit_message_text AFTER INSERT ON message_text
BEGIN
  DELETE FROM message_text WHERE rowid IN
    (SELECT rowid FROM message_text ORDER BY rowid DESC LIMIT -1
     OFFSET (SELECT cache_limit FROM mailbox_options WHERE singleton=1));
END;
PRAGMA user_version=25;
)SQL";
  const bool okay = (version != 0 || createProfileSchema(database)) &&
                    (version != 1 || execute(database, additionalTables)) &&
                    (version >= 3 || execute(database, draftColumns)) &&
                    (version >= 4 || execute(database, draftAttachments)) &&
                    (version >= 5 || execute(database, draftCreation)) &&
                    (version >= 6 || execute(database, imapMetadata)) &&
                    (version >= 7 || execute(database, mailboxPages)) &&
                    (version >= 8 || execute(database, messageText)) &&
                    (version >= 9 || execute(database, formattedText)) &&
                    (version >= 10 || execute(database, attachmentInventory)) &&
                    (version >= 11 || execute(database, replyMetadata)) &&
                    (version >= 12 || execute(database, senderMetadata)) &&
                    (version >= 13 || execute(database, outboxReviews)) &&
                    (version >= 14 || execute(database, preparations)) &&
                    (!rebuildSubmissions || execute(database, renameSubmissions)) &&
                    execute(database, submissions) &&
                    (version != 15 || execute(database, migrateFastmail)) &&
                    (!rebuildSubmissions || execute(database, migrateSubmissions)) &&
                    (hasColumns(database, u"folders", {QStringLiteral("arrival_mark")}) ||
                     execute(database, "ALTER TABLE folders ADD COLUMN arrival_mark "
                                       "INTEGER NOT NULL DEFAULT -1 CHECK(arrival_mark>=-1)")) &&
                    execute(database, arrivals) && execute(database, signatures) &&
                    execute(database, recipients) && execute(database, templates) &&
                    execute(database, schedules) && execute(database, snoozes) &&
                    (hasColumns(database, u"folders", {QStringLiteral("muted")}) ||
                     execute(database, "ALTER TABLE folders ADD COLUMN muted "
                                       "INTEGER NOT NULL DEFAULT 0 CHECK(muted IN (0,1))")) &&
                    execute(database, mailboxOptions) &&
                    (hasColumns(database, u"message_text", {QStringLiteral("links_json")}) ||
                     execute(database, "ALTER TABLE message_text ADD COLUMN links_json "
                                       "TEXT NOT NULL DEFAULT '' "
                                       "CHECK(length(CAST(links_json AS BLOB))<=65536)")) &&
                    (hasColumns(database, u"drafts", {QStringLiteral("formatting")}) ||
                     execute(database, "ALTER TABLE drafts ADD COLUMN formatting "
                                       "TEXT NOT NULL DEFAULT '' "
                                       "CHECK(length(CAST(formatting AS BLOB))<=8192)")) &&
                    (hasColumns(database, u"draft_revisions", {QStringLiteral("formatting")}) ||
                     execute(database, "ALTER TABLE draft_revisions ADD COLUMN formatting "
                                       "TEXT NOT NULL DEFAULT '' "
                                       "CHECK(length(CAST(formatting AS BLOB))<=8192)")) &&
                    protectCachedNotes(database) &&
                    execute(database, "CREATE TABLE IF NOT EXISTS mailbox_proofs ("
                                      "kind TEXT PRIMARY KEY CHECK(kind IN ('inventory','sender')),"
                                      "binding_receipt TEXT NOT NULL,binding_generation INTEGER NOT NULL,"
                                      "fingerprint TEXT NOT NULL CHECK(length(fingerprint)=64))") &&
                    execute(database, "PRAGMA user_version=29") &&
                    execute(database, conversationIndexes) && commit(database);
  if (!okay)
    rollback(database);
  return okay;
}

[[nodiscard]] quint64 readUnsignedColumn(sqlite3_stmt *statement,
                                        const int column) {
  const auto value = sqlite3_column_int64(statement, column);
  return value < 0 ? 0 : static_cast<quint64>(value);
}

[[nodiscard]] std::optional<quint64>
readOptionalUnsignedColumn(sqlite3_stmt *statement, const int column) {
  if (sqlite3_column_type(statement, column) == SQLITE_NULL)
    return std::nullopt;
  const auto value = sqlite3_column_int64(statement, column);
  if (value < 0)
    return std::nullopt;
  return static_cast<quint64>(value);
}

[[nodiscard]] QString readTextColumn(sqlite3_stmt *statement,
                                    const int column) {
  const auto *value = sqlite3_column_text(statement, column);
  return value ? QString::fromUtf8(reinterpret_cast<const char *>(value),
                                   sqlite3_column_bytes(statement, column))
               : QString{};
}

[[nodiscard]] bool validTemplate(const MailTemplate &item) {
  return validUuid(item.id) && validSqliteUnsigned(item.revision) &&
         validSingleLine(item.name, maximumTemplateName) &&
         !item.name.isEmpty() && item.name == item.name.trimmed() &&
         validSingleLine(item.subject, maximumTemplateSubject) &&
         validBoundedText(item.plainBody, maximumTemplateBody, true) &&
         (!item.subject.trimmed().isEmpty() || !item.plainBody.trimmed().isEmpty());
}

[[nodiscard]] bool validDraft(const LocalDraft &draft) {
  return validUuid(draft.draftId) && validSingleLine(draft.to, 4096) &&
         validSingleLine(draft.cc, 4096) && validSingleLine(draft.bcc, 4096) &&
         validSingleLine(draft.subject, 998) &&
         validBoundedText(draft.plainBody, maximumStoredText, true) &&
         EmailFormatting::valid(draft.plainBody, draft.formatting) &&
         (draft.signatureRange.isEmpty() ||
          (draft.identitySpecified && !draft.identityId.isEmpty() &&
           EmailSignature::validRange(draft.signatureRange, draft.plainBody))) &&
         EmailThread::valid(draft.inReplyTo, draft.references);
}

// SQLite's built-in case-insensitive LIKE only folds ASCII and treats % and _
// as wildcards. Keep literal Unicode matching inside the paginated query.
void draftContains(sqlite3_context *context, int, sqlite3_value **values) {
  const auto *text = static_cast<const char16_t *>(sqlite3_value_text16(values[0]));
  if (!text) {
    sqlite3_result_error_nomem(context);
    return;
  }
  const auto &search = *static_cast<const QStringView *>(sqlite3_user_data(context));
  const QStringView field(text, sqlite3_value_bytes16(values[0]) / 2);
  sqlite3_result_int(context, field.contains(search, Qt::CaseInsensitive));
}

[[nodiscard]] bool readDraftRow(sqlite3_stmt *row, LocalDraft &draft, bool summary) {
  draft.draftId = readTextColumn(row, 0);
  draft.revision = readUnsignedColumn(row, 1);
  draft.updatedUtcMs = sqlite3_column_int64(row, 2);
  const auto interrupted = sqlite3_column_int(row, 3);
  draft.interrupted = interrupted == 1;
  draft.to = readTextColumn(row, 4);
  draft.subject = readTextColumn(row, 5);
  draft.createdUtcMs = sqlite3_column_int64(row, 6);
  if (summary) {
    const auto count = sqlite3_column_int64(row, 7);
    if (count < 0 || count > EmailAttachment::maxFiles)
      return false;
    draft.attachmentCount = static_cast<quint32>(count);
  } else {
    draft.cc = readTextColumn(row, 7);
    draft.bcc = readTextColumn(row, 8);
    draft.plainBody = readTextColumn(row, 9);
    draft.inReplyTo = readTextColumn(row, 10);
    draft.references = readTextColumn(row, 11);
    draft.formatting = readTextColumn(row, 14);
    if (sqlite3_column_type(row, 12) != SQLITE_NULL) {
      draft.identityId = readTextColumn(row, 12);
      draft.identityAddress = readTextColumn(row, 13);
      draft.identitySpecified = true;
      if (!EmailIdentity::valid({{draft.identityId, draft.identityAddress, {}, false}}))
        return false;
    }
  }
  return draft.revision && draft.updatedUtcMs > 0 && draft.createdUtcMs > 0 &&
         (interrupted == 0 || interrupted == 1) && validDraft(draft);
}

[[nodiscard]] bool bindText(sqlite3_stmt *statement, const int index,
                            QStringView value) {
  const auto encoded = value.toString().toUtf8();
  return sqlite3_bind_text(statement, index, encoded.constData(), encoded.size(),
                           SQLITE_TRANSIENT) == SQLITE_OK;
}

// Old profiles may already include Notes in All Inboxes or a saved search.
// Make those folders unavailable before the first offline query. Leave the
// cache intact until routine provider reconciliation.
bool protectCachedNotes(sqlite3 *database) {
  Statement folders;
  if (!folders.prepare(database, "SELECT folder_id,COALESCE(NULLIF(display_path,''),server_name),delimiter "
                                 "FROM folders WHERE provider_id='fastmail'"))
    return false;
  QStringList protectedIds;
  int step;
  while ((step = sqlite3_step(folders.get())) == SQLITE_ROW) {
    if (fastmailNotesPath(readTextColumn(folders.get(), 1), readTextColumn(folders.get(), 2)))
      protectedIds.append(readTextColumn(folders.get(), 0));
  }
  if (step != SQLITE_DONE)
    return false;
  for (const auto &id : protectedIds) {
    Statement update;
    if (!update.prepare(database, "UPDATE folders SET selectable=0,included_in_inbox=0 WHERE folder_id=?") ||
        !bindText(update.get(), 1, id) || sqlite3_step(update.get()) != SQLITE_DONE)
      return false;
  }
  return true;
}

[[nodiscard]] bool bindUnsigned(sqlite3_stmt *statement, const int index,
                                const quint64 value) {
  if (value > static_cast<quint64>(std::numeric_limits<sqlite3_int64>::max()))
    return false;
  return sqlite3_bind_int64(statement, index,
                            static_cast<sqlite3_int64>(value)) == SQLITE_OK;
}

// Only rebind local choices. A fresh receipt must start a fresh sync, even
// when its first check finds the same mailbox with a much newer head page.
[[nodiscard]] bool carryMailboxChoices(sqlite3 *db, quint64 previous, quint64 generation) {
  Statement folders;
  if (!folders.prepare(db,
        "UPDATE folders SET binding_generation=?,sync_cursor='',oldest_uid=0,"
        "arrival_mark=-1,uid_next=0,highest_mod_sequence=0 WHERE binding_generation=?") ||
      !bindUnsigned(folders.get(), 1, generation) ||
      !bindUnsigned(folders.get(), 2, previous) ||
      sqlite3_step(folders.get()) != SQLITE_DONE)
    return false;

  // Changing the generation intentionally discards cached text and fires
  // discard_changed_snooze. Restore only the captured deadlines, not the
  // other message rows. Normal inventory and UID validity checks follow.
  Statement keep;
  Statement messages;
  Statement restore;
  return keep.prepare(db,
           "CREATE TEMP TABLE kept_snoozes AS SELECT s.message_id,s.native_id,s.until_utc_ms "
           "FROM message_snoozes s JOIN messages m USING(message_id) "
           "WHERE s.binding_generation=?1 AND m.binding_generation=?1") &&
      bindUnsigned(keep.get(), 1, previous) && sqlite3_step(keep.get()) == SQLITE_DONE &&
      messages.prepare(db,
          "UPDATE messages SET binding_generation=? WHERE message_id IN "
          "(SELECT message_id FROM kept_snoozes)") &&
      bindUnsigned(messages.get(), 1, generation) && sqlite3_step(messages.get()) == SQLITE_DONE &&
      restore.prepare(db,
          "INSERT INTO message_snoozes(message_id,binding_generation,native_id,until_utc_ms) "
          "SELECT message_id,?,native_id,until_utc_ms FROM kept_snoozes") &&
      bindUnsigned(restore.get(), 1, generation) && sqlite3_step(restore.get()) == SQLITE_DONE;
}

[[nodiscard]] bool reconcileSenderChoices(sqlite3 *db, const ProfileScope &scope,
                                          const QString &oldReceipt, quint64 oldGeneration) {
  // Keep the choice private until a fresh sender lookup verifies the same
  // identity. Neither a folder list nor a fingerprint grants sending rights.
  if (oldGeneration) {
    for (const auto *sql : {
        "UPDATE sender_settings SET binding_receipt=?,binding_generation=?,available=0 "
        "WHERE binding_receipt=? AND binding_generation=?",
        "UPDATE identity_signatures SET binding_receipt=?,binding_generation=? "
        "WHERE binding_receipt=? AND binding_generation=?"}) {
      Statement update;
      if (!update.prepare(db, sql) || !bindText(update.get(), 1, scope.bindingReceipt) ||
          !bindUnsigned(update.get(), 2, scope.generation) ||
          !bindText(update.get(), 3, oldReceipt) || !bindUnsigned(update.get(), 4, oldGeneration) ||
          sqlite3_step(update.get()) != SQLITE_DONE)
        return false;
    }
  }
  for (const auto *sql : {
      "DELETE FROM sender_settings WHERE binding_receipt<>? OR binding_generation<>?",
      "DELETE FROM identity_signatures WHERE binding_receipt<>? OR binding_generation<>?"}) {
    Statement remove;
    if (!remove.prepare(db, sql) || !bindText(remove.get(), 1, scope.bindingReceipt) ||
        !bindUnsigned(remove.get(), 2, scope.generation) || sqlite3_step(remove.get()) != SQLITE_DONE)
      return false;
  }
  return execute(db, "DELETE FROM verified_senders WHERE NOT EXISTS "
                     "(SELECT 1 FROM sender_settings WHERE available=1)");
}

// Sender verification can succeed independently of a failed inventory
// write. Keep the two proofs separate and update each with its own data.
[[nodiscard]] bool confirmMailbox(sqlite3 *db, const ProfileScope &scope,
                                  QStringView fingerprint, QStringView kind) {
  if (fingerprint.isEmpty())
    return true;
  Statement read;
  if (!read.prepare(db, "SELECT binding_receipt,binding_generation,fingerprint "
                        "FROM mailbox_proofs WHERE kind=?") ||
      !bindText(read.get(), 1, kind))
    return false;
  const int step = sqlite3_step(read.get());
  if (step != SQLITE_ROW && step != SQLITE_DONE)
    return false;
  const auto receipt = step == SQLITE_ROW ? readTextColumn(read.get(), 0) : QString{};
  const auto generation = step == SQLITE_ROW ? readUnsignedColumn(read.get(), 1) : 0;
  const bool same = step == SQLITE_ROW && readTextColumn(read.get(), 2) == fingerprint;
  if (receipt == scope.bindingReceipt && generation == scope.generation)
    return same;
  if (kind == u"sender") {
    if (!reconcileSenderChoices(db, scope, receipt, same ? generation : 0))
      return false;
  } else if (same && !carryMailboxChoices(db, generation, scope.generation)) {
    return false;
  }
  Statement record;
  return record.prepare(db,
             "INSERT OR REPLACE INTO mailbox_proofs(kind,binding_receipt,binding_generation,"
             "fingerprint) VALUES(?,?,?,?)") &&
      bindText(record.get(), 1, kind) && bindText(record.get(), 2, scope.bindingReceipt) &&
      bindUnsigned(record.get(), 3, scope.generation) && bindText(record.get(), 4, fingerprint) &&
      sqlite3_step(record.get()) == SQLITE_DONE;
}

[[nodiscard]] IdentityResult senderDirectory(sqlite3 *database,
                                              const ProfileScope &scope,
                                              bool withSignatures = false) {
  Statement rows;
  if (!rows.prepare(database,
                    "SELECT s.default_id,i.identity_id,i.address,i.display_name,i.preferred,"
                    "g.signature,g.new_messages,g.replies,g.placement "
                    "FROM sender_settings s LEFT JOIN verified_senders i ON 1 "
                    "LEFT JOIN identity_signatures g ON ?3 AND g.identity_id=i.identity_id "
                    "AND g.address=i.address AND g.binding_receipt=s.binding_receipt "
                    "AND g.binding_generation=s.binding_generation "
                    "WHERE s.singleton=1 AND s.binding_receipt=?1 AND "
                    "s.binding_generation=?2 AND s.available=1 ORDER BY i.rowid LIMIT 101") ||
      !bindText(rows.get(), 1, scope.bindingReceipt) ||
      !bindUnsigned(rows.get(), 2, scope.generation) ||
      sqlite3_bind_int(rows.get(), 3, withSignatures) != SQLITE_OK)
    return {{StorageError::StorageFailure, QStringLiteral("identity-read-failed")}};
  IdentityResult result;
  int step;
  while ((step = sqlite3_step(rows.get())) == SQLITE_ROW) {
    result.available = true;
    result.defaultId = readTextColumn(rows.get(), 0);
    if (sqlite3_column_type(rows.get(), 1) != SQLITE_NULL)
      result.identities.append({readTextColumn(rows.get(), 1), readTextColumn(rows.get(), 2),
                                readTextColumn(rows.get(), 3), sqlite3_column_int(rows.get(), 4) != 0});
    if (sqlite3_column_type(rows.get(), 5) != SQLITE_NULL) {
      const QVariantMap signature{
          {QStringLiteral("text"), readTextColumn(rows.get(), 5)},
          {QStringLiteral("newMessages"), sqlite3_column_int(rows.get(), 6) != 0},
          {QStringLiteral("replies"), sqlite3_column_int(rows.get(), 7) != 0},
          {QStringLiteral("placement"), readTextColumn(rows.get(), 8)}};
      if (!EmailSignature::valid(signature))
        return {{StorageError::StorageFailure, QStringLiteral("signature-read-failed")}};
      result.signatures.insert(result.identities.last().id, signature);
    }
  }
  if (step != SQLITE_DONE || !EmailIdentity::valid(result.identities) ||
      (!result.defaultId.isEmpty() &&
       std::ranges::find(result.identities, result.defaultId, &SendingIdentity::id) ==
           result.identities.end()))
    return {{StorageError::StorageFailure, QStringLiteral("identity-read-failed")}};
  return result;
}

// Invalidate local queues in the same commit as the disappearing sender.
// Restoring a directory never resumes work without an explicit recheck.
[[nodiscard]] bool invalidateQueuedSenders(sqlite3 *db, const ProfileScope &scope,
                                           bool available) {
  Statement review;
  Statement update;
  return review.prepare(db, R"SQL(
UPDATE outbox_reviews SET issue=? WHERE binding_generation=? AND outbox_id IN (
  SELECT o.outbox_id FROM outbox o JOIN draft_senders d USING(draft_id)
  WHERE o.binding_receipt=? AND o.state IN ('queued','retryable') AND NOT EXISTS (
    SELECT 1 FROM verified_senders v WHERE v.identity_id=d.identity_id
      AND v.address=d.address COLLATE NOCASE))
)SQL") &&
         bindText(review.get(), 1, available ? u"invalid-identity" : u"unavailable-identity") &&
         bindUnsigned(review.get(), 2, scope.generation) &&
         bindText(review.get(), 3, scope.bindingReceipt) &&
         sqlite3_step(review.get()) == SQLITE_DONE &&
         update.prepare(db, R"SQL(
UPDATE outbox SET state=CASE WHEN ? THEN 'user-action' ELSE 'retryable' END,
  updated_utc_ms=? WHERE binding_receipt=? AND state IN ('queued','retryable')
  AND outbox_id IN (SELECT outbox_id FROM outbox_reviews WHERE binding_generation=? AND issue=?)
)SQL") &&
         sqlite3_bind_int(update.get(), 1, available) == SQLITE_OK &&
         sqlite3_bind_int64(update.get(), 2, QDateTime::currentMSecsSinceEpoch()) == SQLITE_OK &&
         bindText(update.get(), 3, scope.bindingReceipt) &&
         bindUnsigned(update.get(), 4, scope.generation) &&
         bindText(update.get(), 5, available ? u"invalid-identity" : u"unavailable-identity") &&
         sqlite3_step(update.get()) == SQLITE_DONE &&
         execute(db, "UPDATE outbox_schedules SET held=1 WHERE held=0 AND outbox_id IN "
                     "(SELECT outbox_id FROM outbox WHERE state<>'queued')");
}

[[nodiscard]] StorageResult updateDraftSender(sqlite3 *database,
                                               const ProfileScope &scope,
                                               const LocalDraft &draft) {
  const auto directory = senderDirectory(database, scope);
  if (!directory.ok())
    return directory;
  const auto &identities = directory.identities;
  const auto it = std::ranges::find(identities, draft.identityId, &SendingIdentity::id);
  const bool clear = draft.identityId.isEmpty();
  if (clear ? !identities.isEmpty() : it == identities.end())
    return {StorageError::InvalidValue, QStringLiteral("invalid-draft-identity")};

  Statement save;
  if (!save.prepare(database, clear
          ? "DELETE FROM draft_senders WHERE draft_id=?"
          : "INSERT OR REPLACE INTO draft_senders(draft_id,identity_id,address) VALUES(?,?,?)") ||
      !bindText(save.get(), 1, draft.draftId) ||
      (!clear && (!bindText(save.get(), 2, it->id) || !bindText(save.get(), 3, it->address))) ||
      sqlite3_step(save.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, QStringLiteral("draft-identity-write-failed")};
  return {};
}

[[nodiscard]] bool readAttachments(sqlite3 *database, LocalDraft &draft) {
  Statement files;
  if (!files.prepare(database,
                     "SELECT attachment_id,name,position,data FROM draft_attachments "
                     "WHERE draft_id=? ORDER BY position") ||
      !bindText(files.get(), 1, draft.draftId))
    return false;
  auto &attachments = draft.attachments.emplace();
  int remaining = EmailAttachment::maxTotalBytes;
  int step;
  while ((step = sqlite3_step(files.get())) == SQLITE_ROW) {
    auto *row = files.get();
    if (attachments.size() >= EmailAttachment::maxFiles ||
        sqlite3_column_int64(row, 2) != attachments.size() ||
        sqlite3_column_type(row, 3) != SQLITE_BLOB)
      return false;
    const auto id = readTextColumn(row, 0);
    const auto name = readTextColumn(row, 1);
    const int size = sqlite3_column_bytes(row, 3);
    if (!validUuid(id) || !EmailAttachment::validName(name) ||
        size > EmailAttachment::maxFileBytes || size > remaining)
      return false;
    const auto *data = static_cast<const char *>(sqlite3_column_blob(row, 3));
    if (!data && size)
      return false;
    attachments.push_back({id, name, QByteArray(data, size)});
    remaining -= size;
  }
  draft.attachmentCount = static_cast<quint32>(attachments.size());
  return step == SQLITE_DONE;
}

[[nodiscard]] DraftReadResult loadDraft(sqlite3 *database, QStringView draftId,
                                        bool includeQueued, bool withSignatureRange = false) {
  Statement row;
  if (!row.prepare(database,
                   "SELECT draft_id,revision,updated_utc_ms,interrupted,"
                   "recipients_to,subject,created_utc_ms,recipients_cc,recipients_bcc,plain_body,"
                   "in_reply_to,thread_refs,identity_id,address,formatting,"
                   "block_start,block_length,quote_start FROM drafts "
                   "LEFT JOIN draft_threads USING(draft_id) "
                   "LEFT JOIN draft_senders USING(draft_id) "
                   "LEFT JOIN draft_signature_ranges USING(draft_id) "
                   "WHERE draft_id=? AND (? OR NOT EXISTS "
                   "(SELECT 1 FROM outbox WHERE outbox.draft_id=drafts.draft_id))") ||
      !bindText(row.get(), 1, draftId) ||
      sqlite3_bind_int(row.get(), 2, includeQueued) != SQLITE_OK)
    return {{StorageError::StorageFailure, QStringLiteral("draft-read-failed")}};
  const int step = sqlite3_step(row.get());
  if (step == SQLITE_DONE)
    return {{StorageError::NotFound, QStringLiteral("draft-not-found")}};
  LocalDraft draft;
  // Keep the draft cursor open while loading files so both reads use the
  // same SQLite snapshot, even across a concurrent commit.
  if (step != SQLITE_ROW || !readDraftRow(row.get(), draft, false))
    return {{StorageError::StorageFailure, QStringLiteral("draft-read-failed")}};
  // The body is authoritative. A stale editor marker must not make a
  // recoverable message unreadable or change any of its text.
  if (withSignatureRange && !draft.identityId.isEmpty() &&
      sqlite3_column_type(row.get(), 15) != SQLITE_NULL) {
    const QVariantMap range{
        {QStringLiteral("start"), sqlite3_column_int(row.get(), 15)},
        {QStringLiteral("length"), sqlite3_column_int(row.get(), 16)},
        {QStringLiteral("quote"), sqlite3_column_int(row.get(), 17)}};
    if (EmailSignature::validRange(range, draft.plainBody))
      draft.signatureRange = range;
  }
  if (!readAttachments(database, draft))
    return {{StorageError::StorageFailure, QStringLiteral("invalid-attachments")},
            {.draftId = draft.draftId, .revision = draft.revision}};
  if (sqlite3_step(row.get()) != SQLITE_DONE)
    return {{StorageError::StorageFailure, QStringLiteral("draft-read-failed")}};
  return {{}, std::move(draft)};
}

[[nodiscard]] bool recordRevision(sqlite3 *database, QStringView draftId,
                                  quint64 revision) {
  Statement history;
  Statement trim;
  return history.prepare(database, R"SQL(
INSERT INTO draft_revisions(draft_id,revision,subject,plain_body,updated_utc_ms,
                            recipients_to,recipients_cc,recipients_bcc,formatting)
SELECT draft_id,revision,subject,plain_body,updated_utc_ms,recipients_to,
       recipients_cc,recipients_bcc,formatting FROM drafts WHERE draft_id=?
)SQL") &&
         bindText(history.get(), 1, draftId) &&
         sqlite3_step(history.get()) == SQLITE_DONE && sqlite3_changes(database) == 1 &&
         trim.prepare(database, "DELETE FROM draft_revisions WHERE draft_id=? AND revision<=?") &&
         bindText(trim.get(), 1, draftId) &&
         sqlite3_bind_int64(trim.get(), 2, static_cast<qint64>(revision) - maximumDraftHistory) ==
             SQLITE_OK &&
         sqlite3_step(trim.get()) == SQLITE_DONE;
}

[[nodiscard]] bool bindData(sqlite3_stmt *row, int index, const QByteArray &data) {
  // SQLite binds a null pointer as SQL NULL, even for a zero-byte file.
  return sqlite3_bind_blob(row, index, data.isEmpty() ? "" : data.constData(),
                           static_cast<int>(data.size()), SQLITE_STATIC) == SQLITE_OK;
}

// The caller owns the draft's write transaction and has checked the revision.
// A normal text autosave only needs the existing IDs and byte counts.
[[nodiscard]] StorageResult updateAttachments(
    sqlite3 *database, QStringView draftId,
    const QVector<DraftAttachment> &attachments) {
  const StorageResult invalid{StorageError::InvalidValue,
                              QStringLiteral("invalid-draft-attachment")};
  const StorageResult failed{StorageError::StorageFailure,
                             QStringLiteral("draft-attachment-update-failed")};
  if (attachments.size() > EmailAttachment::maxFiles)
    return invalid;
  struct StoredFile {
    qint64 position;
    qint64 size;
  };
  QHash<QString, StoredFile> existing;
  Statement files;
  if (!files.prepare(database,
                     "SELECT attachment_id,position,length(data) "
                     "FROM draft_attachments WHERE draft_id=?") ||
      !bindText(files.get(), 1, draftId))
    return failed;
  int step;
  while ((step = sqlite3_step(files.get())) == SQLITE_ROW) {
    if (existing.size() >= EmailAttachment::maxFiles)
      return failed;
    existing.insert(readTextColumn(files.get(), 0),
                    StoredFile{sqlite3_column_int64(files.get(), 1),
                               sqlite3_column_int64(files.get(), 2)});
  }
  if (step != SQLITE_DONE)
    return failed;

  QSet<QString> selected;
  qint64 remaining = EmailAttachment::maxTotalBytes;
  for (qsizetype i = 0; i < attachments.size(); ++i) {
    const auto &file = attachments.at(i);
    if (!validUuid(file.id) || selected.contains(file.id) ||
        (file.data ? !EmailAttachment::validName(file.name) : !file.name.isEmpty()))
      return invalid;
    selected.insert(file.id);
    const auto stored = existing.constFind(file.id);
    if (!file.data && stored == existing.cend())
      return invalid;
    const auto size = file.data ? file.data->size() : stored->size;
    if (size < 0 || size > EmailAttachment::maxFileBytes || size > remaining)
      return invalid;
    remaining -= size;

    if (stored == existing.cend()) {
      Statement insert;
      if (!insert.prepare(database,
                          "INSERT INTO draft_attachments "
                          "(draft_id,attachment_id,position,name,data) VALUES(?,?,?,?,?)") ||
          !bindText(insert.get(), 1, draftId) || !bindText(insert.get(), 2, file.id) ||
          !bindUnsigned(insert.get(), 3, i) || !bindText(insert.get(), 4, file.name) ||
          !bindData(insert.get(), 5, *file.data) ||
          sqlite3_step(insert.get()) != SQLITE_DONE || sqlite3_changes(database) != 1)
        return failed;
      continue;
    }

    if (file.data) {
      // A complete draft read may be saved back unchanged. An existing ID
      // cannot be repurposed for a different file.
      Statement match;
      if (!match.prepare(database,
                         "SELECT 1 FROM draft_attachments WHERE draft_id=? "
                         "AND attachment_id=? AND name=? AND data=?") ||
          !bindText(match.get(), 1, draftId) || !bindText(match.get(), 2, file.id) ||
          !bindText(match.get(), 3, file.name) || !bindData(match.get(), 4, *file.data))
        return failed;
      const int result = sqlite3_step(match.get());
      if (result != SQLITE_ROW)
        return result == SQLITE_DONE ? invalid : failed;
    }
    if (stored->position != i) {
      Statement move;
      if (!move.prepare(database,
                        "UPDATE draft_attachments SET position=? WHERE draft_id=? "
                        "AND attachment_id=?") ||
          !bindUnsigned(move.get(), 1, i) || !bindText(move.get(), 2, draftId) ||
          !bindText(move.get(), 3, file.id) || sqlite3_step(move.get()) != SQLITE_DONE ||
          sqlite3_changes(database) != 1)
        return failed;
    }
    existing.remove(file.id);
  }

  for (const auto &id : existing.keys()) {
    Statement remove;
    if (!remove.prepare(database,
                        "DELETE FROM draft_attachments WHERE draft_id=? AND attachment_id=?") ||
        !bindText(remove.get(), 1, draftId) || !bindText(remove.get(), 2, id) ||
        sqlite3_step(remove.get()) != SQLITE_DONE || sqlite3_changes(database) != 1)
      return failed;
  }
  return {};
}

[[nodiscard]] bool bindOptionalUnsigned(
    sqlite3_stmt *statement, const int index,
    const std::optional<quint64> value) {
  return value ? bindUnsigned(statement, index, *value)
               : sqlite3_bind_null(statement, index) == SQLITE_OK;
}

[[nodiscard]] qint64 nowMilliseconds() {
  return QDateTime::currentDateTimeUtc().toMSecsSinceEpoch();
}

[[nodiscard]] bool validScheduleTime(qint64 utcMs) {
  return utcMs > 0 && utcMs <= 253402300799999LL && utcMs % 60000 == 0;
}

[[nodiscard]] bool validScheduleZone(const QString &zone) {
  return zone == u"UTC" || (!zone.isEmpty() && zone.size() <= 128 && !zone.contains(u':') &&
                            QTimeZone::availableTimeZoneIds().contains(zone.toUtf8()));
}

[[nodiscard]] bool holdSchedules(sqlite3 *database) {
  return execute(database, "UPDATE outbox_schedules SET held=1 WHERE held=0");
}

[[nodiscard]] bool validOutboxState(QStringView state) {
  static const QStringList states{
      QStringLiteral("queued"),      QStringLiteral("preparing"),
      QStringLiteral("submitting"),  QStringLiteral("accepted"),
      QStringLiteral("filing"),      QStringLiteral("complete"),
      QStringLiteral("retryable"),   QStringLiteral("user-action"),
      QStringLiteral("unknown")};
  return states.contains(state.toString());
}

[[nodiscard]] bool validMutationKind(QStringView kind) {
  static const QStringList kinds{
      QStringLiteral("mark-read"), QStringLiteral("flag"),
      QStringLiteral("move"), QStringLiteral("trash"),
      QStringLiteral("restore"), QStringLiteral("junk"),
      QStringLiteral("not-junk")};
  return kinds.contains(kind.toString());
}

[[nodiscard]] SyncSettings readSyncSettings(sqlite3_stmt *row, int index) {
  if (sqlite3_column_type(row, index) == SQLITE_NULL)
    return {};
  const auto preview = readTextColumn(row, index + 4);
  if (!validPreview(preview) || !validSyncInterval(sqlite3_column_int64(row, index)))
    return {};
  return {sqlite3_column_int(row, index), sqlite3_column_int(row, index + 1) == 1,
          sqlite3_column_int(row, index + 2) == 1, sqlite3_column_int(row, index + 3) == 1,
          preview};
}

[[nodiscard]] bool validBooleanColumn(sqlite3_stmt *row, int column) {
  if (sqlite3_column_type(row, column) != SQLITE_INTEGER)
    return false;
  const auto value = sqlite3_column_int64(row, column);
  return value == 0 || value == 1;
}

[[nodiscard]] std::optional<EmailPreferences> readPreferences(sqlite3 *database) {
  EmailPreferences result;
  Statement statement;
  if (!statement.prepare(
          database,
          "SELECT background_enabled,remote_images_default,"
          "notification_preview,message_list_density,reading_pane,conversation_view,"
          "undo_send_seconds,attachment_reminders FROM app_preferences WHERE singleton=1") ||
      sqlite3_step(statement.get()) != SQLITE_ROW ||
      sqlite3_column_type(statement.get(), 6) != SQLITE_INTEGER ||
      !validUndoSendSeconds(sqlite3_column_int64(statement.get(), 6)) ||
      !validBooleanColumn(statement.get(), 7))
    return std::nullopt;
  result.backgroundEnabled = sqlite3_column_int(statement.get(), 0) != 0;
  result.remoteImagesDefault = sqlite3_column_int(statement.get(), 1) != 0;
  const auto preview = readTextColumn(statement.get(), 2);
  if (preview == QStringLiteral("count"))
    result.notificationPreview = NotificationPreview::CountOnly;
  else if (preview == QStringLiteral("sender-subject"))
    result.notificationPreview = NotificationPreview::SenderAndSubject;
  result.messageListDensity = readTextColumn(statement.get(), 3);
  result.readingPane = readTextColumn(statement.get(), 4);
  result.conversationView = sqlite3_column_int(statement.get(), 5) != 0;
  result.undoSendSeconds = sqlite3_column_int(statement.get(), 6);
  result.attachmentReminders = sqlite3_column_int(statement.get(), 7) != 0;
  return result;
}

[[nodiscard]] bool hasColumns(sqlite3 *database, QStringView table,
                              const QStringList &required) {
  const auto sql = QStringLiteral("PRAGMA table_info(%1)").arg(table.toString());
  Statement statement;
  const auto encoded = sql.toUtf8();
  if (!statement.prepare(database, encoded.constData()))
    return false;
  QSet<QString> columns;
  int step = SQLITE_ROW;
  while ((step = sqlite3_step(statement.get())) == SQLITE_ROW)
    columns.insert(readTextColumn(statement.get(), 1));
  if (step != SQLITE_DONE)
    return false;
  for (const auto &column : required) {
    if (!columns.contains(column))
      return false;
  }
  return true;
}

[[nodiscard]] bool validCatalogShape(sqlite3 *database) {
  if (!hasColumns(database, u"engine_state",
                  {QStringLiteral("singleton"), QStringLiteral("revision"),
                   QStringLiteral("quiesced"),
                   QStringLiteral("quiesce_generation"),
                   QStringLiteral("quiesce_request_id")}) ||
      !hasColumns(database, u"app_preferences",
                  {QStringLiteral("singleton"),
                   QStringLiteral("background_enabled"),
                   QStringLiteral("remote_images_default"),
                   QStringLiteral("notification_preview"),
                   QStringLiteral("message_list_density"),
                   QStringLiteral("reading_pane"),
                   QStringLiteral("conversation_view"),
                   QStringLiteral("undo_send_seconds"),
                   QStringLiteral("attachment_reminders")}) ||
      !hasColumns(database, u"profiles",
                  {QStringLiteral("profile_id"), QStringLiteral("account_id"),
                   QStringLiteral("connection_id"),
                   QStringLiteral("adapter_kind"),
                   QStringLiteral("binding_receipt"),
                   QStringLiteral("binding_generation"),
                   QStringLiteral("consumer_enabled"),
                   QStringLiteral("background_enabled"),
                   QStringLiteral("pause_generation"),
                   QStringLiteral("activation_state"),
                   QStringLiteral("allowed_resource_ids"),
                   QStringLiteral("sending_identity_ids")}) ||
      !hasColumns(database, u"profiles", {QStringLiteral("conversation_view")}) ||
      !hasColumns(database, u"sync_settings",
                  {QStringLiteral("profile_id"), QStringLiteral("interval_minutes"),
                   QStringLiteral("allow_metered"), QStringLiteral("pause_on_battery"),
                   QStringLiteral("notifications_enabled"), QStringLiteral("preview")}) ||
      !hasColumns(database, u"profile_retirements",
                  {QStringLiteral("profile_id"),
                   QStringLiteral("account_id"),
                   QStringLiteral("connection_id"),
                   QStringLiteral("binding_receipt"),
                   QStringLiteral("pause_generation"),
                   QStringLiteral("retired_utc_ms")}))
    return false;

  Statement state;
  if (!state.prepare(database,
                     "SELECT singleton,revision,quiesced,quiesce_generation,"
                     "quiesce_request_id "
                     "FROM engine_state") ||
      sqlite3_step(state.get()) != SQLITE_ROW)
    return false;
  const auto singleton = sqlite3_column_int(state.get(), 0);
  const auto revision = sqlite3_column_int64(state.get(), 1);
  const auto quiesced = sqlite3_column_int(state.get(), 2);
  const auto generation = sqlite3_column_int64(state.get(), 3);
  const auto requestId = readTextColumn(state.get(), 4);
  if (sqlite3_step(state.get()) != SQLITE_DONE || singleton != 1 ||
      revision < 1 || (quiesced != 0 && quiesced != 1) || generation < 0 ||
      (quiesced == 0 && (generation != 0 || !requestId.isEmpty())) ||
      (quiesced == 1 && (generation == 0 || !validUuid(requestId))))
    return false;

  Statement preferences;
  if (!preferences.prepare(
          database,
          "SELECT singleton,background_enabled,remote_images_default,"
          "notification_preview,message_list_density,reading_pane,"
          "conversation_view,undo_send_seconds,attachment_reminders FROM app_preferences") ||
      sqlite3_step(preferences.get()) != SQLITE_ROW ||
      sqlite3_column_type(preferences.get(), 7) != SQLITE_INTEGER ||
      !validUndoSendSeconds(sqlite3_column_int64(preferences.get(), 7)) ||
      !validBooleanColumn(preferences.get(), 8))
    return false;
  const auto notification = readTextColumn(preferences.get(), 3);
  const auto density = readTextColumn(preferences.get(), 4);
  const auto readingPane = readTextColumn(preferences.get(), 5);
  const auto preferenceSingleton = sqlite3_column_int(preferences.get(), 0);
  const auto backgroundEnabled = sqlite3_column_int(preferences.get(), 1);
  const auto remoteImagesDefault = sqlite3_column_int(preferences.get(), 2);
  const auto conversationView = sqlite3_column_int(preferences.get(), 6);
  if (sqlite3_step(preferences.get()) != SQLITE_DONE ||
      preferenceSingleton != 1 ||
      !QSet<int>{0, 1}.contains(backgroundEnabled) ||
      !QSet<int>{0, 1}.contains(remoteImagesDefault) ||
      !QStringList{QStringLiteral("count"), QStringLiteral("sender"),
                   QStringLiteral("sender-subject")}
           .contains(notification) ||
      !QStringList{QStringLiteral("compact"), QStringLiteral("comfortable")}
           .contains(density) ||
      !QStringList{QStringLiteral("right"), QStringLiteral("hidden")}
           .contains(readingPane) ||
      !QSet<int>{0, 1}.contains(conversationView))
    return false;

  Statement profiles;
  if (!profiles.prepare(
          database,
          "SELECT profile_id,account_id,connection_id,provider_id,display_name,"
          "adapter_kind,binding_receipt,binding_generation,consumer_enabled,"
          "background_enabled,pause_generation,activation_state,"
          "allowed_resource_ids,sending_identity_ids FROM profiles"))
    return false;
  qsizetype count = 0;
  int profileStep = SQLITE_ROW;
  while ((profileStep = sqlite3_step(profiles.get())) == SQLITE_ROW) {
    if (++count > maximumEmailProfiles)
      return false;
    const auto generationValue = readUnsignedColumn(profiles.get(), 7);
    const auto consumerEnabled = sqlite3_column_int(profiles.get(), 8);
    const auto backgroundEnabled = sqlite3_column_int(profiles.get(), 9);
    const auto pauseGeneration = readUnsignedColumn(profiles.get(), 10);
    const auto activation = readTextColumn(profiles.get(), 11);
    QStringList resources;
    QStringList identities;
    if (!validUuid(readTextColumn(profiles.get(), 0)) ||
        !validUuid(readTextColumn(profiles.get(), 1)) ||
        !validUuid(readTextColumn(profiles.get(), 2)) ||
        !validProviderId(readTextColumn(profiles.get(), 3)) ||
        !validBoundedText(readTextColumn(profiles.get(), 4), 256) ||
        !validAdapter(readTextColumn(profiles.get(), 5)) ||
        !validUuid(readTextColumn(profiles.get(), 6)) || generationValue == 0 ||
        generationValue > std::numeric_limits<quint32>::max() ||
        (consumerEnabled != 0 && consumerEnabled != 1) ||
        (backgroundEnabled != 0 && backgroundEnabled != 1) ||
        !validActivationState(activation) ||
        consumerEnabled != (activation == QStringLiteral("active") ? 1 : 0) ||
        (backgroundEnabled != 0 && activation != QStringLiteral("active")) ||
        (pauseGeneration != 0 && activation == QStringLiteral("active")) ||
        !decodeOpaqueIdList(readTextColumn(profiles.get(), 12), resources) ||
        !decodeOpaqueIdList(readTextColumn(profiles.get(), 13), identities))
      return false;
  }
  if (profileStep != SQLITE_DONE)
    return false;
  Statement retirements;
  if (!retirements.prepare(
          database,
          "SELECT profile_id,account_id,connection_id,binding_receipt,"
          "pause_generation,retired_utc_ms FROM "
          "profile_retirements"))
    return false;
  qsizetype retirementCount = 0;
  int retirementStep = SQLITE_ROW;
  while ((retirementStep = sqlite3_step(retirements.get())) == SQLITE_ROW) {
    if (++retirementCount > maximumEmailRetirementReceipts ||
        !validUuid(readTextColumn(retirements.get(), 0)) ||
        !validUuid(readTextColumn(retirements.get(), 1)) ||
        !validUuid(readTextColumn(retirements.get(), 2)) ||
        !validUuid(readTextColumn(retirements.get(), 3)) ||
        readUnsignedColumn(retirements.get(), 4) == 0 ||
        sqlite3_column_int64(retirements.get(), 5) <= 0)
      return false;
  }
  return retirementStep == SQLITE_DONE;
}

[[nodiscard]] bool validProfileShape(sqlite3 *database) {
  return hasColumns(database, u"drafts",
                    {QStringLiteral("draft_id"), QStringLiteral("revision"),
                     QStringLiteral("subject"), QStringLiteral("plain_body"),
                     QStringLiteral("dirty"), QStringLiteral("updated_utc_ms"),
                     QStringLiteral("recipients_to"), QStringLiteral("recipients_cc"),
                     QStringLiteral("recipients_bcc"), QStringLiteral("interrupted"),
                     QStringLiteral("created_utc_ms"), QStringLiteral("formatting")}) &&
         hasColumns(database, u"draft_revisions",
                    {QStringLiteral("draft_id"), QStringLiteral("revision"),
                     QStringLiteral("subject"), QStringLiteral("plain_body"),
                     QStringLiteral("updated_utc_ms"), QStringLiteral("recipients_to"),
                     QStringLiteral("recipients_cc"), QStringLiteral("recipients_bcc"),
                     QStringLiteral("formatting")}) &&
         hasColumns(database, u"draft_attachments",
                    {QStringLiteral("draft_id"), QStringLiteral("attachment_id"),
                     QStringLiteral("position"), QStringLiteral("name"),
                     QStringLiteral("data")}) &&
         hasColumns(database, u"outbox",
                    {QStringLiteral("outbox_id"), QStringLiteral("draft_id"),
                     QStringLiteral("binding_receipt"),
                     QStringLiteral("state")}) &&
         hasColumns(database, u"outbox_preparations",
                    {QStringLiteral("outbox_id"), QStringLiteral("digest"),
                     QStringLiteral("attempt_id")}) &&
         hasColumns(database, u"outbox_schedules",
                    {QStringLiteral("outbox_id"), QStringLiteral("schedule_id"),
                     QStringLiteral("scheduled_utc_ms"), QStringLiteral("time_zone"),
                     QStringLiteral("held"), QStringLiteral("identity_id"),
                     QStringLiteral("digest")}) &&
         hasColumns(database, u"provider_submissions",
                    {QStringLiteral("outbox_id"), QStringLiteral("adapter"),
                     QStringLiteral("message_id"), QStringLiteral("email_id"),
                     QStringLiteral("checkpointed"), QStringLiteral("uncertain"),
                     QStringLiteral("append_claimed")}) &&
         hasColumns(database, u"sent_drafts", {QStringLiteral("draft_id")}) &&
         hasColumns(database, u"recipient_settings",
                    {QStringLiteral("singleton"), QStringLiteral("enabled")}) &&
         hasColumns(database, u"recipient_history",
                    {QStringLiteral("position"), QStringLiteral("binding_receipt"),
                     QStringLiteral("binding_generation"), QStringLiteral("recipient_key"),
                     QStringLiteral("mailbox")}) &&
         hasColumns(database, u"mail_templates",
                    {QStringLiteral("template_id"), QStringLiteral("revision"),
                     QStringLiteral("name"), QStringLiteral("name_key"),
                     QStringLiteral("subject"), QStringLiteral("plain_body")}) &&
         hasColumns(database, u"outbox_reviews",
                    {QStringLiteral("outbox_id"), QStringLiteral("binding_generation"),
                     QStringLiteral("draft_revision"), QStringLiteral("issue")}) &&
         hasColumns(database, u"offline_mutations",
                    {QStringLiteral("mutation_id"), QStringLiteral("kind"),
                     QStringLiteral("state")}) &&
         hasColumns(database, u"sending_identities",
                    {QStringLiteral("identity_id")}) &&
         hasColumns(database, u"mailbox_proofs",
                    {QStringLiteral("kind"), QStringLiteral("binding_receipt"),
                     QStringLiteral("binding_generation"), QStringLiteral("fingerprint")}) &&
         hasColumns(database, u"sender_settings",
                    {QStringLiteral("singleton"), QStringLiteral("binding_receipt"),
                     QStringLiteral("binding_generation"), QStringLiteral("available"),
                     QStringLiteral("default_id")}) &&
         hasColumns(database, u"verified_senders",
                    {QStringLiteral("identity_id"), QStringLiteral("address"),
                     QStringLiteral("display_name"), QStringLiteral("preferred")}) &&
         hasColumns(database, u"identity_signatures",
                    {QStringLiteral("identity_id"), QStringLiteral("address"),
                     QStringLiteral("binding_receipt"), QStringLiteral("binding_generation"),
                     QStringLiteral("signature"), QStringLiteral("new_messages"),
                     QStringLiteral("replies"), QStringLiteral("placement")}) &&
         hasColumns(database, u"draft_signature_ranges",
                    {QStringLiteral("draft_id"), QStringLiteral("block_start"),
                     QStringLiteral("block_length"), QStringLiteral("quote_start")}) &&
         hasColumns(database, u"draft_senders",
                    {QStringLiteral("draft_id"), QStringLiteral("identity_id"),
                     QStringLiteral("address")}) &&
         hasColumns(database, u"recent_arrivals",
                    {QStringLiteral("digest"), QStringLiteral("binding_generation")}) &&
         hasColumns(database, u"mailbox_options",
                    {QStringLiteral("singleton"), QStringLiteral("revision"),
                     QStringLiteral("color_slot"), QStringLiteral("cache_limit"),
                     QStringLiteral("quiet_start"), QStringLiteral("quiet_end")}) &&
         hasColumns(database, u"folders",
                    {QStringLiteral("folder_id"), QStringLiteral("arrival_mark"),
                     QStringLiteral("muted"),
                     QStringLiteral("binding_generation"),
                     QStringLiteral("server_name"),
                     QStringLiteral("delimiter"),
                     QStringLiteral("attributes"),
                     QStringLiteral("selectable"),
                     QStringLiteral("subscribed"),
                     QStringLiteral("special_use"),
                     QStringLiteral("uid_validity"),
                     QStringLiteral("uid_next"),
                     QStringLiteral("highest_mod_sequence"),
                     QStringLiteral("message_count"),
                     QStringLiteral("unread_count"),
                     QStringLiteral("sync_cursor"), QStringLiteral("updated_utc_ms"),
                     QStringLiteral("display_path"), QStringLiteral("oldest_uid"),
                     QStringLiteral("included_in_inbox"),
                     QStringLiteral("provider_id"), QStringLiteral("local_alias")}) &&
         hasColumns(database, u"message_snoozes",
                    {QStringLiteral("message_id"), QStringLiteral("binding_generation"),
                     QStringLiteral("native_id"), QStringLiteral("until_utc_ms")}) &&
         hasColumns(database, u"messages",
                    {QStringLiteral("message_id"),
                     QStringLiteral("native_id"),
                     QStringLiteral("folder_id"),
                     QStringLiteral("binding_generation"),
                     QStringLiteral("imap_uid"),
                     QStringLiteral("mod_sequence"),
                     QStringLiteral("internal_date_utc_ms"),
                     QStringLiteral("rfc_size"), QStringLiteral("flags"),
                     QStringLiteral("provider_id"), QStringLiteral("thread_id"),
                     QStringLiteral("rfc_message_id"), QStringLiteral("sender"),
                     QStringLiteral("recipients"), QStringLiteral("subject"),
                     QStringLiteral("received_utc_ms"), QStringLiteral("junk_origin"),
                     QStringLiteral("notification_state")}) &&
         hasColumns(database, u"message_reply_headers",
                    {QStringLiteral("message_id"), QStringLiteral("recipients_to"),
                     QStringLiteral("recipients_cc"), QStringLiteral("reply_to"),
                     QStringLiteral("thread_refs")}) &&
         hasColumns(database, u"draft_threads",
                    {QStringLiteral("draft_id"), QStringLiteral("in_reply_to"),
                     QStringLiteral("thread_refs")}) &&
         hasColumns(database, u"message_text",
                    {QStringLiteral("message_id"), QStringLiteral("plain_text"),
                     QStringLiteral("html_text"), QStringLiteral("attachment_info"),
                     QStringLiteral("links_json")}) &&
         hasColumns(database, u"message_keywords",
                    {QStringLiteral("message_id"),
                     QStringLiteral("keyword")}) &&
         hasColumns(database, u"mime_parts", {QStringLiteral("part_id")}) &&
         hasColumns(database, u"sync_state", {QStringLiteral("resource_id")}) &&
         hasColumns(database, u"outbox_recipients",
                    {QStringLiteral("outbox_id"),
                     QStringLiteral("recipient_id")});
}

} // namespace

class EmailStorage::Impl final {
public:
  explicit Impl(QString path, FailureInjection failureInjection, std::function<qint64()> scheduleClock)
      : path(std::move(path)), failureInjection(std::move(failureInjection)),
        scheduleClock(std::move(scheduleClock)) {}

  ImapEnvelopeBatchResult writeImap(
      QStringView profileId, QStringView bindingReceipt, quint64 bindingGeneration,
      const QVector<ImapFolderInventoryEntry> *folders,
      const ImapEnvelopeBatch *batch, const CancellationCheck &cancelled,
      QStringView mailboxFingerprint = {});

  [[nodiscard]] bool injectFailure(QStringView point) const {
    return failureInjection && failureInjection(point);
  }

  [[nodiscard]] StorageResult ensureOpen() const {
    if (!catalog)
      return {StorageError::OpenFailed, QStringLiteral("storage-not-open")};
    return {};
  }

  [[nodiscard]] StorageResult ensureMutable() const {
    const auto opened = ensureOpen();
    if (!opened.ok())
      return opened;
    Statement state;
    if (!state.prepare(
            catalog.get(),
            "SELECT quiesced FROM engine_state WHERE singleton=1") ||
        sqlite3_step(state.get()) != SQLITE_ROW)
      return {StorageError::StorageFailure,
              QStringLiteral("engine-state-unavailable")};
    if (sqlite3_column_int(state.get(), 0) != 0)
      return {StorageError::Conflict, QStringLiteral("engine-quiesced")};
    return {};
  }

  [[nodiscard]] StorageResult
  ensureProfileActive(QStringView profileId,
                      QStringView bindingReceipt = {},
                      const quint64 bindingGeneration = 0,
                      QString *providerId = nullptr,
                      const bool permitPausedRead = false,
                      QString *adapterKind = nullptr) const {
    Statement profile;
    if (!profile.prepare(
            catalog.get(),
            "SELECT activation_state,binding_receipt,binding_generation,"
            "provider_id,adapter_kind FROM profiles "
            "WHERE profile_id=?") ||
        !bindText(profile.get(), 1, profileId))
      return {StorageError::StorageFailure, sqliteDetail(catalog.get())};
    const auto step = sqlite3_step(profile.get());
    if (step == SQLITE_DONE)
      return {StorageError::NotFound, QStringLiteral("profile-not-found")};
    if (step != SQLITE_ROW)
      return {StorageError::StorageFailure, sqliteDetail(catalog.get())};
    const auto activationState = readTextColumn(profile.get(), 0);
    const auto storedReceipt = readTextColumn(profile.get(), 1);
    const auto storedGeneration = readUnsignedColumn(profile.get(), 2);
    const auto storedProviderId = readTextColumn(profile.get(), 3);
    const auto storedAdapter = readTextColumn(profile.get(), 4);
    if (sqlite3_step(profile.get()) != SQLITE_DONE)
      return {StorageError::StorageFailure, sqliteDetail(catalog.get())};
    if (!bindingReceipt.isEmpty() && storedReceipt != bindingReceipt)
      return {StorageError::Conflict,
              QStringLiteral("binding-receipt-mismatch")};
    if (bindingGeneration != 0 && storedGeneration != bindingGeneration)
      return {StorageError::Conflict,
              QStringLiteral("binding-generation-mismatch")};
    const bool readablePaused =
        permitPausedRead &&
        (activationState == QStringLiteral("paused") ||
         activationState == QStringLiteral("pause-unconfirmed"));
    if (activationState != QStringLiteral("active") && !readablePaused)
      return {StorageError::Conflict, QStringLiteral("profile-not-active")};
    if (providerId)
      *providerId = storedProviderId;
    if (adapterKind)
      *adapterKind = storedAdapter;
    return {};
  }

  // Reserve the catalog writer while approving or claiming a scheduled
  // message so a concurrent revocation cannot pass the final grant check.
  [[nodiscard]] bool scheduledGrant(const ProfileScope &scope) const {
    Statement statement;
    return statement.prepare(catalog.get(), R"SQL(
SELECT 1 FROM profiles p, app_preferences a, engine_state s
WHERE p.profile_id=? AND p.binding_receipt=? AND p.binding_generation=?
  AND p.activation_state='active' AND p.background_enabled=1
  AND a.background_enabled=1 AND s.quiesced=0
)SQL") && bindText(statement.get(), 1, scope.profileId) &&
           bindText(statement.get(), 2, scope.bindingReceipt) &&
           bindUnsigned(statement.get(), 3, scope.generation) &&
           sqlite3_step(statement.get()) == SQLITE_ROW;
  }

  [[nodiscard]] std::optional<FileDescriptor>
  profileDirectory(QStringView profileId, const bool create) const {
    auto profiles = openChildDirectory(root.get(),
                                       QString::fromLatin1(profilesDirectoryName),
                                       create);
    if (!profiles)
      return std::nullopt;
    return openChildDirectory(profiles->get(), profileId, create);
  }

  [[nodiscard]] ProfileStorageHealth
  openProfile(QStringView profileId, Database &database,
              const bool create, QString &error, bool searchOnly = false) const {
    const auto directory = profileDirectory(profileId, create);
    if (!directory) {
      error = QStringLiteral("profile-directory-unavailable");
      return create ? ProfileStorageHealth::Unsafe :
                      ProfileStorageHealth::Missing;
    }
    for (const auto *name : {"content", "attachments", "recovery"}) {
      if (!openChildDirectory(directory->get(), QString::fromLatin1(name),
                              create)) {
        error = QStringLiteral("profile-content-directory-unavailable");
        return create ? ProfileStorageHealth::Unsafe
                      : ProfileStorageHealth::Missing;
      }
    }
    struct stat attributes {};
    if (::fstatat(directory->get(), profileDatabaseName, &attributes,
                  AT_SYMLINK_NOFOLLOW) != 0 && errno == ENOENT && !create) {
      error = QStringLiteral("profile-database-missing");
      return ProfileStorageHealth::Missing;
    }
    if (!openDatabase(directory->get(), profileDatabaseName, create, database,
                      error))
      return error.startsWith(QStringLiteral("unsafe"))
                 ? ProfileStorageHealth::Unsafe
                 : ProfileStorageHealth::Corrupt;
    const int version = schemaVersion(database.get());
    if (version > currentProfileSchema) {
      error = QStringLiteral("profile-schema-newer");
      return ProfileStorageHealth::Unsupported;
    }
    // Search uses one read transaction for folders, headers and body matches.
    // It never migrates or performs a whole-database check per query.
    if (searchOnly) {
      if (version != currentProfileSchema ||
          !execute(database.get(), "PRAGMA query_only=ON; BEGIN") ||
          !validProfileShape(database.get())) {
        error = QStringLiteral("search-profile-unavailable");
        return ProfileStorageHealth::Corrupt;
      }
      return ProfileStorageHealth::Ready;
    }
    // A catalogued store has already been initialized. A truncated database
    // must not become a healthy, apparently empty profile during inspection.
    if ((!create && version == 0) || version < 0 ||
        !migrateProfile(database.get(), version) ||
        !integrityOkay(database.get()) || !validProfileShape(database.get())) {
      error = sqliteDetail(database.get());
      return ProfileStorageHealth::Corrupt;
    }
    return ProfileStorageHealth::Ready;
  }

  [[nodiscard]] StorageResult openBoundProfile(const ProfileScope &scope,
                                                Database &database,
                                                QString *adapterKind = nullptr,
                                                bool searchOnly = false) const {
    if (!validUuid(scope.profileId) || !validUuid(scope.bindingReceipt) ||
        !scope.generation || scope.generation > std::numeric_limits<quint32>::max())
      return {StorageError::InvalidValue, QStringLiteral("invalid-profile-scope")};
    const auto ready = ensureMutable();
    if (!ready.ok())
      return ready;
    const auto active = ensureProfileActive(scope.profileId,
                                            scope.bindingReceipt, scope.generation,
                                            nullptr, false, adapterKind);
    if (!active.ok())
      return active;
    QString error;
    if (openProfile(scope.profileId, database, false, error, searchOnly) !=
        ProfileStorageHealth::Ready)
      return {StorageError::ProfileUnavailable, error};
    return {};
  }

  [[nodiscard]] bool cacheObjectCount(QStringView profileId,
                                      quint64 &count) const {
    const auto directory = profileDirectory(profileId, false);
    if (!directory)
      return false;
    count = 0;
    for (const auto *name : {"content", "attachments", "recovery"}) {
      const auto child = openChildDirectory(
          directory->get(), QString::fromLatin1(name), false);
      if (!child || !countRegularTreeObjects(child->get(), count))
        return false;
    }
    return true;
  }

  [[nodiscard]] static QString retiringDirectoryName(QStringView profileId) {
    return QStringLiteral(".retiring-") + profileId.toString();
  }

  [[nodiscard]] bool
  removeEmptyProfileTreeNamed(QStringView directoryName) const {
    auto profiles = openChildDirectory(root.get(),
                                       QString::fromLatin1(profilesDirectoryName),
                                       false);
    if (!profiles)
      return false;
    const auto encoded = encodedName(directoryName);
    if (encoded.isEmpty())
      return false;
    FileDescriptor directory(::openat(profiles->get(), encoded.constData(),
                                      O_RDONLY | O_DIRECTORY | O_CLOEXEC |
                                          O_NOFOLLOW));
    if (!directory) {
      return errno == ENOENT;
    }
    if (!privateDirectory(directory.get()))
      return false;
    bool firstDirectory = true;
    for (const auto *name : {"content", "attachments", "recovery"}) {
      if (!removeEmptyDirectoryTree(directory.get(), QByteArray(name)))
        return false;
      if (firstDirectory &&
          directoryName.startsWith(QStringLiteral(".retiring-")) &&
          injectFailure(u"retire-during-cleanup"))
        return false;
      firstDirectory = false;
    }
    for (const auto &name :
         {QByteArray(profileDatabaseName),
          QByteArray(profileDatabaseName) + "-wal",
          QByteArray(profileDatabaseName) + "-shm",
          QByteArray(profileDatabaseName) + "-journal"}) {
      if (!unlinkRegularIfPresent(directory.get(), name))
        return false;
    }
    directory = FileDescriptor{};
    return ::unlinkat(profiles->get(), encoded.constData(), AT_REMOVEDIR) == 0 &&
           ::fsync(profiles->get()) == 0;
  }

  [[nodiscard]] bool quarantineProfile(QStringView profileId) const {
    auto profiles = openChildDirectory(root.get(),
                                       QString::fromLatin1(profilesDirectoryName),
                                       false);
    if (!profiles)
      return false;
    const auto source = encodedName(profileId);
    const auto destination =
        encodedName(retiringDirectoryName(profileId));
    if (source.isEmpty() || destination.isEmpty())
      return false;
    struct stat attributes {};
    if (::fstatat(profiles->get(), source.constData(), &attributes,
                  AT_SYMLINK_NOFOLLOW) != 0 ||
        !S_ISDIR(attributes.st_mode) || attributes.st_uid != ::geteuid())
      return false;
    if (::fstatat(profiles->get(), destination.constData(), &attributes,
                  AT_SYMLINK_NOFOLLOW) == 0 ||
        errno != ENOENT)
      return false;
    if (::renameat(profiles->get(), source.constData(), profiles->get(),
                   destination.constData()) != 0)
      return false;
    if (::fsync(profiles->get()) == 0)
      return true;
    static_cast<void>(::renameat(profiles->get(), destination.constData(),
                                 profiles->get(), source.constData()));
    static_cast<void>(::fsync(profiles->get()));
    return false;
  }

  [[nodiscard]] bool restoreQuarantinedProfile(QStringView profileId) const {
    auto profiles = openChildDirectory(root.get(),
                                       QString::fromLatin1(profilesDirectoryName),
                                       false);
    if (!profiles)
      return false;
    const auto source = encodedName(retiringDirectoryName(profileId));
    const auto destination = encodedName(profileId);
    if (source.isEmpty() || destination.isEmpty())
      return false;
    struct stat attributes {};
    if (::fstatat(profiles->get(), destination.constData(), &attributes,
                  AT_SYMLINK_NOFOLLOW) == 0 ||
        errno != ENOENT)
      return false;
    return ::renameat(profiles->get(), source.constData(), profiles->get(),
                      destination.constData()) == 0 &&
           ::fsync(profiles->get()) == 0;
  }

  [[nodiscard]] bool cleanupQuarantinedProfile(QStringView profileId) const {
    return removeEmptyProfileTreeNamed(retiringDirectoryName(profileId));
  }

  [[nodiscard]] bool recoverRetiringProfiles() const {
    auto profiles = openChildDirectory(root.get(),
                                       QString::fromLatin1(profilesDirectoryName),
                                       false);
    if (!profiles)
      return false;
    const int duplicate = ::dup(profiles->get());
    if (duplicate < 0)
      return false;
    DIR *stream = ::fdopendir(duplicate);
    if (!stream) {
      ::close(duplicate);
      return false;
    }
    QStringList retiringProfiles;
    bool scanned = true;
    const QByteArray prefix(".retiring-");
    while (true) {
      errno = 0;
      const auto *entry = ::readdir(stream);
      if (!entry) {
        if (errno != 0)
          scanned = false;
        break;
      }
      const QByteArray name(entry->d_name);
      if (!name.startsWith(prefix))
        continue;
      const auto profileId = QString::fromUtf8(name.mid(prefix.size()));
      if (!validUuid(profileId)) {
        scanned = false;
        break;
      }
      FileDescriptor directory(::openat(
          profiles->get(), name.constData(),
          O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
      if (!directory || !privateDirectory(directory.get())) {
        scanned = false;
        break;
      }
      retiringProfiles.push_back(profileId);
    }
    ::closedir(stream);
    if (!scanned)
      return false;

    for (const auto &profileId : retiringProfiles) {
      Statement state;
      if (!state.prepare(
              catalog.get(),
              "SELECT EXISTS(SELECT 1 FROM profiles WHERE profile_id=?),"
              "EXISTS(SELECT 1 FROM profile_retirements WHERE profile_id=?)") ||
          !bindText(state.get(), 1, profileId) ||
          !bindText(state.get(), 2, profileId) ||
          sqlite3_step(state.get()) != SQLITE_ROW)
        return false;
      const bool profilePresent = sqlite3_column_int(state.get(), 0) != 0;
      const bool retirementCommitted = sqlite3_column_int(state.get(), 1) != 0;
      if (profilePresent == retirementCommitted)
        return false;
      const auto originalName = encodedName(profileId);
      struct stat originalAttributes {};
      const int originalStatus =
          ::fstatat(profiles->get(), originalName.constData(),
                    &originalAttributes, AT_SYMLINK_NOFOLLOW);
      if (originalStatus == 0 || errno != ENOENT)
        return false;
      if (profilePresent) {
        if (!restoreQuarantinedProfile(profileId))
          return false;
      } else if (!cleanupQuarantinedProfile(profileId)) {
        return false;
      }
    }
    return true;
  }

  [[nodiscard]] std::optional<quint64>
  storedItemCount(sqlite3 *database, bool removeImapCache) const {
    // A folder inventory and its read-only server envelopes can be fetched
    // again. Never treat unbound legacy rows or local edits as disposable.
    Statement count;
    if (!count.prepare(
            database,
            "SELECT (SELECT count(*) FROM sending_identities)+"
            "(SELECT count(*) FROM identity_signatures)+"
            "(SELECT count(*) FROM mail_templates)+"
            "(SELECT count(*) FROM folders WHERE ?1=0 OR binding_generation=0 "
            "OR local_alias<>'')+"
            "(SELECT count(*) FROM messages WHERE ?1=0 OR binding_generation=0 "
            "OR imap_uid=0 OR junk_origin<>'unclassified' OR notification_state<>'none')+"
            "(SELECT count(*) FROM mime_parts)+(SELECT count(*) FROM sync_state)+"
            "(SELECT count(*) FROM drafts)+(SELECT count(*) FROM draft_revisions)+"
            "(SELECT count(*) FROM draft_attachments)+"
            "(SELECT count(*) FROM outbox)+(SELECT count(*) FROM outbox_recipients)+"
            "(SELECT count(*) FROM offline_mutations)") ||
        sqlite3_bind_int(count.get(), 1, removeImapCache ? 1 : 0) != SQLITE_OK ||
        sqlite3_step(count.get()) != SQLITE_ROW)
      return std::nullopt;
    return readUnsignedColumn(count.get(), 0);
  }

  [[nodiscard]] EmailProfileSummary
  inspectProfile(const EmailProfileBinding &binding) const {
    EmailProfileSummary result{.binding = binding};
    Database database;
    QString ignored;
    result.storageHealth = openProfile(binding.profileId, database, false,
                                       ignored);
    if (result.storageHealth != ProfileStorageHealth::Ready)
      return result;
    Statement counts;
    if (!counts.prepare(
            database.get(),
            "SELECT (SELECT count(*) FROM drafts WHERE dirty=1),"
            "(SELECT count(*) FROM outbox WHERE state IN "
            "('queued','preparing','submitting','accepted','filing','retryable',"
            "'user-action')),(SELECT count(*) FROM outbox WHERE state='unknown'),"
            "(SELECT count(*) FROM offline_mutations WHERE state IN "
            "('pending','admitted','unknown')),color_slot "
            "FROM mailbox_options WHERE singleton=1") ||
        sqlite3_step(counts.get()) != SQLITE_ROW) {
      result.storageHealth = ProfileStorageHealth::Corrupt;
      return result;
    }
    result.dirtyDrafts = readUnsignedColumn(counts.get(), 0);
    result.queuedOutbox = readUnsignedColumn(counts.get(), 1);
    result.unknownOutbox = readUnsignedColumn(counts.get(), 2);
    result.pendingMutations = readUnsignedColumn(counts.get(), 3);
    result.colorSlot = readTextColumn(counts.get(), 4);
    if (!MailboxOptions::validColor(result.colorSlot)) {
      result.storageHealth = ProfileStorageHealth::Corrupt;
      result.colorSlot = QStringLiteral("auto");
    }
    return result;
  }

  [[nodiscard]] std::optional<QVector<EmailProfileBinding>>
  readBindings(QHash<QString, SyncSettings> *settings = nullptr,
               QHash<QString, bool> *conversationViews = nullptr) const {
    QVector<EmailProfileBinding> result;
    Statement statement;
    if (!statement.prepare(
            catalog.get(),
            "SELECT p.profile_id,account_id,connection_id,provider_id,display_name,"
            "adapter_kind,binding_receipt,binding_generation,activation_state,"
            "background_enabled,allowed_resource_ids,sending_identity_ids,"
            "interval_minutes,allow_metered,pause_on_battery,notifications_enabled,preview,"
            "p.conversation_view "
            "FROM profiles p LEFT JOIN sync_settings USING(profile_id) ORDER BY p.rowid"))
      return std::nullopt;
    while (true) {
      const auto step = sqlite3_step(statement.get());
      if (step == SQLITE_DONE)
        return result;
      if (step != SQLITE_ROW)
        return std::nullopt;
      EmailProfileBinding binding{
          .profileId = readTextColumn(statement.get(), 0),
          .accountId = readTextColumn(statement.get(), 1),
          .serviceConnectionId = readTextColumn(statement.get(), 2),
          .providerId = readTextColumn(statement.get(), 3),
          .displayName = readTextColumn(statement.get(), 4),
          .adapterKind = readTextColumn(statement.get(), 5),
          .bindingReceipt = readTextColumn(statement.get(), 6),
          .bindingGeneration = readUnsignedColumn(statement.get(), 7),
          .activationState = readTextColumn(statement.get(), 8),
          .backgroundEnabled = sqlite3_column_int(statement.get(), 9) != 0,
      };
      if (!decodeOpaqueIdList(readTextColumn(statement.get(), 10),
                              binding.allowedResourceIds) ||
          !decodeOpaqueIdList(readTextColumn(statement.get(), 11),
                              binding.sendingIdentityIds))
        return std::nullopt;
      if (settings && binding.backgroundEnabled && binding.activationState == u"active")
        settings->insert(binding.profileId, readSyncSettings(statement.get(), 12));
      if (conversationViews && sqlite3_column_type(statement.get(), 17) != SQLITE_NULL)
        conversationViews->insert(binding.profileId, sqlite3_column_int(statement.get(), 17) != 0);
      result.push_back(std::move(binding));
      if (injectFailure(u"read-bindings-after-row"))
        return std::nullopt;
    }
  }

  [[nodiscard]] quint64 revision() const {
    Statement statement;
    if (!statement.prepare(catalog.get(),
                           "SELECT revision FROM engine_state WHERE singleton=1") ||
        sqlite3_step(statement.get()) != SQLITE_ROW)
      return 0;
    return readUnsignedColumn(statement.get(), 0);
  }

  [[nodiscard]] bool advanceRevision(quint64 &next) {
    const auto current = revision();
    if (current == 0 ||
        current >= static_cast<quint64>(std::numeric_limits<sqlite3_int64>::max()))
      return false;
    next = current + 1;
    Statement statement;
    return statement.prepare(
               catalog.get(),
               "UPDATE engine_state SET revision=? WHERE singleton=1") &&
           bindUnsigned(statement.get(), 1, next) &&
           sqlite3_step(statement.get()) == SQLITE_DONE;
  }

  QString path;
  FileDescriptor root;
  Database catalog;
  FailureInjection failureInjection;
  std::function<qint64()> scheduleClock;
  // Also consulted by background workers before requesting a text preview.
  // Reader focus is transient and must never be restored after a restart.
  struct VisibleMessage {
    ProfileScope scope;
    QString id;
    QString nativeId;
  };
  VisibleMessage visible;
  mutable QMutex mutex;
};

EmailStorage::EmailStorage(QString rootPath, FailureInjection failureInjection,
                           std::function<qint64()> scheduleClock)
    : impl_(std::make_unique<Impl>(QDir::cleanPath(std::move(rootPath)),
                                   std::move(failureInjection), std::move(scheduleClock))) {}
EmailStorage::~EmailStorage() = default;

qint64 EmailStorage::scheduleNowMs() const {
  return impl_->scheduleClock ? impl_->scheduleClock() : nowMilliseconds();
}

QString EmailStorage::defaultRootPath() {
  auto base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  if (base.isEmpty()) {
    base = QDir::homePath() + QStringLiteral("/.local/share");
  }
  return QDir::cleanPath(base) + QStringLiteral("/hyprshelld/emaild");
}

bool EmailStorage::validOpaqueId(QStringView value) { return validUuid(value); }
bool EmailStorage::validBindingReceipt(QStringView value) {
  return validUuid(value);
}

StorageResult EmailStorage::open() {
  QMutexLocker lock(&impl_->mutex);
  if (impl_->catalog)
    return {};
  if (!QDir::isAbsolutePath(impl_->path))
    return {StorageError::InvalidLocation, QStringLiteral("root-not-absolute")};
  auto root = openAbsoluteDirectory(impl_->path, true);
  if (!root)
    return {StorageError::UnsafeLocation,
            QStringLiteral("private-root-unavailable")};
  auto profiles = openChildDirectory(root->get(),
                                     QString::fromLatin1(profilesDirectoryName),
                                     true);
  if (!profiles)
    return {StorageError::UnsafeLocation,
            QStringLiteral("profiles-root-unavailable")};
  Database catalog;
  QString error;
  if (!openDatabase(root->get(), catalogFileName, true, catalog, error))
    return {error.startsWith(QStringLiteral("unsafe"))
                ? StorageError::UnsafeLocation
                : StorageError::OpenFailed,
            error};
  const int version = schemaVersion(catalog.get());
  if (version > currentCatalogSchema)
    return {StorageError::UnsupportedCatalog,
            QStringLiteral("catalog-schema-newer")};
  if (version < 0 || !migrateCatalog(catalog.get(), version))
    return {StorageError::CorruptCatalog,
            QStringLiteral("catalog-migration-failed: %1")
                .arg(sqliteDetail(catalog.get()))};
  if (!integrityOkay(catalog.get()))
    return {StorageError::CorruptCatalog,
            QStringLiteral("catalog-integrity-failed")};
  if (!validCatalogShape(catalog.get()))
    return {StorageError::CorruptCatalog,
            QStringLiteral("catalog-shape-invalid")};
  impl_->root = std::move(*root);
  impl_->catalog = std::move(catalog);
  if (!impl_->recoverRetiringProfiles()) {
    impl_->catalog = Database{};
    impl_->root = FileDescriptor{};
    return {StorageError::CorruptCatalog,
            QStringLiteral("profile-retirement-recovery-failed")};
  }
  return {};
}

void EmailStorage::close() {
  QMutexLocker lock(&impl_->mutex);
  impl_->visible = {};
  impl_->catalog = Database{};
  impl_->root = FileDescriptor{};
}

bool EmailStorage::isOpen() const {
  QMutexLocker lock(&impl_->mutex);
  return static_cast<bool>(impl_->catalog);
}

QString EmailStorage::rootPath() const { return impl_->path; }

EmailStorageSnapshot EmailStorage::snapshot() const {
  QMutexLocker lock(&impl_->mutex);
  EmailStorageSnapshot result;
  if (!impl_->catalog)
    return result;
  Statement state;
  if (state.prepare(
          impl_->catalog.get(),
          "SELECT revision,quiesced,quiesce_generation,quiesce_request_id "
          "FROM engine_state "
          "WHERE singleton=1") &&
      sqlite3_step(state.get()) == SQLITE_ROW) {
    result.revision = readUnsignedColumn(state.get(), 0);
    result.quiesced = sqlite3_column_int(state.get(), 1) != 0;
    result.quiesceGeneration = readUnsignedColumn(state.get(), 2);
    result.quiesceRequestId = readTextColumn(state.get(), 3);
  }
  const auto preferences = readPreferences(impl_->catalog.get());
  QHash<QString, SyncSettings> settings;
  QHash<QString, bool> conversationViews;
  const auto bindings = impl_->readBindings(&settings, &conversationViews);
  if (!preferences || !bindings) {
    // Preserve the disable transaction for recovery, but never publish a
    // partial catalog as the user's current preferences or profile list.
    result.revision = 0;
    return result;
  }
  result.preferences = *preferences;
  result.profiles.reserve(bindings->size());
  for (const auto &binding : *bindings) {
    auto summary = impl_->inspectProfile(binding);
    summary.syncSettings = settings.value(binding.profileId);
    summary.conversationView = conversationViews.value(binding.profileId, preferences->conversationView);
    result.profiles.push_back(std::move(summary));
  }
  return result;
}

RevisionResult EmailStorage::setSyncSettings(const ProfileScope &scope,
                                             const SyncSettings &settings) {
  QMutexLocker lock(&impl_->mutex);
  if (const auto opened = impl_->ensureMutable(); !opened.ok())
    return {opened, 0};
  const auto current = impl_->revision();
  if (!validUuid(scope.profileId) || !validUuid(scope.bindingReceipt) ||
      !scope.generation || !validSqliteUnsigned(scope.generation) ||
      !validSyncInterval(settings.intervalMinutes) || !validPreview(settings.preview) ||
      (settings.notificationsEnabled && !settings.intervalMinutes))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-sync-settings")}, current};
  auto *db = impl_->catalog.get();
  if (!begin(db))
    return {{StorageError::StorageFailure, sqliteDetail(db)}, current};
  const auto fail = [&]() -> RevisionResult {
    const auto detail = sqliteDetail(db);
    rollback(db);
    return {{StorageError::StorageFailure, detail}, current};
  };
  Statement granted;
  if (!granted.prepare(db,
          "SELECT interval_minutes,allow_metered,pause_on_battery,notifications_enabled,preview "
          "FROM profiles "
          "LEFT JOIN sync_settings USING(profile_id) WHERE profile_id=? AND "
          "binding_receipt=? AND binding_generation=? AND activation_state='active' "
          "AND background_enabled=1") ||
      !bindText(granted.get(), 1, scope.profileId) ||
      !bindText(granted.get(), 2, scope.bindingReceipt) ||
      !bindUnsigned(granted.get(), 3, scope.generation))
    return fail();
  const auto step = sqlite3_step(granted.get());
  if (step == SQLITE_DONE) {
    rollback(db);
    return {{StorageError::Conflict, QStringLiteral("background-sync-not-granted")}, current};
  }
  if (step != SQLITE_ROW)
    return fail();
  const auto same = readSyncSettings(granted.get(), 0) == settings;
  if (sqlite3_step(granted.get()) != SQLITE_DONE)
    return fail();
  if (same) {
    rollback(db);
    return {{}, current};
  }
  Statement update;
  quint64 next = 0;
  if (!update.prepare(db,
          "INSERT OR REPLACE INTO sync_settings(profile_id,interval_minutes,"
          "allow_metered,pause_on_battery,notifications_enabled,preview) VALUES(?,?,?,?,?,?)") ||
      !bindText(update.get(), 1, scope.profileId) ||
      sqlite3_bind_int(update.get(), 2, settings.intervalMinutes) != SQLITE_OK ||
      sqlite3_bind_int(update.get(), 3, settings.allowMetered) != SQLITE_OK ||
      sqlite3_bind_int(update.get(), 4, settings.pauseOnBattery) != SQLITE_OK ||
      sqlite3_bind_int(update.get(), 5, settings.notificationsEnabled) != SQLITE_OK ||
      !bindText(update.get(), 6, settings.preview) ||
      sqlite3_step(update.get()) != SQLITE_DONE || !impl_->advanceRevision(next) || !commit(db))
    return fail();
  return {{}, next};
}

RevisionResult EmailStorage::setPreferences(
    const quint64 expectedRevision, EmailPreferences preferences,
    const QMap<QString, bool> &conversationChanges, PreferenceLayout layout) {
  QMutexLocker lock(&impl_->mutex);
  const auto opened = impl_->ensureMutable();
  if (!opened.ok())
    return {{opened.error, opened.detail}, 0};
  if ((preferences.notificationPreview != NotificationPreview::CountOnly &&
       preferences.notificationPreview != NotificationPreview::Sender &&
       preferences.notificationPreview !=
           NotificationPreview::SenderAndSubject) ||
      !QStringList{QStringLiteral("compact"), QStringLiteral("comfortable")}
           .contains(preferences.messageListDensity) ||
      !QStringList{QStringLiteral("right"), QStringLiteral("hidden")}
           .contains(preferences.readingPane))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-density")}, 0};
  const auto current = impl_->revision();
  const auto stored = readPreferences(impl_->catalog.get());
  if (!stored || current == 0)
    return {{StorageError::StorageFailure, QStringLiteral("preferences-unavailable")},
            current};
  // Preserve settings older clients cannot represent under the same revision lock.
  if (layout == PreferenceLayout::Original)
    preferences.undoSendSeconds = stored->undoSendSeconds;
  if (layout != PreferenceLayout::Current)
    preferences.attachmentReminders = stored->attachmentReminders;
  if (!validUndoSendSeconds(preferences.undoSendSeconds))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-undo-send")}, current};
  if (conversationChanges.size() > maximumEmailProfiles)
    return {{StorageError::InvalidValue, QStringLiteral("too-many-accounts")}, current};
  bool changed = *stored != preferences;
  for (auto it = conversationChanges.cbegin(); it != conversationChanges.cend(); ++it) {
    Statement row;
    if (!validUuid(it.key()) ||
        !row.prepare(impl_->catalog.get(), "SELECT conversation_view FROM profiles "
                    "WHERE profile_id=? AND activation_state='active'") ||
        !bindText(row.get(), 1, it.key()) || sqlite3_step(row.get()) != SQLITE_ROW)
      return {{StorageError::ProfileUnavailable, QStringLiteral("profile-unavailable")}, current};
    changed |= sqlite3_column_type(row.get(), 0) == SQLITE_NULL ||
               sqlite3_column_int(row.get(), 0) != int(it.value());
  }
  if (!changed)
    return {{}, current};
  if (expectedRevision != current)
    return {{StorageError::Conflict, QStringLiteral("revision-conflict")},
            current};
  if (!begin(impl_->catalog.get()))
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())},
            current};
  if (stored->backgroundEnabled != preferences.backgroundEnabled) {
    // A disabled grant cannot dispatch. Before granting access again, also
    // cover any profile that was temporarily unavailable during revocation.
    const auto bindings = impl_->readBindings();
    if (!bindings) {
      rollback(impl_->catalog.get());
      return {{StorageError::StorageFailure, QStringLiteral("profile-binding-enumeration-failed")}, current};
    }
    for (const auto &binding : *bindings) {
      if (!binding.backgroundEnabled)
        continue;
      Database db;
      QString error;
      if ((impl_->openProfile(binding.profileId, db, false, error) != ProfileStorageHealth::Ready ||
           !holdSchedules(db.get())) && preferences.backgroundEnabled) {
        rollback(impl_->catalog.get());
        return {{StorageError::ProfileUnavailable, QStringLiteral("schedule-hold-failed")}, current};
      }
    }
  }
  for (auto it = conversationChanges.cbegin(); it != conversationChanges.cend(); ++it) {
    Statement row;
    if (!row.prepare(impl_->catalog.get(), "UPDATE profiles SET conversation_view=? "
                     "WHERE profile_id=? AND activation_state='active'") ||
        sqlite3_bind_int(row.get(), 1, it.value()) != SQLITE_OK ||
        !bindText(row.get(), 2, it.key()) || sqlite3_step(row.get()) != SQLITE_DONE ||
        sqlite3_changes(impl_->catalog.get()) != 1) {
      rollback(impl_->catalog.get());
      return {{StorageError::StorageFailure, QStringLiteral("conversation-save-failed")}, current};
    }
  }
  Statement update;
  const auto preview = notificationPreviewName(preferences.notificationPreview);
  quint64 next = 0;
  const bool okay = update.prepare(
                        impl_->catalog.get(),
                        "UPDATE app_preferences SET background_enabled=?,"
                        "remote_images_default=?,notification_preview=?,"
                        "message_list_density=?,reading_pane=?,conversation_view=?,"
                        "undo_send_seconds=?,attachment_reminders=? WHERE singleton=1") &&
                    sqlite3_bind_int(update.get(), 1,
                                     preferences.backgroundEnabled ? 1 : 0) ==
                        SQLITE_OK &&
                    sqlite3_bind_int(update.get(), 2,
                                     preferences.remoteImagesDefault ? 1 : 0) ==
                        SQLITE_OK &&
                    bindText(update.get(), 3, preview) &&
                    bindText(update.get(), 4,
                             preferences.messageListDensity) &&
                    bindText(update.get(), 5, preferences.readingPane) &&
                    sqlite3_bind_int(update.get(), 6,
                                     preferences.conversationView ? 1 : 0) ==
                        SQLITE_OK &&
                    sqlite3_bind_int(update.get(), 7, preferences.undoSendSeconds) ==
                        SQLITE_OK &&
                    sqlite3_bind_int(update.get(), 8, preferences.attachmentReminders) ==
                        SQLITE_OK &&
                    sqlite3_step(update.get()) == SQLITE_DONE &&
                    sqlite3_changes(impl_->catalog.get()) == 1 &&
                    impl_->advanceRevision(next) && commit(impl_->catalog.get());
  if (!okay) {
    rollback(impl_->catalog.get());
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())},
            current};
  }
  return {{}, next};
}

RevisionResult
EmailStorage::reconcileProfile(const EmailProfileBinding &binding) {
  QMutexLocker lock(&impl_->mutex);
  const auto opened = impl_->ensureMutable();
  if (!opened.ok())
    return {{opened.error, opened.detail}, 0};
  // Finish any committed retirement cleanup before a replacement binding can
  // clear its replay receipt. This also handles a non-crashing cleanup error
  // in the running process, not only startup recovery.
  if (!impl_->recoverRetiringProfiles())
    return {{StorageError::StorageFailure,
             QStringLiteral("profile-retirement-recovery-failed")},
            impl_->revision()};
  if (!validUuid(binding.profileId) || !validUuid(binding.accountId) ||
      !validUuid(binding.serviceConnectionId) ||
      !validProviderId(binding.providerId) ||
      !validBoundedText(binding.displayName, 256) ||
      !validUuid(binding.bindingReceipt) || !validAdapter(binding.adapterKind) ||
      binding.bindingGeneration == 0 ||
      binding.bindingGeneration > std::numeric_limits<quint32>::max() ||
      !validActivationState(binding.activationState) ||
      (binding.backgroundEnabled &&
       binding.activationState != QStringLiteral("active")) ||
      !validOpaqueIdList(binding.allowedResourceIds) ||
      !validOpaqueIdList(binding.sendingIdentityIds))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-binding")},
            impl_->revision()};

  Statement count;
  if (!count.prepare(
          impl_->catalog.get(),
          "SELECT count(*),EXISTS(SELECT 1 FROM profile_retirements "
          "WHERE profile_id=? AND binding_receipt=?) FROM profiles") ||
      !bindText(count.get(), 1, binding.profileId) ||
      !bindText(count.get(), 2, binding.bindingReceipt) ||
      sqlite3_step(count.get()) != SQLITE_ROW)
    return {{StorageError::StorageFailure, QStringLiteral("profile-count-failed")},
            impl_->revision()};
  const auto existingCount = readUnsignedColumn(count.get(), 0);
  const bool retiredReceipt = sqlite3_column_int(count.get(), 1) != 0;
  Statement existing;
  if (!existing.prepare(
          impl_->catalog.get(),
          "SELECT account_id,connection_id,provider_id,display_name,adapter_kind,"
          "binding_receipt,binding_generation,activation_state,background_enabled,"
          "allowed_resource_ids,sending_identity_ids,pause_generation FROM profiles WHERE "
          "profile_id=?") ||
      !bindText(existing.get(), 1, binding.profileId))
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())},
            impl_->revision()};
  const int step = sqlite3_step(existing.get());
  const bool present = step == SQLITE_ROW;
  if (!present && step != SQLITE_DONE)
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())},
            impl_->revision()};
  const bool retaining = binding.activationState == u"off-retained";
  if (!present && (retaining || retiredReceipt))
    return {{StorageError::Conflict, QStringLiteral("profile-retired")},
            impl_->revision()};
  if (!present && existingCount >= static_cast<quint64>(maximumEmailProfiles))
    return {{StorageError::InvalidValue, QStringLiteral("profile-limit")},
            impl_->revision()};

  bool unchanged = false;
  bool connectionChanged = false;
  quint64 pauseGeneration = 0;
  if (present) {
    if (readTextColumn(existing.get(), 0) != binding.accountId)
      return {{StorageError::Conflict, QStringLiteral("profile-account-mismatch")},
              impl_->revision()};
    const bool sameReceipt =
        readTextColumn(existing.get(), 5) == binding.bindingReceipt;
    const auto priorGeneration = readUnsignedColumn(existing.get(), 6);
    const auto activation = readTextColumn(existing.get(), 7);
    const auto priorPause = readUnsignedColumn(existing.get(), 11);
    // Accounts generations wrap from UINT32_MAX to 1. Compare the distance
    // around that ring so an old replay cannot replace a newer binding.
    constexpr auto period = std::numeric_limits<quint32>::max();
    const auto distance =
        (binding.bindingGeneration + period - priorGeneration) % period;
    if (distance > period / 2 || (distance == 0 && !sameReceipt))
      return {{StorageError::Conflict, QStringLiteral("stale-profile-binding")},
              impl_->revision()};
    // Accounts issues a fresh receipt when it explicitly resumes a profile.
    if (sameReceipt && binding.activationState == u"active" &&
        activation != u"active")
      return {{StorageError::Conflict, QStringLiteral("profile-not-active")},
              impl_->revision()};
    if (retaining) {
      // Retained work still needs its exact pause acknowledgement for a
      // later removal retry. Older catalogs cleared it during replay.
      if (!sameReceipt || activation != u"off-retained" ||
          binding.bindingGeneration != (priorPause ? priorPause : priorGeneration))
        return {{StorageError::Conflict, QStringLiteral("retirement-replay-mismatch")},
                impl_->revision()};
      pauseGeneration = binding.bindingGeneration;
    }
    connectionChanged = !sameReceipt || priorGeneration != binding.bindingGeneration ||
                        readTextColumn(existing.get(), 1) != binding.serviceConnectionId ||
                        readTextColumn(existing.get(), 2) != binding.providerId ||
                        readTextColumn(existing.get(), 4) != binding.adapterKind;
    unchanged = readTextColumn(existing.get(), 1) == binding.serviceConnectionId &&
                readTextColumn(existing.get(), 2) == binding.providerId &&
                readTextColumn(existing.get(), 3) == binding.displayName &&
                readTextColumn(existing.get(), 4) == binding.adapterKind &&
                sameReceipt &&
                priorGeneration == binding.bindingGeneration &&
                activation == binding.activationState &&
                (!retaining || priorPause == pauseGeneration) &&
                (sqlite3_column_int(existing.get(), 8) != 0) ==
                    binding.backgroundEnabled &&
                readTextColumn(existing.get(), 9) ==
                    encodeStringList(binding.allowedResourceIds) &&
                readTextColumn(existing.get(), 10) ==
                    encodeStringList(binding.sendingIdentityIds);
  }
  const auto current = impl_->revision();

  Database profile;
  QString profileError;
  if (impl_->openProfile(binding.profileId, profile, !present, profileError) !=
      ProfileStorageHealth::Ready)
    return {{StorageError::ProfileUnavailable, profileError}, current};
  if (unchanged)
    return {{}, current};

  if (!begin(impl_->catalog.get()))
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())},
            current};
  if ((connectionChanged || !binding.backgroundEnabled) && !holdSchedules(profile.get())) {
    rollback(impl_->catalog.get());
    return {{StorageError::StorageFailure, QStringLiteral("schedule-hold-failed")}, current};
  }
  Statement upsert;
  Statement clearRetirement;
  quint64 next = 0;
  const bool okay =
      clearRetirement.prepare(
          impl_->catalog.get(),
          "DELETE FROM profile_retirements WHERE profile_id=? OR account_id=? "
          "OR connection_id=?") &&
      bindText(clearRetirement.get(), 1, binding.profileId) &&
      bindText(clearRetirement.get(), 2, binding.accountId) &&
      bindText(clearRetirement.get(), 3, binding.serviceConnectionId) &&
      sqlite3_step(clearRetirement.get()) == SQLITE_DONE &&
      upsert.prepare(
          impl_->catalog.get(),
          "INSERT INTO profiles(profile_id,account_id,connection_id,provider_id,"
          "display_name,adapter_kind,binding_receipt,binding_generation,"
          "consumer_enabled,background_enabled,activation_state,"
          "allowed_resource_ids,sending_identity_ids,pause_generation) "
          "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?) "
          "ON CONFLICT(profile_id) DO UPDATE SET account_id=excluded.account_id,"
          "connection_id=excluded.connection_id,provider_id=excluded.provider_id,"
          "display_name=excluded.display_name,adapter_kind=excluded.adapter_kind,"
          "binding_receipt=excluded.binding_receipt,"
          "binding_generation=excluded.binding_generation,"
          "consumer_enabled=excluded.consumer_enabled,"
          "background_enabled=excluded.background_enabled,"
          "pause_generation=excluded.pause_generation,"
          "activation_state=excluded.activation_state,"
          "allowed_resource_ids=excluded.allowed_resource_ids,"
          "sending_identity_ids=excluded.sending_identity_ids") &&
      bindText(upsert.get(), 1, binding.profileId) &&
      bindText(upsert.get(), 2, binding.accountId) &&
      bindText(upsert.get(), 3, binding.serviceConnectionId) &&
      bindText(upsert.get(), 4, binding.providerId) &&
      bindText(upsert.get(), 5, binding.displayName) &&
      bindText(upsert.get(), 6, binding.adapterKind) &&
      bindText(upsert.get(), 7, binding.bindingReceipt) &&
      bindUnsigned(upsert.get(), 8, binding.bindingGeneration) &&
      sqlite3_bind_int(upsert.get(), 9,
                       binding.activationState == QStringLiteral("active") ? 1
                                                                            : 0) ==
          SQLITE_OK &&
      sqlite3_bind_int(upsert.get(), 10, binding.backgroundEnabled ? 1 : 0) ==
          SQLITE_OK &&
      bindText(upsert.get(), 11, binding.activationState) &&
      bindText(upsert.get(), 12,
               encodeStringList(binding.allowedResourceIds)) &&
      bindText(upsert.get(), 13,
               encodeStringList(binding.sendingIdentityIds)) &&
      bindUnsigned(upsert.get(), 14, pauseGeneration) &&
      sqlite3_step(upsert.get()) == SQLITE_DONE && impl_->advanceRevision(next) &&
      commit(impl_->catalog.get());
  if (!okay) {
    rollback(impl_->catalog.get());
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())},
            current};
  }
  // Preserve the account's opt-out across reauthorization. Even if purging
  // fails, every history read also checks the receipt and generation.
  Statement purge;
  if (present && purge.prepare(profile.get(),
          "DELETE FROM recipient_history WHERE binding_receipt<>? OR binding_generation<>?") &&
      bindText(purge.get(), 1, binding.bindingReceipt) &&
      bindUnsigned(purge.get(), 2, binding.bindingGeneration))
    sqlite3_step(purge.get());
  return {{}, next};
}

IdentityResult EmailStorage::readIdentities(const ProfileScope &scope) const {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return {opened};
  return senderDirectory(database.get(), scope, true);
}

TemplateListResult EmailStorage::listTemplates(const ProfileScope &scope) const {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return {opened};

  const TemplateListResult failed{{StorageError::StorageFailure,
                                    QStringLiteral("template-read-failed")}};
  Statement rows;
  if (!rows.prepare(database.get(),
                    "SELECT template_id,revision,name,subject,plain_body,name_key "
                    "FROM mail_templates ORDER BY name_key LIMIT ?") ||
      !bindUnsigned(rows.get(), 1, maximumMailTemplates + 1))
    return failed;
  TemplateListResult result;
  int step;
  while ((step = sqlite3_step(rows.get())) == SQLITE_ROW) {
    auto *row = rows.get();
    MailTemplate item{readTextColumn(row, 0), readUnsignedColumn(row, 1),
                      readTextColumn(row, 2), readTextColumn(row, 3), readTextColumn(row, 4)};
    if (result.templates.size() >= maximumMailTemplates ||
        sqlite3_column_type(row, 1) != SQLITE_INTEGER || !item.revision ||
        !validTemplate(item) || readTextColumn(row, 5) != item.name.toCaseFolded())
      return failed;
    result.templates.append(std::move(item));
  }
  if (step != SQLITE_DONE)
    return failed;
  return result;
}

StorageResult EmailStorage::saveTemplate(const ProfileScope &scope,
                                         const MailTemplate &item) {
  QMutexLocker lock(&impl_->mutex);
  if (!validTemplate(item))
    return {StorageError::InvalidValue, QStringLiteral("invalid-template")};
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return opened;

  // Reserve the writer across revision, name and capacity checks. SQLite's
  // NOCASE only folds ASCII, so use the same Unicode key as the editor.
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("template-save-failed")};
  if (!begin(db))
    return failed;
  const auto key = item.name.toCaseFolded();
  Statement check;
  if (!check.prepare(db,
          "SELECT (SELECT revision FROM mail_templates WHERE template_id=?1),"
          "EXISTS(SELECT 1 FROM mail_templates WHERE name_key=?2 AND template_id<>?1),"
          "(SELECT count(*) FROM mail_templates)") ||
      !bindText(check.get(), 1, item.id) || !bindText(check.get(), 2, key) ||
      sqlite3_step(check.get()) != SQLITE_ROW) {
    rollback(db);
    return failed;
  }
  const auto current = readUnsignedColumn(check.get(), 0);
  const bool duplicate = sqlite3_column_int(check.get(), 1) != 0;
  const bool full = sqlite3_column_int64(check.get(), 2) >= maximumMailTemplates;
  if (sqlite3_step(check.get()) != SQLITE_DONE) {
    rollback(db);
    return failed;
  }
  if (item.revision != current) {
    rollback(db);
    return {StorageError::Conflict, QStringLiteral("template-conflict")};
  }
  if (duplicate || (!current && full)) {
    rollback(db);
    return {StorageError::InvalidValue, duplicate ? QStringLiteral("duplicate-template-name")
                                                   : QStringLiteral("template-limit")};
  }
  if (!validSqliteUnsigned(current + 1)) {
    rollback(db);
    return {StorageError::GenerationExhausted, QStringLiteral("template-revision-exhausted")};
  }

  Statement write;
  if (!write.prepare(db, current
          ? "UPDATE mail_templates SET revision=?,name=?,name_key=?,subject=?,plain_body=? "
            "WHERE template_id=?"
          : "INSERT INTO mail_templates(revision,name,name_key,subject,plain_body,template_id) "
            "VALUES(?,?,?,?,?,?)") ||
      !bindUnsigned(write.get(), 1, current + 1) ||
      !bindText(write.get(), 2, item.name) || !bindText(write.get(), 3, key) ||
      !bindText(write.get(), 4, item.subject) || !bindText(write.get(), 5, item.plainBody) ||
      !bindText(write.get(), 6, item.id) || sqlite3_step(write.get()) != SQLITE_DONE ||
      sqlite3_changes(db) != 1 || !commit(db)) {
    rollback(db);
    return failed;
  }
  return {};
}

StorageResult EmailStorage::deleteTemplate(const ProfileScope &scope, QStringView id,
                                           const quint64 expectedRevision) {
  QMutexLocker lock(&impl_->mutex);
  if (!validUuid(id) || !expectedRevision || !validSqliteUnsigned(expectedRevision))
    return {StorageError::InvalidValue, QStringLiteral("invalid-template")};
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return opened;
  Statement remove;
  if (!remove.prepare(database.get(), "DELETE FROM mail_templates WHERE template_id=? AND revision=?") ||
      !bindText(remove.get(), 1, id) || !bindUnsigned(remove.get(), 2, expectedRevision) ||
      sqlite3_step(remove.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, QStringLiteral("template-delete-failed")};
  if (sqlite3_changes(database.get()) != 1)
    return {StorageError::Conflict, QStringLiteral("template-conflict")};
  return {};
}

RecipientHistoryResult EmailStorage::readRecipientHistory(const ProfileScope &scope) const {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return {opened};
  const RecipientHistoryResult failed{{StorageError::StorageFailure,
                                       QStringLiteral("recipient-history-read-failed")}};
  // Take the privacy preference and the matching rows from one snapshot.
  Statement rows;
  if (!rows.prepare(database.get(),
          "SELECT s.enabled,h.recipient_key,h.mailbox FROM recipient_settings s "
          "LEFT JOIN recipient_history h ON s.enabled=1 AND h.binding_receipt=? "
          "AND h.binding_generation=? WHERE s.singleton=1 ORDER BY h.position DESC LIMIT ?") ||
      !bindText(rows.get(), 1, scope.bindingReceipt) ||
      !bindUnsigned(rows.get(), 2, scope.generation) ||
      !bindUnsigned(rows.get(), 3, EmailRecipients::maximumRecipientHistory) ||
      sqlite3_step(rows.get()) != SQLITE_ROW)
    return failed;
  RecipientHistoryResult result;
  result.enabled = sqlite3_column_int(rows.get(), 0) == 1;
  if (!result.enabled || sqlite3_column_type(rows.get(), 1) == SQLITE_NULL)
    return result;
  int step;
  do {
    const auto text = readTextColumn(rows.get(), 2);
    const auto item = EmailRecipients::mailbox(text);
    if (text.size() > EmailRecipients::maximumRecipientText || item.key.isEmpty() ||
        item.key != readTextColumn(rows.get(), 1))
      return failed;
    result.recipients.append(item.text);
  } while ((step = sqlite3_step(rows.get())) == SQLITE_ROW);
  if (step != SQLITE_DONE)
    return failed;
  return result;
}

StorageResult EmailStorage::updateRecipientHistory(const ProfileScope &scope,
                                                   const QString &action,
                                                   const QString &address) {
  QMutexLocker lock(&impl_->mutex);
  const bool forget = action == u"forget";
  const auto mailbox = EmailRecipients::mailbox(address);
  if (forget ? mailbox.key.isEmpty() || mailbox.address != address
             : !address.isEmpty() || (action != u"enable" && action != u"disable" && action != u"clear"))
    return {StorageError::InvalidValue, QStringLiteral("invalid-recipient-history-action")};
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return opened;
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("recipient-history-write-failed")};
  if (action == u"clear")
    return execute(db, "DELETE FROM recipient_history") ? StorageResult{} : failed;
  Statement change;
  if (forget) {
    if (!change.prepare(db, "DELETE FROM recipient_history WHERE recipient_key=? "
                             "AND binding_receipt=? AND binding_generation=?") ||
        !bindText(change.get(), 1, mailbox.key) ||
        !bindText(change.get(), 2, scope.bindingReceipt) ||
        !bindUnsigned(change.get(), 3, scope.generation) ||
        sqlite3_step(change.get()) != SQLITE_DONE)
      return failed;
  } else if (!change.prepare(db, "UPDATE recipient_settings SET enabled=? WHERE singleton=1") ||
             sqlite3_bind_int(change.get(), 1, action == u"enable") != SQLITE_OK ||
             sqlite3_step(change.get()) != SQLITE_DONE || sqlite3_changes(db) != 1) {
    return failed;
  }
  return {};
}

StorageResult EmailStorage::replaceIdentities(
    const ProfileScope &scope, const QList<SendingIdentity> &identities,
    bool available, QStringView mailboxFingerprint) {
  QMutexLocker lock(&impl_->mutex);
  if ((!available && !identities.isEmpty()) || !EmailIdentity::valid(identities))
    return {StorageError::InvalidValue, QStringLiteral("invalid-identities")};
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return opened;
  if (!begin(database.get()))
    return {StorageError::StorageFailure, QStringLiteral("identity-begin-failed")};
  if (!available) {
    // A failed lookup cannot decide which mailbox owns prior choices.
    if (execute(database.get(), "UPDATE sender_settings SET available=0") &&
        execute(database.get(), "DELETE FROM verified_senders") &&
        invalidateQueuedSenders(database.get(), scope, false) && commit(database.get()))
      return {};
    rollback(database.get());
    return {StorageError::StorageFailure, QStringLiteral("identity-write-failed")};
  }
  Statement insert;
  bool okay = confirmMailbox(database.get(), scope, mailboxFingerprint, u"sender") &&
              execute(database.get(), "DELETE FROM verified_senders") &&
              insert.prepare(database.get(),
                             "INSERT INTO verified_senders(identity_id,address,display_name,preferred) "
                             "VALUES(?,?,?,?)");
  for (const auto &identity : identities) {
    if (!okay)
      break;
    okay = sqlite3_reset(insert.get()) == SQLITE_OK &&
           bindText(insert.get(), 1, identity.id) && bindText(insert.get(), 2, identity.address) &&
           bindText(insert.get(), 3, identity.name) &&
           sqlite3_bind_int(insert.get(), 4, identity.preferred) == SQLITE_OK &&
           sqlite3_step(insert.get()) == SQLITE_DONE;
  }
  // Only successfully verified identities can expose a retained choice.
  Statement settings;
  Statement prune;
  if (!okay || !settings.prepare(database.get(),
          "INSERT INTO sender_settings(singleton,binding_receipt,binding_generation,available) "
          "VALUES(1,?,?,1) ON CONFLICT(singleton) DO UPDATE SET "
          "binding_receipt=excluded.binding_receipt,binding_generation=excluded.binding_generation,"
          "available=1,default_id=CASE WHEN binding_receipt=excluded.binding_receipt "
          "AND binding_generation=excluded.binding_generation AND "
          "default_id IN (SELECT identity_id FROM verified_senders) THEN default_id ELSE '' END") ||
      !bindText(settings.get(), 1, scope.bindingReceipt) ||
      !bindUnsigned(settings.get(), 2, scope.generation) ||
      sqlite3_step(settings.get()) != SQLITE_DONE ||
      !prune.prepare(database.get(),
          "DELETE FROM identity_signatures WHERE binding_receipt<>? OR binding_generation<>? "
          "OR NOT EXISTS (SELECT 1 FROM verified_senders v "
          "WHERE v.identity_id=identity_signatures.identity_id "
          "AND identity_signatures.address=v.address)") ||
      !bindText(prune.get(), 1, scope.bindingReceipt) ||
      !bindUnsigned(prune.get(), 2, scope.generation) ||
      sqlite3_step(prune.get()) != SQLITE_DONE ||
      !invalidateQueuedSenders(database.get(), scope, available) ||
      !commit(database.get())) {
    rollback(database.get());
    return {StorageError::StorageFailure, QStringLiteral("identity-write-failed")};
  }
  return {};
}

StorageResult EmailStorage::setDefaultIdentity(const ProfileScope &scope,
                                                const QString &id) {
  QMutexLocker lock(&impl_->mutex);
  if (!id.isEmpty() && !validUuid(id))
    return {StorageError::InvalidValue, QStringLiteral("invalid-default-identity")};
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return opened;
  Statement save;
  if (!save.prepare(database.get(),
                    "UPDATE sender_settings SET default_id=?1 WHERE singleton=1 AND "
                    "binding_receipt=?2 AND binding_generation=?3 AND "
                    "(?1='' OR (available=1 AND ?1 IN (SELECT identity_id FROM verified_senders)))") ||
      !bindText(save.get(), 1, id) || !bindText(save.get(), 2, scope.bindingReceipt) ||
      !bindUnsigned(save.get(), 3, scope.generation) ||
      sqlite3_step(save.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, QStringLiteral("default-identity-write-failed")};
  if (sqlite3_changes(database.get()) != 1)
    return {StorageError::InvalidValue, QStringLiteral("invalid-default-identity")};
  return {};
}

StorageResult EmailStorage::setSignature(const ProfileScope &scope,
                                         const QString &id,
                                         const QVariantMap &signature) {
  QMutexLocker lock(&impl_->mutex);
  if (!validUuid(id) || !EmailSignature::valid(signature))
    return {StorageError::InvalidValue, QStringLiteral("invalid-signature")};
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return opened;
  if (!begin(database.get()))
    return {StorageError::StorageFailure, QStringLiteral("signature-begin-failed")};
  const auto directory = senderDirectory(database.get(), scope);
  const auto sender = std::ranges::find(directory.identities, id, &SendingIdentity::id);
  if (!directory.ok() || sender == directory.identities.end()) {
    rollback(database.get());
    if (!directory.ok())
      return directory;
    return {StorageError::InvalidValue, QStringLiteral("invalid-signature-identity")};
  }
  const auto text = signature.value(QStringLiteral("text")).toString();
  Statement save;
  if (!save.prepare(database.get(), text.isEmpty()
          ? "DELETE FROM identity_signatures WHERE identity_id=?"
          : "INSERT OR REPLACE INTO identity_signatures(identity_id,address,binding_receipt,"
            "binding_generation,signature,new_messages,replies,placement) VALUES(?,?,?,?,?,?,?,?)") ||
      !bindText(save.get(), 1, id) ||
      (!text.isEmpty() &&
       (!bindText(save.get(), 2, sender->address) ||
        !bindText(save.get(), 3, scope.bindingReceipt) ||
        !bindUnsigned(save.get(), 4, scope.generation) ||
        !bindText(save.get(), 5, text) ||
        sqlite3_bind_int(save.get(), 6, signature.value(QStringLiteral("newMessages")).toBool()) != SQLITE_OK ||
        sqlite3_bind_int(save.get(), 7, signature.value(QStringLiteral("replies")).toBool()) != SQLITE_OK ||
        !bindText(save.get(), 8, signature.value(QStringLiteral("placement")).toString()))) ||
      sqlite3_step(save.get()) != SQLITE_DONE || !commit(database.get())) {
    rollback(database.get());
    return {StorageError::StorageFailure, QStringLiteral("signature-write-failed")};
  }
  return {};
}

DraftListResult EmailStorage::listDrafts(const DraftScope &scope,
                                         const quint32 offset,
                                         const quint32 limit,
                                         const DraftQuery &query) const {
  QMutexLocker lock(&impl_->mutex);
  if (!limit || limit > 50)
    return {{StorageError::InvalidValue, QStringLiteral("invalid-draft-limit")}};
  QStringView search(query.search);
  if (!validSingleLine(search, 256))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-draft-search")}};
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return {opened};

  QByteArray sql =
      "SELECT draft_id,revision,updated_utc_ms,interrupted,recipients_to,subject,"
      "created_utc_ms,(SELECT count(*) FROM draft_attachments WHERE draft_id=drafts.draft_id) "
      "FROM drafts WHERE NOT EXISTS (SELECT 1 FROM outbox WHERE outbox.draft_id=drafts.draft_id) ";
  if (query.recovered)
    sql += "AND interrupted=1 ";
  if (query.attachments)
    sql += "AND EXISTS (SELECT 1 FROM draft_attachments WHERE draft_id=drafts.draft_id) ";
  if (!search.isEmpty()) {
    if (sqlite3_create_function_v2(database.get(), "draft_contains", 1,
                                   SQLITE_UTF16 | SQLITE_DETERMINISTIC | SQLITE_DIRECTONLY,
                                   &search, draftContains, nullptr, nullptr, nullptr) != SQLITE_OK)
      return {{StorageError::StorageFailure, QStringLiteral("draft-list-failed")}};
    sql += "AND (draft_contains(subject) OR draft_contains(recipients_to) "
           "OR draft_contains(recipients_cc) OR draft_contains(recipients_bcc) "
           "OR EXISTS (SELECT 1 FROM draft_attachments WHERE draft_id=drafts.draft_id "
           "AND draft_contains(name))) ";
  }
  sql += query.created ? "ORDER BY created_utc_ms DESC," : "ORDER BY updated_utc_ms DESC,";
  sql += "draft_id LIMIT ? OFFSET ?";
  Statement page;
  if (!page.prepare(database.get(), sql.constData()) ||
      !bindUnsigned(page.get(), 1, limit + 1) ||
      !bindUnsigned(page.get(), 2, offset))
    return {{StorageError::StorageFailure, QStringLiteral("draft-list-failed")}};
  DraftListResult result;
  int step;
  while ((step = sqlite3_step(page.get())) == SQLITE_ROW) {
    if (result.drafts.size() == limit) {
      result.hasMore = true;
      break;
    }
    LocalDraft draft;
    if (!readDraftRow(page.get(), draft, true))
      return {{StorageError::StorageFailure, QStringLiteral("invalid-draft-row")}};
    result.drafts.push_back(std::move(draft));
  }
  if (!result.hasMore && step != SQLITE_DONE)
    return {{StorageError::StorageFailure, QStringLiteral("draft-list-failed")}};
  return result;
}

DraftReadResult EmailStorage::readDraft(const DraftScope &scope,
                                        QStringView draftId) const {
  QMutexLocker lock(&impl_->mutex);
  if (!validUuid(draftId))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-draft-id")}};
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return {opened};
  return loadDraft(database.get(), draftId, false, true);
}

DraftResult EmailStorage::saveDraft(QStringView profileId, QStringView draftId,
                                    const quint64 expectedRevision,
                                    QStringView subject, QStringView plainBody) {
  DraftScope scope{.profileId = profileId.toString()};
  {
    QMutexLocker lock(&impl_->mutex);
    const auto ready = impl_->ensureMutable();
    if (!ready.ok())
      return {ready};
    if (!validUuid(profileId))
      return {{StorageError::InvalidValue, QStringLiteral("invalid-profile-id")}};
    Statement profile;
    if (!profile.prepare(impl_->catalog.get(),
                         "SELECT binding_receipt,binding_generation FROM profiles "
                         "WHERE profile_id=?") ||
        !bindText(profile.get(), 1, profileId))
      return {{StorageError::StorageFailure, QStringLiteral("profile-read-failed")}};
    const int step = sqlite3_step(profile.get());
    if (step == SQLITE_DONE)
      return {{StorageError::NotFound, QStringLiteral("profile-not-found")}};
    if (step != SQLITE_ROW)
      return {{StorageError::StorageFailure, QStringLiteral("profile-read-failed")}};
    scope.bindingReceipt = readTextColumn(profile.get(), 0);
    scope.generation = readUnsignedColumn(profile.get(), 1);
  }
  // The subject/body-only entry point must preserve fields it cannot edit.
  LocalDraft draft;
  if (expectedRevision) {
    auto current = readDraft(scope, draftId);
    if (!current.ok())
      return {{current.error, current.detail}};
    draft = std::move(current.draft);
    draft.attachments.reset();
    if (draft.plainBody != plainBody) {
      draft.signatureRange.clear();
      draft.formatting.clear();
    }
  }
  draft.draftId = draftId.toString();
  draft.subject = subject.toString();
  draft.plainBody = plainBody.toString();
  draft.revision = expectedRevision;
  return saveDraft(scope, draft);
}

DraftResult EmailStorage::saveDraft(const DraftScope &scope,
                                    const LocalDraft &draft) {
  QMutexLocker lock(&impl_->mutex);
  if (!validDraft(draft))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-draft")}};
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return {opened};

  // Reserve the writer before checking the revision. A stale editor must never
  // overwrite newer work or resurrect a discarded draft.
  if (!begin(database.get()))
    return {{StorageError::StorageFailure, QStringLiteral("draft-begin-failed")}};
  Statement existing;
  if (!existing.prepare(database.get(),
                        "SELECT revision,EXISTS(SELECT 1 FROM outbox WHERE "
                        "outbox.draft_id=drafts.draft_id),identity_id "
                        "FROM drafts LEFT JOIN draft_senders USING(draft_id) WHERE draft_id=?1 "
                        "UNION ALL SELECT 0,1,NULL FROM sent_drafts WHERE draft_id=?1") ||
      !bindText(existing.get(), 1, draft.draftId)) {
    rollback(database.get());
    return {{StorageError::StorageFailure, QStringLiteral("draft-read-failed")}};
  }
  const int step = sqlite3_step(existing.get());
  const quint64 current =
      step == SQLITE_ROW ? readUnsignedColumn(existing.get(), 0) : 0;
  const bool queued = step == SQLITE_ROW && sqlite3_column_int(existing.get(), 1);
  const auto previousSender = current ? readTextColumn(existing.get(), 2) : QString{};
  if (step != SQLITE_DONE &&
      (step != SQLITE_ROW || (!queued && !current) || sqlite3_step(existing.get()) != SQLITE_DONE)) {
    rollback(database.get());
    return {{StorageError::StorageFailure, QStringLiteral("draft-read-failed")}};
  }
  if (queued || current != draft.revision) {
    rollback(database.get());
    return {{StorageError::Conflict, QStringLiteral("draft-revision-conflict")},
            current};
  }
  if (current >= static_cast<quint64>(std::numeric_limits<sqlite3_int64>::max())) {
    rollback(database.get());
    return {{StorageError::GenerationExhausted,
             QStringLiteral("draft-revision-exhausted")},
            current};
  }

  const auto next = current + 1;
  Statement update;
  const bool okay =
      update.prepare(
          database.get(),
          "INSERT INTO drafts(draft_id,revision,subject,plain_body,dirty,updated_utc_ms,"
          "recipients_to,recipients_cc,recipients_bcc,interrupted,created_utc_ms,formatting) "
          "VALUES(?,?,?,?,1,?,?,?,?,?,?5,?10) ON CONFLICT(draft_id) DO UPDATE SET "
          "revision=excluded.revision,subject=excluded.subject,plain_body=excluded.plain_body,"
          "dirty=1,updated_utc_ms=excluded.updated_utc_ms,recipients_to=excluded.recipients_to,"
          "recipients_cc=excluded.recipients_cc,recipients_bcc=excluded.recipients_bcc,"
          "interrupted=excluded.interrupted,formatting=excluded.formatting") &&
      bindText(update.get(), 1, draft.draftId) &&
      bindUnsigned(update.get(), 2, next) &&
      bindText(update.get(), 3, draft.subject) &&
      bindText(update.get(), 4, draft.plainBody) &&
      sqlite3_bind_int64(update.get(), 5, nowMilliseconds()) == SQLITE_OK &&
      bindText(update.get(), 6, draft.to) &&
      bindText(update.get(), 7, draft.cc) &&
      bindText(update.get(), 8, draft.bcc) &&
      sqlite3_bind_int(update.get(), 9, draft.interrupted) == SQLITE_OK &&
      bindText(update.get(), 10, draft.formatting) &&
      sqlite3_step(update.get()) == SQLITE_DONE &&
      sqlite3_changes(database.get()) == 1 &&
      recordRevision(database.get(), draft.draftId, next);
  if (okay && !draft.inReplyTo.isEmpty()) {
    // A thread belongs to the draft, not to an individual autosave.
    Statement thread;
    if (!thread.prepare(database.get(), current
            ? "SELECT 1 FROM draft_threads WHERE draft_id=? AND in_reply_to=? AND thread_refs=?"
            : "INSERT INTO draft_threads(draft_id,in_reply_to,thread_refs) VALUES(?,?,?)") ||
        !bindText(thread.get(), 1, draft.draftId) ||
        !bindText(thread.get(), 2, draft.inReplyTo) ||
        !bindText(thread.get(), 3, draft.references) ||
        sqlite3_step(thread.get()) != (current ? SQLITE_ROW : SQLITE_DONE)) {
      rollback(database.get());
      return {{StorageError::StorageFailure, QStringLiteral("draft-thread-failed")}, current};
    }
  }
  // An autosave may retain an address the provider has since withdrawn.
  // Only a new selection must resolve to a currently verified address.
  if (okay && draft.identitySpecified && (!current || previousSender != draft.identityId)) {
    const auto saved = updateDraftSender(database.get(), scope, draft);
    if (!saved.ok()) {
      rollback(database.get());
      return {saved, current};
    }
  }
  if (okay && (current || !draft.signatureRange.isEmpty())) {
    Statement save;
    const auto &range = draft.signatureRange;
    if (!save.prepare(database.get(), range.isEmpty()
            ? "DELETE FROM draft_signature_ranges WHERE draft_id=?"
            : "INSERT OR REPLACE INTO draft_signature_ranges(draft_id,block_start,block_length,"
              "quote_start) VALUES(?,?,?,?)") ||
        !bindText(save.get(), 1, draft.draftId) ||
        (!range.isEmpty() &&
         (sqlite3_bind_int(save.get(), 2, range.value(QStringLiteral("start")).toInt()) != SQLITE_OK ||
          sqlite3_bind_int(save.get(), 3, range.value(QStringLiteral("length")).toInt()) != SQLITE_OK ||
          sqlite3_bind_int(save.get(), 4, range.value(QStringLiteral("quote")).toInt()) != SQLITE_OK)) ||
        sqlite3_step(save.get()) != SQLITE_DONE) {
      rollback(database.get());
      return {{StorageError::StorageFailure, QStringLiteral("draft-signature-write-failed")}, current};
    }
  }
  if (okay && draft.attachments) {
    const auto files = updateAttachments(database.get(), draft.draftId,
                                         *draft.attachments);
    if (!files.ok()) {
      rollback(database.get());
      return {files, current};
    }
  }
  if (!okay || impl_->injectFailure(u"draft-before-commit") ||
      !commit(database.get())) {
    rollback(database.get());
    return {{StorageError::StorageFailure, QStringLiteral("draft-save-failed")},
            current};
  }
  return {{}, next};
}

StorageResult EmailStorage::discardDraft(const DraftScope &scope,
                                         QStringView draftId,
                                         const quint64 expectedRevision) {
  return discardDrafts(scope, {{draftId.toString(), expectedRevision}});
}

StorageResult EmailStorage::discardDrafts(
    const DraftScope &scope, const QVector<DraftSelection> &selection) {
  QMutexLocker lock(&impl_->mutex);
  if (selection.isEmpty() || selection.size() > 50)
    return {StorageError::InvalidValue, QStringLiteral("invalid-draft-selection")};
  QSet<QString> ids;
  for (const auto &item : selection) {
    if (!validUuid(item.draftId) || !item.revision ||
        item.revision > static_cast<quint64>(std::numeric_limits<sqlite3_int64>::max()) ||
        ids.contains(item.draftId))
      return {StorageError::InvalidValue, QStringLiteral("invalid-draft")};
    ids.insert(item.draftId);
  }
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return opened;
  Statement remove;
  Statement history;
  // Legacy stores do not all have cascading foreign keys. Explicitly remove
  // revisions only after the exact, unqueued draft was removed.
  const StorageResult failed{StorageError::StorageFailure,
                             QStringLiteral("draft-discard-failed")};
  if (!remove.prepare(database.get(),
                      "DELETE FROM drafts WHERE draft_id=? AND revision=? AND NOT EXISTS "
                      "(SELECT 1 FROM outbox WHERE outbox.draft_id=drafts.draft_id)") ||
      !history.prepare(database.get(), "DELETE FROM draft_revisions WHERE draft_id=?") ||
      !begin(database.get()))
    return failed;
  for (const auto &item : selection) {
    if (sqlite3_reset(remove.get()) != SQLITE_OK ||
        !bindText(remove.get(), 1, item.draftId) ||
        !bindUnsigned(remove.get(), 2, item.revision) ||
        sqlite3_step(remove.get()) != SQLITE_DONE) {
      rollback(database.get());
      return failed;
    }
    if (sqlite3_changes(database.get()) != 1) {
      rollback(database.get());
      return {StorageError::Conflict, QStringLiteral("draft-revision-conflict")};
    }
    if (sqlite3_reset(history.get()) != SQLITE_OK ||
        !bindText(history.get(), 1, item.draftId) ||
        sqlite3_step(history.get()) != SQLITE_DONE) {
      rollback(database.get());
      return failed;
    }
  }
  if (impl_->injectFailure(u"discard-before-commit") || !commit(database.get())) {
    rollback(database.get());
    return failed;
  }
  return {};
}

namespace {

[[nodiscard]] StorageResult insertOutbox(sqlite3 *database, QStringView outboxId,
                                         QStringView draftId, QStringView bindingReceipt,
                                         qint64 now) {
  Statement insert;
  if (!insert.prepare(
          database,
          "INSERT INTO outbox(outbox_id,draft_id,binding_receipt,state,created_utc_ms,updated_utc_ms) "
          "VALUES(?,?,?,'queued',?,?)") ||
      !bindText(insert.get(), 1, outboxId) ||
      !bindText(insert.get(), 2, draftId) ||
      !bindText(insert.get(), 3, bindingReceipt) ||
      sqlite3_bind_int64(insert.get(), 4, now) != SQLITE_OK ||
      sqlite3_bind_int64(insert.get(), 5, now) != SQLITE_OK ||
      sqlite3_step(insert.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, sqliteDetail(database)};
  return {};
}

// A retry must reproduce the reviewed message and the entire envelope. A
// changed Bcc would otherwise be invisible in a hash of the MIME alone.
// Addresses cannot contain NUL. A second NUL ends the address list.
[[nodiscard]] QByteArray messageDigest(const OutboundMessage &message) {
  QCryptographicHash hash(QCryptographicHash::Sha256);
  const auto addAddress = [&hash](const QString &address) {
    hash.addData(address.toUtf8());
    hash.addData(QByteArrayView("\0", 1));
  };
  addAddress(message.sender);
  for (const auto &recipient : message.recipients)
    addAddress(recipient);
  hash.addData(QByteArrayView("\0", 1));
  hash.addData(message.mime);
  return hash.result();
}

[[nodiscard]] bool savePreparation(sqlite3 *db, QStringView id, const QByteArray &digest) {
  Statement row;
  return row.prepare(db, "INSERT INTO outbox_preparations(outbox_id,digest) VALUES(?,?)") &&
         bindText(row.get(), 1, id) && bindData(row.get(), 2, digest) &&
         sqlite3_step(row.get()) == SQLITE_DONE;
}

// Read under the same writer reservation as retry or admission. Keep only
// the digest on disk, without duplicating the body, files or blind recipients.
[[nodiscard]] std::optional<OutboundMessage>
preparedCopy(sqlite3 *db, QStringView id, const LocalDraft &draft,
             QStringView attemptId = u"") {
  Statement original;
  if (!original.prepare(db, "SELECT o.created_utc_ms,p.digest FROM outbox o "
                            "JOIN outbox_preparations p USING(outbox_id) "
                            "WHERE o.outbox_id=? AND p.attempt_id=?") ||
      !bindText(original.get(), 1, id) || !bindText(original.get(), 2, attemptId) ||
      sqlite3_step(original.get()) != SQLITE_ROW ||
      sqlite3_column_bytes(original.get(), 1) != 32)
    return {};
  auto message = prepareMessage(draft, id, sqlite3_column_int64(original.get(), 0));
  const auto *bytes = static_cast<const char *>(sqlite3_column_blob(original.get(), 1));
  if (!message || !bytes || messageDigest(*message) != QByteArrayView(bytes, 32))
    return {};
  return message;
}

[[nodiscard]] OutboxResult checkDraft(sqlite3 *database, const ProfileScope &scope,
                                      QStringView adapter, const DraftSelection &selection,
                                      bool queued) {
  if (!validUuid(selection.draftId) || !selection.revision)
    return {{StorageError::InvalidValue, QStringLiteral("invalid-draft-selection")}};
  auto loaded = loadDraft(database, selection.draftId, queued);
  if (!loaded.ok() && loaded.detail != u"invalid-attachments")
    return {{loaded.error, loaded.detail}};
  auto &draft = loaded.draft;
  if (draft.revision != selection.revision)
    return {{StorageError::Conflict, QStringLiteral("draft-revision-conflict")}};
  QString issue = loaded.detail;
  if (issue.isEmpty())
    issue = EmailRecipients::validate(draft.to, draft.cc, draft.bcc);
  if (issue.isEmpty() && (EmailIdentity::supported(adapter) || !draft.identityId.isEmpty())) {
    const auto directory = senderDirectory(database, scope);
    if (!directory.ok())
      return {{directory.error, directory.detail}};
    const auto &senders = directory.identities;
    const auto sender = std::ranges::find(senders, draft.identityId, &SendingIdentity::id);
    if (!directory.available)
      issue = QStringLiteral("unavailable-identity");
    else if (draft.identityId.isEmpty())
      issue = QStringLiteral("missing-identity");
    else if (sender == senders.end() ||
             sender->address.compare(draft.identityAddress, Qt::CaseInsensitive) != 0)
      issue = QStringLiteral("invalid-identity");
  }
  if (issue.isEmpty() && !validReplyAttachments(draft))
    issue = QStringLiteral("invalid-calendar-reply");
  if (!issue.isEmpty())
    return {{}, {.state = issue == u"unavailable-identity" ? QStringLiteral("retryable")
                                                           : QStringLiteral("user-action"),
                 .issue = issue}};
  return {{}, {.draft = std::move(draft), .state = QStringLiteral("ready")}};
}

// The list and mutations share the same projection and eligibility checks.
// A changed grant allows local recovery only. An uncertain submission must
// never be interpreted as permission to queue another copy.
[[nodiscard]] OutboxListResult outboxRows(sqlite3 *database, const ProfileScope &scope,
                                         quint32 offset, QStringView outboxId = {},
                                         QStringView draftId = {}, QStringView adapter = {}) {
  QByteArray sql = R"SQL(
SELECT d.draft_id,d.revision,d.updated_utc_ms,d.interrupted,d.recipients_to,
       d.subject,d.created_utc_ms,(SELECT count(*) FROM draft_attachments WHERE draft_id=d.draft_id),
       o.outbox_id,o.state,o.binding_receipt,r.binding_generation,r.draft_revision,r.issue,
       EXISTS(SELECT 1 FROM outbox other WHERE other.draft_id=o.draft_id AND other.outbox_id<>o.outbox_id),
       p.attempt_id, f.adapter, s.schedule_id, s.scheduled_utc_ms, s.time_zone, s.held
FROM outbox o JOIN drafts d USING(draft_id) LEFT JOIN outbox_reviews r USING(outbox_id)
LEFT JOIN outbox_preparations p USING(outbox_id) LEFT JOIN provider_submissions f USING(outbox_id)
LEFT JOIN outbox_schedules s USING(outbox_id)
WHERE )SQL";
  if (!outboxId.isEmpty())
    sql += "o.outbox_id=?1";
  else if (!draftId.isEmpty())
    sql += "o.draft_id=?1";
  else
    sql += "o.state<>'complete'";
  sql += " ORDER BY o.created_utc_ms DESC,o.outbox_id LIMIT 51 OFFSET ?2";
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("outbox-read-failed")};
  Statement page;
  if (!page.prepare(database, sql.constData()) ||
      (!outboxId.isEmpty() && !bindText(page.get(), 1, outboxId)) ||
      (!draftId.isEmpty() && !bindText(page.get(), 1, draftId)) ||
      !bindUnsigned(page.get(), 2, offset))
    return {failed};
  OutboxListResult result;
  int step;
  while ((step = sqlite3_step(page.get())) == SQLITE_ROW) {
    if (result.entries.size() == 50) {
      result.hasMore = true;
      return result;
    }
    OutboxEntry entry;
    auto *row = page.get();
    entry.outboxId = readTextColumn(row, 8);
    entry.state = readTextColumn(row, 9);
    if (!validUuid(entry.outboxId) || !readDraftRow(row, entry.draft, true) ||
        !validOutboxState(entry.state))
      return {failed};
    const bool current = readTextColumn(row, 10) == scope.bindingReceipt &&
                         readUnsignedColumn(row, 11) == scope.generation &&
                         readUnsignedColumn(row, 12) == entry.draft.revision;
    const bool duplicate = sqlite3_column_int(row, 14);
    const bool inFlight = sqlite3_column_type(row, 16) != SQLITE_NULL;
    if (supportsSubmission(adapter) && current && !duplicate &&
        readTextColumn(row, 16) == adapter && validUuid(readTextColumn(row, 15)) &&
        (entry.state == u"unknown" || entry.state == u"accepted")) {
      entry.canCheck = true;
      entry.issue = readTextColumn(row, 13);
    } else if (duplicate || inFlight || !readTextColumn(row, 15).isEmpty() ||
               (entry.state != u"queued" && entry.state != u"retryable" && entry.state != u"user-action")) {
      entry.state = QStringLiteral("unknown");
    } else if (!current) {
      entry.state = QStringLiteral("user-action");
      entry.issue = QStringLiteral("changed-binding");
    } else {
      entry.issue = readTextColumn(row, 13);
      entry.canSend = supportsSubmission(adapter) && entry.state == u"queued" && entry.issue.isEmpty() &&
                      sqlite3_column_type(row, 15) != SQLITE_NULL;
    }
    if (sqlite3_column_type(row, 17) != SQLITE_NULL) {
      entry.scheduleId = readTextColumn(row, 17);
      entry.scheduledUtcMs = sqlite3_column_int64(row, 18);
      entry.timeZone = readTextColumn(row, 19);
      if (!validUuid(entry.scheduleId) || !validScheduleTime(entry.scheduledUtcMs) ||
          !validSingleLine(entry.timeZone, 128) || entry.timeZone.isEmpty() ||
          !validBooleanColumn(row, 20))
        return {failed};
      entry.scheduleHeld = sqlite3_column_int(row, 20) != 0 || entry.state != u"queued";
    }
    result.entries.push_back(std::move(entry));
  }
  if (step != SQLITE_DONE)
    return {failed};
  return result;
}

[[nodiscard]] bool updateOutboxStatus(sqlite3 *db, QStringView outboxId,
                                      QStringView state, QStringView issue) {
  Statement review;
  Statement update;
  return review.prepare(db, "UPDATE outbox_reviews SET issue=? WHERE outbox_id=?") &&
         bindText(review.get(), 1, issue) && bindText(review.get(), 2, outboxId) &&
         sqlite3_step(review.get()) == SQLITE_DONE && sqlite3_changes(db) == 1 &&
         update.prepare(db, "UPDATE outbox SET state=?,updated_utc_ms=? WHERE outbox_id=?") &&
         bindText(update.get(), 1, state) && bindUnsigned(update.get(), 2, nowMilliseconds()) &&
         bindText(update.get(), 3, outboxId) && sqlite3_step(update.get()) == SQLITE_DONE &&
         sqlite3_changes(db) == 1;
}

[[nodiscard]] OutboxResult localOutboxEntry(sqlite3 *database, const ProfileScope &scope,
                                            QStringView outboxId) {
  if (!validUuid(outboxId))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-outbox-id")}};
  auto rows = outboxRows(database, scope, 0, outboxId);
  if (!rows.ok())
    return {{rows.error, rows.detail}};
  if (rows.entries.isEmpty())
    return {{StorageError::NotFound, QStringLiteral("outbox-not-found")}};
  if (rows.entries.first().state == u"unknown")
    return {{StorageError::Conflict, QStringLiteral("outbox-not-local")}};
  return {{}, std::move(rows.entries.first())};
}

} // namespace

OutboxListResult EmailStorage::listOutbox(const ProfileScope &scope, quint32 offset) {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok())
    return {opened};
  return outboxRows(database.get(), scope, offset, {}, {}, adapter);
}

OutboxResult EmailStorage::reviewDraft(const ProfileScope &scope,
                                       const DraftSelection &selection) {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok())
    return {opened};
  return checkDraft(database.get(), scope, adapter, selection, false);
}

OutboxResult EmailStorage::queueDraft(const ProfileScope &scope,
                                      const DraftSelection &selection) {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok())
    return {opened};
  if (!validUuid(selection.draftId) || !selection.revision)
    return {{StorageError::InvalidValue, QStringLiteral("invalid-draft-selection")}};
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("outbox-queue-failed")};
  if (!begin(db))
    return {failed};
  // A lost reply can replay the same request after a restart. Match the
  // original review instead of inserting a second message.
  auto existing = outboxRows(db, scope, 0, {}, selection.draftId);
  if (!existing.ok())
    return {{existing.error, existing.detail}};
  if (!existing.entries.isEmpty()) {
    auto &entry = existing.entries.first();
    if (entry.state == u"unknown" || entry.issue == u"changed-binding" ||
        entry.draft.revision != selection.revision)
      return {{StorageError::Conflict, QStringLiteral("outbox-conflict")}};
    return {{}, std::move(entry)};
  }
  auto checked = checkDraft(db, scope, adapter, selection, false);
  if (!checked.ok() || !checked.entry.issue.isEmpty())
    return checked;
  const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
  const auto created = nowMilliseconds();
  QByteArray digest;
  // Account-only drafts have no verified envelope sender. Keep them local
  // without inventing a From address from a display name or incoming mail.
  if (!checked.entry.draft.identityId.isEmpty()) {
    const auto message = prepareMessage(checked.entry.draft, id, created);
    if (!message)
      return {{}, {.state = QStringLiteral("user-action"),
                   .issue = QStringLiteral("invalid-message")}};
    digest = messageDigest(*message);
  }
  Statement review;
  Statement finish;
  if (!insertOutbox(db, id, selection.draftId, scope.bindingReceipt, created).ok() ||
      !review.prepare(db, "INSERT INTO outbox_reviews(outbox_id,binding_generation,draft_revision) "
                          "VALUES(?,?,?)") ||
      !bindText(review.get(), 1, id) || !bindUnsigned(review.get(), 2, scope.generation) ||
      !bindUnsigned(review.get(), 3, selection.revision) || sqlite3_step(review.get()) != SQLITE_DONE ||
      (!digest.isEmpty() && !savePreparation(db, id, digest)) ||
      !finish.prepare(db, "UPDATE drafts SET interrupted=0 WHERE draft_id=? AND revision=?") ||
      !bindText(finish.get(), 1, selection.draftId) ||
      !bindUnsigned(finish.get(), 2, selection.revision) || sqlite3_step(finish.get()) != SQLITE_DONE ||
      sqlite3_changes(db) != 1)
    return {failed};
  auto result = localOutboxEntry(db, scope, id);
  if (!result.ok() || impl_->injectFailure(u"outbox-queue-before-commit") || !commit(db))
    return {failed};
  return result;
}

OutboxResult EmailStorage::retryOutbox(const ProfileScope &scope, QStringView outboxId) {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok())
    return {opened};
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("outbox-retry-failed")};
  if (!begin(db))
    return {failed};
  auto result = localOutboxEntry(db, scope, outboxId);
  if (!result.ok())
    return result;
  auto &entry = result.entry;
  if (!entry.scheduleId.isEmpty() || entry.issue == u"changed-binding" ||
      entry.issue == u"submission-rejected" ||
      entry.issue == u"changed-message")
    return {{StorageError::Conflict, QStringLiteral("outbox-review-required")}};
  auto checked = checkDraft(db, scope, adapter, {entry.draft.draftId, entry.draft.revision}, true);
  if (!checked.ok())
    return checked;
  entry.issue = checked.entry.issue;
  entry.state = entry.issue.isEmpty() ? QStringLiteral("queued") : checked.entry.state;
  if (entry.issue.isEmpty() && !checked.entry.draft.identityId.isEmpty() &&
      !preparedCopy(db, outboxId, checked.entry.draft)) {
    entry.issue = QStringLiteral("changed-message");
    entry.state = QStringLiteral("user-action");
  }
  if (!updateOutboxStatus(db, outboxId, entry.state, entry.issue) ||
      impl_->injectFailure(u"outbox-retry-before-commit") || !commit(db))
    return {failed};
  return result;
}

namespace {

[[nodiscard]] OutboxResult checkedSubmission(sqlite3 *db, const ProfileScope &scope,
                                              QStringView adapter, QStringView outboxId,
                                              OutboundMessage &message) {
  const auto current = localOutboxEntry(db, scope, outboxId);
  if (!current.ok())
    return current;
  const auto &entry = current.entry;
  if (entry.state != u"queued" || !entry.issue.isEmpty())
    return {{StorageError::Conflict, QStringLiteral("submission-not-ready")}};
  auto checked = checkDraft(db, scope, adapter,
                            {entry.draft.draftId, entry.draft.revision}, true);
  if (!checked.ok())
    return checked;
  if (!checked.entry.issue.isEmpty() || checked.entry.draft.identityId.isEmpty())
    return {{StorageError::Conflict, QStringLiteral("submission-review-required")}};
  auto copy = preparedCopy(db, outboxId, checked.entry.draft);
  if (!copy)
    return {{StorageError::Conflict, QStringLiteral("submission-review-required")}};
  message = std::move(*copy);
  checked.entry.outboxId = entry.outboxId;
  checked.entry.scheduleId = entry.scheduleId;
  checked.entry.scheduledUtcMs = entry.scheduledUtcMs;
  checked.entry.timeZone = entry.timeZone;
  checked.entry.scheduleHeld = entry.scheduleHeld;
  checked.entry.canSend = supportsSubmission(adapter);
  return checked;
}

struct Attempt {
  QString id;
  QString draftId;
  QString messageId;
  QString emailId;
  QString sender;
  bool checkpointed = false;
  bool uncertain = false;
  bool accepted = false;
  bool deliveryFailed = false;
  bool appendClaimed = false;
  [[nodiscard]] bool providerSubmission() const { return !messageId.isEmpty(); }
};

// All callers reserve the writer before reading the attempt and keep that
// reservation through the corresponding state transition.
[[nodiscard]] std::optional<Attempt> currentAttempt(sqlite3 *db, const ProfileScope &scope,
                                                     QStringView outboxId, QStringView adapter) {
  Statement query;
  if (!validUuid(outboxId) || !query.prepare(db, R"SQL(
SELECT p.attempt_id, o.draft_id, f.message_id, f.email_id, s.address, f.checkpointed,
       f.uncertain, o.state, r.issue, f.adapter, f.append_claimed
FROM outbox o JOIN outbox_reviews r USING(outbox_id)
JOIN outbox_preparations p USING(outbox_id) JOIN drafts d USING(draft_id)
LEFT JOIN draft_senders s USING(draft_id)
LEFT JOIN provider_submissions f USING(outbox_id)
WHERE o.outbox_id=? AND o.binding_receipt=? AND r.binding_generation=?
  AND r.draft_revision=d.revision AND o.state IN ('unknown','accepted')
)SQL") || !bindText(query.get(), 1, outboxId) ||
      !bindText(query.get(), 2, scope.bindingReceipt) ||
      !bindUnsigned(query.get(), 3, scope.generation) || sqlite3_step(query.get()) != SQLITE_ROW)
    return {};
  auto *row = query.get();
  Attempt result{readTextColumn(row, 0), readTextColumn(row, 1), readTextColumn(row, 2),
                 readTextColumn(row, 3), readTextColumn(row, 4), sqlite3_column_int(row, 5) != 0,
                 sqlite3_column_int(row, 6) != 0, readTextColumn(row, 7) == u"accepted",
                 readTextColumn(row, 8) == u"delivery-failed", sqlite3_column_int(row, 10) != 0};
  if (!validUuid(result.id) || !validUuid(result.draftId))
    return {};
  if (sqlite3_column_type(row, 9) != SQLITE_NULL &&
      (readTextColumn(row, 9) != adapter || !supportsSubmission(adapter) ||
       !EmailIdentity::validAddress(result.sender) || !EmailThread::validId(result.messageId) ||
       !validSingleLine(result.emailId, 1024) ||
       (result.appendClaimed && (!EmailIdentity::usesSmtp(adapter) || !result.accepted)) ||
       (EmailIdentity::usesSmtp(adapter) && result.checkpointed && result.emailId != result.messageId) ||
       (result.accepted && (!result.checkpointed || result.emailId.isEmpty()))))
    return {};
  return result;
}

[[nodiscard]] bool updateOne(sqlite3 *db, const char *sql, QStringView key) {
  Statement stmt;
  return stmt.prepare(db, sql) && bindText(stmt.get(), 1, key) &&
         sqlite3_step(stmt.get()) == SQLITE_DONE && sqlite3_changes(db) == 1;
}

// Read only the confirmed draft's visible fields. The outgoing envelope also
// contains blind recipients, so it must never be a source of suggestions.
[[nodiscard]] EmailRecipients::Mailboxes visibleRecipients(sqlite3 *db, QStringView draftId) {
  Statement fields;
  if (!fields.prepare(db, "SELECT recipients_to,recipients_cc FROM drafts WHERE draft_id=? "
                          "AND (SELECT enabled FROM recipient_settings WHERE singleton=1)=1") ||
      !bindText(fields.get(), 1, draftId) || sqlite3_step(fields.get()) != SQLITE_ROW)
    return {};
  EmailRecipients::Mailboxes result;
  for (const int column : {0, 1}) {
    const auto text = readTextColumn(fields.get(), column);
    if (text.trimmed().isEmpty())
      continue;
    if (text.size() > 4096 || !EmailRecipients::visitMailboxes(text, [&](const auto &item) {
          if (item.key.isEmpty())
            return false;
          if (result.size() < EmailRecipients::maximumRecipientHistory)
            result.append(item);
          return true;
        }))
      return {};
  }
  return result;
}

// Run after delivery commits. A full disk or failed cache update must never
// leave a successfully filed message in the Outbox.
void rememberRecipients(sqlite3 *db, const ProfileScope &scope,
                        const EmailRecipients::Mailboxes &recipients) {
  if (recipients.isEmpty() || !begin(db))
    return;
  Statement insert;
  const auto cache = [&] {
    if (!insert.prepare(db,
            "INSERT OR REPLACE INTO recipient_history(binding_receipt,binding_generation,"
            "recipient_key,mailbox) SELECT ?,?,?,? FROM recipient_settings WHERE singleton=1 AND enabled=1") ||
        !bindText(insert.get(), 1, scope.bindingReceipt) ||
        !bindUnsigned(insert.get(), 2, scope.generation))
      return false;
    // Replacing assigns a fresh position. Reverse insertion preserves To/Cc
    // order within each message when reading the newest addresses first.
    for (auto it = recipients.crbegin(); it != recipients.crend(); ++it) {
      const auto &text = it->text.size() <= EmailRecipients::maximumRecipientText
                             ? it->text : it->address;
      if (!bindText(insert.get(), 3, it->key) || !bindText(insert.get(), 4, text) ||
          sqlite3_step(insert.get()) != SQLITE_DONE || sqlite3_reset(insert.get()) != SQLITE_OK)
        return false;
    }
    Statement prune;
    return prune.prepare(db, "DELETE FROM recipient_history WHERE position IN "
                             "(SELECT position FROM recipient_history ORDER BY position DESC LIMIT -1 OFFSET ?)") &&
           bindUnsigned(prune.get(), 1, EmailRecipients::maximumRecipientHistory) &&
           sqlite3_step(prune.get()) == SQLITE_DONE;
  };
  if (!cache() || !commit(db))
    rollback(db);
}

[[nodiscard]] bool releaseAttempt(sqlite3 *db, QStringView outboxId, bool providerSubmission) {
  return (!providerSubmission || updateOne(db, "DELETE FROM provider_submissions WHERE outbox_id=?", outboxId)) &&
         updateOne(db, "UPDATE outbox_preparations SET attempt_id='' WHERE outbox_id=?", outboxId);
}

[[nodiscard]] bool sealAttempt(sqlite3 *db, QStringView outboxId) {
  return updateOne(db, "UPDATE provider_submissions SET uncertain=1 WHERE outbox_id=?", outboxId);
}

} // namespace

OutboxResult EmailStorage::reviewOutbox(const ProfileScope &scope, QStringView outboxId) {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok())
    return {opened};
  if (!supportsSubmission(adapter))
    return {{StorageError::Conflict, QStringLiteral("submission-unavailable")}};
  if (!begin(database.get()))
    return {{StorageError::StorageFailure, QStringLiteral("submission-review-failed")}};
  OutboundMessage message;
  return checkedSubmission(database.get(), scope, adapter, outboxId, message);
}

ScheduledSendResult EmailStorage::nextScheduledSend(const ProfileScope &scope) const {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database, nullptr, true);
  if (!opened.ok())
    return {opened};
  if (!impl_->scheduledGrant(scope))
    return {};

  // The timer needs just one deadline. Do not read message bodies, files
  // or private envelope fields when checking for pending work.
  const ScheduledSendResult failed{{StorageError::StorageFailure,
                                    QStringLiteral("schedule-read-failed")}};
  Statement row;
  if (!row.prepare(database.get(), R"SQL(
SELECT s.outbox_id,s.schedule_id,s.scheduled_utc_ms
FROM outbox_schedules s JOIN outbox o USING(outbox_id) JOIN outbox_reviews r USING(outbox_id)
WHERE s.held=0 AND o.binding_receipt=? AND r.binding_generation=? AND o.state='queued'
ORDER BY s.scheduled_utc_ms,s.outbox_id LIMIT 1
)SQL") || !bindText(row.get(), 1, scope.bindingReceipt) ||
      !bindUnsigned(row.get(), 2, scope.generation))
    return failed;
  const int step = sqlite3_step(row.get());
  if (step == SQLITE_DONE)
    return {};
  if (step != SQLITE_ROW)
    return failed;
  ScheduledSend next{readTextColumn(row.get(), 0), readTextColumn(row.get(), 1),
                     sqlite3_column_int64(row.get(), 2)};
  if (!validUuid(next.outboxId) || !validUuid(next.scheduleId) ||
      !validScheduleTime(next.scheduledUtcMs))
    return failed;
  return {{}, next};
}

StorageResult EmailStorage::scheduleOutbox(const ProfileScope &scope, QStringView outboxId,
                                           QStringView expectedScheduleId, qint64 scheduledUtcMs,
                                           const QString &timeZone) {
  QMutexLocker lock(&impl_->mutex);
  if (!validUuid(outboxId) || (!expectedScheduleId.isEmpty() && !validUuid(expectedScheduleId)) ||
      !validScheduleTime(scheduledUtcMs) || !validScheduleZone(timeZone))
    return {StorageError::InvalidValue, QStringLiteral("invalid-schedule")};
  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok())
    return opened;
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("schedule-save-failed")};
  if (!begin(impl_->catalog.get()))
    return failed;
  const auto release = qScopeGuard([&] { rollback(impl_->catalog.get()); });
  if (!supportsSubmission(adapter) || !impl_->scheduledGrant(scope))
    return {StorageError::Conflict, QStringLiteral("scheduled-send-not-granted")};
  auto *db = database.get();
  if (!begin(db))
    return failed;
  OutboundMessage message;
  const auto checked = checkedSubmission(db, scope, adapter, outboxId, message);
  if (!checked.ok())
    return {checked.error, checked.detail};
  if (checked.entry.scheduleId != expectedScheduleId)
    return {StorageError::Conflict, QStringLiteral("schedule-changed")};
  if (scheduledUtcMs <= scheduleNowMs())
    return {StorageError::InvalidValue, QStringLiteral("schedule-in-past")};

  // Rotate the ID on every change. A worker already waiting for credentials
  // cannot use an earlier approval after cancellation or rescheduling.
  const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
  Statement write;
  if (!write.prepare(db, R"SQL(
INSERT INTO outbox_schedules(outbox_id,schedule_id,scheduled_utc_ms,time_zone,identity_id,digest)
SELECT outbox_id,?,?,?,?,digest FROM outbox_preparations WHERE outbox_id=? AND attempt_id=''
ON CONFLICT(outbox_id) DO UPDATE SET schedule_id=excluded.schedule_id,
  scheduled_utc_ms=excluded.scheduled_utc_ms,time_zone=excluded.time_zone,
  identity_id=excluded.identity_id,digest=excluded.digest,held=0
)SQL") || !bindText(write.get(), 1, id) ||
      sqlite3_bind_int64(write.get(), 2, scheduledUtcMs) != SQLITE_OK ||
      !bindText(write.get(), 3, timeZone) ||
      !bindText(write.get(), 4, checked.entry.draft.identityId) ||
      !bindText(write.get(), 5, outboxId) || sqlite3_step(write.get()) != SQLITE_DONE ||
      sqlite3_changes(db) != 1 || impl_->injectFailure(u"schedule-before-commit") || !commit(db))
    return failed;
  return {};
}

StorageResult EmailStorage::holdScheduledSend(const ProfileScope &scope, QStringView outboxId,
                                              QStringView scheduleId) {
  QMutexLocker lock(&impl_->mutex);
  if (!validUuid(outboxId) || !validUuid(scheduleId))
    return {StorageError::InvalidValue, QStringLiteral("invalid-schedule")};
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return opened;
  Statement hold;
  if (!hold.prepare(database.get(),
                    "UPDATE outbox_schedules SET held=1 WHERE outbox_id=? AND schedule_id=?") ||
      !bindText(hold.get(), 1, outboxId) || !bindText(hold.get(), 2, scheduleId) ||
      sqlite3_step(hold.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, QStringLiteral("schedule-hold-failed")};
  if (sqlite3_changes(database.get()) != 1)
    return {StorageError::Conflict, QStringLiteral("schedule-changed")};
  return {};
}

SubmissionResult EmailStorage::beginSubmission(const ProfileScope &scope,
                                                QStringView outboxId, bool providerSubmission,
                                                QStringView scheduleId) {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok())
    return {opened};
  if (providerSubmission && !supportsSubmission(adapter))
    return {{StorageError::Conflict, QStringLiteral("submission-unavailable")}};
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("submission-start-failed")};
  const bool scheduled = !scheduleId.isEmpty();
  if (scheduled && !begin(impl_->catalog.get()))
    return {failed};
  const auto release = qScopeGuard([&] {
    if (scheduled)
      rollback(impl_->catalog.get());
  });
  if (scheduled && (!providerSubmission || !impl_->scheduledGrant(scope)))
    return {{StorageError::Conflict, QStringLiteral("scheduled-send-not-granted")}};
  if (!begin(db))
    return {failed};
  OutboundMessage message;
  const auto checked = checkedSubmission(db, scope, adapter, outboxId, message);
  if (!checked.ok())
    return {{checked.error, checked.detail}};

  if (checked.entry.scheduleId != scheduleId)
    return {{StorageError::Conflict, QStringLiteral("schedule-changed")}};
  if (scheduled) {
    const auto due = checked.entry.scheduledUtcMs;
    const auto now = scheduleNowMs();
    if (checked.entry.scheduleHeld || now < due || now >= due + 60000 ||
        !validScheduleZone(checked.entry.timeZone))
      return {{StorageError::Conflict, QStringLiteral("schedule-not-due")}};

    // Consume authorization in the very same transaction as the attempt.
    // The prior approval covers only this prepared copy and sender.
    Statement consume;
    if (!consume.prepare(db, "DELETE FROM outbox_schedules WHERE outbox_id=?1 AND schedule_id=?2 "
                             "AND held=0 AND identity_id=?3 AND digest="
                             "(SELECT digest FROM outbox_preparations WHERE outbox_id=?1)") ||
        !bindText(consume.get(), 1, outboxId) || !bindText(consume.get(), 2, scheduleId) ||
        !bindText(consume.get(), 3, checked.entry.draft.identityId) ||
        sqlite3_step(consume.get()) != SQLITE_DONE)
      return {failed};
    if (sqlite3_changes(db) != 1)
      return {{StorageError::Conflict, QStringLiteral("schedule-changed")}};
  }

  // Record an unknown outcome before releasing the message. After a
  // crash there may be no way to tell whether the server accepted it.
  const auto attempt = QUuid::createUuid().toString(QUuid::WithoutBraces);
  Statement claim;
  Statement record;
  if (!claim.prepare(db, "UPDATE outbox_preparations SET attempt_id=? "
                         "WHERE outbox_id=? AND attempt_id=''") ||
      !bindText(claim.get(), 1, attempt) || !bindText(claim.get(), 2, outboxId) ||
      sqlite3_step(claim.get()) != SQLITE_DONE || sqlite3_changes(db) != 1 ||
      (providerSubmission &&
       (!record.prepare(db, "INSERT INTO provider_submissions(outbox_id,adapter,message_id) VALUES(?,?,?)") ||
        !bindText(record.get(), 1, outboxId) || !bindText(record.get(), 2, adapter) ||
        !bindText(record.get(), 3, message.messageId) || sqlite3_step(record.get()) != SQLITE_DONE)) ||
      !updateOutboxStatus(db, outboxId, u"unknown", u"") ||
      impl_->injectFailure(u"submission-start-before-commit") || !commit(db))
    return {failed};
  return {{}, attempt, std::move(message), checked.entry.draft.identityId};
}

StorageResult EmailStorage::checkpointSubmission(const ProfileScope &scope, QStringView outboxId,
                                               QStringView attemptId, QStringView emailId) {
  QMutexLocker lock(&impl_->mutex);
  if (!validSingleLine(emailId, 1024))
    return {StorageError::InvalidValue, QStringLiteral("invalid-email-id")};
  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok())
    return opened;
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("submission-checkpoint-failed")};
  if (!begin(db))
    return failed;
  const auto attempt = currentAttempt(db, scope, outboxId, adapter);
  if (!attempt || !attempt->providerSubmission() || attempt->id != attemptId ||
      attempt->checkpointed || (adapter == u"gmail-api") != emailId.isEmpty() ||
      (EmailIdentity::usesSmtp(adapter) && emailId != attempt->messageId))
    return {StorageError::Conflict, QStringLiteral("submission-not-current")};
  Statement checkpoint;
  if (!checkpoint.prepare(db, "UPDATE provider_submissions SET email_id=?,checkpointed=1 WHERE outbox_id=?") ||
      !bindText(checkpoint.get(), 1, emailId) || !bindText(checkpoint.get(), 2, outboxId) ||
      sqlite3_step(checkpoint.get()) != SQLITE_DONE || sqlite3_changes(db) != 1 ||
      impl_->injectFailure(u"submission-checkpoint-before-commit") || !commit(db))
    return failed;
  return {};
}

SubmissionResult EmailStorage::recoverSubmission(const ProfileScope &scope, QStringView outboxId) {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok())
    return {opened};
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("submission-recovery-failed")};
  if (!begin(db))
    return {failed};
  const auto attempt = currentAttempt(db, scope, outboxId, adapter);
  if (!attempt || !attempt->providerSubmission())
    return {{StorageError::Conflict, QStringLiteral("submission-not-current")}};
  // Before the checkpoint, releasing the attempt also invalidates any late
  // checkpoint callback. After it, only provider evidence can resolve a send.
  if (!attempt->checkpointed) {
    if (!releaseAttempt(db, outboxId, true) ||
        !updateOutboxStatus(db, outboxId, u"retryable", u"submission-temporary") || !commit(db))
      return {failed};
    return {};
  }
  OutboundMessage message{.sender = attempt->sender, .messageId = attempt->messageId};
  if (attempt->accepted && EmailIdentity::usesSmtp(adapter)) {
    // Sent filing needs the exact reviewed MIME, even if the live sender
    // directory has since changed. Never release a copy for an uncertain send.
    const auto draft = loadDraft(db, attempt->draftId, true);
    if (!draft.ok())
      return {failed};
    auto copy = preparedCopy(db, outboxId, draft.draft, attempt->id);
    if (!copy || copy->messageId != attempt->messageId || copy->sender != attempt->sender)
      return {failed};
    // The SMTP envelope, including Bcc, never belongs to IMAP.
    message.mime = std::move(copy->mime);
  }
  if ((!attempt->accepted && !sealAttempt(db, outboxId)) || !commit(db))
    return {failed};
  return {{}, attempt->id, std::move(message), {}, attempt->emailId, attempt->accepted,
          attempt->deliveryFailed, true, attempt->appendClaimed};
}

StorageResult EmailStorage::finishSubmission(
    const ProfileScope &scope, QStringView outboxId, QStringView attemptId,
    SubmissionOutcome outcome, bool deliveryFailed, QStringView emailId) {
  return recordSubmission(scope, outboxId, attemptId, outcome, deliveryFailed, emailId, {});
}

StorageResult EmailStorage::recordSubmission(
    const ProfileScope &scope, QStringView outboxId, QStringView attemptId,
    SubmissionOutcome outcome, bool deliveryFailed, QStringView emailId,
    QStringView sendingAdapter) {
  QMutexLocker lock(&impl_->mutex);
  if (!validUuid(outboxId) || !validUuid(attemptId) || !validSingleLine(emailId, 1024) ||
      ((deliveryFailed || !emailId.isEmpty()) && outcome != SubmissionOutcome::Accepted))
    return {StorageError::InvalidValue, QStringLiteral("invalid-submission")};
  QStringView state = u"unknown";
  QStringView issue = u"";
  switch (outcome) {
  case SubmissionOutcome::Accepted:
    state = u"accepted";
    if (deliveryFailed)
      issue = u"delivery-failed";
    break;
  case SubmissionOutcome::TemporaryFailure:
    state = u"retryable";
    issue = u"submission-temporary";
    break;
  case SubmissionOutcome::Rejected:
    state = u"user-action";
    issue = u"submission-rejected";
    break;
  case SubmissionOutcome::Unknown:
    break;
  }

  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok()) {
    // Revocation stops new work immediately. This last write belongs to
    // the old attempt, whose receipt and generation currentAttempt checks
    // against the entry itself rather than against the new sign-in.
    if (sendingAdapter.isEmpty() || opened.error != StorageError::Conflict ||
        opened.detail == u"engine-quiesced")
      return opened;
    QString error;
    if (impl_->openProfile(scope.profileId, database, false, error) != ProfileStorageHealth::Ready)
      return opened;
    adapter = sendingAdapter.toString();
  }
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("submission-finish-failed")};
  if (!begin(db))
    return failed;
  const auto attempt = currentAttempt(db, scope, outboxId, adapter);
  if (!attempt || attempt->id != attemptId || (attempt->accepted && !deliveryFailed) ||
      (!sendingAdapter.isEmpty() &&
       (!attempt->providerSubmission() || attempt->accepted || attempt->uncertain)) ||
      (!attempt->providerSubmission() && (deliveryFailed || !emailId.isEmpty())) ||
      (attempt->uncertain && outcome != SubmissionOutcome::Accepted))
    return {StorageError::Conflict, QStringLiteral("submission-not-current")};
  if (attempt->providerSubmission() && outcome == SubmissionOutcome::Accepted) {
    if (!attempt->checkpointed || (emailId.isEmpty() && attempt->emailId.isEmpty()) ||
        (!emailId.isEmpty() && !attempt->emailId.isEmpty() && attempt->emailId != emailId))
      return {StorageError::Conflict, QStringLiteral("submission-not-current")};
    // An uncertain SMTP send can only be resolved by finding a Sent
    // copy. Keep recovery lookup-only if final cleanup is interrupted.
    if (attempt->uncertain && EmailIdentity::usesSmtp(adapter) &&
        !updateOne(db, "UPDATE provider_submissions SET append_claimed=1 WHERE outbox_id=?", outboxId))
      return failed;
    if (attempt->emailId.isEmpty()) {
      // Gmail returns its provider ID after sending. Commit it with the
      // acceptance so an interrupted Sent sync can fetch the exact copy.
      Statement record;
      if (!record.prepare(db, "UPDATE provider_submissions SET email_id=? WHERE outbox_id=?") ||
          !bindText(record.get(), 1, emailId) || !bindText(record.get(), 2, outboxId) ||
          sqlite3_step(record.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return failed;
    }
  } else if (attempt->providerSubmission() && outcome == SubmissionOutcome::Unknown) {
    if (attempt->checkpointed && !sealAttempt(db, outboxId))
      return failed;
  } else if (!releaseAttempt(db, outboxId, attempt->providerSubmission())) {
    return failed;
  }
  if (!updateOutboxStatus(db, outboxId, state, issue) ||
      impl_->injectFailure(u"submission-finish-before-commit") || !commit(db))
    return failed;
  return {};
}

StorageResult EmailStorage::claimSentAppend(
    const ProfileScope &scope, QStringView outboxId, QStringView attemptId,
    std::function<void()> *releaseIncomplete) {
  const auto result = changeAppendClaim(scope, outboxId, attemptId, true);
  // Only issue a release callback to the winner of this durable claim.
  // A previous launch or a resolved unknown submission cannot get one.
  if (result.ok() && releaseIncomplete)
    *releaseIncomplete = [this, scope, id = outboxId.toString(), attempt = attemptId.toString()] {
      // A failed commit conservatively leaves the copy search-only.
      (void)changeAppendClaim(scope, id, attempt, false);
    };
  return result;
}

StorageResult EmailStorage::changeAppendClaim(
    const ProfileScope &scope, QStringView outboxId, QStringView attemptId, bool claim) {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok())
    return opened;
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("sent-append-claim-failed")};
  if (!begin(db))
    return failed;
  const auto attempt = currentAttempt(db, scope, outboxId, adapter);
  // Proton Mail Bridge owns Sent filing for its account.
  if (adapter != u"imap-smtp" || !attempt || !attempt->providerSubmission() ||
      attempt->id != attemptId || !attempt->accepted || attempt->deliveryFailed ||
      attempt->appendClaimed == claim)
    return {StorageError::Conflict, QStringLiteral("submission-not-current")};
  // Commit before writing APPEND. A crash may leave the copy missing, but
  // retrying a command that succeeded without a reply would duplicate it.
  const auto *sql = claim
      ? "UPDATE provider_submissions SET append_claimed=1 WHERE outbox_id=? AND append_claimed=0"
      : "UPDATE provider_submissions SET append_claimed=0 WHERE outbox_id=? AND append_claimed=1";
  if (!updateOne(db, sql, outboxId) ||
      impl_->injectFailure(u"sent-append-before-commit") || !commit(db))
    return failed;
  return {};
}

StorageResult EmailStorage::completeSubmission(const ProfileScope &scope, QStringView outboxId,
                                             QStringView attemptId) {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  const auto opened = impl_->openBoundProfile(scope, database, &adapter);
  if (!opened.ok())
    return opened;
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("submission-complete-failed")};
  if (!begin(db))
    return failed;
  const auto attempt = currentAttempt(db, scope, outboxId, adapter);
  if (!attempt || !attempt->providerSubmission() || attempt->id != attemptId ||
      !attempt->accepted || attempt->deliveryFailed)
    return {StorageError::Conflict, QStringLiteral("submission-not-current")};
  const auto recipients = visibleRecipients(db, attempt->draftId);
  // A synced Sent copy replaces the queue and all local draft revisions.
  // Keep the opaque draft ID to reject a replay of the first autosave.
  Statement history;
  if (!updateOne(db, "INSERT INTO sent_drafts(draft_id) VALUES(?)", attempt->draftId) ||
      !updateOne(db, "DELETE FROM outbox WHERE outbox_id=?", outboxId) ||
      !updateOne(db, "DELETE FROM drafts WHERE draft_id=?", attempt->draftId) ||
      !history.prepare(db, "DELETE FROM draft_revisions WHERE draft_id=?") ||
      !bindText(history.get(), 1, attempt->draftId) || sqlite3_step(history.get()) != SQLITE_DONE ||
      impl_->injectFailure(u"submission-complete-before-commit") || !commit(db))
    return failed;
  rememberRecipients(db, scope, recipients);
  return {};
}

DraftResult EmailStorage::cancelOutbox(const ProfileScope &scope, QStringView outboxId,
                                       QStringView scheduleId) {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  const auto opened = impl_->openBoundProfile(scope, database);
  if (!opened.ok())
    return {opened};
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("outbox-cancel-failed")};
  if (!begin(db))
    return {failed};
  const auto result = localOutboxEntry(db, scope, outboxId);
  if (!result.ok())
    return {{result.error, result.detail}};
  if (result.entry.scheduleId != scheduleId)
    return {{StorageError::Conflict, QStringLiteral("schedule-changed")}};
  const auto &draft = result.entry.draft;
  if (draft.revision >= static_cast<quint64>(std::numeric_limits<sqlite3_int64>::max()))
    return {{StorageError::GenerationExhausted, QStringLiteral("draft-revision-exhausted")}};
  const auto next = draft.revision + 1;
  Statement remove;
  Statement restore;
  if (!remove.prepare(db, "DELETE FROM outbox WHERE outbox_id=?") ||
      !bindText(remove.get(), 1, outboxId) || sqlite3_step(remove.get()) != SQLITE_DONE ||
      sqlite3_changes(db) != 1 ||
      !restore.prepare(db, "UPDATE drafts SET revision=?,updated_utc_ms=?,interrupted=0 "
                           "WHERE draft_id=? AND revision=?") ||
      !bindUnsigned(restore.get(), 1, next) || !bindUnsigned(restore.get(), 2, nowMilliseconds()) ||
      !bindText(restore.get(), 3, draft.draftId) || !bindUnsigned(restore.get(), 4, draft.revision) ||
      sqlite3_step(restore.get()) != SQLITE_DONE || sqlite3_changes(db) != 1 ||
      !recordRevision(db, draft.draftId, next) || impl_->injectFailure(u"outbox-cancel-before-commit") ||
      !commit(db))
    return {failed};
  return {{}, next};
}

StorageResult EmailStorage::queueOutbox(QStringView profileId,
                                        QStringView outboxId,
                                        QStringView draftId,
                                        QStringView bindingReceipt) {
  QMutexLocker lock(&impl_->mutex);
  const auto mutableState = impl_->ensureMutable();
  if (!mutableState.ok())
    return mutableState;
  if (!validUuid(profileId) || !validUuid(outboxId) || !validUuid(draftId) ||
      !validUuid(bindingReceipt))
    return {StorageError::InvalidValue, QStringLiteral("invalid-outbox")};
  const auto active = impl_->ensureProfileActive(profileId, bindingReceipt);
  if (!active.ok())
    return active;
  Database database;
  QString error;
  if (impl_->openProfile(profileId, database, false, error) !=
      ProfileStorageHealth::Ready)
    return {StorageError::ProfileUnavailable, error};
  return insertOutbox(database.get(), outboxId, draftId, bindingReceipt, nowMilliseconds());
}

StorageResult EmailStorage::setOutboxState(QStringView profileId,
                                           QStringView outboxId,
                                           QStringView state) {
  QMutexLocker lock(&impl_->mutex);
  const auto mutableState = impl_->ensureMutable();
  if (!mutableState.ok())
    return mutableState;
  if (!validUuid(profileId) || !validUuid(outboxId) || !validOutboxState(state))
    return {StorageError::InvalidValue, QStringLiteral("invalid-outbox-state")};
  const auto active = impl_->ensureProfileActive(profileId);
  if (!active.ok())
    return active;
  Database database;
  QString error;
  if (impl_->openProfile(profileId, database, false, error) !=
      ProfileStorageHealth::Ready)
    return {StorageError::ProfileUnavailable, error};
  Statement update;
  if (!update.prepare(database.get(),
                      "UPDATE outbox SET state=?,updated_utc_ms=? WHERE outbox_id=? "
                      "AND NOT EXISTS (SELECT 1 FROM outbox_preparations p "
                      "WHERE p.outbox_id=outbox.outbox_id)") ||
      !bindText(update.get(), 1, state) ||
      sqlite3_bind_int64(update.get(), 2, nowMilliseconds()) != SQLITE_OK ||
      !bindText(update.get(), 3, outboxId) ||
      sqlite3_step(update.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, sqliteDetail(database.get())};
  if (sqlite3_changes(database.get()) != 1)
    return {StorageError::NotFound, QStringLiteral("outbox-not-found")};
  return {};
}

StorageResult EmailStorage::addPendingMutation(QStringView profileId,
                                               QStringView mutationId,
                                               QStringView kind) {
  QMutexLocker lock(&impl_->mutex);
  const auto mutableState = impl_->ensureMutable();
  if (!mutableState.ok())
    return mutableState;
  if (!validUuid(profileId) || !validUuid(mutationId) ||
      !validMutationKind(kind))
    return {StorageError::InvalidValue, QStringLiteral("invalid-mutation")};
  const auto active = impl_->ensureProfileActive(profileId);
  if (!active.ok())
    return active;
  Database database;
  QString error;
  if (impl_->openProfile(profileId, database, false, error) !=
      ProfileStorageHealth::Ready)
    return {StorageError::ProfileUnavailable, error};
  Statement insert;
  const auto now = nowMilliseconds();
  if (!insert.prepare(
          database.get(),
          "INSERT INTO offline_mutations(mutation_id,kind,state,created_utc_ms,updated_utc_ms) "
          "VALUES(?,?,'pending',?,?)") ||
      !bindText(insert.get(), 1, mutationId) ||
      !bindText(insert.get(), 2, kind) ||
      sqlite3_bind_int64(insert.get(), 3, now) != SQLITE_OK ||
      sqlite3_bind_int64(insert.get(), 4, now) != SQLITE_OK ||
      sqlite3_step(insert.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, sqliteDetail(database.get())};
  return {};
}

namespace {

StorageResult writeImapInventory(
    Database &database, const QString &providerId, quint64 bindingGeneration,
    const QVector<ImapFolderInventoryEntry> &folders,
    const ImapEnvelopeBatch *batch, bool &selectedReset,
    const EmailStorage::CancellationCheck &cancelled) {
  if (folders.size() > maximumImapFolders)
    return {StorageError::InvalidValue, QStringLiteral("invalid-imap-folder-inventory")};
  QSet<QString> folderIds;
  QSet<QString> serverIdentities;
  for (const auto &folder : folders) {
    if (providerId == u"fastmail" &&
        fastmailNotesPath(folder.displayPath.isEmpty() ? folder.serverIdentity : folder.displayPath,
                          folder.delimiter))
      return {StorageError::InvalidValue, QStringLiteral("protected-notes-folder")};
    if (!validImapFolder(folder) || folderIds.contains(folder.folderId) ||
        serverIdentities.contains(folder.serverIdentity))
      return {StorageError::InvalidValue, QStringLiteral("invalid-imap-folder-inventory")};
    if (batch && batch->folderId == folder.folderId &&
        (!folder.selectable ||
         (folder.uidValidity && folder.uidValidity != batch->uidValidity) ||
         (folder.totalMessages && *folder.totalMessages < quint64(batch->messages.size()))))
      return {StorageError::InvalidValue, QStringLiteral("inconsistent-imap-folder")};
    folderIds.insert(folder.folderId);
    serverIdentities.insert(folder.serverIdentity);
  }
  if (batch && !folderIds.contains(batch->folderId))
    return {StorageError::NotFound, QStringLiteral("imap-folder-not-found")};

  // Older profiles lack the folder foreign key. Always remove messages
  // first. Keywords are owned by the message on every schema.
  Statement clearStaleMessages;
  Statement clearStaleFolders;
  Statement clearStaleArrivals;
  if (!clearStaleArrivals.prepare(
          database.get(), "DELETE FROM recent_arrivals WHERE binding_generation<>?") ||
      !bindUnsigned(clearStaleArrivals.get(), 1, bindingGeneration) ||
      sqlite3_step(clearStaleArrivals.get()) != SQLITE_DONE ||
      !clearStaleMessages.prepare(
          database.get(),
          "DELETE FROM messages WHERE binding_generation<>?") ||
      !bindUnsigned(clearStaleMessages.get(), 1, bindingGeneration) ||
      sqlite3_step(clearStaleMessages.get()) != SQLITE_DONE ||
      !clearStaleFolders.prepare(
          database.get(),
          "DELETE FROM folders WHERE binding_generation<>?") ||
      !bindUnsigned(clearStaleFolders.get(), 1, bindingGeneration) ||
      sqlite3_step(clearStaleFolders.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, sqliteDetail(database.get())};

  QVector<QString> removedFolders;
  Statement currentFolders;
  if (!currentFolders.prepare(
          database.get(),
          "SELECT folder_id FROM folders WHERE binding_generation=?") ||
      !bindUnsigned(currentFolders.get(), 1, bindingGeneration))
    return {StorageError::StorageFailure, sqliteDetail(database.get())};
  int step = SQLITE_ROW;
  while ((step = sqlite3_step(currentFolders.get())) == SQLITE_ROW) {
    const auto folderId = readTextColumn(currentFolders.get(), 0);
    if (!folderIds.contains(folderId))
      removedFolders.push_back(folderId);
  }
  if (step != SQLITE_DONE)
    return {StorageError::StorageFailure, sqliteDetail(database.get())};
  for (const auto &folderId : removedFolders) {
    Statement removeMessages;
    Statement removeFolder;
    if (!removeMessages.prepare(
            database.get(),
            "DELETE FROM messages WHERE folder_id=? AND binding_generation=?") ||
        !bindText(removeMessages.get(), 1, folderId) ||
        !bindUnsigned(removeMessages.get(), 2, bindingGeneration) ||
        sqlite3_step(removeMessages.get()) != SQLITE_DONE ||
        !removeFolder.prepare(
            database.get(),
            "DELETE FROM folders WHERE folder_id=? AND "
            "binding_generation=?") ||
        !bindText(removeFolder.get(), 1, folderId) ||
        !bindUnsigned(removeFolder.get(), 2, bindingGeneration) ||
        sqlite3_step(removeFolder.get()) != SQLITE_DONE)
      return {StorageError::StorageFailure, sqliteDetail(database.get())};
  }

  const auto updated = nowMilliseconds();
  for (const auto &folder : folders) {
    if (cancelled && cancelled())
      return {StorageError::Conflict, QStringLiteral("imap-sync-cancelled")};
    quint64 existingUidValidity = 0;
    Statement existing;
    if (!existing.prepare(
            database.get(),
            "SELECT uid_validity,server_name FROM folders WHERE folder_id=? AND "
            "binding_generation=?") ||
        !bindText(existing.get(), 1, folder.folderId) ||
        !bindUnsigned(existing.get(), 2, bindingGeneration))
      return {StorageError::StorageFailure, sqliteDetail(database.get())};
    const auto existingStep = sqlite3_step(existing.get());
    if (existingStep == SQLITE_ROW) {
      if (readTextColumn(existing.get(), 1) != folder.serverIdentity)
        return {StorageError::Conflict, QStringLiteral("imap-folder-identity-mismatch")};
      existingUidValidity = readUnsignedColumn(existing.get(), 0);
    } else if (existingStep != SQLITE_DONE)
      return {StorageError::StorageFailure, sqliteDetail(database.get())};
    const bool changed = existingUidValidity && folder.uidValidity &&
                         existingUidValidity != folder.uidValidity;
    if (batch && batch->folderId == folder.folderId)
      selectedReset = changed;
    // A LIST/STATUS count may lag behind SELECT. It is not proof of
    // disappearance, and cannot discard an unselected folder's cursor.
    const bool confirmedEmpty = batch && batch->folderId == folder.folderId &&
                                folder.totalMessages == 0 &&
                                (!batch->firstUid || batch->uidNext);
    if (changed || confirmedEmpty || !folder.selectable) {
      Statement removeMessages;
      if (!removeMessages.prepare(
              database.get(),
              "DELETE FROM messages WHERE folder_id=? AND binding_generation=?") ||
          !bindText(removeMessages.get(), 1, folder.folderId) ||
          !bindUnsigned(removeMessages.get(), 2, bindingGeneration) ||
          sqlite3_step(removeMessages.get()) != SQLITE_DONE)
        return {StorageError::StorageFailure, sqliteDetail(database.get())};
    }
    Statement upsert;
    if (!upsert.prepare(
            database.get(),
            "INSERT INTO folders(folder_id,provider_id,server_name,local_alias,"
            "special_use,binding_generation,delimiter,attributes,selectable,"
            "subscribed,uid_validity,uid_next,highest_mod_sequence,message_count,"
            "unread_count,sync_cursor,updated_utc_ms,display_path) "
            "VALUES(?,?,?,'',?,?,?,?,?,?,?,?,?,?,?,'',?,?) "
            "ON CONFLICT(folder_id) DO UPDATE SET "
            "provider_id=excluded.provider_id,server_name=excluded.server_name,"
            "special_use=excluded.special_use,"
            "binding_generation=excluded.binding_generation,"
            "delimiter=excluded.delimiter,attributes=excluded.attributes,"
            "selectable=excluded.selectable,subscribed=excluded.subscribed,"
            "uid_validity=CASE WHEN excluded.uid_validity=0 THEN "
            "folders.uid_validity ELSE excluded.uid_validity END,"
            "uid_next=CASE WHEN excluded.uid_validity=0 THEN folders.uid_next "
            "WHEN folders.uid_validity<>0 AND folders.uid_validity<>"
            "excluded.uid_validity THEN excluded.uid_next WHEN "
            "excluded.uid_next=0 OR excluded.uid_next<folders.uid_next THEN "
            "folders.uid_next ELSE excluded.uid_next END,"
            "highest_mod_sequence=CASE WHEN excluded.uid_validity=0 THEN "
            "folders.highest_mod_sequence WHEN folders.uid_validity<>0 AND "
            "folders.uid_validity<>excluded.uid_validity THEN "
            "excluded.highest_mod_sequence WHEN excluded.highest_mod_sequence="
            "0 OR excluded.highest_mod_sequence<folders.highest_mod_sequence "
            "THEN folders.highest_mod_sequence ELSE "
            "excluded.highest_mod_sequence END,"
            "message_count=excluded.message_count,"
            "unread_count=excluded.unread_count,"
            "display_path=excluded.display_path,"
            "arrival_mark=CASE WHEN ?17 OR folders.special_use<>excluded.special_use "
            "THEN -1 ELSE folders.arrival_mark END,"
            "included_in_inbox=CASE WHEN ?17 OR excluded.special_use<>'none' "
            "THEN 0 ELSE folders.included_in_inbox END,"
            "sync_cursor=CASE WHEN ?18 THEN '' ELSE folders.sync_cursor END,"
            "oldest_uid=CASE WHEN ?18 THEN 0 ELSE folders.oldest_uid END,"
            "updated_utc_ms=excluded.updated_utc_ms") ||
        !bindText(upsert.get(), 1, folder.folderId) ||
        !bindText(upsert.get(), 2, providerId) ||
        !bindText(upsert.get(), 3, folder.serverIdentity) ||
        !bindText(upsert.get(), 4, folder.specialUse) ||
        !bindUnsigned(upsert.get(), 5, bindingGeneration) ||
        !bindText(upsert.get(), 6, folder.delimiter) ||
        !bindText(upsert.get(), 7, encodeStringList(folder.attributes)) ||
        sqlite3_bind_int(upsert.get(), 8, folder.selectable ? 1 : 0) !=
            SQLITE_OK ||
        sqlite3_bind_int(upsert.get(), 9, folder.subscribed ? 1 : 0) !=
            SQLITE_OK ||
        !bindUnsigned(upsert.get(), 10, folder.uidValidity) ||
        !bindUnsigned(upsert.get(), 11, folder.uidNext) ||
        !bindUnsigned(upsert.get(), 12, folder.highestModSequence) ||
        !bindOptionalUnsigned(upsert.get(), 13, folder.totalMessages) ||
        !bindOptionalUnsigned(upsert.get(), 14, folder.unreadMessages) ||
        sqlite3_bind_int64(upsert.get(), 15, updated) != SQLITE_OK ||
        !bindText(upsert.get(), 16, folder.displayPath) ||
        sqlite3_bind_int(upsert.get(), 17, changed || !folder.selectable) != SQLITE_OK ||
        sqlite3_bind_int(upsert.get(), 18, changed || !folder.selectable || confirmedEmpty) != SQLITE_OK ||
        sqlite3_step(upsert.get()) != SQLITE_DONE)
      return {StorageError::StorageFailure, sqliteDetail(database.get())};
  }
  return {};
}

// Native identifiers survive label changes across folders. IMAP UIDs are
// folder-local, so use Message-ID for cross-folder matches when available.
// Keep the fingerprint only, even after the original cache row disappears.
[[nodiscard]] std::optional<bool> rememberArrival(
    sqlite3 *db, quint64 generation, const QString &nativeId, const QString &rfcMessageId,
    bool renew = false) {
  if (nativeId.isEmpty() && rfcMessageId.isEmpty())
    return true;
  const auto key = nativeId.isEmpty() ? "rfc:" + rfcMessageId.toUtf8()
                                      : "api:" + nativeId.toUtf8();
  const auto digest = QCryptographicHash::hash(key, QCryptographicHash::Sha256);
  Statement remember;
  // Reinsert a confirmed move at the recent end even if the original delivery
  // predates the current window. Do not skip unrelated, lower IMAP UIDs.
  const auto *sql = renew
      ? "INSERT OR REPLACE INTO recent_arrivals(digest,binding_generation) VALUES(?,?)"
      : "INSERT INTO recent_arrivals(digest,binding_generation) VALUES(?,?) ON CONFLICT(digest) DO NOTHING";
  if (!remember.prepare(db, sql) ||
      !bindData(remember.get(), 1, digest) ||
      !bindUnsigned(remember.get(), 2, generation) ||
      sqlite3_step(remember.get()) != SQLITE_DONE)
    return std::nullopt;
  return sqlite3_changes(db) == 1;
}

bool trimArrivals(sqlite3 *db) {
  return execute(db, "DELETE FROM recent_arrivals WHERE rowid IN "
                     "(SELECT rowid FROM recent_arrivals ORDER BY rowid DESC LIMIT -1 OFFSET 4096)");
}

// Confirmed classification follows a provider message across its labels.
// Preserve unrelated flags and keywords, even at the keyword limit.
bool setJunkState(sqlite3 *db, const QString &messageId, bool junk) {
  Statement update;
  if (!update.prepare(db, "UPDATE messages SET flags=(flags & ~?1) | ?2 WHERE message_id=?3") ||
      !bindUnsigned(update.get(), 1, imapMessageFlagJunk | imapMessageFlagNotJunk) ||
      !bindUnsigned(update.get(), 2, junk ? imapMessageFlagJunk : imapMessageFlagNotJunk) ||
      !bindText(update.get(), 3, messageId) ||
      sqlite3_step(update.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
    return false;
  Statement clear, add;
  return clear.prepare(db, "DELETE FROM message_keywords WHERE message_id=? "
                           "AND lower(keyword) IN ('$junk','$notjunk')") &&
         bindText(clear.get(), 1, messageId) && sqlite3_step(clear.get()) == SQLITE_DONE &&
         add.prepare(db, "INSERT INTO message_keywords(message_id,keyword) SELECT ?1,?2 WHERE "
                         "(SELECT count(*) FROM message_keywords WHERE message_id=?1)<?3") &&
         bindText(add.get(), 1, messageId) &&
         bindText(add.get(), 2, junk ? QStringLiteral("$Junk") : QStringLiteral("$NotJunk")) &&
         bindUnsigned(add.get(), 3, maximumImapKeywordsPerMessage) &&
         sqlite3_step(add.get()) == SQLITE_DONE;
}

// A sync can discover server-side classification in a different mailbox
// before a cached Inbox copy is refreshed. Match provider IDs only.
// A sender-supplied Message-ID cannot authorize changes to other mail.
bool suppressJunkCopies(sqlite3 *db, quint64 generation, const QStringList &nativeIds) {
  if (nativeIds.isEmpty())
    return true;
  QByteArray sql = "SELECT message_id FROM messages WHERE binding_generation=? "
                   "AND (flags & ?)=0 AND native_id IN (?";
  sql += QByteArray(",?").repeated(nativeIds.size() - 1);
  sql += ')';
  Statement rows;
  if (!rows.prepare(db, sql.constData()) || !bindUnsigned(rows.get(), 1, generation) ||
      !bindUnsigned(rows.get(), 2, imapMessageFlagJunk))
    return false;
  int index = 3;
  for (const auto &id : nativeIds)
    if (!bindText(rows.get(), index++, id))
      return false;
  QStringList copies;
  int step;
  while ((step = sqlite3_step(rows.get())) == SQLITE_ROW)
    copies.append(readTextColumn(rows.get(), 0));
  return step == SQLITE_DONE && std::ranges::all_of(copies, [&](const auto &id) {
    return setJunkState(db, id, true);
  });
}

ImapEnvelopeBatchResult writeImapEnvelopes(
    Database &database, const QString &providerId, quint64 bindingGeneration,
    const ImapEnvelopeBatch &batch, const bool inventoryReset,
    const EmailStorage::CancellationCheck &cancelled) {
  ImapEnvelopeBatchResult result;
  const bool completeRange = batch.firstUid != 0;
  if ((batch.exactLookup && (!completeRange || batch.endUid != batch.firstUid + 1 ||
                             batch.messages.size() != 1 ||
                             batch.apiPage != ImapEnvelopeBatch::ApiPage::None)) ||
      (!completeRange && batch.endUid) ||
      (completeRange &&
       (batch.endUid < batch.firstUid || !validSqliteUnsigned(batch.endUid) ||
        (batch.uidNext && batch.endUid > batch.uidNext))) ||
      !validUuid(batch.folderId) || batch.uidValidity == 0 ||
      !validSqliteUnsigned(batch.uidValidity) ||
      !validSqliteUnsigned(batch.uidNext) ||
      !validSqliteUnsigned(batch.highestModSequence) ||
      !validBoundedText(batch.cursor, maximumImapCursor, true) ||
      batch.messages.size() > maximumImapEnvelopesPerBatch) {
    result.error = StorageError::InvalidValue;
    result.detail = QStringLiteral("invalid-imap-envelope-batch");
    return result;
  }
  QVector<ImapMessageEnvelope> messages;
  messages.reserve(batch.messages.size());
  QHash<quint64, qsizetype> byUid;
  QSet<QString> messageIds;
  quint64 maximumUid = 0;
  quint64 maximumModSequence = 0;
  for (auto message : batch.messages) {
    if (!validImapEnvelope(message) ||
        (completeRange && (message.uid < batch.firstUid || message.uid >= batch.endUid))) {
      result.error = StorageError::InvalidValue;
      result.detail = QStringLiteral("invalid-imap-envelope-batch");
      return result;
    }
    std::sort(message.keywords.begin(), message.keywords.end());
    const auto found = byUid.constFind(message.uid);
    if (found != byUid.cend()) {
      if (!(messages.at(*found) == message)) {
        result.error = StorageError::InvalidValue;
        result.detail = QStringLiteral("conflicting-imap-uid");
        return result;
      }
      ++result.duplicateMessages;
      continue;
    }
    if (messageIds.contains(message.messageId)) {
      result.error = StorageError::InvalidValue;
      result.detail = QStringLiteral("conflicting-imap-message-id");
      return result;
    }
    byUid.insert(message.uid, messages.size());
    messageIds.insert(message.messageId);
    messages.push_back(message);
    maximumUid = std::max(maximumUid, message.uid);
    maximumModSequence = std::max(maximumModSequence, message.modSequence);
  }
  if ((batch.uidNext != 0 && batch.uidNext <= maximumUid) ||
      (batch.highestModSequence != 0 &&
       batch.highestModSequence < maximumModSequence)) {
    result.error = StorageError::InvalidValue;
    result.detail = QStringLiteral("invalid-imap-envelope-batch");
    return result;
  }
  const auto fail = [&](StorageError error, const QString &detail) {
    return ImapEnvelopeBatchResult{{error, detail}};
  };
  Statement folder;
  if (!folder.prepare(
          database.get(),
          "SELECT selectable,uid_validity,uid_next,highest_mod_sequence,"
          "sync_cursor,special_use,included_in_inbox,arrival_mark "
          "FROM folders WHERE folder_id=? AND "
          "binding_generation=?") ||
      !bindText(folder.get(), 1, batch.folderId) ||
      !bindUnsigned(folder.get(), 2, bindingGeneration))
    return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
  const auto folderStep = sqlite3_step(folder.get());
  if (folderStep == SQLITE_DONE)
    return fail(StorageError::NotFound, QStringLiteral("imap-folder-not-found"));
  if (folderStep != SQLITE_ROW)
    return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
  if (sqlite3_column_int(folder.get(), 0) == 0)
    return fail(StorageError::Conflict,
                QStringLiteral("imap-folder-not-selectable"));
  const auto storedUidValidity = readUnsignedColumn(folder.get(), 1);
  const auto storedUidNext = readUnsignedColumn(folder.get(), 2);
  const auto storedHighestModSequence = readUnsignedColumn(folder.get(), 3);
  const auto storedCursor = readTextColumn(folder.get(), 4);
  result.uidValidityReset =
      inventoryReset || (storedUidValidity != 0 && storedUidValidity != batch.uidValidity);
  const auto role = readTextColumn(folder.get(), 5);
  const bool inbox = role == u"inbox" ||
                     (role == u"none" && sqlite3_column_int(folder.get(), 6) == 1);
  qint64 previousMark = result.uidValidityReset ? -1 : sqlite3_column_int64(folder.get(), 7);
  const bool native = batch.apiPage != ImapEnvelopeBatch::ApiPage::None;
  // Only an opened IMAP folder can authorize rewinding. Keep delivery
  // fingerprints even when a restored server starts reusing old UIDs.
  const bool selectedRange = !native && completeRange && !result.uidValidityReset && batch.uidNext;
  const bool rewind = selectedRange && batch.uidNext < storedUidNext;
  // Restoring snoozes after mailbox verification clears the cursor and
  // counters. The first SELECT also bounds those retained UIDs.
  if (rewind || (selectedRange && storedCursor.isEmpty())) {
    Statement drop;
    if (!drop.prepare(database.get(), "DELETE FROM messages WHERE folder_id=? "
                                     "AND binding_generation=? AND imap_uid>=?") ||
        !bindText(drop.get(), 1, batch.folderId) ||
        !bindUnsigned(drop.get(), 2, bindingGeneration) ||
        !bindUnsigned(drop.get(), 3, batch.uidNext) ||
        sqlite3_step(drop.get()) != SQLITE_DONE)
      return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    previousMark = std::min(previousMark, qint64(batch.uidNext - 1));
  }
  const bool forward = !batch.older && !batch.exactLookup &&
                       batch.apiPage != ImapEnvelopeBatch::ApiPage::Older;
  // API UIDs are hashes. Compare delivery times, allowing multiple new
  // messages at the same instant. A complete IMAP range also covers holes.
  qint64 nextMark = previousMark;
  if (forward) {
    const auto lastUid = completeRange ? batch.endUid - 1 : maximumUid;
    nextMark = std::max(previousMark, native ? qint64(0) : qint64(lastUid));
  }
  const bool partialHead = native && forward && batch.cursor.startsWith(u"api:") &&
                           batch.cursor.size() > 4;
  const bool partialRefresh = partialHead && batch.background;
  bool overlaps = false;
  QStringList junkIds;
  if (!completeRange && !result.uidValidityReset &&
      ((batch.uidNext != 0 && storedUidNext != 0 &&
        batch.uidNext < storedUidNext) ||
       (batch.highestModSequence != 0 && storedHighestModSequence != 0 &&
        batch.highestModSequence < storedHighestModSequence)))
    return fail(StorageError::Conflict,
                QStringLiteral("imap-sync-state-regression"));
  if (result.uidValidityReset) {
    Statement clearMessages;
    if (!clearMessages.prepare(
            database.get(),
            "DELETE FROM messages WHERE folder_id=? AND binding_generation=?") ||
        !bindText(clearMessages.get(), 1, batch.folderId) ||
        !bindUnsigned(clearMessages.get(), 2, bindingGeneration) ||
        sqlite3_step(clearMessages.get()) != SQLITE_DONE)
      return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
  } else if (completeRange || batch.apiPage == ImapEnvelopeBatch::ApiPage::First) {
    // A partial scheduled refresh only has authority over the new head
    // of the mailbox. Preserve cached pages and any ties at the page edge.
    QByteArray sql = "DELETE FROM messages WHERE folder_id=? AND binding_generation=?";
    if (completeRange)
      sql += " AND imap_uid>=? AND imap_uid<?";
    else if (partialRefresh)
      sql += " AND internal_date_utc_ms>?";
    else if (partialHead)
      // A manual refresh starts a new page sequence. An older snoozed
      // source may still exist beyond the first page.
      sql += " AND (internal_date_utc_ms>? OR message_id NOT IN (SELECT message_id FROM message_snoozes))";
    if (!messages.isEmpty()) {
      sql += " AND imap_uid NOT IN (?";
      sql += QByteArray(",?").repeated(messages.size() - 1);
      sql += ')';
    }
    Statement vanished;
    if (!vanished.prepare(database.get(), sql.constData()) ||
        !bindText(vanished.get(), 1, batch.folderId) ||
        !bindUnsigned(vanished.get(), 2, bindingGeneration) ||
        (completeRange && (!bindUnsigned(vanished.get(), 3, batch.firstUid) ||
                           !bindUnsigned(vanished.get(), 4, batch.endUid))))
      return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    int index = completeRange ? 5 : 3;
    if (partialHead && !completeRange) {
      const auto oldest = std::min_element(messages.cbegin(), messages.cend(),
          [](const auto &a, const auto &b) { return a.internalDateUtcMs < b.internalDateUtcMs; });
      const auto boundary = oldest == messages.cend() ? std::numeric_limits<qint64>::max()
                                                     : oldest->internalDateUtcMs;
      if (sqlite3_bind_int64(vanished.get(), index++, boundary) != SQLITE_OK)
        return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    }
    for (const auto &message : messages)
      if (!bindUnsigned(vanished.get(), index++, message.uid))
        return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    if (sqlite3_step(vanished.get()) != SQLITE_DONE)
      return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
  }

  for (const auto &message : messages) {
    if (cancelled && cancelled())
      return fail(StorageError::Conflict,
                  QStringLiteral("imap-sync-cancelled"));
    QString storedMessageId;
    Statement existingUid;
    if (!existingUid.prepare(
            database.get(),
            "SELECT message_id FROM messages WHERE folder_id=? AND "
            "binding_generation=? AND imap_uid=?") ||
        !bindText(existingUid.get(), 1, batch.folderId) ||
        !bindUnsigned(existingUid.get(), 2, bindingGeneration) ||
        !bindUnsigned(existingUid.get(), 3, message.uid))
      return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    const auto uidStep = sqlite3_step(existingUid.get());
    if (uidStep == SQLITE_ROW)
      storedMessageId = readTextColumn(existingUid.get(), 0);
    else if (uidStep != SQLITE_DONE)
      return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    const auto messageId =
        storedMessageId.isEmpty() ? message.messageId : storedMessageId;
    if (storedMessageId.isEmpty()) {
      Statement conflictingId;
      if (!conflictingId.prepare(
              database.get(),
              "SELECT 1 FROM messages WHERE message_id=?") ||
          !bindText(conflictingId.get(), 1, message.messageId))
        return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
      const auto conflictStep = sqlite3_step(conflictingId.get());
      if (conflictStep == SQLITE_ROW)
        return fail(StorageError::InvalidValue,
                    QStringLiteral("conflicting-imap-message-id"));
      if (conflictStep != SQLITE_DONE)
        return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    }
    if (native && !message.nativeId.isEmpty() &&
        (role == u"junk" || (message.systemFlags & imapMessageFlagJunk)))
      junkIds.append(message.nativeId);
    overlaps |= !storedMessageId.isEmpty();
    if (forward && native)
      nextMark = std::max(nextMark, message.internalDateUtcMs);
    if (storedMessageId.isEmpty() || (forward && previousMark < 0)) {
      const auto fresh = rememberArrival(database.get(), bindingGeneration,
                                         message.nativeId, message.rfcMessageId);
      if (!fresh)
        return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
      constexpr auto excluded = imapMessageFlagSeen | imapMessageFlagDeleted |
                                imapMessageFlagJunk | imapMessageFlagDraft;
      const bool newer = native ? message.internalDateUtcMs >= previousMark
                                : qint64(message.uid) > previousMark;
      if (*fresh && inbox && forward && previousMark >= 0 && newer &&
          !(message.systemFlags & excluded))
        result.newMessageIds.append(messageId);
    }
    Statement upsert;
    if (storedMessageId.isEmpty()) {
      if (!upsert.prepare(
              database.get(),
              "INSERT INTO messages(message_id,provider_id,folder_id,thread_id,"
              "rfc_message_id,sender,recipients,subject,received_utc_ms,flags,"
              "junk_origin,notification_state,binding_generation,imap_uid,"
              "mod_sequence,internal_date_utc_ms,rfc_size,native_id) "
              "VALUES(?,?,?,?,?,?,?,?,?,?,'unclassified','none',?,?,?,?,?,?)"))
        return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    } else if (!upsert.prepare(
                   database.get(),
                   "UPDATE messages SET provider_id=?,folder_id=?,thread_id=?,"
                   "rfc_message_id=?,sender=?,recipients=?,subject=?,"
                   "received_utc_ms=?,flags=?,binding_generation=?,imap_uid=?,"
                   "mod_sequence=?,internal_date_utc_ms=?,rfc_size=?,native_id=? WHERE "
                   "message_id=?")) {
      return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    }
    int parameter = 1;
    const bool wrote =
        (storedMessageId.isEmpty()
             ? bindText(upsert.get(), parameter++, messageId)
             : true) &&
        bindText(upsert.get(), parameter++, providerId) &&
        bindText(upsert.get(), parameter++, batch.folderId) &&
        bindText(upsert.get(), parameter++, message.threadId) &&
        bindText(upsert.get(), parameter++, message.rfcMessageId) &&
        bindText(upsert.get(), parameter++, message.sender) &&
        bindText(upsert.get(), parameter++,
                 encodeStringList(message.recipients)) &&
        bindText(upsert.get(), parameter++, message.subject) &&
        sqlite3_bind_int64(upsert.get(), parameter++,
                           message.internalDateUtcMs) == SQLITE_OK &&
        bindUnsigned(upsert.get(), parameter++, message.systemFlags) &&
        bindUnsigned(upsert.get(), parameter++, bindingGeneration) &&
        bindUnsigned(upsert.get(), parameter++, message.uid) &&
        bindUnsigned(upsert.get(), parameter++, message.modSequence) &&
        sqlite3_bind_int64(upsert.get(), parameter++,
                           message.internalDateUtcMs) == SQLITE_OK &&
        bindUnsigned(upsert.get(), parameter++, message.rfcSize) &&
        bindText(upsert.get(), parameter++, message.nativeId) &&
        (storedMessageId.isEmpty() ||
         bindText(upsert.get(), parameter++, messageId)) &&
        sqlite3_step(upsert.get()) == SQLITE_DONE;
    if (!wrote)
      return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    // An absent row marks metadata from a client that merged To and Cc.
    // Never infer a reply target from that old display string.
    Statement reply;
    if (message.replyHeaders) {
      const auto &h = *message.replyHeaders;
      if (!reply.prepare(database.get(), "INSERT OR REPLACE INTO message_reply_headers"
                        "(message_id,recipients_to,recipients_cc,reply_to,thread_refs) VALUES(?,?,?,?,?)") ||
          !bindText(reply.get(), 1, messageId) ||
          !bindText(reply.get(), 2, encodeStringList(h.to)) ||
          !bindText(reply.get(), 3, encodeStringList(h.cc)) ||
          !bindText(reply.get(), 4, encodeStringList(h.replyTo)) ||
          !bindText(reply.get(), 5, encodeStringList(h.references)))
        return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    } else if (!reply.prepare(database.get(), "DELETE FROM message_reply_headers WHERE message_id=?") ||
               !bindText(reply.get(), 1, messageId)) {
      return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    }
    if (sqlite3_step(reply.get()) != SQLITE_DONE)
      return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    Statement clearKeywords;
    if (!clearKeywords.prepare(
            database.get(),
            "DELETE FROM message_keywords WHERE message_id=?") ||
        !bindText(clearKeywords.get(), 1, messageId) ||
        sqlite3_step(clearKeywords.get()) != SQLITE_DONE)
      return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    for (const auto &keyword : message.keywords) {
      Statement insertKeyword;
      if (!insertKeyword.prepare(
              database.get(),
              "INSERT INTO message_keywords(message_id,keyword) VALUES(?,?)") ||
          !bindText(insertKeyword.get(), 1, messageId) ||
          !bindText(insertKeyword.get(), 2, keyword) ||
          sqlite3_step(insertKeyword.get()) != SQLITE_DONE)
        return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
    }
  }
  if (cancelled && cancelled())
    return fail(StorageError::Conflict, QStringLiteral("imap-sync-cancelled"));
  const auto next = batch.uidNext || result.uidValidityReset
                        ? batch.uidNext : storedUidNext;
  const auto highest = batch.highestModSequence || result.uidValidityReset
                           ? batch.highestModSequence : storedHighestModSequence;
  const bool paged = completeRange || !messages.isEmpty() ||
                     batch.apiPage != ImapEnvelopeBatch::ApiPage::None;
  if (!suppressJunkCopies(database.get(), bindingGeneration, junkIds) ||
      (!messages.isEmpty() && !trimArrivals(database.get())))
    return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
  // Retain the continuation reached by Load Older when the new page
  // overlaps the cache. After a burst with no overlap, fill the gap first.
  const bool resume = partialRefresh && overlaps && storedCursor.startsWith(u"api:");
  auto cursor = paged && !batch.exactLookup && !resume
                          ? batch.cursor
                          : result.uidValidityReset ? QString{} : storedCursor;
  if (!native && completeRange && !batch.uidNext && !result.uidValidityReset &&
      cursor.toULongLong() < storedCursor.toULongLong())
    cursor = storedCursor;
  if (rewind && cursor.toULongLong() > batch.uidNext)
    cursor = QString::number(batch.uidNext);
  Statement updateFolder;
  if (!updateFolder.prepare(
          database.get(),
          "UPDATE folders SET uid_validity=?,uid_next=?,highest_mod_sequence=?,"
          "sync_cursor=?,updated_utc_ms=?,arrival_mark=?10,"
          "oldest_uid=CASE WHEN ?9 OR oldest_uid=0 THEN ?8 WHEN ?8>0 "
          "THEN min(oldest_uid,?8) ELSE oldest_uid END "
          "WHERE folder_id=?6 AND binding_generation=?7") ||
      !bindUnsigned(updateFolder.get(), 1, batch.uidValidity) ||
      !bindUnsigned(updateFolder.get(), 2, next) ||
      !bindUnsigned(updateFolder.get(), 3, highest) ||
      !bindText(updateFolder.get(), 4, cursor) ||
      sqlite3_bind_int64(updateFolder.get(), 5, nowMilliseconds()) != SQLITE_OK ||
      !bindText(updateFolder.get(), 6, batch.folderId) ||
      !bindUnsigned(updateFolder.get(), 7, bindingGeneration) ||
      !bindUnsigned(updateFolder.get(), 8, batch.exactLookup ? 0 : batch.firstUid) ||
      sqlite3_bind_int(updateFolder.get(), 9, result.uidValidityReset) != SQLITE_OK ||
      sqlite3_bind_int64(updateFolder.get(), 10, nextMark) != SQLITE_OK ||
      sqlite3_step(updateFolder.get()) != SQLITE_DONE ||
      sqlite3_changes(database.get()) != 1)
    return fail(StorageError::StorageFailure, sqliteDetail(database.get()));
  result.storedMessages = static_cast<quint64>(messages.size());
  result.cursor = cursor;
  return result;
}

} // namespace

ImapEnvelopeBatchResult EmailStorage::Impl::writeImap(
    QStringView profileId, QStringView bindingReceipt, quint64 bindingGeneration,
    const QVector<ImapFolderInventoryEntry> *folders,
    const ImapEnvelopeBatch *batch, const CancellationCheck &cancelled,
    QStringView mailboxFingerprint) {
  QMutexLocker lock(&mutex);
  if (const auto state = ensureMutable(); !state.ok())
    return {state};
  if (!validUuid(profileId) || !validUuid(bindingReceipt) || !bindingGeneration ||
      bindingGeneration > std::numeric_limits<quint32>::max())
    return {{StorageError::InvalidValue, QStringLiteral("invalid-imap-binding")}};
  if (cancelled && cancelled())
    return {{StorageError::Conflict, QStringLiteral("imap-sync-cancelled")}};
  QString providerId;
  if (const auto active = ensureProfileActive(
          profileId, bindingReceipt, bindingGeneration, &providerId); !active.ok())
    return {active};
  Database database;
  QString error;
  if (openProfile(profileId, database, false, error) != ProfileStorageHealth::Ready)
    return {{StorageError::ProfileUnavailable, error}};
  if (!begin(database.get()))
    return {{StorageError::StorageFailure, sqliteDetail(database.get())}};

  ImapEnvelopeBatchResult result;
  if (folders) {
    const ProfileScope scope{profileId.toString(), bindingReceipt.toString(), bindingGeneration};
    if (!confirmMailbox(database.get(), scope, mailboxFingerprint, u"inventory") ||
        !confirmMailbox(database.get(), scope, mailboxFingerprint, u"sender")) {
      rollback(database.get());
      return {{StorageError::StorageFailure, QStringLiteral("mailbox-choices-failed")}};
    }
    const auto inventory = writeImapInventory(
        database, providerId, bindingGeneration, *folders, batch,
        result.uidValidityReset, cancelled);
    if (!inventory.ok())
      result = {inventory};
  }
  if (result.ok() && batch)
    result = writeImapEnvelopes(database, providerId, bindingGeneration, *batch,
                                result.uidValidityReset, cancelled);
  if (result.ok() && cancelled && cancelled())
    result = {{StorageError::Conflict, QStringLiteral("imap-sync-cancelled")}};
  if (result.ok() && !commit(database.get()))
    result = {{StorageError::StorageFailure, sqliteDetail(database.get())}};
  if (!result.ok())
    rollback(database.get());
  return result;
}

ImapEnvelopeBatchResult EmailStorage::applyImapSync(
    QStringView profileId, QStringView bindingReceipt, quint64 bindingGeneration,
    const QVector<ImapFolderInventoryEntry> &folders,
    const ImapEnvelopeBatch &batch, CancellationCheck cancelled,
    QStringView mailboxFingerprint) {
  if (!batch.firstUid && batch.apiPage == ImapEnvelopeBatch::ApiPage::None)
    return {{StorageError::InvalidValue, QStringLiteral("missing-imap-window")}};
  return impl_->writeImap(profileId, bindingReceipt, bindingGeneration, &folders,
                          &batch, cancelled, mailboxFingerprint);
}

ImapFolderInventoryResult EmailStorage::replaceImapFolderInventory(
    QStringView profileId, QStringView bindingReceipt, quint64 bindingGeneration,
    const QVector<ImapFolderInventoryEntry> &folders, CancellationCheck cancelled,
    QStringView mailboxFingerprint) {
  const auto result = impl_->writeImap(profileId, bindingReceipt, bindingGeneration,
                                        &folders, nullptr, cancelled, mailboxFingerprint);
  return {result, result.ok() ? static_cast<quint64>(folders.size()) : 0};
}

ImapEnvelopeBatchResult EmailStorage::applyImapEnvelopeBatch(
    QStringView profileId, QStringView bindingReceipt, quint64 bindingGeneration,
    const ImapEnvelopeBatch &batch, CancellationCheck cancelled) {
  return impl_->writeImap(profileId, bindingReceipt, bindingGeneration, nullptr,
                          &batch, cancelled);
}

namespace {

ImapFolderQueryResult readFolderInventory(sqlite3 *db, quint64 bindingGeneration) {
  ImapFolderQueryResult result;
  Statement folders;
  if (!folders.prepare(
          db,
          "SELECT folder_id,server_name,delimiter,attributes,selectable,"
          "subscribed,special_use,uid_validity,uid_next,highest_mod_sequence,"
          "message_count,unread_count,local_alias,sync_cursor,display_path,"
          "oldest_uid,included_in_inbox,"
          "(SELECT MIN(internal_date_utc_ms) FROM messages m "
          " WHERE m.binding_generation=folders.binding_generation "
          " AND m.folder_id=folders.folder_id),muted "
          "FROM folders WHERE binding_generation=? "
          "ORDER BY COALESCE(NULLIF(display_path,''), server_name) "
          "COLLATE BINARY,folder_id") ||
      !bindUnsigned(folders.get(), 1, bindingGeneration)) {
    result.error = StorageError::StorageFailure;
    result.detail = sqliteDetail(db);
    return result;
  }
  int step = SQLITE_ROW;
  while ((step = sqlite3_step(folders.get())) == SQLITE_ROW) {
    if (result.folders.size() >= maximumImapFolders) {
      result.folders.clear();
      result.error = StorageError::StorageFailure;
      result.detail = QStringLiteral("imap-folder-bound-exceeded");
      return result;
    }
    ImapFolderSnapshot snapshot;
    snapshot.folder.folderId = readTextColumn(folders.get(), 0);
    snapshot.folder.serverIdentity = readTextColumn(folders.get(), 1);
    snapshot.folder.delimiter = readTextColumn(folders.get(), 2);
    if (!decodeStringList(readTextColumn(folders.get(), 3),
                          snapshot.folder.attributes,
                          maximumImapFolderAttributes)) {
      result.folders.clear();
      result.error = StorageError::StorageFailure;
      result.detail = QStringLiteral("imap-folder-state-invalid");
      return result;
    }
    snapshot.folder.selectable = sqlite3_column_int(folders.get(), 4) != 0;
    snapshot.folder.subscribed = sqlite3_column_int(folders.get(), 5) != 0;
    snapshot.folder.specialUse = readTextColumn(folders.get(), 6);
    snapshot.folder.uidValidity = readUnsignedColumn(folders.get(), 7);
    snapshot.folder.uidNext = readUnsignedColumn(folders.get(), 8);
    snapshot.folder.highestModSequence =
        readUnsignedColumn(folders.get(), 9);
    snapshot.folder.totalMessages =
        readOptionalUnsignedColumn(folders.get(), 10);
    snapshot.folder.unreadMessages =
        readOptionalUnsignedColumn(folders.get(), 11);
    snapshot.localAlias = readTextColumn(folders.get(), 12);
    snapshot.syncCursor = readTextColumn(folders.get(), 13);
    snapshot.folder.displayPath = readTextColumn(folders.get(), 14);
    snapshot.oldestUid = readUnsignedColumn(folders.get(), 15);
    snapshot.includedInInbox = sqlite3_column_int(folders.get(), 16) == 1;
    if (sqlite3_column_type(folders.get(), 17) != SQLITE_NULL)
      snapshot.oldestHeaderUtcMs = sqlite3_column_int64(folders.get(), 17);
    snapshot.muted = sqlite3_column_int(folders.get(), 18) != 0;
    snapshot.bindingGeneration = bindingGeneration;
    if (!validImapFolder(snapshot.folder) ||
        !validSingleLine(snapshot.localAlias, 256) ||
        !validBoundedText(snapshot.syncCursor, maximumImapCursor, true)) {
      result.folders.clear();
      result.error = StorageError::StorageFailure;
      result.detail = QStringLiteral("imap-folder-state-invalid");
      return result;
    }
    result.folders.push_back(std::move(snapshot));
  }
  if (step != SQLITE_DONE) {
    result.folders.clear();
    result.error = StorageError::StorageFailure;
    result.detail = sqliteDetail(db);
  }
  return result;
}

} // namespace

ImapFolderQueryResult EmailStorage::queryImapFolders(
    QStringView profileId, QStringView bindingReceipt,
    const quint64 bindingGeneration, bool mailboxView) const {
  QMutexLocker lock(&impl_->mutex);
  ImapFolderQueryResult result;
  const auto mutableState = impl_->ensureMutable();
  if (!mutableState.ok()) {
    result.error = mutableState.error;
    result.detail = mutableState.detail;
    return result;
  }
  if (!validUuid(profileId) || !validUuid(bindingReceipt) ||
      bindingGeneration == 0 ||
      bindingGeneration > std::numeric_limits<quint32>::max()) {
    result.error = StorageError::InvalidValue;
    result.detail = QStringLiteral("invalid-imap-folder-query");
    return result;
  }
  const auto active = impl_->ensureProfileActive(
      profileId, bindingReceipt, bindingGeneration, nullptr, true);
  if (!active.ok()) {
    result.error = active.error;
    result.detail = active.detail;
    return result;
  }
  Database database;
  QString error;
  if (impl_->openProfile(profileId, database, false, error) !=
      ProfileStorageHealth::Ready) {
    result.error = StorageError::ProfileUnavailable;
    result.detail = error;
    return result;
  }
  result = readFolderInventory(database.get(), bindingGeneration);
  if (!mailboxView || !result.ok())
    return result;

  // Keep the provider counters and sync cursors untouched. Only the local
  // Inbox badges should exclude unread items currently in Snoozed.
  Statement hidden;
  if (!hidden.prepare(database.get(),
          "SELECT m.folder_id,count(*) FROM snoozed_members s "
          "CROSS JOIN messages m ON m.message_id=s.message_id "
          "WHERE s.until_utc_ms>? AND m.binding_generation=? AND (m.flags & ?)=0 GROUP BY m.folder_id") ||
      sqlite3_bind_int64(hidden.get(), 1, scheduleNowMs()) != SQLITE_OK ||
      !bindUnsigned(hidden.get(), 2, bindingGeneration) ||
      !bindUnsigned(hidden.get(), 3, imapMessageFlagSeen))
    return {{StorageError::StorageFailure, sqliteDetail(database.get())}};
  int step;
  while ((step = sqlite3_step(hidden.get())) == SQLITE_ROW) {
    const auto id = readTextColumn(hidden.get(), 0);
    for (auto &folder : result.folders) {
      auto &unread = folder.folder.unreadMessages;
      if (folder.folder.folderId == id && folder.matchesRole(u"inbox") && unread)
        *unread -= std::min(*unread, readUnsignedColumn(hidden.get(), 1));
    }
  }
  if (step != SQLITE_DONE)
    return {{StorageError::StorageFailure, sqliteDetail(database.get())}};
  return result;
}

namespace {

// Resolve the whole selection in one profile without loading any cached bodies.
// The same lookup guards the commit after a potentially slow network request.
MessageSources resolveMessageSources(sqlite3 *db, const ProfileScope &scope, QStringView folderId,
                               const QStringList &ids, bool native) {
  if (!validUuid(folderId) || ids.isEmpty() || ids.size() > maximumFlagTargets ||
      !validOpaqueIdList(ids))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-message-selection")}};
  Statement row;
  if (!row.prepare(db,
          "SELECT f.server_name,f.uid_validity,m.imap_uid,m.rfc_size,m.native_id "
          "FROM messages m JOIN folders f ON m.folder_id=f.folder_id "
          "AND m.binding_generation=f.binding_generation "
          "WHERE m.binding_generation=? AND m.folder_id=? AND m.message_id=? "
          "AND f.selectable=1 AND f.uid_validity>0 AND m.imap_uid>0") ||
      !bindUnsigned(row.get(), 1, scope.generation) || !bindText(row.get(), 2, folderId))
    return {{StorageError::StorageFailure, sqliteDetail(db)}};

  MessageSources result;
  QSet<quint64> uids;
  QSet<QString> nativeIds;
  for (const auto &id : ids) {
    if (sqlite3_reset(row.get()) != SQLITE_OK || !bindText(row.get(), 3, id))
      return {{StorageError::StorageFailure, sqliteDetail(db)}};
    const int step = sqlite3_step(row.get());
    if (step == SQLITE_DONE)
      return {{StorageError::NotFound, QStringLiteral("message-not-found")}};
    if (step != SQLITE_ROW)
      return {{StorageError::StorageFailure, sqliteDetail(db)}};
    MessageSource source{id, folderId.toString(), readTextColumn(row.get(), 0),
                         readUnsignedColumn(row.get(), 1), readUnsignedColumn(row.get(), 2),
                         readUnsignedColumn(row.get(), 3), readTextColumn(row.get(), 4)};
    if (source.serverIdentity.isEmpty() ||
        !validSingleLine(source.serverIdentity, maximumImapFolderIdentity) ||
        !validSingleLine(source.nativeId, 1024) || native == source.nativeId.isEmpty() ||
        source.rfcSize > maximumImapRfcSize || uids.contains(source.uid) ||
        (native && nativeIds.contains(source.nativeId)) ||
        (!result.messages.isEmpty() &&
         (result.messages.first().uidValidity != source.uidValidity ||
          result.messages.first().serverIdentity != source.serverIdentity)))
      return {{StorageError::Conflict, QStringLiteral("invalid-message-source")}};
    uids.insert(source.uid);
    nativeIds.insert(source.nativeId);
    result.messages.append(std::move(source));
  }
  return result;
}

} // namespace

QString EmailStorage::messageIdFor(const QString &profileId,
                                const QString &folder,
                                const quint64 uidValidity,
                                const quint64 uid) {
  static const QUuid nameSpace(
      QStringLiteral("30f9a8be-2817-5f78-a72d-86b436cb0f6c"));
  const auto name = QStringLiteral("%1\n%2\n%3\n%4")
                        .arg(profileId, folder)
                        .arg(uidValidity)
                        .arg(uid)
                        .toUtf8();
  return QUuid::createUuidV5(nameSpace, name).toString(QUuid::WithoutBraces);
}

MessageSources EmailStorage::messageSources(
    const ProfileScope &scope, QStringView folderId, const QStringList &ids) const {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  if (const auto opened = impl_->openBoundProfile(scope, database, &adapter); !opened.ok())
    return {opened};
  return resolveMessageSources(database.get(), scope, folderId, ids, !EmailIdentity::usesSmtp(adapter));
}

StorageResult EmailStorage::setSnooze(const ProfileScope &scope, QStringView folderId,
                                     QStringView messageId, qint64 expectedUntilUtcMs,
                                     qint64 untilUtcMs) {
  QMutexLocker lock(&impl_->mutex);
  if (!validUuid(folderId) || !validUuid(messageId) || untilUtcMs == expectedUntilUtcMs ||
      (expectedUntilUtcMs && !validScheduleTime(expectedUntilUtcMs)) ||
      (untilUtcMs && !validScheduleTime(untilUtcMs)))
    return {StorageError::InvalidValue, QStringLiteral("invalid-snooze")};
  Database database;
  QString adapter;
  if (auto opened = impl_->openBoundProfile(scope, database, &adapter); !opened.ok())
    return opened;
  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("snooze-save-failed")};
  if (!begin(db))
    return failed;
  const auto source = resolveMessageSources(db, scope, folderId, {messageId.toString()},
                                            !EmailIdentity::usesSmtp(adapter));
  if (!source.ok())
    return {source.error, source.detail};
  const auto now = scheduleNowMs();
  if (untilUtcMs && untilUtcMs <= now)
    return {StorageError::InvalidValue, QStringLiteral("snooze-in-past")};

  Statement write;
  if (!expectedUntilUtcMs) {
    constexpr auto excluded = imapMessageFlagDeleted | imapMessageFlagDraft | imapMessageFlagJunk;
    if (!write.prepare(db,
          "INSERT INTO message_snoozes(message_id,binding_generation,native_id,until_utc_ms) "
          "SELECT m.message_id,m.binding_generation,m.native_id,? FROM messages m "
          "JOIN folders f USING(folder_id,binding_generation) WHERE m.message_id=? AND (m.flags & ?)=0 "
          "AND (f.special_use='inbox' OR (f.special_use='none' AND f.included_in_inbox=1)) "
          "ON CONFLICT DO NOTHING") ||
        sqlite3_bind_int64(write.get(), 1, untilUtcMs) != SQLITE_OK ||
        !bindText(write.get(), 2, messageId) || !bindUnsigned(write.get(), 3, excluded))
      return failed;
  } else {
    // An older window must not overwrite a new deadline or recreate a
    // reminder which was already returned by the timer.
    if (untilUtcMs && expectedUntilUtcMs <= now)
      return {StorageError::Conflict, QStringLiteral("snooze-expired")};
    const auto sql = untilUtcMs
        ? "UPDATE message_snoozes SET until_utc_ms=?3 WHERE message_id=?1 AND until_utc_ms=?2"
        : "DELETE FROM message_snoozes WHERE message_id=?1 AND until_utc_ms=?2";
    if (!write.prepare(db, sql) || !bindText(write.get(), 1, messageId) ||
        sqlite3_bind_int64(write.get(), 2, expectedUntilUtcMs) != SQLITE_OK ||
        (untilUtcMs && sqlite3_bind_int64(write.get(), 3, untilUtcMs) != SQLITE_OK))
      return failed;
  }
  if (sqlite3_step(write.get()) != SQLITE_DONE)
    return failed;
  if (sqlite3_changes(db) != 1)
    return {StorageError::Conflict, QStringLiteral("snooze-unavailable")};
  if (impl_->injectFailure(u"snooze-before-commit") || !commit(db))
    return failed;
  return {};
}

namespace {

bool alertsAllowedNow(sqlite3 *db, qint64 now) {
  Statement hours;
  if (!hours.prepare(db, "SELECT quiet_start,quiet_end FROM mailbox_options WHERE singleton=1") ||
      sqlite3_step(hours.get()) != SQLITE_ROW)
    return false;
  const auto start = sqlite3_column_int64(hours.get(), 0);
  const auto end = sqlite3_column_int64(hours.get(), 1);
  if (start == -1 && end == -1)
    return true;
  if (start < 0 || end < 0 || start >= 1440 || end >= 1440 || start == end)
    return false;
  // Scheduled quiet hours follow local wall time, including overnight ranges.
  const auto time = QDateTime::fromMSecsSinceEpoch(now).time();
  const int minute = time.hour() * 60 + time.minute();
  return start < end ? minute < start || minute >= end : minute >= end && minute < start;
}

} // namespace

SnoozeStatus EmailStorage::reconcileSnoozes(const ProfileScope &scope) {
  QMutexLocker lock(&impl_->mutex);
  const auto now = scheduleNowMs();
  SnoozeStatus result;
  const auto deadline = [&](sqlite3 *db) {
    Statement next;
    if (!next.prepare(db, "SELECT min(until_utc_ms) FROM message_snoozes WHERE binding_generation=?") ||
        !bindUnsigned(next.get(), 1, scope.generation) || sqlite3_step(next.get()) != SQLITE_ROW)
      return false;
    result.nextUtcMs = sqlite3_column_int64(next.get(), 0);
    return sqlite3_column_type(next.get(), 0) == SQLITE_NULL || validScheduleTime(result.nextUtcMs);
  };
  const SnoozeStatus failed{{StorageError::StorageFailure, QStringLiteral("snooze-return-failed")}};
  {
    // Most snapshot changes have no due work. Use the deadline index
    // without acquiring a write lock or scanning the mailbox.
    Database reader;
    if (auto opened = impl_->openBoundProfile(scope, reader, nullptr, true); !opened.ok())
      return {opened};
    if (!deadline(reader.get()))
      return failed;
    if (!result.nextUtcMs || result.nextUtcMs > now)
      return result;
  }

  Database database;
  if (auto opened = impl_->openBoundProfile(scope, database); !opened.ok())
    return {opened};
  auto *db = database.get();
  if (!begin(db))
    return failed;
  if (alertsAllowedNow(db, now)) {
    Statement reminders;
    if (!reminders.prepare(db, "SELECT count(*) FROM message_snoozes s "
                               "JOIN messages m USING(message_id) JOIN folders f USING(folder_id) "
                               "WHERE s.binding_generation=? AND s.until_utc_ms<=? AND f.muted=0 AND f.selectable=1") ||
        !bindUnsigned(reminders.get(), 1, scope.generation) ||
        sqlite3_bind_int64(reminders.get(), 2, now) != SQLITE_OK ||
        sqlite3_step(reminders.get()) != SQLITE_ROW)
      return failed;
    result.reminders = sqlite3_column_int(reminders.get(), 0);
  }
  Statement consume;
  if (!consume.prepare(db, "DELETE FROM message_snoozes WHERE binding_generation=? AND until_utc_ms<=?") ||
      !bindUnsigned(consume.get(), 1, scope.generation) ||
      sqlite3_bind_int64(consume.get(), 2, now) != SQLITE_OK || sqlite3_step(consume.get()) != SQLITE_DONE)
    return failed;
  result.returned = sqlite3_changes(db);
  if (!deadline(db) || impl_->injectFailure(u"snooze-return-before-commit") || !commit(db))
    return failed;
  return result;
}

namespace {

// Copy the header and any offline reader state before removing an old
// membership. Reuse the destination row when a label was already cached.
bool fileMessage(sqlite3 *db, const ProfileScope &scope, const MessageSource &from,
                 MessageSource &to, bool &inserted) {
  Statement find;
  if (!find.prepare(db, "SELECT message_id,native_id FROM messages WHERE folder_id=? "
                        "AND binding_generation=? AND imap_uid=?") ||
      !bindText(find.get(), 1, to.folderId) || !bindUnsigned(find.get(), 2, scope.generation) ||
      !bindUnsigned(find.get(), 3, to.uid))
    return false;
  const auto step = sqlite3_step(find.get());
  if (step == SQLITE_ROW) {
    if (to.nativeId.isEmpty() || readTextColumn(find.get(), 1) != to.nativeId)
      return false;
    to.messageId = readTextColumn(find.get(), 0);
    inserted = false;
    return true;
  }
  if (step != SQLITE_DONE)
    return false;
  to.messageId = EmailStorage::messageIdFor(scope.profileId, to.folderId, to.uidValidity, to.uid);
  Statement copy;
  if (!copy.prepare(db,
          "INSERT INTO messages(message_id,provider_id,folder_id,thread_id,rfc_message_id,"
          "sender,recipients,subject,received_utc_ms,flags,junk_origin,notification_state,"
          "binding_generation,imap_uid,mod_sequence,internal_date_utc_ms,rfc_size,native_id) "
          "SELECT ?,provider_id,?,thread_id,rfc_message_id,sender,recipients,subject,"
          "received_utc_ms,flags,junk_origin,notification_state,binding_generation,?,0,"
          "internal_date_utc_ms,rfc_size,? FROM messages WHERE message_id=?") ||
      !bindText(copy.get(), 1, to.messageId) || !bindText(copy.get(), 2, to.folderId) ||
      !bindUnsigned(copy.get(), 3, to.uid) || !bindText(copy.get(), 4, to.nativeId) ||
      !bindText(copy.get(), 5, from.messageId) || sqlite3_step(copy.get()) != SQLITE_DONE ||
      sqlite3_changes(db) != 1)
    return false;
  for (const auto *sql : {
           "INSERT INTO message_keywords(message_id,keyword) SELECT ?,keyword FROM message_keywords WHERE message_id=?",
           "INSERT INTO message_reply_headers(message_id,recipients_to,recipients_cc,reply_to,thread_refs) "
           "SELECT ?,recipients_to,recipients_cc,reply_to,thread_refs FROM message_reply_headers WHERE message_id=?",
           "INSERT INTO message_text(message_id,plain_text,html_text,attachment_info,links_json) "
           "SELECT ?,plain_text,html_text,attachment_info,links_json FROM message_text WHERE message_id=?"}) {
    Statement extra;
    if (!extra.prepare(db, sql) || !bindText(extra.get(), 1, to.messageId) ||
        !bindText(extra.get(), 2, from.messageId) || sqlite3_step(extra.get()) != SQLITE_DONE)
      return false;
  }
  inserted = true;
  return true;
}

bool adjustFolder(sqlite3 *db, const MessageSource &row, int delta, bool native) {
  // Unknown server totals stay unknown. Never advance the paging cursor
  // just because a single message was filed beyond its current range.
  Statement change;
  if (!change.prepare(db,
          "UPDATE folders SET uid_validity=?1,uid_next=max(uid_next,?2),"
          "message_count=CASE WHEN message_count+?3>=0 THEN message_count+?3 END,"
          "unread_count=CASE WHEN unread_count+?4 BETWEEN 0 AND "
          "coalesce(message_count+?3,9223372036854775807) THEN unread_count+?4 END "
          "WHERE folder_id=?5 AND server_name=?6 AND selectable=1 AND uid_validity IN (0,?1)") ||
      !bindUnsigned(change.get(), 1, row.uidValidity) ||
      !bindUnsigned(change.get(), 2, native || delta < 0 ? 0 : row.uid + 1) ||
      sqlite3_bind_int(change.get(), 3, delta) != SQLITE_OK)
    return false;
  Statement flags;
  if (!flags.prepare(db, "SELECT flags FROM messages WHERE message_id=?") ||
      !bindText(flags.get(), 1, row.messageId) || sqlite3_step(flags.get()) != SQLITE_ROW)
    return false;
  const bool seen = readUnsignedColumn(flags.get(), 0) & imapMessageFlagSeen;
  return sqlite3_bind_int(change.get(), 4, seen ? 0 : delta) == SQLITE_OK &&
         bindText(change.get(), 5, row.folderId) && bindText(change.get(), 6, row.serverIdentity) &&
         sqlite3_step(change.get()) == SQLITE_DONE && sqlite3_changes(db) == 1;
}

} // namespace

StorageResult EmailStorage::applyMoves(const ProfileScope &scope, QVector<MovedMessage> &moves) {
  QMutexLocker lock(&impl_->mutex);
  if (moves.isEmpty() || moves.size() > Organization::groupLimit)
    return {StorageError::InvalidValue, QStringLiteral("invalid-move-selection")};
  Database database;
  QString adapter;
  if (const auto opened = impl_->openBoundProfile(scope, database, &adapter); !opened.ok())
    return opened;
  auto *db = database.get();
  const bool native = !EmailIdentity::usesSmtp(adapter);
  const bool gmail = adapter == u"gmail-api";
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("move-commit-failed")};
  const StorageResult changed{StorageError::Conflict, QStringLiteral("move-source-changed")};
  if (!begin(db))
    return failed;
  QStringList ids;
  for (const auto &move : moves)
    ids.append(move.from.messageId);
  const auto current = resolveMessageSources(db, scope, moves.first().from.folderId, ids, native);
  if (!current.ok())
    return changed;

  QHash<QString, MessageSource> folders;
  QHash<QString, QString> roles;
  Statement list;
  if (!list.prepare(db, "SELECT folder_id,server_name,uid_validity,special_use FROM folders "
                        "WHERE selectable=1 AND binding_generation=?") ||
      !bindUnsigned(list.get(), 1, scope.generation))
    return failed;
  int step;
  while ((step = sqlite3_step(list.get())) == SQLITE_ROW) {
    const auto name = readTextColumn(list.get(), 1);
    folders.insert(name, {{}, readTextColumn(list.get(), 0), name, readUnsignedColumn(list.get(), 2)});
    roles.insert(name, readTextColumn(list.get(), 3));
  }
  if (step != SQLITE_DONE)
    return failed;

  // One operation has a single destination. A complete provider membership
  // receipt can also invalidate stale cached labels omitted from its "before".
  const auto destination = moves.first().to.serverIdentity;
  const bool junk = roles.value(destination) == u"junk";
  const bool classification = junk || (roles.value(moves.first().from.serverIdentity) == u"junk" &&
                                        roles.value(destination) == u"inbox");
  QHash<QString, QStringList> cached;
  if (native && classification) {
    QByteArray sql = "SELECT m.native_id,f.server_name FROM messages m "
                     "JOIN folders f ON f.folder_id=m.folder_id "
                     "WHERE m.binding_generation=? AND m.native_id IN (?";
    sql += QByteArray(",?").repeated(moves.size() - 1);
    sql += ')';
    Statement copies;
    if (!copies.prepare(db, sql.constData()) || !bindUnsigned(copies.get(), 1, scope.generation))
      return failed;
    int parameter = 2;
    for (const auto &move : moves)
      if (!bindText(copies.get(), parameter++, move.from.nativeId))
        return failed;
    while ((step = sqlite3_step(copies.get())) == SQLITE_ROW)
      cached[readTextColumn(copies.get(), 0)].append(readTextColumn(copies.get(), 1));
    if (step != SQLITE_DONE)
      return failed;
  }

  for (qsizetype i = 0; i < moves.size(); ++i) {
    auto &move = moves[i];
    const auto &from = move.from;
    const auto &to = move.to;
    const auto folder = folders.value(to.serverIdentity);
    if (current.messages.at(i) != from || to.folderId != folder.folderId ||
        to.serverIdentity != destination || (native && to.nativeId != from.nativeId) ||
        from.folderId == to.folderId || !to.uid || !to.uidValidity ||
        (folder.uidValidity && folder.uidValidity != to.uidValidity) ||
        native == to.nativeId.isEmpty() || to.rfcSize != from.rfcSize)
      return changed;

    // Gmail hides spam and trashed messages from ordinary label listings,
    // even when those labels remain on the server.
    auto visible = [&](const QStringList &membership, const QString &fallback) {
      if (membership.isEmpty())
        return QStringList{fallback};
      if (gmail && membership.contains(QStringLiteral("TRASH")))
        return QStringList{QStringLiteral("TRASH")};
      if (gmail && membership.contains(QStringLiteral("SPAM")))
        return QStringList{QStringLiteral("SPAM")};
      return membership;
    };
    auto before = visible(move.before, from.serverIdentity);
    const auto after = visible(move.after, to.serverIdentity);
    if (!before.contains(from.serverIdentity) || !after.contains(to.serverIdentity))
      return changed;

    const auto known = cached.value(from.nativeId);
    for (const auto &name : known)
      if (!before.contains(name))
        before.append(name);
    for (const auto &name : after) {
      if (!folders.contains(name) || (before.contains(name) && name != to.serverIdentity &&
                                      !known.contains(name)))
        continue;
      auto copy = to;
      copy.folderId = folders.value(name).folderId;
      copy.serverIdentity = name;
      bool inserted = false;
      if (!fileMessage(db, scope, from, copy, inserted) ||
          (classification && !setJunkState(db, copy.messageId, junk)) ||
          (inserted && !before.contains(name) && !adjustFolder(db, copy, 1, native)))
        return failed;
      if (name == to.serverIdentity)
        move.to.messageId = copy.messageId;
    }
    if (classification) {
      Statement identity;
      if (!identity.prepare(db, "SELECT rfc_message_id FROM messages WHERE message_id=?") ||
          !bindText(identity.get(), 1, from.messageId) || sqlite3_step(identity.get()) != SQLITE_ROW ||
          !rememberArrival(db, scope.generation, from.nativeId, readTextColumn(identity.get(), 0), true))
        return failed;
    }
    for (const auto &name : before) {
      if (after.contains(name) || !folders.contains(name))
        continue;
      auto row = folders.value(name);
      row.uid = from.uid;
      Statement lookup;
      if (!lookup.prepare(db, "SELECT message_id,native_id FROM messages WHERE folder_id=? "
                              "AND imap_uid=? AND binding_generation=?") ||
          !bindText(lookup.get(), 1, row.folderId) || !bindUnsigned(lookup.get(), 2, row.uid) ||
          !bindUnsigned(lookup.get(), 3, scope.generation))
        return failed;
      const auto found = sqlite3_step(lookup.get());
      if (found == SQLITE_DONE)
        continue;
      if (found != SQLITE_ROW || readTextColumn(lookup.get(), 1) != from.nativeId)
        return changed;
      row.messageId = readTextColumn(lookup.get(), 0);
      Statement remove;
      if (!adjustFolder(db, row, -1, native) ||
          !remove.prepare(db, "DELETE FROM messages WHERE message_id=?") ||
          !bindText(remove.get(), 1, row.messageId) ||
          sqlite3_step(remove.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return failed;
    }
  }
  if ((classification && !trimArrivals(db)) ||
      impl_->injectFailure(u"moves-before-commit") || !commit(db))
    return failed;
  return {};
}

CachedFlags EmailStorage::cachedFlags(const ProfileScope &scope, const ImapFolderInventoryEntry &folder,
                                      quint64 after, quint64 through) const {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  if (const auto opened = impl_->openBoundProfile(scope, database); !opened.ok())
    return {opened};
  // Include snoozed messages. A page contains only identities and the
  // previous flags, never bodies, headers or uncached holes in the range.
  Statement rows;
  const CachedFlags failed{{StorageError::StorageFailure, QStringLiteral("flag-read-failed")}};
  if (!rows.prepare(database.get(), "SELECT m.imap_uid,m.flags FROM messages m JOIN folders f USING(folder_id) "
                                    "WHERE m.folder_id=? AND m.binding_generation=? AND f.uid_validity=? "
                                    "AND m.imap_uid>? AND m.imap_uid<=? ORDER BY m.imap_uid DESC LIMIT 200") ||
      !bindText(rows.get(), 1, folder.folderId) || !bindUnsigned(rows.get(), 2, scope.generation) ||
      !bindUnsigned(rows.get(), 3, folder.uidValidity) || !bindUnsigned(rows.get(), 4, after) ||
      !bindUnsigned(rows.get(), 5, through))
    return failed;
  CachedFlags result;
  int step;
  while ((step = sqlite3_step(rows.get())) == SQLITE_ROW)
    result.byUid.insert(readUnsignedColumn(rows.get(), 0), quint32(readUnsignedColumn(rows.get(), 1)));
  return step == SQLITE_DONE ? result : failed;
}

StorageResult EmailStorage::refreshFlags(const ProfileScope &scope, const ImapFolderInventoryEntry &folder,
    const QMap<quint64, quint32> &before, const QMap<quint64, quint32> &confirmed,
    CancellationCheck cancelled) {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  if (const auto opened = impl_->openBoundProfile(scope, database, &adapter); !opened.ok())
    return opened;
  if (!EmailIdentity::usesSmtp(adapter) || !folder.uidValidity || before.isEmpty() || before.size() > 200)
    return {StorageError::InvalidValue, QStringLiteral("invalid-flag-page")};
  for (auto it = confirmed.cbegin(); it != confirmed.cend(); ++it)
    if (!before.contains(it.key()) || (it.value() & ~imapMessageFlagsMask))
      return {StorageError::InvalidValue, QStringLiteral("invalid-flag-response")};

  auto *db = database.get();
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("flag-update-failed")};
  Statement current;
  if (!begin(db) || !current.prepare(db, "SELECT 1 FROM folders WHERE folder_id=? AND binding_generation=? "
                                         "AND uid_validity=? AND server_name=? AND selectable=1") ||
      !bindText(current.get(), 1, folder.folderId) || !bindUnsigned(current.get(), 2, scope.generation) ||
      !bindUnsigned(current.get(), 3, folder.uidValidity) || !bindText(current.get(), 4, folder.serverIdentity) ||
      sqlite3_step(current.get()) != SQLITE_ROW)
    return failed;
  // Only a tagged, complete FETCH authorizes absence. A local edit made
  // during the round trip wins over either a replacement or a removal.
  for (auto it = before.cbegin(); it != before.cend(); ++it) {
    const auto found = confirmed.constFind(it.key());
    const bool gone = found == confirmed.cend();
    if (!gone && found.value() == it.value())
      continue;
    const auto id = messageIdFor(scope.profileId, folder.folderId, folder.uidValidity, it.key());
    Statement change;
    if (!change.prepare(db, gone ? "DELETE FROM messages WHERE message_id=? AND binding_generation=? AND flags=?"
                                 : "UPDATE messages SET flags=?4 WHERE message_id=?1 AND binding_generation=?2 AND flags=?3") ||
        !bindText(change.get(), 1, id) || !bindUnsigned(change.get(), 2, scope.generation) ||
        !bindUnsigned(change.get(), 3, it.value()) ||
        (!gone && !bindUnsigned(change.get(), 4, found.value())) ||
        sqlite3_step(change.get()) != SQLITE_DONE)
      return failed;
    if (gone || !sqlite3_changes(db))
      continue;
    constexpr auto junkBits = imapMessageFlagJunk | imapMessageFlagNotJunk;
    if ((found.value() ^ it.value()) & junkBits) {
      if (found.value() & junkBits) {
        if (!setJunkState(db, id, found.value() & imapMessageFlagJunk))
          return failed;
      } else {
        Statement clear;
        if (!clear.prepare(db, "DELETE FROM message_keywords WHERE message_id=? "
                               "AND lower(keyword) IN ('$junk','$notjunk')") ||
            !bindText(clear.get(), 1, id) || sqlite3_step(clear.get()) != SQLITE_DONE)
          return failed;
      }
    }
  }
  if ((cancelled && cancelled()) || !commit(db))
    return failed;
  return {};
}

StorageResult EmailStorage::applyMessageFlags(
    const ProfileScope &scope, const QVector<MessageSource> &confirmed,
    MessageFlagChange change) {
  QMutexLocker lock(&impl_->mutex);
  if (confirmed.isEmpty() || confirmed.size() > maximumFlagTargets)
    return {StorageError::InvalidValue, QStringLiteral("invalid-message-selection")};
  Database database;
  QString adapter;
  if (const auto opened = impl_->openBoundProfile(scope, database, &adapter); !opened.ok())
    return opened;
  auto *db = database.get();
  const bool native = !EmailIdentity::usesSmtp(adapter);
  const StorageResult failed{StorageError::StorageFailure, QStringLiteral("flag-update-failed")};
  if (!begin(db))
    return failed;
  QStringList ids;
  for (const auto &source : confirmed)
    ids.append(source.messageId);
  const auto current = resolveMessageSources(db, scope, confirmed.first().folderId, ids, native);
  if (!current.ok() || current.messages != confirmed)
    return {StorageError::Conflict, QStringLiteral("message-changed")};

  // A single provider message can be cached under multiple labels. IMAP
  // UIDs, in contrast, are local to one folder and its UIDVALIDITY.
  const auto mask = change.seen ? imapMessageFlagSeen : imapMessageFlagFlagged;
  QByteArray sql = "UPDATE messages SET flags=(flags & ~?1) | ?2 "
                   "WHERE binding_generation=?3 AND (flags & ?1)<>?2 AND ";
  sql += native ? "native_id IN (?" : "message_id IN (?";
  sql += QByteArray(",?").repeated(confirmed.size() - 1);
  sql += ") RETURNING folder_id";
  Statement update;
  if (!update.prepare(db, sql.constData()) || !bindUnsigned(update.get(), 1, mask) ||
      !bindUnsigned(update.get(), 2, change.value ? mask : 0) ||
      !bindUnsigned(update.get(), 3, scope.generation))
    return failed;
  int index = 4;
  for (const auto &source : confirmed) {
    if (!bindText(update.get(), index++, native ? source.nativeId : source.messageId))
      return failed;
  }
  QHash<QString, int> changes;
  int step;
  while ((step = sqlite3_step(update.get())) == SQLITE_ROW)
    ++changes[readTextColumn(update.get(), 0)];
  if (step != SQLITE_DONE)
    return failed;

  if (change.seen) {
    // Keep unknown counts unknown. A repeated assignment has no delta.
    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
      Statement counts;
      if (!counts.prepare(db, "UPDATE folders SET unread_count=CASE "
              "WHEN unread_count+?1 BETWEEN 0 AND coalesce(message_count,9223372036854775807) "
              "THEN unread_count+?1 ELSE NULL END "
              "WHERE folder_id=?2 AND binding_generation=?3") ||
          sqlite3_bind_int(counts.get(), 1, change.value ? -it.value() : it.value()) != SQLITE_OK ||
          !bindText(counts.get(), 2, it.key()) || !bindUnsigned(counts.get(), 3, scope.generation) ||
          sqlite3_step(counts.get()) != SQLITE_DONE || sqlite3_changes(db) != 1)
        return failed;
    }
  }
  if (impl_->injectFailure(u"flags-before-commit") || !commit(db))
    return failed;
  return {};
}

void EmailStorage::clearVisibleMessage() {
  QMutexLocker lock(&impl_->mutex);
  impl_->visible = {};
}

bool EmailStorage::setVisibleMessage(const ProfileScope &scope, const QString &folderId,
                                     const QString &messageId) {
  QMutexLocker lock(&impl_->mutex);
  impl_->visible = {};
  Database database;
  Statement source;
  if (!validUuid(messageId) || !validUuid(folderId) ||
      !impl_->openBoundProfile(scope, database, nullptr, true).ok() ||
      !source.prepare(database.get(), "SELECT native_id FROM messages WHERE message_id=? "
                                      "AND folder_id=? AND binding_generation=?") ||
      !bindText(source.get(), 1, messageId) || !bindText(source.get(), 2, folderId) ||
      !bindUnsigned(source.get(), 3, scope.generation) || sqlite3_step(source.get()) != SQLITE_ROW)
    return false;
  impl_->visible = {scope, messageId, readTextColumn(source.get(), 0)};
  return true;
}

NotificationMessages EmailStorage::notificationMessages(
    const ProfileScope &scope, const QStringList &ids) const {
  QMutexLocker lock(&impl_->mutex);
  if (ids.isEmpty() || ids.size() > maximumImapFolders * 50 ||
      !std::ranges::all_of(ids, [](const QString &id) { return validUuid(id); }))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-notification-selection")}};

  Database database;
  QString adapter;
  if (auto opened = impl_->openBoundProfile(scope, database, &adapter, true); !opened.ok())
    return {opened};
  Statement policy;
  if (!policy.prepare(impl_->catalog.get(),
          "SELECT s.preview FROM sync_settings s JOIN profiles p USING(profile_id) "
          "JOIN app_preferences a ON a.singleton=1 WHERE p.profile_id=? AND "
          "p.background_enabled=1 AND a.background_enabled=1 AND s.notifications_enabled=1 "
          "AND s.interval_minutes IN (5,15,30,60)") ||
      !bindText(policy.get(), 1, scope.profileId))
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())}};
  const auto step = sqlite3_step(policy.get());
  if (step != SQLITE_ROW && step != SQLITE_DONE)
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())}};
  const auto preview = step == SQLITE_ROW ? readTextColumn(policy.get(), 0) : QString{};
  if (!validPreview(preview))
    return {{StorageError::Conflict, QStringLiteral("notifications-not-granted")}};

  auto *db = database.get();
  const auto now = scheduleNowMs();
  if (!alertsAllowedNow(db, now))
    return {};

  // Every action needs exactly one eligible destination.
  Statement folders;
  if (!folders.prepare(db, "SELECT server_name,special_use FROM folders "
                           "WHERE selectable=1 AND binding_generation=?") ||
      !bindUnsigned(folders.get(), 1, scope.generation))
    return {{StorageError::StorageFailure, sqliteDetail(db)}};
  QString archive;
  int archives = 0, trashFolders = 0;
  int folderStep = SQLITE_ROW;
  while ((folderStep = sqlite3_step(folders.get())) == SQLITE_ROW) {
    const auto role = Organization::role(adapter, readTextColumn(folders.get(), 0),
                                        readTextColumn(folders.get(), 1));
    if (Organization::allows(u"archive", u"inbox", role)) {
      archive = role;
      ++archives;
    }
    if (Organization::allows(u"trash", u"inbox", role))
      ++trashFolders;
  }
  if (folderStep != SQLITE_DONE)
    return {{StorageError::StorageFailure, sqliteDetail(db)}};

  const auto &reader = impl_->visible;
  const bool focused = reader.scope.profileId == scope.profileId &&
      reader.scope.bindingReceipt == scope.bindingReceipt && reader.scope.generation == scope.generation;
  // CASE keeps private fields out of the result and avoids a body lookup
  // unless the user explicitly requested a cached-text preview.
  constexpr auto excluded = imapMessageFlagSeen | imapMessageFlagDeleted |
                            imapMessageFlagJunk | imapMessageFlagDraft;
  Statement row;
  if (!row.prepare(db,
          "SELECT m.folder_id,m.internal_date_utc_ms,f.server_name,f.special_use,"
          "CASE WHEN ?3<>'count' THEN substr(m.sender,1,256) END,"
          "CASE WHEN ?3 IN ('subject','message') THEN substr(m.subject,1,256) END,"
          "CASE WHEN ?3='message' THEN (SELECT substr(plain_text,1,160) FROM message_text "
          "WHERE message_id=m.message_id) END "
          "FROM messages m JOIN folders f ON f.folder_id=m.folder_id "
          "AND m.binding_generation=f.binding_generation "
          "WHERE m.binding_generation=?1 AND (m.flags & ?2)=0 AND m.message_id=?4 "
          "AND f.muted=0 AND f.selectable=1 AND f.uid_validity>0 AND m.imap_uid>0 "
          "AND m.message_id<>?6 AND (?7='' OR m.native_id<>?7) "
          "AND (f.special_use='inbox' OR (f.special_use='none' AND f.included_in_inbox=1)) "
          "AND m.message_id NOT IN (SELECT message_id FROM snoozed_members WHERE until_utc_ms>?5)") ||
      !bindUnsigned(row.get(), 1, scope.generation) ||
      !bindUnsigned(row.get(), 2, excluded) || !bindText(row.get(), 3, preview) ||
      sqlite3_bind_int64(row.get(), 5, now) != SQLITE_OK ||
      !bindText(row.get(), 6, focused ? reader.id : QString{}) ||
      !bindText(row.get(), 7, focused ? reader.nativeId : QString{}))
    return {{StorageError::StorageFailure, sqliteDetail(db)}};

  NotificationMessages result;
  result.textPreview = preview == u"message";
  QSet<QString> visited;
  for (const auto &id : ids) {
    if (visited.contains(id))
      continue;
    visited.insert(id);
    if (sqlite3_reset(row.get()) != SQLITE_OK || !bindText(row.get(), 4, id))
      return {{StorageError::StorageFailure, sqliteDetail(db)}};
    const auto found = sqlite3_step(row.get());
    if (found == SQLITE_DONE)
      continue;
    if (found != SQLITE_ROW)
      return {{StorageError::StorageFailure, sqliteDetail(db)}};
    const auto folderId = readTextColumn(row.get(), 0);
    if (!validUuid(folderId))
      return {{StorageError::StorageFailure, QStringLiteral("invalid-notification-folder")}};
    const auto from = Organization::role(adapter, readTextColumn(row.get(), 2),
                                        readTextColumn(row.get(), 3));
    result.messages.append({id, folderId, readTextColumn(row.get(), 4),
                            readTextColumn(row.get(), 5), readTextColumn(row.get(), 6).simplified(),
                            sqlite3_column_int64(row.get(), 1),
                            archives == 1 && Organization::allows(u"archive", from, archive),
                            trashFolders == 1 && Organization::allows(u"trash", from, u"trash")});
  }
  std::ranges::sort(result.messages, [](const auto &a, const auto &b) {
    return a.receivedUtcMs == b.receivedUtcMs ? a.messageId < b.messageId
                                              : a.receivedUtcMs > b.receivedUtcMs;
  });
  return result;
}

MessageReadResult EmailStorage::readMessage(
    const ProfileScope &scope, QStringView folderId, QStringView messageId) const {
  QMutexLocker lock(&impl_->mutex);
  if (!validUuid(folderId) || !validUuid(messageId))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-message")}};
  Database database;
  if (auto opened = impl_->openBoundProfile(scope, database); !opened.ok())
    return {opened};
  Statement row;
  if (!row.prepare(database.get(),
          "SELECT f.server_name,f.uid_validity,m.imap_uid,m.rfc_size,m.native_id,"
          "t.plain_text,t.html_text,t.attachment_info,h.recipients_to,h.recipients_cc,h.reply_to,"
          "h.thread_refs,m.sender,m.subject,m.rfc_message_id,m.internal_date_utc_ms,f.special_use,t.links_json "
          "FROM messages m JOIN folders f ON m.folder_id=f.folder_id "
          "AND m.binding_generation=f.binding_generation "
          "LEFT JOIN message_text t ON m.message_id=t.message_id "
          "LEFT JOIN message_reply_headers h ON m.message_id=h.message_id "
          "WHERE m.binding_generation=? AND m.folder_id=? AND m.message_id=? "
          "AND f.selectable=1 AND f.uid_validity>0 AND m.imap_uid>0") ||
      !bindUnsigned(row.get(), 1, scope.generation) ||
      !bindText(row.get(), 2, folderId) || !bindText(row.get(), 3, messageId))
    return {{StorageError::StorageFailure, sqliteDetail(database.get())}};
  const auto step = sqlite3_step(row.get());
  if (step == SQLITE_DONE)
    return {{StorageError::NotFound, QStringLiteral("message-not-found")}};
  if (step != SQLITE_ROW)
    return {{StorageError::StorageFailure, sqliteDetail(database.get())}};
  MessageReadResult result;
  result.source = {messageId.toString(), folderId.toString(),
                   readTextColumn(row.get(), 0), readUnsignedColumn(row.get(), 1),
                   readUnsignedColumn(row.get(), 2), readUnsignedColumn(row.get(), 3),
                   readTextColumn(row.get(), 4)};
  if (result.source.serverIdentity.isEmpty() ||
      !validSingleLine(result.source.serverIdentity, maximumImapFolderIdentity) ||
      !validSingleLine(result.source.nativeId, 1024) ||
      result.source.rfcSize > maximumImapRfcSize)
    return {{StorageError::StorageFailure, QStringLiteral("invalid-message-source")}};
  if (sqlite3_column_type(row.get(), 8) == SQLITE_TEXT) {
    ReplyHeaders h;
    const auto sender = readTextColumn(row.get(), 12);
    const auto subject = readTextColumn(row.get(), 13);
    const auto rfcId = readTextColumn(row.get(), 14);
    if (decodeStringList(readTextColumn(row.get(), 8), h.to, maximumImapRecipientCount) &&
        decodeStringList(readTextColumn(row.get(), 9), h.cc, maximumImapRecipientCount) &&
        decodeStringList(readTextColumn(row.get(), 10), h.replyTo, maximumImapRecipientCount) &&
        decodeStringList(readTextColumn(row.get(), 11), h.references, 32) &&
        validReplyHeaders(h) && validSingleLine(sender, maximumImapAddress) &&
        validSingleLine(subject, maximumImapHeader)) {
      result.replyHeaders = {
          {QStringLiteral("sender"), sender}, {QStringLiteral("to"), h.to},
          {QStringLiteral("cc"), h.cc}, {QStringLiteral("replyTo"), h.replyTo},
          {QStringLiteral("references"), h.references}, {QStringLiteral("subject"), subject},
          {QStringLiteral("messageId"), validSingleLine(rfcId, maximumImapHeader) ? rfcId : QString{}},
          {QStringLiteral("receivedAtUtcMs"), sqlite3_column_int64(row.get(), 15)},
          {QStringLiteral("sent"), readTextColumn(row.get(), 16) == u"sent"}};
    }
  }
  if (sqlite3_column_type(row.get(), 5) == SQLITE_TEXT &&
      sqlite3_column_bytes(row.get(), 5) <= maximumPlainBodyBytes) {
    const auto text = readTextColumn(row.get(), 5);
    if (validBoundedText(text, maximumPlainBodyBytes, true) &&
        text.toUtf8().size() <= maximumPlainBodyBytes)
      result.cachedText = text;
    if (result.cachedText && sqlite3_column_type(row.get(), 6) == SQLITE_TEXT &&
        sqlite3_column_bytes(row.get(), 6) <= maximumHtmlBodyBytes) {
      const auto html = readTextColumn(row.get(), 6);
      if (validBoundedText(html, maximumHtmlBodyBytes, true) &&
          html.toUtf8().size() <= maximumHtmlBodyBytes)
        result.cachedHtml = html;
    }
    if (result.cachedText && sqlite3_column_type(row.get(), 17) == SQLITE_TEXT &&
        sqlite3_column_bytes(row.get(), 17) <= 65536) {
      const auto links = readTextColumn(row.get(), 17);
      if (!links.isEmpty() && !reviewLinks(links).isEmpty())
        result.cachedLinksJson = links;
    }
    // An older copy remains readable offline until the user checks for files.
    if (result.cachedText && sqlite3_column_type(row.get(), 7) == SQLITE_TEXT &&
        sqlite3_column_bytes(row.get(), 7) <= 16384) {
      const auto info = QJsonDocument::fromJson(readTextColumn(row.get(), 7).toUtf8()).object();
      const auto files = info.value(QStringLiteral("parts"));
      const auto more = info.value(QStringLiteral("more"));
      const auto state = info.value(QStringLiteral("state")).toString();
      const auto parts = parseParts(files.toArray().toVariantList());
      if (files.isArray() && parts && more.isBool() &&
          (state == u"loaded" || ((state == u"no-plain-text" || state == u"too-large") &&
                                  text.isEmpty() && !parts->isEmpty()))) {
        result.cachedState = state;
        result.attachments = *parts;
        result.moreAttachments = more.toBool();
      }
    }
  }
  return result;
}

StorageResult EmailStorage::cacheMessageText(
    const ProfileScope &scope, const MessageSource &source, QStringView text,
    QStringView html, const QList<ReceivedPart> &attachments, bool moreAttachments, QStringView state,
    const QString &linksJson) {
  if (!linksJson.isEmpty() && (state != u"loaded" || !validBoundedText(linksJson, 65536) ||
                               linksJson.toUtf8().size() > 65536 || reviewLinks(linksJson).isEmpty()))
    return {StorageError::InvalidValue, QStringLiteral("invalid-message-links")};
  QMutexLocker lock(&impl_->mutex);
  if (attachments.size() > EmailAttachment::maxFiles ||
      (state != u"loaded" && ((state != u"no-plain-text" && state != u"too-large") ||
                               !text.isEmpty() || attachments.isEmpty())))
    return {StorageError::InvalidValue, QStringLiteral("invalid-message-inventory")};
  const auto parts = partList(attachments);
  const auto inventory = QJsonDocument(QJsonObject{
      {QStringLiteral("parts"), QJsonArray::fromVariantList(parts)},
      {QStringLiteral("more"), moreAttachments},
      {QStringLiteral("state"), state.toString()}}).toJson(QJsonDocument::Compact);
  if (!parseParts(parts) || inventory.size() > 16384)
    return {StorageError::InvalidValue, QStringLiteral("invalid-message-inventory")};
  if (!validUuid(source.folderId) || !validUuid(source.messageId) ||
      !source.uid || !source.uidValidity ||
      !validBoundedText(text, maximumPlainBodyBytes, true) ||
      text.toString().toUtf8().size() > maximumPlainBodyBytes ||
      !validBoundedText(html, maximumHtmlBodyBytes, true) ||
      html.toString().toUtf8().size() > maximumHtmlBodyBytes ||
      (!html.isEmpty() && text.isEmpty()))
    return {StorageError::InvalidValue, QStringLiteral("invalid-message-text")};
  Database database;
  if (auto opened = impl_->openBoundProfile(scope, database); !opened.ok())
    return opened;
  // The server may have removed the folder or reused a UID during the fetch.
  // Recheck the exact source in the same statement that writes the cache.
  Statement save;
  if (!save.prepare(database.get(),
          "INSERT OR REPLACE INTO message_text(message_id,plain_text,html_text,attachment_info,links_json) "
          "SELECT m.message_id,?,?,?,? FROM messages m JOIN folders f "
          "ON m.folder_id=f.folder_id AND m.binding_generation=f.binding_generation "
          "WHERE m.binding_generation=? AND m.folder_id=? AND m.message_id=? "
          "AND f.server_name=? AND f.selectable=1 AND f.uid_validity=? "
          "AND m.imap_uid=? AND m.rfc_size=? AND m.native_id=?") ||
      !bindText(save.get(), 1, text) ||
      !bindText(save.get(), 2, html) ||
      !bindText(save.get(), 3, QString::fromUtf8(inventory)) ||
      !bindText(save.get(), 4, linksJson) ||
      !bindUnsigned(save.get(), 5, scope.generation) ||
      !bindText(save.get(), 6, source.folderId) ||
      !bindText(save.get(), 7, source.messageId) ||
      !bindText(save.get(), 8, source.serverIdentity) ||
      !bindUnsigned(save.get(), 9, source.uidValidity) ||
      !bindUnsigned(save.get(), 10, source.uid) ||
      !bindUnsigned(save.get(), 11, source.rfcSize) ||
      !bindText(save.get(), 12, source.nativeId) ||
      sqlite3_step(save.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, sqliteDetail(database.get())};
  if (sqlite3_changes(database.get()) != 1)
    return {StorageError::Conflict, QStringLiteral("message-changed")};
  return {};
}

StorageResult EmailStorage::setInboxFolder(
    QStringView profileId, QStringView bindingReceipt, quint64 bindingGeneration,
    QStringView folderId, bool included) {
  QMutexLocker lock(&impl_->mutex);
  if (const auto state = impl_->ensureMutable(); !state.ok())
    return state;
  if (!validUuid(profileId) || !validUuid(bindingReceipt) ||
      !validUuid(folderId) || !bindingGeneration)
    return {StorageError::InvalidValue, QStringLiteral("invalid-folder")};
  if (const auto active = impl_->ensureProfileActive(
          profileId, bindingReceipt, bindingGeneration); !active.ok())
    return active;
  Database database;
  QString error;
  if (impl_->openProfile(profileId, database, false, error) != ProfileStorageHealth::Ready)
    return {StorageError::ProfileUnavailable, error};
  Statement update;
  if (!update.prepare(database.get(),
        "UPDATE folders SET arrival_mark=CASE WHEN included_in_inbox<>?1 THEN -1 "
        "ELSE arrival_mark END,included_in_inbox=?1 WHERE folder_id=?2 AND "
        "binding_generation=? AND selectable=1 AND special_use='none'") ||
      sqlite3_bind_int(update.get(), 1, included) != SQLITE_OK ||
      !bindText(update.get(), 2, folderId) ||
      !bindUnsigned(update.get(), 3, bindingGeneration) ||
      sqlite3_step(update.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, sqliteDetail(database.get())};
  if (sqlite3_changes(database.get()) != 1)
    return {StorageError::NotFound, QStringLiteral("folder-unavailable")};
  return {};
}

namespace {

StorageResult readMailboxEnvelope(sqlite3_stmt *row, ImapMessageEnvelope &message,
                                  bool includeFolder) {
  const StorageResult invalid{StorageError::StorageFailure,
                              QStringLiteral("imap-message-state-invalid")};
  message.messageId = readTextColumn(row, 0);
  message.uid = readUnsignedColumn(row, 1);
  message.modSequence = readUnsignedColumn(row, 2);
  message.internalDateUtcMs = sqlite3_column_int64(row, 3);
  message.rfcSize = readUnsignedColumn(row, 4);
  message.rfcMessageId = readTextColumn(row, 5);
  message.threadId = readTextColumn(row, 6);
  message.sender = readTextColumn(row, 7);
  if (!decodeStringList(readTextColumn(row, 8), message.recipients,
                        maximumImapRecipientCount))
    return invalid;
  message.subject = readTextColumn(row, 9);
  const auto flags = sqlite3_column_int64(row, 10);
  if (flags < 0 || flags > std::numeric_limits<quint32>::max())
    return invalid;
  message.systemFlags = static_cast<quint32>(flags);
  if (includeFolder) {
    message.sourceFolderId = readTextColumn(row, 11);
    if (!validUuid(message.sourceFolderId))
      return invalid;
  }
  auto *db = sqlite3_db_handle(row);
  Statement keywords;
  if (!keywords.prepare(db, "SELECT keyword FROM message_keywords WHERE message_id=? "
                            "ORDER BY keyword COLLATE BINARY") ||
      !bindText(keywords.get(), 1, message.messageId))
    return {StorageError::StorageFailure, sqliteDetail(db)};
  int step;
  while ((step = sqlite3_step(keywords.get())) == SQLITE_ROW) {
    if (message.keywords.size() >= maximumImapKeywordsPerMessage)
      return {StorageError::StorageFailure, QStringLiteral("imap-keyword-bound-exceeded")};
    message.keywords.push_back(readTextColumn(keywords.get(), 0));
  }
  if (step != SQLITE_DONE || !validImapEnvelope(message))
    return invalid;
  return {};
}

} // namespace

ImapMessageQueryResult EmailStorage::queryImapMessages(
    QStringView profileId, QStringView bindingReceipt,
    const quint64 bindingGeneration, QStringView folderId,
    const qsizetype limit, qint64 beforeUtcMs, QStringView beforeMessageId,
    QStringView unifiedRole, bool nativeIds) const {
  QMutexLocker lock(&impl_->mutex);
  ImapMessageQueryResult result;
  const auto mutableState = impl_->ensureMutable();
  if (!mutableState.ok()) {
    result.error = mutableState.error;
    result.detail = mutableState.detail;
    return result;
  }
  if (!validUuid(profileId) || !validUuid(bindingReceipt) ||
      bindingGeneration == 0 ||
      bindingGeneration > std::numeric_limits<quint32>::max() ||
      (unifiedRole.isEmpty() ? !validUuid(folderId)
                             : (!folderId.isEmpty() || (unifiedRole != u"inbox" &&
                                unifiedRole != u"sent" && unifiedRole != u"trash" &&
                                unifiedRole != u"junk" && unifiedRole != u"snoozed"))) ||
      beforeUtcMs < 0 || (beforeMessageId.isEmpty() ? beforeUtcMs != 0
                                                    : !validUuid(beforeMessageId)) ||
      limit <= 0 ||
      limit > maximumImapMessagesPerQuery) {
    result.error = StorageError::InvalidValue;
    result.detail = QStringLiteral("invalid-imap-message-query");
    return result;
  }
  const auto active = impl_->ensureProfileActive(
      profileId, bindingReceipt, bindingGeneration, nullptr, true);
  if (!active.ok()) {
    result.error = active.error;
    result.detail = active.detail;
    return result;
  }
  Database database;
  QString error;
  if (impl_->openProfile(profileId, database, false, error) !=
      ProfileStorageHealth::Ready) {
    result.error = StorageError::ProfileUnavailable;
    result.detail = error;
    return result;
  }
  const bool snoozed = unifiedRole == u"snoozed";
  bool hideSnoozed = unifiedRole == u"inbox";
  if (unifiedRole.isEmpty()) {
    Statement folder;
    if (!folder.prepare(
            database.get(),
            "SELECT special_use='inbox' OR (special_use='none' AND included_in_inbox=1) "
            "FROM folders WHERE folder_id=? AND binding_generation=? AND selectable=1") ||
        !bindText(folder.get(), 1, folderId) ||
        !bindUnsigned(folder.get(), 2, bindingGeneration)) {
      result.error = StorageError::StorageFailure;
      result.detail = sqliteDetail(database.get());
      return result;
    }
    const auto folderStep = sqlite3_step(folder.get());
    if (folderStep == SQLITE_DONE) {
      result.error = StorageError::NotFound;
      result.detail = QStringLiteral("imap-folder-not-found");
      return result;
    }
    if (folderStep != SQLITE_ROW) {
      result.error = StorageError::StorageFailure;
      result.detail = sqliteDetail(database.get());
      return result;
    }
    hideSnoozed = sqlite3_column_int(folder.get(), 0) != 0;
  }
  // Filter memberships before seeking. A native message may have several
  // labels in one account. Keep classified copies out of combined inboxes.
  // IMAP uses physical folder membership. A server can retain $Junk on a
  // MOVE back to Inbox. That flag still suppresses alerts, but must not
  // make the restored message disappear from both combined mailboxes.
  const auto excludedInboxFlags = nativeIds ? imapMessageFlagJunk : 0;
  QByteArray sql =
      "SELECT message_id,imap_uid,mod_sequence,internal_date_utc_ms,"
      "rfc_size,rfc_message_id,thread_id,sender,recipients,subject,flags,folder_id";
  if (snoozed) {
    sql += ",until_utc_ms FROM message_snoozes s CROSS JOIN messages m USING(message_id) "
           "WHERE s.binding_generation=?2 AND s.until_utc_ms>?7 "
           "AND EXISTS(SELECT 1 FROM folders f WHERE f.folder_id=m.folder_id "
           "AND f.binding_generation=?2 AND f.selectable=1) ";
  } else if (unifiedRole.isEmpty()) {
    sql += " FROM messages WHERE folder_id=?1 AND binding_generation=?2 ";
  } else {
    sql += " FROM (SELECT m.*";
    if (nativeIds)
      sql += ",row_number() OVER(PARTITION BY m.imap_uid ORDER BY "
             "(f.special_use=?1) DESC,m.message_id) AS occurrence";
    sql += " FROM messages m JOIN folders f ON f.folder_id=m.folder_id AND "
           "f.binding_generation=m.binding_generation WHERE f.selectable=1 "
           "AND m.binding_generation=?2 AND (f.special_use=?1 OR (?1='inbox' AND "
           "f.special_use='none' AND f.included_in_inbox=1)) "
           "AND (?1<>'inbox' OR (m.flags & ?6)=0)) WHERE ";
    sql += nativeIds ? "occurrence=1 " : "1 ";
  }
  if (hideSnoozed)
    sql += "AND message_id NOT IN (SELECT message_id FROM snoozed_members WHERE until_utc_ms>?7) ";
  sql += "AND (?3='' OR internal_date_utc_ms<?4 OR "
         "(internal_date_utc_ms=?4 AND message_id>?3)) "
         "ORDER BY internal_date_utc_ms DESC,message_id COLLATE BINARY LIMIT ?5";
  Statement messages;
  if (!messages.prepare(database.get(), sql.constData()) ||
      !bindText(messages.get(), 1, unifiedRole.isEmpty() ? folderId : unifiedRole) ||
      !bindUnsigned(messages.get(), 2, bindingGeneration) ||
      !bindText(messages.get(), 3, beforeMessageId) ||
      sqlite3_bind_int64(messages.get(), 4, beforeUtcMs) != SQLITE_OK ||
      sqlite3_bind_int64(messages.get(), 5, limit) != SQLITE_OK ||
      (!unifiedRole.isEmpty() && !snoozed && !bindUnsigned(messages.get(), 6, excludedInboxFlags)) ||
      ((snoozed || hideSnoozed) && sqlite3_bind_int64(messages.get(), 7, scheduleNowMs()) != SQLITE_OK)) {
    result.error = StorageError::StorageFailure;
    result.detail = sqliteDetail(database.get());
    return result;
  }
  int step = SQLITE_ROW;
  while ((step = sqlite3_step(messages.get())) == SQLITE_ROW) {
    ImapMessageEnvelope message;
    if (auto read = readMailboxEnvelope(messages.get(), message, !unifiedRole.isEmpty());
        !read.ok())
      return {read};
    if (snoozed)
      message.snoozedUntilUtcMs = sqlite3_column_int64(messages.get(), 12);
    result.messages.push_back(std::move(message));
  }
  if (step != SQLITE_DONE) {
    result.messages.clear();
    result.error = StorageError::StorageFailure;
    result.detail = sqliteDetail(database.get());
  }
  return result;
}

namespace {

struct ConversationLink {
  QString id;
  QString native;
  QString thread;
  QString rfc;
  QString parent;
  qint64 date = 0;
};

QString messageReference(QString value, bool jmap) {
  if (jmap && !value.startsWith(u'<'))
    value = u'<' + value + u'>';
  return EmailThread::validId(value) ? value : QString{};
}

} // namespace

ConversationResult EmailStorage::conversations(const ProfileScope &scope,
                                               const QStringList &anchors) const {
  if (anchors.isEmpty() || anchors.size() > 200 || !validOpaqueIdList(anchors))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-conversation-page")}};
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  if (const auto open = impl_->openBoundProfile(scope, database, &adapter, true); !open.ok())
    return {open};
  Statement setting;
  if (!setting.prepare(impl_->catalog.get(),
        "SELECT coalesce(p.conversation_view,a.conversation_view),a.message_list_density FROM profiles p "
        "CROSS JOIN app_preferences a WHERE p.profile_id=? AND a.singleton=1") ||
      !bindText(setting.get(), 1, scope.profileId) || sqlite3_step(setting.get()) != SQLITE_ROW)
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())}};
  if (sqlite3_column_int(setting.get(), 0) != 1)
    return {};

  auto *db = database.get();
  const auto failed = [&] {
    return ConversationResult{{StorageError::StorageFailure, sqliteDetail(db)}};
  };
  const bool api = !EmailIdentity::usesSmtp(adapter);
  const bool jmap = adapter == u"fastmail-jmap-mail";
  constexpr auto excluded = imapMessageFlagDraft | imapMessageFlagDeleted | imapMessageFlagJunk;
  QByteArray eligible =
      " JOIN folders f ON f.folder_id=m.folder_id AND f.binding_generation=m.binding_generation "
      "WHERE m.binding_generation=?1 AND f.selectable=1 AND (m.flags & ?2)=0 "
      "AND m.message_id NOT IN (SELECT message_id FROM snoozed_members WHERE until_utc_ms>?5) "
      "AND f.special_use IN ('inbox','sent','archive','none') AND ";
  if (adapter == u"gmail-api")
    eligible += "(f.server_name IN ('INBOX','SENT','hyprshelld_archive') "
                "OR f.server_name GLOB 'Label_*') AND ";
  const QByteArray links =
      "SELECT m.message_id,m.native_id,m.thread_id,m.rfc_message_id,h.thread_refs,"
      "m.internal_date_utc_ms FROM messages m "
      "LEFT JOIN message_reply_headers h ON h.message_id=m.message_id" + eligible;
  const auto now = scheduleNowMs();
  const auto prepare = [&](Statement &query, const QByteArray &sql) {
    return query.prepare(db, sql.constData()) &&
           bindUnsigned(query.get(), 1, scope.generation) &&
           bindUnsigned(query.get(), 2, excluded) &&
           sqlite3_bind_int64(query.get(), 5, now) == SQLITE_OK;
  };
  Statement anchor, relative, replies, peers;
  if (!prepare(anchor, links + "m.message_id=?3") ||
      !prepare(relative, links + "m.rfc_message_id IN (?3,?4) LIMIT 2") ||
      !prepare(replies, "SELECT m.rfc_message_id FROM message_reply_headers h "
                       "CROSS JOIN messages m ON m.message_id=h.message_id" + eligible +
                       "CASE WHEN json_valid(h.thread_refs) THEN "
                       "json_extract(h.thread_refs,'$[#-1]') END=?3") ||
      !prepare(peers, links + "m.thread_id<>'' AND m.thread_id=?3 AND m.native_id<>'' "
                              "ORDER BY m.internal_date_utc_ms DESC,m.message_id"))
    return failed();

  const auto readLink = [&](sqlite3_stmt *row) {
    ConversationLink link;
    link.id = readTextColumn(row, 0);
    link.date = sqlite3_column_int64(row, 5);
    if (api) {
      link.native = readTextColumn(row, 1);
      link.thread = readTextColumn(row, 2);
      if (!link.thread.isEmpty()) {
        if (link.native.isEmpty() || !validSingleLine(link.thread, 1024))
          return ConversationLink{};
        return link;
      }
    }
    link.rfc = messageReference(readTextColumn(row, 3), jmap);
    QStringList ids;
    if (sqlite3_column_type(row, 4) != SQLITE_NULL &&
        (!decodeStringList(readTextColumn(row, 4), ids, 32) ||
         (!ids.isEmpty() && !EmailThread::valid(ids.last(), ids.join(u' ')))))
      return ConversationLink{};
    if (!ids.isEmpty())
      link.parent = ids.last();
    return link;
  };

  // Require one cached owner for every supplied Message-ID. Two replies
  // pointing at the same missing parent must stay separate.
  QHash<QString, ConversationLink> cache;
  constexpr int linkLimit = 2048;
  bool error = false;
  const auto unique = [&](const QString &id) -> ConversationLink {
    if (id.isEmpty())
      return {};
    if (const auto it = cache.constFind(id); it != cache.cend())
      return it.value();
    auto *row = relative.get();
    sqlite3_reset(row);
    if (!bindText(row, 3, id) || !bindText(row, 4, jmap ? id.mid(1, id.size() - 2) : id)) {
      error = true;
      return {};
    }
    ConversationLink link;
    auto step = sqlite3_step(row);
    if (step == SQLITE_ROW) {
      link = readLink(row);
      step = sqlite3_step(row);
      if (step == SQLITE_ROW || !link.thread.isEmpty())
        link = {};
    }
    if (step != SQLITE_DONE && step != SQLITE_ROW)
      error = true;
    cache.insert(id, link);
    return link;
  };

  // Walk only the connected part of the reply graph. Never join different
  // native threads, even when their sender-supplied headers are identical.
  const auto rootOf = [&](ConversationLink link) -> QString {
    if (!link.thread.isEmpty())
      return u't' + link.thread;
    QSet<QString> path;
    while (!link.rfc.isEmpty() && path.size() < maximumImapMessagesPerQuery &&
           cache.size() < linkLimit) {
      if (path.contains(link.rfc) || unique(link.rfc).id != link.id)
        return {};
      path.insert(link.rfc);
      const auto parent = unique(link.parent);
      if (parent.id.isEmpty())
        return u'r' + link.rfc;
      link = parent;
    }
    return {};
  };
  QHash<QString, QVector<ConversationLink>> pages;
  QStringList order;
  QSet<QString> represented;
  for (const auto &id : anchors) {
    sqlite3_reset(anchor.get());
    if (!bindText(anchor.get(), 3, id))
      return failed();
    const auto step = sqlite3_step(anchor.get());
    if (step == SQLITE_DONE)
      continue;
    if (step != SQLITE_ROW)
      return failed();
    const auto link = readLink(anchor.get());
    const auto key = rootOf(link);
    if (error)
      return failed();
    if (key.isEmpty())
      continue;
    if (!link.native.isEmpty())
      represented.insert(link.native);
    if (!pages.contains(key))
      order.append(key);
    pages[key].append(link);
  }

  ConversationResult result;
  QHash<QString, qsizetype> selected;
  qsizetype remaining = 100;
  // Bound traversal separately from emitted headers. Long chains, duplicate
  // labels and crowded reply lists must not materialize an entire mailbox.
  int remainingLinks = linkLimit;
  for (const auto &key : order) {
    const auto &page = pages[key];
    const bool native = key.front() == u't';
    QVector<ConversationLink> extra;
    bool truncated = page.size() > 100;
    if (native) {
      sqlite3_reset(peers.get());
      if (!bindText(peers.get(), 3, key.mid(1)))
        return failed();
      int step;
      while ((step = sqlite3_step(peers.get())) == SQLITE_ROW) {
        if (--remainingLinks < 0) {
          truncated = true;
          break;
        }
        const auto link = readLink(peers.get());
        if (link.id.isEmpty() || represented.contains(link.native))
          continue;
        represented.insert(link.native);
        extra.append(link);
        if (extra.size() > remaining || extra.size() + page.size() > 100)
          break;
      }
      if (step != SQLITE_DONE && step != SQLITE_ROW)
        return failed();
    } else {
      QStringList queue{key.mid(1)};
      const auto root = unique(queue.first());
      if (!anchors.contains(root.id))
        extra.append(root);
      for (qsizetype i = 0; i < queue.size(); ++i) {
        const auto parent = queue.at(i);
        sqlite3_reset(replies.get());
        if (!bindText(replies.get(), 3, parent))
          return failed();
        int step;
        while ((step = sqlite3_step(replies.get())) == SQLITE_ROW) {
          if (--remainingLinks < 0) {
            truncated = true;
            break;
          }
          const auto id = messageReference(readTextColumn(replies.get(), 0), jmap);
          const auto child = unique(id);
          if (child.id.isEmpty() || child.parent != parent)
            continue;
          queue.append(id);
          if (!anchors.contains(child.id))
            extra.append(child);
        }
        if (error || (step != SQLITE_DONE && step != SQLITE_ROW))
          return failed();
        if (remainingLinks < 0)
          break;
      }
      std::ranges::sort(extra, [](const auto &a, const auto &b) {
        return a.date == b.date ? a.id < b.id : a.date > b.date;
      });
    }
    const auto count = std::min({remaining, extra.size(), std::max<qsizetype>(0, 100 - page.size())});
    if (page.size() + count < 2)
      continue;
    for (const auto &link : page)
      selected.insert(link.id, result.groups.size());
    for (qsizetype i = 0; i < count; ++i)
      selected.insert(extra[i].id, result.groups.size());
    result.groups.append(Conversation{{}, truncated || count < extra.size(), {}});
    remaining -= count;
  }
  if (selected.isEmpty())
    return {};

  // Drive the join from the small list of IDs. An IN filter lets SQLite
  // choose a full scan over the active generation for larger selections.
  Statement headers;
  if (!headers.prepare(db,
        "SELECT m.message_id,m.imap_uid,m.mod_sequence,m.internal_date_utc_ms,m.rfc_size,"
        "m.rfc_message_id,m.thread_id,m.sender,m.recipients,m.subject,m.flags,m.folder_id "
        "FROM json_each(?) ids CROSS JOIN messages m ON m.message_id=ids.value "
        "WHERE m.binding_generation=? ORDER BY m.internal_date_utc_ms DESC,m.message_id") ||
      !bindText(headers.get(), 1, encodeStringList(selected.keys())) ||
      !bindUnsigned(headers.get(), 2, scope.generation))
    return failed();
  int step;
  while ((step = sqlite3_step(headers.get())) == SQLITE_ROW) {
    ImapMessageEnvelope message;
    if (const auto read = readMailboxEnvelope(headers.get(), message, true); !read.ok())
      return {read};
    result.groups[selected.take(message.messageId)].messages.append(std::move(message));
  }
  if (step != SQLITE_DONE || !selected.isEmpty())
    return failed();

  // The preview belongs to the newest member only. Never substitute an
  // older cached reply or fetch a body just to populate the list.
  if (readTextColumn(setting.get(), 1) == u"comfortable") {
    Statement preview;
    if (!preview.prepare(db, "SELECT substr(plain_text,1,120) FROM message_text WHERE message_id=?"))
      return failed();
    for (auto &group : result.groups) {
      if (group.truncated || group.messages.isEmpty())
        continue;
      sqlite3_reset(preview.get());
      if (!bindText(preview.get(), 1, group.messages.first().messageId))
        return failed();
      const auto state = sqlite3_step(preview.get());
      if (state == SQLITE_ROW) {
        auto text = readTextColumn(preview.get(), 0);
        for (auto &ch : text)
          if (ch.category() == QChar::Other_Control || ch.category() == QChar::Other_Format)
            ch = u' ';
        group.preview = text.simplified();
      } else if (state != SQLITE_DONE) {
        return failed();
      }
    }
  }
  return result;
}

ImapFolderQueryResult EmailStorage::searchFolders(const ProfileScope &scope) const {
  QMutexLocker lock(&impl_->mutex);
  Database database;
  if (const auto open = impl_->openBoundProfile(scope, database, nullptr, true); !open.ok())
    return {open};
  return readFolderInventory(database.get(), scope.generation);
}

std::optional<QVariantMap> EmailStorage::mailboxOptions(const ProfileScope &scope) const {
  using namespace Qt::StringLiterals;
  QMutexLocker lock(&impl_->mutex);
  Database database;
  if (!impl_->openBoundProfile(scope, database, nullptr, true).ok())
    return {};
  auto *db = database.get();
  Statement prefs;
  if (!prefs.prepare(db, "SELECT revision,color_slot,cache_limit,quiet_start,quiet_end,"
                         "(SELECT count(*) FROM message_text JOIN messages USING(message_id) "
                         "WHERE binding_generation=?) FROM mailbox_options WHERE singleton=1") ||
      !bindUnsigned(prefs.get(), 1, scope.generation) || sqlite3_step(prefs.get()) != SQLITE_ROW)
    return {};
  const auto revision = readUnsignedColumn(prefs.get(), 0);
  const auto color = readTextColumn(prefs.get(), 1);
  const int limit = sqlite3_column_int(prefs.get(), 2);
  const int start = sqlite3_column_int(prefs.get(), 3);
  const int end = sqlite3_column_int(prefs.get(), 4);
  const int count = sqlite3_column_int(prefs.get(), 5);
  if (!revision || !MailboxOptions::validColor(color) || !MailboxOptions::validLimit(limit) ||
      !MailboxOptions::validHours(start, end) || count < 0 || count > limit)
    return {};
  const auto inventory = readFolderInventory(db, scope.generation);
  if (!inventory.ok())
    return {};
  QVariantList folders;
  for (const auto &item : inventory.folders) {
    if (!item.folder.selectable)
      continue;
    const auto &name = item.folder.displayPath.isEmpty() ? item.folder.serverIdentity
                                                         : item.folder.displayPath;
    folders.append(QVariantMap{{u"folderId"_s, item.folder.folderId}, {u"name"_s, name},
                               {u"alias"_s, item.localAlias}, {u"muted"_s, item.muted}});
  }
  return QVariantMap{{u"profileId"_s, scope.profileId}, {u"revision"_s, revision},
                     {u"colorSlot"_s, color}, {u"cacheLimit"_s, limit}, {u"cachedCount"_s, count},
                     {u"quietStart"_s, start}, {u"quietEnd"_s, end}, {u"folders"_s, folders}};
}

StorageResult EmailStorage::setMailboxOptions(const ProfileScope &scope, quint64 expectedRevision,
                                              const QVariantMap &options) {
  using namespace Qt::StringLiterals;
  const StorageResult invalid{StorageError::InvalidValue, u"invalid-mailbox-options"_s};
  const auto color = options.value(u"colorSlot"_s);
  const auto limit = options.value(u"cacheLimit"_s);
  const auto start = options.value(u"quietStart"_s);
  const auto end = options.value(u"quietEnd"_s);
  const auto clear = options.value(u"clearCache"_s);
  const auto folders = options.value(u"folders"_s);
  if (!expectedRevision || !validSqliteUnsigned(expectedRevision) ||
      !validSqliteUnsigned(expectedRevision + 1) || options.size() != 6 ||
      color.typeId() != QMetaType::QString || !MailboxOptions::validColor(color.toString()) ||
      limit.typeId() != QMetaType::Int || !MailboxOptions::validLimit(limit.toInt()) ||
      start.typeId() != QMetaType::Int || end.typeId() != QMetaType::Int ||
      !MailboxOptions::validHours(start.toInt(), end.toInt()) || clear.typeId() != QMetaType::Bool ||
      folders.typeId() != QMetaType::QVariantList || folders.toList().size() > maximumImapFolders)
    return invalid;

  QMutexLocker lock(&impl_->mutex);
  Database database;
  if (const auto opened = impl_->openBoundProfile(scope, database); !opened.ok())
    return opened;
  const StorageResult failed{StorageError::StorageFailure, u"mailbox-options-save-failed"_s};
  const StorageResult conflict{StorageError::Conflict, u"mailbox-options-changed"_s};
  auto *db = database.get();
  Statement save;
  if (!begin(db) || !save.prepare(db,
          "UPDATE mailbox_options SET revision=revision+1,color_slot=?,cache_limit=?,"
          "quiet_start=?,quiet_end=? WHERE singleton=1 AND revision=?") ||
      !bindText(save.get(), 1, color.toString()) ||
      sqlite3_bind_int(save.get(), 2, limit.toInt()) != SQLITE_OK ||
      sqlite3_bind_int(save.get(), 3, start.toInt()) != SQLITE_OK ||
      sqlite3_bind_int(save.get(), 4, end.toInt()) != SQLITE_OK ||
      !bindUnsigned(save.get(), 5, expectedRevision) || sqlite3_step(save.get()) != SQLITE_DONE)
    return failed;
  if (sqlite3_changes(db) != 1)
    return conflict;

  Statement update;
  if (!update.prepare(db, "UPDATE folders SET local_alias=?,muted=? WHERE folder_id=? "
                          "AND binding_generation=? AND selectable=1") ||
      !bindUnsigned(update.get(), 4, scope.generation))
    return failed;
  QSet<QString> seen;
  for (const auto &entry : folders.toList()) {
    const auto row = entry.toMap();
    const auto id = row.value(u"folderId"_s);
    const auto alias = row.value(u"alias"_s);
    const auto muted = row.value(u"muted"_s);
    if (entry.typeId() != QMetaType::QVariantMap || row.size() != 3 ||
        id.typeId() != QMetaType::QString || !validUuid(id.toString()) || seen.contains(id.toString()) ||
        alias.typeId() != QMetaType::QString || !MailboxOptions::validAlias(alias.toString()) ||
        muted.typeId() != QMetaType::Bool)
      return invalid;
    seen.insert(id.toString());
    if (sqlite3_reset(update.get()) != SQLITE_OK || !bindText(update.get(), 1, alias.toString()) ||
        sqlite3_bind_int(update.get(), 2, muted.toBool()) != SQLITE_OK ||
        !bindText(update.get(), 3, id.toString()) || sqlite3_step(update.get()) != SQLITE_DONE)
      return failed;
    if (sqlite3_changes(db) != 1)
      return conflict;
  }
  // Apply eviction in the same transaction as the settings. A stale edit or
  // failed commit must never remove cached bodies, HTML or attachment lists.
  Statement trim;
  if (!trim.prepare(db, "DELETE FROM message_text WHERE rowid IN "
                        "(SELECT rowid FROM message_text ORDER BY rowid DESC LIMIT -1 OFFSET ?)") ||
      sqlite3_bind_int(trim.get(), 1, clear.toBool() ? 0 : limit.toInt()) != SQLITE_OK ||
      sqlite3_step(trim.get()) != SQLITE_DONE ||
      impl_->injectFailure(u"mailbox-options-before-commit") || !commit(db))
    return failed;
  return {};
}

std::optional<QVariantList> EmailStorage::smartMailboxes() const {
  using namespace Qt::StringLiterals;
  QMutexLocker lock(&impl_->mutex);
  Statement list;
  if (!impl_->ensureMutable().ok() || !list.prepare(impl_->catalog.get(), R"SQL(
SELECT id,revision,name,profile_id,query FROM smart_mailboxes
WHERE profile_id IS NULL OR profile_id IN (SELECT profile_id FROM profiles WHERE activation_state='active')
ORDER BY name_key
)SQL"))
    return {};
  QVariantList result;
  for (;;) {
    const auto step = sqlite3_step(list.get());
    if (step == SQLITE_DONE)
      return result;
    if (step != SQLITE_ROW || result.size() >= MailSearch::maximumMailboxes ||
        sqlite3_column_bytes(list.get(), 4) > 16384)
      return {};
    const auto id = readTextColumn(list.get(), 0);
    const auto revision = readUnsignedColumn(list.get(), 1);
    const auto name = readTextColumn(list.get(), 2);
    const auto profile = readTextColumn(list.get(), 3);
    const auto fields = QJsonDocument::fromJson(readTextColumn(list.get(), 4).toUtf8()).object().toVariantMap();
    const auto parsed = MailSearch::parse(fields);
    if (!validUuid(id) || !revision || !MailSearch::validName(name) || !parsed ||
        parsed->fields != fields || fields.value(u"profileId"_s).toString() != profile)
      return {};
    result.append(QVariantMap{{u"id"_s, id}, {u"revision"_s, revision},
                               {u"name"_s, name}, {u"query"_s, fields}});
  }
}

StorageResult EmailStorage::saveSmartMailbox(const QString &id, quint64 expectedRevision,
                                             const QString &name, const QVariantMap &query) {
  using namespace Qt::StringLiterals;
  const auto parsed = MailSearch::parse(query);
  if (!validUuid(id) || !MailSearch::validName(name) || !parsed ||
      !validSqliteUnsigned(expectedRevision) || !validSqliteUnsigned(expectedRevision + 1))
    return {StorageError::InvalidValue, u"invalid-mailbox"_s};
  QMutexLocker lock(&impl_->mutex);
  if (const auto status = impl_->ensureMutable(); !status.ok())
    return status;
  auto *db = impl_->catalog.get();
  const StorageResult failed{StorageError::StorageFailure, u"mailbox-save-failed"_s};
  if (!begin(db))
    return failed;
  auto guard = qScopeGuard([&] { rollback(db); });
  const auto key = name.normalized(QString::NormalizationForm_C).toCaseFolded();
  const auto profile = parsed->fields.value(u"profileId"_s).toString();
  Statement check;
  if (!check.prepare(db, R"SQL(
WITH active AS (SELECT profile_id FROM profiles WHERE activation_state='active')
SELECT (SELECT revision FROM smart_mailboxes WHERE id=?1 AND
         (profile_id IS NULL OR profile_id IN active)),
       EXISTS(SELECT 1 FROM smart_mailboxes WHERE name_key=?2 AND id<>?1),
       (SELECT count(*) FROM smart_mailboxes),
       EXISTS(SELECT 1 FROM active WHERE ?3='' OR profile_id=?3)
)SQL") || !bindText(check.get(), 1, id) || !bindText(check.get(), 2, key) ||
      !bindText(check.get(), 3, profile) || sqlite3_step(check.get()) != SQLITE_ROW)
    return failed;
  if (readUnsignedColumn(check.get(), 0) != expectedRevision)
    return {StorageError::Conflict, u"mailbox-conflict"_s};
  if (!sqlite3_column_int(check.get(), 3))
    return {StorageError::ProfileUnavailable, u"mailbox-unavailable"_s};
  if (sqlite3_column_int(check.get(), 1))
    return {StorageError::InvalidValue, u"duplicate-mailbox-name"_s};
  if (!expectedRevision && sqlite3_column_int64(check.get(), 2) >= MailSearch::maximumMailboxes)
    return {StorageError::InvalidValue, u"mailbox-limit"_s};
  const auto json = QJsonDocument::fromVariant(parsed->fields).toJson(QJsonDocument::Compact);
  Statement write;
  if (sqlite3_step(check.get()) != SQLITE_DONE || !write.prepare(db, expectedRevision
          ? "UPDATE smart_mailboxes SET revision=?,name=?,name_key=?,profile_id=NULLIF(?,''),query=? WHERE id=?"
          : "INSERT INTO smart_mailboxes(revision,name,name_key,profile_id,query,id) VALUES(?,?,?,NULLIF(?,''),?,?)") ||
      !bindUnsigned(write.get(), 1, expectedRevision + 1) || !bindText(write.get(), 2, name) ||
      !bindText(write.get(), 3, key) || !bindText(write.get(), 4, profile) ||
      !bindText(write.get(), 5, QString::fromUtf8(json)) || !bindText(write.get(), 6, id) ||
      sqlite3_step(write.get()) != SQLITE_DONE || sqlite3_changes(db) != 1 || !commit(db))
    return failed;
  guard.dismiss();
  return {};
}

StorageResult EmailStorage::deleteSmartMailbox(const QString &id, quint64 expectedRevision) {
  using namespace Qt::StringLiterals;
  QMutexLocker lock(&impl_->mutex);
  if (const auto status = impl_->ensureMutable(); !status.ok())
    return status;
  if (!validUuid(id) || !expectedRevision || !validSqliteUnsigned(expectedRevision))
    return {StorageError::InvalidValue, u"invalid-mailbox"_s};
  Statement remove;
  auto *db = impl_->catalog.get();
  if (!remove.prepare(db, R"SQL(
DELETE FROM smart_mailboxes WHERE id=? AND revision=? AND
  (profile_id IS NULL OR profile_id IN (SELECT profile_id FROM profiles WHERE activation_state='active'))
)SQL") || !bindText(remove.get(), 1, id) || !bindUnsigned(remove.get(), 2, expectedRevision) ||
      sqlite3_step(remove.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, u"mailbox-delete-failed"_s};
  if (!sqlite3_changes(db))
    return {StorageError::Conflict, u"mailbox-conflict"_s};
  return {};
}

std::optional<QVector<EmailProfileBinding>> EmailStorage::activeSearchProfiles() const {
  QMutexLocker lock(&impl_->mutex);
  if (!impl_->ensureMutable().ok())
    return std::nullopt;
  auto profiles = impl_->readBindings();
  if (profiles)
    profiles->removeIf([](const EmailProfileBinding &binding) {
      return binding.activationState != u"active";
    });
  return profiles;
}

namespace {

bool knownAttachments(const QByteArray &inventory) {
  if (inventory.isEmpty() || inventory.size() > 16384)
    return false;
  const auto info = QJsonDocument::fromJson(inventory).object();
  const auto files = info.value(QStringLiteral("parts"));
  const auto more = info.value(QStringLiteral("more"));
  const auto state = info.value(QStringLiteral("state")).toString();
  if (!files.isArray() || !more.isBool() ||
      (state != u"loaded" && state != u"no-plain-text" && state != u"too-large"))
    return false;
  const auto parts = parseParts(files.toArray().toVariantList());
  return parts && (!parts->isEmpty() || more.toBool());
}

QString bodyExcerpt(const QString &body, QStringView foldedTerm) {
  const auto match = body.toCaseFolded().indexOf(foldedTerm);
  if (match < 0)
    return {};
  constexpr qsizetype width = 318;
  const auto margin = (width - foldedTerm.size()) / 2;
  auto start = qMax<qsizetype>(0, qMin(match - margin, body.size() - width));
  auto end = qMin(body.size(), start + width);
  if (body[start].isLowSurrogate())
    ++start;
  if (body[end - 1].isHighSurrogate())
    --end;
  auto snippet = body.sliced(start, end - start);
  for (auto &c : snippet) {
    if (c.isSpace())
      c = u' ';
  }
  if (start)
    snippet.prepend(u'…');
  if (end != body.size())
    snippet.append(u'…');
  return snippet;
}

// SQLite LIKE folds ASCII only. Fold the actual text before matching, since
// Qt's case-insensitive long-string search can skip a UTF-16 surrogate pair.
void mailMatches(sqlite3_context *context, int, sqlite3_value **values) {
  const auto &search = *static_cast<const MessageSearch *>(sqlite3_user_data(context));
  const auto bytes = [&](int column) {
    const auto *data = reinterpret_cast<const char *>(sqlite3_value_text(values[column]));
    return data ? QByteArray::fromRawData(data, sqlite3_value_bytes(values[column]))
                : QByteArray{};
  };
  const auto matches = [&]() {
    if (search.attachments && !knownAttachments(bytes(4)))
      return false;
    const auto sender = QString::fromUtf8(bytes(0)).toCaseFolded();
    const auto subject = QString::fromUtf8(bytes(1)).toCaseFolded();
    if ((!search.sender.isEmpty() && !sender.contains(search.sender)) ||
        (!search.subject.isEmpty() && !subject.contains(search.subject)))
      return false;
    bool found = search.text.isEmpty() || subject.contains(search.text) ||
                 sender.contains(search.text);
    if (!search.recipient.isEmpty() || !found) {
      bool recipient = search.recipient.isEmpty();
      const auto recipients = QJsonDocument::fromJson(bytes(2)).array();
      for (const auto &item : recipients) {
        const auto address = item.toString().toCaseFolded();
        recipient |= address.contains(search.recipient);
        found |= address.contains(search.text);
        if (found && recipient)
          break;
      }
      if (!recipient)
        return false;
    }
    return found || (search.includeBody &&
                     QString::fromUtf8(bytes(3)).toCaseFolded().contains(search.text));
  };
  sqlite3_result_int(context, matches());
}

MessageSearchResult searchPage(sqlite3 *db, quint64 generation, bool native,
                               const MessageSearch &search, qsizetype limit,
                               qint64 beforeUtcMs, QStringView beforeMessageId) {
  auto inventory = readFolderInventory(db, generation);
  if (!inventory.ok())
    return {inventory};
  if (!search.folderId.isEmpty() &&
      std::ranges::none_of(inventory.folders, [&](const auto &entry) {
        return entry.folder.selectable && entry.folder.folderId == search.folderId;
      }))
    return {{StorageError::NotFound, QStringLiteral("search-folder-unavailable")}};

  // A single folder already has the required index order and unique UIDs.
  const QString &folderId = search.folderId.isEmpty() && inventory.folders.size() == 1
                                ? inventory.folders.front().folder.folderId
                                : search.folderId;
  // Filter before deduplicating because the only cached copy can be under a
  // different label. Apply the page boundary after picking one native message.
  const bool deduplicate = native && folderId.isEmpty();
  const bool bodies = search.includeBody && !search.text.isEmpty();
  const bool excluding = !search.exclude.isEmpty();
  const bool excludeBodies = search.includeBody && excluding;
  QByteArray sql = "SELECT id FROM (SELECT m.rowid AS id,m.message_id,m.internal_date_utc_ms";
  if (deduplicate)
    sql += ",row_number() OVER(PARTITION BY m.imap_uid ORDER BY m.internal_date_utc_ms DESC,"
           "(f.special_use='inbox') DESC,m.message_id) AS occurrence";
  sql += " FROM messages m JOIN folders f ON m.folder_id=f.folder_id "
         "AND m.binding_generation=f.binding_generation ";
  if (bodies || search.attachments || excludeBodies)
    sql += "LEFT JOIN message_text t ON t.message_id=m.message_id ";
  sql += "WHERE m.binding_generation=?1 AND m.imap_uid>0 AND f.selectable=1 "
         "AND f.uid_validity>0 AND m.internal_date_utc_ms>=?2 "
         "AND (?3=0 OR m.internal_date_utc_ms<?3) AND (m.flags & ?4)=?5 ";
  if (!folderId.isEmpty())
    sql += "AND m.folder_id=?6 ";
  if (!search.text.isEmpty() || !search.sender.isEmpty() || !search.subject.isEmpty() ||
      !search.recipient.isEmpty() || search.attachments) {
    sql += "AND mail_matches(m.sender,m.subject,m.recipients,";
    sql += bodies ? "t.plain_text," : "NULL,";
    sql += search.attachments ? "t.attachment_info) " : "NULL) ";
  }
  if (excluding) {
    sql += "AND NOT mail_excludes(m.sender,m.subject,m.recipients,";
    sql += excludeBodies ? "t.plain_text,NULL) " : "NULL,NULL) ";
    if (deduplicate) {
      // The only cached body may belong to a different label. Probe its
      // native ID index without collecting the IDs of every excluded row.
      sql += "AND (m.native_id='' OR NOT EXISTS (SELECT 1 FROM messages x "
             "CROSS JOIN folders xf ON x.folder_id=xf.folder_id AND x.binding_generation=xf.binding_generation ";
      if (excludeBodies)
        sql += "LEFT JOIN message_text xt ON xt.message_id=x.message_id ";
      sql += "WHERE x.native_id<>'' AND x.native_id=m.native_id AND x.message_id<>m.message_id "
             "AND x.binding_generation=?1 AND x.imap_uid>0 AND xf.selectable=1 "
             "AND xf.uid_validity>0 AND mail_excludes(x.sender,x.subject,x.recipients,";
      sql += excludeBodies ? "xt.plain_text,NULL)))" : "NULL,NULL)))";
    }
  }
  sql += ") WHERE ";
  if (deduplicate)
    sql += "occurrence=1 AND ";
  sql += "(?7='' OR internal_date_utc_ms<?8 OR "
         "(internal_date_utc_ms=?8 AND message_id>?7)) "
         "ORDER BY internal_date_utc_ms DESC,message_id LIMIT ?9";

  const auto required = search.starred ? imapMessageFlagFlagged : 0;
  const auto mask = required | (search.unread ? imapMessageFlagSeen : 0);
  auto folded = search;
  for (auto *term : {&folded.text, &folded.sender, &folded.subject, &folded.recipient})
    *term = term->toCaseFolded();
  // Run exactly the same Unicode and literal matching for the excluded phrase.
  MessageSearch excluded{.text = search.exclude.toCaseFolded(), .includeBody = search.includeBody};
  Statement page;
  Statement item;
  if (sqlite3_create_function(db, "mail_matches", 5, SQLITE_UTF8 | SQLITE_DIRECTONLY,
                              &folded, mailMatches, nullptr, nullptr) != SQLITE_OK ||
      (excluding && sqlite3_create_function(db, "mail_excludes", 5, SQLITE_UTF8 | SQLITE_DIRECTONLY,
                                             &excluded, mailMatches, nullptr, nullptr) != SQLITE_OK) ||
      !page.prepare(db, sql.constData()) ||
      !bindUnsigned(page.get(), 1, generation) ||
      !bindUnsigned(page.get(), 2, search.fromUtcMs) ||
      !bindUnsigned(page.get(), 3, search.untilUtcMs) ||
      !bindUnsigned(page.get(), 4, mask) || !bindUnsigned(page.get(), 5, required) ||
      (!folderId.isEmpty() && !bindText(page.get(), 6, folderId)) ||
      !bindText(page.get(), 7, beforeMessageId) ||
      !bindUnsigned(page.get(), 8, beforeUtcMs) || !bindUnsigned(page.get(), 9, limit) ||
      !item.prepare(db,
          "SELECT m.message_id,m.imap_uid,m.mod_sequence,m.internal_date_utc_ms,"
          "m.rfc_size,m.rfc_message_id,m.thread_id,m.sender,m.recipients,m.subject,"
          "m.flags,m.folder_id,t.attachment_info,CASE WHEN ?2 THEN t.plain_text END "
          "FROM messages m LEFT JOIN message_text t ON t.message_id=m.message_id "
          "WHERE m.rowid=?1") ||
      sqlite3_bind_int(item.get(), 2, bodies) != SQLITE_OK)
    return {{StorageError::StorageFailure, sqliteDetail(db)}};

  MessageSearchResult result;
  result.folders = std::move(inventory.folders);
  int step;
  while ((step = sqlite3_step(page.get())) == SQLITE_ROW) {
    if (sqlite3_reset(item.get()) != SQLITE_OK ||
        sqlite3_bind_int64(item.get(), 1, sqlite3_column_int64(page.get(), 0)) != SQLITE_OK ||
        sqlite3_step(item.get()) != SQLITE_ROW)
      return {{StorageError::StorageFailure, sqliteDetail(db)}};
    MessageSearchHit hit;
    if (auto read = readMailboxEnvelope(item.get(), hit.message, true); !read.ok())
      return {read};
    hit.hasAttachments = knownAttachments(readTextColumn(item.get(), 12).toUtf8());
    if (bodies && sqlite3_column_type(item.get(), 13) == SQLITE_TEXT &&
        sqlite3_column_bytes(item.get(), 13) <= maximumPlainBodyBytes)
      hit.snippet = bodyExcerpt(readTextColumn(item.get(), 13), folded.text);
    result.hits.append(std::move(hit));
  }
  if (step != SQLITE_DONE)
    return {{StorageError::StorageFailure, sqliteDetail(db)}};
  return result;
}

} // namespace

MessageSearchResult EmailStorage::searchMessages(
    const ProfileScope &scope, const MessageSearch &search, qsizetype limit,
    qint64 beforeUtcMs, QStringView beforeMessageId, CancellationCheck cancelled) const {
  if (!validSingleLine(search.text, 256) || !validSingleLine(search.sender, 256) ||
      !validSingleLine(search.exclude, 256) || search.exclude != search.exclude.trimmed() ||
      !validSingleLine(search.recipient, 256) || !validSingleLine(search.subject, 256) ||
      (!search.folderId.isEmpty() && !validUuid(search.folderId)) ||
      search.fromUtcMs < 0 || search.untilUtcMs < 0 ||
      (search.untilUtcMs && search.fromUtcMs >= search.untilUtcMs) ||
      (search.text.isEmpty() && search.exclude.isEmpty() &&
       search.sender.isEmpty() && search.recipient.isEmpty() &&
       search.subject.isEmpty() && !search.fromUtcMs && !search.untilUtcMs &&
       !search.attachments && !search.starred && !search.unread) ||
      beforeUtcMs < 0 || (beforeMessageId.isEmpty() ? beforeUtcMs != 0
                                                    : !validUuid(beforeMessageId)) ||
      limit < 1 || limit > maximumImapMessagesPerQuery)
    return {{StorageError::InvalidValue, QStringLiteral("invalid-message-search")}};

  const MessageSearchResult interrupted{
      {StorageError::Conflict, QStringLiteral("search-cancelled")}};
  if (cancelled && cancelled())
    return interrupted;
  QMutexLocker lock(&impl_->mutex);
  Database database;
  QString adapter;
  if (const auto open = impl_->openBoundProfile(scope, database, &adapter, true); !open.ok())
    return {open};
  lock.unlock();

  bool stopped = false;
  CancellationCheck shouldStop = [&] {
    stopped = stopped || cancelled();
    return stopped;
  };
  if (cancelled)
    sqlite3_progress_handler(database.get(), 1000, [](void *data) -> int {
      return (*static_cast<CancellationCheck *>(data))();
    }, &shouldStop);
  auto result = searchPage(database.get(), scope.generation, !EmailIdentity::usesSmtp(adapter),
                           search, limit, beforeUtcMs, beforeMessageId);
  database = Database{};
  if (stopped || (cancelled && cancelled()))
    return interrupted;
  if (!result.ok())
    return result;

  // The independent WAL reader need not block profile pauses or replacement.
  // Only publish matches while the original account grant remains current.
  lock.relock();
  if (auto ready = impl_->ensureMutable(); !ready.ok())
    return {ready};
  if (auto active = impl_->ensureProfileActive(scope.profileId, scope.bindingReceipt,
                                                scope.generation); !active.ok())
    return {active};
  return result;
}

QuiescenceSnapshot EmailStorage::prepareDisable(QStringView requestId,
                                                const quint64 generation) {
  QMutexLocker lock(&impl_->mutex);
  QuiescenceSnapshot result{.generation = generation};
  if (!impl_->catalog) {
    result.error = StorageError::OpenFailed;
    result.detail = QStringLiteral("storage-not-open");
    return result;
  }
  if (!validUuid(requestId) || generation == 0) {
    result.error = StorageError::InvalidValue;
    result.detail = QStringLiteral("invalid-component-generation");
    return result;
  }
  Statement state;
  if (!state.prepare(impl_->catalog.get(),
                     "SELECT quiesced,quiesce_generation,revision,"
                     "quiesce_request_id FROM engine_state WHERE singleton=1") ||
      sqlite3_step(state.get()) != SQLITE_ROW) {
    result.error = StorageError::StorageFailure;
    result.detail = sqliteDetail(impl_->catalog.get());
    return result;
  }
  const bool already = sqlite3_column_int(state.get(), 0) != 0;
  const auto existingGeneration = readUnsignedColumn(state.get(), 1);
  result.storageRevision = readUnsignedColumn(state.get(), 2);
  const auto existingRequestId = readTextColumn(state.get(), 3);
  if (already && (existingGeneration != generation ||
                  existingRequestId != requestId)) {
    result.error = StorageError::Conflict;
    result.detail = QStringLiteral("different-disable-prepared");
    return result;
  }

  const auto bindings = impl_->readBindings();
  if (!bindings) {
    result.error = StorageError::StorageFailure;
    result.detail = QStringLiteral("profile-binding-enumeration-failed");
    return result;
  }
  for (const auto &binding : *bindings) {
    const auto summary = impl_->inspectProfile(binding);
    ++result.profileCount;
    result.dirtyDrafts += summary.dirtyDrafts;
    result.queuedOutbox += summary.queuedOutbox;
    result.unknownOutbox += summary.unknownOutbox;
    result.pendingMutations += summary.pendingMutations;
    if (summary.storageHealth != ProfileStorageHealth::Ready) {
      result.error = StorageError::ProfileUnavailable;
      result.detail = QStringLiteral("profile-storage-unavailable");
      return result;
    }
    Database database;
    QString ignored;
    if (impl_->openProfile(binding.profileId, database, false, ignored) !=
            ProfileStorageHealth::Ready ||
        sqlite3_wal_checkpoint_v2(database.get(), nullptr,
                                  SQLITE_CHECKPOINT_FULL, nullptr, nullptr) !=
            SQLITE_OK) {
      result.error = StorageError::StorageFailure;
      result.detail = QStringLiteral("profile-checkpoint-failed");
      return result;
    }
  }
  if (result.unknownOutbox != 0) {
    result.error = StorageError::Conflict;
    result.detail = QStringLiteral("unknown-submissions-present");
    return result;
  }
  if (!already) {
    if (!begin(impl_->catalog.get())) {
      result.error = StorageError::StorageFailure;
      result.detail = sqliteDetail(impl_->catalog.get());
      return result;
    }
    Statement update;
    quint64 next = 0;
    const bool okay = update.prepare(
                          impl_->catalog.get(),
                          "UPDATE engine_state SET quiesced=1,"
                          "quiesce_generation=?,quiesce_request_id=? "
                          "WHERE singleton=1") &&
                      bindUnsigned(update.get(), 1, generation) &&
                      bindText(update.get(), 2, requestId) &&
                      sqlite3_step(update.get()) == SQLITE_DONE &&
                      impl_->advanceRevision(next) && commit(impl_->catalog.get());
    if (!okay) {
      rollback(impl_->catalog.get());
      result.error = StorageError::StorageFailure;
      result.detail = sqliteDetail(impl_->catalog.get());
      return result;
    }
    result.storageRevision = next;
  }
  result.safeToStop = true;
  return result;
}

QuiescenceSnapshot EmailStorage::prepareProfilePause(
    QStringView profileId, QStringView bindingReceipt, const quint64 generation) {
  QMutexLocker lock(&impl_->mutex);
  QuiescenceSnapshot result{.generation = generation, .profileCount = 1};
  const auto mutableState = impl_->ensureMutable();
  if (!mutableState.ok()) {
    result.error = mutableState.error;
    result.detail = mutableState.detail;
    return result;
  }
  if (!validUuid(profileId) || !validUuid(bindingReceipt) || generation == 0) {
    result.error = StorageError::InvalidValue;
    result.detail = QStringLiteral("invalid-profile-pause");
    return result;
  }
  Statement binding;
  if (!binding.prepare(
          impl_->catalog.get(),
          "SELECT account_id,connection_id,adapter_kind,binding_receipt,"
          "binding_generation,activation_state,background_enabled,"
          "allowed_resource_ids,sending_identity_ids,pause_generation FROM "
          "profiles WHERE profile_id=?") ||
      !bindText(binding.get(), 1, profileId) ||
      sqlite3_step(binding.get()) != SQLITE_ROW) {
    result.error = StorageError::NotFound;
    result.detail = QStringLiteral("profile-not-found");
    return result;
  }
  if (readTextColumn(binding.get(), 3) != bindingReceipt) {
    result.error = StorageError::Conflict;
    result.detail = QStringLiteral("binding-receipt-mismatch");
    return result;
  }
  const auto priorGeneration = readUnsignedColumn(binding.get(), 9);
  if (priorGeneration != 0 && priorGeneration != generation) {
    result.error = StorageError::Conflict;
    result.detail = QStringLiteral("different-profile-pause-prepared");
    return result;
  }
  EmailProfileBinding value{
      .profileId = profileId.toString(),
      .accountId = readTextColumn(binding.get(), 0),
      .serviceConnectionId = readTextColumn(binding.get(), 1),
      .adapterKind = readTextColumn(binding.get(), 2),
      .bindingReceipt = readTextColumn(binding.get(), 3),
      .bindingGeneration = readUnsignedColumn(binding.get(), 4),
      .activationState = readTextColumn(binding.get(), 5),
      .backgroundEnabled = sqlite3_column_int(binding.get(), 6) != 0,
  };
  if (!decodeOpaqueIdList(readTextColumn(binding.get(), 7),
                          value.allowedResourceIds) ||
      !decodeOpaqueIdList(readTextColumn(binding.get(), 8),
                          value.sendingIdentityIds)) {
    result.error = StorageError::CorruptCatalog;
    result.detail = QStringLiteral("profile-binding-corrupt");
    return result;
  }
  const auto summary = impl_->inspectProfile(value);
  if (summary.storageHealth != ProfileStorageHealth::Ready) {
    result.error = StorageError::ProfileUnavailable;
    result.detail = QStringLiteral("profile-storage-unavailable");
    return result;
  }
  result.dirtyDrafts = summary.dirtyDrafts;
  result.queuedOutbox = summary.queuedOutbox;
  result.unknownOutbox = summary.unknownOutbox;
  result.pendingMutations = summary.pendingMutations;
  Database database;
  QString error;
  if (impl_->openProfile(profileId, database, false, error) !=
          ProfileStorageHealth::Ready ||
      sqlite3_wal_checkpoint_v2(database.get(), nullptr, SQLITE_CHECKPOINT_FULL,
                                nullptr, nullptr) != SQLITE_OK) {
    result.error = StorageError::StorageFailure;
    result.detail = QStringLiteral("profile-checkpoint-failed");
    return result;
  }
  if (priorGeneration == 0) {
    if (!begin(impl_->catalog.get())) {
      result.error = StorageError::StorageFailure;
      result.detail = sqliteDetail(impl_->catalog.get());
      return result;
    }
    Statement update;
    quint64 next = 0;
    const auto pausedState = result.unknownOutbox == 0
                                 ? QStringLiteral("paused")
                                 : QStringLiteral("pause-unconfirmed");
    const bool okay = update.prepare(
                          impl_->catalog.get(),
                          "UPDATE profiles SET consumer_enabled=0,"
                          "background_enabled=0,activation_state=?,"
                          "pause_generation=? WHERE profile_id=?") &&
                      bindText(update.get(), 1, pausedState) &&
                      bindUnsigned(update.get(), 2, generation) &&
                      bindText(update.get(), 3, profileId) &&
                      sqlite3_step(update.get()) == SQLITE_DONE &&
                      impl_->advanceRevision(next) && commit(impl_->catalog.get());
    if (!okay) {
      rollback(impl_->catalog.get());
      result.error = StorageError::StorageFailure;
      result.detail = sqliteDetail(impl_->catalog.get());
      return result;
    }
    result.storageRevision = next;
  } else {
    result.storageRevision = impl_->revision();
  }
  result.safeToStop = result.unknownOutbox == 0;
  return result;
}

ProfileRetirementSnapshot EmailStorage::retireProfile(
    QStringView profileId, QStringView bindingReceipt, const quint64 generation,
    QStringView disposition) {
  QMutexLocker lock(&impl_->mutex);
  ProfileRetirementSnapshot result{.generation = generation};
  const auto mutableState = impl_->ensureMutable();
  if (!mutableState.ok()) {
    result.error = mutableState.error;
    result.detail = mutableState.detail;
    return result;
  }
  // A prior committed retirement may still have its quarantine directory if
  // post-commit cleanup failed. Resolve it before pruning replay receipts so a
  // bounded receipt cache can never orphan crash-recovery state.
  if (!impl_->recoverRetiringProfiles()) {
    result.error = StorageError::StorageFailure;
    result.detail = QStringLiteral("profile-retirement-recovery-failed");
    return result;
  }
  if (!validUuid(profileId) || !validUuid(bindingReceipt) || generation == 0 ||
      (disposition != u"remove-empty" && disposition != u"retain")) {
    result.error = StorageError::InvalidValue;
    result.detail = QStringLiteral("invalid-profile-retirement");
    return result;
  }

  Statement priorRetirement;
  if (!priorRetirement.prepare(
          impl_->catalog.get(),
          "SELECT binding_receipt,pause_generation FROM profile_retirements "
          "WHERE profile_id=?") ||
      !bindText(priorRetirement.get(), 1, profileId)) {
    result.error = StorageError::StorageFailure;
    result.detail = sqliteDetail(impl_->catalog.get());
    return result;
  }
  const int retirementStep = sqlite3_step(priorRetirement.get());
  if (retirementStep == SQLITE_ROW) {
    if (disposition != u"remove-empty" ||
        readTextColumn(priorRetirement.get(), 0) != bindingReceipt ||
        readUnsignedColumn(priorRetirement.get(), 1) != generation) {
      result.error = StorageError::Conflict;
      result.detail = QStringLiteral("retirement-replay-mismatch");
      return result;
    }
    result.storageRevision = impl_->revision();
    result.removed = true;
    return result;
  }
  if (retirementStep != SQLITE_DONE) {
    result.error = StorageError::StorageFailure;
    result.detail = sqliteDetail(impl_->catalog.get());
    return result;
  }

  Statement stored;
  if (!stored.prepare(
          impl_->catalog.get(),
          "SELECT account_id,connection_id,provider_id,display_name,adapter_kind,"
          "binding_receipt,binding_generation,activation_state,"
          "background_enabled,pause_generation,allowed_resource_ids,"
          "sending_identity_ids FROM profiles WHERE profile_id=?") ||
      !bindText(stored.get(), 1, profileId) ||
      sqlite3_step(stored.get()) != SQLITE_ROW) {
    result.error = StorageError::NotFound;
    result.detail = QStringLiteral("profile-not-found");
    return result;
  }
  if (readTextColumn(stored.get(), 5) != bindingReceipt ||
      readUnsignedColumn(stored.get(), 9) != generation) {
    result.error = StorageError::Conflict;
    result.detail = QStringLiteral("profile-retirement-generation-mismatch");
    return result;
  }
  const auto activation = readTextColumn(stored.get(), 7);
  if (activation == QStringLiteral("active")) {
    result.error = StorageError::Conflict;
    result.detail = QStringLiteral("profile-not-paused");
    return result;
  }
  EmailProfileBinding binding{
      .profileId = profileId.toString(),
      .accountId = readTextColumn(stored.get(), 0),
      .serviceConnectionId = readTextColumn(stored.get(), 1),
      .providerId = readTextColumn(stored.get(), 2),
      .displayName = readTextColumn(stored.get(), 3),
      .adapterKind = readTextColumn(stored.get(), 4),
      .bindingReceipt = readTextColumn(stored.get(), 5),
      .bindingGeneration = readUnsignedColumn(stored.get(), 6),
      .activationState = activation,
      .backgroundEnabled = sqlite3_column_int(stored.get(), 8) != 0,
  };
  if (!decodeOpaqueIdList(readTextColumn(stored.get(), 10),
                          binding.allowedResourceIds) ||
      !decodeOpaqueIdList(readTextColumn(stored.get(), 11),
                          binding.sendingIdentityIds)) {
    result.error = StorageError::CorruptCatalog;
    result.detail = QStringLiteral("profile-binding-corrupt");
    return result;
  }
  sqlite3_reset(stored.get());
  const auto summary = impl_->inspectProfile(binding);
  if (summary.storageHealth != ProfileStorageHealth::Ready) {
    result.error = StorageError::ProfileUnavailable;
    result.detail = QStringLiteral("profile-storage-unavailable");
    return result;
  }
  result.dirtyDrafts = summary.dirtyDrafts;
  result.queuedOutbox = summary.queuedOutbox;
  result.unknownOutbox = summary.unknownOutbox;
  result.pendingMutations = summary.pendingMutations;
  Database profile;
  QString profileError;
  if (impl_->openProfile(profileId, profile, false, profileError) !=
      ProfileStorageHealth::Ready) {
    result.error = StorageError::ProfileUnavailable;
    result.detail = profileError;
    return result;
  }
  const bool removeImapCache = disposition == u"remove-empty" &&
                               validAdapter(binding.adapterKind);
  const auto storedItems = impl_->storedItemCount(profile.get(), removeImapCache);
  if (!storedItems ||
      !impl_->cacheObjectCount(profileId, result.cacheObjects)) {
    result.error = StorageError::StorageFailure;
    result.detail = QStringLiteral("profile-retained-work-scan-failed");
    return result;
  }
  result.storedItems = *storedItems;
  const bool empty = result.storedItems == 0 && result.cacheObjects == 0;
  if (disposition == u"retain" || !empty) {
    if (activation == QStringLiteral("off-retained")) {
      result.storageRevision = impl_->revision();
      return result;
    }
    if (!begin(impl_->catalog.get())) {
      result.error = StorageError::StorageFailure;
      result.detail = sqliteDetail(impl_->catalog.get());
      return result;
    }
    Statement retain;
    quint64 next = 0;
    const bool retained =
        retain.prepare(
            impl_->catalog.get(),
            "UPDATE profiles SET consumer_enabled=0,background_enabled=0,"
            "activation_state='off-retained' WHERE profile_id=? AND "
            "binding_receipt=? AND pause_generation=?") &&
        bindText(retain.get(), 1, profileId) &&
        bindText(retain.get(), 2, bindingReceipt) &&
        bindUnsigned(retain.get(), 3, generation) &&
        sqlite3_step(retain.get()) == SQLITE_DONE &&
        sqlite3_changes(impl_->catalog.get()) == 1 &&
        impl_->advanceRevision(next) && commit(impl_->catalog.get());
    if (!retained) {
      rollback(impl_->catalog.get());
      result.error = StorageError::StorageFailure;
      result.detail = sqliteDetail(impl_->catalog.get());
      return result;
    }
    result.storageRevision = next;
    return result;
  }

  if (sqlite3_wal_checkpoint_v2(profile.get(), nullptr, SQLITE_CHECKPOINT_FULL,
                                nullptr, nullptr) != SQLITE_OK) {
    result.error = StorageError::StorageFailure;
    result.detail = QStringLiteral("profile-checkpoint-failed");
    return result;
  }
  profile = Database{};
  // Move the removable profile into a private, deterministic quarantine before
  // changing the catalog. The rename is reversible while the catalog still
  // owns the row; after commit the same directory becomes cleanup-only. On a
  // crash, open() resolves the quarantine from the atomically committed
  // catalog state, so a rollback can never leave a ghost row with no store.
  if (!impl_->quarantineProfile(profileId)) {
    result.error = StorageError::StorageFailure;
    result.detail = QStringLiteral("profile-quarantine-failed");
    return result;
  }
  if (impl_->injectFailure(u"retire-after-quarantine")) {
    const bool restored = impl_->restoreQuarantinedProfile(profileId);
    result.error = StorageError::StorageFailure;
    result.detail = restored ? QStringLiteral("injected-retirement-failure")
                             : QStringLiteral("profile-restore-failed");
    return result;
  }
  if (!begin(impl_->catalog.get())) {
    static_cast<void>(impl_->restoreQuarantinedProfile(profileId));
    result.error = StorageError::StorageFailure;
    result.detail = sqliteDetail(impl_->catalog.get());
    return result;
  }
  Statement record;
  Statement remove;
  Statement pruneRetirements;
  quint64 next = 0;
  bool removed =
      record.prepare(
          impl_->catalog.get(),
          "INSERT INTO profile_retirements(profile_id,account_id,connection_id,"
          "binding_receipt,pause_generation,retired_utc_ms) "
          "VALUES(?,?,?,?,?,?)") &&
      bindText(record.get(), 1, profileId) &&
      bindText(record.get(), 2, binding.accountId) &&
      bindText(record.get(), 3, binding.serviceConnectionId) &&
      bindText(record.get(), 4, bindingReceipt) &&
      bindUnsigned(record.get(), 5, generation) &&
      sqlite3_bind_int64(record.get(), 6, nowMilliseconds()) == SQLITE_OK &&
      sqlite3_step(record.get()) == SQLITE_DONE &&
      remove.prepare(
          impl_->catalog.get(),
          "DELETE FROM profiles WHERE profile_id=? AND binding_receipt=? AND "
          "pause_generation=?") &&
      bindText(remove.get(), 1, profileId) &&
      bindText(remove.get(), 2, bindingReceipt) &&
      bindUnsigned(remove.get(), 3, generation) &&
      sqlite3_step(remove.get()) == SQLITE_DONE &&
      sqlite3_changes(impl_->catalog.get()) == 1 &&
      pruneRetirements.prepare(
          impl_->catalog.get(),
          "DELETE FROM profile_retirements WHERE rowid IN ("
          "SELECT rowid FROM profile_retirements ORDER BY retired_utc_ms DESC,"
          "rowid DESC LIMIT -1 OFFSET ?)") &&
      sqlite3_bind_int64(pruneRetirements.get(), 1,
                         maximumEmailRetirementReceipts) == SQLITE_OK &&
      sqlite3_step(pruneRetirements.get()) == SQLITE_DONE;
  if (removed)
    removed = impl_->advanceRevision(next);
  if (removed)
    removed = !impl_->injectFailure(u"retire-before-commit");
  if (removed)
    removed = commit(impl_->catalog.get());
  if (!removed) {
    rollback(impl_->catalog.get());
    const bool restored = impl_->restoreQuarantinedProfile(profileId);
    result.error = StorageError::StorageFailure;
    result.detail = restored ? QStringLiteral("profile-removal-failed")
                             : QStringLiteral("profile-restore-failed");
    return result;
  }
  result.storageRevision = next;
  result.removed = true;
  // Cleanup is intentionally after the catalog commit. Failure or a crash at
  // this point leaves a recoverable quarantine that open() removes
  // idempotently; the committed retirement receipt remains replay-safe.
  if (!impl_->injectFailure(u"retire-after-commit"))
    static_cast<void>(impl_->cleanupQuarantinedProfile(profileId));
  return result;
}

RevisionResult EmailStorage::cancelDisable(QStringView requestId,
                                           const quint64 generation) {
  QMutexLocker lock(&impl_->mutex);
  if (!impl_->catalog)
    return {{StorageError::OpenFailed, QStringLiteral("storage-not-open")}, 0};
  Statement state;
  if (!state.prepare(
          impl_->catalog.get(),
          "SELECT quiesced,quiesce_generation,revision,quiesce_request_id "
          "FROM engine_state WHERE singleton=1") ||
      sqlite3_step(state.get()) != SQLITE_ROW)
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())},
            0};
  const bool quiesced = sqlite3_column_int(state.get(), 0) != 0;
  const auto currentGeneration = readUnsignedColumn(state.get(), 1);
  const auto currentRevision = readUnsignedColumn(state.get(), 2);
  const auto currentRequestId = readTextColumn(state.get(), 3);
  if (!validUuid(requestId) || !quiesced || currentGeneration != generation ||
      currentRequestId != requestId)
    return {{StorageError::Conflict,
             QStringLiteral("disable-transaction-mismatch")},
            currentRevision};
  if (!begin(impl_->catalog.get()))
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())},
            currentRevision};
  Statement update;
  quint64 next = 0;
  const bool okay = update.prepare(
                        impl_->catalog.get(),
                        "UPDATE engine_state SET quiesced=0,"
                        "quiesce_generation=0,quiesce_request_id='' "
                        "WHERE singleton=1") &&
                    sqlite3_step(update.get()) == SQLITE_DONE &&
                    impl_->advanceRevision(next) && commit(impl_->catalog.get());
  if (!okay) {
    rollback(impl_->catalog.get());
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())},
            currentRevision};
  }
  return {{}, next};
}

QString notificationPreviewName(const NotificationPreview value) {
  switch (value) {
  case NotificationPreview::CountOnly:
    return QStringLiteral("count");
  case NotificationPreview::Sender:
    return QStringLiteral("sender");
  case NotificationPreview::SenderAndSubject:
    return QStringLiteral("sender-subject");
  }
  return QStringLiteral("sender");
}

QString profileStorageHealthName(const ProfileStorageHealth value) {
  switch (value) {
  case ProfileStorageHealth::Ready:
    return QStringLiteral("ready");
  case ProfileStorageHealth::Missing:
    return QStringLiteral("missing");
  case ProfileStorageHealth::Corrupt:
    return QStringLiteral("corrupt");
  case ProfileStorageHealth::Unsupported:
    return QStringLiteral("unsupported");
  case ProfileStorageHealth::Unsafe:
    return QStringLiteral("unsafe");
  }
  return QStringLiteral("unavailable");
}

QVariantMap preferencesToVariantMap(const EmailPreferences &preferences) {
  return {{QStringLiteral("backgroundEnabled"), preferences.backgroundEnabled},
          {QStringLiteral("remoteImagesDefault"),
           preferences.remoteImagesDefault},
          {QStringLiteral("notificationPreview"),
           notificationPreviewName(preferences.notificationPreview)},
          {QStringLiteral("messageListDensity"),
           preferences.messageListDensity},
          {QStringLiteral("readingPane"), preferences.readingPane},
          {QStringLiteral("conversationView"), preferences.conversationView},
          {QStringLiteral("undoSendSeconds"), preferences.undoSendSeconds},
          {QStringLiteral("attachmentReminders"), preferences.attachmentReminders}};
}

bool preferencesFromVariantMap(const QVariantMap &values,
                               EmailPreferences &preferences,
                               QString &error) {
  static const QSet<QString> accepted{
      QStringLiteral("backgroundEnabled"),
      QStringLiteral("remoteImagesDefault"),
      QStringLiteral("notificationPreview"),
      QStringLiteral("messageListDensity"),
      QStringLiteral("readingPane"),
      QStringLiteral("conversationView"),
      QStringLiteral("undoSendSeconds"),
      QStringLiteral("attachmentReminders")};
  if (values.size() != accepted.size()) {
    error = QStringLiteral("preference-fields-incomplete");
    return false;
  }
  for (auto iterator = values.cbegin(); iterator != values.cend(); ++iterator) {
    if (!accepted.contains(iterator.key())) {
      error = QStringLiteral("unknown-preference-field");
      return false;
    }
  }
  const auto background = values.value(QStringLiteral("backgroundEnabled"));
  const auto remote = values.value(QStringLiteral("remoteImagesDefault"));
  const auto preview = values.value(QStringLiteral("notificationPreview"));
  const auto density = values.value(QStringLiteral("messageListDensity"));
  const auto readingPane = values.value(QStringLiteral("readingPane"));
  const auto conversation = values.value(QStringLiteral("conversationView"));
  const auto undo = values.value(QStringLiteral("undoSendSeconds"));
  const auto reminders = values.value(QStringLiteral("attachmentReminders"));
  if (background.metaType().id() != QMetaType::Bool ||
      remote.metaType().id() != QMetaType::Bool ||
      preview.metaType().id() != QMetaType::QString ||
      density.metaType().id() != QMetaType::QString ||
      readingPane.metaType().id() != QMetaType::QString ||
      conversation.metaType().id() != QMetaType::Bool ||
      undo.metaType().id() != QMetaType::Int ||
      reminders.metaType().id() != QMetaType::Bool) {
    error = QStringLiteral("invalid-preference-type");
    return false;
  }
  const auto previewName = preview.toString();
  if (previewName == QStringLiteral("count"))
    preferences.notificationPreview = NotificationPreview::CountOnly;
  else if (previewName == QStringLiteral("sender"))
    preferences.notificationPreview = NotificationPreview::Sender;
  else if (previewName == QStringLiteral("sender-subject"))
    preferences.notificationPreview = NotificationPreview::SenderAndSubject;
  else {
    error = QStringLiteral("invalid-notification-preview");
    return false;
  }
  const auto densityName = density.toString();
  if (!QStringList{QStringLiteral("compact"), QStringLiteral("comfortable")}
           .contains(densityName)) {
    error = QStringLiteral("invalid-message-density");
    return false;
  }
  const auto paneName = readingPane.toString();
  if (!QStringList{QStringLiteral("right"), QStringLiteral("hidden")}
           .contains(paneName)) {
    error = QStringLiteral("invalid-reading-pane");
    return false;
  }
  if (!validUndoSendSeconds(undo.toInt())) {
    error = QStringLiteral("invalid-undo-send");
    return false;
  }
  preferences.undoSendSeconds = undo.toInt();
  preferences.attachmentReminders = reminders.toBool();
  preferences.backgroundEnabled = background.toBool();
  preferences.remoteImagesDefault = remote.toBool();
  preferences.messageListDensity = densityName;
  preferences.readingPane = paneName;
  preferences.conversationView = conversation.toBool();
  return true;
}

} // namespace HyprShelld::Emaild
