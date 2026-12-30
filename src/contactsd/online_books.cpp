#include "contact_sql.h"
#include "contacts/vcard.h"
#include "contact_store.h"
#include "protocol.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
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
      info.insert(Map{
          {"key", key},
          {"id", account.value("id")},
          {"book", book.value("id")},
          {"label", book.value("label")},
          {"shared", has(book, "shared")},
          {"provider", account.value("provider")},
          {"accountLabel", account.value("label")},
          {"generation", account.value("generation")},
          {"paused", has(account, "paused")},
          {"reconnectRequired", has(account, "reconnectRequired")},
          {"removed", false},
          {"serverWritable", has(book, "writable")},
          {"downloadOnly", has(info, "downloadOnly")},
          {"intervalMinutes", info.value("intervalMinutes").toInt()},
          {"allowMetered", has(info, "allowMetered")},
          {"allowBattery", has(info, "allowBattery")},
          {"writable", has(book, "writable") && !has(info, "downloadOnly")}});
      if (str(account, "provider") == "microsoft") {
        QVariantList folders;
        for (const auto &item : account.value("books").toList()) {
          const auto folder = item.toMap();
          if (has(folder, "selected") && str(folder, "id") != str(book, "id"))
            folders.append(Map{{"key", keyFor(account, folder)},
                               {"label", folder.value("label")},
                               {"writable", has(folder, "writable")}});
        }
        info["siblings"] = folders;
      }
      if (str(account, "provider") == "fastmail-jmap") {
        info["sourceId"] = book.value("id");
        QVariantList siblings;
        for (const auto &item : account.value("books").toList()) {
          const auto other = item.toMap();
          if (has(other, "selected") && str(other, "id") != str(book, "id"))
            siblings.append(Map{{"id", other.value("id")},
                                {"label", other.value("label")},
                                {"writable", other.value("writable")}});
        }
        info["siblings"] = siblings;
      }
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
        // An unselected book loses its complete baseline. Re-enabling it
        // must restore the missing cards even if the server hasn't changed.
        info.remove("cursor");
        info.remove("replacements");
        info.remove("skipped");
        info.remove("groups");
        info.remove("siblings");
        info.remove("lastSync");
        info["removed"] = true;
        info["writable"] = false;
        found.insert(str(info, "key"), info);
      }
    }
    if (state != SQLITE_DONE)
      return storageError();
  }
  for (auto &info : found) {
    if (!info.contains("siblings"))
      continue;
    auto siblings = info.value("siblings").toList();
    for (auto &sibling : siblings) {
      auto other = sibling.toMap();
      auto otherKey = str(other, "key");
      if (otherKey.isEmpty())
        otherKey = keyFor(info, other);
      other["writable"] = has(found.value(otherKey), "writable");
      sibling = other;
    }
    info["siblings"] = siblings;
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

Map defaultBook(sqlite3 *db) {
  Statement read(db, "SELECT default_key,default_label FROM book_preferences "
                     "WHERE singleton=1");
  const auto state = read.step();
  if (state != SQLITE_ROW && state != SQLITE_DONE)
    return storageError();
  return {{"ok", true},
          {"defaultKey",
           state == SQLITE_ROW ? QString::fromUtf8(read.text()) : QString{}},
          {"defaultLabel", state == SQLITE_ROW
                               ? QString::fromUtf8(read.text(1))
                               : QObject::tr("On This Device")}};
}

bool wakeHint(const QString &directory, bool enabled) {
  QFile file(directory + "/background");
  const QFileInfo info(file);
  if (info.isSymLink() ||
      (info.exists() && (!info.isFile() || info.size() != 0)))
    return false;
  if (!enabled)
    return !info.exists() || file.remove();
  return info.exists() || file.open(QIODevice::WriteOnly | QIODevice::NewOnly);
}

bool scheduled(sqlite3 *db) {
  Statement check(
      db, "SELECT 1 FROM books WHERE json_extract(info,'$.intervalMinutes')>0 "
          "AND NOT json_extract(info,'$.removed') LIMIT 1");
  return check.step() != SQLITE_DONE;
}

Map preferences(sqlite3 *db, Map book, const Map &request,
                const QString &directory) {
  const auto minutes = request.value("intervalMinutes");
  int interval = minutes.toInt();
  if (!QJsonValue::fromVariant(minutes).isDouble() ||
      minutes.toDouble() != interval ||
      !QList<int>{0, 15, 30, 60, 180, 360, 720, 1440}.contains(interval))
    return failed("Choose an available refresh interval.");
  for (auto field :
       {"allowMetered", "allowBattery", "makeDefault", "downloadOnly"})
    if (request.value(field).typeId() != QMetaType::Bool)
      return failed("Review the address book preferences.");
  if (!active(book))
    return failed("Select a connected book first.");
  book["downloadOnly"] = has(request, "downloadOnly");
  book["writable"] = has(book, "serverWritable") && !has(book, "downloadOnly");
  book["intervalMinutes"] = interval;
  book["allowMetered"] = has(request, "allowMetered");
  book["allowBattery"] = has(request, "allowBattery");
  if (has(request, "makeDefault") && !has(book, "writable"))
    return failed("Choose a writable book as the default.");
  if (!execute(db, "BEGIN IMMEDIATE"))
    return storageError();
  auto rollback = qScopeGuard([&] { execute(db, "ROLLBACK"); });
  if (!saveBook(db, book))
    return storageError();
  const auto key = str(book, "key");
  if (has(request, "makeDefault")) {
    Statement write(db, "INSERT OR REPLACE INTO "
                        "book_preferences(singleton,default_key,default_label) "
                        "VALUES(1,?1,?2)");
    if (!write.bind(1, key.toUtf8()) ||
        !write.bind(2, str(book, "label").toUtf8()) ||
        write.step() != SQLITE_DONE)
      return storageError();
  } else {
    Statement clear(db, "DELETE FROM book_preferences WHERE default_key=?1");
    if (!clear.bind(1, key.toUtf8()) || clear.step() != SQLITE_DONE)
      return storageError();
  }
  // Only the database authorizes scheduled work. An empty file lets
  // Configd wake the engine after login without reading contact data.
  const bool enabled = scheduled(db);
  if (enabled && !wakeHint(directory, true))
    return failed(
        "Could not enable background startup. Check the Contacts data folder.");
  if (!execute(db, "COMMIT"))
    return storageError();
  rollback.dismiss();
  if (!enabled)
    wakeHint(directory, false);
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
    for (auto key : {"book", "id", "generation", "cursor", "replacements"})
      info.remove(key);
    info["skippedCount"] = info.take("skipped").toMap().size();
    info["pending"] = read.number(1);
    info["conflicts"] = read.number(2);
    rows.append(info);
  }
  if (state != SQLITE_DONE)
    return storageError();
  auto result = defaultBook(db);
  result["books"] = rows;
  return result;
}

bool multipleBooks(const Map &book) {
  return str(book, "provider") == "fastmail-jmap";
}

bool incremental(const Map &book) {
  return str(book, "provider") == "google" ||
         str(book, "provider") == "microsoft";
}

bool grouped(const Map &book) {
  return multipleBooks(book) || str(book, "provider") == "google";
}

QStringList ids(const Map &record, const char *field) {
  auto values = record.value(field).toStringList();
  values.removeDuplicates();
  values.sort();
  return values;
}

bool memberships(const Map &book, const Map &input, Map &row) {
  if (!grouped(book))
    return true;
  for (const auto field : {"books", "groups"}) {
    const bool sources = QLatin1StringView(field) == u"books";
    if (sources && !multipleBooks(book)) {
      if (!ids(input, field).isEmpty())
        return false;
      continue;
    }
    const auto existing = ids(row, field);
    auto values = input.contains(field) ? ids(input, field) : existing;
    if (sources && !values.contains(str(book, "sourceId")))
      values.append(str(book, "sourceId"));
    values.sort();
    if (values.size() > (sources ? 64 : 256))
      return false;
    QSet<QString> editable;
    if (sources)
      editable.insert(str(book, "sourceId"));
    for (auto entry : book.value(sources ? "siblings" : "groups").toList()) {
      const auto item = entry.toMap();
      if (has(item, "writable"))
        editable.insert(str(item, "id"));
    }
    for (const auto &value : existing + values)
      if (existing.contains(value) != values.contains(value) &&
          !editable.contains(value))
        return false;
    row[field] = values;
  }
  return true;
}

Map publicCard(const Map &record) {
  auto card = record.value("card").toMap();
  for (auto field : {"groups", "books"})
    if (record.contains(field))
      card[field] = record.value(field);
  card["id"] = record.value("id");
  card["revision"] = record.value("revision");
  card["deleted"] = has(record, "deleted");
  if (has(record, "incomplete"))
    card["incomplete"] = true;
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

Map loadRecord(sqlite3 *db, const QString &key, const QString &id) {
  Statement read(db, "SELECT record FROM records WHERE book=?1 AND id=?2");
  if (!read.bind(1, key.toUtf8()) || !read.bind(2, id.toUtf8()) ||
      read.step() != SQLITE_ROW)
    return {};
  return decode(read.text());
}

bool sameMailbox(const Map &source, const Map &destination) {
  return str(source, "provider") == "microsoft" &&
         str(destination, "provider") == "microsoft" &&
         str(source, "id") == str(destination, "id") &&
         str(source, "generation") == str(destination, "generation") &&
         str(source, "key") != str(destination, "key") && active(source) &&
         active(destination);
}

// Graph exposes folder-scoped create/delete separately. The copy must have a
// server receipt and still match the source before removal can be scheduled.
QString moveState(sqlite3 *db, const Map &source, const Map &row) {
  const auto move = row.value("move").toMap();
  const auto dest = str(move, "key");
  if (!sameMailbox(source, loadBook(db, dest)) || has(row, "conflict") ||
      has(row, "incomplete") ||
      str(row.value("base").toMap(), "etag") != str(move, "etag"))
    return "unavailable";
  const auto copy = loadRecord(db, dest, str(move, "id"));
  if (has(copy, "conflict") || has(copy, "deleted") ||
      has(copy, "incomplete") || copy.value("card") != row.value("card"))
    return "unavailable";
  if (pending(copy))
    return copy.contains("moveFrom") ? "copying" : "unavailable";
  if (copy.value("base").toMap().isEmpty() ||
      str(copy, "remote") == str(row, "remote"))
    return "unavailable";
  return has(row, "deleted") ? "removing" : "ready";
}

bool belongsToMove(sqlite3 *db, const Map &record) {
  const auto from = record.value("moveFrom").toMap();
  if (from.isEmpty())
    return false;
  auto source = loadRecord(db, str(from, "key"), str(from, "id"));
  return str(source.value("move").toMap(), "id") == str(record, "id");
}

Map listing(sqlite3 *db, const QString &key, const Map &request) {
  const auto group = str(request, "group").toUtf8();
  if (group.size() > 1024)
    return failed("Invalid group.");
  const auto query = ContactStore::searchKey(str(request, "query")).toUtf8();
  const auto offset = request.value("offset").toInt();
  const auto limit = request.value("limit", 100).toInt();
  if (offset < 0 || limit < 1 || limit > 100 || query.size() > 1024)
    return failed("Invalid book search.");
  Statement count(db, "SELECT count(*) FROM records WHERE book=?1 AND "
                      "instr(search_key,?2)>0 AND (?5='' OR EXISTS(SELECT 1 "
                      "FROM json_each(card,'$.groups') WHERE value=?5))");
  Statement read(
      db, "SELECT record FROM records WHERE book=?1 AND instr(search_key,?2)>0 "
          "AND (?5='' OR EXISTS(SELECT 1 FROM json_each(card,'$.groups') WHERE "
          "value=?5)) "
          "ORDER BY conflict DESC,sort_key,id LIMIT ?3 OFFSET ?4");
  for (auto *statement : {&count, &read})
    if (!statement->bind(1, key.toUtf8()) || !statement->bind(2, query) ||
        !statement->bind(5, group))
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
    if (record.contains("move")) {
      card["moveState"] = moveState(db, loadBook(db, key), record);
      card["attempted"] = has(record, "attempted");
      card["moveLabel"] = record.value("move").toMap().value("label");
    }
    if (belongsToMove(db, record))
      card["moveCopy"] = true;
    if (has(record, "conflict")) {
      const auto remote = record.value("theirs").toMap();
      auto other = ContactStore::onlineFields(remote.value("card").toMap());
      if (other.isEmpty())
        card["remoteCard"] = QVariant{};
      else {
        for (auto field : {"groups", "books"})
          if (remote.contains(field))
            other[field] = ids(remote, field);
        card["remoteCard"] = other;
      }
    }
    size += encode(card).size();
    rows.append(card);
    if (size >= 1024 * 1024)
      break;
  }
  if (state != SQLITE_DONE && state != SQLITE_ROW)
    return storageError();
  const auto skipped = loadBook(db, key).value("skipped").toMap();
  QStringList names;
  for (const auto &name : skipped)
    if (!name.toString().isEmpty())
      names.append(name.toString());
  return {{"ok", true},
          {"items", rows},
          {"total", count.number()},
          {"skippedNames", names}};
}

Map fresh(const Map &card) {
  const auto id = uuid();
  return {{"id", id},
          {"revision", 1},
          {"remote", id + ".vcf"},
          {"operation", id},
          {"card", card}};
}

Map incompleteNotice() {
  return failed("This contact is incomplete and read-only. Check it on the "
                "server and sync again.");
}

Map moveOnline(sqlite3 *db, const Map &book, const Map &request) {
  if (str(book, "provider") != "microsoft")
    return failed("Choose a Microsoft contact folder.");
  const auto action = str(request, "action");
  const auto key = str(book, "key");
  if (!execute(db, "BEGIN IMMEDIATE"))
    return storageError();
  auto rollback = qScopeGuard([&] { execute(db, "ROLLBACK"); });
  auto row = loadRecord(db, key, str(request, "id"));
  if (has(row, "incomplete") && action != "cancelMoveOnline")
    return incompleteNotice();
  if (row.isEmpty() || has(row, "conflict") || has(row, "attempted") ||
      row.value("revision").toInt() != request.value("revision").toInt())
    return stale();
  const auto move = row.value("move").toMap();
  if (action == "cancelMoveOnline") {
    if (move.isEmpty())
      return stale();
    const auto target = str(move, "key");
    auto copy = loadRecord(db, target, str(move, "id"));
    // Cancelling never issues a remote delete. An uncertain copy needs to
    // remain available for reconciliation, even if the original is kept.
    if (belongsToMove(db, copy) && !has(copy, "attempted") &&
        !has(copy, "conflict") && copy.value("base").toMap().isEmpty() &&
        !erase(db, target, copy))
      return storageError();
    row.remove("move");
    row.remove("deleted");
    row.remove("operation");
  } else if (pending(row) || !has(book, "writable") || !active(book)) {
    return failed("Sync the original contact in a writable folder first.");
  } else if (action == "startMoveOnline") {
    const auto target = str(request, "destination");
    const auto destination = loadBook(db, target);
    if (!move.isEmpty() || !sameMailbox(book, destination) ||
        !has(destination, "writable"))
      return failed(
          "Choose another writable folder in this Microsoft account.");
    auto copy = fresh(row.value("card").toMap());
    copy["moveFrom"] = Map{{"key", key}, {"id", row.value("id")}};
    if (!saveRow(db, target, copy))
      return storageError();
    row["move"] = Map{{"key", target},
                      {"id", copy.value("id")},
                      {"label", destination.value("label")},
                      {"etag", row.value("base").toMap().value("etag")}};
  } else if (action == "finishMoveOnline" && !move.isEmpty() &&
             moveState(db, book, row) == "ready") {
    row["operation"] = uuid();
    row["deleted"] = true;
  } else
    return failed("Check the saved copy before removing the original.");
  row["revision"] = row.value("revision").toInt() + 1;
  if (!saveRow(db, key, row) || !execute(db, "COMMIT"))
    return storageError();
  rollback.dismiss();
  return ok();
}

Map received(const Map &server, const Map &existing) {
  Map saved{{"remote", server.value("remote")},
            {"base", server},
            {"card", server.value("card")},
            {"id", existing.value("id", uuid())},
            {"revision", existing.value("revision").toInt() + 1}};
  if (has(server, "incomplete"))
    saved["incomplete"] = true;
  if (existing.contains("move"))
    saved["move"] = existing.value("move");
  for (auto field : {"groups", "books"})
    if (server.contains(field))
      saved[field] = ids(server, field);
  return saved;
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
    if (has(row, "incomplete"))
      return incompleteNotice();
    if (action != "resolveOnline" &&
        (row.contains("move") || belongsToMove(db, row)))
      return failed("Finish or cancel the move before changing the contact.");
    if (has(row, "refresh"))
      return failed("This contact changed in another book. Sync this book "
                    "before editing.");
    row["revision"] = row.value("revision").toInt() + 1;
  } else if (action != "saveOnline" || ref.value("revision").toInt() != 0)
    return stale();

  bool remove = false;
  if (action == "resolveOnline") {
    if (!has(row, "conflict"))
      return stale();
    // A concurrent change invalidates the earlier removal confirmation.
    if (row.contains("move") && str(request, "choice") != "remote")
      return failed(
          "The original changed during a move. Review the server copy.");
    row.remove("move");
    const auto choice = str(request, "choice");
    auto other = row.value("theirs").toMap();
    if (choice == "remote" || choice == "both") {
      if (choice == "both") {
        auto copy = fresh(row.value("card").toMap());
        if (has(row, "deleted") || other.isEmpty() ||
            !memberships(book, row, copy) || !saveRow(db, key, copy))
          return failed("Cannot keep both versions.");
      }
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
  // A CardDAV upload merges with the complete original, including any
  // pictures the editor could not show. Check the actual payload before
  // committing an edit, including when using the local side of a conflict.
  if (!remove && !has(row, "deleted") && !incremental(book) &&
      !multipleBooks(book)) {
    const auto base = row.value("base").toMap();
    const auto card = row.value("card").toMap();
    const auto photo = str(card, "photo");
    if (!photo.isEmpty() && photo != str(base.value("card").toMap(), "photo") &&
        !str(base, "raw").isEmpty()) {
      const auto raw = QByteArray::fromBase64(str(base, "raw").toLatin1(),
                                             QByteArray::AbortOnBase64DecodingErrors);
      if (raw.isEmpty() || VCard::writeProvider(card, 4, raw, {}).isEmpty())
        return failed("The photo does not fit with the original contact. "
                      "Choose a smaller photo or remove it.");
    }
  }
  if (!remove && !has(row, "deleted") && pending(row) &&
      !memberships(book, input, row))
    return failed("Review group and address book permissions.");
  if (!remove && multipleBooks(book) && pending(row) &&
      !row.value("base").toMap().isEmpty()) {
    Statement sibling(db,
                      R"SQL(SELECT 1 FROM records r JOIN books b ON b.key=r.book
       WHERE b.active=1 AND r.pending=1 AND r.book!=?1 AND r.remote=?2
       AND json_extract(b.info,'$.generation')=?3 LIMIT 1)SQL");
    if (!sibling.bind(1, key.toUtf8()) ||
        !sibling.bind(2, str(row, "remote").toUtf8()) ||
        !sibling.bind(3, str(book, "generation").toUtf8()) ||
        sibling.step() != SQLITE_DONE)
      return failed(
          "Sync the pending changes to this contact in its other book first.");
  }
  if (!(remove ? erase(db, key, row) : saveRow(db, key, row)) ||
      !execute(db, "COMMIT"))
    return storageError();
  rollback.dismiss();
  return {{"ok", true}, {"card", publicCard(row)}};
}

// JMAP shares one contact across books. Outlook assigns a contact to one
// folder at a time. Correlate identities only within a single active grant.
bool updateSiblings(sqlite3 *db, const Map &book, const Rows &incoming) {
  const bool moved = str(book, "provider") == "microsoft";
  if ((!multipleBooks(book) && !moved) || incoming.isEmpty())
    return true;
  QList<QPair<QString, Map>> changes;
  {
    Statement read(db, R"SQL(
       SELECT r.book,r.record,json_extract(b.info,'$.book')
       FROM records r JOIN books b ON r.book=b.key
       WHERE b.active AND r.book!=?1 AND json_extract(b.info,'$.generation')=?2
          AND json_extract(b.info,'$.id')=?3
          AND r.remote IN (SELECT value FROM json_each(?4))
    )SQL");
    if (!read.bind(1, str(book, "key").toUtf8()) ||
        !read.bind(2, str(book, "generation").toUtf8()) ||
        !read.bind(3, str(book, "id").toUtf8()) ||
        !read.bind(4, QJsonDocument(QJsonArray::fromStringList(incoming.keys()))
                          .toJson(QJsonDocument::Compact)))
      return false;
    int state;
    while ((state = read.step()) == SQLITE_ROW) {
      auto previous = decode(read.text(1));
      const auto it = incoming.constFind(str(previous, "remote"));
      if (it == incoming.cend())
        continue;
      const auto key = QString::fromUtf8(read.text());
      const auto books = ids(*it, "books");
      if (has(*it, "incomplete") || has(*it, "skipped")) {
        if (has(previous, "incomplete"))
          continue;
        previous["incomplete"] = true;
        previous["revision"] = previous.value("revision").toInt() + 1;
      } else if (!moved && pending(previous)) {
        continue;
      } else if (moved && pending(previous)) {
        // A contact moved in Outlook. Preserve any unsent source edits.
        if (!previous.take("incomplete").toBool() &&
            has(previous, "conflict") &&
            previous.value("theirs").toMap().isEmpty())
          continue;
        previous["conflict"] = true;
        previous["theirs"] = Map{};
        previous["revision"] = previous.value("revision").toInt() + 1;
      } else if (moved || !books.contains(QString::fromUtf8(read.text(2)))) {
        previous["removed"] = true;
      } else if (previous.value("card") != it->value("card") ||
                 ids(previous, "books") != books) {
        previous["card"] = it->value("card");
        previous["books"] = books;
        previous["revision"] = previous.value("revision").toInt() + 1;
        previous["refresh"] = true;
      } else
        continue;
      changes.append({key, previous});
    }
    if (state != SQLITE_DONE)
      return false;
  }
  for (const auto &[key, row] : std::as_const(changes))
    if (!(has(row, "removed") ? erase(db, key, row) : saveRow(db, key, row)))
      return false;
  return true;
}

// Only a provider pull may project a read-only subset. Use the same
// strict validation for each addition as for local edits and persisted cards.
Map readableSubset(const Map &source) {
  Map kept;
  for (auto key : {"firstName", "lastName", "organization", "company",
                   "jobTitle", "notes"}) {
    if (!source.contains(key))
      continue;
    auto trial = kept;
    trial[key] = source.value(key);
    if (ContactStore::validOnlinePart(trial))
      kept = trial;
  }
  for (auto key : {"details", "emails", "phones", "addresses"}) {
    QVariantList rows;
    const auto values = source.value(key).toList();
    const int limit = QLatin1String(key) == "details" ? 64 : 32;
    int inspected = 0;
    for (const auto &row : values) {
      if (rows.size() >= limit || ++inspected > 512)
        break;
      rows.append(row);
      auto trial = kept;
      trial[key] = rows;
      if (!ContactStore::validOnlinePart(trial))
        rows.removeLast();
      else
        kept = trial;
    }
  }
  if (source.contains("photo")) {
    auto trial = kept;
    trial["photo"] = source.value("photo");
    if (ContactStore::validOnlinePart(trial))
      kept = trial;
  }
  return ContactStore::onlineFields(kept);
}

QString skippedName(const Map &item) {
  const auto card = item.value("card").toMap();
  auto name = str(item, "name");
  if (name.isEmpty())
    name = str(card, "firstName") + " " + str(card, "lastName");
  if (name.trimmed().isEmpty())
    name = str(card, "organization");
  if (name.trimmed().isEmpty())
    name = str(card, "displayName");
  if (name.trimmed().isEmpty())
    name = str(card.value("emails").toList().value(0).toMap(), "value");
  name = name.simplified();
  if (name.size() > 256 || !name.isValidUtf16())
    return {};
  for (const auto c : name)
    if (!c.isPrint())
      return {};
  return name;
}

bool prepareIncoming(Map &item) {
  const auto remote = str(item, "remote");
  if (remote.isEmpty() || remote.size() > 4096 || str(item, "etag").isEmpty())
    return false;
  if (has(item, "skipped"))
    return true;
  if (item.value("card").typeId() != QMetaType::QVariantMap)
    return false;
  const auto source = item.value("card").toMap();
  auto card = ContactStore::onlineFields(source);
  if (card.isEmpty()) {
    card = readableSubset(source);
    item["incomplete"] = true;
  }
  if (card.isEmpty()) {
    item["skipped"] = true;
    return true;
  }
  item["card"] = card;
  if (has(item, "incomplete") || encode(item).size() > 240 * 1024) {
    item.remove("raw");
    item["incomplete"] = true;
  }
  return encode(item).size() <= 240 * 1024;
}

bool normalizeRecord(Map &item) {
  const auto remote = str(item, "remote");
  const auto fields = ContactStore::onlineFields(item.value("card").toMap());
  if (has(item, "skipped") || has(item, "incomplete") || fields.isEmpty() ||
      remote.isEmpty() || remote.size() > 4096 || str(item, "etag").isEmpty() ||
      encode(item).size() > 240 * 1024)
    return false;
  item["card"] = fields;
  return true;
}

Map applySnapshot(sqlite3 *db, Map &book, const Map &result,
                  bool allowDelta = false) {
  const auto key = str(book, "key");
  if (result.value("records").metaType().id() != QMetaType::QVariantList ||
      result.value("writable").metaType().id() != QMetaType::Bool ||
      has(result, "incomplete") ||
      (result.contains("delta") &&
       result.value("delta").typeId() != QMetaType::Bool))
    return failed("The server did not return a complete book.");
  const bool delta = has(result, "delta");
  const auto cursor = str(result, "cursor");
  if ((delta &&
       (!allowDelta || multipleBooks(book) || str(book, "cursor").isEmpty())) ||
      ((delta || incremental(book) || result.contains("cursor")) &&
       (cursor.isEmpty() || cursor.size() > 16384 ||
        result.value("cursor").typeId() != QMetaType::QString)))
    return failed("Missing or invalid address book sync token.");
  QSet<QString> deleted;
  if (result.contains("removed")) {
    const auto removed = result.value("removed");
    if ((removed.typeId() != QMetaType::QVariantList &&
         removed.typeId() != QMetaType::QStringList) ||
        (!delta && !removed.toList().isEmpty()))
      return failed("Invalid list of deleted contacts.");
    for (const auto &item : removed.toList()) {
      const auto remote = item.toString();
      if (item.typeId() != QMetaType::QString || remote.isEmpty() ||
          remote.size() > 4096 || deleted.contains(remote))
        return failed("Invalid deleted contact identifier.");
      deleted.insert(remote);
    }
  }
  Rows incoming;
  auto replacements = book.value("replacements").toMap();
  auto skipped = delta ? book.value("skipped").toMap() : Map{};
  for (const auto &remote : deleted)
    skipped.remove(remote);
  QMap<QString, QString> uidToId;
  for (const auto &entry : result.value("records").toList()) {
    auto item = entry.toMap();
    const auto remote = str(item, "remote");
    const auto previous = item.take("previous").toStringList();
    if (!prepareIncoming(item) || incoming.contains(remote) ||
        deleted.contains(remote))
      return failed("An invalid or duplicate card stopped this sync. The "
                    "previous book is intact.");
    if (grouped(book) || incremental(book)) {
      if (multipleBooks(book) &&
          !ids(item, "books").contains(str(book, "book")))
        return failed("Unexpected address book membership.");
      const auto uid = str(item, "uid");
      if (!uid.isEmpty() && uidToId.contains(uid))
        return failed("Duplicate contact identity. Review this book online.");
      if (!uid.isEmpty())
        uidToId.insert(uid, remote);
    }
    if (str(book, "provider") == "google" &&
        (has(item, "incomplete") || has(item, "skipped"))) {
      for (const auto &old : previous)
        if (deleted.contains(old))
          replacements[old] = remote;
    }
    if (has(item, "skipped"))
      skipped[remote] = skippedName(item);
    else
      skipped.remove(remote);
    incoming.insert(remote, item);
  }
  // Google may retire a resource ID in the same delta as its replacement.
  // Until we can read that replacement, a tombstone for the old ID does
  // not prove a deletion. Keep the old card and any pending edit frozen.
  for (auto it = replacements.begin(); it != replacements.end();) {
    const auto old = it.key();
    const auto target = it.value().toString();
    if (incoming.contains(old)) {
      it = replacements.erase(it);
      continue;
    }
    const auto next = incoming.value(target);
    if (has(next, "incomplete") || has(next, "skipped") ||
        (delta && next.isEmpty() && !deleted.contains(target))) {
      deleted.remove(old);
      incoming.insert(old, Map{{"remote", old}, {"skipped", true}});
      ++it;
    } else {
      deleted.insert(old);
      it = replacements.erase(it);
    }
  }
  // The new cursor and all of its pages commit together. Omission only
  // means deletion for a complete snapshot, never a changes feed.
  if (!execute(db, "BEGIN IMMEDIATE"))
    return storageError();
  auto rollback = qScopeGuard([&] { execute(db, "ROLLBACK"); });
  if (!updateSiblings(db, book, incoming))
    return storageError();
  QList<Map> updates, removed;
  {
    Statement read(db, delta ? "SELECT record FROM records WHERE book=?1 AND "
                               "remote IN (SELECT value FROM json_each(?2))"
                             : "SELECT record FROM records WHERE book=?1");
    if (!read.bind(1, key.toUtf8()) ||
        (delta &&
         !read.bind(2, QJsonDocument(QJsonArray::fromStringList(
                                         incoming.keys() + deleted.values()))
                           .toJson(QJsonDocument::Compact))))
      return storageError();
    int state;
    while ((state = read.step()) == SQLITE_ROW) {
      auto row = decode(read.text());
      if (row.isEmpty())
        return storageError();
      const auto base = row.value("base").toMap();
      auto remote = str(row, "remote");
      if (base.isEmpty() && has(row, "attempted") && !incoming.contains(remote))
        remote = uidToId.value(remote.chopped(4), remote);
      const auto server = incoming.take(remote);
      // A partial view is neither a deletion nor a delivery receipt.
      // Preserve the actual edit, its baseline and any uncertain attempt.
      if (has(server, "skipped") ||
          (has(server, "incomplete") && pending(row))) {
        if (skipped.contains(remote) &&
            skipped.value(remote).toString().isEmpty())
          skipped[remote] = skippedName(row);
        if (!has(row, "incomplete") || remote != str(row, "remote")) {
          row["incomplete"] = true;
          row["remote"] = remote;
          row["revision"] = row.value("revision").toInt() + 1;
          updates.append(row);
        }
        continue;
      }
      const bool wasIncomplete = row.take("incomplete").toBool();
      if (!pending(row)) {
        if (server.isEmpty())
          removed.append(row);
        else if (wasIncomplete != has(server, "incomplete") ||
                 has(row, "refresh") ||
                 str(base, "etag") != str(server, "etag") ||
                 ids(row, "groups") != ids(server, "groups") ||
                 ids(row, "books") != ids(server, "books"))
          updates.append(received(server, row));
        continue;
      }
      if (server.isEmpty() && has(row, "deleted")) {
        removed.append(row);
        continue;
      }
      // Older pending edits may carry the editor's empty photo field.
      auto edited = row.value("card").toMap();
      if (str(edited, "photo").isEmpty())
        edited.remove("photo");
      if (!server.isEmpty() && !has(row, "deleted") &&
          ids(row, "groups") == ids(server, "groups") &&
          ids(row, "books") == ids(server, "books") &&
          (server.value("card") == edited ||
           str(server, "etag") == str(row, "confirmed"))) {
        updates.append(received(server, row));
        continue;
      }
      if ((!has(row, "attempted") && !has(row, "conflict") &&
           str(server, "etag") == str(base, "etag") &&
           ids(server, "groups") == ids(base, "groups") &&
           ids(server, "books") == ids(base, "books")) ||
          (has(row, "conflict") && row.value("theirs").toMap() == server)) {
        if (wasIncomplete) {
          row["revision"] = row.value("revision").toInt() + 1;
          updates.append(row);
        }
        continue;
      }
      row["conflict"] = true;
      if (!server.isEmpty())
        row["remote"] = str(server, "remote");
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
    if (!has(row, "skipped") && !saveRow(db, key, received(row, {})))
      return storageError();
  auto updated = book;
  if (grouped(book)) {
    if (result.value("groups").metaType().id() != QMetaType::QVariantList ||
        result.value("groups").toList().size() > 512)
      return failed("Incomplete address book groups.");
    updated["groups"] = result.value("groups");
  }
  if (replacements.isEmpty())
    updated.remove("replacements");
  else
    updated["replacements"] = replacements;
  if (skipped.isEmpty())
    updated.remove("skipped");
  else
    updated["skipped"] = skipped;
  updated["serverWritable"] = has(result, "writable");
  updated["writable"] = has(result, "writable") && !has(book, "downloadOnly");
  updated["error"] = QString();
  if (result.contains("cursor"))
    updated["cursor"] = result.value("cursor");
  else
    updated.remove("cursor");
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
    auto cursor = str(book, "cursor");
    if (!multipleBooks(book) && !cursor.isEmpty()) {
      // Recovery after interruption needs to see even an unchanged server
      // record. An empty delta can never prove whether a write succeeded.
      Statement check(db, "SELECT 1 FROM records WHERE book=?1 AND pending=1 "
                          "AND json_extract(record,'$.incomplete') IS NOT 1 "
                          "AND json_extract(record,'$.attempted')=1 LIMIT 1");
      if (!check.bind(1, key.toUtf8()))
        return storageError();
      const auto state = check.step();
      if (state == SQLITE_ROW)
        cursor.clear();
      else if (state != SQLITE_DONE)
        return storageError();
    }
    auto data = call({{"action", "pull"}, {"cursor", cursor}});
    return has(data, "ok") ? applySnapshot(db, book, data, !cursor.isEmpty())
                           : data;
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
  if (has(book, "downloadOnly"))
    return ok();
  QList<Map> queue;
  {
    Statement read(
        db, "SELECT record FROM records WHERE book=?1 AND pending=1 "
            "AND conflict=0 AND json_extract(record,'$.incomplete') IS NOT 1 "
            "ORDER BY id LIMIT 50");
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
    // Checking a previous move's destination may have revealed that this
    // contact, too, was moved remotely. Never send a stale queued revision.
    if (loadRecord(db, key, str(row, "id")) != row)
      return fail(stale());
    if (row.contains("moveFrom")) {
      const auto from = row.value("moveFrom").toMap();
      if (has(loadRecord(db, str(from, "key"), str(from, "id")), "incomplete"))
        continue;
    }
    if (row.contains("move")) {
      // Recheck the destination after the confirmation and before the
      // deletion. Losing access or changing either copy blocks removal.
      const auto move = row.value("move").toMap();
      const auto target = str(move, "key");
      auto destination = loadBook(db, target);
      auto blocked = [&] {
        return has(loadRecord(db, target, str(move, "id")), "incomplete");
      };
      if (blocked())
        continue;
      if (moveState(db, book, row) != "removing")
        return fail(failed("The destination changed. The original was kept."));
      auto snapshot = transfer({{"action", "pull"},
                                {"id", destination.value("id")},
                                {"generation", destination.value("generation")},
                                {"book", destination.value("book")},
                                {"cursor", destination.value("cursor")}});
      if (!has(snapshot, "ok") ||
          !has(applySnapshot(db, destination, snapshot,
                             !str(destination, "cursor").isEmpty()),
               "ok"))
        return fail(
            failed("Could not verify both copies. The original was kept."));
      if (blocked())
        continue;
      if (moveState(db, book, row) != "removing" ||
          loadRecord(db, key, str(row, "id")) != row)
        return fail(
            failed("Could not verify both copies. The original was kept."));
    }
    const auto base = row.value("base").toMap();
    // The marker must be durable before sending. A lost reply is resolved
    // against the next snapshot, never by blindly repeating a write.
    row["attempted"] = true;
    if (!saveRow(db, key, row))
      return storageError();
    auto card = row.value("card").toMap();
    if (grouped(book)) {
      for (auto field : {"groups", "books"})
        if (row.contains(field))
          card[field] = row.value(field);
    }
    const auto result =
        call({{"action", has(row, "deleted") ? "delete" : "put"},
              {"remote", row.value("remote")},
              {"operation", row.value("operation")},
              {"etag", str(base, "etag")},
              {"raw", str(base, "raw")},
              {"card", card}});
    if (!has(result, "ok")) {
      const auto code = str(result, "code");
      if (code == "offline" || code == "forbidden" || code == "invalid" ||
          code == "unsupported" || code == "too-large" ||
          code == "unauthorized" || code == "auth" || code == "keyring" ||
          code == "busy" || code == "authorization" || code == "storage" ||
          code == "stale") {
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
    } else if (incremental(book)) {
      // Incremental feeds can lag behind a successful save.
      // Accept only the authoritative saved contact, never an assumed echo.
      auto saved = result.value("record").toMap();
      const auto remote = str(saved, "remote");
      if (!normalizeRecord(saved) || remote != str(result, "remote") ||
          (!base.isEmpty() && str(base, "remote") != remote))
        return fail(failed(
            "Could not verify the saved contact. Sync again to review it."));
      if (!saveRow(db, key, received(saved, row)))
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
  if (incremental(book))
    return ok();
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
  if (action == "resetDefaultOnline")
    return execute(db_, "DELETE FROM book_preferences") ? ok() : storageError();
  if (action == "defaultOnline") {
    auto result = defaultBook(db_);
    if (!has(result, "ok"))
      return result;
    const auto target = str(result, "defaultKey");
    if (!target.isEmpty()) {
      const auto status = updateBooks(db_, transfer({{"action", "status"}}));
      if (!has(status, "ok"))
        return status;
      const auto selected = loadBook(db_, target);
      if (selected.isEmpty() || !active(selected) ||
          !has(selected, "writable") || has(selected, "reconnectRequired"))
        return failed("The default book is unavailable. Select a writable book "
                      "or reset to On This Device in Online address books.");
    }
    return {
        {"ok", true}, {"key", target}, {"label", result.value("defaultLabel")}};
  }
  if (action == "onlineGrants")
    return grantList(db_);
  const bool move = action == "startMoveOnline" ||
                    action == "finishMoveOnline" ||
                    action == "cancelMoveOnline";
  if (move || action == "preferencesOnline" || action == "books" ||
      action == "sync" || action == "createGroup" || action == "shareOnline") {
    const auto status = updateBooks(db_, transfer({{"action", "status"}}));
    onlineReady_ = has(status, "ok");
    if (!onlineReady_)
      return status;
  }
  if (action == "books") {
    if (!scheduled(db_))
      wakeHint(dataDir_, false);
    return books(db_);
  }
  const auto book = loadBook(db_, key);
  if (book.isEmpty())
    return failed("Reload Online Accounts to check this address book.");
  if (action == "preferencesOnline")
    return preferences(db_, book, request, dataDir_);
  if (move)
    return moveOnline(db_, book, request);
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
  if (action == "createGroup") {
    const auto label = str(request, "label").trimmed();
    if (!grouped(book) || !active(book) || !has(book, "writable") ||
        label.isEmpty() || label.size() > 256)
      return failed("Choose a name and a writable address book.");
    const auto result = transfer({{"action", "createGroup"},
                                  {"id", book.value("id")},
                                  {"generation", book.value("generation")},
                                  {"book", book.value("book")},
                                  {"label", label},
                                  {"operation", uuid()}});
    if (!has(result, "ok"))
      return result;
    auto updated = book;
    const auto snapshot = transfer({{"action", "pull"},
                                    {"id", book.value("id")},
                                    {"generation", book.value("generation")},
                                    {"book", book.value("book")}});
    if (!has(snapshot, "ok") ||
        !has(applySnapshot(db_, updated, snapshot), "ok"))
      return failed(
          "The group was created. Sync the book to refresh its groups.");
    return ok();
  }
  if (action == "sync") {
    if (has(request, "automatic")) {
      if (!active(book) || book.value("intervalMinutes").toInt() <= 0 ||
          str(book, "lastSync").isEmpty() || has(book, "reconnectRequired"))
        return failed("Check this address book before scheduling a refresh.");
      Statement review(db_,
                       "SELECT 1 FROM records WHERE book=?1 AND pending=1 AND "
                       "json_extract(record,'$.incomplete') IS NOT 1 AND "
                       "(conflict OR json_extract(record,'$.attempted')=1 OR "
                       "json_type(record,'$.move') IS NOT NULL OR "
                       "json_type(record,'$.moveFrom') IS NOT NULL) LIMIT 1");
      if (!review.bind(1, key.toUtf8()) || review.step() != SQLITE_DONE)
        return failed("Complete the pending review in this address book.");
    }
    const auto result = synchronize(db_, book, transfer);
    if (!has(result, "ok"))
      return result;
    // Only a completed sync arms the schedule. A preflight pull, group
    // refresh or failed first upload must not authorize future transfers.
    auto completed = loadBook(db_, key);
    if (completed.isEmpty())
      return storageError();
    completed["lastSync"] = now();
    return saveBook(db_, completed) ? result : storageError();
  }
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
