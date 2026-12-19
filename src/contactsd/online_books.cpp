#include "contact_sql.h"
#include "contact_store.h"
#include "protocol.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QScopeGuard>
#include <QUuid>

namespace HyprShelld::Contacts {
namespace {
using Map = QVariantMap;
using Rows = QMap<QString, Map>;
Map ok() { return {{"ok", true}}; }
Map failed(const char *reason) { return failure(QObject::tr(reason)); }
Map storageError() {
  return failed("Could not save the online address book. Check available space "
                "and refresh.");
}
Map stale() {
  return failed(
      "This contact changed. Reload its address book before editing.");
}
Map decode(const QByteArray &text) {
  return QJsonDocument::fromJson(text).object().toVariantMap();
}
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString now() {
  return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}
bool has(const Map &r, const char *key) { return r.value(key).toBool(); }
QString str(const Map &r, const char *key) { return r.value(key).toString(); }
bool pending(const Map &r) { return !str(r, "operation").isEmpty(); }
bool active(const Map &b) { return !has(b, "removed") && !has(b, "paused"); }
QString keyFor(const Map &account, const Map &book) {
  const Map source{{"account", account.value("id")},
                   {"generation", account.value("generation")},
                   {"book", book.value("id")}};
  return QString::fromLatin1(
      QCryptographicHash::hash(encode(source), QCryptographicHash::Sha256)
          .toHex());
}

bool saveBook(sqlite3 *db, const Map &book) {
  Statement write(db, "INSERT INTO books(key,info,active) VALUES(?1,?2,?3) "
                      "ON CONFLICT(key) DO UPDATE SET "
                      "info=excluded.info,active=excluded.active");
  return write.bind(1, str(book, "key").toUtf8()) &&
         write.bind(2, encode(book)) && write.bind(3, active(book)) &&
         write.step() == SQLITE_DONE;
}

Map loadBook(sqlite3 *db, const QString &key) {
  Statement read(db, "SELECT info FROM books WHERE key=?1");
  return read.bind(1, key.toUtf8()) && read.step() == SQLITE_ROW
             ? decode(read.text())
             : Map{};
}

Map updateBooks(sqlite3 *db, const Map &status) {
  if (!has(status, "ok") ||
      status.value("accounts").metaType().id() != QMetaType::QVariantList)
    return failed("Online Accounts is unavailable. Retry when it reconnects.");
  Rows found;
  for (const auto &item : status.value("accounts").toList()) {
    const auto account = item.toMap();
    if (str(account, "id").isEmpty() || str(account, "generation").isEmpty() ||
        !account.contains("books"))
      return failed("Incomplete account status. Reload Online Accounts.");
    for (const auto &entry : account.value("books").toList()) {
      const auto book = entry.toMap();
      if (!has(book, "selected"))
        continue;
      const QString key = keyFor(account, book);
      if (found.contains(key) || str(book, "id").isEmpty())
        return failed("Invalid book identifier.");
      Map info = loadBook(db, key);
      info.insert(Map{{"key", key},
                      {"id", account.value("id")},
                      {"book", book.value("id")},
                      {"label", book.value("label")},
                      {"provider", account.value("provider")},
                      {"accountLabel", account.value("label")},
                      {"generation", account.value("generation")},
                      {"paused", has(account, "paused")},
                      {"removed", false},
                      {"writable", has(book, "writable")}});
      found.insert(key, info);
    }
  }
  if (!execute(db, "BEGIN IMMEDIATE"))
    return storageError();
  auto rollback = qScopeGuard([&] { execute(db, "ROLLBACK"); });
  {
    Statement old(db, "SELECT info FROM books");
    int state;
    while ((state = old.step()) == SQLITE_ROW) {
      auto info = decode(old.text());
      if (info.isEmpty())
        return storageError();
      if (!found.contains(str(info, "key"))) {
        info["removed"] = true;
        info["writable"] = false;
        found.insert(str(info, "key"), info);
      }
    }
    if (state != SQLITE_DONE)
      return storageError();
  }
  for (const auto &info : std::as_const(found)) {
    const auto key = str(info, "key");
    if (info != loadBook(db, key) && !saveBook(db, info))
      return storageError();
    if (!has(info, "removed"))
      continue;
    // Drop grants and unmodified cached data. Keep only local work for
    // recovery.
    for (const auto *sql : {"DELETE FROM book_grants WHERE book=?1",
                            "DELETE FROM records WHERE book=?1 AND pending=0",
                            "DELETE FROM books WHERE key=?1 AND NOT "
                            "EXISTS(SELECT 1 FROM records WHERE book=?1)"}) {
      Statement cleanup(db, sql);
      if (!cleanup.bind(1, key.toUtf8()) || cleanup.step() != SQLITE_DONE)
        return storageError();
    }
  }
  if (!execute(db, "COMMIT"))
    return storageError();
  rollback.dismiss();
  return ok();
}

Map books(sqlite3 *db) {
  Statement read(db, R"SQL(
        SELECT info,coalesce(sum(pending),0),coalesce(sum(conflict),0)
        FROM books LEFT JOIN records ON records.book=books.key
        GROUP BY books.key ORDER BY json_extract(info,'$.accountLabel'),json_extract(info,'$.label')
    )SQL");
  QVariantList rows;
  int state;
  while ((state = read.step()) == SQLITE_ROW) {
    auto info = decode(read.text());
    for (auto key : {"book", "id", "generation", "cursor"})
      info.remove(key);
    info["pending"] = read.number(1);
    info["conflicts"] = read.number(2);
    rows.append(info);
  }
  if (state != SQLITE_DONE)
    return storageError();
  return {{"ok", true}, {"books", rows}};
}

Map publicCard(const Map &record) {
  auto card = record.value("card").toMap();
  card["id"] = record.value("id");
  card["revision"] = record.value("revision");
  card["deleted"] = has(record, "deleted");
  card["pending"] = pending(record);
  card["conflict"] = has(record, "conflict");
  return card;
}

bool saveRow(sqlite3 *db, const QString &key, const Map &record) {
  auto card = publicCard(record);
  QString search;
  if (ContactStore::onlineFields(card, &search).isEmpty())
    return false;
  Statement write(db, R"SQL(
        INSERT INTO records(id,book,remote,record,card,sort_key,search_key,deleted,pending,conflict)
        VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10)
        ON CONFLICT(id) DO UPDATE SET remote=excluded.remote,record=excluded.record,card=excluded.card,
            sort_key=excluded.sort_key,search_key=excluded.search_key,deleted=excluded.deleted,
            pending=excluded.pending,conflict=excluded.conflict WHERE records.book=excluded.book
    )SQL");
  return write.bind(1, str(record, "id").toUtf8()) &&
         write.bind(2, key.toUtf8()) &&
         write.bind(3, str(record, "remote").toUtf8()) &&
         write.bind(4, encode(record)) && write.bind(5, encode(card)) &&
         write.bind(
             6, ContactStore::searchKey(str(card, "displayName")).toUtf8()) &&
         write.bind(7, search.toUtf8()) &&
         write.bind(8, has(record, "deleted")) &&
         write.bind(9, pending(record)) &&
         write.bind(10, has(record, "conflict")) &&
         write.step() == SQLITE_DONE && sqlite3_changes(db) == 1;
}

bool erase(sqlite3 *db, const QString &key, const Map &record) {
  Statement remove(db, "DELETE FROM records WHERE id=?1 AND book=?2");
  return remove.bind(1, str(record, "id").toUtf8()) &&
         remove.bind(2, key.toUtf8()) && remove.step() == SQLITE_DONE &&
         sqlite3_changes(db) == 1;
}

Map listing(sqlite3 *db, const QString &key, const Map &request) {
  const auto query = ContactStore::searchKey(str(request, "query")).toUtf8();
  const auto offset = request.value("offset").toInt();
  const auto limit = request.value("limit", 100).toInt();
  if (offset < 0 || limit < 1 || limit > 100 || query.size() > 1024)
    return failed("Invalid book search.");
  Statement count(
      db,
      "SELECT count(*) FROM records WHERE book=?1 AND instr(search_key,?2)>0");
  Statement read(
      db, "SELECT record FROM records WHERE book=?1 AND instr(search_key,?2)>0 "
          "ORDER BY conflict DESC,sort_key,id LIMIT ?3 OFFSET ?4");
  for (auto *statement : {&count, &read})
    if (!statement->bind(1, key.toUtf8()) || !statement->bind(2, query))
      return storageError();
  if (count.step() != SQLITE_ROW || !read.bind(3, limit) ||
      !read.bind(4, offset))
    return storageError();
  QVariantList rows;
  int state;
  qsizetype size = 0;
  while ((state = read.step()) == SQLITE_ROW) {
    auto record = decode(read.text());
    auto card = publicCard(record);
    if (ContactStore::onlineFields(card).isEmpty())
      return storageError();
    card["bookKey"] = key;
    if (has(record, "conflict")) {
      const auto other = record.value("theirs").toMap().value("card").toMap();
      card["remoteCard"] = other.isEmpty()
                               ? QVariant{}
                               : QVariant(ContactStore::onlineFields(other));
    }
    size += encode(card).size();
    rows.append(card);
    if (size >= 1024 * 1024)
      break;
  }
  if (state != SQLITE_DONE && state != SQLITE_ROW)
    return storageError();
  return {{"ok", true}, {"items", rows}, {"total", count.number()}};
}

Map fresh(const Map &card) {
  const auto id = uuid();
  return {{"id", id},
          {"revision", 1},
          {"remote", id + ".vcf"},
          {"operation", id},
          {"card", card}};
}

Map received(const Map &server, const Map &existing) {
  return {{"remote", server.value("remote")},
          {"base", server},
          {"card", server.value("card")},
          {"id", existing.value("id", uuid())},
          {"revision", existing.value("revision").toInt() + 1}};
}

Map localEdit(sqlite3 *db, const Map &book, const Map &request) {
  const auto key = str(book, "key");
  const auto action = str(request, "action");
  const auto input = request.value("card").toMap();
  const auto ref = action == "saveOnline" ? input : request;
  const auto id = str(ref, "id");
  if (!active(book) || !has(book, "writable"))
    return failed("This book is paused or read-only.");
  if (!execute(db, "BEGIN IMMEDIATE"))
    return storageError();
  auto rollback = qScopeGuard([&] { execute(db, "ROLLBACK"); });
  Map row;
  if (!id.isEmpty()) {
    Statement read(db, "SELECT record FROM records WHERE book=?1 AND id=?2");
    if (!read.bind(1, key.toUtf8()) || !read.bind(2, id.toUtf8()) ||
        read.step() != SQLITE_ROW)
      return stale();
    row = decode(read.text());
    if (row.isEmpty() ||
        row.value("revision").toInt() != ref.value("revision").toInt())
      return stale();
    row["revision"] = row.value("revision").toInt() + 1;
  } else if (action != "saveOnline" || ref.value("revision").toInt() != 0)
    return stale();

  bool remove = false;
  if (action == "resolveOnline") {
    if (!has(row, "conflict"))
      return stale();
    const auto choice = str(request, "choice");
    auto other = row.value("theirs").toMap();
    if (choice == "remote" || choice == "both") {
      if (choice == "both" &&
          (has(row, "deleted") || other.isEmpty() ||
           !saveRow(db, key, fresh(row.value("card").toMap()))))
        return failed("Cannot keep both versions.");
      remove = other.isEmpty();
      if (!remove)
        row = received(other, row);
    } else if (choice == "local") {
      if (!input.isEmpty()) {
        const auto combined = ContactStore::onlineFields(input);
        if (combined.isEmpty())
          return failed("Check the merged fields.");
        row["card"] = combined;
      }
      if (other.isEmpty()) {
        remove = has(row, "deleted");
        row["remote"] = uuid() + ".vcf";
      }
      row["base"] = other;
      row.remove("confirmed");
      row.remove("conflict");
      row.remove("theirs");
      row.remove("attempted");
      row["operation"] = uuid();
    } else
      return failed("Choose how to resolve this change.");
  } else {
    if (has(row, "conflict") || has(row, "attempted"))
      return failed("Review the pending change before editing.");
    if (action == "deleteOnline") {
      remove = row.value("base").toMap().isEmpty();
      row["deleted"] = true;
      row["operation"] = uuid();
    } else {
      auto card = ContactStore::onlineFields(input);
      if (card.isEmpty() || !str(input, "privateNote").isEmpty() ||
          has(input, "favorite") || !input.value("lists").toList().isEmpty())
        return failed(
            "Check the contact fields. Private fields belong on this device.");
      if (row.isEmpty())
        row = fresh(card);
      else {
        row["deleted"] = false;
        row["card"] = card;
        row["operation"] = uuid();
      }
    }
  }
  if (!(remove ? erase(db, key, row) : saveRow(db, key, row)) ||
      !execute(db, "COMMIT"))
    return storageError();
  rollback.dismiss();
  return {{"ok", true}, {"card", publicCard(row)}};
}

Map applySnapshot(sqlite3 *db, Map &book, const Map &result) {
  const auto key = str(book, "key");
  if (result.value("records").metaType().id() != QMetaType::QVariantList ||
      result.value("writable").metaType().id() != QMetaType::Bool ||
      has(result, "incomplete"))
    return failed("The server did not return a complete book.");
  Rows incoming;
  for (const auto &entry : result.value("records").toList()) {
    auto item = entry.toMap();
    const auto remote = str(item, "remote");
    const auto fields = ContactStore::onlineFields(item.value("card").toMap());
    if (fields.isEmpty() || remote.isEmpty() || remote.size() > 4096 ||
        incoming.contains(remote) || str(item, "etag").isEmpty() ||
        encode(item).size() > 240 * 1024)
      return failed("An invalid or duplicate card stopped this sync. The "
                    "previous book is intact.");
    item["card"] = fields;
    incoming.insert(remote, item);
  }
  // Commit a fully validated snapshot as a unit. An absent item only means
  // deletion once every page and every record has been checked.
  if (!execute(db, "BEGIN IMMEDIATE"))
    return storageError();
  auto rollback = qScopeGuard([&] { execute(db, "ROLLBACK"); });
  QList<Map> updates, removed;
  {
    Statement read(db, "SELECT record FROM records WHERE book=?1");
    if (!read.bind(1, key.toUtf8()))
      return storageError();
    int state;
    while ((state = read.step()) == SQLITE_ROW) {
      auto row = decode(read.text());
      if (row.isEmpty())
        return storageError();
      const auto server = incoming.take(str(row, "remote"));
      const auto base = row.value("base").toMap();
      if (!pending(row)) {
        if (server.isEmpty())
          removed.append(row);
        else if (str(base, "etag") != str(server, "etag"))
          updates.append(received(server, row));
        continue;
      }
      if (server.isEmpty() && has(row, "deleted")) {
        removed.append(row);
        continue;
      }
      if (!server.isEmpty() && !has(row, "deleted") &&
          (server.value("card") == row.value("card") ||
           str(server, "etag") == str(row, "confirmed"))) {
        updates.append(received(server, row));
        continue;
      }
      if (!has(row, "attempted") && !has(row, "conflict") &&
          str(server, "etag") == str(base, "etag"))
        continue;
      if (has(row, "conflict") && row.value("theirs").toMap() == server)
        continue;
      row["conflict"] = true;
      row["theirs"] = server;
      row["revision"] = row.value("revision").toInt() + 1;
      updates.append(row);
    }
    if (state != SQLITE_DONE)
      return storageError();
  }
  for (const auto &row : std::as_const(removed))
    if (!erase(db, key, row))
      return storageError();
  for (const auto &row : std::as_const(updates))
    if (!saveRow(db, key, row))
      return storageError();
  for (const auto &row : std::as_const(incoming))
    if (!saveRow(db, key, received(row, {})))
      return storageError();
  auto updated = book;
  updated["writable"] = has(result, "writable");
  updated["lastSync"] = now();
  updated["error"] = QString();
  if (result.contains("cursor"))
    updated["cursor"] = result.value("cursor");
  if (!saveBook(db, updated) || !execute(db, "COMMIT"))
    return storageError();
  rollback.dismiss();
  book = updated;
  return ok();
}

Map synchronize(sqlite3 *db, Map book, const ContactStore::Transfer &transfer) {
  const auto key = str(book, "key");
  if (!active(book))
    return failed("This book is paused or disconnected.");
  auto call = [&](Map operation) {
    for (auto field : {"id", "generation", "book"})
      operation[field] = book.value(field);
    return transfer(operation);
  };
  auto pull = [&] {
    auto data = call({{"action", "pull"}, {"cursor", book.value("cursor")}});
    return has(data, "ok") ? applySnapshot(db, book, data) : data;
  };
  auto fail = [&](const Map &result) {
    book["error"] = result.value("error");
    if (str(result, "code") == "forbidden")
      book["writable"] = false;
    if (!saveBook(db, book))
      return storageError();
    return result;
  };
  QDeadlineTimer deadline(90000);
  auto status = pull();
  if (!has(status, "ok"))
    return fail(status);
  QList<Map> queue;
  {
    Statement read(db, "SELECT record FROM records WHERE book=?1 AND pending=1 "
                       "AND conflict=0 ORDER BY id LIMIT 50");
    if (!read.bind(1, key.toUtf8()))
      return storageError();
    int state;
    while ((state = read.step()) == SQLITE_ROW)
      queue.append(decode(read.text()));
    if (state != SQLITE_DONE)
      return storageError();
  }
  if (queue.isEmpty())
    return ok();
  if (!has(book, "writable"))
    return fail(failed(
        "The book is now read-only. Pending edits remain on this device."));
  for (auto row : std::as_const(queue)) {
    if (deadline.hasExpired())
      return fail(
          failed("Sync paused. Sync again to finish the remaining changes."));
    const auto base = row.value("base").toMap();
    // The marker must be durable before sending. A lost reply is resolved
    // against the next snapshot, never by blindly repeating a write.
    row["attempted"] = true;
    if (!saveRow(db, key, row))
      return storageError();
    const auto result =
        call({{"action", has(row, "deleted") ? "delete" : "put"},
              {"remote", row.value("remote")},
              {"operation", row.value("operation")},
              {"etag", str(base, "etag")},
              {"raw", str(base, "raw")},
              {"card", row.value("card")}});
    if (!has(result, "ok")) {
      const auto code = str(result, "code");
      if (code == "offline" || code == "forbidden" || code == "invalid") {
        row.remove("attempted");
        if (!saveRow(db, key, row))
          return storageError();
      }
      if (code == "conflict")
        pull();
      return fail(result);
    }
    if (has(row, "deleted")) {
      if (!erase(db, key, row))
        return storageError();
    } else {
      if (!str(result, "remote").isEmpty())
        row["remote"] = result.value("remote");
      if (!str(result, "etag").isEmpty())
        row["confirmed"] = result.value("etag");
      if (!saveRow(db, key, row))
        return storageError();
    }
  }
  status = pull();
  return has(status, "ok") ? status : fail(status);
}

Map grantList(sqlite3 *db) {
  Statement read(
      db,
      "SELECT profile,label,book,json_extract(info,'$.label') FROM book_grants "
      "JOIN books ON book=key ORDER BY label,book");
  QVariantList grants;
  int state;
  while ((state = read.step()) == SQLITE_ROW)
    grants.append(Map{{"profile", QString::fromUtf8(read.text())},
                      {"label", QString::fromUtf8(read.text(1))},
                      {"key", QString::fromUtf8(read.text(2))},
                      {"bookLabel", QString::fromUtf8(read.text(3))}});
  if (state != SQLITE_DONE)
    return storageError();
  return {{"ok", true}, {"grants", grants}};
}
} // namespace

QVariantMap ContactStore::online(const Map &request, const Transfer &transfer) {
  if (!ensureOpen())
    return storageError();
  const auto action = str(request, "action");
  const auto key = str(request, "key");
  if (action == "onlineGrants")
    return grantList(db_);
  if (action == "books" || action == "sync" || action == "shareOnline") {
    const auto status = updateBooks(db_, transfer({{"action", "status"}}));
    onlineReady_ = has(status, "ok");
    if (!onlineReady_)
      return status;
  }
  if (action == "books")
    return books(db_);
  const auto book = loadBook(db_, key);
  if (book.isEmpty())
    return failed("Reload Online Accounts to check this address book.");
  if (action == "shareOnline") {
    const auto profile = str(request, "profile"), label = str(request, "label");
    const bool allow = has(request, "allowed");
    if (!validEmailProfile(profile) ||
        (allow && (!active(book) || label.isEmpty() || label.size() > 256)))
      return failed("Select an active profile and address book.");
    Statement change(
        db_, allow ? "INSERT OR REPLACE INTO book_grants(profile,book,label) "
                     "VALUES(?1,?2,?3)"
                   : "DELETE FROM book_grants WHERE profile=?1 AND book=?2");
    if (!change.bind(1, profile.toUtf8()) || !change.bind(2, key.toUtf8()) ||
        (allow && !change.bind(3, label.toUtf8())) ||
        change.step() != SQLITE_DONE)
      return storageError();
    return ok();
  }
  if (action == "sync")
    return synchronize(db_, book, transfer);
  if (action == "listOnline")
    return listing(db_, key, request);
  if (action == "recoverOnline") {
    if (!execute(db_, "BEGIN IMMEDIATE"))
      return storageError();
    auto rollback = qScopeGuard([&] { execute(db_, "ROLLBACK"); });
    Map record;
    {
      Statement read(
          db_,
          "SELECT record FROM records WHERE book=?1 AND id=?2 AND pending=1");
      if (!read.bind(1, key.toUtf8()) ||
          !read.bind(2, str(request, "id").toUtf8()) ||
          read.step() != SQLITE_ROW)
        return stale();
      record = decode(read.text());
    }
    if (record.value("revision").toInt() != request.value("revision").toInt())
      return stale();
    auto local = record.value("card").toMap();
    auto result = copyLocalCard(local);
    if (!has(result, "ok"))
      return result;
    if (has(book, "removed") && !erase(db_, key, record))
      return storageError();
    if (!execute(db_, "COMMIT"))
      return storageError();
    rollback.dismiss();
    return result;
  }
  if (action == "purgeOnline" && has(book, "removed")) {
    Statement remove(db_,
                     "DELETE FROM books WHERE key=?1 AND NOT EXISTS(SELECT 1 "
                     "FROM records WHERE book=?1 AND pending=1)");
    if (!remove.bind(1, key.toUtf8()) || remove.step() != SQLITE_DONE ||
        sqlite3_changes(db_) != 1)
      return failed("Recover pending edits first.");
    return ok();
  }
  if (action == "saveOnline" || action == "deleteOnline" ||
      action == "resolveOnline")
    return localEdit(db_, book, request);
  return failed("Unknown address book request.");
}
} // namespace HyprShelld::Contacts
