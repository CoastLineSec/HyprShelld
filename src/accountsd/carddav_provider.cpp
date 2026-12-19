#include "carddav_provider.h"
#include "contacts/vcard.h"

#include <QDeadlineTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QSslConfiguration>
#include <QTimer>
#include <QUuid>
#include <QXmlStreamReader>

namespace HyprShelld::Accounts {
namespace CardDav {
namespace {
using namespace Qt::StringLiterals;

constexpr int maxBody = 12 * 1024 * 1024;
constexpr int maxRecords = 5000;
const QByteArray namespaces =
    R"( xmlns:d="DAV:" xmlns:c="urn:ietf:params:xml:ns:carddav")";
const QByteArray properties =
    "<d:propfind" + namespaces +
    "><d:prop>"
    "<d:resourcetype/><d:displayname/><d:current-user-privilege-set/>"
    "<d:current-user-principal/><c:addressbook-home-set/"
    "><c:supported-address-data/>"
    "</d:prop></d:propfind>";
const QByteArray inventory =
    "<d:propfind" + namespaces +
    "><d:prop>"
    "<d:resourcetype/><d:getetag/></d:prop></d:propfind>";

QVariantMap failure(const QString &code = "incomplete") {
  const QString message =
      code == "conflict"
          ? "The server copy changed. Check for changes before trying again."
      : (code == "forbidden" || code == "unauthorized")
          ? "Check the address book access and app password in Online Accounts."
      : code == "uncertain" ? "The server may have applied this change. Check "
                              "for changes before trying again."
      : code == "offline"   ? "Cannot reach this CardDAV server. Check your "
                              "connection and try again."
      : code == "invalid"
          ? "Choose a valid HTTPS CardDAV server, sign-in and address book."
          : "The server did not return a complete, supported address book. "
            "Your saved copy is unchanged.";
  return {{"ok", false}, {"code", code}, {"error", message}};
}

QVariantMap statusError(int status, bool write = false) {
  if (status == 401)
    return failure("unauthorized");
  if (status == 403 || status == 405)
    return failure("forbidden");
  if (write &&
      (status == 409 || status == 412 || status == 404 || status == 410))
    return failure("conflict");
  if (write && (!status || status >= 500 || status == 408 ||
                (status >= 200 && status < 300)))
    return failure("uncertain");
  if (!status || status >= 500 || status == 429 || status == 408)
    return failure("offline");
  return failure();
}

bool safeText(const QString &value, int max) {
  static const QRegularExpression controls(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}])");
  return !value.trimmed().isEmpty() && value.size() <= max &&
         value.isValidUtf16() && !controls.match(value).hasMatch();
}

QUrl resolve(const QUrl &base, const QString &href) {
  if (!safeText(href, 4096))
    return {};
  const QUrl ref(href, QUrl::StrictMode);
  if (!ref.isValid() || ref.hasQuery() || ref.hasFragment() ||
      !ref.userInfo().isEmpty() || ref.authority().contains('@') ||
      href.startsWith("//"))
    return {};
  const auto path = ref.path(QUrl::FullyEncoded).toLower();
  if (path.contains("%2f") || path.contains("%5c") || path.contains("%25") ||
      path.contains("//"))
    return {};
  for (const auto &part : ref.path(QUrl::FullyDecoded).split('/'))
    if (part == "." || part == ".." ||
        (!part.isEmpty() && !safeText(part, 1024)))
      return {};
  auto url = base.isEmpty() ? ref : base.resolved(ref);
  if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() ||
      url.port(443) < 1 ||
      (!base.isEmpty() &&
       (url.host() != base.host() || url.port(443) != base.port(443))))
    return {};
  if (url.port() == 443)
    url.setPort(-1);
  if (url.path().isEmpty())
    url.setPath("/");
  return url;
}

QUrl directory(QUrl url) {
  if (!url.isEmpty() && !url.path().endsWith('/'))
    url.setPath(url.path() + '/');
  return url;
}

QString child(const QUrl &book, const QUrl &target) {
  const auto base = book.toString(QUrl::FullyEncoded);
  const auto path = target.toString(QUrl::FullyEncoded);
  if (!path.startsWith(base))
    return {};
  const auto segment = path.mid(base.size());
  return segment.contains('/') || segment.size() > 1024 ? QString{} : segment;
}

bool strongTag(const QString &tag) {
  static const QRegularExpression pattern(R"(\A"[!#-~]{1,510}"\z)");
  return pattern.match(tag).hasMatch();
}

struct Node {
  QString name;
  QString text;
  QString version;
  QList<Node> children;

  const Node *one(QStringView key) const {
    const Node *found = nullptr;
    for (const auto &item : children) {
      if (item.name != key)
        continue;
      if (found)
        return nullptr;
      found = &item;
    }
    return found;
  }
  QString value(QStringView key) const {
    const auto *node = one(key);
    return node && node->children.isEmpty() ? node->text.trimmed() : QString{};
  }
  bool has(QStringView key) const { return one(key) != nullptr; }
};

// Only recognized namespaces participate in DAV decisions. Parse with explicit
// structural bounds, no DTDs or entity references, including in unknown nodes.
bool parseXml(const QByteArray &bytes, Node &root) {
  if (bytes.isEmpty() || bytes.size() > maxBody)
    return false;
  QXmlStreamReader xml(bytes);
  QList<Node *> stack{&root};
  int nodes = 0;
  while (!xml.atEnd()) {
    const auto token = xml.readNext();
    if (token == QXmlStreamReader::DTD ||
        token == QXmlStreamReader::EntityReference)
      return false;
    if (token == QXmlStreamReader::StartElement) {
      if (++nodes > 110000 || stack.size() > 24 || xml.attributes().size() > 32)
        return false;
      auto &node = stack.last()->children.emplaceBack();
      const auto ns = xml.namespaceUri();
      if (ns == u"DAV:")
        node.name = "d:" + xml.name().toString();
      if (ns == u"urn:ietf:params:xml:ns:carddav")
        node.name = "c:" + xml.name().toString();
      if (node.name == "c:address-data-type" &&
          xml.attributes()
                  .value("content-type")
                  .compare(u"text/vcard", Qt::CaseInsensitive) == 0)
        node.version = xml.attributes().value("version").toString();
      stack.append(&node);
    } else if (token == QXmlStreamReader::Characters) {
      stack.last()->text.append(xml.text());
    } else if (token == QXmlStreamReader::EndElement) {
      if (stack.size() <= 1)
        return false;
      stack.removeLast();
    }
  }
  return !xml.hasError() && stack.size() == 1 && root.has(u"d:multistatus");
}

struct Entry {
  QUrl url;
  Node props;
  bool book() const {
    const auto *types = props.one(u"d:resourcetype");
    return types && types->has(u"c:addressbook") && types->has(u"d:collection");
  }
  int version() const {
    const auto *formats = props.one(u"c:supported-address-data");
    if (!formats)
      return 3;
    int selected = 0;
    for (const auto &format : formats->children) {
      if (format.version == "4.0")
        return 4;
      if (format.version == "3.0")
        selected = 3;
    }
    return selected;
  }
  bool writable() const {
    const auto *privileges = props.one(u"d:current-user-privilege-set");
    if (!privileges)
      return false;
    QSet<QString> rights;
    for (const auto &privilege : privileges->children)
      if (privilege.name == "d:privilege")
        for (const auto &right : privilege.children)
          rights.insert(right.name);
    return rights.contains("d:all") || rights.contains("d:write") ||
           (rights.contains("d:bind") && rights.contains("d:unbind") &&
            rights.contains("d:write-content"));
  }
  QString label() const {
    auto name = props.value(u"d:displayname");
    if (name.isEmpty())
      name = url.adjusted(QUrl::StripTrailingSlash).fileName();
    return safeText(name, 256) ? name : QStringLiteral("Address book");
  }
};

bool multistatus(const QUrl &base, const Reply &reply, QList<Entry> &entries,
                 bool discovery = false) {
  if (reply.status != 207)
    return false;
  Node root;
  if (!parseXml(reply.body, root))
    return false;
  QSet<QUrl> seen;
  for (const auto &row : root.one(u"d:multistatus")->children) {
    if (row.name == "d:responsedescription" || row.name == "d:sync-token")
      continue;
    if (row.name != "d:response" || row.has(u"d:status") ||
        row.has(u"d:error") || entries.size() > maxRecords)
      return false;
    Entry entry;
    entry.url = resolve(base, row.value(u"d:href"));
    if (entry.url.isEmpty() || seen.contains(entry.url))
      return false;
    seen.insert(entry.url);
    QSet<QString> properties;
    bool accepted = false;
    for (const auto &stat : row.children) {
      if (stat.name != "d:propstat")
        continue;
      static const QRegularExpression status(
          R"(\AHTTP/[0-9]+(?:\.[0-9]+)? ([0-9]{3})(?: .*)?\z)");
      const auto code = status.match(stat.value(u"d:status")).captured(1);
      if (code == "404" && discovery)
        continue;
      const auto *prop = stat.one(u"d:prop");
      if (code != "200" || !prop || stat.has(u"d:error"))
        return false;
      accepted = true;
      for (const auto &value : prop->children) {
        if (value.name.isEmpty())
          continue;
        if (properties.contains(value.name))
          return false;
        properties.insert(value.name);
        entry.props.children.append(value);
      }
    }
    if (!accepted)
      return false;
    entries.append(entry);
  }
  return true;
}

class Session {
public:
  const std::atomic_bool &cancel;
  const Exchange &exchange;
  QDeadlineTimer deadline{35000};

  Reply send(const Request &input) {
    if (cancel.load() || deadline.hasExpired())
      return {};
    return exchange(input);
  }

  QVariantMap discover(QUrl start) {
    const auto base = start;
    bool fallback = start.path() == "/";
    if (fallback)
      start.setPath("/.well-known/carddav");
    QSet<QUrl> seen;
    bool listing = false;
    while (!start.isEmpty() && seen.size() < 9 && !seen.contains(start)) {
      seen.insert(start);
      const auto response =
          send({"PROPFIND", start, listing ? 1 : 0, properties, {}});
      if (response.status == 301 || response.status == 302 ||
          response.status == 307 || response.status == 308) {
        start = resolve(start, response.location);
        continue;
      }
      if (fallback && (response.status == 404 || response.status == 405)) {
        start = base;
        fallback = false;
        continue;
      }
      fallback = false;
      QList<Entry> entries;
      if (!multistatus(start, response, entries, true) || entries.isEmpty())
        return statusError(response.status);
      QVariantList books;
      QSet<QUrl> canonical;
      QUrl next;
      for (const auto &entry : entries) {
        const bool self = directory(entry.url) == directory(start);
        if (!listing && (!self || entries.size() != 1))
          return failure();
        if (listing && !self &&
            child(directory(start),
                  entry.url.adjusted(QUrl::StripTrailingSlash))
                .isEmpty())
          return failure();
        if (listing && !entry.props.has(u"d:resourcetype"))
          return failure();
        if (entry.book()) {
          const auto url = directory(entry.url);
          if (!entry.version() || canonical.contains(url) || books.size() >= 64)
            return failure();
          canonical.insert(url);
          books.append(QVariantMap{{"id", url.toString(QUrl::FullyEncoded)},
                                   {"label", entry.label()},
                                   {"writable", entry.writable()}});
        } else if (!listing) {
          const auto *home = entry.props.one(u"c:addressbook-home-set");
          const auto *principal = entry.props.one(u"d:current-user-principal");
          if (!home && !principal)
            return failure();
          next = resolve(start, (home ? home : principal)->value(u"d:href"));
          if (home) {
            listing = true;
            next = directory(next);
            seen.remove(next);
          }
        }
      }
      if (!books.isEmpty())
        return {{"ok", true}, {"books", books}};
      start = next;
    }
    return failure();
  }

  QVariantMap pull(const QUrl &book, const Entry &entry) {
    // A partial REPORT must never look like removal of unreturned contacts.
    // Require a complete, independent ETag inventory for the same snapshot.
    auto response = send({"PROPFIND", book, 1, inventory, {}});
    QList<Entry> rows;
    if (!multistatus(book, response, rows, true))
      return statusError(response.status);
    QMap<QString, QString> tags;
    bool parent = false;
    for (const auto &row : rows) {
      if (directory(row.url) == book) {
        if (parent || !row.book())
          return failure();
        parent = true;
        continue;
      }
      const auto name = child(book, row.url);
      const auto tag = row.props.value(u"d:getetag");
      if (name.isEmpty() || tags.contains(name) || !strongTag(tag))
        return failure();
      tags.insert(name, tag);
    }
    if (!parent || tags.size() > maxRecords)
      return failure();

    const auto report =
        "<c:addressbook-query" + namespaces +
        "><d:prop><d:getetag/>"
        "<c:address-data content-type=\"text/vcard\" version=\"" +
        QByteArray::number(entry.version()) +
        ".0\"/></d:prop><c:filter/></c:addressbook-query>";
    response = send({"REPORT", book, 1, report, {}});
    rows.clear();
    if (!multistatus(book, response, rows) || rows.size() != tags.size())
      return statusError(response.status);
    QVariantList records;
    QSet<QString> ids;
    qsizetype total = 0;
    for (const auto &row : rows) {
      if (cancel.load() || deadline.hasExpired())
        return failure("offline");
      const auto name = child(book, row.url);
      const auto tag = row.props.value(u"d:getetag");
      if (name.isEmpty() || tag.isEmpty() || tags.take(name) != tag)
        return failure();
      auto raw = row.props.value(u"c:address-data").toUtf8();
      raw.replace("\r\n", "\n").replace("\n", "\r\n");
      raw.append("\r\n");
      const auto identity = Contacts::VCard::providerIdentity(raw);
      const auto uid = identity.value("uid").toString();
      if (uid.isEmpty() || ids.contains(uid))
        return failure();
      ids.insert(uid);
      if (identity.value("group").toBool())
        continue;
      auto parsed = Contacts::VCard::parse(raw);
      const auto cards = parsed.value("cards").toList();
      if (!parsed.value("ok").toBool() || cards.size() != 1)
        return failure();
      const QVariantMap record{{"remote", name},
                               {"etag", tag},
                               {"uid", uid},
                               {"card", cards.first()},
                               {"raw", QString::fromLatin1(raw.toBase64())}};
      total += QJsonDocument::fromVariant(record)
                   .toJson(QJsonDocument::Compact)
                   .size() +
               1;
      if (total > 15 * 1024 * 1024)
        return failure();
      records.append(record);
    }
    if (!tags.isEmpty())
      return failure();
    return {{"ok", true},
            {"records", records},
            {"writable", entry.writable()},
            {"label", entry.label()}};
  }

  QVariantMap write(const QVariantMap &request, const QUrl &book,
                    const Entry &entry) {
    if (!entry.writable())
      return failure("forbidden");
    const auto remote = request.value("remote").toString();
    // A resource leaf may contain colons. Never interpret it as a URL scheme.
    const auto target =
        resolve(book, book.toString(QUrl::FullyEncoded) + remote);
    const auto tag = request.value("etag").toString();
    const bool remove = request.value("action") == "delete";
    const bool create = tag.isEmpty();
    if (remote.isEmpty() || child(book, target) != remote ||
        (!create && !strongTag(tag)))
      return failure("invalid");
    const auto id = create && remote.size() > 4
                        ? QUuid::fromString(remote.chopped(4))
                        : QUuid();
    if (create && (remove || id.isNull() ||
                   id.toString(QUuid::WithoutBraces) + ".vcf" != remote))
      return failure("invalid");
    QByteArray payload;
    if (!remove) {
      const auto encoded = request.value("raw").toByteArray();
      if (encoded.size() > 90000 || (create && !encoded.isEmpty()))
        return failure("invalid");
      const auto original = QByteArray::fromBase64(
          encoded, QByteArray::AbortOnBase64DecodingErrors);
      if (!create && original.isEmpty())
        return failure("invalid");
      payload = Contacts::VCard::writeProvider(
          request.value("card").toMap(), entry.version(), original,
          "urn:uuid:" + id.toString(QUuid::WithoutBraces));
      if (payload.isEmpty())
        return failure("invalid");
    }
    const auto result = send({remove ? "DELETE" : "PUT", target, 0, payload,
                              create ? "*" : tag.toLatin1()});
    if (result.status != 200 && result.status != 204 &&
        (remove || result.status != 201))
      return statusError(result.status, true);
    QVariantMap reply{{"ok", true}, {"remote", remote}};
    if (!remove) {
      const auto etag = QString::fromLatin1(result.etag);
      if (strongTag(etag))
        reply["etag"] = etag;
      reply["raw"] = QString::fromLatin1(payload.toBase64());
    }
    return reply;
  }
};
} // namespace

QVariantMap transfer(const QVariantMap &request,
                     const std::atomic_bool &cancelled,
                     const Exchange &exchange) {
  const auto action = request.value("action").toString();
  const auto provider = request.value("provider").toString();
  const auto base = resolve({}, request.value("url").toString());
  if (!exchange || base.isEmpty() ||
      (provider != "custom" && provider != "fastmail") ||
      (provider == "fastmail" && base != QUrl("https://carddav.fastmail.com/")))
    return failure("invalid");
  Session session{cancelled, exchange};
  if (action == "discover")
    return session.discover(base);
  const auto id = request.value("book").toString();
  const auto book = directory(resolve(base, id));
  if (book.isEmpty() || book.toString(QUrl::FullyEncoded) != id ||
      (action != "pull" && action != "put" && action != "delete"))
    return failure("invalid");
  // Rights may have changed since the user first selected the book.
  const auto reply = session.send({"PROPFIND", book, 0, properties, {}});
  QList<Entry> rows;
  if (!multistatus(book, reply, rows, true) || rows.size() != 1 ||
      directory(rows.first().url) != book || !rows.first().book() ||
      !rows.first().version())
    return statusError(reply.status);
  if (action == "pull")
    return session.pull(book, rows.first());
  return session.write(request, book, rows.first());
}
} // namespace CardDav

QVariantMap cardDav(const QVariantMap &request, const QString &login,
                    const QByteArray &password,
                    const std::atomic_bool &cancelled) {
  using namespace CardDav;
  if (!safeText(login, 512) || login.contains(':') || password.isEmpty() ||
      password.size() > 4096 || password.contains('\0') ||
      password.contains('\r') || password.contains('\n'))
    return failure("invalid");
  QNetworkAccessManager manager;
  QDeadlineTimer deadline(35000);
  return transfer(request, cancelled, [&](const Request &query) -> Reply {
    if (cancelled.load() || deadline.hasExpired())
      return {};
    QNetworkRequest request(query.url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
                         QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
                         QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
                         QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                         QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    auto tls = request.sslConfiguration();
    tls.setProtocol(QSsl::TlsV1_2OrLater);
    tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
    request.setSslConfiguration(tls);
    request.setRawHeader("Accept-Encoding", "identity");
    if (query.method == "PROPFIND" || query.method == "REPORT") {
      request.setRawHeader("Depth", QByteArray::number(query.depth));
      request.setRawHeader("Content-Type", "application/xml; charset=utf-8");
    } else {
      request.setRawHeader(query.condition == "*" ? "If-None-Match"
                                                  : "If-Match",
                           query.condition);
      if (query.method == "PUT")
        request.setRawHeader("Content-Type", "text/vcard; charset=utf-8");
    }
    auto credential = login.toUtf8() + ':' + password;
    auto authorization = "Basic " + credential.toBase64();
    credential.fill('\0');
    request.setRawHeader("Authorization", authorization);
    authorization.fill('\0');
    auto *pending =
        manager.sendCustomRequest(request, query.method, query.body);
    pending->setReadBufferSize(64 * 1024);
    QEventLoop event;
    Reply response;
    bool aborted = false;
    auto abort = [&] {
      aborted = true;
      pending->abort();
      event.quit();
    };
    auto receive = [&] {
      if (pending->bytesAvailable() > maxBody - response.body.size()) {
        abort();
        return;
      }
      response.body += pending->readAll();
    };
    QTimer timeout, poll;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &event, abort);
    QObject::connect(&poll, &QTimer::timeout, &event, [&] {
      if (cancelled.load())
        abort();
    });
    QObject::connect(pending, &QNetworkReply::readyRead, &event, receive);
    QObject::connect(pending, &QNetworkReply::finished, &event,
                     &QEventLoop::quit);
    timeout.start(int(qBound(1LL, deadline.remainingTime(), 10000LL)));
    poll.start(100);
    if (!pending->isFinished())
      event.exec();
    if (!aborted)
      receive();
    const auto status =
        pending->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!aborted &&
        (pending->error() == QNetworkReply::NoError || status >= 400)) {
      response.status = status;
      response.etag = pending->rawHeader("ETag");
      response.location = QString::fromUtf8(pending->rawHeader("Location"));
    }
    pending->deleteLater();
    return response;
  });
}
} // namespace HyprShelld::Accounts
