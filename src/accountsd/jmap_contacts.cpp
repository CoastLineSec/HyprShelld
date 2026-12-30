#include "jmap_contacts.h"

#include "component/strict_json.h"

#include <QCryptographicHash>
#include <QDate>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QSslConfiguration>
#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <optional>

namespace HyprShelld::Accounts {
namespace JmapContacts {
namespace {
using namespace Qt::StringLiterals;
using Map = QVariantMap;
using Object = QJsonObject;
using Array = QJsonArray;
const QString core = "urn:ietf:params:jmap:core";
const QString contacts = "urn:ietf:params:jmap:contacts";
const QUrl sessionUrl("https://api.fastmail.com/jmap/session");
constexpr int maxBody = 12 * 1024 * 1024;
constexpr int maxRecords = 5000;

QByteArray encode(const Object &obj) {
  return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}
bool id(const QString &text) {
  static const QRegularExpression pattern(R"(\A[A-Za-z0-9_-]{1,255}\z)");
  return pattern.match(text).hasMatch();
}
bool safe(const QString &text, int limit = 1024) {
  static const QRegularExpression controls(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}])");
  return !text.trimmed().isEmpty() && text.size() <= limit &&
         !controls.match(text).hasMatch();
}

Map failure(const QString &code) {
  return {{"ok", false},
          {"code", code},
          {"error",
           code == "unsupported" ? "Keep this contact on the device or remove "
                                   "unsupported fields before syncing."
           : code == "uncertain" ? "The server may have applied the change. "
                                   "Check for changes before retrying."
           : code == "conflict"
               ? "This contact changed. Review both copies before continuing."
           : code == "forbidden" ? "Check access to this Fastmail address book."
           : code == "unauthorized"
               ? "Reconnect Fastmail in Online Accounts."
               : "Fastmail could not complete this address book request."}};
}

bool booleanSet(const QJsonValue &value, bool identifiers = true) {
  if (!value.isObject())
    return false;
  const auto obj = value.toObject();
  for (auto it = obj.begin(); it != obj.end(); ++it)
    if (!it.value().toBool() || !(identifiers ? id(it.key()) : safe(it.key())))
      return false;
  return true;
}

Object setOf(const QStringList &values) {
  Object result;
  for (const auto &id : values)
    result[id] = true;
  return result;
}

QString text(const Object &obj, const QString &key) {
  return obj.value(key).toString();
}

QString formatted(const Object &obj) {
  const auto full = text(obj, "full").trimmed();
  if (!full.isEmpty())
    return full;
  QStringList parts;
  for (const auto &part : obj[u"components"_s].toArray())
    if (part[u"kind"_s] != "separator")
      parts << part[u"value"_s].toString();
  return parts.join(" ").trimmed();
}

QStringList preferred(const Object &values) {
  auto ids = values.keys();
  std::stable_sort(ids.begin(), ids.end(),
                   [&](const QString &a, const QString &b) {
                     return values[a][u"pref"_s].toInt(101) <
                            values[b][u"pref"_s].toInt(101);
                   });
  return ids;
}

const QMap<QString, QString> channelValues{
    {"emails", "address"}, {"phones", "number"}, {"addresses", "full"}};
const QMap<QString, QString> nameKinds{
    {"prefix", "prefix"}, {"given2", "middleName"}, {"suffix", "suffix"}};

// The source document is retained for opaque properties. Only the fields
// explicitly mapped here can enter the editor or an email suggestion.
Map decodeCard(const Object &source) {
  Map card;
  QVariantList details;
  auto detail = [&](const QString &type, const QString &value,
                    const QString &label = {}) {
    if (!value.isEmpty())
      details.append(Map{{"type", type}, {"value", value}, {"label", label}});
  };
  const auto name = source[u"name"_s].toObject();
  for (const auto &part : name[u"components"_s].toArray()) {
    const auto kind = part[u"kind"_s].toString(),
               value = part[u"value"_s].toString();
    if (nameKinds.contains(kind))
      detail(nameKinds.value(kind), value);
    else if (kind == "given" || kind == "surname" || kind == "surname2") {
      const QString key = kind == "given" ? "firstName" : "lastName";
      card[key] = (card.value(key).toString() + " " + value).trimmed();
    }
  }
  card[u"company"_s] = source[u"kind"_s] == "org";
  for (const auto &bucket :
       QStringList{"organizations", "titles", "notes", "nicknames", "links",
                   "anniversaries"}) {
    const auto values = source[bucket].toObject();
    for (const auto &key : preferred(values)) {
      const auto value = values[key].toObject();
      if (bucket == "organizations" && !card.contains("organization")) {
        card[u"organization"_s] = text(value, "name");
        for (const auto &unit : value[u"units"_s].toArray())
          detail("department", unit[u"name"_s].toString());
      } else if (bucket == "titles") {
        if (value[u"kind"_s] == "role")
          detail("role", text(value, "name"));
        else if (!card.contains("jobTitle"))
          card[u"jobTitle"_s] = text(value, "name");
      } else if (bucket == "notes" && !card.contains("notes"))
        card[u"notes"_s] = text(value, "note");
      else if (bucket == "nicknames")
        detail("nickname", text(value, "name"), text(value, "label"));
      else if (bucket == "links")
        detail("website", text(value, "uri"), text(value, "label"));
      else if (bucket == "anniversaries" &&
               (value[u"kind"_s] == "birth" || value[u"kind"_s] == "wedding")) {
        const auto date = value[u"date"_s].toObject();
        QDate stamp(date[u"year"_s].toInt(2000), date[u"month"_s].toInt(),
                    date[u"day"_s].toInt());
        if (stamp.isValid())
          detail(value[u"kind"_s] == "birth" ? "birthday" : "anniversary",
                 date.contains("year") ? stamp.toString(Qt::ISODate)
                                       : stamp.toString("--MM-dd"));
      }
    }
  }
  if (!card.contains("firstName") && !card.contains("lastName") &&
      !text(name, "full").isEmpty() &&
      card.value("organization").toString() != text(name, "full"))
    card[u"firstName"_s] = text(name, "full");
  const auto pronouns = source[u"speakToAs"_s][u"pronouns"_s].toObject();
  for (const auto &value : pronouns)
    detail("pronouns", value[u"pronouns"_s].toString());
  for (const auto &key : channelValues.keys()) {
    QVariantList rows;
    const auto entries = source[key].toObject();
    for (const auto &entry : preferred(entries)) {
      const auto field = entries[entry].toObject();
      auto label = text(field, "label");
      if (label.isEmpty()) {
        if (field[u"features"_s][u"mobile"_s].toBool())
          label = "Mobile";
        else if (field[u"contexts"_s][u"work"_s].toBool())
          label = "Work";
        else if (field[u"contexts"_s][u"private"_s].toBool())
          label = "Home";
      }
      const auto value = key == "addresses"
                             ? formatted(field)
                             : text(field, channelValues.value(key));
      if (!value.isEmpty())
        rows.append(Map{{"label", label}, {"value", value}});
    }
    card[key] = rows;
  }
  card[u"details"_s] = details;
  return card;
}

// Match existing nested ids by value, then by position for edited values.
// Unrepresented per-entry metadata and other server-owned fields survive.
Object mergeRows(const Object &original, const QList<Object> &rows,
                 const QString &key) {
  Object result;
  auto ids = preferred(original);
  int count = 0;
  QStringList matched;
  for (const auto &row : rows) {
    QString match;
    for (const auto &candidate : std::as_const(ids))
      if (original[candidate][key] == row[key]) {
        match = candidate;
        break;
      }
    ids.removeOne(match);
    matched.append(match);
  }
  for (int i = 0; i < rows.size(); ++i) {
    auto name = matched[i];
    if (name.isEmpty() && !ids.isEmpty())
      name = ids.takeFirst();
    if (name.isEmpty()) {
      do {
        name = "entry" + QString::number(++count);
      } while (original.contains(name) || result.contains(name));
    }
    auto row = original[name].toObject();
    if (key == "full" && formatted(row) != text(rows[i], key)) {
      for (const auto *field : {"components", "isOrdered", "coordinates",
                                "timeZone", "countryCode", "defaultSeparator"})
        row.remove(field);
    }
    for (auto it = rows[i].begin(); it != rows[i].end(); ++it)
      if (it.value().isNull())
        row.remove(it.key());
      else
        row[it.key()] = it.value();
    result[name] = row;
  }
  return result;
}

std::optional<Object> patchCard(const Map &card, const Object &original) {
  if (!card.value("photo").toString().isEmpty())
    return std::nullopt;
  const auto before = decodeCard(original);
  Object patch;
  auto assign = [&](const QString &key, const Object &value) {
    if (value == original[key].toObject())
      return;
    patch[key] =
        value.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(value);
  };
  auto changed = [&](const QString &key) {
    return card.value(key).toString() != before.value(key).toString();
  };
  if (card.value("company").toBool() != before.value("company").toBool())
    patch[u"kind"_s] = card.value("company").toBool() ? "org" : "individual";

  auto details = [](const Map &item) {
    QMap<QString, QList<Map>> fields;
    for (const auto &row : item.value("details").toList())
      fields[row.toMap().value("type").toString()].append(row.toMap());
    return fields;
  };
  const auto fields = details(card);
  const auto old = details(before);
  const QStringList supported{"prefix",   "middleName", "suffix",  "department",
                              "role",     "nickname",   "website", "pronouns",
                              "birthday", "anniversary"};
  for (auto it = fields.begin(); it != fields.end(); ++it)
    if (!supported.contains(it.key()))
      return std::nullopt;

  if (changed("firstName") || changed("lastName") ||
      fields.value("prefix") != old.value("prefix") ||
      fields.value("middleName") != old.value("middleName") ||
      fields.value("suffix") != old.value("suffix")) {
    Array parts;
    QStringList words;
    auto add = [&](const QString &kind, const QString &value) {
      if (value.isEmpty())
        return;
      parts.append(Object{{"kind", kind}, {"value", value}});
      words << value;
    };
    for (const auto &kind :
         QStringList{"prefix", "given", "given2", "surname", "suffix"}) {
      if (kind == "given" || kind == "surname")
        add(kind,
            card.value(kind == "given" ? "firstName" : "lastName").toString());
      else
        for (const auto &row : fields.value(nameKinds.value(kind)))
          add(kind, row.value("value").toString());
    }
    auto name = original[u"name"_s].toObject();
    if (parts.isEmpty())
      name = {};
    else {
      name[u"full"_s] = words.join(' ');
      name[u"components"_s] = parts;
      name[u"isOrdered"_s] = true;
    }
    assign("name", name);
  }
  for (const auto &key : channelValues.keys()) {
    const auto entries = card.value(key).toList();
    if (before.value(key).toList() == entries)
      continue;
    QList<Object> rows;
    for (const auto &row : entries) {
      const auto entry = row.toMap();
      const auto label = entry.value("label").toString();
      rows.append(
          Object{{channelValues.value(key), entry.value("value").toString()},
                 {"label", label.isEmpty() ? QJsonValue(QJsonValue::Null)
                                           : QJsonValue(label)},
                 {"pref", int(rows.size()) + 1}});
    }
    assign(key,
           mergeRows(original[key].toObject(), rows, channelValues.value(key)));
  }
  for (const auto &bucket : QStringList{"organizations", "titles", "notes"}) {
    const QString key = bucket == "organizations" ? "organization"
                        : bucket == "titles"      ? "jobTitle"
                                                  : "notes";
    const bool organization = bucket == "organizations";
    if (!changed(key) && (!organization || fields.value("department") ==
                                               old.value("department")))
      continue;
    auto entries = original[bucket].toObject();
    QString first;
    for (const auto &candidate : preferred(entries)) {
      if (bucket == "titles" && entries[candidate][u"kind"_s] == "role")
        continue;
      first = candidate;
      break;
    }
    if (first.isEmpty()) {
      first = "primary";
      while (entries.contains(first))
        first += "_";
    }
    auto record = entries[first].toObject();
    const auto value = card.value(key).toString();
    const QString field = key == "notes" ? "note" : "name";
    if (value.isEmpty())
      record.remove(field);
    else
      record[field] = value;
    if (organization && fields.value("department") != old.value("department")) {
      Array units;
      for (const auto &row : fields.value("department"))
        units.append(Object{{"name", row.value("value").toString()}});
      if (units.isEmpty())
        record.remove("units");
      else
        record[u"units"_s] = units;
    }
    if (value.isEmpty() && !record.contains("units"))
      entries.remove(first);
    else
      entries[first] = record;
    assign(bucket, entries);
  }
  for (const auto &kind : QStringList{"role", "nickname", "website", "pronouns",
                                      "birthday", "anniversary"}) {
    if (fields.value(kind) == old.value(kind))
      continue;
    const bool date = kind == "birthday" || kind == "anniversary";
    const QString bucket = kind == "role"       ? "titles"
                           : kind == "nickname" ? "nicknames"
                           : kind == "website"  ? "links"
                           : kind == "pronouns" ? "speakToAs"
                                                : "anniversaries";
    const QString attr = kind == "pronouns"  ? "pronouns"
                         : kind == "website" ? "uri"
                         : date              ? "date"
                                             : "name";
    const QString subtype = kind == "role"       ? "role"
                            : kind == "birthday" ? "birth"
                                                 : "wedding";
    auto entries = patch.contains(bucket) ? patch[bucket].toObject()
                                          : original[bucket].toObject();
    if (kind == "pronouns")
      entries = entries[u"pronouns"_s].toObject();
    Object mapped;
    for (const auto &key : entries.keys()) {
      if ((date || kind == "role") && entries[key][u"kind"_s] != subtype)
        continue;
      if (date && (!entries[key][u"date"_s][u"month"_s].isDouble() ||
                   !entries[key][u"date"_s][u"day"_s].isDouble()))
        continue;
      mapped[key] = entries.take(key);
    }
    QList<Object> rows;
    for (const auto &row : fields.value(kind)) {
      const auto value = row.value("value").toString();
      Object data{{attr, value}};
      if (date) {
        const bool yearless = value.startsWith("--");
        const auto dt = QDate::fromString(
            yearless ? "2000" + value.mid(1) : value, Qt::ISODate);
        if (!dt.isValid())
          return std::nullopt;
        Object parts{{"month", dt.month()}, {"day", dt.day()}};
        if (!yearless)
          parts[u"year"_s] = dt.year();
        data[u"date"_s] = parts;
      }
      if (date || kind == "role")
        data[u"kind"_s] = subtype;
      if (kind == "website" || kind == "nickname") {
        const auto label = row.value("label").toString();
        data[u"label"_s] =
            label.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(label);
      }
      rows.append(data);
    }
    const auto merged = mergeRows(mapped, rows, attr);
    for (auto it = merged.begin(); it != merged.end(); ++it) {
      auto key = it.key();
      while (entries.contains(key))
        key += "_";
      entries[key] = it.value();
    }
    if (kind == "pronouns") {
      auto spoken = original[bucket].toObject();
      if (entries.isEmpty())
        spoken.remove("pronouns");
      else
        spoken[u"pronouns"_s] = entries;
      entries = spoken;
    }
    assign(bucket, entries);
  }
  return patch;
}

QStringList memberships(const Object &source, const QSet<QString> &selected) {
  QStringList result;
  for (const auto &book : source[u"addressBookIds"_s].toObject().keys())
    if (selected.contains(book))
      result.append(book);
  return result;
}

QStringList groupIds(const QMap<QString, Object> &groups, const QString &uid) {
  QStringList result;
  for (auto it = groups.begin(); it != groups.end(); ++it)
    if (it.value()[u"members"_s][uid].toBool())
      result.append(it.key());
  return result;
}

QString version(const Object &original, const QStringList &groups) {
  const auto data = encode(
      Object{{"card", original}, {"groups", Array::fromStringList(groups)}});
  return QString::fromLatin1(
      QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

bool readList(const QVariant &input, QStringList &output) {
  if (input.typeId() != QMetaType::QVariantList &&
      input.typeId() != QMetaType::QStringList)
    return false;
  const auto values = input.toList();
  if (values.size() > 256)
    return false;
  output.clear();
  for (const auto &value : values) {
    if (value.typeId() != QMetaType::QString || !id(value.toString()) ||
        output.contains(value.toString()))
      return false;
    output << value.toString();
  }
  return true;
}

struct Session {
  QString account;
  const std::atomic_bool &cancelled;
  const Exchange &exchange;
  QUrl api;
  QString error = "incomplete";
  QDeadlineTimer deadline{35000};
  bool readOnly = true;
  int batch = 100;
  int maxSet = 100;
  QMap<QString, Map> books;
  QSet<QString> selected;
  QString book;
  QString state;
  QMap<QString, Object> cards;
  QMap<QString, Object> groups;
  QMap<QString, QString> byUid;
  QSet<QString> incomplete;

  Session(const QString &account, const std::atomic_bool &cancelled,
          const Exchange &exchange)
      : account(account), cancelled(cancelled), exchange(exchange) {}

  Object json(const QUrl &url, const QByteArray &body = {},
              bool write = false) {
    if (cancelled.load() || deadline.hasExpired()) {
      error = "offline";
      return {};
    }
    const auto response = exchange(url, body);
    error = write ? "uncertain" : "incomplete";
    if (response.status == 401)
      error = "unauthorized";
    else if (response.status == 403)
      error = "forbidden";
    else if (!write && (!response.status || response.status == 429 ||
                        response.status >= 500))
      error = "offline";
    if (response.status != 200)
      return {};
    auto parsed =
        Components::parseStrictJsonObject(response.body, {maxBody, 28});
    return parsed ? *parsed.value : Object{};
  }

  Object call(const QString &method, Object args) {
    args[u"accountId"_s] = account;
    const bool write = method == "ContactCard/set";
    const auto response =
        json(api,
             encode({{"using", Array{core, contacts}},
                     {"methodCalls", Array{Array{method, args, "sync"}}}}),
             write);
    const auto list = response[u"methodResponses"_s].toArray();
    if (list.size() != 1)
      return {};
    const auto parts = list.first().toArray();
    if (parts.size() != 3 || parts[2] != "sync")
      return {};
    const auto result = parts[1].toObject();
    if (parts[0] == "error") {
      const auto type = text(result, "type");
      if (type == "stateMismatch")
        error = "conflict";
      if (type == "forbidden" || type == "accountReadOnly" ||
          type == "accountNotFound")
        error = "forbidden";
      if (type == "invalidArguments" || type == "unknownMethod")
        error = "unsupported";
      return {};
    }
    return parts[0] == method && result[u"accountId"_s] == account ? result
                                                                   : Object{};
  }

  bool authorize() {
    const auto session = json(sessionUrl);
    if (session.isEmpty())
      return false;
    const auto root = session[u"capabilities"_s][core].toObject();
    const auto entry = session[u"accounts"_s][account].toObject();
    const auto primary = session[u"primaryAccounts"_s][contacts];
    const auto endpoint = text(session, "apiUrl");
    if ((endpoint != "https://api.fastmail.com/jmap/api/" &&
         endpoint != "https://api.fastmail.com/jmap/api") ||
        !session[u"capabilities"_s][contacts].isObject() ||
        !session[u"capabilities"_s][core].isObject() ||
        !entry[u"isPersonal"_s].toBool() || !entry[u"isReadOnly"_s].isBool() ||
        !entry[u"accountCapabilities"_s][contacts].isObject() ||
        (!primary.isUndefined() && primary != account)) {
      error = "forbidden";
      return false;
    }
    api = QUrl(endpoint, QUrl::StrictMode);
    readOnly = entry[u"isReadOnly"_s].toBool();
    batch = qMin(256, root[u"maxObjectsInGet"_s].toInt(100));
    maxSet = qMin(256, root[u"maxObjectsInSet"_s].toInt(100));
    if (batch < 1 || maxSet < 1)
      return false;
    const auto result = call("AddressBook/get",
                             {{"ids", QJsonValue::Null},
                              {"properties", Array{"id", "name", "myRights"}}});
    const auto rows = result[u"list"_s].toArray();
    if (!result[u"list"_s].isArray() || rows.size() > 64 ||
        !result[u"notFound"_s].toArray().isEmpty())
      return false;
    QSet<QString> ids;
    for (const auto &row : rows) {
      const auto key = row[u"id"_s].toString();
      const auto name = row[u"name"_s].toString();
      const auto rights = row[u"myRights"_s].toObject();
      if (!id(key) || ids.contains(key) || !safe(name, 256) ||
          !rights[u"mayRead"_s].isBool() || !rights[u"mayWrite"_s].isBool())
        return false;
      ids.insert(key);
      if (rights[u"mayRead"_s].toBool())
        books[key] = {
            {"id", key},
            {"label", name},
            {"writable", !readOnly && rights[u"mayWrite"_s].toBool()}};
    }
    if (books.isEmpty()) {
      error = "forbidden";
      return false;
    }
    return true;
  }

  bool writable(const QString &key) const {
    return books.value(key).value("writable").toBool();
  }
  bool writableGroup(const Object &group) const {
    for (const auto &key : group[u"addressBookIds"_s].toObject().keys())
      if (!selected.contains(key) || !writable(key))
        return false;
    return true;
  }

  bool get(const Array &ids) {
    const auto result = call("ContactCard/get", {{"ids", ids}});
    const auto version = text(result, "state");
    const auto list = result[u"list"_s].toArray();
    if (!safe(version) || (!state.isEmpty() && state != version) ||
        !result[u"list"_s].isArray() || list.size() != ids.size() ||
        !result[u"notFound"_s].toArray().isEmpty())
      return false;
    state = version;
    for (const auto &item : list) {
      const auto source = item.toObject();
      const auto key = text(source, "id"), uid = text(source, "uid");
      if (!ids.contains(key) || byUid.contains(uid) ||
          cards.contains(key) || groups.contains(key) ||
          !booleanSet(source[u"addressBookIds"_s]) ||
          !source[u"addressBookIds"_s][book].toBool() ||
          source[u"addressBookIds"_s].toObject().size() > 64 ||
          (source.contains("@type") && source[u"@type"_s] != "Card") ||
          (source.contains("version") && source[u"version"_s] != "1.0"))
        return false;
      if (!uid.isEmpty())
        byUid[uid] = key;
      if (source[u"kind"_s] == "group") {
        if (!safe(uid) || groups.size() >= 256 ||
            !safe(formatted(source[u"name"_s].toObject()), 256) ||
            (source.contains("members") &&
             !booleanSet(source[u"members"_s], false)))
          return false;
        groups[key] = source;
      } else {
        if (encode(source).size() > 96 * 1024)
          incomplete.insert(key);
        for (const auto &field : QStringList{
                 "emails", "phones", "addresses", "titles", "organizations",
                 "links", "notes", "nicknames", "anniversaries"}) {
          if (!source.contains(field))
            continue;
          const auto rows = source[field].toObject();
          if (!source[field].isObject())
            return false;
          if (rows.size() > 128)
            incomplete.insert(key);
          for (const auto &row : rows) {
            if (!row.isObject())
              return false;
            if ((field == "emails" && !safe(row[u"address"_s].toString(), 254)) ||
                (field == "phones" && !safe(row[u"number"_s].toString(), 128)))
              incomplete.insert(key);
          }
        }
        cards[key] = source;
      }
    }
    return true;
  }

  bool snapshot() {
    // Pin the ContactCard state before the first query, including for an
    // empty book. A changed page can never authorize a local deletion.
    if (!get({}))
      return false;
    QString queryState;
    int position = 0, total = -1;
    qsizetype budget = 0;
    do {
      const auto page = call("ContactCard/query",
                             {{"filter", Object{{"inAddressBook", book}}},
                              {"position", position},
                              {"limit", batch},
                              {"calculateTotal", true}});
      const auto current = text(page, "queryState");
      const auto ids = page[u"ids"_s].toArray();
      const auto count = page[u"total"_s].toInt(-1);
      if (!safe(current) || (!queryState.isEmpty() && current != queryState) ||
          !page[u"ids"_s].isArray() ||
          page[u"position"_s].toInt(-1) != position || count < 0 ||
          count > maxRecords || (total >= 0 && total != count) ||
          ids.size() > batch || position + ids.size() > count ||
          (ids.isEmpty() && position < count))
        return false;
      queryState = current;
      total = count;
      QSet<QString> seen;
      for (const auto &value : ids) {
        const auto key = value.toString();
        if (!id(key) || seen.contains(key) || cards.contains(key) ||
            groups.contains(key))
          return false;
        seen.insert(key);
      }
      if (!get(ids))
        return false;
      for (const auto &key : seen) {
        budget +=
            encode(cards.contains(key) ? cards.value(key) : groups.value(key))
                .size();
        if (budget > 12 * 1024 * 1024)
          return false;
      }
      position += ids.size();
    } while (position < total);
    return cards.size() + groups.size() == total;
  }

  Map pull() const {
    QVariantList records, labels;
    for (auto it = groups.begin(); it != groups.end(); ++it)
      labels.append(Map{{"id", it.key()},
                        {"label", formatted(it.value()[u"name"_s].toObject())},
                        {"writable", writableGroup(it.value())}});
    qsizetype total = 0;
    for (auto it = cards.begin(); it != cards.end(); ++it) {
      if (cancelled.load() || deadline.hasExpired())
        return failure("offline");
      const auto &source = it.value();
      const auto uid = text(source, "uid");
      const auto visibleBooks = memberships(source, selected);
      const auto member = groupIds(groups, uid);
      Map record{{"remote", it.key()},
                 {"books", visibleBooks},
                 {"etag", version(source, member)}};
      if (!safe(uid)) {
        record["skipped"] = true;
        const auto name = formatted(source[u"name"_s].toObject());
        if (safe(name, 256))
          record["name"] = name;
      } else {
        record["uid"] = uid;
        record["card"] = decodeCard(source);
        record["groups"] = member;
        if (incomplete.contains(it.key())) {
          record["incomplete"] = true;
        } else {
          auto raw = source;
          raw[u"addressBookIds"_s] = setOf(visibleBooks);
          record["raw"] = QString::fromLatin1(encode(raw).toBase64());
        }
      }
      total += encode(Object::fromVariantMap(record)).size() + 1;
      if (total > 15 * 1024 * 1024)
        return failure("incomplete");
      records.append(record);
    }
    return {{"ok", true},
            {"writable", writable(book)},
            {"label", books.value(book).value("label")},
            {"records", records},
            {"groups", labels},
            {"cursor", state}};
  }

  Map commit(const Object &create, const Object &update, const Array &destroy,
             const QString &remote) {
    if (create.size() + update.size() + destroy.size() > maxSet)
      return failure("unsupported");
    if (create.isEmpty() && update.isEmpty() && destroy.isEmpty())
      return {{"ok", true}, {"remote", remote}};
    Object args{{"ifInState", state}};
    if (!create.isEmpty())
      args[u"create"_s] = create;
    if (!update.isEmpty())
      args[u"update"_s] = update;
    if (!destroy.isEmpty())
      args[u"destroy"_s] = destroy;
    const auto result = call("ContactCard/set", args);
    if (result.isEmpty())
      return failure(error);
    if (result[u"oldState"_s] != state || !safe(text(result, "newState")))
      return failure("uncertain");
    const auto made = result[u"created"_s].toObject(),
               saved = result[u"updated"_s].toObject();
    const auto removed = result[u"destroyed"_s].toArray();
    if (!result[u"notCreated"_s].toObject().isEmpty() ||
        !result[u"notUpdated"_s].toObject().isEmpty() ||
        !result[u"notDestroyed"_s].toObject().isEmpty()) {
      if (!made.isEmpty() || !saved.isEmpty() || !removed.isEmpty())
        return failure("uncertain");
      for (const auto *key : {"notCreated", "notUpdated", "notDestroyed"})
        for (const auto &item : result[key].toObject()) {
          const auto type = item[u"type"_s].toString();
          if (type == "forbidden" || type == "accountReadOnly")
            return failure("forbidden");
          if (type == "invalidProperties")
            return failure("unsupported");
        }
      return failure("conflict");
    }
    if (made.keys() != create.keys() || saved.keys() != update.keys() ||
        removed != destroy)
      return failure("uncertain");
    const auto key =
        create.isEmpty() ? remote : made[u"new"_s][u"id"_s].toString();
    if (!id(key))
      return failure("uncertain");
    return {{"ok", true},
            {"remote", key},
            {"cursor", result[u"newState"_s].toString()}};
  }

  Map change(const Map &request) {
    if (!writable(book))
      return failure("forbidden");
    const auto action = request.value("action").toString();
    const auto remote = request.value("remote").toString();
    const auto etag = request.value("etag").toString();
    const bool remove = action == "delete", group = action == "createGroup";
    const bool create = group || (action == "put" && etag.isEmpty());
    const auto source = cards.value(remote);
    const auto uid = group    ? request.value("operation").toString()
                     : create ? remote.left(remote.size() - 4)
                              : text(source, "uid");
    if (create) {
      if (QUuid(uid).isNull() ||
          QUuid(uid).toString(QUuid::WithoutBraces) != uid ||
          (!group && remote != uid + ".vcf"))
        return failure("invalid");
      if (byUid.contains(uid)) {
        const auto existing = byUid.value(uid);
        if (group && groups.contains(existing) &&
            formatted(groups.value(existing)[u"name"_s].toObject()) ==
                request.value("label").toString())
          return {{"ok", true}, {"remote", existing}};
        return failure("conflict");
      }
    }
    if (group) {
      const auto label = request.value("label").toString().trimmed();
      if (!safe(label, 256))
        return failure("invalid");
      for (const auto &entry : std::as_const(groups))
        if (formatted(entry[u"name"_s].toObject())
                .compare(label, Qt::CaseInsensitive) == 0)
          return failure("conflict");
      const Object created{{"@type", "Card"},
                           {"version", "1.0"},
                           {"kind", "group"},
                           {"uid", uid},
                           {"name", Object{{"full", label}}},
                           {"addressBookIds", Object{{book, true}}}};
      return commit({{"new", created}}, {}, {}, {});
    }
    // This adapter fetches the original again for each write. The presence
    // of a matching version alone must not authorize a partial projection.
    if (!create && !source.isEmpty() &&
        (!safe(uid) || incomplete.contains(remote)))
      return failure("unsupported");
    const auto priorGroups = groupIds(groups, uid);
    if (!create && (source.isEmpty() || etag.isEmpty() ||
                    etag != version(source, priorGroups)))
      return failure("conflict");

    const auto card = request.value("card").toMap();
    auto original = source[u"addressBookIds"_s].toObject();
    Object update, created;
    Array destroy;
    if (remove) {
      original.remove(book);
      if (original.isEmpty())
        destroy.append(remote);
      else
        update[remote] = Object{{"addressBookIds", original}};
      return commit({}, update, destroy, remote);
    }
    QStringList chosen = memberships(source, selected);
    if (create)
      chosen << book;
    if ((card.contains("books") && !readList(card.value("books"), chosen)) ||
        !chosen.contains(book))
      return failure("invalid");
    for (const auto &key : chosen)
      if (!selected.contains(key))
        return failure("forbidden");
    for (const auto &key : std::as_const(selected)) {
      if (chosen.contains(key) == original.contains(key))
        continue;
      if (!writable(key))
        return failure("forbidden");
      if (chosen.contains(key))
        original[key] = true;
      else
        original.remove(key);
    }
    auto patch = patchCard(card, source);
    if (!patch)
      return failure("unsupported");
    if (original != source[u"addressBookIds"_s].toObject())
      (*patch)[u"addressBookIds"_s] = original;
    if (create) {
      (*patch)[u"@type"_s] = "Card";
      (*patch)[u"version"_s] = "1.0";
      (*patch)[u"uid"_s] = uid;
      created[u"new"_s] = *patch;
    } else if (!patch->isEmpty())
      update[remote] = *patch;

    auto wanted = priorGroups;
    if (card.contains("groups") && !readList(card.value("groups"), wanted))
      return failure("invalid");
    for (const auto &key : wanted)
      if (!groups.contains(key))
        return failure("conflict");
    for (auto it = groups.begin(); it != groups.end(); ++it) {
      if (wanted.contains(it.key()) == priorGroups.contains(it.key()))
        continue;
      if (!writableGroup(it.value()))
        return failure("forbidden");
      auto members = it.value()[u"members"_s].toObject();
      if (wanted.contains(it.key()))
        members[uid] = true;
      else
        members.remove(uid);
      update[it.key()] =
          Object{{"members", members.isEmpty() ? QJsonValue(QJsonValue::Null)
                                               : QJsonValue(members)}};
    }
    return commit(created, update, {}, remote);
  }
};
} // namespace

QVariantMap transfer(const QVariantMap &request, const QString &identity,
                     const std::atomic_bool &cancelled,
                     const Exchange &exchange) {
  if (!exchange || !id(identity))
    return failure("invalid");
  const auto action = request.value("action").toString();
  if (action != "discover" && action != "pull" && action != "put" &&
      action != "delete" && action != "createGroup")
    return failure("invalid");
  Session session(identity, cancelled, exchange);
  if (!session.authorize())
    return failure(session.error);
  if (action == "discover") {
    QVariantList books;
    for (const auto &item : std::as_const(session.books))
      books.append(item);
    return {{"ok", true}, {"books", books}};
  }
  QStringList selected;
  session.book = request.value("book").toString();
  if (!readList(request.value("selected"), selected) ||
      !selected.contains(session.book) || !session.books.contains(session.book))
    return failure("forbidden");
  session.selected = QSet<QString>(selected.begin(), selected.end());
  if (!session.snapshot())
    return failure(session.error);
  if (action == "pull")
    return session.pull();
  return session.change(request);
}
} // namespace JmapContacts

QVariantMap jmapContacts(const QVariantMap &request, const QString &identity,
                         const QByteArray &accessToken,
                         const std::atomic_bool &cancelled) {
  using namespace JmapContacts;
  if (accessToken.isEmpty() || accessToken.size() > 16384 ||
      std::any_of(accessToken.cbegin(), accessToken.cend(),
                  [](unsigned char c) { return c < 0x21 || c > 0x7e; }))
    return failure("unauthorized");
  QNetworkAccessManager manager;
  QDeadlineTimer deadline(35000);
  return transfer(
      request, identity, cancelled,
      [&](const QUrl &url, const QByteArray &payload) -> Reply {
        if (cancelled.load() || deadline.hasExpired() ||
            payload.size() > maxBody)
          return {};
        QNetworkRequest req(url);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
        req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
                         QNetworkRequest::Manual);
        req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
                         QNetworkRequest::Manual);
        req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
                         QNetworkRequest::Manual);
        req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                         QNetworkRequest::AlwaysNetwork);
        req.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
        auto tls = req.sslConfiguration();
        tls.setProtocol(QSsl::TlsV1_2OrLater);
        tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
        req.setSslConfiguration(tls);
        req.setRawHeader("Accept", "application/json");
        req.setRawHeader("Accept-Encoding", "identity");
        if (!payload.isEmpty())
          req.setRawHeader("Content-Type", "application/json");
        auto header = "Bearer " + accessToken;
        req.setRawHeader("Authorization", header);
        header.fill('\0');
        auto *reply =
            payload.isEmpty() ? manager.get(req) : manager.post(req, payload);
        reply->setReadBufferSize(64 * 1024);
        QEventLoop loop;
        QTimer timeout, poll;
        Reply result;
        bool aborted = false;
        auto stop = [&] {
          aborted = true;
          reply->abort();
          loop.quit();
        };
        auto receive = [&] {
          if (reply->bytesAvailable() > maxBody - result.body.size()) {
            stop();
            return;
          }
          result.body += reply->readAll();
        };
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, stop);
        QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
          if (cancelled.load())
            stop();
        });
        QObject::connect(reply, &QNetworkReply::readyRead, &loop, receive);
        QObject::connect(reply, &QNetworkReply::finished, &loop,
                         &QEventLoop::quit);
        timeout.start(int(qBound(1LL, deadline.remainingTime(), 10000LL)));
        poll.start(100);
        if (!reply->isFinished())
          loop.exec();
        if (!aborted)
          receive();
        const auto status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (!aborted &&
            (reply->error() == QNetworkReply::NoError || status >= 400))
          result.status = status;
        reply->deleteLater();
        return result;
      });
}
} // namespace HyprShelld::Accounts
