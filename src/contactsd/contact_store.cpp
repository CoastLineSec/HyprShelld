#include "contact_store.h"
#include "email_recipients.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QUuid>

#include <fcntl.h>
#include <sqlite3.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <limits>
#include <utility>

namespace HyprShelld::Contacts {
namespace {
constexpr int maxCardBytes = 32 * 1024;
constexpr int maxPageBytes = 512 * 1024;

QVariantMap error(const char *message) {
  return {{"ok", false},
          {"error", QCoreApplication::translate("ContactStore", message)}};
}
QVariantMap unavailable() {
  return error("The local address book is unavailable. Check its permissions "
               "and free disk space, then try again.");
}
QVariantMap stale() {
  return error("This contact changed or is no longer available. Reload it "
               "before editing.");
}

class Statement final {
public:
  Statement(sqlite3 *db, const char *sql) {
    sqlite3_prepare_v2(db, sql, -1, &s_, nullptr);
  }
  ~Statement() { sqlite3_finalize(s_); }
  Statement(const Statement &) = delete;
  Statement &operator=(const Statement &) = delete;
  bool bind(int i, const QByteArray &value) {
    return s_ && sqlite3_bind_text(s_, i, value.constData(), value.size(),
                                   SQLITE_TRANSIENT) == SQLITE_OK;
  }
  bool bind(int i, int value) {
    return s_ && sqlite3_bind_int(s_, i, value) == SQLITE_OK;
  }
  int step() { return s_ ? sqlite3_step(s_) : SQLITE_ERROR; }
  int number() { return sqlite3_column_int(s_, 0); }
  QByteArray text() {
    const auto *data = sqlite3_column_text(s_, 0);
    return data ? QByteArray(reinterpret_cast<const char *>(data),
                             sqlite3_column_bytes(s_, 0))
                : QByteArray{};
  }

private:
  sqlite3_stmt *s_ = nullptr;
};

bool execute(sqlite3 *db, const char *sql) {
  return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

// Never follow a substituted directory, database or journal. Only the final
// application directory is required to be private.
bool privatePath(const QString &path) {
  if (!path.startsWith('/') || path.contains(QChar::Null) || path == "/" ||
      QDir::cleanPath(path) != path)
    return false;
  int dir = ::open("/", O_DIRECTORY | O_CLOEXEC | O_RDONLY);
  if (dir < 0)
    return false;
  const auto closeDir = qScopeGuard([&] { ::close(dir); });
  for (const auto &part : path.split('/', Qt::SkipEmptyParts)) {
    const auto name = QFile::encodeName(part);
    int next = ::openat(dir, name.constData(),
                        O_DIRECTORY | O_CLOEXEC | O_RDONLY | O_NOFOLLOW);
    if (next < 0 && errno == ENOENT) {
      if (::mkdirat(dir, name.constData(), 0700) != 0 && errno != EEXIST)
        return false;
      next = ::openat(dir, name.constData(),
                      O_DIRECTORY | O_CLOEXEC | O_RDONLY | O_NOFOLLOW);
    }
    if (next < 0)
      return false;
    ::close(dir);
    dir = next;
  }
  struct stat st{};
  if (::fstat(dir, &st) != 0 || st.st_uid != ::geteuid() || (st.st_mode & 0077))
    return false;
  for (const auto *name : {"contacts.sqlite-journal", "contacts.sqlite-wal",
                           "contacts.sqlite-shm", "contacts.sqlite"}) {
    if (::fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
      if (errno != ENOENT)
        return false;
      continue;
    }
    if (!S_ISREG(st.st_mode) || st.st_uid != ::geteuid() || st.st_nlink != 1 ||
        (st.st_mode & 0077))
      return false;
    if (QLatin1String(name) == u"contacts.sqlite")
      return true;
  }
  const int file =
      ::openat(dir, "contacts.sqlite",
               O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (file < 0)
    return false;
  ::close(file);
  return true;
}

bool initialize(sqlite3 *db) {
  sqlite3_busy_timeout(db, 1500);
  sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 1024 * 1024);
  if (!execute(db, "PRAGMA trusted_schema=OFF; PRAGMA foreign_keys=ON; PRAGMA "
                   "temp_store=MEMORY; PRAGMA synchronous=FULL;"))
    return false;
  int version;
  {
    Statement schema(db, "PRAGMA user_version");
    if (schema.step() != SQLITE_ROW)
      return false;
    version = schema.number();
  }
  if (version == 0) {
    // Create the search projection and its source atomically. A future schema
    // must migrate existing cards before advancing user_version.
    if (!execute(db, R"SQL(
    BEGIN IMMEDIATE;
    CREATE TABLE cards(
        id TEXT PRIMARY KEY,
        revision INTEGER NOT NULL CHECK(revision>0),
        deleted INTEGER NOT NULL CHECK(deleted IN (0,1)),
        favorite INTEGER NOT NULL CHECK(favorite IN (0,1)),
        sort_key TEXT NOT NULL,
        search_key TEXT NOT NULL,
        card TEXT NOT NULL
    ) STRICT;
    CREATE INDEX cards_by_name ON cards(deleted,sort_key,id);
    PRAGMA user_version=1;
    COMMIT;
    )SQL"))
      return false;
  } else if (version != 1)
    return false;
  return execute(db, "PRAGMA journal_mode=WAL");
}

sqlite3 *openStore(const QString &dir) {
  if (!privatePath(dir))
    return nullptr;
  sqlite3 *db = nullptr;
  const auto file = QFile::encodeName(dir + "/contacts.sqlite");
  if (sqlite3_open_v2(file.constData(), &db,
                      SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOFOLLOW,
                      nullptr) != SQLITE_OK ||
      !initialize(db)) {
    sqlite3_close(db);
    return nullptr;
  }
  return db;
}

bool validText(const QJsonValue &value, int limit, bool multiline = false) {
  if (value.isUndefined())
    return true;
  if (!value.isString())
    return false;
  const auto text = value.toString();
  if (text.size() > limit || !text.isValidUtf16())
    return false;
  for (const auto c : text) {
    if (multiline && (c == u'\n' || c == u'\t'))
      continue;
    if (c.category() == QChar::Other_Control || c == QChar::LineSeparator ||
        c == QChar::ParagraphSeparator)
      return false;
  }
  return true;
}

QString fold(const QString &s) {
  return s.simplified().normalized(QString::NormalizationForm_C).toCaseFolded();
}

QString digits(const QString &value) {
  QString result;
  for (const auto c : value) {
    if (c.isDigit())
      result.append(c);
  }
  return result;
}

const char *normalize(QJsonObject &card, QString &search) {
  static const QStringList allowed{
      "id",       "revision",     "deleted",   "company",    "firstName",
      "lastName", "organization", "jobTitle",  "notes",      "favorite",
      "emails",   "phones",       "addresses", "displayName"};
  for (const auto &key : card.keys()) {
    if (!allowed.contains(key))
      return "Unsupported contact field. Reload the address book.";
  }
  for (const auto *key : {"company", "favorite"}) {
    if (card.contains(key) && !card.value(key).isBool())
      return "Invalid contact setting.";
    card.insert(key, card.value(key).toBool());
  }
  QStringList terms;
  for (const auto *key :
       {"firstName", "lastName", "organization", "jobTitle", "notes"}) {
    const auto value = card.value(key);
    const bool notes = QLatin1String(key) == u"notes";
    if (!validText(value, notes ? 8192 : 256, notes))
      return "A contact field is too long or contains invalid text.";
    const auto text = notes ? value.toString() : value.toString().trimmed();
    card.insert(key, text);
    if (!notes)
      terms.append(text);
  }
  const auto name = (card.value("firstName").toString() + " " +
                     card.value("lastName").toString())
                        .trimmed();
  const auto org = card.value("organization").toString();
  QString display =
      card.value("company").toBool() && !org.isEmpty() ? org : name;
  if (display.isEmpty())
    display = org;
  for (const auto *key : {"emails", "phones", "addresses"}) {
    const auto input = card.value(key);
    if (!input.isUndefined() &&
        (!input.isArray() || input.toArray().size() > 32))
      return "Use up to 32 entries of each type.";
    const auto rows = input.toArray();
    QJsonArray saved;
    const bool email = QLatin1String(key) == u"emails",
               phone = QLatin1String(key) == u"phones";
    const int limit = email ? 254 : phone ? 128 : 2048;
    for (const auto &row : rows) {
      auto item = row.toObject();
      if (!item.contains("value") || item.size() > 1 + item.contains("label") ||
          !validText(item.value("label"), 64) ||
          !validText(item.value("value"), limit, !email && !phone))
        return "Check the contact labels and values.";
      const auto value = item.value("value").toString().trimmed();
      if (value.isEmpty())
        continue;
      if (email && EmailRecipients::mailbox(value).address != value)
        return "Enter a valid email address.";
      if (phone) {
        const auto number = digits(value);
        if (number.isEmpty())
          return "Enter a phone number with at least one digit.";
        terms.append(number);
      }
      item.insert("label", item.value("label").toString().trimmed());
      item.insert("value", value);
      saved.append(item);
      terms.append(value);
      if ((email || phone) && display.isEmpty())
        display = value;
    }
    card.insert(key, saved);
  }
  if (display.isEmpty())
    return "Enter a name, organization, email address or phone number.";
  card.insert("displayName", display);
  search = fold(terms.join(' '));
  return nullptr;
}

QVariantMap listCards(sqlite3 *db, const QJsonObject &r) {
  const auto offset =
      r.value("offset").isUndefined() ? 0 : r.value("offset").toInt(-1);
  const auto limit =
      r.value("limit").isUndefined() ? 100 : r.value("limit").toInt(-1);
  const auto filter = r.value("filter").toString("all");
  if (offset < 0 || limit < 1 || limit > 100 ||
      !validText(r.value("query"), 256) ||
      (r.contains("filter") && !r.value("filter").isString()) ||
      (filter != "all" && filter != "favorites" && filter != "trash"))
    return error("Invalid address book search.");
  const auto query = fold(r.value("query").toString()).toUtf8();
  const auto bind = [&](Statement &s) {
    return s.bind(1, filter == "trash") && s.bind(2, filter == "favorites") &&
           s.bind(3, query);
  };
  constexpr auto predicate =
      " FROM cards WHERE deleted=?1 AND (?2=0 OR favorite=1) AND (?3='' OR "
      "instr(search_key,?3)>0)";
  Statement count(db, (QByteArray("SELECT count(*)") + predicate).constData());
  if (!bind(count) || count.step() != SQLITE_ROW)
    return unavailable();
  const int total = count.number();
  // The count statement holds the read snapshot until the page is complete.
  Statement page(db, (QByteArray("SELECT card") + predicate +
                      " ORDER BY sort_key,id LIMIT ?4 OFFSET ?5")
                         .constData());
  if (!bind(page) || !page.bind(4, limit) || !page.bind(5, offset))
    return unavailable();
  QVariantList items;
  int bytes = 0;
  for (;;) {
    const int state = page.step();
    if (state == SQLITE_DONE)
      break;
    if (state != SQLITE_ROW)
      return unavailable();
    const auto raw = page.text();
    if (raw.size() > maxCardBytes)
      return unavailable();
    bytes += raw.size();
    if (bytes > maxPageBytes)
      break;
    const auto card = QJsonDocument::fromJson(raw).object();
    if (card.isEmpty())
      return unavailable();
    items.append(card.toVariantMap());
  }
  return {{"ok", true}, {"total", total}, {"items", items}};
}

QVariantMap changeCard(sqlite3 *db, const QJsonObject &r) {
  const auto action = r.value("action").toString();
  const bool save = action == "save", get = action == "get";
  const auto input = save ? r.value("card").toObject() : r;
  const auto id = input.value("id").toString();
  const auto revision =
      input.contains("revision") ? input.value("revision").toInt(-1) : 0;
  const bool create = save && id.isEmpty() && revision == 0;
  if ((input.contains("id") && !input.value("id").isString()) ||
      (!create &&
       (QUuid(id).isNull() || revision < 0 || (!get && revision == 0))))
    return error("Invalid contact reference.");
  if (!get && !execute(db, "BEGIN IMMEDIATE"))
    return unavailable();
  auto rollback = qScopeGuard([&] {
    if (!get)
      execute(db, "ROLLBACK");
  });
  QJsonObject card;
  if (!create) {
    Statement lookup(db, "SELECT card FROM cards WHERE id=?1");
    if (!lookup.bind(1, id.toUtf8()))
      return unavailable();
    const int state = lookup.step();
    if (state == SQLITE_DONE)
      return stale();
    if (state != SQLITE_ROW)
      return unavailable();
    card = QJsonDocument::fromJson(lookup.text()).object();
    if (card.value("id").toString() != id ||
        card.value("revision").toInt() <= 0 || !card.value("deleted").isBool())
      return unavailable();
    if (revision && card.value("revision").toInt() != revision)
      return stale();
    if (get)
      return {{"ok", true}, {"card", card.toVariantMap()}};
    if (card.value("deleted").toBool() != (action == "restore"))
      return stale();
  }
  if (revision == std::numeric_limits<int>::max())
    return unavailable();
  if (save) {
    for (auto it = input.constBegin(); it != input.constEnd(); ++it)
      card.insert(it.key(), it.value());
  }
  const auto uuid =
      create ? QUuid::createUuid().toString(QUuid::WithoutBraces) : id;
  card.insert("id", uuid);
  card.insert("revision", revision + 1);
  card.insert("deleted", action == "trash");
  QString search;
  if (auto problem = normalize(card, search))
    return error(problem);
  const auto raw = QJsonDocument(card).toJson(QJsonDocument::Compact);
  if (raw.size() > maxCardBytes)
    return error(
        "This card is too large. Shorten the text or remove some entries.");
  constexpr auto insert = R"SQL(
    INSERT INTO cards(id,revision,deleted,favorite,sort_key,search_key,card)
    VALUES(?1,?2,?3,?4,?5,?6,?7)
  )SQL";
  constexpr auto update = R"SQL(
    UPDATE cards SET revision=?2,deleted=?3,favorite=?4,
                     sort_key=?5,search_key=?6,card=?7
    WHERE id=?1 AND revision=?2-1
  )SQL";
  Statement write(db, create ? insert : update);
  if (!write.bind(1, uuid.toUtf8()) || !write.bind(2, revision + 1) ||
      !write.bind(3, action == "trash") ||
      !write.bind(4, card.value("favorite").toBool()) ||
      !write.bind(5, fold(card.value("displayName").toString()).toUtf8()) ||
      !write.bind(6, search.toUtf8()) || !write.bind(7, raw) ||
      write.step() != SQLITE_DONE || sqlite3_changes(db) != 1 ||
      !execute(db, "COMMIT"))
    return unavailable();
  rollback.dismiss();
  return {{"ok", true}, {"card", card.toVariantMap()}};
}
} // namespace

ContactStore::ContactStore(QString dataDir) : dataDir_(std::move(dataDir)) {}
ContactStore::~ContactStore() { sqlite3_close(db_); }

QVariantMap ContactStore::request(const QVariantMap &request) {
  const auto r = QJsonObject::fromVariantMap(request);
  const auto action = r.value("action").toString();
  if (action != "list" && action != "get" && action != "save" &&
      action != "trash" && action != "restore")
    return error("Unknown contact action.");
  if (!db_)
    db_ = openStore(dataDir_);
  if (!db_)
    return unavailable();
  return action == "list" ? listCards(db_, r) : changeCard(db_, r);
}
} // namespace HyprShelld::Contacts
