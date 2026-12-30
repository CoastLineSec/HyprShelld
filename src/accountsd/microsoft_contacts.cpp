#include "microsoft_contacts.h"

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
namespace MicrosoftContacts {
namespace {
using namespace Qt::StringLiterals;
using Map = QVariantMap;
using Object = QJsonObject;
using Array = QJsonArray;
constexpr int maxBody = 12 * 1024 * 1024;
constexpr int maxContacts = 5000;
const QString root = "https://graph.microsoft.com/v1.0/me/";
const QString defaultBook = "default";
const QString emptyMarker = "default-empty";
const QString fields =
    "id,parentFolderId,changeKey,displayName,givenName,surname,companyName,"
    "jobTitle,"
    "personalNotes,title,middleName,generation,nickName,department,"
    "businessHomePage,"
    "yomiGivenName,yomiSurname,yomiCompanyName,birthday,emailAddresses,"
    "homePhones,"
    "businessPhones,mobilePhone,homeAddress,businessAddress,otherAddress";

Map failure(const QString &code) {
  return {
      {"ok", false},
      {"code", code},
      {"error",
       code == "forbidden"
           ? "Check Microsoft Contacts access in Online Accounts."
       : code == "unauthorized"
           ? "Reconnect Microsoft Contacts in Online Accounts."
       : code == "unsupported"
           ? "Review the fields and labels supported by Microsoft, or keep "
             "this contact on the device."
       : code == "uncertain" ? "Microsoft may have received this change. Check "
                               "for changes before retrying."
       : code == "conflict"  ? "The contact or folder changed. Check for "
                               "changes to review the current copy."
       : code == "too-large"
           ? "This Microsoft folder exceeds the supported size."
       : code == "offline"
           ? "Microsoft Contacts is unavailable. Try again later."
           : "Microsoft did not return a complete, supported contact folder."}};
}

bool safe(const QString &value, int limit = 4096) {
  static const QRegularExpression bad(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}])");
  return value.size() <= limit && !value.trimmed().isEmpty() &&
         value.isValidUtf16() && !bad.match(value).hasMatch();
}

bool opaque(const QString &id) {
  static const QRegularExpression pattern(
      R"(\A[A-Za-z0-9_-][A-Za-z0-9_+=-]{0,1023}\z)");
  return id != defaultBook && pattern.match(id).hasMatch();
}

bool tag(const QString &value) {
  static const QRegularExpression pattern(R"(\A(?:W/)?"[!#-~]{1,1024}"\z)");
  return pattern.match(value).hasMatch();
}

QByteArray encode(const Object &obj) {
  return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}
QString str(const Map &map, const QString &key) {
  return map.value(key).toString();
}
QString collection(const QString &id) {
  return id == defaultBook ? root + "contacts"
                           : root + "contactFolders/" + id + "/contacts";
}

// Preserve opaque tokens unchanged. Fixed Graph path segments can be returned
// in lower case, but folder IDs are case sensitive.
QUrl continuation(const QString &link, const QString &path,
                  bool delta = false) {
  if (!safe(link))
    return {};
  const QUrl url(link, QUrl::StrictMode);
  if (!url.isValid() || url.scheme() != "https" ||
      url.authority() != "graph.microsoft.com" || url.hasFragment() ||
      !url.hasQuery())
    return {};
  auto parts = url.path(QUrl::FullyDecoded).split('/');
  auto expected = QUrl(path).path().split('/');
  if (parts.size() != expected.size())
    return {};
  for (int i = 0; i < parts.size(); ++i) {
    const bool id = i > 0 && expected[i - 1] == "contactFolders";
    if (parts[i].compare(expected[i],
                         id ? Qt::CaseSensitive : Qt::CaseInsensitive) != 0)
      return {};
  }
  if (url.path(QUrl::FullyEncoded).contains("%2F", Qt::CaseInsensitive))
    return {};
  QSet<QString> names;
  bool pagination = false;
  const auto query = QUrlQuery(url).queryItems(QUrl::FullyDecoded);
  for (const auto &[key, value] : query) {
    const auto lower = key.toLower();
    if (names.contains(lower) || !safe(value))
      return {};
    names.insert(lower);
    if (lower == "$deltatoken") {
      if (!delta)
        return {};
      pagination = true;
    } else if (lower == "$skiptoken" || lower == "$skip") {
      if (delta)
        return {};
      pagination = true;
    } else if (lower != "$select" && lower != "$top")
      return {};
  }
  return pagination ? url : QUrl{};
}

const QMap<QString, QString> primary{{"firstName", "givenName"},
                                     {"lastName", "surname"},
                                     {"organization", "companyName"},
                                     {"jobTitle", "jobTitle"},
                                     {"notes", "personalNotes"}};
const QMap<QString, QString> extras{{"nickname", "nickName"},
                                    {"prefix", "title"},
                                    {"middleName", "middleName"},
                                    {"suffix", "generation"},
                                    {"department", "department"},
                                    {"website", "businessHomePage"},
                                    {"phoneticFirstName", "yomiGivenName"},
                                    {"phoneticLastName", "yomiSurname"},
                                    {"phoneticOrganization", "yomiCompanyName"},
                                    {"birthday", "birthday"}};
const QMap<QString, QString> phones{{"Home", "homePhones"},
                                    {"Work", "businessPhones"},
                                    {"Mobile", "mobilePhone"}};
const QMap<QString, QString> addresses{{"Home", "homeAddress"},
                                       {"Work", "businessAddress"},
                                       {"Other", "otherAddress"}};

QString formatted(const Object &address) {
  QStringList parts;
  for (const auto &key :
       {"street", "city", "state", "postalCode", "countryOrRegion"}) {
    const auto value = address[key].toString().trimmed();
    if (!value.isEmpty())
      parts.append(value);
  }
  return parts.join('\n');
}

Map decode(const Object &source) {
  Map card;
  for (auto it = primary.begin(); it != primary.end(); ++it) {
    const auto value = source[it.value()].toString();
    card[it.key()] = it.key() == "notes" ? value : value.trimmed();
  }
  if (str(card, "firstName").isEmpty() && str(card, "lastName").isEmpty() &&
      str(card, "organization").isEmpty())
    card["firstName"] = source["displayName"].toString().trimmed();
  QVariantList details, emailRows, phoneRows, addressRows;
  auto append = [](QVariantList &rows, const QString &value,
                   const QString &label) {
    if (!value.trimmed().isEmpty())
      rows.append(Map{{"value", value.trimmed()}, {"label", label.trimmed()}});
  };
  for (auto it = extras.begin(); it != extras.end(); ++it) {
    auto value = source[it.value()].toString().trimmed();
    if (it.key() == "birthday")
      value =
          QDate::fromString(value.left(10), Qt::ISODate).toString(Qt::ISODate);
    if (!value.isEmpty())
      details.append(Map{{"type", it.key()}, {"value", value}, {"label", ""}});
  }
  for (const auto &row : source["emailAddresses"].toArray())
    append(emailRows, row[u"address"_s].toString(), row[u"name"_s].toString());
  for (auto it = phones.begin(); it != phones.end(); ++it) {
    if (it.key() == "Mobile")
      append(phoneRows, source[it.value()].toString(), it.key());
    else
      for (const auto &value : source[it.value()].toArray())
        append(phoneRows, value.toString(), it.key());
  }
  for (auto it = addresses.begin(); it != addresses.end(); ++it)
    append(addressRows, formatted(source[it.value()].toObject()), it.key());
  card["details"] = details;
  card["emails"] = emailRows;
  card["phones"] = phoneRows;
  card["addresses"] = addressRows;
  return card;
}

Map record(const Object &item, const QString &book, bool forPull = false) {
  const auto id = item["id"].toString();
  const auto parent = item["parentFolderId"].toString();
  const auto etag = item["@odata.etag"].toString();
  const auto key = item["changeKey"].toString();
  if (!opaque(id) || !opaque(parent) ||
      (book != defaultBook && parent != book) || !tag(etag) ||
      !safe(key, 1024) || item.contains("@removed"))
    return {};
  for (const auto &field : {"emailAddresses", "homePhones", "businessPhones"}) {
    const auto value = item[field];
    if (!value.isUndefined() && !value.isNull() && !value.isArray())
      return {};
    for (const auto &entry : value.toArray())
      if (QLatin1String(field) == "emailAddresses"
              ? !entry[u"address"_s].isString()
              : !entry.isString())
        return {};
  }
  const auto raw = encode(item);
  if (raw.size() > 128 * 1024 && !forPull)
    return {};
  Map result{{"remote", id}, {"etag", etag}, {"card", decode(item)}};
  if (raw.size() > 128 * 1024)
    result["incomplete"] = true;
  else
    result["raw"] = QString::fromLatin1(raw.toBase64());
  return result;
}

Map details(const Map &card) {
  Map result;
  for (const auto &entry : card.value("details").toList()) {
    const auto row = entry.toMap();
    result[str(row, "type")] = str(row, "value");
  }
  return result;
}

QMap<QString, QStringList> labelled(const Map &card, const QString &field) {
  QMap<QString, QStringList> result;
  for (const auto &entry : card.value(field).toList()) {
    const auto row = entry.toMap();
    auto label = str(row, "label").toLower();
    if (label.isEmpty())
      label = field == "phones" ? "mobile" : "other";
    label[0] = label[0].toUpper();
    result[label].append(str(row, "value"));
  }
  return result;
}

std::optional<Object> patch(const Object &original, const Map &card) {
  if (card.value("company").toBool() || !str(card, "photo").isEmpty() ||
      card.contains("groups") || card.contains("books"))
    return std::nullopt;
  const auto before = decode(original);
  Object body;
  auto set = [&](const QString &key, const QString &value) {
    body[key] =
        value.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(value);
  };
  for (auto it = primary.begin(); it != primary.end(); ++it)
    if (str(card, it.key()) != str(before, it.key()))
      set(it.value(), str(card, it.key()));
  const auto current = details(card), previous = details(before);
  for (const auto &entry : card.value("details").toList()) {
    const auto row = entry.toMap();
    if (!extras.contains(str(row, "type")) || !str(row, "label").isEmpty())
      return std::nullopt;
  }
  if (current.size() != card.value("details").toList().size())
    return std::nullopt;
  for (auto it = extras.begin(); it != extras.end(); ++it) {
    auto value = str(current, it.key());
    if (value == str(previous, it.key()))
      continue;
    if (it.key() == "birthday" && !value.isEmpty()) {
      if (value.size() != 10 ||
          !QDate::fromString(value, Qt::ISODate).isValid())
        return std::nullopt;
      value += "T00:00:00Z";
    }
    set(it.value(), value);
  }
  const auto emails = card.value("emails").toList();
  if (emails != before.value("emails").toList()) {
    if (emails.size() > 3)
      return std::nullopt;
    Array rows;
    for (const auto &entry : emails) {
      const auto row = entry.toMap();
      rows.append(
          Object{{"address", str(row, "value")}, {"name", str(row, "label")}});
    }
    body["emailAddresses"] = rows;
  }
  for (const auto &field : QStringList{"phones", "addresses"}) {
    const bool phone = field == "phones";
    const auto &columns = phone ? phones : addresses;
    const auto values = labelled(card, field), old = labelled(before, field);
    for (const auto &label : values.keys())
      if (!columns.contains(label))
        return std::nullopt;
    for (auto it = columns.begin(); it != columns.end(); ++it) {
      const auto rows = values.value(it.key());
      if (rows == old.value(it.key()))
        continue;
      if (phone && it.key() != "Mobile") {
        if (rows.size() > 2)
          return std::nullopt;
        body[it.value()] = Array::fromStringList(rows);
      } else {
        if (rows.size() > 1)
          return std::nullopt;
        if (phone || rows.isEmpty())
          set(it.value(), rows.value(0));
        else
          body[it.value()] = Object{{"street", rows.first()}};
      }
    }
  }
  // Graph can regenerate displayName when unrelated properties are updated.
  if (!body.isEmpty() && !original["displayName"].toString().isEmpty() &&
      !body.contains("givenName") && !body.contains("surname") &&
      !body.contains("middleName"))
    body["displayName"] = original["displayName"];
  return body;
}

struct Session {
  const std::atomic_bool &cancelled;
  const Exchange &exchange;
  bool writable;
  QDeadlineTimer deadline{35000};
  QString error;
  Session(const std::atomic_bool &stop, const Exchange &send, bool write)
      : cancelled(stop), exchange(send), writable(write) {}

  Object call(const QUrl &url, const QByteArray &method = "GET",
              const Object &body = {}, const QByteArray &condition = {}) {
    if (cancelled.load() || deadline.hasExpired()) {
      error = "offline";
      return {};
    }
    const bool write = method != "GET";
    const auto reply = exchange(
        method, url, body.empty() ? QByteArray{} : encode(body), condition);
    error = write ? "uncertain" : "incomplete";
    if (method == "DELETE" && reply.status == 204) {
      error.clear();
      return {};
    }
    const auto parsed =
        Components::parseStrictJsonObject(reply.body, {maxBody, 28});
    const auto obj = parsed ? *parsed.value : Object{};
    if (reply.status == (method == "POST" ? 201 : 200) && parsed &&
        !obj.contains("error")) {
      error.clear();
      return obj;
    }
    const auto code = obj["error"]["code"].toString();
    if (reply.status == 401)
      error = "unauthorized";
    else if (reply.status == 403)
      error = "forbidden";
    else if (!write &&
             (reply.status == 410 ||
              (reply.status == 400 &&
               (code == "syncStateNotFound" || code == "InvalidDeltaToken" ||
                code == "ErrorInvalidSyncStateData"))))
      error = "expired";
    else if (reply.status == 404 || reply.status == 409 || reply.status == 412)
      error = "conflict";
    else if (reply.status == 429 ||
             (!write && (reply.status >= 500 || !reply.status)))
      error = "offline";
    else if (reply.status == 400)
      error = "invalid";
    return {};
  }

  Map discover() {
    QVariantList books{Map{
        {"id", defaultBook}, {"label", "Contacts"}, {"writable", writable}}};
    struct Parent {
      QString id;
      QString label;
      int depth;
    };
    QList<Parent> pending{{{}, {}, 0}};
    QSet<QString> ids;
    QSet<QUrl> seen;
    while (!pending.isEmpty()) {
      const auto parent = pending.takeFirst();
      const auto path =
          root + "contactFolders" +
          (parent.id.isEmpty() ? QString{} : "/" + parent.id + "/childFolders");
      QUrl url(path + "?$select=id,displayName,parentFolderId");
      for (;;) {
        if (url.isEmpty() || seen.contains(url) || seen.size() >= 128)
          return failure("incomplete");
        seen.insert(url);
        const auto page = call(url);
        if (!error.isEmpty())
          return failure(error);
        if (!page["value"].isArray())
          return failure("incomplete");
        for (const auto &entry : page["value"].toArray()) {
          const auto folder = entry.toObject();
          const auto id = folder["id"].toString();
          const auto name = folder["displayName"].toString().trimmed();
          const auto label =
              parent.label.isEmpty() ? name : parent.label + " / " + name;
          if (!opaque(id) || ids.contains(id) || !safe(label, 256) ||
              name.isEmpty() ||
              (!parent.id.isEmpty() && folder.contains("parentFolderId") &&
               folder["parentFolderId"] != parent.id))
            return failure("incomplete");
          if (books.size() >= 64 || parent.depth >= 12)
            return failure("too-large");
          ids.insert(id);
          books.append(
              Map{{"id", id}, {"label", label}, {"writable", writable}});
          pending.append({id, label, parent.depth + 1});
        }
        if (!page.contains("@odata.nextLink"))
          break;
        url = continuation(page["@odata.nextLink"].toString(), path);
      }
    }
    return {{"ok", true}, {"books", books}};
  }

  Map pull(const QString &book, QString cursor) {
    QString folder = book;
    if (book == defaultBook) {
      // Graph documents contact delta only for folders with a concrete ID.
      // Resolve the default folder without inferring it from a localized name.
      const auto peek =
          call(QUrl(collection(book) + "?$select=parentFolderId&$top=1"));
      if (!error.isEmpty())
        return failure(error);
      if (!peek["value"].isArray())
        return failure("incomplete");
      const auto entries = peek["value"].toArray();
      if (entries.isEmpty()) {
        if (peek.contains("@odata.nextLink"))
          return failure("incomplete");
        const auto check = call(QUrl(collection(book)));
        if (!error.isEmpty())
          return failure(error);
        if (!check["value"].isArray() || !check["value"].toArray().isEmpty() ||
            check.contains("@odata.nextLink"))
          return failure("incomplete");
        return {{"ok", true},
                {"writable", writable},
                {"records", QVariantList{}},
                {"cursor", emptyMarker}};
      }
      folder = entries.first().toObject().value("parentFolderId").toString();
      if (!opaque(folder))
        return failure("incomplete");
      if (!cursor.isEmpty() && cursor != emptyMarker) {
        const auto previous = QUrl(cursor, QUrl::StrictMode)
                                  .path(QUrl::FullyDecoded)
                                  .section('/', 4, 4);
        if (!opaque(previous) ||
            continuation(cursor, collection(previous) + "/delta", true)
                .isEmpty())
          return failure("incomplete");
        if (previous != folder)
          cursor.clear();
      } else
        cursor.clear();
    }
    const auto path = collection(folder) + "/delta";
    const bool delta = !cursor.isEmpty();
    QUrl url = delta ? continuation(cursor, path, true)
                     : QUrl(path + "?$select=" + fields);
    QSet<QUrl> seen;
    QMap<QString, Map> incoming;
    QSet<QString> removed;
    qsizetype total = 0;
    for (;;) {
      if (url.isEmpty() || seen.contains(url) || seen.size() >= 128)
        return failure("incomplete");
      seen.insert(url);
      const auto page = call(url);
      if (error == "expired" && delta)
        return pull(book, {});
      if (!error.isEmpty())
        return failure(error);
      if (!page["value"].isArray() ||
          page.contains("@odata.nextLink") == page.contains("@odata.deltaLink"))
        return failure("incomplete");
      for (const auto &value : page["value"].toArray()) {
        const auto item = value.toObject();
        const auto id = item["id"].toString();
        if (!opaque(id))
          return failure("incomplete");
        // A delta can mention the same ID more than once. The last change
        // determines whether the contact remains in this selected folder.
        if (item.contains("@removed")) {
          const auto reason = item["@removed"]["reason"].toString();
          if (reason != "changed" && reason != "deleted")
            return failure("incomplete");
          removed.insert(id);
          incoming.remove(id);
        } else {
          const auto row = record(item, folder, true);
          if (row.isEmpty())
            return failure("incomplete");
          removed.remove(id);
          incoming.insert(id, row);
          const auto size = encode(Object::fromVariantMap(row)).size();
          total += (row.contains("raw") ? size
                                        : qMax(size, encode(item).size())) + 1;
        }
        if (incoming.size() + removed.size() > maxContacts ||
            total > 15 * 1024 * 1024)
          return failure("too-large");
      }
      if (page.contains("@odata.nextLink")) {
        url = continuation(page["@odata.nextLink"].toString(), path);
        continue;
      }
      const auto next = page["@odata.deltaLink"].toString();
      if (continuation(next, path, true).isEmpty())
        return failure("incomplete");
      QVariantList rows;
      for (const auto &row : std::as_const(incoming))
        rows.append(row);
      Map result{{"ok", true},
                 {"writable", writable},
                 {"cursor", next},
                 {"records", rows}};
      if (delta) {
        result["delta"] = true;
        result["removed"] = removed.values();
      }
      return result;
    }
  }

  Map change(const Map &request, const QString &book) {
    if (!writable)
      return failure("forbidden");
    const auto name = str(request, "remote"), etag = str(request, "etag");
    const bool create = etag.isEmpty(),
               remove = str(request, "action") == "delete";
    Object original;
    QString path = collection(book);
    if (create) {
      if (name.size() != 40)
        return failure("invalid");
      const QUuid uuid(name.chopped(4));
      if (remove || uuid.isNull() ||
          uuid.toString(QUuid::WithoutBraces) + ".vcf" != name ||
          !str(request, "raw").isEmpty())
        return failure("invalid");
    } else {
      const auto raw = request.value("raw").toByteArray();
      if (!opaque(name) || !tag(etag) || raw.size() > 180000)
        return failure("invalid");
      auto parsed = Components::parseStrictJsonObject(
          QByteArray::fromBase64(raw, QByteArray::AbortOnBase64DecodingErrors),
          {128 * 1024, 28});
      if (!parsed || record(*parsed.value, book).isEmpty() ||
          parsed.value->value("id") != name ||
          parsed.value->value("@odata.etag") != etag)
        return failure("invalid");
      original = *parsed.value;
      // The default alias must never authorize a stored contact from a
      // different folder. Resolve it again before mutating by immutable ID.
      if (book == defaultBook) {
        const auto peek =
            call(QUrl(collection(book) + "?$select=parentFolderId&$top=1"));
        if (!error.isEmpty())
          return failure(error);
        const auto entries = peek["value"].toArray();
        const auto folder = original.value("parentFolderId").toString();
        if (entries.size() != 1 ||
            entries.first().toObject().value("parentFolderId") != folder)
          return failure("conflict");
        path = collection(folder);
      }
      path += "/" + name;
      const auto now =
          call(QUrl(path + "?$select=id,parentFolderId,changeKey"));
      if (!error.isEmpty())
        return failure(error);
      if (now["id"] != name || now["@odata.etag"] != etag ||
          now["changeKey"] != original.value("changeKey") ||
          now["parentFolderId"] != original.value("parentFolderId"))
        return failure("conflict");
    }
    if (remove) {
      call(QUrl(path), "DELETE", {}, etag.toLatin1());
      return error.isEmpty() ? Map{{"ok", true}, {"remote", name}}
                             : failure(error);
    }
    const auto card = request.value("card").toMap();
    if (card.isEmpty())
      return failure("invalid");
    const auto changes = patch(original, card);
    if (!changes || (create && changes->isEmpty()))
      return failure("unsupported");
    auto saved = original;
    if (!changes->isEmpty()) {
      saved = call(QUrl(path), create ? "POST" : "PATCH", *changes,
                   etag.toLatin1());
      if (!error.isEmpty())
        return failure(error);
    }
    if (!create &&
        (saved.value("id") != name ||
         saved.value("parentFolderId") != original.value("parentFolderId")))
      return failure("uncertain");
    const auto row = record(saved, book);
    if (row.isEmpty())
      return failure("uncertain");
    return {{"ok", true},
            {"remote", row.value("remote")},
            {"etag", row.value("etag")},
            {"raw", row.value("raw")},
            {"record", row}};
  }
};
} // namespace

bool validFolder(const QString &id) { return id == defaultBook || opaque(id); }

QVariantMap transfer(const QVariantMap &request, const QString &identity,
                     const std::atomic_bool &cancelled,
                     const Exchange &exchange) {
  if (!exchange || !safe(identity, 512))
    return failure("invalid");
  if (cancelled.load())
    return failure("offline");
  Session session(cancelled, exchange,
                  request.value("writable").typeId() == QMetaType::Bool &&
                      request.value("writable").toBool());
  const auto action = str(request, "action");
  if (action == "discover")
    return session.discover();
  const auto book = str(request, "book");
  if (!validFolder(book))
    return failure("invalid");
  if (action == "pull")
    return session.pull(book, str(request, "cursor"));
  if (action == "put" || action == "delete")
    return session.change(request, book);
  return failure("invalid");
}
} // namespace MicrosoftContacts

QVariantMap microsoftContacts(const QVariantMap &request,
                              const QString &identity,
                              const QByteArray &accessToken,
                              const std::atomic_bool &cancelled) {
  using namespace MicrosoftContacts;
  if (accessToken.isEmpty() || accessToken.size() > 16384 ||
      std::any_of(accessToken.cbegin(), accessToken.cend(),
                  [](unsigned char c) { return c < 0x21 || c > 0x7e; }))
    return failure("unauthorized");
  QNetworkAccessManager manager;
  QDeadlineTimer deadline(35000);
  return transfer(
      request, identity, cancelled,
      [&](const QByteArray &method, const QUrl &url, const QByteArray &payload,
          const QByteArray &ifMatch) -> Reply {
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
        req.setRawHeader("Prefer", "IdType=\"ImmutableId\"");
        if (!ifMatch.isEmpty())
          req.setRawHeader("If-Match", ifMatch);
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
