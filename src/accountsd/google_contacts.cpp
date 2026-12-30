#include "google_contacts.h"

#include "component/strict_json.h"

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
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>
#include <optional>

namespace HyprShelld::Accounts {
namespace GoogleContacts {
namespace {
using namespace Qt::StringLiterals;
using Map = QVariantMap;
using Object = QJsonObject;
using Array = QJsonArray;
constexpr int maxBody = 12 * 1024 * 1024;
constexpr int maxContacts = 5000;
constexpr int maxGroups = 1000;
const QString connectionPath = "people/me/connections";
const QString fields = "metadata,names,organizations,emailAddresses,"
                       "phoneNumbers,addresses,biographies,nicknames,birthdays,"
                       "events,urls,relations,clientData,memberships";
const QString sourceType = "READ_SOURCE_TYPE_CONTACT";
const QString marker = "org.hyprshelld.contacts.id";

Map failure(const QString &code) {
  return {
      {"ok", false},
      {"code", code},
      {"error",
       code == "unsupported"
           ? "Remove unsupported fields or save this contact on the device."
       : code == "conflict" ? "This Google contact or label changed. Check for "
                              "changes before continuing."
       : code == "forbidden"
           ? "Check Google Contacts permissions in Online Accounts."
       : code == "unauthorized"
           ? "Reconnect Google Contacts in Online Accounts."
       : code == "uncertain" ? "Google may have applied this change. Check for "
                               "changes before retrying."
       : code == "offline" ? "Google Contacts is unavailable. Try again later."
       : code == "too-large"
           ? "Google Contacts exceeded the supported size or entry count."
           : "Google did not return a complete, supported Contacts response."}};
}

bool safe(const QString &value, int limit = 4096) {
  static const QRegularExpression bad(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}])");
  return value.size() <= limit && !value.trimmed().isEmpty() &&
         value.isValidUtf16() && !bad.match(value).hasMatch();
}

bool resource(const QString &name, bool group = false) {
  static const QRegularExpression identifier(R"(\A[A-Za-z0-9_-]{1,256}\z)");
  const QString prefix = group ? "contactGroups/" : "people/";
  return name.startsWith(prefix) && name != "people/me" &&
         identifier.match(name.mid(prefix.size())).hasMatch();
}

bool uuid(const QString &uid) {
  const QUuid parsed(uid);
  return !parsed.isNull() && parsed.toString(QUuid::WithoutBraces) == uid;
}

QByteArray encode(const Object &obj) {
  return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

QString str(const Map &map, const QString &key) {
  return map.value(key).toString();
}

Object first(const Object &person, const QString &key) {
  const auto rows = person.value(key).toArray();
  return rows.empty() ? Object{} : rows.first().toObject();
}

Object sourceOf(const Object &person) {
  const auto sources = person["metadata"]["sources"].toArray();
  if (sources.size() != 1)
    return {};
  const auto source = sources.first().toObject();
  if (source["type"] != "CONTACT" || !safe(source["id"].toString(), 256) ||
      !safe(source["etag"].toString(), 1024))
    return {};
  return source;
}

const QMap<QString, QString> names{{"firstName", "givenName"},
                                   {"lastName", "familyName"},
                                   {"prefix", "honorificPrefix"},
                                   {"suffix", "honorificSuffix"},
                                   {"middleName", "middleName"}};
const QMap<QString, QString> employer{{"organization", "name"},
                                      {"jobTitle", "title"},
                                      {"department", "department"}};
struct Channel {
  QString key, field, value;
};
const QList<Channel> channels{{"emails", "emailAddresses", "value"},
                              {"phones", "phoneNumbers", "value"},
                              {"addresses", "addresses", "formattedValue"},
                              {"website", "urls", "value"},
                              {"relationship", "relations", "person"}};

QString dateText(const Object &parts) {
  const auto year = parts["year"].toInt();
  QDate date(year ? year : 2000, parts["month"].toInt(), parts["day"].toInt());
  return year ? date.toString(Qt::ISODate) : date.toString("--MM-dd");
}

Object dateParts(const QString &value) {
  const bool yearless = value.startsWith("--");
  const auto date =
      QDate::fromString(yearless ? "2000" + value.mid(1) : value, Qt::ISODate);
  if (!date.isValid())
    return {};
  Object parts{{"day", date.day()}, {"month", date.month()}};
  if (!yearless)
    parts["year"] = date.year();
  return parts;
}

Map decodeCard(const Object &source) {
  Map card;
  QVariantList details;
  auto detail = [&](const QString &type, const QString &value,
                    const QString &label = {}) {
    if (!value.trimmed().isEmpty())
      details.append(Map{{"type", type},
                         {"value", value.trimmed()},
                         {"label", label.trimmed()}});
  };
  auto fields = [&](const Object &row, const QMap<QString, QString> &mapping) {
    for (auto it = mapping.begin(); it != mapping.end(); ++it) {
      auto value = row[it.value()].toString().trimmed();
      if (it.key() == "firstName" || it.key() == "lastName" ||
          it.key() == "organization" || it.key() == "jobTitle")
        card[it.key()] = value;
      else
        detail(it.key(), value);
    }
  };
  const auto name = first(source, "names");
  fields(name, names);
  if (str(card, "firstName").isEmpty() && str(card, "lastName").isEmpty())
    card["firstName"] = name.value("unstructuredName").toString().trimmed();
  fields(first(source, "organizations"), employer);
  card["notes"] = first(source, "biographies").value("value").toString();
  detail("nickname", first(source, "nicknames").value("value").toString());
  detail("birthday",
         dateText(first(source, "birthdays").value("date").toObject()));
  for (const auto &event : source["events"].toArray())
    if (event[u"type"_s] == "anniversary")
      detail("anniversary", dateText(event[u"date"_s].toObject()));
  for (const auto &channel : channels) {
    QVariantList rows;
    const bool extra =
        channel.key == "website" || channel.key == "relationship";
    for (const auto &row : source[channel.field].toArray()) {
      const auto value = row[channel.value].toString().trimmed();
      const auto label = row[u"type"_s].toString().trimmed();
      if (extra)
        detail(channel.key, value, label);
      else if (!value.isEmpty())
        rows.append(Map{{"value", value}, {"label", label}});
    }
    if (!extra)
      card[channel.key] = rows;
  }
  card["details"] = details;
  return card;
}

QSet<QString> memberships(const Object &person) {
  QSet<QString> ids;
  for (const auto &row : person["memberships"].toArray()) {
    const auto id =
        row[u"contactGroupMembership"_s]["contactGroupResourceName"].toString();
    if (resource(id, true))
      ids.insert(id);
  }
  return ids;
}

Map record(const Object &person, const QSet<QString> &groups,
           bool forPull = false) {
  const auto name = person["resourceName"].toString();
  const auto source = sourceOf(person);
  if (!resource(name) || source.isEmpty() ||
      person["metadata"]["deleted"].toBool())
    return {};
  for (const auto &key : fields.split(',')) {
    if (key == "metadata" || !person.contains(key))
      continue;
    if (!person[key].isArray())
      return {};
    for (const auto &row : person[key].toArray()) {
      if (!row.isObject())
        return {};
      if (key == "memberships" &&
          !resource(row[u"contactGroupMembership"_s]["contactGroupResourceName"]
                        .toString(),
                    true))
        return {};
      const auto owner = row[u"metadata"_s]["source"].toObject();
      if (!owner.isEmpty() &&
          (owner["type"] != "CONTACT" || owner["id"] != source["id"]))
        return {};
    }
  }
  const auto raw = encode(person);
  auto member = (memberships(person) & groups).values();
  member.sort();
  const bool partial = raw.size() > 128 * 1024 || member.size() > 256;
  if (partial && !forPull)
    return {};
  Map result{{"remote", name},
             {"etag", source["etag"].toString()},
             {"card", decodeCard(person)},
             {"groups", member.mid(0, 256)}};
  // A projected row cannot supply the original for a patch or a delete.
  if (partial)
    result["incomplete"] = true;
  else
    result["raw"] = QString::fromLatin1(raw.toBase64());
  for (const auto &data : person["clientData"].toArray())
    if (data[u"key"_s] == marker && uuid(data[u"value"_s].toString()))
      result["uid"] = data[u"value"_s].toString();
  return result;
}

using Rows = QMap<QString, QVariantList>;
Rows details(const Map &card) {
  Rows result;
  for (const auto &row : card.value("details").toList())
    result[str(row.toMap(), "type")].append(row);
  return result;
}

// A Google update mask replaces whole collections. Send only changed
// collections and retain unrelated properties on existing nested entries.
std::optional<Object> patch(const Object &original, const Map &card) {
  const auto before = decodeCard(original);
  const auto old = details(before), current = details(card);
  Object output;
  if (!str(card, "photo").isEmpty() || card.value("company").toBool())
    return std::nullopt;
  for (auto it = current.begin(); it != current.end(); ++it) {
    const auto &type = it.key();
    if (type == "website" || type == "relationship")
      continue;
    if ((type != "prefix" && type != "middleName" && type != "suffix" &&
         type != "department" && type != "nickname" && type != "birthday" &&
         type != "anniversary") ||
        (it.value().size() > 1 && type != "anniversary"))
      return std::nullopt;
    for (const auto &row : it.value())
      if (!str(row.toMap(), "label").isEmpty())
        return std::nullopt;
  }
  auto value = [&](const QString &key) {
    return current.contains(key)
               ? str(current.value(key).first().toMap(), "value")
               : str(card, key);
  };
  auto update = [&](const QString &field, const QMap<QString, QString> &keys) {
    bool changed = false;
    auto rows = original[field].toArray();
    auto row = first(original, field);
    row.remove("metadata");
    for (auto it = keys.begin(); it != keys.end(); ++it) {
      if (str(card, it.key()) == str(before, it.key()) &&
          old.value(it.key()) == current.value(it.key()))
        continue;
      changed = true;
      const auto text = value(it.key());
      if (text.isEmpty())
        row.remove(it.value());
      else
        row[it.value()] = text;
    }
    if (!changed)
      return;
    if (field == "names") {
      // Editing a suffix must not erase a name that was free-form on Google.
      if (row.contains("unstructuredName") && !str(card, "firstName").isEmpty())
        row["givenName"] = str(card, "firstName");
      for (const auto &key :
           {"displayName", "displayNameLastFirst", "unstructuredName"})
        row.remove(key);
    } else if (field == "biographies") {
      row.remove("contentType");
      if (!str(card, "notes").isEmpty())
        row[u"contentType"_s] = "TEXT_PLAIN";
    }
    if (!rows.isEmpty())
      rows.removeFirst();
    if (!row.isEmpty() &&
        (field != "nicknames" || !value("nickname").isEmpty()))
      rows.prepend(row);
    output[field] = rows;
  };
  update("names", names);
  update("organizations", employer);
  update("biographies", {{"notes", "value"}});
  update("nicknames", {{"nickname", "value"}});
  for (const auto &channel : channels) {
    const bool extra =
        channel.key == "website" || channel.key == "relationship";
    const auto rows =
        extra ? current.value(channel.key) : card.value(channel.key).toList();
    const auto previous =
        extra ? old.value(channel.key) : before.value(channel.key).toList();
    if (rows == previous)
      continue;
    auto available = original[channel.field].toArray();
    Array updated;
    for (const auto &item : rows) {
      const auto row = item.toMap();
      const auto text = str(row, "value");
      Object target;
      for (int i = 0; i < available.size(); ++i) {
        if (available.at(i)[channel.value].toString().trimmed() == text) {
          target = available.takeAt(i).toObject();
          break;
        }
      }
      for (const auto &key : {"metadata", "formattedType", "canonicalForm"})
        target.remove(key);
      target[channel.value] = text;
      if (str(row, "label").isEmpty())
        target.remove("type");
      else
        target["type"] = str(row, "label");
      updated.append(target);
    }
    for (const auto &opaque : std::as_const(available))
      if (opaque[channel.value].toString().trimmed().isEmpty())
        updated.append(opaque);
    output[channel.field] = updated;
  }
  for (const auto &type : QStringList{"birthday", "anniversary"}) {
    if (old.value(type) == current.value(type))
      continue;
    const bool birthday = type == "birthday";
    Array rows;
    if (!birthday)
      for (const auto &event : original["events"].toArray())
        if (event[u"type"_s] != "anniversary" ||
            dateText(event[u"date"_s].toObject()).isEmpty())
          rows.append(event);
    for (const auto &entry : current.value(type)) {
      const auto date = dateParts(str(entry.toMap(), "value"));
      if (date.isEmpty())
        return std::nullopt;
      Object row{{"date", date}};
      if (!birthday)
        row[u"type"_s] = "anniversary";
      rows.append(row);
    }
    output[birthday ? "birthdays" : "events"] = rows;
  }
  return output;
}

QString token(const QString &input) {
  return QString::fromLatin1(QUrl::toPercentEncoding(input));
}

struct Session {
  const std::atomic_bool &cancelled;
  const Exchange &exchange;
  bool writable;
  QDeadlineTimer deadline{35000};
  QSet<QString> userGroups;
  QVariantList labels;
  QString error;

  Session(const std::atomic_bool &stop, const Exchange &send, bool write)
      : cancelled(stop), exchange(send), writable(write) {}

  Object call(const QString &path, QUrlQuery query = {},
              const QByteArray &method = "GET", const Object &body = {}) {
    if (cancelled.load() || deadline.hasExpired()) {
      error = "offline";
      return {};
    }
    QUrl url("https://people.googleapis.com/v1/" + path);
    url.setQuery(query);
    const bool write = method != "GET";
    const auto result =
        exchange(method, url, body.isEmpty() ? QByteArray{} : encode(body));
    error = write ? "uncertain" : "incomplete";
    auto parsed = Components::parseStrictJsonObject(result.body, {maxBody, 28});
    const auto obj = parsed ? *parsed.value : Object{};
    if (result.status == 200 && parsed && !obj.contains("error")) {
      error.clear();
      return obj;
    }
    const auto issue = obj["error"].toObject();
    if (result.status == 401)
      error = "unauthorized";
    else if (result.status == 403)
      error = "forbidden";
    else if (result.status == 409 || result.status == 412 ||
             result.status == 404)
      error = "conflict";
    else if (result.status == 429 ||
             (!write && (result.status >= 500 || !result.status)))
      error = "offline";
    else if (result.status == 400 || result.status == 410) {
      error = issue["status"] == "FAILED_PRECONDITION" ? "conflict" : "invalid";
      for (const auto &detail : issue["details"].toArray())
        if (!write && detail[u"reason"_s] == "EXPIRED_SYNC_TOKEN")
          error = "expired";
      for (const auto &detail : issue["errors"].toArray())
        if (detail[u"reason"_s] == "failedPrecondition")
          error = "conflict";
    }
    return {};
  }

  bool groups() {
    QSet<QString> pages, ids;
    QUrlQuery query{{"pageSize", "200"}, {"groupFields", "groupType,name"}};
    for (;;) {
      const auto page = call("contactGroups", query);
      if (!error.isEmpty())
        return false;
      error = "incomplete";
      if (page.contains("contactGroups") && !page["contactGroups"].isArray())
        return false;
      for (const auto &entry : page["contactGroups"].toArray()) {
        const auto id = entry[u"resourceName"_s].toString();
        if (!resource(id, true) || ids.contains(id) || ids.size() >= maxGroups)
          return false;
        ids.insert(id);
        if (entry[u"groupType"_s] == "SYSTEM_CONTACT_GROUP")
          continue;
        const auto name = entry[u"name"_s].toString();
        if (entry[u"groupType"_s] != "USER_CONTACT_GROUP" || !safe(name, 256))
          return false;
        userGroups.insert(id);
        labels.append(Map{{"id", id}, {"label", name}, {"writable", writable}});
      }
      if (!page.contains("nextPageToken")) {
        if (page.contains("totalItems") &&
            page["totalItems"].toInt(-1) != ids.size())
          return false;
        error.clear();
        return true;
      }
      const auto next = page["nextPageToken"].toString();
      if (!safe(next) || pages.contains(next) || pages.size() >= 40)
        return false;
      pages.insert(next);
      query.removeAllQueryItems("pageToken");
      query.addQueryItem("pageToken", token(next));
    }
  }

  Map pull(const QString &cursor) {
    if (!cursor.isEmpty() && !safe(cursor))
      return failure("invalid");
    QUrlQuery query{{"pageSize", "200"},
                    {"personFields", fields},
                    {"sources", sourceType},
                    {"requestSyncToken", "true"}};
    if (!cursor.isEmpty())
      query.addQueryItem("syncToken", token(cursor));
    QSet<QString> pages, ids, removed;
    QVariantList records;
    qsizetype total = 0;
    int expected = -1;
    for (;;) {
      const auto page = call(connectionPath, query);
      if (error == "expired" && !cursor.isEmpty())
        return pull({});
      if (!error.isEmpty())
        return failure(error);
      if (page.contains("connections") && !page["connections"].isArray())
        return failure("incomplete");
      if (page.contains("totalItems")) {
        const int count = page["totalItems"].toInt(-1);
        if (count < 0 || (expected != -1 && count != expected))
          return failure("incomplete");
        expected = count;
      }
      for (const auto &item : page["connections"].toArray()) {
        const auto person = item.toObject();
        const auto name = person["resourceName"].toString();
        const auto metadata = person["metadata"].toObject();
        if (!resource(name) || ids.contains(name) ||
            (metadata.contains("deleted") &&
             !metadata[u"deleted"_s].isBool()) ||
            (metadata.contains("previousResourceNames") &&
             !metadata[u"previousResourceNames"_s].isArray()))
          return failure("incomplete");
        if (ids.size() >= maxContacts)
          return failure("too-large");
        ids.insert(name);
        QStringList previous;
        for (const auto &old : metadata[u"previousResourceNames"_s].toArray()) {
          if (cursor.isEmpty() || !resource(old.toString()) ||
              removed.size() >= maxContacts || previous.size() >= maxContacts)
            return failure("incomplete");
          removed.insert(old.toString());
          previous.append(old.toString());
        }
        if (metadata[u"deleted"_s].toBool()) {
          if (cursor.isEmpty())
            return failure("incomplete");
          removed.insert(name);
          continue;
        }
        auto row = record(person, userGroups, true);
        if (row.isEmpty())
          return failure("incomplete");
        // A partial replacement cannot prove that its earlier copy was deleted.
        if (!previous.isEmpty())
          row["previous"] = previous;
        const auto size = encode(Object::fromVariantMap(row)).size();
        total += (row.contains("raw") ? size
                                      : qMax(size, encode(person).size())) + 1;
        if (total > 15 * 1024 * 1024)
          return failure("too-large");
        records.append(row);
      }
      if (!page.contains("nextPageToken")) {
        const auto next = page["nextSyncToken"].toString();
        if (!safe(next) || (expected >= 0 && ids.size() != expected))
          return failure("incomplete");
        Map result{{"ok", true},          {"records", records},
                   {"groups", labels},    {"writable", writable},
                   {"label", "Contacts"}, {"cursor", next}};
        if (!cursor.isEmpty()) {
          for (const auto &entry : std::as_const(records))
            removed.remove(str(entry.toMap(), "remote"));
          result["delta"] = true;
          result["removed"] = removed.values();
        }
        return result;
      }
      const auto next = page["nextPageToken"].toString();
      if (!safe(next) || pages.contains(next) || pages.size() >= 60 ||
          page.contains("nextSyncToken"))
        return failure("incomplete");
      pages.insert(next);
      query.removeAllQueryItems("pageToken");
      query.addQueryItem("pageToken", token(next));
    }
  }

  Map change(const Map &request) {
    if (!writable)
      return failure("forbidden");
    const auto action = str(request, "action");
    if (action == "createGroup") {
      const auto label = str(request, "label").trimmed();
      if (!safe(label, 256) || !uuid(str(request, "operation")))
        return failure("invalid");
      auto reply = call("contactGroups", {}, "POST",
                        {{"contactGroup", Object{{"name", label}}}});
      if (!error.isEmpty())
        return failure(error);
      const auto id = reply["resourceName"].toString();
      if (!resource(id, true) || reply["groupType"] != "USER_CONTACT_GROUP")
        return failure("uncertain");
      return {{"ok", true}, {"remote", id}};
    }
    const auto name = str(request, "remote"), etag = str(request, "etag");
    const bool create = etag.isEmpty();
    if (create && (action != "put" || !name.endsWith(".vcf") ||
                   !uuid(name.chopped(4)) || !str(request, "raw").isEmpty()))
      return failure("invalid");
    Object original;
    if (!create) {
      const auto raw = request.value("raw").toByteArray();
      if (!resource(name) || raw.size() > 180000 || !safe(etag, 1024))
        return failure("invalid");
      auto parsed = Components::parseStrictJsonObject(
          QByteArray::fromBase64(raw, QByteArray::AbortOnBase64DecodingErrors),
          {128 * 1024, 28});
      if (!parsed || parsed.value->value("resourceName") != name ||
          sourceOf(*parsed.value).value("etag") != etag)
        return failure("conflict");
      original = *parsed.value;
    }
    if (action == "delete") {
      // deleteContact has no update mask or source-ETag precondition. Re-read
      // the exact saved-contact source immediately before issuing the delete.
      const auto now =
          call(name, {{"personFields", "metadata"}, {"sources", sourceType}});
      if (!error.isEmpty())
        return failure(error);
      const auto current = sourceOf(now);
      if (now["resourceName"] != name || current["etag"] != etag ||
          current["id"] != sourceOf(original).value("id"))
        return failure("conflict");
      call(name + ":deleteContact", {}, "DELETE");
      return error.isEmpty() ? Map{{"ok", true}, {"remote", name}}
                             : failure(error);
    }
    const auto card = request.value("card").toMap();
    if (card.isEmpty())
      return failure("invalid");
    auto changes = patch(original, card);
    if (!changes)
      return failure("unsupported");
    auto body = *changes;
    const auto old = memberships(original);
    QSet<QString> chosen;
    const auto list = card.value("groups").toList();
    if (card.contains("groups") &&
        !card.value("groups").canConvert<QVariantList>())
      return failure("invalid");
    for (const auto &group : list) {
      const auto id = group.toString();
      if (!resource(id, true) || chosen.contains(id) || chosen.size() >= 256)
        return failure("invalid");
      chosen.insert(id);
    }
    if ((!create && !old.isEmpty()) || !chosen.isEmpty()) {
      if (!groups())
        return failure(error);
      if (!card.contains("groups"))
        chosen = old & userGroups;
      if (!(chosen - userGroups).isEmpty())
        return failure("forbidden");
      if ((old & userGroups) != chosen) {
        auto keep = (old - userGroups) | chosen;
        if (create || keep.isEmpty())
          keep.insert("contactGroups/myContacts");
        Array members;
        for (const auto &id : std::as_const(keep))
          members.append(Object{{"contactGroupMembership",
                                 Object{{"contactGroupResourceName", id}}}});
        body["memberships"] = members;
      }
    }
    QUrlQuery query{{"personFields", fields}, {"sources", sourceType}};
    if (create) {
      if (body.isEmpty())
        return failure("invalid");
      body["clientData"] =
          Array{Object{{"key", marker}, {"value", name.chopped(4)}}};
    } else {
      if (body.isEmpty())
        return {{"ok", true},
                {"remote", name},
                {"etag", etag},
                {"record", record(original, userGroups)}};
      query.addQueryItem("updatePersonFields", body.keys().join(','));
      const auto source = sourceOf(original);
      body["metadata"] = Object{{"sources", Array{Object{{"type", "CONTACT"},
                                                         {"id", source["id"]},
                                                         {"etag", etag}}}}};
      body["resourceName"] = name;
    }
    const auto saved =
        call(create ? "people:createContact" : name + ":updateContact", query,
             create ? "POST" : "PATCH", body);
    if (!error.isEmpty())
      return failure(error);
    if (!create &&
        sourceOf(saved).value("id") != sourceOf(original).value("id"))
      return failure("uncertain");
    const auto row = record(saved, userGroups);
    if (row.isEmpty() || (create && str(row, "uid") != name.chopped(4)))
      return failure("uncertain");
    return {{"ok", true},
            {"remote", row.value("remote")},
            {"record", row},
            {"etag", row.value("etag")},
            {"raw", row.value("raw")}};
  }
};
} // namespace

QVariantMap transfer(const QVariantMap &request, const QString &identity,
                     const std::atomic_bool &cancelled,
                     const Exchange &exchange) {
  if (!exchange || !safe(identity, 512))
    return failure("invalid");
  if (cancelled.load())
    return failure("offline");
  const bool write = request.value("writable").typeId() == QMetaType::Bool &&
                     request.value("writable").toBool();
  Session session(cancelled, exchange, write);
  const auto action = str(request, "action");
  if (action == "discover") {
    const auto page =
        session.call(connectionPath, {{"personFields", "metadata"},
                                      {"pageSize", "1"},
                                      {"sources", sourceType}});
    if (!session.error.isEmpty())
      return failure(session.error);
    if (page.contains("connections") && !page["connections"].isArray())
      return failure("incomplete");
    return {{"ok", true},
            {"books", QVariantList{Map{{"id", "contacts"},
                                       {"label", "Contacts"},
                                       {"writable", write}}}}};
  }
  if (str(request, "book") != "contacts")
    return failure("invalid");
  if (action == "pull") {
    if (!session.groups())
      return failure(session.error);
    return session.pull(str(request, "cursor"));
  }
  if (action == "put" || action == "delete" || action == "createGroup")
    return session.change(request);
  return failure("invalid");
}
} // namespace GoogleContacts

QVariantMap googleContacts(const QVariantMap &request, const QString &identity,
                           const QByteArray &accessToken,
                           const std::atomic_bool &cancelled) {
  using namespace GoogleContacts;
  if (accessToken.isEmpty() || accessToken.size() > 16384 ||
      std::any_of(accessToken.cbegin(), accessToken.cend(),
                  [](unsigned char c) { return c < 0x21 || c > 0x7e; }))
    return failure("unauthorized");
  QNetworkAccessManager manager;
  QDeadlineTimer deadline(35000);
  return transfer(
      request, identity, cancelled,
      [&](const QByteArray &method, const QUrl &url,
          const QByteArray &payload) -> Reply {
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
        auto *reply = manager.sendCustomRequest(req, method, payload);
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
