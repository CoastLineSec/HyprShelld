#include "contact_store.h"
#include "contact_sql.h"
#include "email_recipients.h"
#include "protocol.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSet>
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
constexpr int maxCardBytes = 64 * 1024;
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
    version = 1;
  }
  if (version == 1) {
    if (!execute(db, R"SQL(
      BEGIN IMMEDIATE;
      CREATE TABLE memberships(
          id TEXT NOT NULL REFERENCES cards(id) ON DELETE CASCADE,
          name_key TEXT NOT NULL,
          name TEXT NOT NULL,
          PRIMARY KEY (id, name_key)
      ) STRICT;
      CREATE INDEX members_by_name ON memberships(name_key, id);
      CREATE TABLE smart_lists(
          name_key TEXT PRIMARY KEY,
          name TEXT NOT NULL,
          query TEXT NOT NULL
      ) STRICT;
      CREATE TABLE personal(
          singleton INTEGER PRIMARY KEY CHECK(singleton=1),
          id TEXT NOT NULL REFERENCES cards(id) ON DELETE CASCADE
      ) STRICT;
      CREATE TABLE links(
          id TEXT PRIMARY KEY REFERENCES cards(id) ON DELETE CASCADE,
          group_id TEXT NOT NULL
      ) STRICT;
      CREATE INDEX linked_sources ON links(group_id,id);
      PRAGMA user_version=2;
      COMMIT;
    )SQL"))
      return false;
    version = 2;
  }
  if (version == 2) {
    if (!execute(db, R"SQL(
      BEGIN IMMEDIATE;
      CREATE TABLE email_grants(
         profile TEXT PRIMARY KEY,
         label TEXT NOT NULL
      ) STRICT;
      PRAGMA user_version=3;
      COMMIT;
    )SQL"))
      return false;
    version = 3;
  }
  if (version == 3) {
    if (!execute(db, R"SQL(
      BEGIN IMMEDIATE;
      CREATE TABLE books(key TEXT PRIMARY KEY, info TEXT NOT NULL, active INTEGER NOT NULL) STRICT;
      CREATE TABLE records(
        id TEXT PRIMARY KEY, book TEXT NOT NULL REFERENCES books(key) ON DELETE CASCADE,
        remote TEXT NOT NULL, record TEXT NOT NULL, card TEXT NOT NULL, sort_key TEXT NOT NULL,
        search_key TEXT NOT NULL, deleted INTEGER NOT NULL, pending INTEGER NOT NULL,
        conflict INTEGER NOT NULL, UNIQUE(book,remote)
      ) STRICT;
      CREATE INDEX records_by_name ON records(book,sort_key,id);
      CREATE TABLE book_grants(
        profile TEXT NOT NULL, book TEXT NOT NULL REFERENCES books(key) ON DELETE CASCADE,
        label TEXT NOT NULL, PRIMARY KEY(profile, book)
      ) STRICT;
      PRAGMA user_version=4;
      COMMIT;
    )SQL"))
      return false;
    version = 4;
  }
  if (version == 4) {
    if (!execute(db, R"SQL(
      BEGIN IMMEDIATE;
      CREATE TABLE book_preferences(
        singleton INTEGER PRIMARY KEY CHECK(singleton=1),
        default_key TEXT NOT NULL, default_label TEXT NOT NULL
      ) STRICT;
      DROP INDEX cards_by_name;
      CREATE INDEX cards_by_name ON cards(deleted,sort_key,id,favorite,search_key);
      PRAGMA user_version=5;
      COMMIT;
    )SQL"))
      return false;
  } else if (version != 5)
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

bool validPhoto(const QJsonValue &photo) {
  if (photo.isUndefined())
    return true;
  if (!photo.isString())
    return false;
  const auto text = photo.toString();
  if (text.isEmpty())
    return true;
  constexpr auto prefix = u"data:image/jpeg;base64,";
  if (!text.startsWith(prefix) || text.size() > 16384)
    return false;
  auto bytes =
      QByteArray::fromBase64(text.sliced(QStringView(prefix).size()).toLatin1(),
                             QByteArray::AbortOnBase64DecodingErrors);
  if (!bytes.startsWith("\xff\xd8\xff") || !bytes.endsWith("\xff\xd9") ||
      text != prefix + QString::fromLatin1(bytes.toBase64()))
    return false;
  QBuffer input(&bytes);
  if (!input.open(QIODevice::ReadOnly))
    return false;
  QImageReader reader(&input, "jpeg");
  reader.setAutoDetectImageFormat(false);
  const auto size = reader.size();
  return !size.isEmpty() && size.width() <= 512 && size.height() <= 512 &&
         !reader.read().isNull();
}

QJsonObject storedCard(const QByteArray &raw) {
  if (raw.size() > maxCardBytes)
    return {};
  auto card = QJsonDocument::fromJson(raw).object();
  // Storage damage must never turn the image source into a local path or URL.
  if (QUuid(card.value("id").toString()).isNull() ||
      card.value("revision").toInt() <= 0 || !card.value("deleted").isBool())
    return {};
  if (!validPhoto(card.value("photo")))
    card.remove("photo");
  return card;
}

bool validDate(const QString &text) {
  // A leap year allows a February 29 birthday with an unspecified year.
  const auto full = text.startsWith("--") ? "2000" + text.mid(1) : text;
  const auto date = QDate::fromString(full, Qt::ISODate);
  return date.isValid() && date.toString(Qt::ISODate) == full;
}

const char *normalizeExtras(QJsonObject &card, QStringList &terms) {
  if (!validText(card.value("privateNote"), 8192, true))
    return "Check the private note. It can contain up to 8192 characters.";
  if (!validPhoto(card.value("photo")))
    return "Choose a smaller JPEG image for this contact.";
  const auto names = card.value("lists");
  if (!names.isUndefined() && (!names.isArray() || names.toArray().size() > 32))
    return "Use up to 32 lists per contact.";
  QSet<QString> seen;
  QJsonArray lists;
  for (const auto &value : names.toArray()) {
    const auto name = value.toString().simplified();
    if (!validText(value, 64) || name.isEmpty())
      return "Check the list name. Names can contain up to 64 characters.";
    if (!seen.contains(fold(name)))
      lists.append(name);
    seen.insert(fold(name));
  }
  card.insert("lists", lists);
  const auto details = card.value("details");
  if (!details.isUndefined() &&
      (!details.isArray() || details.toArray().size() > 64))
    return "Use up to 64 additional fields per contact.";
  QJsonArray cleaned;
  for (const auto &value : details.toArray()) {
    const auto field = value.toObject();
    const auto type = field.value("type").toString().trimmed();
    const auto text = field.value("value").toString().trimmed();
    if (type.isEmpty() || !field.contains("value") ||
        field.size() > 2 + field.contains("label") ||
        !validText(field.value("type"), 48) ||
        !validText(field.value("label"), 64) ||
        !validText(field.value("value"), 1024))
      return "Check the labels and values in additional fields.";
    if (text.isEmpty())
      continue;
    if ((type == "birthday" || type == "anniversary") && !validDate(text))
      return "Use a real date in YYYY-MM-DD or --MM-DD format.";
    cleaned.append(
        QJsonObject{{"type", type},
                    {"label", field.value("label").toString().trimmed()},
                    {"value", text}});
    terms.append(text);
  }
  card.insert("details", cleaned);
  return nullptr;
}

const char *normalize(QJsonObject &card, QString &search, bool requireLabel = true) {
  static const QStringList allowed{
      "id",       "revision",     "deleted",   "company",     "firstName",
      "lastName", "organization", "jobTitle",  "notes",       "favorite",
      "emails",   "phones",       "addresses", "displayName", "lists",
      "details",  "privateNote",  "photo"};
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
  if (const auto *problem = normalizeExtras(card, terms))
    return problem;
  const auto detail = [&](const char *kind) {
    for (const auto &field : card.value("details").toArray())
      if (field.toObject().value("type").toString() == kind)
        return field.toObject().value("value").toString();
    return QString{};
  };
  const auto name =
      QStringList{detail("prefix"), card.value("firstName").toString(),
                  detail("middleName"), card.value("lastName").toString(),
                  detail("suffix")}
          .join(' ')
          .simplified();
  terms.append(name);
  const auto org = card.value("organization").toString();
  QString display =
      card.value("company").toBool() && !org.isEmpty() ? org : name;
  if (display.isEmpty())
    display = org;
  if (display.isEmpty())
    display = detail("nickname");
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
  if (requireLabel && display.isEmpty())
    return "Enter a name, organization, email address or phone number.";
  card.insert("displayName", display);
  search = fold(terms.join(' '));
  return nullptr;
}

bool addLinks(sqlite3 *db, QJsonObject &card) {
  QJsonArray ids;
  if (!card.value("deleted").toBool()) {
    Statement links(db, R"SQL(
      SELECT l.id FROM links l JOIN cards c ON c.id=l.id
      WHERE l.group_id=(SELECT group_id FROM links WHERE id=?1)
      AND l.id!=?1 AND c.deleted=0 ORDER BY l.id=l.group_id DESC,l.id
    )SQL");
    if (!links.bind(1, card.value("id").toString().toUtf8()))
      return false;
    int state;
    while ((state = links.step()) == SQLITE_ROW) {
      if (ids.size() >= 6)
        return false;
      ids.append(QString::fromUtf8(links.text()));
    }
    if (state != SQLITE_DONE)
      return false;
  }
  card.insert("linkedIds", ids);
  return true;
}

bool memberships(sqlite3 *db, const QByteArray &id, const QJsonArray &lists) {
  Statement clear(db, "DELETE FROM memberships WHERE id=?1");
  if (!clear.bind(1, id) || clear.step() != SQLITE_DONE)
    return false;
  for (const auto &entry : lists) {
    const auto name = entry.toString();
    Statement add(db,
                  "INSERT INTO memberships(id,name_key,name) VALUES(?1,?2,?3)");
    if (!add.bind(1, id) || !add.bind(2, fold(name).toUtf8()) ||
        !add.bind(3, name.toUtf8()) || add.step() != SQLITE_DONE)
      return false;
  }
  return true;
}

bool catalog(sqlite3 *db, QVariantMap &page, const QString &smartList,
             QString &query) {
  Statement names(
      db, "SELECT min(name) FROM memberships WHERE id NOT IN "
          "(SELECT id FROM cards WHERE deleted=1) "
          "GROUP BY name_key ORDER BY name_key LIMIT 129");
  QVariantList lists;
  int state;
  while ((state = names.step()) == SQLITE_ROW)
    lists.append(QString::fromUtf8(names.text()));
  if (state != SQLITE_DONE || lists.size() > 128)
    return false;
  page.insert("lists", lists);
  Statement smart(db, "SELECT name,query FROM smart_lists ORDER BY name_key");
  QVariantList saved;
  while ((state = smart.step()) == SQLITE_ROW) {
    const auto name = QString::fromUtf8(smart.text());
    const auto search = QString::fromUtf8(smart.text(1));
    saved.append(QVariantMap{{"name", name}, {"query", search}});
    if (fold(name) == smartList)
      query = fold(search);
  }
  if (state != SQLITE_DONE)
    return false;
  page.insert("smartLists", saved);
  Statement personal(
      db, "SELECT id FROM personal JOIN cards USING(id) WHERE deleted=0");
  state = personal.step();
  if (state != SQLITE_ROW && state != SQLITE_DONE)
    return false;
  page.insert("myCardId", state == SQLITE_ROW
                              ? QString::fromUtf8(personal.text())
                              : QString{});
  return true;
}

QVariantMap listCards(sqlite3 *db, const QJsonObject &r, bool onlineReady) {
  const auto offset =
      r.value("offset").isUndefined() ? 0 : r.value("offset").toInt(-1);
  const auto limit =
      r.value("limit").isUndefined() ? 100 : r.value("limit").toInt(-1);
  const auto filter = r.value("filter").toString("all");
  if (offset < 0 || limit < 1 || limit > 100 ||
      !validText(r.value("query"), 256) || !validText(r.value("list"), 64) ||
      !validText(r.value("smartList"), 64) ||
      (r.contains("unified") && !r.value("unified").isBool()) ||
      (r.contains("filter") && !r.value("filter").isString()) ||
      (filter != "all" && filter != "favorites" && filter != "trash" &&
       filter != "me"))
    return error("Invalid address book search.");
  const auto query = fold(r.value("query").toString()).toUtf8();
  const auto list = fold(r.value("list").toString()).toUtf8();
  const auto smartList = fold(r.value("smartList").toString());
  const bool unified = r.value("unified").toBool() && filter == "all" &&
                       query.isEmpty() && list.isEmpty() && smartList.isEmpty();
  if (!execute(db, "BEGIN"))
    return unavailable();
  const auto snapshot = qScopeGuard([&] { execute(db, "ROLLBACK"); });
  QVariantMap result{{"ok", true}};
  QString smartQuery;
  if (!catalog(db, result, smartList, smartQuery))
    return unavailable();
  if (!smartList.isEmpty() && smartQuery.isEmpty())
    return error("The smart list is no longer available.");
  const auto bind = [&](Statement &s) {
    return s.bind(1, filter == "trash") && s.bind(2, filter == "favorites") &&
           s.bind(3, query) && s.bind(4, list) &&
           s.bind(5, smartQuery.toUtf8()) && s.bind(6, filter == "me");
  };
  QByteArray predicate = R"SQL(
    FROM cards c WHERE deleted=?1 AND (?2=0 OR favorite=1)
    AND (?3='' OR instr(search_key,?3)>0)
    AND (?4='' OR c.id IN (SELECT id FROM memberships WHERE name_key=?4))
    AND (?5='' OR instr(search_key,?5)>0)
    AND (?6=0 OR c.id IN (SELECT id FROM personal))
  )SQL";
  bool includeOnline = onlineReady && r.value("unified").toBool() &&
                       filter == "all" && list.isEmpty() && smartList.isEmpty();
  if (includeOnline) {
    Statement active(db, "SELECT 1 FROM books WHERE active=1 LIMIT 1");
    const auto state = active.step();
    if (state != SQLITE_ROW && state != SQLITE_DONE)
      return unavailable();
    includeOnline = state == SQLITE_ROW;
  }
  // Keep the full card (including pictures and notes) out of counts,
  // sorting and offset scans. Fetch JSON only for the selected page.
  if (includeOnline) {
    predicate.replace("FROM cards c", R"SQL(FROM (
        SELECT id,rowid AS local_row,NULL AS remote_row,deleted,favorite,sort_key,search_key FROM cards
        UNION ALL
        SELECT id,NULL,remote_row,0,0,sort_key,search_key FROM (
          SELECT r.id,r.rowid AS remote_row,r.sort_key,r.search_key,
            row_number() OVER (PARTITION BY CASE json_extract(b.info,'$.provider')
              WHEN 'fastmail-jmap' THEN json_extract(b.info,'$.generation') ELSE b.key END, r.remote
              ORDER BY r.pending DESC,json_extract(b.info,'$.lastSync') DESC,r.id) AS position
          FROM records r JOIN books b ON b.key=r.book WHERE b.active=1 AND r.deleted=0
        ) WHERE position=1
    ) c)SQL");
  }
  // A link is presentation metadata. Searches still find each matching
  // source and editing always targets exactly one record.
  if (unified)
    predicate += R"SQL(
    AND c.id NOT IN (
      SELECT id FROM (
        SELECT l.id,row_number() OVER(PARTITION BY l.group_id ORDER BY l.id=l.group_id DESC,l.id) AS position
        FROM links l JOIN cards active ON active.id=l.id WHERE active.deleted=0
      ) WHERE position>1
    )
  )SQL";
  Statement count(db, ("SELECT count(*)" + predicate).constData());
  if (!bind(count) || count.step() != SQLITE_ROW)
    return unavailable();
  result.insert("total", count.number());
  const QByteArray window = predicate + " ORDER BY sort_key,id LIMIT ?7 OFFSET ?8";
  const QByteArray sql = includeOnline
      ? R"SQL(SELECT CASE WHEN local_row IS NOT NULL THEN
                    (SELECT card FROM cards WHERE rowid=local_row)
                  ELSE (SELECT json_set(r.card,'$.bookKey',b.key,'$.bookLabel',json_extract(b.info,'$.label'),
                       '$.accountLabel',json_extract(b.info,'$.accountLabel'))
                       FROM records r JOIN books b ON b.key=r.book WHERE r.rowid=remote_row)
                  END FROM (SELECT local_row,remote_row,sort_key,id)SQL" + window + ") ORDER BY sort_key,id"
      : "SELECT card FROM cards WHERE rowid IN (SELECT rowid" + window + ") ORDER BY sort_key,id";
  Statement page(db, sql.constData());
  if (!bind(page) || !page.bind(7, limit) || !page.bind(8, offset))
    return unavailable();
  QVariantList items;
  int bytes = 0;
  for (;;) {
    const int state = page.step();
    if (state == SQLITE_DONE)
      break;
    if (state != SQLITE_ROW)
      return unavailable();
    auto card = storedCard(page.text());
    if (card.isEmpty() || !addLinks(db, card))
      return unavailable();
    bytes += QJsonDocument(card).toJson(QJsonDocument::Compact).size() + 1;
    if (bytes > maxPageBytes)
      break;
    items.append(card.toVariantMap());
  }
  result.insert("items", items);
  return result;
}

bool active(sqlite3 *db, const QByteArray &id) {
  Statement s(db, "SELECT 1 FROM cards WHERE id=?1 AND deleted=0");
  return s.bind(1, id) && s.step() == SQLITE_ROW;
}

QVariantMap setLink(sqlite3 *db, const QJsonObject &r) {
  const auto id = r.value("id").toString().toUtf8(),
             other = r.value("otherId").toString().toUtf8();
  if (id == other || !active(db, id) || !active(db, other))
    return stale();
  if (r.value("action") == "unlink") {
    Statement detach(db, "DELETE FROM links WHERE id=?2 AND group_id=(SELECT "
                         "group_id FROM links WHERE id=?1)");
    if (!detach.bind(1, id) || !detach.bind(2, other) ||
        detach.step() != SQLITE_DONE)
      return unavailable();
    if (sqlite3_changes(db) != 1)
      return stale();
    // If the designated source leaves, the surviving group needs a new
    // primary so that linking the detached source elsewhere cannot rejoin it.
    Statement promote(db, "UPDATE links SET group_id=?1 WHERE group_id=?2");
    if (!promote.bind(1, id) || !promote.bind(2, other) ||
        promote.step() != SQLITE_DONE)
      return unavailable();
    if (!execute(db, "DELETE FROM links WHERE group_id IN (SELECT group_id "
                     "FROM links GROUP BY group_id HAVING count(*)=1)"))
      return unavailable();
  } else {
    Statement members(db, R"SQL(
      SELECT id FROM links WHERE group_id IN (SELECT group_id FROM links WHERE id IN (?1,?2))
      UNION SELECT ?1 UNION SELECT ?2
    )SQL");
    if (!members.bind(1, id) || !members.bind(2, other))
      return unavailable();
    QList<QByteArray> ids;
    int state;
    while ((state = members.step()) == SQLITE_ROW)
      ids.append(members.text());
    if (state != SQLITE_DONE)
      return unavailable();
    if (ids.size() > 7)
      return error("A linked contact can have up to seven source cards.");
    for (const auto &source : ids) {
      Statement link(db,
                     "INSERT OR REPLACE INTO links(id,group_id) VALUES(?1,?2)");
      if (!link.bind(1, source) || !link.bind(2, id) ||
          link.step() != SQLITE_DONE)
        return unavailable();
    }
  }
  return {{"ok", true}};
}

QVariantMap shareEmail(sqlite3 *db, const QJsonObject &r) {
  const auto key = r.value("profile").toString();
  if (!validEmailProfile(key) || !r.value("allowed").isBool())
    return error("Select an active email profile.");
  if (!r.value("allowed").toBool()) {
    Statement revoke(db, "DELETE FROM email_grants WHERE profile=?1");
    if (!revoke.bind(1, key.toLatin1()) || revoke.step() != SQLITE_DONE)
      return unavailable();
  } else {
    const auto label = r.value("label").toString().simplified();
    if (label.isEmpty() || !validText(r.value("label"), 256))
      return error("Check this email profile name.");
    Statement grant(db, "INSERT OR REPLACE INTO email_grants VALUES(?1,?2)");
    if (!grant.bind(1, key.toLatin1()) || !grant.bind(2, label.toUtf8()) ||
        grant.step() != SQLITE_DONE)
      return unavailable();
    Statement count(db, "SELECT count(*) FROM email_grants");
    if (count.step() != SQLITE_ROW)
      return unavailable();
    if (count.number() > 128)
      return error("Remove an old email permission before adding another.");
  }
  return {{"ok", true}};
}

QVariantMap emailGrants(sqlite3 *db) {
  Statement rows(db, "SELECT profile,label FROM email_grants ORDER BY "
                     "label,profile LIMIT 128");
  QVariantList grants;
  int state;
  while ((state = rows.step()) == SQLITE_ROW) {
    grants.append(QVariantMap{{"profile", QString::fromLatin1(rows.text())},
                              {"label", QString::fromUtf8(rows.text(1))}});
  }
  if (state != SQLITE_DONE)
    return unavailable();
  return {{"ok", true}, {"grants", grants}};
}

QVariantMap organize(sqlite3 *db, const QJsonObject &r) {
  const auto action = r.value("action").toString();
  if (action == "shareEmail")
    return shareEmail(db, r);
  if (action == "link" || action == "unlink")
    return setLink(db, r);
  if (action == "myCard") {
    if (!r.value("id").isString())
      return stale();
    const auto id = r.value("id").toString().toUtf8();
    if (id.isEmpty()) {
      if (!execute(db, "DELETE FROM personal"))
        return unavailable();
    } else {
      if (!active(db, id))
        return stale();
      Statement choose(db, "INSERT OR REPLACE INTO personal VALUES(1,?1)");
      if (!choose.bind(1, id) || choose.step() != SQLITE_DONE)
        return unavailable();
    }
  } else {
    const auto name = r.value("name").toString().simplified();
    const auto key = fold(name).toUtf8();
    if (name.isEmpty() || !validText(r.value("name"), 64))
      return error("Enter a list name of up to 64 characters.");
    if (action == "saveSmartList") {
      const auto query = r.value("query").toString().simplified();
      if (query.isEmpty() || !validText(r.value("query"), 256))
        return error("Enter a search of up to 256 characters.");
      Statement duplicate(db, "SELECT 1 FROM smart_lists WHERE name_key=?1");
      if (!duplicate.bind(1, key))
        return unavailable();
      if (duplicate.step() == SQLITE_ROW)
        return error("Choose another smart list name.");
      Statement save(db, "INSERT INTO smart_lists VALUES(?1,?2,?3)");
      if (!save.bind(1, key) || !save.bind(2, name.toUtf8()) ||
          !save.bind(3, query.toUtf8()) || save.step() != SQLITE_DONE)
        return unavailable();
      Statement count(db, "SELECT count(*) FROM smart_lists");
      if (count.step() != SQLITE_ROW)
        return unavailable();
      if (count.number() > 64)
        return error("Keep up to 64 smart lists.");
    } else {
      Statement clear(db, "DELETE FROM smart_lists WHERE name_key=?1");
      if (!clear.bind(1, key) || clear.step() != SQLITE_DONE)
        return unavailable();
    }
  }
  return {{"ok", true}};
}

bool writeCard(sqlite3 *db, const QJsonObject &card, const QString &search,
               const QByteArray &raw, bool create, bool save) {
  const auto uuid = card.value("id").toString();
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
  if (!write.bind(1, uuid.toUtf8()) ||
      !write.bind(2, card.value("revision").toInt()) ||
      !write.bind(3, card.value("deleted").toBool()) ||
      !write.bind(4, card.value("favorite").toBool()) ||
      !write.bind(5, fold(card.value("displayName").toString()).toUtf8()) ||
      !write.bind(6, search.toUtf8()) || !write.bind(7, raw) ||
      write.step() != SQLITE_DONE || sqlite3_changes(db) != 1)
    return false;
  if (save && !memberships(db, uuid.toUtf8(), card.value("lists").toArray()))
    return false;
  return true;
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
    card = storedCard(lookup.text());
    if (card.value("id").toString() != id)
      return unavailable();
    if (revision && card.value("revision").toInt() != revision)
      return stale();
    if (get) {
      if (!addLinks(db, card))
        return unavailable();
      return {{"ok", true}, {"card", card.toVariantMap()}};
    }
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
  card.remove("linkedIds");
  QString search;
  if (auto problem = normalize(card, search))
    return error(problem);
  const auto raw = QJsonDocument(card).toJson(QJsonDocument::Compact);
  if (raw.size() > maxCardBytes)
    return error(
        "This card is too large. Shorten the text or remove some entries.");
  if (!writeCard(db, card, search, raw, create, save))
    return unavailable();
  if (!card.value("lists").toArray().isEmpty() && action != "trash") {
    Statement count(db, "SELECT count(DISTINCT name_key) FROM memberships "
                        "WHERE id NOT IN (SELECT id FROM cards WHERE deleted=1)");
    if (count.step() != SQLITE_ROW)
      return unavailable();
    if (count.number() > 128)
      return error("Use up to 128 different list names.");
  }
  if (!addLinks(db, card) || !execute(db, "COMMIT"))
    return unavailable();
  rollback.dismiss();
  return {{"ok", true}, {"card", card.toVariantMap()}};
}
constexpr int maxTransferBytes = 16 * 1024 * 1024;

QVariantMap invalidBackup() {
  return error(
      "This backup is incomplete, invalid or from an unsupported version.");
}

QVariantMap backup(sqlite3 *db) {
  QJsonArray cards, groups, smartLists;
  qsizetype bytes = 0;
  int state;
  // Stop before decoding tens of thousands of cards for a file we cannot
  // export. Recheck the normalized size including metadata below.
  Statement sizes(db, "SELECT length(CAST(card AS BLOB)) FROM cards");
  while ((state = sizes.step()) == SQLITE_ROW) {
    bytes += sizes.number() + 1;
    if (bytes > maxTransferBytes)
      return error("The address book is too large for a 16 MiB backup.");
  }
  if (state != SQLITE_DONE)
    return unavailable();
  bytes = 0;
  Statement rows(db, "SELECT card FROM cards ORDER BY id");
  while ((state = rows.step()) == SQLITE_ROW) {
    auto card = QJsonDocument::fromJson(rows.text()).object();
    QString search;
    if (QUuid(card.value("id").toString()).isNull() ||
        card.value("revision").toInt() <= 0 ||
        !card.value("deleted").isBool() || normalize(card, search))
      return unavailable();
    const auto size = QJsonDocument(card).toJson(QJsonDocument::Compact).size();
    if (size > maxCardBytes)
      return unavailable();
    bytes += size + 1;
    if (bytes > maxTransferBytes)
      return error("The address book is too large for a 16 MiB backup.");
    cards.append(card);
  }
  if (state != SQLITE_DONE)
    return unavailable();
  Statement links(
      db,
      "SELECT group_id,id FROM links ORDER BY group_id,id=group_id DESC,id");
  QString primary;
  QJsonArray group;
  while ((state = links.step()) == SQLITE_ROW) {
    const auto key = QString::fromUtf8(links.text());
    if (key != primary) {
      if (!group.isEmpty())
        groups.append(group);
      primary = key;
      group = {};
    }
    group.append(QString::fromUtf8(links.text(1)));
  }
  if (state != SQLITE_DONE)
    return unavailable();
  if (!group.isEmpty())
    groups.append(group);
  Statement smart(db, "SELECT name,query FROM smart_lists ORDER BY name_key");
  while ((state = smart.step()) == SQLITE_ROW) {
    smartLists.append(QJsonObject{{"name", QString::fromUtf8(smart.text())},
                                  {"query", QString::fromUtf8(smart.text(1))}});
  }
  if (state != SQLITE_DONE)
    return unavailable();
  Statement personal(db, "SELECT id FROM personal");
  state = personal.step();
  if (state != SQLITE_ROW && state != SQLITE_DONE)
    return unavailable();
  const QJsonObject data{{"format", "hyprshelld-contacts"},
                         {"version", 1},
                         {"cards", cards},
                         {"links", groups},
                         {"smartLists", smartLists},
                         {"myCardId", state == SQLITE_ROW
                                          ? QString::fromUtf8(personal.text())
                                          : QString{}}};
  if (QJsonDocument(data).toJson(QJsonDocument::Compact).size() >
      maxTransferBytes)
    return error("The address book is too large for a 16 MiB backup.");
  return {{"ok", true}, {"backup", data.toVariantMap()}};
}

bool validStructure(const QJsonObject &data) {
  if (data.size() != 6 || data.value("format") != "hyprshelld-contacts" ||
      data.value("version").toInt() != 1 || !data.value("cards").isArray() ||
      !data.value("links").isArray() || !data.value("smartLists").isArray() ||
      !data.value("myCardId").isString())
    return false;
  QSet<QString> ids, linked, smart;
  for (const auto &row : data.value("cards").toArray()) {
    const auto item = row.toObject();
    const auto id = item.value("id").toString();
    const QUuid uuid(id);
    if (uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != id ||
        ids.contains(id) || !item.value("deleted").isBool() ||
        item.value("revision").toInt() < 1 ||
        item.value("revision").toInt() >= std::numeric_limits<int>::max() - 1 ||
        !item.value("displayName").isString())
      return false;
    ids.insert(id);
  }
  const auto me = data.value("myCardId").toString();
  if (!me.isEmpty() && !ids.contains(me))
    return false;
  for (const auto &row : data.value("links").toArray()) {
    const auto group = row.toArray();
    if (group.size() < 2 || group.size() > 7)
      return false;
    for (const auto &item : group) {
      const auto id = item.toString();
      if (!ids.contains(id) || linked.contains(id))
        return false;
      linked.insert(id);
    }
  }
  for (const auto &row : data.value("smartLists").toArray()) {
    const auto item = row.toObject();
    const auto name = fold(item.value("name").toString());
    if (item.size() != 2 || name.isEmpty() || smart.contains(name) ||
        smart.size() >= 64 || !validText(item.value("name"), 64) ||
        !validText(item.value("query"), 256) ||
        item.value("query").toString().trimmed().isEmpty())
      return false;
    smart.insert(name);
  }
  return true;
}

bool restoreMetadata(sqlite3 *db, const QJsonObject &data) {
  for (const auto &row : data.value("links").toArray()) {
    const auto group = row.toArray();
    const auto primary = group.first().toString().toUtf8();
    for (const auto &id : group) {
      Statement member(db, "INSERT INTO links VALUES(?1,?2)");
      if (!member.bind(1, id.toString().toUtf8()) || !member.bind(2, primary) ||
          member.step() != SQLITE_DONE)
        return false;
    }
  }
  for (const auto &row : data.value("smartLists").toArray()) {
    auto request = row.toObject();
    request.insert("action", "saveSmartList");
    if (!organize(db, request).value("ok").toBool())
      return false;
  }
  const auto me = data.value("myCardId").toString();
  if (me.isEmpty())
    return true;
  Statement personal(db, "INSERT INTO personal VALUES(1,?1)");
  return personal.bind(1, me.toUtf8()) && personal.step() == SQLITE_DONE;
}

// Use only contact methods as evidence when available. A shared surname
// alone must not hide an otherwise distinct address from the import review.
QStringList duplicateKeys(const QJsonObject &card) {
  QStringList keys;
  for (const auto &email : card.value("emails").toArray())
    keys.append("mail:" + fold(email.toObject().value("value").toString()));
  for (const auto &phone : card.value("phones").toArray()) {
    const auto number = digits(phone.toObject().value("value").toString());
    if (number.size() >= 7)
      keys.append("phone:" + number);
  }
  if (keys.isEmpty())
    keys.append("name:" + fold(card.value("displayName").toString()));
  return keys;
}

bool findDuplicates(sqlite3 *db, const QList<QStringList> &keys,
                    QVariantList &flags) {
  QSet<QString> candidates, seen;
  for (const auto &record : keys)
    for (const auto &key : record)
      candidates.insert(key);
  Statement existing(db, "SELECT card FROM cards WHERE deleted=0");
  while (seen.size() < candidates.size()) {
    const int state = existing.step();
    if (state == SQLITE_DONE)
      break;
    if (state != SQLITE_ROW)
      return false;
    const auto card = QJsonDocument::fromJson(existing.text()).object();
    if (card.isEmpty())
      return false;
    for (const auto &key : duplicateKeys(card))
      if (candidates.contains(key))
        seen.insert(key);
  }
  for (const auto &record : keys) {
    bool duplicate = false;
    for (const auto &key : record)
      duplicate |= seen.contains(key);
    flags.append(duplicate);
    if (!duplicate) {
      for (const auto &key : record)
        seen.insert(key);
    }
  }
  return true;
}

QJsonObject importFields(const QJsonObject &source) {
  QJsonObject card;
  for (const auto *key :
       {"firstName", "lastName", "company", "organization", "jobTitle",
        "emails", "phones", "addresses", "details", "photo", "notes"})
    if (source.contains(key))
      card.insert(key, source.value(key));
  card.insert("id", QUuid::createUuid().toString(QUuid::WithoutBraces));
  card.insert("revision", 1);
  card.insert("deleted", false);
  return card;
}
} // namespace

ContactStore::ContactStore(QString dataDir) : dataDir_(std::move(dataDir)) {}
ContactStore::~ContactStore() { sqlite3_close(db_); }

QVariantMap ContactStore::transfer(const QJsonObject &request) {
  const auto action = request.value("action").toString();
  const bool restore = action == "previewRestore" || action == "restoreBackup";
  const bool apply = action == "import" || action == "restoreBackup";
  if (!execute(db_, apply ? "BEGIN IMMEDIATE" : "BEGIN"))
    return unavailable();
  auto rollback = qScopeGuard([&] { execute(db_, "ROLLBACK"); });
  if (action == "backup")
    return backup(db_);

  const auto previous = std::exchange(preview_, Preview{});
  const auto data = request.value("backup").toObject();
  const auto cards = (restore ? data : request).value("cards").toArray();
  if (restore && !validStructure(data))
    return invalidBackup();
  if (!restore && (cards.isEmpty() || cards.size() > 500))
    return error("Select between one and 500 contacts to import.");
  const auto content = (restore ? QJsonDocument(data) : QJsonDocument(cards))
                           .toJson(QJsonDocument::Compact);
  if (content.size() > maxTransferBytes)
    return error("Select a file no larger than 16 MiB.");
  const auto digest =
      QCryptographicHash::hash(content, QCryptographicHash::Sha256);
  // total_changes tracks this connection. data_version additionally detects
  // commits by another connection. The writer lock covers the final recheck.
  const auto changes = sqlite3_total_changes64(db_);
  int version;
  {
    Statement marker(db_, "PRAGMA data_version");
    if (marker.step() != SQLITE_ROW)
      return unavailable();
    version = marker.number();
  }
  if (apply && (previous.token.isEmpty() ||
                request.value("token").toString() != previous.token ||
                previous.changes != changes ||
                previous.dataVersion != version || previous.digest != digest))
    return error(
        "This review expired. Preview the file again before continuing.");
  if (apply && !restore &&
      (!request.value("skipDuplicates").isBool() ||
       previous.duplicates.size() != cards.size()))
    return error("Choose whether to skip possible duplicates.");

  QSet<QString> names;
  QList<QStringList> keys;
  QList<QJsonObject> prepared;
  QStringList searches;
  for (const auto &row : cards) {
    auto card = restore ? row.toObject() : importFields(row.toObject());
    QString search;
    if (const auto problem = normalize(card, search))
      return error(problem);
    if (restore) {
      // Backups contain complete normalized rows. Missing or changed derived
      // fields must not turn a damaged archive into a partial restore.
      if (card != row.toObject())
        return invalidBackup();
      if (!card.value("deleted").toBool()) {
        for (const auto &entry : card.value("lists").toArray())
          names.insert(fold(entry.toString()));
        if (names.size() > 128)
          return invalidBackup();
      }
      // A stale editor must not match the restored version of the same ID.
      Statement current(db_, "SELECT revision FROM cards WHERE id=?1");
      if (!current.bind(1, card.value("id").toString().toUtf8()))
        return unavailable();
      const auto state = current.step();
      if (state == SQLITE_ROW) {
        const auto revision =
            qMax(current.number(), card.value("revision").toInt());
        if (revision >= std::numeric_limits<int>::max() - 1)
          return invalidBackup();
        card.insert("revision", revision + 1);
      } else if (state != SQLITE_DONE)
        return unavailable();
    } else if (!apply) {
      keys.append(duplicateKeys(card));
    }
    if (QJsonDocument(card).toJson(QJsonDocument::Compact).size() >
        maxCardBytes)
      return error("A contact in this file exceeds the card size limit.");
    if (apply) {
      prepared.append(card);
      searches.append(search);
    }
  }

  if (!apply) {
    QVariantList duplicates;
    if (!restore && !findDuplicates(db_, keys, duplicates))
      return unavailable();
    preview_ = {QUuid::createUuid().toString(QUuid::WithoutBraces), digest,
                changes, version, duplicates};
    return {{"ok", true},
            {"total", cards.size()},
            {"token", preview_.token},
            {"duplicates", duplicates}};
  }
  if (restore &&
      !execute(db_,
               "DELETE FROM cards;DELETE FROM "
               "smart_lists;DELETE FROM email_grants;DELETE FROM book_grants;"))
    return unavailable();
  int imported = 0;
  for (qsizetype i = 0; i < prepared.size(); ++i) {
    if (!restore && request.value("skipDuplicates").toBool() &&
        previous.duplicates.at(i).toBool())
      continue;
    const auto &card = prepared.at(i);
    const auto bytes = QJsonDocument(card).toJson(QJsonDocument::Compact);
    if (!writeCard(db_, card, searches.at(i), bytes, true, true))
      return unavailable();
    ++imported;
  }
  if (restore && !restoreMetadata(db_, data))
    return unavailable();
  if (!execute(db_, "COMMIT"))
    return unavailable();
  rollback.dismiss();
  return {{"ok", true}, {"imported", imported}, {"total", imported}};
}

bool ContactStore::ensureOpen() {
  if (!db_)
    db_ = openStore(dataDir_);
  return db_ != nullptr;
}

QVariantMap ContactStore::copyLocalCard(const QVariantMap &input) {
  auto card = importFields(QJsonObject::fromVariantMap(input));
  QString search;
  if (auto problem = normalize(card, search))
    return error(problem);
  const auto bytes = QJsonDocument(card).toJson(QJsonDocument::Compact);
  if (bytes.size() > maxCardBytes ||
      !writeCard(db_, card, search, bytes, true, true))
    return unavailable();
  return {{"ok", true}, {"card", card.toVariantMap()}};
}

QString ContactStore::searchKey(const QString &input) { return fold(input); }

// While projecting a damaged record, its first usable label may come
// after its other fields. Only the final card must have a label.
bool ContactStore::validOnlinePart(const QVariantMap &input) {
  auto card = importFields(QJsonObject::fromVariantMap(input));
  QString search;
  return !normalize(card, search, false) &&
         QJsonDocument(card).toJson(QJsonDocument::Compact).size() <= maxCardBytes - 2048;
}

QVariantMap ContactStore::onlineFields(const QVariantMap &input,
                                       QString *search) {
  auto card = importFields(QJsonObject::fromVariantMap(input));
  QString key;
  if (normalize(card, key) ||
      QJsonDocument(card).toJson(QJsonDocument::Compact).size() >
          maxCardBytes - 2048)
    return {};
  if (search)
    *search = key;
  if (card.value("photo").toString().isEmpty())
    card.remove("photo");
  for (auto field :
       {"id", "revision", "deleted", "favorite", "lists", "privateNote"})
    card.remove(field);
  return card.toVariantMap();
}

QVariantMap ContactStore::emailSuggestions(const QString &profile,
                                           bool revoke) {
  if (!validEmailProfile(profile))
    return error("Select an active email profile.");
  if (!ensureOpen())
    return unavailable();
  if (revoke) {
    // Email revokes one profile across every approved source. A failed
    // write must not leave a subset of those permissions behind.
    if (!execute(db_, "BEGIN IMMEDIATE"))
      return unavailable();
    auto rollback = qScopeGuard([&] { execute(db_, "ROLLBACK"); });
    for (const auto *sql : {"DELETE FROM book_grants WHERE profile=?1",
                            "DELETE FROM email_grants WHERE profile=?1"}) {
      Statement clear(db_, sql);
      if (!clear.bind(1, profile.toLatin1()) || clear.step() != SQLITE_DONE)
        return unavailable();
    }
    if (!execute(db_, "COMMIT"))
      return unavailable();
    rollback.dismiss();
    return {{"ok", true}, {"granted", false}, {"candidates", QStringList{}}};
  }
  Statement grant(db_,
                  "SELECT 1 FROM email_grants WHERE profile=?1 UNION ALL "
                  "SELECT 1 FROM book_grants g JOIN books b ON b.key=g.book "
                  "WHERE ?2 AND g.profile=?1 AND b.active=1 LIMIT 1");
  if (!grant.bind(1, profile.toLatin1()) || !grant.bind(2, onlineReady_))
    return unavailable();
  const auto state = grant.step();
  if (state != SQLITE_ROW && state != SQLITE_DONE)
    return unavailable();
  const bool granted = state == SQLITE_ROW;
  QStringList candidates;
  if (granted) {
    // Keep the grant and its projection in one read snapshot. Do not join
    // linked sources or expose any other card fields to the composer.
    Statement rows(db_, R"SQL(
      SELECT json_extract(card,'$.displayName'),json_extract(card,'$.emails')
      FROM (SELECT * FROM (SELECT card,sort_key,id FROM cards WHERE deleted=0 AND EXISTS
            (SELECT 1 FROM email_grants WHERE profile=?1) AND json_array_length(card,'$.emails')>0
            ORDER BY sort_key,id LIMIT 2000)
            UNION ALL SELECT r.card,r.sort_key,r.id FROM records r JOIN books b ON b.key=r.book
            JOIN book_grants g ON g.book=b.key WHERE ?2 AND g.profile=?1 AND b.active=1 AND r.deleted=0
            AND json_array_length(r.card,'$.emails')>0)
      ORDER BY sort_key,id LIMIT 2000
    )SQL");
    if (!rows.bind(1, profile.toLatin1()) || !rows.bind(2, onlineReady_))
      return unavailable();
    QSet<QString> seen;
    qsizetype bytes = 0;
    while (candidates.size() < maximumEmailCandidates) {
      const auto step = rows.step();
      if (step == SQLITE_DONE)
        break;
      if (step != SQLITE_ROW)
        return unavailable();
      auto name = QString::fromUtf8(rows.text());
      if (name.contains('@'))
        name.clear();
      static const QRegularExpression needsQuotes(R"([",;<>:\\])");
      if (name.contains(needsQuotes)) {
        name.replace("\\", "\\\\").replace("\"", "\\\"");
        name = '"' + name + '"';
      }
      const auto values = QJsonDocument::fromJson(rows.text(1)).array();
      for (const auto &value : values) {
        const auto address = value.toObject().value("value").toString();
        const auto mail = EmailRecipients::mailbox(address);
        if (mail.key.isEmpty() || mail.address != address ||
            seen.contains(mail.key))
          continue;
        auto text = name + " <" + address + ">";
        if (name.isEmpty() ||
            text.size() > EmailRecipients::maximumRecipientText ||
            EmailRecipients::mailbox(text).key != mail.key)
          text = address;
        bytes += text.toUtf8().size();
        if (bytes > 512 * 1024)
          break;
        seen.insert(mail.key);
        candidates.append(text);
        if (candidates.size() >= maximumEmailCandidates)
          break;
      }
      if (bytes > 512 * 1024)
        break;
    }
  }
  return {{"ok", true}, {"granted", granted}, {"candidates", candidates}};
}

QVariantMap ContactStore::request(const QVariantMap &request) {
  const auto r = QJsonObject::fromVariantMap(request);
  const auto action = r.value("action").toString();
  const bool metadata = action == "shareEmail" || action == "emailGrants" ||
                        action == "myCard" || action == "link" ||
                        action == "unlink" || action == "saveSmartList" ||
                        action == "deleteSmartList";
  const bool batch = action == "backup" || action == "previewRestore" ||
                     action == "restoreBackup" || action == "previewImport" ||
                     action == "import";
  if (!metadata && !batch && action != "list" && action != "get" &&
      action != "save" && action != "trash" && action != "restore")
    return error("Unknown contact action.");
  if (!db_)
    db_ = openStore(dataDir_);
  if (!db_)
    return unavailable();
  if (action == "emailGrants")
    return emailGrants(db_);
  if (batch)
    return transfer(r);
  if (metadata) {
    if (!execute(db_, "BEGIN IMMEDIATE"))
      return unavailable();
    auto rollback = qScopeGuard([&] { execute(db_, "ROLLBACK"); });
    const auto result = organize(db_, r);
    if (!result.value("ok").toBool())
      return result;
    if (!execute(db_, "COMMIT"))
      return unavailable();
    rollback.dismiss();
    return result;
  }
  return action == "list" ? listCards(db_, r, onlineReady_)
                          : changeCard(db_, r);
}
} // namespace HyprShelld::Contacts
