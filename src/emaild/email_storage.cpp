#include "email_storage.h"
#include "email_attachment.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
#include <QStandardPaths>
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
constexpr auto currentCatalogSchema = 4;
constexpr int currentProfileSchema = emailStorageSchemaVersion;
constexpr auto maximumStoredText = 1024 * 1024;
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

[[nodiscard]] QString encodeOpaqueIdList(const QStringList &values) {
  return QString::fromUtf8(
      QJsonDocument(QJsonArray::fromStringList(values)).toJson(
          QJsonDocument::Compact));
}

[[nodiscard]] bool decodeOpaqueIdList(QStringView encoded,
                                      QStringList &values) {
  QJsonParseError error;
  const auto document = QJsonDocument::fromJson(encoded.toUtf8(), &error);
  if (error.error != QJsonParseError::NoError || !document.isArray())
    return false;
  values.clear();
  const auto array = document.array();
  if (array.size() > 256)
    return false;
  for (const auto &item : array) {
    if (!item.isString())
      return false;
    values.append(item.toString());
  }
  return validOpaqueIdList(values);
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
  if (version == 0)
    return begin(database) &&
           (createCatalogSchema(database) ? commit(database)
                                          : (rollback(database), false));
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
    if (!okay)
      rollback(database);
    return okay;
  }
  return version == currentCatalogSchema;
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

[[nodiscard]] bool migrateProfile(sqlite3 *database, const int version) {
  if (version == currentProfileSchema)
    return true;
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
PRAGMA user_version=5;
)SQL";
  const bool okay = (version != 0 || createProfileSchema(database)) &&
                    (version != 1 || execute(database, additionalTables)) &&
                    (version >= 3 || execute(database, draftColumns)) &&
                    (version >= 4 || execute(database, draftAttachments)) &&
                    execute(database, draftCreation) && commit(database);
  if (!okay)
    rollback(database);
  return okay;
}

[[nodiscard]] quint64 readUnsignedColumn(sqlite3_stmt *statement,
                                        const int column) {
  const auto value = sqlite3_column_int64(statement, column);
  return value < 0 ? 0 : static_cast<quint64>(value);
}

[[nodiscard]] QString readTextColumn(sqlite3_stmt *statement,
                                    const int column) {
  const auto *value = sqlite3_column_text(statement, column);
  return value ? QString::fromUtf8(reinterpret_cast<const char *>(value),
                                   sqlite3_column_bytes(statement, column))
               : QString{};
}

[[nodiscard]] bool validDraftLine(QStringView value, qsizetype maximum) {
  return validBoundedText(value, maximum, true) &&
         !value.contains(u'\t') && !value.contains(u'\r') &&
         !value.contains(u'\n') && !value.contains(QChar::LineSeparator) &&
         !value.contains(QChar::ParagraphSeparator);
}

[[nodiscard]] bool validDraft(const LocalDraft &draft) {
  return validUuid(draft.draftId) && validDraftLine(draft.to, 4096) &&
         validDraftLine(draft.cc, 4096) && validDraftLine(draft.bcc, 4096) &&
         validDraftLine(draft.subject, 998) &&
         validBoundedText(draft.plainBody, maximumStoredText, true);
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

[[nodiscard]] bool readDraftRow(sqlite3_stmt *row, LocalDraft &draft) {
  draft.draftId = readTextColumn(row, 0);
  draft.revision = readUnsignedColumn(row, 1);
  draft.updatedUtcMs = sqlite3_column_int64(row, 2);
  const auto interrupted = sqlite3_column_int(row, 3);
  draft.interrupted = interrupted == 1;
  draft.to = readTextColumn(row, 4);
  draft.subject = readTextColumn(row, 5);
  draft.createdUtcMs = sqlite3_column_int64(row, 6);
  if (sqlite3_column_count(row) == 8) {
    const auto count = sqlite3_column_int64(row, 7);
    if (count < 0 || count > EmailAttachment::maxFiles)
      return false;
    draft.attachmentCount = static_cast<quint32>(count);
  } else {
    draft.cc = readTextColumn(row, 7);
    draft.bcc = readTextColumn(row, 8);
    draft.plainBody = readTextColumn(row, 9);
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

[[nodiscard]] bool bindUnsigned(sqlite3_stmt *statement, const int index,
                                const quint64 value) {
  if (value > static_cast<quint64>(std::numeric_limits<sqlite3_int64>::max()))
    return false;
  return sqlite3_bind_int64(statement, index,
                            static_cast<sqlite3_int64>(value)) == SQLITE_OK;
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

[[nodiscard]] qint64 nowMilliseconds() {
  return QDateTime::currentDateTimeUtc().toMSecsSinceEpoch();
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

[[nodiscard]] std::optional<EmailPreferences> readPreferences(sqlite3 *database) {
  EmailPreferences result;
  Statement statement;
  if (!statement.prepare(
          database,
          "SELECT background_enabled,remote_images_default,"
          "notification_preview,message_list_density,reading_pane,conversation_view FROM "
          "app_preferences WHERE singleton=1") ||
      sqlite3_step(statement.get()) != SQLITE_ROW)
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
                   QStringLiteral("conversation_view")}) ||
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
          "conversation_view FROM app_preferences") ||
      sqlite3_step(preferences.get()) != SQLITE_ROW)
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
                     QStringLiteral("recipients_bcc"), QStringLiteral("interrupted")}) &&
         hasColumns(database, u"draft_revisions",
                    {QStringLiteral("draft_id"), QStringLiteral("revision"),
                     QStringLiteral("subject"), QStringLiteral("plain_body"),
                     QStringLiteral("updated_utc_ms"), QStringLiteral("recipients_to"),
                     QStringLiteral("recipients_cc"), QStringLiteral("recipients_bcc")}) &&
         hasColumns(database, u"draft_attachments",
                    {QStringLiteral("draft_id"), QStringLiteral("attachment_id"),
                     QStringLiteral("position"), QStringLiteral("name"),
                     QStringLiteral("data")}) &&
         hasColumns(database, u"outbox",
                    {QStringLiteral("outbox_id"), QStringLiteral("draft_id"),
                     QStringLiteral("binding_receipt"),
                     QStringLiteral("state")}) &&
         hasColumns(database, u"offline_mutations",
                    {QStringLiteral("mutation_id"), QStringLiteral("kind"),
                     QStringLiteral("state")}) &&
         hasColumns(database, u"sending_identities",
                    {QStringLiteral("identity_id")}) &&
         hasColumns(database, u"folders", {QStringLiteral("folder_id")}) &&
         hasColumns(database, u"messages", {QStringLiteral("message_id")}) &&
         hasColumns(database, u"mime_parts", {QStringLiteral("part_id")}) &&
         hasColumns(database, u"sync_state", {QStringLiteral("resource_id")}) &&
         hasColumns(database, u"outbox_recipients",
                    {QStringLiteral("outbox_id"),
                     QStringLiteral("recipient_id")});
}

} // namespace

class EmailStorage::Impl final {
public:
  explicit Impl(QString path, FailureInjection failureInjection)
      : path(std::move(path)), failureInjection(std::move(failureInjection)) {}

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
                      QStringView bindingReceipt = {}, quint64 generation = 0) const {
    Statement profile;
    if (!profile.prepare(
            catalog.get(),
            "SELECT activation_state,binding_receipt,binding_generation FROM profiles "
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
    if (sqlite3_step(profile.get()) != SQLITE_DONE)
      return {StorageError::StorageFailure, sqliteDetail(catalog.get())};
    if (!bindingReceipt.isEmpty() && storedReceipt != bindingReceipt)
      return {StorageError::Conflict,
              QStringLiteral("binding-receipt-mismatch")};
    if (generation && generation != storedGeneration)
      return {StorageError::Conflict, QStringLiteral("binding-generation-mismatch")};
    if (activationState != QStringLiteral("active"))
      return {StorageError::Conflict, QStringLiteral("profile-not-active")};
    return {};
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
              const bool create, QString &error) const {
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

  [[nodiscard]] StorageResult openDraftProfile(const DraftScope &scope,
                                                Database &database) const {
    if (!validUuid(scope.profileId) || !validUuid(scope.bindingReceipt) ||
        !scope.generation || scope.generation > std::numeric_limits<quint32>::max())
      return {StorageError::InvalidValue, QStringLiteral("invalid-draft-scope")};
    const auto ready = ensureMutable();
    if (!ready.ok())
      return ready;
    const auto active = ensureProfileActive(scope.profileId,
                                            scope.bindingReceipt, scope.generation);
    if (!active.ok())
      return active;
    QString error;
    if (openProfile(scope.profileId, database, false, error) !=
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
  storedItemCount(sqlite3 *database) const {
    Statement count;
    if (!count.prepare(
            database,
            "SELECT (SELECT count(*) FROM sending_identities)+"
            "(SELECT count(*) FROM folders)+(SELECT count(*) FROM messages)+"
            "(SELECT count(*) FROM mime_parts)+(SELECT count(*) FROM sync_state)+"
            "(SELECT count(*) FROM drafts)+(SELECT count(*) FROM draft_revisions)+"
            "(SELECT count(*) FROM draft_attachments)+"
            "(SELECT count(*) FROM outbox)+(SELECT count(*) FROM outbox_recipients)+"
            "(SELECT count(*) FROM offline_mutations)") ||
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
            "('pending','admitted','unknown'))") ||
        sqlite3_step(counts.get()) != SQLITE_ROW) {
      result.storageHealth = ProfileStorageHealth::Corrupt;
      return result;
    }
    result.dirtyDrafts = readUnsignedColumn(counts.get(), 0);
    result.queuedOutbox = readUnsignedColumn(counts.get(), 1);
    result.unknownOutbox = readUnsignedColumn(counts.get(), 2);
    result.pendingMutations = readUnsignedColumn(counts.get(), 3);
    return result;
  }

  [[nodiscard]] std::optional<QVector<EmailProfileBinding>>
  readBindings() const {
    QVector<EmailProfileBinding> result;
    Statement statement;
    if (!statement.prepare(
            catalog.get(),
            "SELECT profile_id,account_id,connection_id,provider_id,display_name,"
            "adapter_kind,binding_receipt,binding_generation,activation_state,"
            "background_enabled,allowed_resource_ids,sending_identity_ids "
            "FROM profiles ORDER BY rowid"))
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
  mutable QMutex mutex;
};

EmailStorage::EmailStorage(QString rootPath,
                           FailureInjection failureInjection)
    : impl_(std::make_unique<Impl>(QDir::cleanPath(std::move(rootPath)),
                                   std::move(failureInjection))) {}
EmailStorage::~EmailStorage() = default;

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
  const auto bindings = impl_->readBindings();
  if (!preferences || !bindings) {
    // Preserve the disable transaction for recovery, but never publish a
    // partial catalog as the user's current preferences or profile list.
    result.revision = 0;
    return result;
  }
  result.preferences = *preferences;
  result.profiles.reserve(bindings->size());
  for (const auto &binding : *bindings)
    result.profiles.push_back(impl_->inspectProfile(binding));
  return result;
}

RevisionResult EmailStorage::setPreferences(
    const quint64 expectedRevision, const EmailPreferences &preferences) {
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
  if (*stored == preferences)
    return {{}, current};
  if (expectedRevision != current)
    return {{StorageError::Conflict, QStringLiteral("revision-conflict")},
            current};
  if (!begin(impl_->catalog.get()))
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())},
            current};
  Statement update;
  const auto preview = notificationPreviewName(preferences.notificationPreview);
  quint64 next = 0;
  const bool okay = update.prepare(
                        impl_->catalog.get(),
                        "UPDATE app_preferences SET background_enabled=?,"
                        "remote_images_default=?,notification_preview=?,"
                        "message_list_density=?,reading_pane=?,conversation_view=? WHERE "
                        "singleton=1") &&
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
                    encodeOpaqueIdList(binding.allowedResourceIds) &&
                readTextColumn(existing.get(), 10) ==
                    encodeOpaqueIdList(binding.sendingIdentityIds);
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
               encodeOpaqueIdList(binding.allowedResourceIds)) &&
      bindText(upsert.get(), 13,
               encodeOpaqueIdList(binding.sendingIdentityIds)) &&
      bindUnsigned(upsert.get(), 14, pauseGeneration) &&
      sqlite3_step(upsert.get()) == SQLITE_DONE && impl_->advanceRevision(next) &&
      commit(impl_->catalog.get());
  if (!okay) {
    rollback(impl_->catalog.get());
    return {{StorageError::StorageFailure, sqliteDetail(impl_->catalog.get())},
            current};
  }
  return {{}, next};
}

DraftListResult EmailStorage::listDrafts(const DraftScope &scope,
                                         const quint32 offset,
                                         const quint32 limit,
                                         const DraftQuery &query) const {
  QMutexLocker lock(&impl_->mutex);
  if (!limit || limit > 50)
    return {{StorageError::InvalidValue, QStringLiteral("invalid-draft-limit")}};
  QStringView search(query.search);
  if (!validDraftLine(search, 256))
    return {{StorageError::InvalidValue, QStringLiteral("invalid-draft-search")}};
  Database database;
  const auto opened = impl_->openDraftProfile(scope, database);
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
    if (!readDraftRow(page.get(), draft))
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
  const auto opened = impl_->openDraftProfile(scope, database);
  if (!opened.ok())
    return {opened};
  Statement row;
  if (!row.prepare(database.get(),
                   "SELECT draft_id,revision,updated_utc_ms,interrupted,"
                   "recipients_to,subject,created_utc_ms,recipients_cc,recipients_bcc,plain_body "
                   "FROM drafts WHERE draft_id=? AND NOT EXISTS "
                   "(SELECT 1 FROM outbox WHERE outbox.draft_id=drafts.draft_id)") ||
      !bindText(row.get(), 1, draftId))
    return {{StorageError::StorageFailure, QStringLiteral("draft-read-failed")}};
  const int step = sqlite3_step(row.get());
  if (step == SQLITE_DONE)
    return {{StorageError::NotFound, QStringLiteral("draft-not-found")}};
  LocalDraft draft;
  // Keep the draft cursor open while loading files so both reads use the
  // same SQLite snapshot, even across a concurrent commit.
  if (step != SQLITE_ROW || !readDraftRow(row.get(), draft) ||
      !readAttachments(database.get(), draft) ||
      sqlite3_step(row.get()) != SQLITE_DONE)
    return {{StorageError::StorageFailure, QStringLiteral("draft-read-failed")}};
  return {{}, std::move(draft)};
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
  const auto opened = impl_->openDraftProfile(scope, database);
  if (!opened.ok())
    return {opened};

  // Reserve the writer before checking the revision. A stale editor must never
  // overwrite newer work or resurrect a discarded draft.
  if (!begin(database.get()))
    return {{StorageError::StorageFailure, QStringLiteral("draft-begin-failed")}};
  Statement existing;
  if (!existing.prepare(database.get(),
                        "SELECT revision,EXISTS(SELECT 1 FROM outbox WHERE "
                        "outbox.draft_id=drafts.draft_id) FROM drafts WHERE draft_id=?") ||
      !bindText(existing.get(), 1, draft.draftId)) {
    rollback(database.get());
    return {{StorageError::StorageFailure, QStringLiteral("draft-read-failed")}};
  }
  const int step = sqlite3_step(existing.get());
  const quint64 current =
      step == SQLITE_ROW ? readUnsignedColumn(existing.get(), 0) : 0;
  const bool queued = step == SQLITE_ROW && sqlite3_column_int(existing.get(), 1);
  if (step != SQLITE_DONE &&
      (step != SQLITE_ROW || !current || sqlite3_step(existing.get()) != SQLITE_DONE)) {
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
  Statement history;
  Statement trim;
  const bool okay =
      update.prepare(
          database.get(),
          "INSERT INTO drafts(draft_id,revision,subject,plain_body,dirty,updated_utc_ms,"
          "recipients_to,recipients_cc,recipients_bcc,interrupted,created_utc_ms) "
          "VALUES(?,?,?,?,1,?,?,?,?,?,?5) ON CONFLICT(draft_id) DO UPDATE SET "
          "revision=excluded.revision,subject=excluded.subject,plain_body=excluded.plain_body,"
          "dirty=1,updated_utc_ms=excluded.updated_utc_ms,recipients_to=excluded.recipients_to,"
          "recipients_cc=excluded.recipients_cc,recipients_bcc=excluded.recipients_bcc,"
          "interrupted=excluded.interrupted") &&
      bindText(update.get(), 1, draft.draftId) &&
      bindUnsigned(update.get(), 2, next) &&
      bindText(update.get(), 3, draft.subject) &&
      bindText(update.get(), 4, draft.plainBody) &&
      sqlite3_bind_int64(update.get(), 5, nowMilliseconds()) == SQLITE_OK &&
      bindText(update.get(), 6, draft.to) &&
      bindText(update.get(), 7, draft.cc) &&
      bindText(update.get(), 8, draft.bcc) &&
      sqlite3_bind_int(update.get(), 9, draft.interrupted) == SQLITE_OK &&
      sqlite3_step(update.get()) == SQLITE_DONE &&
      sqlite3_changes(database.get()) == 1 &&
      history.prepare(
          database.get(),
          "INSERT INTO draft_revisions(draft_id,revision,subject,plain_body,updated_utc_ms,"
          "recipients_to,recipients_cc,recipients_bcc) "
          "SELECT draft_id,revision,subject,plain_body,updated_utc_ms,recipients_to,"
          "recipients_cc,recipients_bcc FROM drafts WHERE draft_id=?") &&
      bindText(history.get(), 1, draft.draftId) &&
      sqlite3_step(history.get()) == SQLITE_DONE &&
      sqlite3_changes(database.get()) == 1 &&
      trim.prepare(database.get(),
                   "DELETE FROM draft_revisions WHERE draft_id=? AND revision<=?") &&
      bindText(trim.get(), 1, draft.draftId) &&
      sqlite3_bind_int64(trim.get(), 2, static_cast<qint64>(next) - maximumDraftHistory) ==
          SQLITE_OK &&
      sqlite3_step(trim.get()) == SQLITE_DONE;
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
  const auto opened = impl_->openDraftProfile(scope, database);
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
  Statement insert;
  const auto now = nowMilliseconds();
  if (!insert.prepare(
          database.get(),
          "INSERT INTO outbox(outbox_id,draft_id,binding_receipt,state,created_utc_ms,updated_utc_ms) "
          "VALUES(?,?,?,'queued',?,?)") ||
      !bindText(insert.get(), 1, outboxId) ||
      !bindText(insert.get(), 2, draftId) ||
      !bindText(insert.get(), 3, bindingReceipt) ||
      sqlite3_bind_int64(insert.get(), 4, now) != SQLITE_OK ||
      sqlite3_bind_int64(insert.get(), 5, now) != SQLITE_OK ||
      sqlite3_step(insert.get()) != SQLITE_DONE)
    return {StorageError::StorageFailure, sqliteDetail(database.get())};
  return {};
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
                      "UPDATE outbox SET state=?,updated_utc_ms=? WHERE outbox_id=?") ||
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
  const auto storedItems = impl_->storedItemCount(profile.get());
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
  // Move the empty profile into a private, deterministic quarantine before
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
          {QStringLiteral("conversationView"), preferences.conversationView}};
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
      QStringLiteral("conversationView")};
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
  if (background.metaType().id() != QMetaType::Bool ||
      remote.metaType().id() != QMetaType::Bool ||
      preview.metaType().id() != QMetaType::QString ||
      density.metaType().id() != QMetaType::QString ||
      readingPane.metaType().id() != QMetaType::QString ||
      conversation.metaType().id() != QMetaType::Bool) {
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
  preferences.backgroundEnabled = background.toBool();
  preferences.remoteImagesDefault = remote.toBool();
  preferences.messageListDensity = densityName;
  preferences.readingPane = paneName;
  preferences.conversationView = conversation.toBool();
  return true;
}

} // namespace HyprShelld::Emaild
